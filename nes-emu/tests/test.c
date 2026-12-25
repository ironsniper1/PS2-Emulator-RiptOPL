/* PC tests for the core. It is included as source so the tests can see registers and timing. */
#include "../core/nes.c"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static int failures, checks;
#define CHECK(cond, ...)                          \
    do {                                          \
        checks++;                                 \
        if (!(cond)) {                            \
            if (failures++ < 40) {                \
                printf("FAIL line %d: ", __LINE__); \
                printf(__VA_ARGS__);              \
                printf("\n");                     \
            }                                     \
        }                                         \
    } while (0)

static U8 image[16 + 0x80000 + 0x40000];

/* A ROM whose PRG is NOPs with "JMP $8000" at the fixed end; code goes at 'code' in the last 16 KB */
static size_t make_rom(int mapper, int prg16, int chr8, int flags)
{
    memset(image, 0, sizeof(image));
    memcpy(image, "NES\x1A", 4);
    image[4] = prg16;
    image[5] = chr8;
    image[6] = (mapper & 15) << 4 | flags;
    image[7] = mapper & 0xF0;
    memset(image + 16, 0xEA, prg16 * 0x4000);
    return 16 + prg16 * 0x4000 + chr8 * 0x2000;
}
static U8 *prg_at(int bank16, U16 a) { return image + 16 + bank16 * 0x4000 + (a & 0x3FFF); }
static void vectors(int bank16, U16 nmi, U16 reset, U16 irq)
{
    U8 *v = prg_at(bank16, 0xFFFA);
    v[0] = nmi; v[1] = nmi >> 8; v[2] = reset; v[3] = reset >> 8; v[4] = irq; v[5] = irq >> 8;
}
static void boot(size_t size) { CHECK(nes_load(image, size) == NES_OK, "rom refused"); }

/* Run one instruction from RAM and return its CPU cycles */
static int step(const U8 *code, int n)
{
    for (int i = 0; i < n; i++)
        ram[0x200 + i] = code[i];
    PC = 0x200;
    clk = 0;
    cpu_run(1);
    int c = clk / 3;
    clk = apu_clk = 0;
    return c;
}
#define STEP(...) step((const U8[]){__VA_ARGS__}, sizeof((const U8[]){__VA_ARGS__}))

static void test_alu(void)
{
    boot(make_rom(0, 2, 1, 0));
    for (int a = 0; a < 256; a++)
        for (int m = 0; m < 256; m++)
            for (int c = 0; c < 2; c++) {
                int u, s;
                A = a; P = FU | FI | c;
                STEP(0x69, m);
                u = a + m + c; s = (int8_t)a + (int8_t)m + c;
                CHECK(A == (u & 255) && (P & FC) == (u > 255) && !!(P & FV) == (s < -128 || s > 127) && !!(P & FZ) == !(u & 255) && !!(P & FN) == ((u >> 7) & 1),
                      "ADC %02x %02x %d", a, m, c);
                A = a; P = FU | FI | c;
                STEP(0xE9, m);
                u = a - m - !c; s = (int8_t)a - (int8_t)m - !c;
                CHECK(A == (u & 255) && (P & FC) == (u >= 0) && !!(P & FV) == (s < -128 || s > 127), "SBC %02x %02x %d", a, m, c);
                A = a; P = FU | FI | c;
                STEP(0xC9, m);
                CHECK(A == a && (P & FC) == (a >= m) && !!(P & FZ) == (a == m) && !!(P & FN) == (((a - m) >> 7) & 1), "CMP %02x %02x", a, m);
            }
    for (int a = 0; a < 256; a++)
        for (int c = 0; c < 2; c++) {
            A = a; P = FU | FI | c; STEP(0x2A);
            CHECK(A == ((a << 1 | c) & 255) && (P & FC) == a >> 7, "ROL %02x", a);
            A = a; P = FU | FI | c; STEP(0x6A);
            CHECK(A == (a >> 1 | c << 7) && (P & FC) == (a & 1), "ROR %02x", a);
            A = a; P = FU | FI | c; STEP(0x0A);
            CHECK(A == ((a << 1) & 255) && (P & FC) == a >> 7, "ASL %02x", a);
            A = a; P = FU | FI | c; STEP(0x4A);
            CHECK(A == a >> 1 && (P & FC) == (a & 1) && !(P & FN), "LSR %02x", a);
        }
}

