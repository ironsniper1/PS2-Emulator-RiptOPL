/* NES core: 6502 CPU, scanline PPU, APU and the common cartridge mappers.
 *
 * Time is counted in PPU dots (3 per CPU cycle) from the start of the current frame. Each scanline is drawn
 * when it begins; the CPU then runs up to the points inside the line where the PPU does something visible
 * to a game: sprite-0 hit, the scroll reload at dot 257 and the MMC3 counter at dot 260. */
#include "nes.h"
#include <string.h>

typedef uint8_t U8;
typedef uint16_t U16;
typedef uint32_t U32;
typedef uint64_t U64;
#define FAST static inline __attribute__((always_inline))

uint8_t nes_fb[NES_H][NES_W] __attribute__((aligned(64)));
uint8_t nes_pad[2];
int16_t nes_audio[NES_AUDIO_MAX] __attribute__((aligned(64)));
int nes_audio_count;
uint8_t nes_wram[0x2000];
int nes_battery, nes_wram_dirty, nes_mapper;

const uint8_t nes_palette[64][3] = {
    {84, 84, 84}, {0, 30, 116}, {8, 16, 144}, {48, 0, 136}, {68, 0, 100}, {92, 0, 48}, {84, 4, 0}, {60, 24, 0},
    {32, 42, 0}, {8, 58, 0}, {0, 64, 0}, {0, 60, 0}, {0, 50, 60}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0},
    {152, 150, 152}, {8, 76, 196}, {48, 50, 236}, {92, 30, 228}, {136, 20, 176}, {160, 20, 100}, {152, 34, 32}, {120, 60, 0},
    {84, 90, 0}, {40, 114, 0}, {8, 124, 0}, {0, 118, 40}, {0, 102, 120}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0},
    {236, 238, 236}, {76, 154, 236}, {120, 124, 236}, {176, 98, 236}, {228, 84, 236}, {236, 88, 180}, {236, 106, 100}, {212, 136, 32},
    {160, 170, 0}, {116, 196, 0}, {76, 208, 32}, {56, 204, 108}, {56, 180, 204}, {60, 60, 60}, {0, 0, 0}, {0, 0, 0},
    {236, 238, 236}, {168, 204, 236}, {188, 188, 236}, {212, 178, 236}, {236, 174, 236}, {236, 174, 212}, {236, 180, 176}, {228, 196, 144},
    {204, 210, 120}, {180, 222, 120}, {168, 226, 144}, {152, 226, 180}, {160, 214, 228}, {160, 162, 160}, {0, 0, 0}, {0, 0, 0},
};

#define LINE_DOTS  341
#define FRAME_DOTS (262 * LINE_DOTS)

/* ---- working memory ----
 * What is used all the time. On the PS2 it lives in the scratchpad, 16 KB that are as fast as the data cache and never
 * miss: spread over main memory, some of it could share a place in the 8 KB cache and slow a game to half its speed. */
typedef struct
{
    U8 start, loop, konst, vol, div, decay; /* envelope */
    U8 enabled, halt, len;
} Env;
typedef struct
{
    Env e;
    U8 duty, pos, sw_en, sw_period, sw_neg, sw_shift, sw_div, sw_reload, ones;
    U16 timer;
    int cnt;
} Pulse;

typedef struct
{
    U8 ram[0x800];
    U64 wide[256]; /* one bitplane byte -> eight bytes, FF for a set bit */
    U64 line[34];
    U64 backdrop, mix[4][3];
    U8 solid[40], oam[256], pal[32];
    const U8 *prg[4];
    U8 *chr[8], *nt[4];
    int32_t clk; /* dots since the start of the frame */

    U8 ppu_ctrl, ppu_mask, ppu_status, ppu_latch, oam_addr, ppu_buf, ppu_w, ppu_x;
    U16 ppu_v, ppu_t;
    U8 nmi_pending, irq_mapper, irq_frame, fc_mode5, fc_inhibit;
    U8 pad_shift[2], pad_strobe;
    int mix_grey, sprites_height;

    Pulse pulse[2];
    struct
    {
        U8 enabled, halt, len, linear, reload_val, reload, pos;
        U16 timer;
        int cnt;
    } tri;
    struct
    {
        Env e;
        U8 mode;
        U16 lfsr;
        int period, cnt;
    } noise;
    struct
    {
        U8 irq_en, loop, level, shift, bits, buffer, has_buffer, silent, irq;
        U16 addr, cur;
        int len, left, period, cnt;
    } dmc;
    int fc_time, fc_step;
    int32_t apu_clk;
    int samp_acc, samp_cycles;
    int32_t samp_sum, hp_acc;

    U8 cycles_of[256];
    U8 line_count[NES_H], line_sprites[NES_H][8];
} Hot;

#ifdef _EE
#define hot (*(Hot *)0x70000000)
_Static_assert(sizeof(Hot) <= 0x4000, "larger than the scratchpad");
#else
static Hot hot;
#endif
#define ram            hot.ram
#define wide           hot.wide
#define line           hot.line
#define backdrop       hot.backdrop
#define mix            hot.mix
#define solid          hot.solid
#define oam            hot.oam
#define pal            hot.pal
#define prg            hot.prg
#define chr            hot.chr
#define nt             hot.nt
#define clk            hot.clk
#define ppu_ctrl       hot.ppu_ctrl
#define ppu_mask       hot.ppu_mask
#define ppu_status     hot.ppu_status
#define ppu_latch      hot.ppu_latch
#define oam_addr       hot.oam_addr
#define ppu_buf        hot.ppu_buf
#define ppu_w          hot.ppu_w
#define ppu_x          hot.ppu_x
#define ppu_v          hot.ppu_v
#define ppu_t          hot.ppu_t
#define nmi_pending    hot.nmi_pending
#define irq_mapper     hot.irq_mapper
#define irq_frame      hot.irq_frame
#define fc_mode5       hot.fc_mode5
#define fc_inhibit     hot.fc_inhibit
#define pad_shift      hot.pad_shift
#define pad_strobe     hot.pad_strobe
#define mix_grey       hot.mix_grey
#define sprites_height hot.sprites_height
#define pulse          hot.pulse
#define tri            hot.tri
#define noise          hot.noise
#define dmc            hot.dmc
#define fc_time        hot.fc_time
#define fc_step        hot.fc_step
#define apu_clk        hot.apu_clk
#define samp_acc       hot.samp_acc
#define samp_cycles    hot.samp_cycles
#define samp_sum       hot.samp_sum
#define hp_acc         hot.hp_acc
#define cycles_of      hot.cycles_of
#define line_count     hot.line_count
#define line_sprites   hot.line_sprites


/* ---- cartridge ---- */
static const U8 *prg_rom, *chr_rom;
static int prg_banks8, chr_banks1; /* sizes in 8 KB and 1 KB banks */
static U8 chr_ram[0x2000];
static int chr_is_ram, four_screen;
static U8 ciram[0x1000];

enum { MIRROR_H, MIRROR_V, MIRROR_A, MIRROR_B };

static U8 m1_shift, m1_count, m1_ctrl, m1_chr0, m1_chr1, m1_prg;
static U8 m3_sel, m3_reg[8], m3_latch, m3_counter, m3_reload, m3_enable;

