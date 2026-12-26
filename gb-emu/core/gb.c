/* A Game Boy and Game Boy Color. The processor runs whole instructions between events (a change of the picture's mode, a
 * timer overflow, the end of a serial transfer); sound, the timer and the current line are brought up to date when something
 * looks at them. Time is counted in dots, 4194304 a second; at double speed the processor takes half as many. */
#include "gb.h"
#include <string.h>

typedef uint8_t U8;
typedef uint16_t U16;
typedef uint32_t U32;
typedef uint64_t U64;
#define FAST static inline __attribute__((always_inline))
#define SLOW __attribute__((noinline))
#define FAR 0x40000000

uint16_t gb_fb[GB_H][GB_PITCH] __attribute__((aligned(64)));
uint8_t gb_pad;
int16_t gb_audio[GB_AUDIO_MAX][2] __attribute__((aligned(64)));
int gb_audio_count;
uint8_t gb_ram[0x20000] __attribute__((aligned(64)));
int gb_ram_size, gb_battery, gb_ram_dirty, gb_type, gb_is_color, gb_has_clock;

static const U8 *rom;
static int rom_banks;
static U8 vram[0x4000] __attribute__((aligned(8))), wram[0x8000], oam[0xA0], hram[0x80], io[0x80];
static const U8 *rmap[16]; /* 4 KB each; NULL where a read or write needs more than memory */
static U8 *wmap[16];

static struct { U8 a, f; U16 bc, de, hl, sp, pc; } R;
static int32_t clk;       /* now */
static int32_t stop;      /* the processor returns when it gets here */
static int32_t ev_next;   /* the first of the three events below */
static int32_t ppu_due, timer_due, serial_due;
static int speed;         /* 1 at double speed */
static int ime, ei, halted, halt_bug;
static U8 ie, irq;
static int frame_done, drawing;

static void apu_sync(void);
static void ppu_write(int r, U8 v);
static void draw_to(int x);

static void resched(void)
{
    ev_next = ppu_due < timer_due ? ppu_due : timer_due;
    if (serial_due < ev_next)
        ev_next = serial_due;
    stop = -FAR; /* let the main loop look again */
}

/* ---- timer ---- */
static U32 divider;       /* counts processor clocks: DIV is bits 8-15 */
static int32_t timer_at;  /* when divider was right */
static int tima;
static const U8 tac_bit[4] = {9, 3, 5, 7};

static void timer_plan(void)
{
    timer_due = FAR;
    if (io[7] & 4) {
        int bit = tac_bit[io[7] & 3] + 1;
        U32 left = (U32)(256 - tima) << bit;
        left -= divider & ((1u << bit) - 1);
        timer_due = timer_at + (int32_t)((left + speed) >> speed);
    }
    resched();
}
static void timer_add(U32 n)
{
    tima += n;
    while (tima > 255) {
        tima += io[6] - 256;
        irq |= 4;
    }
}
static void timer_sync(void)
{
    U32 to = divider + ((U32)(clk - timer_at) << speed);
    if (io[7] & 4) {
        int bit = tac_bit[io[7] & 3] + 1;
        timer_add((to >> bit) - (divider >> bit));
    }
    divider = to & 0xFFFFFFF;
    timer_at = clk;
}
static int timer_level(void) { return (io[7] & 4) && (divider >> tac_bit[io[7] & 3] & 1); }

/* ---- sound ---- */
typedef struct {
    int on, dac, len, len_on;
    int vol, env, env_cnt, up; /* env: its period */
    int freq, cnt, pos;
} Channel;
static Channel ch[4];
static int sweep_on, sweep_cnt, sweep_freq, sweep_neg;
static U32 lfsr;
static int apu_on, fs_step;
static int32_t apu_clk, fs_next;
static int sum[4], samp_left, samp_step, samp_frac;
static int cap[2];
static const U8 duty_bits[4] = {0x80, 0x81, 0xE1, 0x7E}, duty_ones[4] = {1, 2, 4, 6};

void gb_set_sample_rate(int hz) { samp_step = (int)(((int64_t)4194304 << 12) / hz); }

FAST int pulse_run(Channel *c, int n, int duty)
{
    int total = 0, period = (2048 - c->freq) * 4;

    if (!c->on || !c->vol)
        return 0;
    if (period < 12) /* above hearing: what remains is its average */
        return c->vol * n * duty_ones[duty] >> 3;
    while (n >= c->cnt) {
        if (duty_bits[duty] >> c->pos & 1)
            total += c->cnt;
        n -= c->cnt;
        c->cnt = period;
        c->pos = (c->pos + 1) & 7;
    }
    c->cnt -= n;
    if (duty_bits[duty] >> c->pos & 1)
        total += n;
    return total * c->vol;
}
FAST int wave_level(int pos)
{
    int v = io[0x30 + (pos >> 1)];
    return pos & 1 ? v & 15 : v >> 4;
}
FAST int wave_run(Channel *c, int n)
{
    static const U8 shift[4] = {4, 0, 1, 2};
    int s = shift[io[0x1C] >> 5 & 3], total = 0, period = (2048 - c->freq) * 2, level;

    if (!c->on || s == 4)
        return 0;
    if (period < 6) {
        for (int i = 0; i < 32; i++)
            total += wave_level(i) >> s;
        return total * n >> 5;
    }
    level = wave_level(c->pos) >> s;
    while (n >= c->cnt) {
        total += level * c->cnt;
        n -= c->cnt;
        c->cnt = period;
        c->pos = (c->pos + 1) & 31;
        level = wave_level(c->pos) >> s;
    }
    c->cnt -= n;
    return total + level * n;
}
FAST int noise_run(Channel *c, int n)
{
    int total = 0, div = io[0x22] & 7, period = (div ? div * 16 : 8) << (io[0x22] >> 4);

    if (!c->on || !c->vol)
        return 0;
    if (io[0x22] >> 4 > 13) /* these two never step */
        return lfsr & 1 ? 0 : c->vol * n;
    while (n >= c->cnt) {
        U32 bit = (lfsr ^ lfsr >> 1) & 1;
        if (!(lfsr & 1))
            total += c->cnt;
        n -= c->cnt;
        c->cnt = period;
        lfsr = lfsr >> 1 | bit << 14;
        if (io[0x22] & 8)
            lfsr = (lfsr & ~0x40u) | bit << 6;
    }
    c->cnt -= n;
    if (!(lfsr & 1))
        total += n;
    return total * c->vol;
}

static int sweep_calc(void)
{
    int d = sweep_freq >> (io[0x10] & 7), f;
    if (io[0x10] & 8) {
        f = sweep_freq - d;
        sweep_neg = 1;
    } else
        f = sweep_freq + d;
    if (f > 2047)
        ch[0].on = 0;
    return f;
}
static void fs_tick(void)
{
    if (!(fs_step & 1))
        for (int i = 0; i < 4; i++)
            if (ch[i].len_on && ch[i].len && --ch[i].len == 0)
                ch[i].on = 0;
    if ((fs_step & 3) == 2 && sweep_cnt && --sweep_cnt == 0) {
        int p = io[0x10] >> 4 & 7;
        sweep_cnt = p ? p : 8;
        if (sweep_on && p) {
            int f = sweep_calc();
            if (f <= 2047 && (io[0x10] & 7)) {
                sweep_freq = ch[0].freq = f;
                io[0x13] = f;
                io[0x14] = (io[0x14] & ~7) | f >> 8;
                sweep_calc();
            }
        }
    }
    if (fs_step == 7)
        for (int i = 0; i < 4; i++)
            if (i != 2 && ch[i].env && --ch[i].env_cnt <= 0) {
                ch[i].env_cnt = ch[i].env;
                if (ch[i].up ? ch[i].vol < 15 : ch[i].vol > 0)
                    ch[i].vol += ch[i].up ? 1 : -1;
            }
    fs_step = (fs_step + 1) & 7;
}

static void sample_end(void)
{
    int l = 0, r = 0, pan = io[0x25];

    for (int i = 0; i < 4; i++) {
        if (pan >> (4 + i) & 1) l += sum[i];
        if (pan >> i & 1) r += sum[i];
        sum[i] = 0;
    }
    l = l * ((io[0x24] >> 4 & 7) + 1) >> 4; /* at most 4 * 15 * 8 * dots / 16 */
    r = r * ((io[0x24] & 7) + 1) >> 4;
    /* The real one has a capacitor that keeps a steady level from being heard */
    for (int k = 0; k < 2; k++) {
        int in = (k ? r : l) * 9, v = in - (cap[k] >> 8);
        cap[k] += v;
        if (gb_audio_count < GB_AUDIO_MAX)
            gb_audio[gb_audio_count][k] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
    }
    if (gb_audio_count < GB_AUDIO_MAX)
        gb_audio_count++;
}