static void test_cpu(void)
{
    int c;
    boot(make_rom(0, 2, 1, 0));
    /* addressing, wraparound, page-cross cycles */
    ram[0x10] = 0xFF; ram[0x11] = 0x02; ram[0x300] = 0x5A; ram[0x2FF] = 0x33;
    Y = 1; X = 0;
    c = STEP(0xB1, 0x10); CHECK(A == 0x5A && c == 6, "LDA (zp),Y cross: %02x %d", A, c);
    Y = 0;
    c = STEP(0xB1, 0x10); CHECK(A == 0x33 && c == 5, "LDA (zp),Y: %02x %d", A, c);
    X = 0x20;
    c = STEP(0xA1, 0xF0); CHECK(A == 0x33 && c == 6, "LDA (zp,X) wraps: %02x %d", A, c);
    X = 1;
    c = STEP(0xBD, 0xFF, 0x02); CHECK(A == 0x5A && c == 5, "LDA abs,X cross %d", c);
    c = STEP(0xBD, 0xFE, 0x02); CHECK(A == 0x33 && c == 4, "LDA abs,X %d", c);
    c = STEP(0x9D, 0xFE, 0x02); CHECK(c == 5, "STA abs,X %d", c);
    ram[5] = 0x77; X = 0x15;
    c = STEP(0xB5, 0xF0); CHECK(A == 0x77 && c == 4, "LDA zp,X wraps");
    ram[0xFF] = 0x00; ram[0x00] = 0x03; Y = 0;
    STEP(0xB1, 0xFF); CHECK(A == 0x5A, "(zp),Y pointer wraps at $FF: %02x", A);
    c = STEP(0xE6, 0x05); CHECK(ram[5] == 0x78 && c == 5, "INC zp %d", c);
    X = 0; c = STEP(0xFE, 0x05, 0x00); CHECK(ram[5] == 0x79 && c == 7, "INC abs,X %d", c);
    /* branches */
    P = FU | FI | FZ; c = STEP(0xF0, 0x10); CHECK(PC == 0x212 && c == 3, "BEQ taken %04x %d", PC, c);
    P = FU | FI; c = STEP(0xF0, 0x10); CHECK(PC == 0x202 && c == 2, "BEQ not taken");
    P = FU | FI | FZ; c = STEP(0xF0, 0x80); CHECK(PC == 0x182 && c == 4, "BEQ cross %04x %d", PC, c);
    /* jumps and stack */
    ram[0x3FF] = 0x34; ram[0x300] = 0x12; ram[0x400] = 0x99;
    c = STEP(0x6C, 0xFF, 0x03); CHECK(PC == 0x1234 && c == 5, "JMP (ind) page bug %04x", PC);
    S = 0xFF; c = STEP(0x20, 0x00, 0x03); CHECK(PC == 0x300 && ram[0x1FF] == 2 && ram[0x1FE] == 2 && S == 0xFD && c == 6, "JSR");
    c = STEP(0x60); CHECK(PC == 0x203 && S == 0xFF && c == 6, "RTS %04x", PC);
    P = FU | FC; STEP(0x08); CHECK(ram[0x1FF] == (FU | FB | FC), "PHP pushes B");
    ram[0x1FF] = 0xFF; STEP(0x28); CHECK(P == (0xFF & ~FB), "PLP drops B %02x", P);
    ram[0x1FD] = 0x01; ram[0x1FE] = 0x67; ram[0x1FF] = 0x45; S = 0xFC;
    c = STEP(0x40); CHECK(PC == 0x4567 && P == (FC | FU) && c == 6, "RTI %04x", PC);
    A = 0x0F; P = FU | FI; ram[7] = 0xC0; STEP(0x24, 0x07); CHECK((P & (FN | FV | FZ)) == (FN | FV | FZ), "BIT");
    /* unofficial opcodes */
    ram[7] = 0x81; STEP(0xA7, 0x07); CHECK(A == 0x81 && X == 0x81, "LAX");
    A = 0xF0; X = 0x3C; STEP(0x87, 0x08); CHECK(ram[8] == 0x30, "SAX");
    A = 0x40; ram[7] = 0x41; STEP(0xC7, 0x07); CHECK(ram[7] == 0x40 && (P & FZ) && (P & FC), "DCP");
    A = 0x10; P |= FC; ram[7] = 0x0F; STEP(0xE7, 0x07); CHECK(ram[7] == 0x10 && A == 0, "ISB");
    A = 0x01; ram[7] = 0x81; STEP(0x07, 0x07); CHECK(ram[7] == 0x02 && A == 0x03 && (P & FC), "SLO");
    A = 0xFF; P |= FC; ram[7] = 0x40; STEP(0x27, 0x07); CHECK(ram[7] == 0x81 && A == 0x81, "RLA");
    A = 0x01; ram[7] = 0x03; STEP(0x47, 0x07); CHECK(ram[7] == 0x01 && A == 0 && (P & FC), "SRE");
    A = 0x01; P &= ~FC; ram[7] = 0x03; STEP(0x67, 0x07); CHECK(ram[7] == 0x01 && A == 0x03 && !(P & FC), "RRA");
    A = 0xFF; X = 0x0F; STEP(0xCB, 0x05); CHECK(X == 0x0A && (P & FC), "AXS");
    /* every opcode's length and base cycles must agree with a second, separately laid out description */
    {
        static const char *len =
            "1212222212113333" "2212222213133333" "3212222212113333" "2212222213133333"
            "1212222212113333" "2212222213133333" "1212222212113333" "2212222213133333"
            "2222222212113333" "2212222213133333" "2222222212113333" "2212222213133333"
            "2222222212113333" "2212222213133333" "2222222212113333" "2212222213133333";
        for (int op = 0; op < 256; op++) {
            int lo = op & 31, want = len[op] - '0';
            if ((op & 15) == 0x0B && !(op & 0x10)) want = 2; /* immediate unofficial opcodes */
            if (op == 0x00 || op == 0x20 || op == 0x40 || op == 0x60 || op == 0x4C || op == 0x6C || lo == 0x10) continue;
            if ((op & 0x9F) == 0x12 || (op & 0x9F) == 0x02 || op == 0x92 || op == 0xB2 || op == 0xD2 || op == 0xF2) continue; /* halts */
            X = Y = 0; S = 0x80; P = FU | FI;
            STEP(op, 0x20, 0x00);
            CHECK(PC == 0x200 + want, "opcode %02x length %d, want %d", op, PC - 0x200, want);
        }
    }
}