static void set_prg8(int slot, int bank)
{
    bank %= prg_banks8;
    if (bank < 0)
        bank += prg_banks8;
    prg[slot] = prg_rom + bank * 0x2000;
}
static void set_prg16(int slot, int bank)
{
    set_prg8(slot * 2, bank * 2);
    set_prg8(slot * 2 + 1, bank * 2 + 1);
}
static void set_prg32(int bank)
{
    set_prg16(0, bank * 2);
    set_prg16(1, bank * 2 + 1);
}
static void set_chr1(int slot, int bank)
{
    chr[slot] = chr_is_ram ? chr_ram + (bank & 7) * 0x400 : (U8 *)chr_rom + (bank % chr_banks1) * 0x400;
}
static void set_chr4(int slot, int bank)
{
    for (int i = 0; i < 4; i++)
        set_chr1(slot * 4 + i, bank * 4 + i);
}
static void set_chr8(int bank)
{
    set_chr4(0, bank * 2);
    set_chr4(1, bank * 2 + 1);
}
static void set_mirror(int m)
{
    static const U8 map[4][4] = {{0, 0, 1, 1}, {0, 1, 0, 1}, {0, 0, 0, 0}, {1, 1, 1, 1}};
    for (int i = 0; i < 4; i++)
        nt[i] = ciram + (four_screen ? i : map[m][i]) * 0x400;
}

static void mmc1_sync(void)
{
    static const U8 mir[4] = {MIRROR_A, MIRROR_B, MIRROR_V, MIRROR_H};
    /* 512 KB boards (SUROM) take the top PRG bit from the CHR register */
    int outer = prg_banks8 > 32 ? (m1_chr0 & 0x10) : 0, bank = m1_prg & 15;

    set_mirror(mir[m1_ctrl & 3]);
    switch ((m1_ctrl >> 2) & 3) {
        case 2:
            set_prg16(0, outer);
            set_prg16(1, outer | bank);
            break;
        case 3:
            set_prg16(0, outer | bank);
            set_prg16(1, prg_banks8 > 32 ? (outer | 15) : prg_banks8 / 2 - 1);
            break;
        default:
            set_prg32((outer | bank) >> 1);
    }
    if (m1_ctrl & 0x10) {
        set_chr4(0, m1_chr0);
        set_chr4(1, m1_chr1);
    } else
        set_chr8(m1_chr0 >> 1);
}

static void mmc3_sync(void)
{
    int flip = (m3_sel & 0x80) ? 4 : 0, swap = (m3_sel & 0x40) ? 2 : 0;

    set_chr1(0 ^ flip, m3_reg[0] & 0xFE);
    set_chr1(1 ^ flip, m3_reg[0] | 1);
    set_chr1(2 ^ flip, m3_reg[1] & 0xFE);
    set_chr1(3 ^ flip, m3_reg[1] | 1);
    for (int i = 0; i < 4; i++)
        set_chr1((4 + i) ^ flip, m3_reg[2 + i]);
    set_prg8(0 ^ swap, m3_reg[6] & 63);
    set_prg8(1, m3_reg[7] & 63);
    set_prg8(2 ^ swap, prg_banks8 - 2);
    set_prg8(3, prg_banks8 - 1);
}

static void mmc3_clock(void)
{
    if (m3_counter == 0 || m3_reload) {
        m3_counter = m3_latch;
        m3_reload = 0;
    } else
        m3_counter--;
    if (m3_counter == 0 && m3_enable)
        irq_mapper = 1;
}

static void mapper_write(U16 a, U8 v)
{
    switch (nes_mapper) {
        case 1:
            if (v & 0x80) {
                m1_shift = m1_count = 0;
                m1_ctrl |= 0x0C;
                mmc1_sync();
                break;
            }
            m1_shift |= (v & 1) << m1_count;
            if (++m1_count == 5) {
                switch ((a >> 13) & 3) {
                    case 0: m1_ctrl = m1_shift; break;
                    case 1: m1_chr0 = m1_shift; break;
                    case 2: m1_chr1 = m1_shift; break;
                    case 3: m1_prg = m1_shift; break;
                }
                m1_shift = m1_count = 0;
                mmc1_sync();
            }
            break;
        case 2: set_prg16(0, v); break;
        case 3: set_chr8(v); break;
        case 4:
            switch (a & 0xE001) {
                case 0x8000: m3_sel = v; mmc3_sync(); break;
                case 0x8001: m3_reg[m3_sel & 7] = v; mmc3_sync(); break;
                case 0xA000: set_mirror((v & 1) ? MIRROR_H : MIRROR_V); break;
                case 0xC000: m3_latch = v; break;
                case 0xC001: m3_counter = 0; m3_reload = 1; break;
                case 0xE000: m3_enable = 0; irq_mapper = 0; break;
                case 0xE001: m3_enable = 1; break;
            }
            break;
        case 7:
            set_prg32(v & 7);
            set_mirror((v & 0x10) ? MIRROR_B : MIRROR_A);
            break;
        case 11:
            set_prg32(v & 3);
            set_chr8(v >> 4);
            break;
        case 66:
            set_prg32((v >> 4) & 3);
            set_chr8(v & 3);
            break;
        case 71:
            if (a >= 0xC000)
                set_prg16(0, v & 15);
            break;
    }
}

/* ---- APU ---- */
static int samp_step = 38182; /* 1/1024 CPU cycles per sample */