/* Bring the sound up to now */
static void apu_sync(void)
{
    while (apu_clk < clk) {
        int n = clk - apu_clk;

        if (n > samp_left)
            n = samp_left;
        if (n > fs_next - apu_clk)
            n = fs_next - apu_clk;
        if (apu_on && n) {
            sum[0] += pulse_run(&ch[0], n, io[0x11] >> 6);
            sum[1] += pulse_run(&ch[1], n, io[0x16] >> 6);
            sum[2] += wave_run(&ch[2], n);
            sum[3] += noise_run(&ch[3], n);
        }
        apu_clk += n;
        samp_left -= n;
        if (samp_left == 0) {
            sample_end();
            samp_frac += samp_step;
            samp_left = samp_frac >> 12;
            samp_frac &= 0xFFF;
        }
        if (apu_clk == fs_next) {
            fs_next += 8192;
            if (apu_on)
                fs_tick();
        }
    }
}

static void trigger(int i)
{
    Channel *c = &ch[i];

    c->on = c->dac;
    if (!c->len) {
        c->len = i == 2 ? 256 : 64;
        if (c->len_on && (fs_step & 1))
            c->len--;
    }
    if (i == 2) {
        c->cnt = (2048 - c->freq) * 2 + 6;
        c->pos = 0;
        return;
    }
    c->vol = io[0x12 + i * 5] >> 4;
    c->up = io[0x12 + i * 5] >> 3 & 1;
    c->env = io[0x12 + i * 5] & 7;
    c->env_cnt = c->env;
    if (i == 3) {
        int div = io[0x22] & 7;
        lfsr = 0x7FFF;
        c->cnt = (div ? div * 16 : 8) << (io[0x22] >> 4);
        return;
    }
    c->cnt = (2048 - c->freq) * 4;
    if (i == 0) {
        int p = io[0x10] >> 4 & 7;
        sweep_freq = c->freq;
        sweep_cnt = p ? p : 8;
        sweep_on = p || (io[0x10] & 7);
        sweep_neg = 0;
        if (io[0x10] & 7)
            sweep_calc();
    }
}