/* Reset: enable NMI, spin. NMI: count at $00. Main loop counts at $10/$11. */
static void test_frame_timing(void)
{
    size_t size = make_rom(0, 2, 1, 0);
    static const U8 main_code[] = {0xA9, 0x80, 0x8D, 0x00, 0x20, 0x4C, 0x05, 0xC0};
    static const U8 nmi_code[] = {0xE6, 0x00, 0x40};
    long total = 0;

    memcpy(prg_at(1, 0xC000), main_code, sizeof(main_code));
    memcpy(prg_at(1, 0xC100), nmi_code, sizeof(nmi_code));
    vectors(1, 0xC100, 0xC000, 0xC100);
    boot(size);
    for (int i = 0; i < 60; i++) {
        nes_frame(1);
        total += nes_audio_count;
    }
    CHECK(ram[0] == 60, "NMI count %d", ram[0]);
    CHECK(labs(total - 47921) < 10, "samples in 60 frames %ld (48000 Hz / 60.0988 fps)", total);
    /* $2002 clears the flag and is set in vblank */
    ppu_status = 0x80;
    CHECK((nes_peek(0x2002) & 0x80) && !(nes_peek(0x2002) & 0x80), "$2002 clears vblank");
}

static void solid_tiles(int chr_off)
{
    /* tile n: tile 1 = colour 1, 2 = colour 2, 3 = colour 3, 4 = left column only */
    U8 *c = image + 16 + chr_off;
    memset(c + 1 * 16, 0xFF, 8);
    memset(c + 2 * 16 + 8, 0xFF, 8);
    memset(c + 3 * 16, 0xFF, 16);
    memset(c + 4 * 16, 0x80, 8);
}
static void vram(U16 a, U8 v)
{
    nes_peek(0x2002);
    nes_poke(0x2006, a >> 8); nes_poke(0x2006, a); nes_poke(0x2007, v);
}
static void scroll(int x, int y, U8 ctrl)
{
    nes_peek(0x2002);
    nes_poke(0x2000, ctrl); nes_poke(0x2005, x); nes_poke(0x2005, y);
}
static void sprite(int i, int x, int y, int tile, int attr)
{
    oam[i * 4] = y - 1; oam[i * 4 + 1] = tile; oam[i * 4 + 2] = attr; oam[i * 4 + 3] = x;
}
static void spin_rom(void)
{
    size_t size = make_rom(0, 2, 1, 1);
    static const U8 code[] = {0x4C, 0x00, 0xC0};
    memcpy(prg_at(1, 0xC000), code, 3);
    vectors(1, 0xC000, 0xC000, 0xC000);
    solid_tiles(2 * 0x4000);
    boot(size);
}