static const U8 len_table[32] = {10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
                                 12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
static const U8 duty_bits[4] = {0x02, 0x06, 0x1E, 0xF9}; /* bit n = output at step n */
static const U16 noise_period[16] = {4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068};
static const U16 dmc_period[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54};

static U8 cpu_read(U16 a);

void nes_set_sample_rate(int hz)
{
    samp_step = (int)(1789773LL * 1024 / hz);
}

static void env_clock(Env *e)
{
    if (e->start) {
        e->start = 0;
        e->decay = 15;
        e->div = e->vol;
    } else if (e->div == 0) {
        e->div = e->vol;
        if (e->decay)
            e->decay--;
        else if (e->loop)
            e->decay = 15;
    } else
        e->div--;
}
static int pulse_target(const Pulse *p)
{
    int d = p->timer >> p->sw_shift;
    return p->sw_neg ? p->timer - d - p->ones : p->timer + d;
}
static void quarter_frame(void)
{
    env_clock(&pulse[0].e);
    env_clock(&pulse[1].e);
    env_clock(&noise.e);
    if (tri.reload)
        tri.linear = tri.reload_val;
    else if (tri.linear)
        tri.linear--;
    if (!tri.halt)
        tri.reload = 0;
}
static void half_frame(void)
{
    for (int i = 0; i < 2; i++) {
        Pulse *p = &pulse[i];
        int t = pulse_target(p);
        if (p->e.len && !p->e.halt)
            p->e.len--;
        if (p->sw_div == 0 && p->sw_en && p->sw_shift && p->timer >= 8 && t <= 0x7FF)
            p->timer = t < 0 ? 0 : t;
        if (p->sw_div == 0 || p->sw_reload) {
            p->sw_div = p->sw_period;
            p->sw_reload = 0;
        } else
            p->sw_div--;
    }
    if (noise.e.len && !noise.e.halt)
        noise.e.len--;
    if (tri.len && !tri.halt)
        tri.len--;
}

/* What each channel adds up to over the next n cycles. Most calls end before the channel's next step. */
static int pulse_level(const Pulse *p)
{
    if (!p->e.len || p->timer < 8 || pulse_target(p) > 0x7FF)
        return 0;
    return p->e.konst ? p->e.vol : p->e.decay;
}
FAST int pulse_run(Pulse *p, int n, int vol)
{
    int sum = 0;

    while (n >= p->cnt) {
        if ((duty_bits[p->duty] >> p->pos) & 1)
            sum += vol * p->cnt;
        n -= p->cnt;
        p->cnt = (p->timer + 1) * 2;
        p->pos = (p->pos + 1) & 7;
    }
    p->cnt -= n;
    return (duty_bits[p->duty] >> p->pos) & 1 ? sum + vol * n : sum;
}
#define TRI_OUT (tri.pos < 16 ? 15 - tri.pos : tri.pos - 16)
FAST int tri_run(int n)
{
    int sum = 0;

    if (!tri.len || !tri.linear || tri.timer < 2) /* below 2 it is far above hearing: hold the level */
        return TRI_OUT * n;
    while (n >= tri.cnt) {
        sum += TRI_OUT * tri.cnt;
        n -= tri.cnt;
        tri.cnt = tri.timer + 1;
        tri.pos = (tri.pos + 1) & 31;
    }
    tri.cnt -= n;
    return sum + TRI_OUT * n;
}
FAST int noise_run(int n, int vol)
{
    int sum = 0;

    if (!noise.e.len) /* silent, and at its shortest period costly: leave the generator where it is */
        return 0;
    while (n >= noise.cnt) {
        int fb = (noise.lfsr ^ (noise.lfsr >> (noise.mode ? 6 : 1))) & 1;
        if (!(noise.lfsr & 1))
            sum += vol * noise.cnt;
        n -= noise.cnt;
        noise.lfsr = (noise.lfsr >> 1) | (fb << 14);
        noise.cnt = noise.period;
    }
    noise.cnt -= n;
    return noise.lfsr & 1 ? sum : sum + vol * n;
}
static void dmc_fetch(void)
{
    if (dmc.has_buffer || !dmc.left)
        return;
    dmc.buffer = cpu_read(dmc.cur);
    dmc.has_buffer = 1;
    dmc.cur = dmc.cur == 0xFFFF ? 0x8000 : dmc.cur + 1;
    if (--dmc.left == 0) {
        if (dmc.loop) {
            dmc.cur = dmc.addr;
            dmc.left = dmc.len;
        } else if (dmc.irq_en)
            dmc.irq = 1;
    }
}
static void dmc_step(void)
{
    dmc.cnt = dmc.period;
    if (!dmc.silent) {
        if (dmc.shift & 1) {
            if (dmc.level <= 125)
                dmc.level += 2;
        } else if (dmc.level >= 2)
            dmc.level -= 2;
    }
    dmc.shift >>= 1;
    if (--dmc.bits == 0) {
        dmc.bits = 8;
        dmc.silent = !dmc.has_buffer;
        if (dmc.has_buffer) {
            dmc.shift = dmc.buffer;
            dmc.has_buffer = 0;
            dmc_fetch();
        }
    }
}
FAST int dmc_run(int n)
{
    int sum = 0;

    while (n >= dmc.cnt) {
        sum += dmc.level * dmc.cnt;
        n -= dmc.cnt;
        dmc_step();
    }
    dmc.cnt -= n;
    return sum + dmc.level * n;
}

/* Bring the APU up to the CPU's time */
static void apu_sync(void)
{
    static const int seq[2][4] = {{7457, 14913, 22371, 29829}, {7457, 14913, 22371, 37281}};
    int cycles = (clk - apu_clk) / 3, p0 = pulse_level(&pulse[0]), p1 = pulse_level(&pulse[1]);
    int nv = noise.e.konst ? noise.e.vol : noise.e.decay;

    apu_clk += cycles * 3;
    while (cycles > 0) {
        int n = (samp_step - samp_acc + 1023) >> 10, to_step = seq[fc_mode5][fc_step] - fc_time;
        if (n > cycles)
            n = cycles;
        if (n > to_step)
            n = to_step;
        /* linear mix, weights x100000 */
        samp_sum += (pulse_run(&pulse[0], n, p0) + pulse_run(&pulse[1], n, p1)) * 752 + tri_run(n) * 851 + noise_run(n, nv) * 494 + dmc_run(n) * 335;
        samp_cycles += n;
        samp_acc += n << 10;
        cycles -= n;
        if (samp_acc >= samp_step) {
            int32_t s = samp_sum * 3 / (samp_cycles * 10), out;
            hp_acc += s - (hp_acc >> 8); /* removes the constant offset */
            out = s - (hp_acc >> 8);
            if (nes_audio_count < NES_AUDIO_MAX)
                nes_audio[nes_audio_count++] = out > 32767 ? 32767 : out < -32768 ? -32768 : out;
            samp_acc -= samp_step;
            samp_sum = samp_cycles = 0;
        }
        fc_time += n;
        if (fc_time >= seq[fc_mode5][fc_step]) {
            quarter_frame();
            if (fc_step & 1)
                half_frame();
            p0 = pulse_level(&pulse[0]);
            p1 = pulse_level(&pulse[1]);
            nv = noise.e.konst ? noise.e.vol : noise.e.decay;
            if (++fc_step == 4) {
                fc_step = 0;
                fc_time = -1;
                if (!fc_mode5 && !fc_inhibit)
                    irq_frame = 1;
            }
        }
    }
}

static void env_write(Env *e, U8 v)
{
    e->loop = e->halt = (v >> 5) & 1;
    e->konst = (v >> 4) & 1;
    e->vol = v & 15;
}
static void apu_write(U16 a, U8 v)
{
    Pulse *p = &pulse[(a >> 2) & 1];

    apu_sync();
    switch (a) {
        case 0x4000: case 0x4004:
            p->duty = v >> 6;
            env_write(&p->e, v);
            break;
        case 0x4001: case 0x4005:
            p->sw_en = v >> 7;
            p->sw_period = (v >> 4) & 7;
            p->sw_neg = (v >> 3) & 1;
            p->sw_shift = v & 7;
            p->sw_reload = 1;
            break;
        case 0x4002: case 0x4006: p->timer = (p->timer & 0x700) | v; break;
        case 0x4003: case 0x4007:
            p->timer = (p->timer & 0xFF) | ((v & 7) << 8);
            if (p->e.enabled)
                p->e.len = len_table[v >> 3];
            p->pos = 0;
            p->e.start = 1;
            break;
        case 0x4008:
            tri.halt = v >> 7;
            tri.reload_val = v & 0x7F;
            break;
        case 0x400A: tri.timer = (tri.timer & 0x700) | v; break;
        case 0x400B:
            tri.timer = (tri.timer & 0xFF) | ((v & 7) << 8);
            if (tri.enabled)
                tri.len = len_table[v >> 3];
            tri.reload = 1;
            break;
        case 0x400C: env_write(&noise.e, v); break;
        case 0x400E:
            noise.mode = v >> 7;
            noise.period = noise_period[v & 15];
            break;
        case 0x400F:
            if (noise.e.enabled)
                noise.e.len = len_table[v >> 3];
            noise.e.start = 1;
            break;
        case 0x4010:
            dmc.irq_en = v >> 7;
            dmc.loop = (v >> 6) & 1;
            dmc.period = dmc_period[v & 15];
            if (!dmc.irq_en)
                dmc.irq = 0;
            break;
        case 0x4011: dmc.level = v & 0x7F; break;
        case 0x4012: dmc.addr = 0xC000 + v * 64; break;
        case 0x4013: dmc.len = v * 16 + 1; break;
        case 0x4015:
            for (int i = 0; i < 2; i++)
                if (!(pulse[i].e.enabled = (v >> i) & 1))
                    pulse[i].e.len = 0;
            if (!(tri.enabled = (v >> 2) & 1))
                tri.len = 0;
            if (!(noise.e.enabled = (v >> 3) & 1))
                noise.e.len = 0;
            dmc.irq = 0;
            if (!(v & 16))
                dmc.left = 0;
            else if (!dmc.left) {
                dmc.cur = dmc.addr;
                dmc.left = dmc.len;
                dmc_fetch();
            }
            break;
        case 0x4017:
            fc_mode5 = v >> 7;
            fc_inhibit = (v >> 6) & 1;
            fc_time = fc_step = 0;
            if (fc_inhibit)
                irq_frame = 0;
            if (fc_mode5) {
                quarter_frame();
                half_frame();
            }
            break;
    }
}
static U8 apu_status(void)
{
    U8 r;
    apu_sync();
    r = (pulse[0].e.len > 0) | (pulse[1].e.len > 0) << 1 | (tri.len > 0) << 2 | (noise.e.len > 0) << 3 | (dmc.left > 0) << 4 |
        irq_frame << 6 | dmc.irq << 7;
    irq_frame = 0;
    return r;
}

/* ---- PPU ---- */
static void ppu_tables(void)
{
    for (int i = 0; i < 256; i++) {
        U8 a[8];
        for (int k = 0; k < 8; k++)
            a[k] = (i >> (7 - k)) & 1 ? 0xFF : 0;
        memcpy(&wide[i], a, 8);
    }
}

/* The colours of the background, as eight equal bytes to mix with the masks in wide[]: a pixel is
 * backdrop ^ (low & mix[p][0]) ^ (high & mix[p][1]) ^ (low & high & mix[p][2]). mix_grey is the mask they were made
 * with, or 0 when a colour has changed. */
static void make_mix(int grey)
{
    const U64 all = 0x0101010101010101ULL;
    mix_grey = grey;
    backdrop = all * (pal[0] & grey);
    for (int p = 0; p < 4; p++) {
        U64 c[4];
        for (int i = 1; i < 4; i++)
            c[i] = backdrop ^ all * (pal[p * 4 + i] & grey);
        mix[p][0] = c[1];
        mix[p][1] = c[2];
        mix[p][2] = c[1] ^ c[2] ^ c[3];
    }
}

/* line_sprites: the first 8 sprites of every line, line_count: how many there are, 9 for more than 8. sprites_height is
 * what they were made for, or 0 when sprites have changed. */
static void find_sprites(int height)
{
    sprites_height = height;
    memset(line_count, 0, sizeof(line_count));
    for (int i = 0; i < 64; i++)
        for (int y = oam[i * 4] + 1, end = y + height; y < end && y < NES_H; y++) {
            int n = line_count[y];
            if (n < 8)
                line_sprites[y][n] = i;
            if (n < 9)
                line_count[y] = n + 1;
        }
}

static U8 ppu_mem_read(U16 a)
{
    a &= 0x3FFF;
    if (a < 0x2000)
        return chr[a >> 10][a & 0x3FF];
    return nt[(a >> 10) & 3][a & 0x3FF];
}
static int pal_index(U16 a)
{
    a &= 31;
    return (a & 0x13) == 0x10 ? a & 15 : a;
}

static U8 ppu_read(int reg)
{
    U8 r = ppu_latch;

    switch (reg) {
        case 2:
            r = (ppu_status & 0xE0) | (ppu_latch & 0x1F);
            ppu_status &= 0x7F;
            ppu_w = 0;
            break;
        case 4: r = oam[oam_addr]; break;
        case 7:
            r = ppu_buf;
            ppu_buf = ppu_mem_read(ppu_v);
            if ((ppu_v & 0x3FFF) >= 0x3F00)
                r = pal[pal_index(ppu_v)];
            ppu_v = (ppu_v + ((ppu_ctrl & 4) ? 32 : 1)) & 0x7FFF;
            break;
    }
    return ppu_latch = r;
}
static void ppu_write(int reg, U8 v)
{
    ppu_latch = v;
    switch (reg) {
        case 0:
            if (!(ppu_ctrl & 0x80) && (v & 0x80) && (ppu_status & 0x80))
                nmi_pending = 1;
            ppu_ctrl = v;
            ppu_t = (ppu_t & ~0x0C00) | (v & 3) << 10;
            break;
        case 1: ppu_mask = v; break;
        case 3: oam_addr = v; break;
        case 4: oam[oam_addr++] = v; sprites_height = 0; break;
        case 5:
            if (!ppu_w) {
                ppu_t = (ppu_t & ~0x001F) | v >> 3;
                ppu_x = v & 7;
            } else
                ppu_t = (ppu_t & ~0x73E0) | (v & 7) << 12 | (v & 0xF8) << 2;
            ppu_w ^= 1;
            break;
        case 6:
            if (!ppu_w)
                ppu_t = (ppu_t & 0x00FF) | (v & 0x3F) << 8;
            else
                ppu_v = ppu_t = (ppu_t & 0x7F00) | v;
            ppu_w ^= 1;
            break;
        case 7: {
            U16 a = ppu_v & 0x3FFF;
            if (a >= 0x3F00)
                pal[pal_index(a)] = v & 0x3F, mix_grey = 0;
            else if (a >= 0x2000)
                nt[(a >> 10) & 3][a & 0x3FF] = v;
            else if (chr_is_ram)
                chr[a >> 10][a & 0x3FF] = v;
            ppu_v = (ppu_v + ((ppu_ctrl & 4) ? 32 : 1)) & 0x7FFF;
            break;
        }
    }
}

/* Draws line y and returns the x of the sprite-0 hit, or -1 */
static int render_line(int y, int draw)
{
    typedef struct { U64 v; } __attribute__((packed, may_alias)) Loose; /* eight pixels at any address */
    U8 *bg = (U8 *)line + ppu_x, *out = nes_fb[y]; /* solid: a bit for each pixel that is not backdrop */
    int height = (ppu_ctrl & 0x20) ? 16 : 8, grey = (ppu_mask & 1) ? 0x30 : 0x3F, hit = -1, n, zero;

    if (!(ppu_mask & 0x18)) {
        if (draw)
            memset(out, pal[(ppu_v & 0x3F00) == 0x3F00 ? pal_index(ppu_v) : 0] & grey, 256);
        return -1;
    }

    if (sprites_height != height)
        find_sprites(height);
    n = line_count[y];
    if (n > 8) {
        ppu_status |= 0x20;
        n = 8;
    }
    zero = n && line_sprites[y][0] == 0;
    if (!(ppu_mask & 0x10))
        n = zero = 0;
    if (!draw && !zero)
        return -1;
    if (mix_grey != grey)
        make_mix(grey);

    if (ppu_mask & 8) {
        const int row = ppu_v & 0x3E0, attrs = 0x3C0 | (row >> 4 & 0x38), down = row >> 4 & 4;
        const U8 *name = nt[(ppu_v >> 10) & 3], *patterns[4];
        const U64 back = backdrop;
        int x = ppu_v & 31;
        for (int i = 0; i < 4; i++)
            patterns[i] = chr[(ppu_ctrl & 0x10) >> 2 | i] + (ppu_v >> 12 & 7);
        for (int i = 0; i < 33; i++) {
            int tile = name[row | x];
            const U8 *c = patterns[tile >> 6] + (tile & 63) * 16;
            int lo = c[0], hi = c[8];
            solid[i] = lo | hi;
            if (lo | hi) {
                const U64 *m = mix[name[attrs | x >> 2] >> (down | (x & 2)) & 3];
                U64 l = wide[lo], h = wide[hi];
                line[i] = back ^ (l & m[0]) ^ (h & m[1]) ^ (l & h & m[2]);
            } else
                line[i] = back;
            if (++x == 32) {
                x = 0;
                name = nt[(ppu_v >> 10 & 3) ^ 1];
            }
        }
        if (!(ppu_mask & 2)) {
            memcpy(bg, &backdrop, 8);
            solid[0] &= ~(0xFF >> ppu_x);
            solid[1] &= 0xFF >> ppu_x;
        }
    } else {
        for (int i = 0; i < 33; i++)
            line[i] = backdrop;
        memset(solid, 0, sizeof(solid));
    }
    solid[33] = 0;
#define SOLID(x) ((solid[((x) + ppu_x) >> 3] << (((x) + ppu_x) & 7)) & 0x80)

    if (draw)
        for (int i = 0; i < 32; i++)
            ((U64 *)(void *)out)[i] = ((const Loose *)(const void *)bg)[i].v;

    /* From the last to the first, so that the first ends up on top, even one that is behind the background */
    for (int k = (draw ? n : 1) - 1; k >= 0; k--) {
        const U8 *o = &oam[line_sprites[y][k] * 4], *c, *colours = &pal[0x10 | (o[2] & 3) << 2];
        int row = y - o[0] - 1, tile, x = o[3], first = (ppu_mask & 4) ? 0 : 8, lo, hi;

        if (o[2] & 0x80)
            row = height - 1 - row;
        if (height == 16)
            tile = ((o[1] & 1) << 12) + ((o[1] & 0xFE) + (row >> 3)) * 16 + (row & 7);
        else
            tile = ((ppu_ctrl & 8) << 9) + o[1] * 16 + row;
        c = chr[tile >> 10] + (tile & 0x3FF);
        lo = c[0];
        hi = c[8];
        for (int i = 0; (lo | hi) && i < 8 && x + i < 256; i++) {
            int bit = (o[2] & 0x40) ? i : 7 - i, px = ((lo >> bit) & 1) | ((hi >> bit) & 1) << 1, sx = x + i, over;
            if (!px || sx < first)
                continue;
            over = SOLID(sx);
            if (over && k == 0 && zero && hit < 0 && sx < 255)
                hit = sx;
            if (draw)
                out[sx] = over && (o[2] & 0x20) ? bg[sx] : colours[px] & grey;
        }
    }
    return hit;
}

static void scroll_next_line(void)
{
    if ((ppu_v & 0x7000) != 0x7000)
        ppu_v += 0x1000;
    else {
        int y = (ppu_v >> 5) & 31;
        ppu_v &= ~0x7000;
        if (y == 29) {
            y = 0;
            ppu_v ^= 0x800;
        } else
            y = (y + 1) & 31;
        ppu_v = (ppu_v & ~0x03E0) | y << 5;
    }
}
static void scroll_reload_x(void) { ppu_v = (ppu_v & ~0x041F) | (ppu_t & 0x041F); }

/* ---- CPU ---- */
static U8 A, X, Y, S, P;
static U16 PC;

enum { FC = 1, FZ = 2, FI = 4, FD = 8, FB = 16, FU = 32, FV = 64, FN = 128 };

static U8 io_read(U16 a)
{
    if (a < 0x4000)
        return ppu_read(a & 7);
    if (a >= 0x6000)
        return nes_wram[a & 0x1FFF];
    if (a == 0x4015)
        return apu_status();
    if (a == 0x4016 || a == 0x4017) {
        int i = a & 1;
        U8 r;
        if (pad_strobe)
            pad_shift[i] = nes_pad[i];
        r = 0x40 | (pad_shift[i] & 1);
        pad_shift[i] = (pad_shift[i] >> 1) | 0x80;
        return r;
    }
    return a >> 8; /* open bus */
}
/* While it runs, the processor's registers are in a local copy: the compiler then keeps them in the PS2's own. */
typedef struct {
    U32 a, x, y, s, pc;
    U32 p;     /* V, I and D */
    U32 carry; /* 0 or 1 */
    U32 nz;    /* the last result: Z is set when the low 8 bits are 0, N when bit 7 or 8 is set */
    int32_t time;  /* clk */
    int look;  /* an interrupt may be due */
} Cpu;

static U8 rd(U16 a)
{
    if (a < 0x2000)
        return ram[a & 0x7FF];
    if (a & 0x8000)
        return prg[(a >> 13) & 3][a & 0x1FFF];
    return io_read(a);
}
static U8 cpu_read(U16 a) { return rd(a); }

static void io_write(U16 a, U8 v)
{
    if (a & 0x8000)
        mapper_write(a, v);
    else if (a >= 0x6000) {
        nes_wram[a & 0x1FFF] = v;
        nes_wram_dirty = 1;
    } else if (a < 0x4000)
        ppu_write(a & 7, v);
    else if (a == 0x4014) {
        for (int i = 0; i < 256; i++)
            oam[(U8)(oam_addr + i)] = rd(v << 8 | i);
        sprites_height = 0;
        clk += 513 * 3;
    } else if (a == 0x4016) {
        if (pad_strobe && !(v & 1)) {
            pad_shift[0] = nes_pad[0];
            pad_shift[1] = nes_pad[1];
        }
        pad_strobe = v & 1;
    } else if (a <= 0x4017)
        apu_write(a, v);
}
static void wr(U16 a, U8 v)
{
    if (a < 0x2000)
        ram[a & 0x7FF] = v;
    else
        io_write(a, v);
}
static __attribute__((noinline)) U8 slow_read(U16 a, int32_t *at)
{
    U8 v;
    clk = *at;
    v = rd(a);
    *at = clk;
    return v;
}
static __attribute__((noinline)) void slow_write(U16 a, U8 v, int32_t *at)
{
    clk = *at;
    io_write(a, v);
    *at = clk;
}
/* The same for the running processor. A register of the console can raise or clear interrupts. */
FAST U8 cpu_rd(Cpu *c, U32 a)
{
    int32_t at;
    U8 v;
    if (a < 0x2000)
        return ram[a & 0x7FF];
    if (a & 0x8000)
        return prg[(a >> 13) & 3][a & 0x1FFF];
    at = c->time;
    v = slow_read(a, &at);
    c->time = at;
    c->look = 1;
    return v;
}
/* The program itself: nearly always in the cartridge, so anything else is left to slow_read */
FAST U8 cpu_fetch(Cpu *c, U32 a)
{
    int32_t at;
    U8 v;
    if (__builtin_expect(a & 0x8000, 1))
        return prg[(a >> 13) & 3][a & 0x1FFF];
    at = c->time;
    v = slow_read(a, &at);
    c->time = at;
    c->look = 1;
    return v;
}
FAST void cpu_wr(Cpu *c, U32 a, U8 v)
{
    if (a < 0x2000)
        ram[a & 0x7FF] = v;
    else {
        int32_t at = c->time;
        slow_write(a, v, &at);
        c->time = at;
        c->look = 1;
    }
}

#define N_SET   (c->nz & 0x180)
#define Z_SET   (!(c->nz & 0xFF))

FAST U8 flags(const Cpu *c) { return c->p | c->carry | (Z_SET ? FZ : 0) | (N_SET ? FN : 0); }
FAST void set_flags(Cpu *c, U8 v)
{
    c->p = v & (FV | FI | FD);
    c->carry = v & FC;
    c->nz = ((v & FZ) ? 0 : 1) | (v & FN) << 1;
    c->look = 1;
}
FAST void cpu_load(Cpu *c)
{
    c->a = A, c->x = X, c->y = Y, c->s = S, c->pc = PC, c->time = clk;
    set_flags(c, P);
}
FAST void cpu_store(const Cpu *c)
{
    A = c->a, X = c->x, Y = c->y, S = c->s, PC = c->pc, clk = c->time;
    P = flags(c) | FU;
}

/* From here to the end of cpu_run these are the running copy */
#define A    c->a
#define X    c->x
#define Y    c->y
#define S    c->s
#define PC   c->pc
#define NEXT (PC = (PC + 1) & 0xFFFF, (PC - 1) & 0xFFFF)

#define PUSH(v) (ram[0x100 | S] = (U8)(v), S = (S - 1) & 0xFF)
#define POP()   (S = (S + 1) & 0xFF, ram[0x100 | S])
#define NZ(v)   (c->nz = (U8)(v))
#define CARRY(b) (c->carry = !!(b))
FAST void interrupt(Cpu *c, U16 vector, U8 pushed)
{
    PUSH(PC >> 8);
    PUSH(PC);
    PUSH(pushed);
    c->p |= FI;
    PC = rd(vector) | rd(vector + 1) << 8;
}

FAST void op_adc(Cpu *c, U8 m)
{
    U32 r = A + m + c->carry;
    c->carry = r >> 8;
    c->p = (c->p & ~FV) | ((~(A ^ m) & (A ^ r) & 0x80) >> 1);
    A = r & 0xFF;
    NZ(A);
}
FAST void op_sbc(Cpu *c, U8 m) { op_adc(c, m ^ 0xFF); }
FAST void op_cmp(Cpu *c, U8 r, U8 m) { U8 d = r - m; CARRY(r >= m); NZ(d); }
FAST void op_ora(Cpu *c, U8 m) { A |= m; NZ(A); }
FAST void op_and(Cpu *c, U8 m) { A &= m; NZ(A); }
FAST void op_eor(Cpu *c, U8 m) { A ^= m; NZ(A); }
FAST void op_lda(Cpu *c, U8 m) { A = m; NZ(A); }
FAST void op_cpa(Cpu *c, U8 m) { op_cmp(c, A, m); }
FAST U8 op_asl(Cpu *c, U8 m) { CARRY(m & 0x80); m <<= 1; NZ(m); return m; }
FAST U8 op_lsr(Cpu *c, U8 m) { CARRY(m & 1); m >>= 1; NZ(m); return m; }
FAST U8 op_rol(Cpu *c, U8 m) { U8 in = c->carry; CARRY(m & 0x80); m = m << 1 | in; NZ(m); return m; }
FAST U8 op_ror(Cpu *c, U8 m) { U8 in = c->carry; CARRY(m & 1); m = m >> 1 | in << 7; NZ(m); return m; }
FAST U8 op_inc(Cpu *c, U8 m) { m++; NZ(m); return m; }
FAST U8 op_dec(Cpu *c, U8 m) { m--; NZ(m); return m; }
/* unofficial read-modify-write pairs */
FAST U8 op_slo(Cpu *c, U8 m) { m = op_asl(c, m); op_ora(c, m); return m; }
FAST U8 op_rla(Cpu *c, U8 m) { m = op_rol(c, m); op_and(c, m); return m; }
FAST U8 op_sre(Cpu *c, U8 m) { m = op_lsr(c, m); op_eor(c, m); return m; }
FAST U8 op_rra(Cpu *c, U8 m) { m = op_ror(c, m); op_adc(c, m); return m; }
FAST U8 op_dcp(Cpu *c, U8 m) { m--; op_cmp(c, A, m); return m; }
FAST U8 op_isb(Cpu *c, U8 m) { m++; op_sbc(c, m); return m; }

static const U8 cycle_table[256] = {
    7, 6, 2, 8, 3, 3, 5, 5, 3, 2, 2, 2, 4, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,
    6, 6, 2, 8, 3, 3, 5, 5, 4, 2, 2, 2, 4, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,
    6, 6, 2, 8, 3, 3, 5, 5, 3, 2, 2, 2, 3, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,
    6, 6, 2, 8, 3, 3, 5, 5, 4, 2, 2, 2, 5, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,
    2, 6, 2, 6, 3, 3, 3, 3, 2, 2, 2, 2, 4, 4, 4, 4, 2, 6, 2, 6, 4, 4, 4, 4, 2, 5, 2, 5, 5, 5, 5, 5,
    2, 6, 2, 6, 3, 3, 3, 3, 2, 2, 2, 2, 4, 4, 4, 4, 2, 5, 2, 5, 4, 4, 4, 4, 2, 4, 2, 4, 4, 4, 4, 4,
    2, 6, 2, 8, 3, 3, 5, 5, 2, 2, 2, 2, 4, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,
    2, 6, 2, 8, 3, 3, 5, 5, 2, 2, 2, 2, 4, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,
};

/* Addressing modes: each yields the effective address */
FAST U16 a_abs(Cpu *c) { U16 a = cpu_fetch(c, PC) | cpu_fetch(c, (PC + 1) & 0xFFFF) << 8; PC = (PC + 2) & 0xFFFF; return a; }
FAST U16 a_izx(Cpu *c) { U8 z = cpu_fetch(c, NEXT) + X; return ram[z] | ram[(U8)(z + 1)] << 8; }
FAST U16 a_izy(Cpu *c) { U8 z = cpu_fetch(c, NEXT); return ram[z] | ram[(U8)(z + 1)] << 8; }
FAST U16 idx(U16 base, U8 i) { return base + i; }
/* indexed reads take one more cycle when they cross a page */
FAST U16 idx_r(Cpu *c, U16 base, U8 i) { U16 a = base + i; if ((a ^ base) & 0xFF00) c->time += 3; return a; }
#define ZP    cpu_fetch(c, NEXT)
#define ZPX   (U8)(cpu_fetch(c, NEXT) + X)
#define ZPY   (U8)(cpu_fetch(c, NEXT) + Y)
#define ABS   a_abs(c)
#define ABX   idx(a_abs(c), X)
#define ABY   idx(a_abs(c), Y)
#define ABX_R idx_r(c, a_abs(c), X)
#define ABY_R idx_r(c, a_abs(c), Y)
#define IZX   a_izx(c)
#define IZY   idx(a_izy(c), Y)
#define IZY_R idx_r(c, a_izy(c), Y)

#define ALU(base, op)                              \
    case base + 0x01: op(c, cpu_rd(c, IZX)); break;          \
    case base + 0x05: op(c, cpu_rd(c, ZP)); break;           \
    case base + 0x09: op(c, cpu_fetch(c, NEXT)); break;         \
    case base + 0x0D: op(c, cpu_rd(c, ABS)); break;          \
    case base + 0x11: op(c, cpu_rd(c, IZY_R)); break;        \
    case base + 0x15: op(c, cpu_rd(c, ZPX)); break;          \
    case base + 0x19: op(c, cpu_rd(c, ABY_R)); break;        \
    case base + 0x1D: op(c, cpu_rd(c, ABX_R)); break;
#define RMW(code, op, mode) case code: { U16 a = mode; cpu_wr(c, a, op(c, cpu_rd(c, a))); break; }
#define SHIFT(base, op)                            \
    RMW(base + 0x06, op, ZP) RMW(base + 0x0E, op, ABS) RMW(base + 0x16, op, ZPX) RMW(base + 0x1E, op, ABX)
#define COMBO(base, op)                            \
    RMW(base + 0x03, op, IZX) RMW(base + 0x07, op, ZP) RMW(base + 0x0F, op, ABS) RMW(base + 0x13, op, IZY) \
    RMW(base + 0x17, op, ZPX) RMW(base + 0x1B, op, ABY) RMW(base + 0x1F, op, ABX)
/* Most games wait for the next picture in a loop that reads one byte of RAM (or in a jump to itself). Nothing changes until
 * the next interrupt, so all rounds that would end before `until` are done at once. d is the branch, v the byte. */
#define WAIT_LOOP(again)                                                                   \
    if (__builtin_expect(d == -4 || d == -5, 0) && !c->look && (PC & 0x8000)) {            \
        U32 load = cpu_fetch(c, PC), at = cpu_fetch(c, PC + 1), step = d == -4 ? 18 : 21;  \
        if (d == -5)                                                                       \
            at |= cpu_fetch(c, PC + 2) << 8;                                               \
        if (load == (d == -4 ? 0xA5 : 0xAD) && at < 0x2000 && ((PC - d) ^ PC) < 0x100) {   \
            U8 v = ram[at & 0x7FF];                                                        \
            if (again && until - 1 - c->time >= (int32_t)step) {                           \
                c->time += (until - 1 - c->time) / (int32_t)step * (int32_t)step;          \
                A = v;                                                                     \
                NZ(v);                                                                     \
            }                                                                              \
        }                                                                                  \
    }
#define BRANCH(code, cond) BRANCH_OR_WAIT(code, cond, 0)
#define BRANCH_OR_WAIT(code, cond, again)                         \
    case code: {                                   \
        int8_t d = cpu_fetch(c, NEXT);                       \
        if (cond) {                                \
            U16 to = PC + d;                       \
c->time += ((to ^ PC) & 0xFF00) ? 6 : 3;   \
            PC = to;                               \
            WAIT_LOOP(again)                       \
        }                                          \
        break;                                     \
    }

static void cpu_run(int32_t until)
{
    Cpu now, *c = &now;

    cpu_load(c);
    while (c->time < until) {
        U8 op;

        if (c->look && nmi_pending) {
            nmi_pending = 0;
            interrupt(c, 0xFFFA, flags(c) | FU);
            c->time += 21;
            continue;
        }
        if (c->look && (irq_mapper | irq_frame | dmc.irq) && !(c->p & FI)) {
            interrupt(c, 0xFFFE, flags(c) | FU);
            c->time += 21;
            continue;
        }
        c->look = 0;
        op = cpu_fetch(c, NEXT);
        c->time += cycles_of[op] * 3;
        switch (op) {
            ALU(0x00, op_ora)
            ALU(0x20, op_and)
            ALU(0x40, op_eor)
            ALU(0x60, op_adc)
            ALU(0xA0, op_lda)
            ALU(0xC0, op_cpa)
            ALU(0xE0, op_sbc)
            case 0xEB: op_sbc(c, cpu_fetch(c, NEXT)); break;
            SHIFT(0x00, op_asl)
            SHIFT(0x20, op_rol)
            SHIFT(0x40, op_lsr)
            SHIFT(0x60, op_ror)
            SHIFT(0xC0, op_dec)
            SHIFT(0xE0, op_inc)
            COMBO(0x00, op_slo)
            COMBO(0x20, op_rla)
            COMBO(0x40, op_sre)
            COMBO(0x60, op_rra)
            COMBO(0xC0, op_dcp)
            COMBO(0xE0, op_isb)
            case 0x0A: A = op_asl(c, A); break;
            case 0x2A: A = op_rol(c, A); break;
            case 0x4A: A = op_lsr(c, A); break;
            case 0x6A: A = op_ror(c, A); break;

            BRANCH_OR_WAIT(0x10, !N_SET, !(v & 0x80))
            BRANCH_OR_WAIT(0x30, N_SET, (v & 0x80))
            BRANCH(0x50, !(c->p & FV))
            BRANCH(0x70, c->p & FV)
            BRANCH(0x90, !c->carry)
            BRANCH(0xB0, c->carry)
            BRANCH_OR_WAIT(0xD0, !Z_SET, v)
            BRANCH_OR_WAIT(0xF0, Z_SET, !v)

            case 0x81: cpu_wr(c, IZX, A); break;
            case 0x85: cpu_wr(c, ZP, A); break;
            case 0x8D: cpu_wr(c, ABS, A); break;
            case 0x91: cpu_wr(c, IZY, A); break;
            case 0x95: cpu_wr(c, ZPX, A); break;
            case 0x99: cpu_wr(c, ABY, A); break;
            case 0x9D: cpu_wr(c, ABX, A); break;
            case 0x84: cpu_wr(c, ZP, Y); break;
            case 0x8C: cpu_wr(c, ABS, Y); break;
            case 0x94: cpu_wr(c, ZPX, Y); break;
            case 0x86: cpu_wr(c, ZP, X); break;
            case 0x8E: cpu_wr(c, ABS, X); break;
            case 0x96: cpu_wr(c, ZPY, X); break;
            case 0x83: cpu_wr(c, IZX, A & X); break; /* SAX */
            case 0x87: cpu_wr(c, ZP, A & X); break;
            case 0x8F: cpu_wr(c, ABS, A & X); break;
            case 0x97: cpu_wr(c, ZPY, A & X); break;

            case 0xA2: X = cpu_fetch(c, NEXT); NZ(X); break;
            case 0xA6: X = cpu_rd(c, ZP); NZ(X); break;
            case 0xAE: X = cpu_rd(c, ABS); NZ(X); break;
            case 0xB6: X = cpu_rd(c, ZPY); NZ(X); break;
            case 0xBE: X = cpu_rd(c, ABY_R); NZ(X); break;
            case 0xA0: Y = cpu_fetch(c, NEXT); NZ(Y); break;
            case 0xA4: Y = cpu_rd(c, ZP); NZ(Y); break;
            case 0xAC: Y = cpu_rd(c, ABS); NZ(Y); break;
            case 0xB4: Y = cpu_rd(c, ZPX); NZ(Y); break;
            case 0xBC: Y = cpu_rd(c, ABX_R); NZ(Y); break;
            case 0xA3: A = X = cpu_rd(c, IZX); NZ(A); break; /* LAX */
            case 0xA7: A = X = cpu_rd(c, ZP); NZ(A); break;
            case 0xAB: A = X = cpu_fetch(c, NEXT); NZ(A); break;
            case 0xAF: A = X = cpu_rd(c, ABS); NZ(A); break;
            case 0xB3: A = X = cpu_rd(c, IZY_R); NZ(A); break;
            case 0xB7: A = X = cpu_rd(c, ZPY); NZ(A); break;
            case 0xBF: A = X = cpu_rd(c, ABY_R); NZ(A); break;

            case 0xE0: op_cmp(c, X, cpu_fetch(c, NEXT)); break;
            case 0xE4: op_cmp(c, X, cpu_rd(c, ZP)); break;
            case 0xEC: op_cmp(c, X, cpu_rd(c, ABS)); break;
            case 0xC0: op_cmp(c, Y, cpu_fetch(c, NEXT)); break;
            case 0xC4: op_cmp(c, Y, cpu_rd(c, ZP)); break;
            case 0xCC: op_cmp(c, Y, cpu_rd(c, ABS)); break;
            case 0x24: { U8 m = cpu_rd(c, ZP); c->p = (c->p & ~FV) | (m & FV); c->nz = ((A & m) ? 1 : 0) | (m & 0x80) << 1; break; }
            case 0x2C: { U8 m = cpu_rd(c, ABS); c->p = (c->p & ~FV) | (m & FV); c->nz = ((A & m) ? 1 : 0) | (m & 0x80) << 1; break; }

            case 0xAA: X = A; NZ(X); break;
            case 0xA8: Y = A; NZ(Y); break;
            case 0x8A: A = X; NZ(A); break;
            case 0x98: A = Y; NZ(A); break;
            case 0xBA: X = S; NZ(X); break;
            case 0x9A: S = X; break;
            case 0xE8: X = (X + 1) & 0xFF; NZ(X); break;
            case 0xC8: Y = (Y + 1) & 0xFF; NZ(Y); break;
            case 0xCA: X = (X - 1) & 0xFF; NZ(X); break;
            case 0x88: Y = (Y - 1) & 0xFF; NZ(Y); break;

            case 0x18: c->carry = 0; break;
            case 0x38: c->carry = 1; break;
            case 0x58: c->p &= ~FI; c->look = 1; break;
            case 0x78: c->p |= FI; break;
            case 0xB8: c->p &= ~FV; break;
            case 0xD8: c->p &= ~FD; break;
            case 0xF8: c->p |= FD; break;

            case 0x48: PUSH(A); break;
            case 0x68: A = POP(); NZ(A); break;
            case 0x08: PUSH(flags(c) | FB | FU); break;
            case 0x28: { U8 v = POP(); set_flags(c, v); break; }

            case 0x4C: {
                U32 from = PC - 1;
                PC = ABS;
                if (PC == from && !c->look && until - 1 - c->time >= 9)
                    c->time += (until - 1 - c->time) / 9 * 9;
                break;
            }
            case 0x6C: { /* the high byte is read from the same page */
                U16 a = ABS;
                PC = cpu_rd(c, a) | cpu_rd(c, (a & 0xFF00) | (U8)(a + 1)) << 8;
                break;
            }
            case 0x20: {
                U16 to = ABS, ret = PC - 1;
                PUSH(ret >> 8);
                PUSH(ret);
                PC = to;
                break;
            }
            case 0x60: PC = POP(); PC |= POP() << 8; PC = (PC + 1) & 0xFFFF; break;
            case 0x40: { U8 v = POP(); set_flags(c, v); PC = POP(); PC |= POP() << 8; break; }
            case 0x00: (void)NEXT; interrupt(c, 0xFFFE, flags(c) | FB | FU); break;

            case 0x0B: case 0x2B: op_and(c, cpu_fetch(c, NEXT)); CARRY(A & 0x80); break; /* ANC */
            case 0x4B: op_and(c, cpu_fetch(c, NEXT)); A = op_lsr(c, A); break;              /* ALR */
            case 0x6B:                                                      /* ARR */
                op_and(c, cpu_fetch(c, NEXT));
                A = A >> 1 | c->carry << 7;
                NZ(A);
                c->carry = (A >> 6) & 1;
                c->p = (c->p & ~FV) | (((A >> 6) ^ (A >> 5)) & 1) << 6;
                break;
            case 0xCB: { U8 m = cpu_fetch(c, NEXT), t = A & X; CARRY(t >= m); X = (t - m) & 0xFF; NZ(X); break; } /* AXS */

            case 0x80: case 0x82: case 0x89: case 0xC2: case 0xE2: (void)NEXT; break;
            case 0x04: case 0x44: case 0x64: case 0x14: case 0x34: case 0x54: case 0x74: case 0xD4: case 0xF4: (void)NEXT; break;
            case 0x0C: PC = (PC + 2) & 0xFFFF; break;
            case 0x1C: case 0x3C: case 0x5C: case 0x7C: case 0xDC: case 0xFC: (void)ABX_R; break;
            case 0xEA: case 0x1A: case 0x3A: case 0x5A: case 0x7A: case 0xDA: case 0xFA: break;
            /* The rest halt a real CPU (x2) or are unstable stores no game relies on */
            case 0x9B: case 0x9C: case 0x9E: case 0x9F: case 0xBB: PC = (PC + 2) & 0xFFFF; break;
            case 0x8B: case 0x93: (void)NEXT; break;
            default: PC = (PC - 1) & 0xFFFF; c->time = until; break;
        }
    }
    cpu_store(c);
}
#undef A
#undef X
#undef Y
#undef S
#undef PC

/* ---- machine ---- */
int nes_load(const uint8_t *rom, size_t size)
{
    size_t prg_size, chr_size, off = 16;
    int mapper;

    if (size < 16 || memcmp(rom, "NES\x1A", 4) != 0 || rom[4] == 0)
        return NES_ERR_FORMAT;
    prg_size = (size_t)rom[4] * 0x4000;
    chr_size = (size_t)rom[5] * 0x2000;
    if (rom[6] & 4)
        off += 512;
    if (off + prg_size + chr_size > size)
        return NES_ERR_FORMAT;

    mapper = rom[6] >> 4 | (rom[7] & 0xF0);
    /* Old dumps have text in bytes 7-15, which would be read as a high mapper number */
    if ((rom[7] & 0x0C) != 0x08 && (rom[12] | rom[13] | rom[14] | rom[15]))
        mapper &= 15;
    switch (mapper) {
        case 0: case 1: case 2: case 3: case 4: case 7: case 11: case 66: case 71: break;
        default: nes_mapper = mapper; return NES_ERR_MAPPER;
    }

    nes_mapper = mapper;
    prg_rom = rom + off;
    chr_rom = prg_rom + prg_size;
    prg_banks8 = rom[4] * 2;
    chr_banks1 = rom[5] * 8;
    chr_is_ram = rom[5] == 0;
    four_screen = (rom[6] >> 3) & 1;
    nes_battery = (rom[6] >> 1) & 1;

    memset(&hot, 0, sizeof(hot));
    memcpy(cycles_of, cycle_table, sizeof(cycles_of));
    memset(nes_wram, 0, sizeof(nes_wram));
    memset(chr_ram, 0, sizeof(chr_ram));
    memset(ciram, 0, sizeof(ciram));
    memset(oam, 0xFF, sizeof(oam));
    memset(nes_fb, 0x0F, sizeof(nes_fb));
    nes_wram_dirty = 0;
    ppu_tables();

    set_mirror((rom[6] & 1) ? MIRROR_V : MIRROR_H);
    A = X = Y = 0;
    S = 0;
    nes_reset();
    return NES_OK;
}

void nes_reset(void)
{
    static const U8 m3_init[8] = {0, 2, 4, 5, 6, 7, 0, 1};

    m1_shift = m1_count = m1_chr0 = m1_chr1 = m1_prg = 0;
    m1_ctrl = 0x0C;
    m3_sel = m3_latch = m3_counter = m3_reload = m3_enable = 0;
    memcpy(m3_reg, m3_init, 8);
    irq_mapper = irq_frame = nmi_pending = 0;

    set_chr8(0);
    if (nes_mapper == 1)
        mmc1_sync();
    else if (nes_mapper == 4)
        mmc3_sync();
    else if (nes_mapper == 2 || nes_mapper == 71) {
        set_prg16(0, 0);
        set_prg16(1, prg_banks8 / 2 - 1);
    } else {
        set_prg32(0);
        if (nes_mapper == 7)
            set_mirror(MIRROR_A);
    }

    memset(pulse, 0, sizeof(pulse));
    memset(&tri, 0, sizeof(tri));
    memset(&noise, 0, sizeof(noise));
    memset(&dmc, 0, sizeof(dmc));
    pulse[0].ones = 1; /* pulse 1 sweeps down with one's complement */
    pulse[0].cnt = pulse[1].cnt = tri.cnt = 1;
    noise.lfsr = 1;
    noise.period = noise.cnt = 4;
    dmc.period = dmc.cnt = 428;
    dmc.bits = 8;
    dmc.silent = 1;
    dmc.addr = 0xC000;
    dmc.len = 1;
    fc_mode5 = fc_inhibit = 0;
    fc_time = fc_step = 0;
    samp_acc = samp_cycles = 0;
    samp_sum = hp_acc = 0;

    ppu_ctrl = ppu_mask = ppu_status = ppu_latch = oam_addr = ppu_buf = ppu_w = ppu_x = 0;
    ppu_v = ppu_t = 0;
    pad_strobe = pad_shift[0] = pad_shift[1] = 0;
    clk = apu_clk = 0;
    S -= 3;
    P = FI | FU;
    PC = rd(0xFFFC) | rd(0xFFFD) << 8;
}

#define RENDERING (ppu_mask & 0x18)

void nes_frame(int draw)
{
    int y, base;

    nes_audio_count = 0;
    sprites_height = 0;
    for (y = 0; y < 240; y++) {
        int hit = render_line(y, draw);
        base = y * LINE_DOTS;
        if (hit >= 0) {
            cpu_run(base + hit + 2);
            ppu_status |= 0x40;
        }
        cpu_run(base + 257);
        if (RENDERING) {
            scroll_next_line();
            scroll_reload_x();
        }
        cpu_run(base + 260);
        if (nes_mapper == 4 && RENDERING)
            mmc3_clock();
        cpu_run(base + LINE_DOTS);
        apu_sync(); /* once a line, so sound interrupts arrive on time */
    }

    cpu_run(241 * LINE_DOTS + 1);
    ppu_status |= 0x80;
    if (ppu_ctrl & 0x80)
        nmi_pending = 1;
    for (y = 242; y <= 261; y++) {
        cpu_run(y * LINE_DOTS + 1);
        apu_sync();
    }

    base = 261 * LINE_DOTS;
    ppu_status &= ~0xE0;
    cpu_run(base + 260);
    if (nes_mapper == 4 && RENDERING)
        mmc3_clock();
    cpu_run(base + 304);
    if (RENDERING)
        ppu_v = ppu_t;
    cpu_run(FRAME_DOTS);
    apu_sync();
    clk -= FRAME_DOTS;
    apu_clk -= FRAME_DOTS;
}

uint8_t nes_peek(uint16_t addr) { return rd(addr); }
void nes_poke(uint16_t addr, uint8_t value) { wr(addr, value); }