static void apu_write(int r, U8 v)
{
    int i = (r - 0x10) / 5;
    Channel *c;

    apu_sync();
    if (r >= 0x30) {
        io[r] = v;
        return;
    }
    if (r == 0x26) {
        if (apu_on && !(v & 0x80)) {
            for (int k = 0; k < 4; k++) {
                int len = ch[k].len;
                memset(&ch[k], 0, sizeof(ch[k]));
                if (!gb_is_color)
                    ch[k].len = len;
            }
            memset(io + 0x10, 0, 0x16);
            sweep_on = sweep_cnt = 0;
        } else if (!apu_on && (v & 0x80))
            fs_step = 0;
        apu_on = v >> 7;
        return;
    }
    if (!apu_on) {
        if (gb_is_color || (r != 0x11 && r != 0x16 && r != 0x1B && r != 0x20))
            return;
        c = &ch[i];
        c->len = i == 2 ? 256 - v : 64 - (v & 63); /* the original can still set these */
        return;
    }
    if (r >= 0x24) {
        io[r] = v;
        return;
    }
    c = &ch[i];
    switch ((r - 0x10) % 5) {
        case 0:
            if (i == 0) {
                if (sweep_neg && !(v & 8))
                    c->on = 0;
            } else if (i == 2) {
                c->dac = v >> 7;
                if (!c->dac)
                    c->on = 0;
            }
            break;
        case 1:
            c->len = i == 2 ? 256 - v : 64 - (v & 63);
            break;
        case 2:
            if (i == 2)
                break;
            c->dac = (v & 0xF8) != 0;
            if (!c->dac)
                c->on = 0;
            else if (c->on) { /* some games change the volume this way, without starting the note again */
                U8 old = io[r];
                if (!(old & 7) && c->env == 0)
                    c->vol++;
                else if (!(old & 8))
                    c->vol += 2;
                if ((old ^ v) & 8)
                    c->vol = 16 - c->vol;
                c->vol &= 15;
            }
            break;
        case 3:
            if (i < 3)
                c->freq = (c->freq & 0x700) | v;
            break;
        case 4: {
            int was = c->len_on;
            if (i < 3)
                c->freq = (c->freq & 0xFF) | (v & 7) << 8;
            c->len_on = v >> 6 & 1;
            if (!was && c->len_on && (fs_step & 1) && c->len && --c->len == 0 && !(v & 0x80))
                c->on = 0;
            io[r] = v;
            if (v & 0x80)
                trigger(i);
            return;
        }
    }
    io[r] = v;
}
static U8 apu_read(int r)
{
    static const U8 unread[0x20] = {0x80, 0x3F, 0x00, 0xFF, 0xBF, 0xFF, 0x3F, 0x00, 0xFF, 0xBF, 0x7F, 0xFF, 0x9F, 0xFF, 0xBF, 0xFF,
                                    0xFF, 0x00, 0x00, 0xBF, 0x00, 0x00, 0x70, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    apu_sync();
    if (r == 0x26)
        return 0x70 | apu_on << 7 | ch[3].on << 3 | ch[2].on << 2 | ch[1].on << 1 | ch[0].on;
    if (r >= 0x30)
        return ch[2].on ? io[0x30 + (ch[2].pos >> 1)] : io[r];
    return io[r] | unread[r - 0x10];
}

/* ---- picture ---- */
enum { LINE_OAM, LINE_DRAW, LINE_HBLANK, LINE_NEXT, VBLANK_LINE, VBLANK_LAST, FRAME_START };
static int ppu_state, mode, ly, stat_line, win_on, win_y, line_x;
static int32_t line_start, draw_start;
static int hdma_left; /* blocks of an HBlank transfer still to go */
static U16 hdma_src, hdma_dst;
static U8 pal_ram[2][64];
static U16 colours[64], blank; /* 0-31 background, 32-63 sprites */
static int shades, true_colors;
static U64 wide[256];     /* a tile's byte -> eight bytes, 1 for a set bit */
static U8 mirror[256];
static U8 px[GB_W + 8];   /* the line's background: colour, palette << 2, and 0x80 for "in front of sprites" */
static U8 line_sprites[GB_H][10], line_count[GB_H];
static int sprites_height; /* what the lists were made for; 0 when sprites have changed */

static U16 rgb(int r, int g, int b) { return 0x8000 | b << 10 | g << 5 | r; }
static U16 show(int raw)
{
    int r = raw & 31, g = raw >> 5 & 31, b = raw >> 10 & 31;
    if (true_colors)
        return rgb(r, g, b);
    /* The real screen mixes its colours: pure ones are much softer than on a TV */
    return rgb((r * 26 + g * 4 + b * 2 + 16) >> 5, (g * 24 + b * 8 + 16) >> 5, (r * 6 + g * 4 + b * 22 + 16) >> 5);
}
static void set_shades(void)
{
    static const U16 sets[GB_PALETTES][3][4] = {/* background, sprites 1, sprites 2; red is the lowest five bits */
        {{0x6BDC, 0x4AD1, 0x2DA9, 0x1483}, {0x6BDC, 0x4AD1, 0x2DA9, 0x1483}, {0x6BDC, 0x4AD1, 0x2DA9, 0x1483}}, /* soft grey-green */
        {{0x7FFF, 0x5294, 0x294A, 0x0000}, {0x7FFF, 0x5294, 0x294A, 0x0000}, {0x7FFF, 0x5294, 0x294A, 0x0000}}, /* grey */
        {{0x0AD3, 0x0A2C, 0x1986, 0x0CE1}, {0x0AD3, 0x0A2C, 0x1986, 0x0CE1}, {0x0AD3, 0x0A2C, 0x1986, 0x0CE1}}, /* the first model's green */
        {{0x7FFF, 0x1BEF, 0x6180, 0x0000}, {0x7FFF, 0x421F, 0x1CF2, 0x0000}, {0x7FFF, 0x421F, 0x1CF2, 0x0000}}, /* green and blue, red sprites */
        {{0x7FFF, 0x32BF, 0x00D0, 0x0000}, {0x7FFF, 0x32BF, 0x00D0, 0x0000}, {0x7FFF, 0x7E8C, 0x7C00, 0x0000}}, /* warm brown */
        {{0x7FFF, 0x7E8C, 0x7C00, 0x0000}, {0x7FFF, 0x421F, 0x1CF2, 0x0000}, {0x7FFF, 0x1BEF, 0x0200, 0x0000}}, /* blue, red and green sprites */
    };
    if (gb_is_color)
        return;
    for (int i = 0; i < 4; i++) {
        colours[i] = 0x8000 | sets[shades][0][io[0x47] >> (i * 2) & 3];
        colours[32 + i] = 0x8000 | sets[shades][1][io[0x48] >> (i * 2) & 3];
        colours[36 + i] = 0x8000 | sets[shades][2][io[0x49] >> (i * 2) & 3];
    }
    blank = 0x8000 | sets[shades][0][0];
}
static void refresh(void)
{
    set_shades();
    if (gb_is_color)
        for (int i = 0; i < 64; i++)
            colours[i] = show(pal_ram[i >> 5][(i & 31) * 2] | pal_ram[i >> 5][(i & 31) * 2 + 1] << 8);
}
void gb_set_palette(int n)
{
    shades = n % GB_PALETTES;
    true_colors = n & 1;
    refresh();
}

static void tables(void)
{
    for (int i = 0; i < 256; i++) {
        U8 a[8];
        mirror[i] = 0;
        for (int k = 0; k < 8; k++) {
            a[k] = i >> (7 - k) & 1;
            mirror[i] |= (i >> k & 1) << (7 - k);
        }
        memcpy(&wide[i], a, 8);
    }
}

static void find_sprites(int height)
{
    sprites_height = height;
    memset(line_count, 0, sizeof(line_count));
    for (int i = 0; i < 40; i++)
        for (int y = oam[i * 4] - 16, end = y + height; y < end && y < GB_H; y++)
            if (y >= 0 && line_count[y] < 10) {
                int n = line_count[y]++;
                if (!gb_is_color) /* the original puts the leftmost on top, not the first */
                    for (; n && oam[line_sprites[y][n - 1] * 4 + 1] > oam[i * 4 + 1]; n--)
                        line_sprites[y][n] = line_sprites[y][n - 1];
                line_sprites[y][n] = i;
            }
}

/* Pixels x0 to x1 of the line from a tile map; the pixel at x0 is mx, my in the map */
static void draw_tiles(int x0, int x1, const U8 *map, int mx, int my)
{
    static U64 line[GB_W / 8 + 2];
    int fine = mx & 7, tiles = (fine + x1 - x0 + 7) >> 3, col = mx >> 3, row = (my & 7) * 2;
    int high = io[0x40] & 0x10;

    map += (my >> 3) * 32;
    for (int i = 0; i < tiles; i++, col = (col + 1) & 31) {
        int tile = map[col], attr = gb_is_color ? map[col + 0x2000] : 0, lo, hi;
        const U8 *t = vram + (high ? tile * 16 : 0x1000 + (int8_t)tile * 16) + ((attr & 8) << 10) + (attr & 0x40 ? 14 - row : row);
        lo = t[0];
        hi = t[1];
        if (attr & 0x20) {
            lo = mirror[lo];
            hi = mirror[hi];
        }
        line[i] = wide[lo] | wide[hi] << 1 | ((attr & 7) << 2 | (attr & 0x80)) * 0x0101010101010101ULL;
    }
    memcpy(px + x0, (U8 *)line + fine, x1 - x0);
}

/* Draw the line's background as far as x, with the registers as they are */
static void draw_to(int x)
{
    int x0 = line_x, wx = io[0x4B] - 7, bg = x;
    U16 *out = gb_fb[ly];

    if (x <= x0)
        return;
    line_x = x;
    if (!drawing)
        return;
    if (!gb_is_color && !(io[0x40] & 1)) {
        memset(px + x0, 0, x - x0);
        for (int i = x0; i < x; i++)
            out[i] = blank;
        return;
    }
    if ((io[0x40] & 0x20) && win_on && wx < x && wx < GB_W)
        bg = wx > x0 ? wx : x0;
    if (bg > x0)
        draw_tiles(x0, bg, vram + (io[0x40] & 8 ? 0x1C00 : 0x1800), (io[0x43] + x0) & 0xFF, (io[0x42] + ly) & 0xFF);
    if (bg < x)
        draw_tiles(bg, x, vram + (io[0x40] & 0x40 ? 0x1C00 : 0x1800), bg - wx, win_y);
    for (int i = x0; i < x; i++)
        out[i] = colours[px[i] & 0x1F];
}

static void draw_sprites(void)
{
    int height = io[0x40] & 4 ? 16 : 8, over_all = gb_is_color && !(io[0x40] & 1);
    U16 *out = gb_fb[ly];

    /* From the last to the first, so that the first ends up on top, even one that is behind the background */
    for (int k = line_count[ly] - 1; k >= 0; k--) {
        const U8 *o = &oam[line_sprites[ly][k] * 4], *t;
        int row = ly - o[0] + 16, x = o[1] - 8, attr = o[3], lo, hi;
        const U16 *c;

        if (row < 0 || row >= height)
            continue;
        if (attr & 0x40)
            row = height - 1 - row;
        t = vram + (height == 16 ? o[2] & 0xFE : o[2]) * 16 + row * 2;
        if (gb_is_color) {
            t += (attr & 8) << 10;
            c = &colours[32 + (attr & 7) * 4];
        } else
            c = &colours[32 + (attr >> 2 & 4)];
        lo = t[0];
        hi = t[1];
        if (attr & 0x20) {
            lo = mirror[lo];
            hi = mirror[hi];
        }
        for (int left = lo | hi; left & 0xFF; left <<= 1, lo <<= 1, hi <<= 1, x++) {
            if (!(left & 0x80) || (unsigned)x >= GB_W)
                continue;
            if ((px[x] & 3) && !over_all && ((attr | px[x]) & 0x80))
                out[x] = colours[px[x] & 0x1F];
            else
                out[x] = c[(lo >> 7 & 1) | (hi >> 6 & 2)];
        }
    }
}

/* Before a register that the picture uses changes */
static void ppu_sync(void)
{
    if (mode == 3 && (io[0x40] & 0x80)) {
        int x = clk - draw_start - 12;
        draw_to(x > GB_W ? GB_W : x);
    }
}

static void stat_check(void)
{
    int s = io[0x41], on = 0;
    if (io[0x40] & 0x80)
        on = ((s & 0x40) && ly == io[0x45]) || (mode == 0 && (s & 8)) || (mode == 1 && (s & 0x10)) || (mode == 2 && (s & 0x20));
    if (on && !stat_line)
        irq |= 2;
    stat_line = on;
}

static void hdma_block(void)
{
    for (int i = 0; i < 16; i++, hdma_src++, hdma_dst++) {
        const U8 *p = rmap[hdma_src >> 12];
        vram[(io[0x4F] & 1) << 13 | (hdma_dst & 0x1FFF)] = p ? p[hdma_src & 0xFFF] : 0xFF;
    }
    clk += 32;
}

static void begin_line(void)
{
    mode = 2;
    if (ly == io[0x4A])
        win_on = 1;
    ppu_due = line_start + 80;
    ppu_state = LINE_DRAW;
}

static void clear_screen(void)
{
    for (int y = 0; y < GB_H; y++)
        for (int x = 0; x < GB_W; x++)
            gb_fb[y][x] = gb_is_color ? 0xFFFF : blank;
}

static void ppu_event(void)
{
    switch (ppu_state) {
        case LINE_DRAW: {
            int height = io[0x40] & 4 ? 16 : 8;
            if (sprites_height != height)
                find_sprites(height);
            mode = 3;
            line_x = 0;
            draw_start = ppu_due;
            ppu_due += 169 + (io[0x43] & 7) + (io[0x40] & 2 ? line_count[ly] * 6 : 0);
            ppu_state = LINE_HBLANK;
            break;
        }
        case LINE_HBLANK:
            draw_to(GB_W);
            if (drawing && (io[0x40] & 2))
                draw_sprites();
            if (win_on && (io[0x40] & 0x20) && io[0x4B] < 167)
                win_y++;
            mode = 0;
            ppu_due = line_start + 456;
            ppu_state = LINE_NEXT;
            if (hdma_left && !halted) {
                hdma_block();
                hdma_left--;
            }
            break;
        case LINE_NEXT:
            line_start += 456;
            if (++ly < GB_H) {
                begin_line();
                break;
            }
            mode = 2; /* its interrupt also comes here */
            stat_check();
            mode = 1;
            irq |= 1;
            frame_done = 1;
            ppu_due = line_start + 456;
            ppu_state = VBLANK_LINE;
            break;
        case VBLANK_LINE:
            line_start += 456;
            if (++ly == 153) {
                ppu_due = line_start + 6;
                ppu_state = VBLANK_LAST;
            } else
                ppu_due = line_start + 456;
            break;
        case VBLANK_LAST: /* the last line soon calls itself 0 */
            ly = 0;
            ppu_due = line_start + 456;
            ppu_state = FRAME_START;
            break;
        case FRAME_START:
            line_start += 456;
            win_on = win_y = 0;
            begin_line();
            break;
    }
    stat_check();
}

static void lcd_power(int on)
{
    if (on) {
        ly = 0;
        win_on = win_y = 0;
        line_start = clk;
        begin_line();
        mode = 4; /* the first line starts without its first part: it reads as 0 but interrupts nobody */
    } else {
        ly = 0;
        mode = 0;
        ppu_due = FAR;
        stat_line = 0;
        clear_screen();
    }
}

static void palette_write(int set, U8 v)
{
    int r = 0x68 + set * 2, i = io[r] & 63;
    ppu_sync();
    pal_ram[set][i] = v;
    i >>= 1;
    colours[set * 32 + i] = show(pal_ram[set][i * 2] | pal_ram[set][i * 2 + 1] << 8);
    if (io[r] & 0x80)
        io[r] = 0x80 | ((io[r] + 1) & 63);
}

static void ppu_write(int r, U8 v)
{
    ppu_sync();
    switch (r) {
        case 0x40: {
            U8 old = io[0x40];
            io[0x40] = v;
            if ((old ^ v) & 0x80)
                lcd_power(v >> 7);
            stat_check();
            resched();
            return;
        }
        case 0x41:
            if (!gb_is_color && (io[0x40] & 0x80)) { /* a fault of the original that a few games rely on */
                io[0x41] = 0x78 & (mode == 2 ? 0x58 : 0x78);
                stat_check();
            }
            io[0x41] = v & 0x78;
            stat_check();
            resched();
            return;
        case 0x44:
            return;
        case 0x45:
            io[r] = v;
            stat_check();
            resched();
            return;
        case 0x4A:
            io[r] = v;
            if (ly == v && (io[0x40] & 0x80) && (mode == 2 || mode == 3))
                win_on = 1;
            return;
        case 0x47: case 0x48: case 0x49:
            io[r] = v;
            set_shades();
            return;
    }
    io[r] = v;
}

/* ---- cartridge ---- */
enum { MBC0, MBC1, MBC2, MBC3, MBC5, HUC1 };
static int mbc, bank_lo, bank_hi, ram_on, mbc1_mode;
static int multicart;
static U8 clock_reg[5], clock_latch[5]; /* seconds, minutes, hours, days, days high + halt + carry */
static int32_t clock_dots;

static void clock_run(int64_t seconds)
{
    int64_t t;
    int days;

    if ((clock_reg[4] & 0x40) || seconds <= 0)
        return;
    days = clock_reg[3] | (clock_reg[4] & 1) << 8;
    t = clock_reg[0] + clock_reg[1] * 60 + clock_reg[2] * 3600 + seconds;
    clock_reg[0] = t % 60;
    clock_reg[1] = t / 60 % 60;
    clock_reg[2] = t / 3600 % 24;
    t = days + t / 86400;
    if (t > 511)
        clock_reg[4] |= 0x80;
    clock_reg[3] = t;
    clock_reg[4] = (clock_reg[4] & 0xC0) | (t >> 8 & 1);
}

static void map_cart(void)
{
    int lo = 0, hi = 1, ram = 0, bank = bank_lo;
    const U8 *p;

    switch (mbc) {
        case MBC0:
            break;
        case MBC1: {
            int bits = multicart ? 4 : 5;
            if (!(bank & 31))
                bank++;
            hi = (bank & ((1 << bits) - 1)) | bank_hi << bits;
            if (mbc1_mode) {
                lo = bank_hi << bits;
                ram = bank_hi;
            }
            break;
        }
        case MBC2:
            hi = bank & 15 ? bank & 15 : 1;
            break;
        case MBC3:
            if (rom_banks <= 128)
                bank &= 127;
            hi = bank ? bank : 1;
            ram = bank_hi;
            break;
        case MBC5:
            hi = bank;
            ram = bank_hi;
            break;
        case HUC1:
            hi = bank & 63 ? bank & 63 : 1;
            ram = bank_hi & 3;
            break;
    }
    lo %= rom_banks;
    hi %= rom_banks;
    for (int i = 0; i < 4; i++) {
        rmap[i] = rom + lo * 0x4000 + i * 0x1000;
        rmap[4 + i] = rom + hi * 0x4000 + i * 0x1000;
    }
    p = NULL;
    if (gb_ram_size >= 0x2000 && ram_on && !(mbc == MBC3 && ram > 7))
        p = gb_ram + (ram * 0x2000) % gb_ram_size;
    rmap[10] = p;
    rmap[11] = p ? p + 0x1000 : NULL;
}

static void cart_write(U16 a, U8 v)
{
    switch (mbc) {
        case MBC1:
            if (a < 0x2000) ram_on = (v & 15) == 10;
            else if (a < 0x4000) bank_lo = v & 31;
            else if (a < 0x6000) bank_hi = v & 3;
            else mbc1_mode = v & 1;
            break;
        case MBC2:
            if (a >= 0x4000) return;
            if (a & 0x100) bank_lo = v & 15;
            else ram_on = (v & 15) == 10;
            break;
        case MBC3:
            if (a < 0x2000) ram_on = (v & 15) == 10;
            else if (a < 0x4000) bank_lo = v;
            else if (a < 0x6000) bank_hi = v & 15;
            else {
                if (v == 1 && !mbc1_mode)
                    memcpy(clock_latch, clock_reg, 5);
                mbc1_mode = v == 1;
                return;
            }
            break;
        case MBC5:
            if (a < 0x2000) ram_on = (v & 15) == 10;
            else if (a < 0x3000) bank_lo = (bank_lo & 0x100) | v;
            else if (a < 0x4000) bank_lo = (bank_lo & 0xFF) | (v & 1) << 8;
            else if (a < 0x6000) bank_hi = v & 15 & (gb_type >= 0x1C ? 7 : 15); /* bit 3 runs the rumble motor */
            else return;
            break;
        case HUC1:
            if (a < 0x2000) ram_on = v != 14;
            else if (a < 0x4000) bank_lo = v;
            else if (a < 0x6000) bank_hi = v;
            else return;
            break;
        default:
            return;
    }
    map_cart();
}
static U8 cart_ram_read(U16 a)
{
    if (!ram_on)
        return 0xFF;
    if (mbc == MBC2)
        return gb_ram[a & 0x1FF] | 0xF0;
    if (mbc == MBC3 && gb_has_clock && bank_hi >= 8 && bank_hi <= 12)
        return clock_latch[bank_hi - 8];
    if (gb_ram_size && gb_ram_size < 0x2000)
        return gb_ram[(a & 0x1FFF) % gb_ram_size];
    return 0xFF;
}
static void cart_ram_write(U16 a, U8 v)
{
    static const U8 bits[5] = {63, 63, 31, 255, 0xC1};
    U8 *p;

    if (!ram_on)
        return;
    if (mbc == MBC3 && bank_hi >= 8) {
        if (gb_has_clock && bank_hi <= 12) {
            clock_reg[bank_hi - 8] = v & bits[bank_hi - 8];
            if (bank_hi == 8)
                clock_dots = 0;
            gb_ram_dirty = 1;
        }
        return;
    }
    if (mbc == MBC2)
        p = &gb_ram[a & 0x1FF], v |= 0xF0;
    else if (!gb_ram_size)
        return;
    else if (gb_ram_size < 0x2000)
        p = &gb_ram[(a & 0x1FFF) % gb_ram_size];
    else
        p = (U8 *)&rmap[a >> 12][a & 0xFFF];
    *p = v;
    gb_ram_dirty = 1;
}

/* ---- the rest of the machine ---- */
static U8 pad_read(void)
{
    U8 v = 0xF;
    if (!(io[0] & 0x10)) v &= ~(gb_pad & 15);
    if (!(io[0] & 0x20)) v &= ~(gb_pad >> 4);
    return 0xC0 | (io[0] & 0x30) | v;
}

static void map_ram(void)
{
    int bank = gb_is_color ? io[0x70] & 7 : 1, vbank = gb_is_color ? io[0x4F] & 1 : 0;

    for (int i = 0; i < 2; i++)
        rmap[8 + i] = wmap[8 + i] = vram + vbank * 0x2000 + i * 0x1000;
    wmap[12] = wmap[14] = wram;
    wmap[13] = wram + (bank ? bank : 1) * 0x1000;
    rmap[12] = rmap[14] = wmap[12];
    rmap[13] = wmap[13];
}

static U8 io_read(int r)
{
    if (r >= 0x10 && r < 0x40)
        return apu_read(r);
    switch (r) {
        case 0x00: return pad_read();
        case 0x01: return io[1];
        case 0x02: return io[2] | (gb_is_color ? 0x7C : 0x7E);
        case 0x04: timer_sync(); return divider >> 8;
        case 0x05: timer_sync(); timer_plan(); return tima;
        case 0x06: return io[6];
        case 0x07: return io[7] | 0xF8;
        case 0x0F: return irq | 0xE0;
        case 0x41: return 0x80 | io[0x41] | (io[0x40] & 0x80 ? (ly == io[0x45]) << 2 | (mode & 3) : 0);
        case 0x44: return clk >= line_start + 452 && ly < 153 && (mode & 3) < 2 && (io[0x40] & 0x80) ? ly + 1 : ly; /* it changes just before the rest */
        case 0x40: case 0x42: case 0x43: case 0x45: case 0x46: case 0x47: case 0x48: case 0x49: case 0x4A: case 0x4B:
            return io[r];
    }
    if (gb_is_color)
        switch (r) {
            case 0x4D: return 0x7E | speed << 7 | (io[r] & 1);
            case 0x4F: return 0xFE | io[r];
            case 0x55: return hdma_left ? hdma_left - 1 : io[0x55] | 0x80;
            case 0x56: return 0x3E | (io[r] & 0xC1);
            case 0x68: case 0x6A: return io[r] | 0x40;
            case 0x69: return pal_ram[0][io[0x68] & 63];
            case 0x6B: return pal_ram[1][io[0x6A] & 63];
            case 0x70: return 0xF8 | io[r];
            case 0x72: case 0x73: case 0x74: return io[r];
            case 0x75: return 0x8F | io[r];
        }
    return 0xFF;
}

static void io_port_write(int r, U8 v)
{
    if (r >= 0x10 && r < 0x40) {
        if (r <= 0x26 || r >= 0x30)
            apu_write(r, v);
        return;
    }
    if (r >= 0x40 && r <= 0x4B && r != 0x46) {
        ppu_write(r, v);
        return;
    }
    switch (r) {
        case 0x00: io[0] = v & 0x30; return;
        case 0x01: io[1] = v; return;
        case 0x02:
            io[2] = v & (gb_is_color ? 0x83 : 0x81);
            serial_due = (v & 0x81) == 0x81 ? clk + ((gb_is_color && (v & 2) ? 128 : 4096) >> speed) : FAR; /* nobody at the other end */
            resched();
            return;
        case 0x04: {
            apu_sync();
            timer_sync();
            if (timer_level())
                timer_add(1);
            if ((divider >> (12 + speed) & 1) && apu_on)
                fs_tick();
            divider = 0;
            fs_next = clk + 8192;
            timer_plan();
            return;
        }
        case 0x05: timer_sync(); tima = v; timer_plan(); return;
        case 0x06: timer_sync(); io[6] = v; timer_plan(); return;
        case 0x07: {
            int was;
            timer_sync();
            was = timer_level();
            io[7] = v & 7;
            if (was && !timer_level())
                timer_add(1);
            timer_plan();
            return;
        }
        case 0x0F: irq = v & 31; stop = -FAR; return;
        case 0x46: {
            const U8 *p = rmap[(v >= 0xE0 ? v - 0x20 : v) >> 4];
            io[r] = v;
            if (p)
                memcpy(oam, p + (v & 15) * 0x100, sizeof(oam));
            else
                memset(oam, 0xFF, sizeof(oam));
            sprites_height = 0;
            return;
        }
    }
    if (!gb_is_color)
        return;
    switch (r) {
        case 0x4F: case 0x70:
            io[r] = v & (r == 0x4F ? 1 : 7);
            map_ram();
            return;
        case 0x55:
            if (hdma_left && !(v & 0x80)) { /* stop it */
                io[r] = hdma_left - 1;
                hdma_left = 0;
                return;
            }
            hdma_src = (io[0x51] << 8 | io[0x52]) & 0xFFF0;
            hdma_dst = (io[0x53] << 8 | io[0x54]) & 0x1FF0;
            io[r] = 0x7F;
            hdma_left = (v & 0x7F) + 1;
            if (v & 0x80) {
                if (mode == 0) { /* already in a pause between lines */
                    hdma_block();
                    hdma_left--;
                }
            } else {
                ppu_sync();
                for (; hdma_left; hdma_left--)
                    hdma_block();
            }
            io[0x51] = hdma_src >> 8, io[0x52] = hdma_src, io[0x53] = hdma_dst >> 8, io[0x54] = hdma_dst;
            return;
        case 0x69: palette_write(0, v); return;
        case 0x6B: palette_write(1, v); return;
        case 0x4D: io[r] = v & 1; return;
        case 0x68: case 0x6A: io[r] = v & 0xBF; return;
        case 0x51: case 0x52: case 0x53: case 0x54: case 0x56: case 0x72: case 0x73: case 0x74:
            io[r] = v;
            return;
        case 0x75: io[r] = v & 0x70; return;
    }
}

static SLOW U8 slow_read(U16 a, int32_t *at)
{
    U8 v;

    if (a >= 0xFF80)
        return a == 0xFFFF ? ie : hram[a - 0xFF80];
    clk = *at;
    if (a >= 0xFF00)
        v = io_read(a & 0x7F);
    else if (a >= 0xFE00)
        v = a < 0xFEA0 && (mode & 3) < 2 ? oam[a - 0xFE00] : 0xFF;
    else if (a >= 0xF000)
        v = rmap[13][a & 0xFFF];
    else if (a >= 0xA000 && a < 0xC000)
        v = cart_ram_read(a);
    else
        v = 0xFF;
    *at = clk;
    return v;
}
static SLOW void slow_write(U16 a, U8 v, int32_t *at)
{
    if (a >= 0xFF80 && a < 0xFFFF) {
        hram[a - 0xFF80] = v;
        return;
    }
    clk = *at;
    if (a == 0xFFFF) {
        ie = v;
        stop = -FAR;
    } else if (a >= 0xFF00)
        io_port_write(a & 0x7F, v);
    else if (a >= 0xFE00) {
        if (a < 0xFEA0 && (mode & 3) < 2) {
            oam[a - 0xFE00] = v;
            sprites_height = 0;
        }
    } else if (a >= 0xF000)
        wmap[13][a & 0xFFF] = v;
    else if (a < 0x8000)
        cart_write(a, v);
    else
        cart_ram_write(a, v);
    *at = clk;
}
uint8_t gb_peek(uint16_t a)
{
    int32_t at = clk;
    return rmap[a >> 12] ? rmap[a >> 12][a & 0xFFF] : slow_read(a, &at);
}
void gb_poke(uint16_t a, uint8_t v)
{
    int32_t at = clk;
    if (wmap[a >> 12])
        wmap[a >> 12][a & 0xFFF] = v;
    else
        slow_write(a, v, &at);
}

/* ---- processor ---- */
/* While it runs, the registers are in a local copy: the compiler then keeps them in the PS2's own. */
typedef struct {
    U32 a, bc, de, hl, sp, pc;
    U32 z;  /* the zero flag is set when this is 0 */
    U32 n;  /* the last operation was a subtraction */
    U32 h;  /* bit 4: half carry */
    U32 cy; /* 0 or 1 */
    int32_t clk;
} Cpu;

FAST U8 rd(Cpu *c, U32 a)
{
    const U8 *p = rmap[a >> 12];
    int32_t at;
    U8 v;
    if (__builtin_expect(p != NULL, 1))
        return p[a & 0xFFF];
    at = c->clk;
    v = slow_read(a, &at);
    c->clk = at;
    return v;
}
FAST void wr(Cpu *c, U32 a, U8 v)
{
    U8 *p = wmap[a >> 12];
    if (p)
        p[a & 0xFFF] = v;
    else {
        int32_t at = c->clk;
        slow_write(a, v, &at);
        c->clk = at;
    }
}
#define NEXT   (c->pc = (c->pc + 1) & 0xFFFF, rd(c, (c->pc - 1) & 0xFFFF))
FAST U32 next16(Cpu *c) { U32 v = NEXT; return v | NEXT << 8; }
FAST void push(Cpu *c, U32 v)
{
    c->sp = (c->sp - 1) & 0xFFFF;
    wr(c, c->sp, v >> 8);
    c->sp = (c->sp - 1) & 0xFFFF;
    wr(c, c->sp, v);
}
FAST U32 pop(Cpu *c)
{
    U32 v = rd(c, c->sp);
    c->sp = (c->sp + 1) & 0xFFFF;
    v |= rd(c, c->sp) << 8;
    c->sp = (c->sp + 1) & 0xFFFF;
    return v;
}
FAST U32 flags(const Cpu *c) { return (c->z ? 0 : 0x80) | (c->n ? 0x40 : 0) | (c->h & 0x10) << 1 | c->cy << 4; }
FAST void set_flags(Cpu *c, U32 f) { c->z = !(f & 0x80); c->n = f & 0x40; c->h = f >> 1 & 0x10; c->cy = f >> 4 & 1; }

#define HI(p)      (c->p >> 8)
#define LO(p)      (c->p & 0xFF)
#define SETHI(p, v) (c->p = (c->p & 0xFF) | (U32)(U8)(v) << 8)
#define SETLO(p, v) (c->p = (c->p & 0xFF00) | (U8)(v))

FAST void op_add(Cpu *c, U32 m, U32 in)
{
    U32 r = c->a + m + in;
    c->h = c->a ^ m ^ r;
    c->n = 0;
    c->cy = r >> 8;
    c->a = c->z = r & 0xFF;
}
FAST U32 op_cp(Cpu *c, U32 m, U32 in)
{
    U32 r = c->a - m - in;
    c->h = c->a ^ m ^ r;
    c->n = 1;
    c->cy = r >> 8 & 1;
    return c->z = r & 0xFF;
}
FAST void op_logic(Cpu *c, U32 r, U32 h) { c->a = c->z = r; c->n = 0; c->h = h; c->cy = 0; }
FAST U32 op_inc(Cpu *c, U32 v) { c->h = (v & 15) == 15 ? 0x10 : 0; c->n = 0; return c->z = (v + 1) & 0xFF; }
FAST U32 op_dec(Cpu *c, U32 v) { c->h = (v & 15) == 0 ? 0x10 : 0; c->n = 1; return c->z = (v - 1) & 0xFF; }
FAST void op_addhl(Cpu *c, U32 v)
{
    U32 r = c->hl + v;
    c->h = (c->hl ^ v ^ r) >> 8;
    c->n = 0;
    c->cy = r >> 16;
    c->hl = r & 0xFFFF;
}
FAST U32 op_addsp(Cpu *c)
{
    U32 m = NEXT, r = (c->sp & 0xFF) + m;
    c->h = c->sp ^ m ^ r;
    c->n = 0;
    c->z = 1;
    c->cy = r >> 8;
    return (c->sp + (int8_t)m) & 0xFFFF;
}
FAST void op_daa(Cpu *c)
{
    U32 a = c->a, fix = 0;
    if ((c->h & 0x10) || (!c->n && (a & 15) > 9)) fix = 6;
    if (c->cy || (!c->n && a > 0x99)) fix |= 0x60, c->cy = 1;
    c->a = c->z = (c->n ? a - fix : a + fix) & 0xFF;
    c->h = 0;
}
FAST U32 op_shift(Cpu *c, int op, U32 v)
{
    U32 r;
    switch (op) {
        case 0: r = v << 1 | v >> 7; c->cy = v >> 7; break;         /* RLC */
        case 1: r = v >> 1 | v << 7; c->cy = v & 1; break;          /* RRC */
        case 2: r = v << 1 | c->cy; c->cy = v >> 7; break;          /* RL */
        case 3: r = v >> 1 | c->cy << 7; c->cy = v & 1; break;      /* RR */
        case 4: r = v << 1; c->cy = v >> 7; break;                  /* SLA */
        case 5: r = v >> 1 | (v & 0x80); c->cy = v & 1; break;      /* SRA */
        case 6: r = v >> 4 | v << 4; c->cy = 0; break;              /* SWAP */
        default: r = v >> 1; c->cy = v & 1; break;                  /* SRL */
    }
    c->n = c->h = 0;
    return c->z = r & 0xFF;
}

static U32 reg_get(Cpu *c, int r)
{
    switch (r) {
        case 0: return HI(bc);
        case 1: return LO(bc);
        case 2: return HI(de);
        case 3: return LO(de);
        case 4: return HI(hl);
        case 5: return LO(hl);
        case 6: return rd(c, c->hl);
        default: return c->a;
    }
}
static void reg_set(Cpu *c, int r, U32 v)
{
    switch (r) {
        case 0: SETHI(bc, v); break;
        case 1: SETLO(bc, v); break;
        case 2: SETHI(de, v); break;
        case 3: SETLO(de, v); break;
        case 4: SETHI(hl, v); break;
        case 5: SETLO(hl, v); break;
        case 6: wr(c, c->hl, v); break;
        default: c->a = v; break;
    }
}
/* The CB instructions; a call keeps them from crowding the others out of the cache */
static SLOW void op_cb(Cpu *c, int op, int shift)
{
    int r = op & 7, bit = op >> 3 & 7;
    U32 v;

    if (r == 6)
        c->clk += (op >> 6 == 1 ? 1 : 2) << shift;
    v = reg_get(c, r);
    switch (op >> 6) {
        case 0: v = op_shift(c, bit, v); break;
        case 1: c->z = v >> bit & 1; c->n = 0; c->h = 0x10; return;
        case 2: v &= ~(1u << bit); break;
        case 3: v |= 1u << bit; break;
    }
    reg_set(c, r, v);
}

static const U8 cycles_of[256] = {
    1, 3, 2, 2, 1, 1, 2, 1, 5, 2, 2, 2, 1, 1, 2, 1, 1, 3, 2, 2, 1, 1, 2, 1, 3, 2, 2, 2, 1, 1, 2, 1,
    2, 3, 2, 2, 1, 1, 2, 1, 2, 2, 2, 2, 1, 1, 2, 1, 2, 3, 2, 2, 3, 3, 3, 1, 2, 2, 2, 2, 1, 1, 2, 1,
    1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 2, 1,
    1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 2, 1, 2, 2, 2, 2, 2, 2, 1, 2, 1, 1, 1, 1, 1, 1, 2, 1,
    1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 2, 1,
    1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 2, 1,
    2, 3, 3, 4, 3, 4, 2, 4, 2, 4, 3, 2, 3, 6, 2, 4, 2, 3, 3, 1, 3, 4, 2, 4, 2, 4, 3, 1, 3, 1, 2, 4,
    3, 3, 2, 1, 1, 4, 2, 4, 4, 1, 4, 1, 1, 1, 2, 4, 3, 3, 2, 1, 1, 4, 2, 4, 3, 2, 4, 1, 1, 1, 2, 4,
};

#define EACH(X, base) X(base, HI(bc)) X(base + 1, LO(bc)) X(base + 2, HI(de)) X(base + 3, LO(de)) \
                      X(base + 4, HI(hl)) X(base + 5, LO(hl)) X(base + 6, rd(c, c->hl)) X(base + 7, c->a)
#define LD_B(n, v) case n: { U32 m = v; SETHI(bc, m); break; }
#define LD_C(n, v) case n: { U32 m = v; SETLO(bc, m); break; }
#define LD_D(n, v) case n: { U32 m = v; SETHI(de, m); break; }
#define LD_E(n, v) case n: { U32 m = v; SETLO(de, m); break; }
#define LD_H(n, v) case n: { U32 m = v; SETHI(hl, m); break; }
#define LD_L(n, v) case n: { U32 m = v; SETLO(hl, m); break; }
#define LD_A(n, v) case n: c->a = v; break;
#define ADD(n, v)  case n: op_add(c, v, 0); break;
#define ADC(n, v)  case n: op_add(c, v, c->cy); break;
#define SUB(n, v)  case n: c->a = op_cp(c, v, 0); break;
#define SBC(n, v)  case n: c->a = op_cp(c, v, c->cy); break;
#define AND(n, v)  case n: op_logic(c, c->a & v, 0x10); break;
#define XOR(n, v)  case n: op_logic(c, c->a ^ v, 0); break;
#define OR(n, v)   case n: op_logic(c, c->a | v, 0); break;
#define CP(n, v)   case n: op_cp(c, v, 0); break;
#define JR(n, cond)   case n: { int d = (int8_t)NEXT; if (cond) { c->pc = (c->pc + d) & 0xFFFF; c->clk += 1 << shift; } break; }
#define JP(n, cond)   case n: { U32 to = next16(c); if (cond) { c->pc = to; c->clk += 1 << shift; } break; }
#define CALL(n, cond) case n: { U32 to = next16(c); if (cond) { push(c, c->pc); c->pc = to; c->clk += 3 << shift; } break; }
#define RET(n, cond)  case n: if (cond) { c->pc = pop(c); c->clk += 3 << shift; } break;
#define RST(n)        case n: push(c, c->pc); c->pc = n & 0x38; break;

static void speed_switch(void)
{
    apu_sync();
    timer_sync();
    speed ^= 1;
    io[0x4D] = 0;
    divider = 0;
    clk += 2049 * 4;
    timer_plan();
}

static void cpu_run(void)
{
    Cpu now = {R.a, R.bc, R.de, R.hl, R.sp, R.pc, 0, 0, 0, 0, clk}, *c = &now;
    const int shift = 2 - speed;

    set_flags(c, R.f);
    do {
        U32 op = NEXT;
        if (__builtin_expect(halt_bug, 0)) { /* the byte after HALT is read twice */
            halt_bug = 0;
            c->pc = (c->pc - 1) & 0xFFFF;
        }
        c->clk += cycles_of[op] << shift;
        switch (op) {
            case 0x00: break;
            case 0x10:
                (void)NEXT;
                if (io[0x4D] & 1) {
                    clk = c->clk;
                    speed_switch();
                    c->clk = clk;
                    goto out;
                }
                break;
            case 0x76:
                if (!ime && !ei && (ie & irq & 31))
                    halt_bug = 1;
                else
                    halted = 1;
                goto out;
            case 0xF3: ime = 0; break;
            case 0xFB:
                if (!ime) {
                    ei = 1;
                    goto out;
                }
                break;

            case 0x01: c->bc = next16(c); break;
            case 0x11: c->de = next16(c); break;
            case 0x21: c->hl = next16(c); break;
            case 0x31: c->sp = next16(c); break;
            case 0x02: wr(c, c->bc, c->a); break;
            case 0x12: wr(c, c->de, c->a); break;
            case 0x22: wr(c, c->hl, c->a); c->hl = (c->hl + 1) & 0xFFFF; break;
            case 0x32: wr(c, c->hl, c->a); c->hl = (c->hl - 1) & 0xFFFF; break;
            case 0x0A: c->a = rd(c, c->bc); break;
            case 0x1A: c->a = rd(c, c->de); break;
            case 0x2A: c->a = rd(c, c->hl); c->hl = (c->hl + 1) & 0xFFFF; break;
            case 0x3A: c->a = rd(c, c->hl); c->hl = (c->hl - 1) & 0xFFFF; break;
            case 0x03: c->bc = (c->bc + 1) & 0xFFFF; break;
            case 0x13: c->de = (c->de + 1) & 0xFFFF; break;
            case 0x23: c->hl = (c->hl + 1) & 0xFFFF; break;
            case 0x33: c->sp = (c->sp + 1) & 0xFFFF; break;
            case 0x0B: c->bc = (c->bc - 1) & 0xFFFF; break;
            case 0x1B: c->de = (c->de - 1) & 0xFFFF; break;
            case 0x2B: c->hl = (c->hl - 1) & 0xFFFF; break;
            case 0x3B: c->sp = (c->sp - 1) & 0xFFFF; break;
            case 0x09: op_addhl(c, c->bc); break;
            case 0x19: op_addhl(c, c->de); break;
            case 0x29: op_addhl(c, c->hl); break;
            case 0x39: op_addhl(c, c->sp); break;
            case 0x04: SETHI(bc, op_inc(c, HI(bc))); break;
            case 0x0C: SETLO(bc, op_inc(c, LO(bc))); break;
            case 0x14: SETHI(de, op_inc(c, HI(de))); break;
            case 0x1C: SETLO(de, op_inc(c, LO(de))); break;
            case 0x24: SETHI(hl, op_inc(c, HI(hl))); break;
            case 0x2C: SETLO(hl, op_inc(c, LO(hl))); break;
            case 0x34: { U32 v = op_inc(c, rd(c, c->hl)); wr(c, c->hl, v); break; }
            case 0x3C: c->a = op_inc(c, c->a); break;
            case 0x05: SETHI(bc, op_dec(c, HI(bc))); break;
            case 0x0D: SETLO(bc, op_dec(c, LO(bc))); break;
            case 0x15: SETHI(de, op_dec(c, HI(de))); break;
            case 0x1D: SETLO(de, op_dec(c, LO(de))); break;
            case 0x25: SETHI(hl, op_dec(c, HI(hl))); break;
            case 0x2D: SETLO(hl, op_dec(c, LO(hl))); break;
            case 0x35: { U32 v = op_dec(c, rd(c, c->hl)); wr(c, c->hl, v); break; }
            case 0x3D: c->a = op_dec(c, c->a); break;
            LD_B(0x06, NEXT) LD_C(0x0E, NEXT) LD_D(0x16, NEXT) LD_E(0x1E, NEXT) LD_H(0x26, NEXT) LD_L(0x2E, NEXT) LD_A(0x3E, NEXT)
            case 0x36: { U32 v = NEXT; wr(c, c->hl, v); break; }
            case 0x07: c->a = op_shift(c, 0, c->a); c->z = 1; break;
            case 0x0F: c->a = op_shift(c, 1, c->a); c->z = 1; break;
            case 0x17: c->a = op_shift(c, 2, c->a); c->z = 1; break;
            case 0x1F: c->a = op_shift(c, 3, c->a); c->z = 1; break;
            case 0x08: { U32 a = next16(c); wr(c, a, c->sp); wr(c, (a + 1) & 0xFFFF, c->sp >> 8); break; }
            case 0x27: op_daa(c); break;
            case 0x2F: c->a ^= 0xFF; c->n = 1; c->h = 0x10; break;
            case 0x37: c->n = c->h = 0; c->cy = 1; break;
            case 0x3F: c->n = c->h = 0; c->cy ^= 1; break;
            case 0x18: { int d = (int8_t)NEXT; c->pc = (c->pc + d) & 0xFFFF; break; }
            JR(0x20, c->z) JR(0x28, !c->z) JR(0x30, !c->cy) JR(0x38, c->cy)

            EACH(LD_B, 0x40) EACH(LD_C, 0x48) EACH(LD_D, 0x50) EACH(LD_E, 0x58) EACH(LD_H, 0x60) EACH(LD_L, 0x68) EACH(LD_A, 0x78)
            case 0x70: wr(c, c->hl, HI(bc)); break;
            case 0x71: wr(c, c->hl, LO(bc)); break;
            case 0x72: wr(c, c->hl, HI(de)); break;
            case 0x73: wr(c, c->hl, LO(de)); break;
            case 0x74: wr(c, c->hl, HI(hl)); break;
            case 0x75: wr(c, c->hl, LO(hl)); break;
            case 0x77: wr(c, c->hl, c->a); break;
            EACH(ADD, 0x80) EACH(ADC, 0x88) EACH(SUB, 0x90) EACH(SBC, 0x98) EACH(AND, 0xA0) EACH(XOR, 0xA8) EACH(OR, 0xB0) EACH(CP, 0xB8)
            ADD(0xC6, NEXT) ADC(0xCE, NEXT) SUB(0xD6, NEXT) SBC(0xDE, NEXT) AND(0xE6, NEXT) XOR(0xEE, NEXT) OR(0xF6, NEXT) CP(0xFE, NEXT)

            RET(0xC0, c->z) RET(0xC8, !c->z) RET(0xD0, !c->cy) RET(0xD8, c->cy)
            case 0xC9: c->pc = pop(c); break;
            case 0xD9: c->pc = pop(c); ime = 1; goto out;
            JP(0xC2, c->z) JP(0xCA, !c->z) JP(0xD2, !c->cy) JP(0xDA, c->cy)
            case 0xC3: c->pc = next16(c); break;
            case 0xE9: c->pc = c->hl; break;
            CALL(0xC4, c->z) CALL(0xCC, !c->z) CALL(0xD4, !c->cy) CALL(0xDC, c->cy)
            case 0xCD: { U32 to = next16(c); push(c, c->pc); c->pc = to; break; }
            RST(0xC7) RST(0xCF) RST(0xD7) RST(0xDF) RST(0xE7) RST(0xEF) RST(0xF7) RST(0xFF)
            case 0xC1: c->bc = pop(c); break;
            case 0xD1: c->de = pop(c); break;
            case 0xE1: c->hl = pop(c); break;
            case 0xF1: { U32 v = pop(c); c->a = v >> 8; set_flags(c, v); break; }
            case 0xC5: push(c, c->bc); break;
            case 0xD5: push(c, c->de); break;
            case 0xE5: push(c, c->hl); break;
            case 0xF5: push(c, c->a << 8 | flags(c)); break;
            case 0xE0: { U32 r = NEXT; if (r >= 0x80 && r < 0xFF) hram[r - 0x80] = c->a; else wr(c, 0xFF00 | r, c->a); break; }
            case 0xF0: { U32 r = NEXT; c->a = r >= 0x80 && r < 0xFF ? hram[r - 0x80] : rd(c, 0xFF00 | r); break; }
            case 0xE2: wr(c, 0xFF00 | LO(bc), c->a); break;
            case 0xF2: c->a = rd(c, 0xFF00 | LO(bc)); break;
            case 0xEA: { U32 a = next16(c); wr(c, a, c->a); break; }
            case 0xFA: { U32 a = next16(c); c->a = rd(c, a); break; }
            case 0xE8: c->sp = op_addsp(c); break;
            case 0xF8: c->hl = op_addsp(c); break;
            case 0xF9: c->sp = c->hl; break;
            case 0xCB: {
                Cpu t;
                U32 cb = NEXT;
                t = *c; /* so that only t has to be in memory */
                op_cb(&t, cb, shift);
                *c = t;
                break;
            }
            default: c->pc = (c->pc - 1) & 0xFFFF; break; /* the real one locks up too */
        }
    } while (c->clk < stop);
out:
    clk = c->clk;
    R.a = c->a, R.bc = c->bc, R.de = c->de, R.hl = c->hl, R.sp = c->sp, R.pc = c->pc;
    R.f = flags(c);
}

/* ---- machine ---- */
static void interrupt(int pending)
{
    int n = 0;
    Cpu t = {0};

    while (!(pending >> n & 1))
        n++;
    ime = 0;
    irq &= ~(1 << n);
    t.sp = R.sp;
    t.clk = clk + (5 << (2 - speed));
    push(&t, R.pc);
    R.sp = t.sp;
    clk = t.clk;
    R.pc = 0x40 + n * 8;
}

static void events(void)
{
    if (clk >= timer_due) {
        timer_sync();
        timer_plan();
    }
    if (clk >= serial_due) {
        io[1] = 0xFF;
        io[2] &= 0x7F;
        irq |= 8;
        serial_due = FAR;
    }
    while (clk >= ppu_due)
        ppu_event();
    resched();
}

void gb_frame(int draw)
{
    static U8 pad;
    /* While the screen is off no blank comes, and the first one after it is late */
    int32_t t, limit = io[0x40] & 0x80 ? 78000 : 70224;

    drawing = draw;
    frame_done = 0;
    gb_audio_count = 0;
    if (gb_pad & ~pad)
        irq |= 16;
    pad = gb_pad;
    while (!frame_done) {
        int pending;

        if (clk >= ev_next)
            events();
        if (clk >= limit)
            break;
        if (ei) { /* takes effect after the next instruction */
            ei = 0;
            ime = 1;
            stop = clk;
            cpu_run();
            continue;
        }
        pending = ie & irq & 31;
        if (pending) {
            halted = 0;
            if (ime) {
                interrupt(pending);
                continue;
            }
        }
        stop = ev_next < limit ? ev_next : limit;
        if (halted)
            clk = stop > clk ? (stop + 3) & ~3 : clk + 4;
        else
            cpu_run();
    }
    apu_sync();
    timer_sync();
    t = clk;
    if (gb_has_clock) {
        clock_dots += t;
        for (; clock_dots >= 4194304; clock_dots -= 4194304)
            clock_run(1);
    }
    /* Count from 0 again */
    clk = 0;
    timer_at -= t, apu_clk -= t, fs_next -= t, line_start -= t, draw_start -= t;
    if (ppu_due != FAR) ppu_due -= t;
    if (serial_due != FAR) serial_due -= t;
    timer_plan();
}

int gb_load(const uint8_t *data, size_t size)
{
    static const U8 logo[8] = {0xCE, 0xED, 0x66, 0x66, 0xCC, 0x0D, 0x00, 0x0B};
    static const int ram_sizes[6] = {0, 0x800, 0x2000, 0x8000, 0x20000, 0x10000};
    U8 sum_header = 0;
    int t;

    if (size % 0x4000 == 0x200) { /* a copier's header */
        data += 0x200;
        size -= 0x200;
    }
    if (size < 0x8000)
        return GB_ERR_FORMAT;
    for (t = 0x134; t < 0x14D; t++)
        sum_header -= data[t] + 1;
    if (memcmp(data + 0x104, logo, sizeof(logo)) && sum_header != data[0x14D])
        return GB_ERR_FORMAT;
    rom = data;
    rom_banks = size / 0x4000;
    gb_type = t = data[0x147];
    gb_is_color = data[0x143] >> 7;
    gb_ram_size = data[0x149] < 6 ? ram_sizes[data[0x149]] : 0;
    gb_has_clock = t == 0x0F || t == 0x10;
    gb_battery = t == 3 || t == 6 || t == 9 || t == 0x0F || t == 0x10 || t == 0x13 || t == 0x1B || t == 0x1E || t == 0xFF;
    if (t == 0 || t == 8 || t == 9) mbc = MBC0;
    else if (t >= 1 && t <= 3) mbc = MBC1;
    else if (t == 5 || t == 6) mbc = MBC2, gb_ram_size = 512;
    else if (t >= 0x0F && t <= 0x13) mbc = MBC3;
    else if (t >= 0x19 && t <= 0x1E) mbc = MBC5;
    else if (t == 0xFF) mbc = HUC1;
    else return GB_ERR_MAPPER;
    if (gb_battery && !gb_ram_size && !gb_has_clock)
        gb_battery = 0;
    /* A few 1 MB collections are wired differently; they have a second title screen a quarter of the way in */
    multicart = mbc == MBC1 && size == 0x100000 && !memcmp(data + 0x40104, data + 0x104, 0x30);
    memset(gb_ram, 0xFF, sizeof(gb_ram));
    memset(clock_reg, 0, sizeof(clock_reg));
    if (!samp_step)
        gb_set_sample_rate(48000);
    tables();
    gb_reset();
    return GB_OK;
}

void gb_reset(void)
{
    static const U8 sound[] = {0x80, 0xBF, 0xF3, 0xFF, 0xBF, 0xFF, 0x3F, 0x00, 0xFF, 0xBF, 0x7F, 0xFF, 0x9F, 0xFF, 0xBF, 0xFF, 0xFF, 0x00, 0x00, 0xBF, 0x77, 0xF3};
    static const U8 wave[2][2] = {{0x84, 0x40}, {0x00, 0xFF}};

    memset(vram, 0, sizeof(vram));
    memset(wram, 0, sizeof(wram));
    memset(hram, 0, sizeof(hram));
    memset(oam, 0, sizeof(oam));
    memset(io, 0, sizeof(io));
    memset(ch, 0, sizeof(ch));
    memset(wmap, 0, sizeof(wmap));
    memset(rmap, 0, sizeof(rmap));
    memset(pal_ram, 0xFF, sizeof(pal_ram));
    memcpy(io + 0x10, sound, sizeof(sound));
    for (int i = 0; i < 16; i++)
        io[0x30 + i] = wave[gb_is_color][i & 1];
    R.a = gb_is_color ? 0x11 : 0x01;
    R.f = gb_is_color ? 0x80 : 0xB0;
    R.bc = gb_is_color ? 0x0000 : 0x0013;
    R.de = gb_is_color ? 0xFF56 : 0x00D8;
    R.hl = gb_is_color ? 0x000D : 0x014D;
    R.sp = 0xFFFE;
    R.pc = 0x100;
    clk = timer_at = apu_clk = 0;
    speed = ime = ei = halted = halt_bug = 0;
    ie = 0;
    irq = 1;
    tima = 0;
    divider = gb_is_color ? 0x1E9C : 0xABC8;
    bank_lo = mbc == MBC5 || mbc == MBC1 || mbc == HUC1;
    bank_hi = ram_on = mbc1_mode = 0;
    hdma_left = 0;
    io[0x55] = 0xFF;
    sprites_height = 0;
    stat_line = 0;
    sweep_on = sweep_cnt = sweep_neg = 0;
    lfsr = 0x7FFF;
    fs_step = 0;
    fs_next = 8192 - (divider & 8191);
    samp_left = 1;
    samp_frac = 0;
    memset(sum, 0, sizeof(sum));
    memset(cap, 0, sizeof(cap));
    apu_on = 1;
    ch[0].on = ch[0].dac = 1;
    ch[0].cnt = ch[1].cnt = ch[2].cnt = ch[3].cnt = 4;
    serial_due = FAR;
    io[0x40] = 0x91;
    io[0x47] = 0xFC;
    io[0x48] = io[0x49] = 0xFF;
    ly = 0;
    win_on = win_y = 0;
    line_start = 0;
    refresh();
    begin_line();
    map_cart();
    map_ram();
    timer_plan();
    clear_screen();
}

static void put32(U8 *p, U32 v) { for (int i = 0; i < 4; i++) p[i] = v >> (i * 8); }
static U32 get32(const U8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (U32)p[3] << 24; }

void gb_clock_save(uint8_t out[GB_CLOCK_SIZE], int64_t now)
{
    for (int i = 0; i < 5; i++) {
        put32(out + i * 4, clock_reg[i]);
        put32(out + 20 + i * 4, clock_latch[i]);
    }
    put32(out + 40, now);
    put32(out + 44, now >> 32);
}
void gb_clock_load(const uint8_t in[GB_CLOCK_SIZE], int64_t now)
{
    int64_t then;

    for (int i = 0; i < 5; i++) {
        clock_reg[i] = get32(in + i * 4);
        clock_latch[i] = get32(in + 20 + i * 4);
    }
    then = (int64_t)((U64)get32(in + 44) << 32 | get32(in + 40));
    if (then > 0) /* 0: saved by a console whose clock could not be read */
        clock_run(now - then);
}