static void test_ppu(void)
{
    spin_rom();
    for (int i = 0; i < 32; i++)
        vram(0x3F00 + i, i + 1);
    CHECK(pal[0] == 0x11, "$3F10 mirrors $3F00: %02x", pal[0]);
    vram(0x2000, 1);              /* top left tile */
    vram(0x2000 + 32 * 2 + 5, 2); /* tile (5,2) */
    vram(0x23C0 + 1, 0x03 << 0);  /* attribute block (4..7, 0..3): palette 3 for its top left quarter */
    vram(0x2400, 3);              /* second screen */
    /* buffered read */
    nes_peek(0x2002); nes_poke(0x2006, 0x20); nes_poke(0x2006, 0x00);
    nes_peek(0x2007); CHECK(nes_peek(0x2007) == 1, "the second read returns the first address");
    nes_poke(0x2006, 0x20); nes_poke(0x2006, 0x00); nes_peek(0x2007);
    CHECK(ppu_buf == 1, "read buffer holds %d", ppu_buf);

    scroll(0, 0, 0); nes_poke(0x2001, 0x0A);
    nes_frame(1); nes_frame(1);
    CHECK(nes_fb[0][0] == 2 && nes_fb[7][7] == 2 && nes_fb[8][0] == 0x11 && nes_fb[0][8] == 0x11, "tile (0,0): %02x %02x %02x", nes_fb[0][0], nes_fb[7][7], nes_fb[8][0]);
    CHECK(nes_fb[16][40] == 3 && nes_fb[23][47] == 3, "tile (5,2) palette 0: %02x", nes_fb[16][40]);
    vram(0x23C1, 0x30); scroll(0, 0, 0); /* bottom left quarter */
    nes_frame(1); nes_frame(1);
    CHECK(nes_fb[16][40] == pal[14], "attribute quarter: %02x", nes_fb[16][40]);

    scroll(3, 0, 0); nes_frame(1); nes_frame(1);
    CHECK(nes_fb[0][4] == 2 && nes_fb[0][5] == 0x11 && nes_fb[0][252] == 0x11 && nes_fb[0][253] == 4, "fine X scroll: %02x %02x %02x", nes_fb[0][4], nes_fb[0][5], nes_fb[0][253]);
    scroll(0, 5, 0); nes_frame(1); nes_frame(1);
    CHECK(nes_fb[2][0] == 2 && nes_fb[3][0] == 0x11 && nes_fb[11][40] != 0x11 && nes_fb[235][0] == 2, "Y scroll wraps at 240: %02x", nes_fb[235][0]);
    scroll(0, 0, 1); nes_frame(1); nes_frame(1);
    CHECK(nes_fb[0][0] == 4, "second name table");
    scroll(0, 0, 0); nes_poke(0x2001, 0x08); nes_frame(1); nes_frame(1);
    CHECK(nes_fb[0][0] == 0x11, "left column clipped");

    /* sprites */
    memset(oam, 0xFF, 256);
    nes_poke(0x2001, 0x1E);
    sprite(0, 0, 0 + 1, 1, 0);   /* over the opaque tile */
    sprite(1, 100, 50, 1, 1);    /* front */
    sprite(2, 102, 50, 2, 2);    /* under sprite 1 */
    sprite(3, 40, 16, 1, 0x20);  /* behind an opaque tile */
    sprite(4, 200, 100, 4, 0x40); /* flipped */
    nes_frame(1); nes_frame(1);
    CHECK(nes_fb[1][0] == pal[17], "sprite 0 drawn %02x", nes_fb[1][0]);
    CHECK(nes_fb[50][100] == pal[21] && nes_fb[50][107] == pal[21] && nes_fb[50][108] == pal[26] && nes_fb[50][110] == 0x11, "sprite order");
    CHECK(nes_fb[49][100] == 0x11 && nes_fb[57][100] == pal[21] && nes_fb[58][100] == 0x11, "sprite lines");
    CHECK(nes_fb[16][40] == pal[14], "sprite behind background");
    CHECK(nes_fb[100][200] == 0x11 && nes_fb[100][207] == pal[17], "horizontal flip");
    for (int i = 0; i < 9; i++)
        sprite(10 + i, i * 10, 150, 1, 0);
    nes_frame(1);
    CHECK(nes_fb[150][60] == pal[17] && nes_fb[150][80] == 0x11, "8 sprites a line");
    nes_poke(0x2000, 0x20); /* 8x16 */
    memset(oam, 0xFF, 256);
    sprite(1, 100, 50, 2, 0); /* tiles 2 and 3 */
    nes_frame(1); nes_frame(1);
    CHECK(nes_fb[50][100] == pal[18] && nes_fb[58][100] == pal[19] && nes_fb[65][100] == pal[19] && nes_fb[66][100] == 0x11, "8x16 sprite");
    sprite(1, 100, 50, 2, 0x80); nes_frame(1);
    CHECK(nes_fb[50][100] == pal[19] && nes_fb[58][100] == pal[18], "8x16 vertical flip");
    /* drawing off must not touch the picture */
    memset(nes_fb, 0x3F, sizeof(nes_fb));
    nes_frame(0);
    CHECK(nes_fb[50][100] == 0x3F, "frame skip draws nothing");
}

