/* Glue between a front end and the PicoDrive core. */
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

#include <pico/pico_int.h>
#include <pico/memory.h>
#include <pico/state.h>
#include "gen.h"

uint16_t gen_pad[2];

static uint8_t *screen;
static uint16_t *colours; /* made when a game needs it */
static int top, width = 320, height = 224;
static int16_t sound[2][2 * GEN_AUDIO_MAX + 2] __attribute__((aligned(64)));
static int sound_count;

/* ---- asked for by the core ---- */
/* The second 68000 of a Sega CD: never run, but the memory map code can address it */
M68K_CONTEXT PicoCpuFS68k;
uptr s68k_read8_map[0x100], s68k_read16_map[0x100], s68k_write8_map[0x100], s68k_write16_map[0x100];
unsigned int SekCycleCntS68k, SekCycleAimS68k;
/* Saved states are not used; the mappers still describe theirs */
carthw_state_chunk *carthw_chunks;
void (*PicoLoadStateHook)(void);

/* Where in a frame the game starts. The same on every platform, so that builds can be compared. */
static unsigned int seed;
unsigned int plat_random(void) { return (seed = seed * 1103515245 + 12345) >> 16; }

void lprintf(const char *fmt, ...) { (void)fmt; }

/* 64: a whole cache line */
void *plat_mmap(unsigned long addr, size_t size, int need_exec, int is_fixed)
{
    void *p = memalign(64, size);
    (void)addr, (void)need_exec, (void)is_fixed;
    if (p)
        memset(p, 0, size);
    return p;
}

void *plat_mremap(void *ptr, size_t oldsize, size_t newsize)
{
    void *p = plat_mmap(0, newsize, 0, 0);
    if (!p)
        return NULL;
    memcpy(p, ptr, oldsize < newsize ? oldsize : newsize);
    free(ptr);
    return p;
}

void plat_munmap(void *ptr, size_t size)
{
    (void)size;
    free(ptr);
}

void emu_video_mode_change(int start_line, int line_count, int start_col, int col_count)
{
    (void)start_col;
    top = start_line;
    height = line_count;
    width = col_count;
}

/* The core clears its buffer after this call: give it the other one */
static void sound_ready(int bytes)
{
    sound_count = bytes / 4;
    PicoIn.sndOut = PicoIn.sndOut == sound[0] ? sound[1] : sound[0];
}

/* ---- front end's side ---- */
int gen_init(void)
{
    if (!(screen = memalign(64, GEN_PITCH * GEN_LINES)))
        return 0;
    memset(screen, 0, GEN_PITCH * GEN_LINES);
    PicoIn.opt = POPT_EN_FM | POPT_EN_PSG | POPT_EN_Z80 | POPT_EN_STEREO | POPT_ACC_SPRITES | POPT_DIS_32C_BORDER;
    PicoIn.sndRate = GEN_AUDIO_RATE;
    PicoIn.sndOut = sound[0];
    PicoIn.writeSound = sound_ready;
    PicoIn.autoRgnOrder = 0x814; /* a game for several regions runs as American, else Japanese, else European */
    return 1;
}

int gen_load(const void *rom, size_t size)
{
    unsigned char *copy = NULL;
    unsigned int used = 0;
    int six = 0;

    if (size < 0x200 || size > GEN_ROM_MAX + 0x200)
        return 0;
    PicoCartUnload();
    memset(&PicoCpuFM68k, 0, sizeof(PicoCpuFM68k));
    PicoInit();
    seed = 1;
    if (PicoCartLoad(NULL, rom, size, &copy, &used, 0) || PicoCartInsert(copy, used, NULL))
        return 0;
    /* The header lists the controllers a game knows: '6' is the 6-button pad. Some older games misread one. */
    for (int i = 0x190; i < 0x1A0; i++)
        six |= Pico.rom[MEM_BE2(i)] == '6';
    six |= PicoIn.quirks & PQUIRK_FORCE_6BTN;
    PicoSetInputDevice(0, six ? PICO_INPUT_PAD_6BTN : PICO_INPUT_PAD_3BTN);
    PicoSetInputDevice(1, six ? PICO_INPUT_PAD_6BTN : PICO_INPUT_PAD_3BTN);
    PicoLoopPrepare();
    free(colours);
    colours = NULL;
    PicoIndexed.direct_colour = PicoIndexed.count = 0;
    PicoDrawSetOutFormat(PDF_INDEXED, 0);
    PicoDrawSetInternalBuf(screen, GEN_PITCH);
    return 1;
}

int gen_is_pal(void) { return Pico.m.pal; }
void gen_reset(void) { PicoReset(); }

void gen_frame(int draw)
{
    PicoIn.pad[0] = gen_pad[0];
    PicoIn.pad[1] = gen_pad[1];
    PicoIn.skipFrame = !draw;
    if (PicoIndexed.direct_colour && !colours && (colours = memalign(64, GEN_PITCH * GEN_LINES * 2))) {
        memset(colours, 0, GEN_PITCH * GEN_LINES * 2);
        PicoDrawSetOutFormat(PDF_RGB555, 0);
        PicoDrawSetOutBuf(colours, GEN_PITCH * 2);
    }
    PicoFrame();
}

void gen_picture(gen_picture_t *p)
{
    p->width = width;
    p->height = height;
    p->pixels = screen + top * GEN_PITCH;
    p->line_palette = PicoIndexed.line + top;
    p->palettes = (const uint16_t (*)[256])PicoIndexed.palettes;
    p->palette_count = PicoIndexed.count;
    p->colours = colours ? colours + top * GEN_PITCH : NULL;
}

const uint16_t *gen_pixels(int *w, int *h)
{
    static uint16_t out[GEN_PITCH * GEN_LINES];
    gen_picture_t p;

    gen_picture(&p);
    *w = p.width;
    *h = p.height;
    if (p.colours)
        return p.colours;
    for (int y = 0; y < p.height; y++)
        for (int x = 0; x < p.width; x++)
            out[y * GEN_PITCH + x] = p.palettes[p.line_palette[y]][p.pixels[y * GEN_PITCH + GEN_LEFT + x]];
    return out;
}

const int16_t *gen_sound(int *count)
{
    *count = sound_count;
    return PicoIn.sndOut == sound[0] ? sound[1] : sound[0];
}

uint8_t *gen_sram(size_t *size)
{
    *size = Pico.sv.data ? Pico.sv.size : 0;
    return Pico.sv.data;
}

int gen_sram_written(void)
{
    int written = Pico.sv.changed;
    Pico.sv.changed = 0;
    return written;
}