/* Tests for the core: test <name> <folder made by make_roms.py> <expected.txt>
 *
 * cpu, ppu, irq, apu, map and demo run the generated programs and compare the memory, the pictures and the sound with
 * expected.txt; "test write" prints that file anew. The results in it were compared with another emulator's. */
#include <stdio.h>
#include <stdlib.h>
#include "../core/gb.c"

static const char *folder;
static int bad;

#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); bad++; } } while (0)

static U32 hash(U32 h, const void *data, size_t n)
{
    for (const U8 *p = data; n--; p++)
        h = (h ^ *p) * 16777619u;
    return h;
}

static U8 *load(const char *name, size_t *size)
{
    char path[500];
    FILE *f;
    U8 *data;

    snprintf(path, sizeof(path), "%s/%s", folder, name);
    if (!(f = fopen(path, "rb"))) {
        perror(path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    *size = ftell(f);
    rewind(f);
    data = malloc(*size);
    if (fread(data, 1, *size, f) != *size)
        exit(1);
    fclose(f);
    return data;
}

static void run_one(const char *name, char *line)
{
    size_t size;
    U8 *data = load(name, &size);
    U32 mem, pic = 1, snd = 1;

    gb_set_palette(1);
    gb_set_sample_rate(48000);
    if (gb_load(data, size)) {
        sprintf(line, "%s does not load", name);
        return;
    }
    for (int f = 0; f < 240; f++) {
        gb_pad = f / 16 * 37;
        gb_frame(f % 5 != 4);
        if (f % 5 != 4)
            for (int y = 0; y < GB_H; y++)
                pic = hash(pic, gb_fb[y], GB_W * 2);
        snd = hash(snd, gb_audio, gb_audio_count * 4);
    }
    gb_pad = 0;
    mem = hash(hash(hash(1, wram, sizeof(wram)), hram, sizeof(hram)), gb_ram, gb_ram_size);
    sprintf(line, "%s %08x %08x %08x", name, mem, pic, snd);
    free(data);
}

static void golden(const char *kind, const char *expected)
{
    static char all[20000];
    FILE *f = expected ? fopen(expected, "rb") : NULL;
    int n = !strcmp(kind, "map") ? 8 : !strcmp(kind, "demo") ? 1 : 12;

    if (f)
        all[fread(all, 1, sizeof(all) - 1, f)] = 0, fclose(f);
    for (int c = 0; c < (strcmp(kind, "map") ? 2 : 1); c++)
        for (int i = 0; i < n; i++) {
            char name[32], line[100];
            if (n == 1) sprintf(name, "demo.%s", c ? "gbc" : "gb");
            else sprintf(name, "%s%d.%s", kind, i, c ? "gbc" : "gb");
            run_one(name, line);
            strcat(line, "\n");
            if (!expected)
                fputs(line, stdout);
            else if (!strstr(all, line)) {
                printf("changed: %s", line);
                bad++;
            }
        }
}

/* The demo counts its starts in its battery RAM */
static void test_save(void)
{
    size_t size;
    U8 *data = load("demo.gb", &size), kept[0x2000];

    CHECK(gb_load(data, size) == 0 && gb_battery && gb_ram_size == 0x2000);
    for (int i = 0; i < 30; i++)
        gb_frame(1);
    CHECK(gb_ram_dirty && !memcmp(gb_ram, "GB\0", 3));
    memcpy(kept, gb_ram, sizeof(kept));
    gb_load(data, size);
    memcpy(gb_ram, kept, sizeof(kept));
    for (int i = 0; i < 30; i++)
        gb_frame(1);
    CHECK(gb_ram[2] == 1);
    gb_reset(); /* keeps the battery RAM */
    for (int i = 0; i < 30; i++)
        gb_frame(1);
    CHECK(gb_ram[2] == 2);
    free(data);
}

static U8 cartridge[0x8000];
static int make_cart(int type, int ram)
{
    U8 s = 0;
    memset(cartridge, 0, sizeof(cartridge));
    cartridge[0x100] = 0x18, cartridge[0x101] = 0xFE; /* jr to itself */
    cartridge[0x147] = type, cartridge[0x149] = ram;
    for (int i = 0x134; i < 0x14D; i++)
        s -= cartridge[i] + 1;
    cartridge[0x14D] = s;
    return gb_load(cartridge, sizeof(cartridge));
}
static int clock_read(int r)
{
    gb_poke(0x4000, 8 + r);
    return gb_peek(0xA000);
}
static void latch(void) { gb_poke(0x6000, 0); gb_poke(0x6000, 1); }

static void test_clock(void)
{
    U8 kept[GB_CLOCK_SIZE];
    static const U8 start[5] = {58, 59, 23, 255, 0};

    CHECK(make_cart(0x10, 3) == 0 && gb_has_clock && gb_battery);
    gb_poke(0x0000, 0x0A);
    for (int i = 0; i < 5; i++) {
        gb_poke(0x4000, 8 + i);
        gb_poke(0xA000, start[i]);
    }
    for (int i = 0; i < 60; i++) /* a little more than a second */
        gb_frame(0);
    latch();
    CHECK(clock_read(0) == 59 && clock_read(1) == 59 && clock_read(2) == 23 && clock_read(3) == 255 && clock_read(4) == 0);
    for (int i = 0; i < 60; i++)
        gb_frame(0);
    CHECK(clock_read(0) == 59); /* still what was latched */
    latch();
    CHECK(clock_read(0) == 0 && clock_read(1) == 0 && clock_read(2) == 0 && clock_read(3) == 0 && clock_read(4) == 1);
    /* Two days, one hour and five seconds with the console off */
    gb_clock_save(kept, 1700000000);
    gb_clock_load(kept, 1700000000 + 2 * 86400 + 3600 + 5);
    latch();
    CHECK(clock_read(0) == 5 && clock_read(1) == 0 && clock_read(2) == 1 && clock_read(3) == 2 && clock_read(4) == 1);
    /* The day counter runs over and says so */
    gb_clock_load(kept, 1700000000 + 300LL * 86400);
    latch();
    CHECK(clock_read(3) == ((256 + 300) & 255) && clock_read(4) == 0x80);
    /* Stopped, or with a time that is not known or goes back, it stays */
    gb_clock_load(kept, 1600000000);
    latch();
    CHECK(clock_read(3) == 0 && clock_read(4) == 1);
    gb_clock_load(kept, 0);
    latch();
    CHECK(clock_read(0) == 0 && clock_read(4) == 1);
    gb_poke(0x4000, 12);
    gb_poke(0xA000, 0x41);
    gb_clock_save(kept, 1700000000);
    gb_clock_load(kept, 1800000000);
    latch();
    CHECK(clock_read(0) == 0 && clock_read(3) == 0 && clock_read(4) == 0x41);
}

static void test_pads(void)
{
    CHECK(make_cart(0, 0) == 0);
    gb_pad = GB_A | GB_START | GB_LEFT;
    gb_poke(0xFF00, 0x20);
    CHECK((gb_peek(0xFF00) & 15) == (15 & ~GB_LEFT));
    gb_poke(0xFF00, 0x10);
    CHECK((gb_peek(0xFF00) & 15) == (15 & ~9));
    gb_poke(0xFF00, 0x30);
    CHECK((gb_peek(0xFF00) & 15) == 15);
    gb_poke(0xFF0F, 0);
    gb_frame(0);
    CHECK(gb_peek(0xFF0F) & 16);
    gb_pad = 0;
}

/* Files that are damaged, cut short or not games at all must not crash it */
static void test_bad(void)
{
    static const int types[] = {0, 1, 3, 5, 6, 8, 9, 0x0F, 0x10, 0x13, 0x19, 0x1B, 0x1C, 0x1E, 0xFF, 0x20, 0x22, 0xFC, 0xFE};

    CHECK(gb_load(cartridge, 0) == GB_ERR_FORMAT && gb_load(cartridge, 0x7FFF) == GB_ERR_FORMAT);
    memset(cartridge, 0x55, sizeof(cartridge));
    CHECK(gb_load(cartridge, sizeof(cartridge)) == GB_ERR_FORMAT);
    CHECK(make_cart(0x22, 0) == GB_ERR_MAPPER);
    srand(1);
    for (int round = 0; round < 400; round++) {
        U8 s = 0;
        for (size_t i = 0; i < sizeof(cartridge); i++)
            cartridge[i] = rand() >> 7;
        cartridge[0x143] = round & 1 ? 0x80 : 0;
        cartridge[0x147] = types[round % 19];
        cartridge[0x149] = rand() >> 5 & 7;
        for (int i = 0x134; i < 0x14D; i++)
            s -= cartridge[i] + 1;
        cartridge[0x14D] = s;
        if (gb_load(cartridge, sizeof(cartridge)))
            continue;
        for (int i = 0; i < 24; i++) {
            gb_pad = rand() >> 6;
            /* bad code soon stops: start it somewhere else, and shake the registers */
            R.pc = rand() >> 3;
            for (int k = 0; k < 6; k++)
                gb_poke(0xFF00 | (rand() >> 4 & 0x7F), rand() >> 6);
            gb_poke(rand() >> 5 & 0x7FFF, rand() >> 6);
            gb_frame(i % 3 != 0);
        }
    }
    gb_pad = 0;
}

int main(int argc, char *argv[])
{
    static const char *const kinds[] = {"cpu", "ppu", "irq", "apu", "map", "demo"};
    const char *name = argc > 1 ? argv[1] : "";
    int known = 0;

    folder = argc > 2 ? argv[2] : ".";
    for (int i = 0; i < 6; i++)
        if (!strcmp(name, kinds[i]) || !strcmp(name, "write"))
            golden(kinds[i], !strcmp(name, "write") ? NULL : argc > 3 ? argv[3] : "expected.txt"), known = 1;
    if (!strcmp(name, "save")) test_save(), known = 1;
    if (!strcmp(name, "clock")) test_clock(), known = 1;
    if (!strcmp(name, "pads")) test_pads(), known = 1;
    if (!strcmp(name, "bad")) test_bad(), known = 1;
    if (!known) {
        printf("no such test: %s\n", name);
        return 1;
    }
    if (strcmp(name, "write"))
        printf("%s: %s\n", name, bad ? "FAILED" : "ok");
    return bad != 0;
}