/* Sprite-0 split: wait for the hit, then change the scroll. The hit must arrive in the right line. */
static void test_sprite0(void)
{
    size_t size = make_rom(0, 2, 1, 1);
    static const U8 code[] = {
        0x2C, 0x02, 0x20, 0x50, 0xFB,       /* C000 BIT $2002 / BVC C000   */
        0xA9, 0x08, 0x8D, 0x05, 0x20,       /* scroll X = 8 */
        0x8D, 0x05, 0x20,
        0x2C, 0x02, 0x20, 0x70, 0xFB,       /* C00D wait for the clear */
        0xA9, 0x00, 0x8D, 0x05, 0x20, 0x8D, 0x05, 0x20,
        0x4C, 0x00, 0xC0};
    for (int draw = 1; draw >= 0; draw--) {
        size = make_rom(0, 2, 1, 1);
        memcpy(prg_at(1, 0xC000), code, sizeof(code));
        vectors(1, 0xC000, 0xC000, 0xC000);
        solid_tiles(2 * 0x4000);
        boot(size);
        vram(0x3F00, 0x0F); vram(0x3F01, 0x21);
        for (int y = 0; y < 30; y++)
            vram(0x2000 + y * 32 + 2, 1); /* a bar at x = 16..23 */
        vram(0x2000 + 3 * 32 + 1, 1);     /* the hit tile at (8, 24) */
        sprite(0, 8, 30, 1, 0x20);
        scroll(0, 0, 0); nes_poke(0x2001, 0x1E);
        for (int i = 0; i < 4; i++)
            nes_frame(draw);
        nes_frame(1);
        CHECK(nes_fb[29][16] == 0x21 && nes_fb[29][15] != 0x0F, "above the split %02x", nes_fb[29][16]);
        CHECK(nes_fb[40][16] == 0x0F && nes_fb[40][8] == 0x21, "below the split (draw=%d) %02x %02x", draw, nes_fb[40][16], nes_fb[40][8]);
    }
}

static void test_mappers(void)
{
    /* every 8 KB PRG bank starts with its number, every 1 KB CHR bank likewise */
#define TAG(p16, c8)                                       \
    do {                                                   \
        for (int i = 0; i < (p16)*2; i++) image[16 + i * 0x2000] = i; \
        for (int i = 0; i < (c8)*8; i++) image[16 + (p16)*0x4000 + i * 0x400] = i; \
    } while (0)
#define M1(a, v) for (int k = 0; k < 5; k++) nes_poke(a, (v) >> k)
    size_t s;
    s = make_rom(2, 8, 0, 0); TAG(8, 0); boot(s);
    CHECK(nes_peek(0xC000) == 14, "UNROM fixed bank"); nes_poke(0x8000, 5); CHECK(nes_peek(0x8000) == 10 && nes_peek(0xA000) == 11, "UNROM bank");
    vram(0x0123, 0x77); CHECK(chr_ram[0x123] == 0x77, "CHR RAM");
    s = make_rom(3, 2, 4, 0); TAG(2, 4); boot(s);
    nes_poke(0x8000, 3); CHECK(ppu_mem_read(0x0400) == 25, "CNROM bank");
    s = make_rom(7, 8, 0, 0); TAG(8, 0); boot(s);
    nes_poke(0x8000, 0x12); CHECK(nes_peek(0x8000) == 8 && nt[0] == ciram + 0x400 && nt[3] == nt[0], "AxROM");
    s = make_rom(66, 8, 4, 0); TAG(8, 4); boot(s);
    nes_poke(0x8000, 0x21); CHECK(nes_peek(0x8000) == 8 && ppu_mem_read(0) == 8, "GxROM");
    s = make_rom(11, 4, 4, 0); TAG(4, 4); boot(s);
    nes_poke(0x8000, 0x21); CHECK(nes_peek(0x8000) == 4 && ppu_mem_read(0) == 16, "Color Dreams");
    s = make_rom(71, 8, 0, 0); TAG(8, 0); boot(s);
    nes_poke(0xC000, 3); CHECK(nes_peek(0x8000) == 6 && nes_peek(0xC000) == 14, "Camerica");

    s = make_rom(1, 16, 16, 2); TAG(16, 16); boot(s);
    CHECK(nes_battery == 1, "battery flag");
    CHECK(nes_peek(0xC000) == 30 && nes_peek(0x8000) == 0, "MMC1 start");
    M1(0xE000, 6); CHECK(nes_peek(0x8000) == 12, "MMC1 PRG low");
    M1(0x8000, 0x1A); /* fixed first, 4 KB CHR, vertical */
    CHECK(nes_peek(0x8000) == 0 && nes_peek(0xC000) == 12 && nt[1] != nt[0] && nt[2] == nt[0], "MMC1 mode 2");
    M1(0xA000, 5); M1(0xC000, 9); CHECK(ppu_mem_read(0) == 20 && ppu_mem_read(0x1000) == 36, "MMC1 CHR 4K");
    M1(0x8000, 0x00); M1(0xE000, 6); CHECK(nes_peek(0x8000) == 12 && nes_peek(0xC000) == 14, "MMC1 32K");
    nes_poke(0x8000, 1); nes_poke(0x8000, 0x80); CHECK(m1_count == 0 && (m1_ctrl & 0x0C) == 0x0C, "MMC1 reset");
    s = make_rom(1, 32, 0, 0); TAG(32, 0); boot(s);
    M1(0xA000, 0x10); M1(0xE000, 2); CHECK(nes_peek(0x8000) == 36 && nes_peek(0xC000) == 62, "SUROM %d %d", nes_peek(0x8000), nes_peek(0xC000));

    s = make_rom(4, 16, 16, 0); TAG(16, 16); boot(s);
#define M3(r, v) nes_poke(0x8000, r), nes_poke(0x8001, v)
    M3(6, 9); M3(7, 11); M3(0, 40); M3(2, 77);
    CHECK(nes_peek(0x8000) == 9 && nes_peek(0xA000) == 11 && nes_peek(0xC000) == 30 && nes_peek(0xE000) == 31, "MMC3 PRG");
    CHECK(ppu_mem_read(0) == 40 && ppu_mem_read(0x400) == 41 && ppu_mem_read(0x1000) == 77, "MMC3 CHR");
    nes_poke(0x8000, 0xC0);
    CHECK(nes_peek(0x8000) == 30 && nes_peek(0xC000) == 9 && ppu_mem_read(0x1000) == 40 && ppu_mem_read(0) == 77, "MMC3 swapped");
    CHECK(nes_load(image, 100) == NES_ERR_FORMAT, "short file");
    make_rom(5, 1, 1, 0); CHECK(nes_load(image, sizeof(image)) == NES_ERR_MAPPER, "unknown mapper");
}

static void test_mmc3_irq(void)
{
    size_t size = make_rom(4, 2, 1, 0);
    /* The handler records $2002-free time by storing the line it ran in through a test hook: $20 */
    static const U8 code[] = {0x58, 0x4C, 0x01, 0xE0};
    static const U8 irq[] = {0x8D, 0x00, 0xE0, 0xE6, 0x20, 0x40};
    memcpy(prg_at(1, 0xE000), code, sizeof(code));
    memcpy(prg_at(1, 0xE100), irq, sizeof(irq));
    vectors(1, 0xE100, 0xE000, 0xE100);
    boot(size);
    nes_poke(0x4017, 0x40);
    nes_poke(0x2000, 0x08); nes_poke(0x2001, 0x18);
    nes_frame(1);
    nes_poke(0xC000, 20); nes_poke(0xC001, 0); nes_poke(0xE001, 0);
    /* reload on line 0, then 20 decrements: the interrupt belongs to line 20 */
    for (int y = 0; y < 240; y++) {
        int before = ram[0x20];
        render_line(y, 1);
        cpu_run(y * 341 + 260);
        mmc3_clock();
        cpu_run((y + 1) * 341);
        if (ram[0x20] != before)
            CHECK(y == 20 || y == 21, "MMC3 interrupt in line %d", y);
    }
    CHECK(ram[0x20] == 1, "MMC3 interrupts: %d", ram[0x20]);
}

static double tone_hz(void)
{
    int crossings = 0, prev = 0, total = 0;
    for (int f = 0; f < 70; f++) {
        nes_frame(0);
        if (f < 10)
            continue;
        for (int i = 0; i < nes_audio_count; i++) {
            int s = nes_audio[i];
            if (prev < -200 && s > 200) crossings++;
            if (s > 200 || s < -200) prev = s;
        }
        total += nes_audio_count;
    }
    return crossings * 48000.0 / total;
}
static void test_apu(void)
{
    double hz;
    spin_rom();
    nes_poke(0x4015, 0x01); nes_poke(0x4000, 0xBF); nes_poke(0x4001, 0x08); nes_poke(0x4002, 253); nes_poke(0x4003, 0);
    hz = tone_hz(); CHECK(fabs(hz - 440.4) < 3, "pulse at %.1f Hz, want 440", hz);
    nes_poke(0x4015, 0x04); nes_poke(0x4008, 0xFF); nes_poke(0x400A, 126); nes_poke(0x400B, 0);
    hz = tone_hz(); CHECK(fabs(hz - 440.4) < 3, "triangle at %.1f Hz, want 440", hz);
    /* length counter: entry 3 is 2 half frames */
    nes_poke(0x4015, 0x01); nes_poke(0x4000, 0x1F); nes_poke(0x4003, 3 << 3);
    CHECK(nes_peek(0x4015) & 1, "length loaded"); nes_frame(0); nes_frame(0);
    CHECK(!(nes_peek(0x4015) & 1), "length ran out");
    /* frame interrupt flag, about every 29830 cycles */
    nes_poke(0x4017, 0x00); nes_frame(0); nes_frame(0); CHECK(irq_frame, "frame interrupt"); CHECK((nes_peek(0x4015) & 0x40) && !irq_frame, "status read clears it");
    nes_poke(0x4017, 0x40); nes_frame(0); nes_frame(0); CHECK(!irq_frame, "inhibited");
    /* DMC plays 17 bytes: 17*8*54 = 7344 cycles, then raises its interrupt */
    nes_poke(0x4010, 0x8F); nes_poke(0x4012, 0); nes_poke(0x4013, 1); nes_poke(0x4015, 0x10);
    CHECK(nes_peek(0x4015) & 0x10, "DMC active"); P |= FI; nes_frame(0); CHECK(dmc.irq && !dmc.left, "DMC interrupt");
    nes_poke(0x4015, 0);
}

static void test_pads(void)
{
    spin_rom();
    nes_pad[0] = NES_A | NES_START | NES_RIGHT;
    nes_poke(0x4016, 1); nes_poke(0x4016, 0);
    int got = 0;
    for (int i = 0; i < 8; i++) got |= (nes_peek(0x4016) & 1) << i;
    CHECK(got == (NES_A | NES_START | NES_RIGHT), "pad bits %02x", got);
    CHECK(nes_peek(0x4016) & 1, "ones after 8 reads");
    nes_pad[0] = 0;
    nes_wram_dirty = 0; nes_poke(0x6123, 0x42); CHECK(nes_wram[0x123] == 0x42 && nes_wram_dirty, "cartridge RAM");
}

/* Random bytes as code and register writes: must never crash (run under ASan/UBSan) */
static void test_fuzz(void)
{
    static const int maps[] = {0, 1, 2, 3, 4, 7, 11, 66, 71};
    srand(1);
    for (int r = 0; r < 90; r++) {
        int m = maps[r % 9], p = m == 0 ? 2 : 1 << (1 + rand() % 3), c = m == 0 ? 1 : rand() % 5;
        size_t s = make_rom(m, p, c, rand() & 11);
        for (size_t i = 16; i < s; i++) {
            int k = rand();
            image[i] = (k & 0x700) ? k : 0x8D;
            if ((image[i] & 0x1F) == 0x12 || (image[i] & 0x9F) == 0x02) image[i] = 0xEA;
        }
        boot(s);
        for (int f = 0; f < 20; f++) {
            nes_poke(0x2000 + (rand() & 7), rand());
            nes_poke(0x2001, 0x1E);
            nes_frame(f & 1);
            CHECK(nes_audio_count > 700 && nes_audio_count < 900, "samples %d", nes_audio_count);
        }
    }
}

static void bench(void)
{
    clock_t t;
    spin_rom();
    for (int i = 0; i < 960; i++) vram(0x2000 + i, 1 + i % 4);
    for (int i = 0; i < 64; i++) sprite(i, i * 4, i * 3, 1, 0);
    scroll(0, 0, 0); nes_poke(0x2001, 0x1E);
    nes_poke(0x4015, 0x0F);
    t = clock();
    for (int i = 0; i < 3000; i++) nes_frame(1);
    printf("bench: %.0f frames/s on this PC\n", 3000.0 * CLOCKS_PER_SEC / (clock() - t));
}

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*run)(void); } all[] = {
        {"alu", test_alu}, {"cpu", test_cpu}, {"timing", test_frame_timing}, {"ppu", test_ppu}, {"sprite0", test_sprite0},
        {"mappers", test_mappers}, {"mmc3irq", test_mmc3_irq}, {"apu", test_apu}, {"pads", test_pads}, {"fuzz", test_fuzz}};
    if (argc > 1 && !strcmp(argv[1], "bench")) { bench(); return 0; }
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
        if (argc > 1 && strcmp(argv[1], all[i].name)) continue;
        int before = failures;
        all[i].run();
        printf("%s %s\n", failures == before ? "ok  " : "FAIL", all[i].name);
    }
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0 || checks == 0;
}
