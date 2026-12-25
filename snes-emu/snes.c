/* Glue between a front end and the Snes9x core. */
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

#include "core/snes9x.h"
#include "core/memmap.h"
#include "core/apu.h"
#include "core/soundux.h"
#include "core/ppu.h"
#include "core/gfx.h"
#include "core/cpuexec.h"
#include "core/display.h"
#include "core/spc7110.h"
#include "snes.h"

uint32_t snes_pad[2];

/* ---- asked for by the core ---- */
uint32_t S9xReadJoypad(int32_t port) { return port < 2 ? snes_pad[port] : 0; }
bool S9xReadMousePosition(int32_t which, int32_t *x, int32_t *y, uint32_t *buttons) { (void)which, (void)x, (void)y, (void)buttons; return false; }
bool S9xReadSuperScopePosition(int32_t *x, int32_t *y, uint32_t *buttons) { (void)x, (void)y, (void)buttons; return false; }
bool JustifierOffscreen(void) { return true; }
void JustifierButtons(uint32_t *justifiers) { (void)justifiers; }

static uint8_t *zeroed(size_t size)
{
    /* 64: a whole cache line, and what the PS2's DMA needs */
    uint8_t *p = memalign(64, size);
    if (p)
        memset(p, 0, size);
    return p;
}

void S9xInitDisplay(void)
{
    const size_t pixels = SNES_PITCH * (IMAGE_HEIGHT);
    const int guard = 64; /* the tile drawers may start just before the first line */

    GFX.Pitch = SNES_PITCH * 2;
    GFX.Screen_buffer = zeroed(pixels * 2 + 2 * guard);
    GFX.SubScreen_buffer = zeroed(pixels * 2 + 2 * guard);
    GFX.ZBuffer_buffer = zeroed(pixels + 2 * guard);
    GFX.SubZBuffer_buffer = zeroed(pixels + 2 * guard);
    if (!GFX.Screen_buffer || !GFX.SubScreen_buffer || !GFX.ZBuffer_buffer || !GFX.SubZBuffer_buffer)
        return;
    GFX.Screen = GFX.Screen_buffer + guard;
    GFX.SubScreen = GFX.SubScreen_buffer + guard;
    GFX.ZBuffer = GFX.ZBuffer_buffer + guard;
    GFX.SubZBuffer = GFX.SubZBuffer_buffer + guard;
    GFX.Delta = (GFX.SubScreen - GFX.Screen) >> 1;
}

/* ---- front end's side ---- */
int snes_init(void)
{
    memset(&Settings, 0, sizeof(Settings));
    Settings.SoundPlaybackRate = SNES_AUDIO_RATE;
    Settings.CyclesPercentage = 100;
    Settings.InterpolatedSound = true;
    Settings.APUEnabled = true;
    Settings.H_Max = SNES_CYCLES_PER_SCANLINE;
    Settings.HBlankStart = (256 * Settings.H_Max) / SNES_HCOUNTER_MAX;
    Settings.FrameTimePAL = 20000;
    Settings.FrameTimeNTSC = 16667;
    Settings.ControllerOption = SNES_JOYPAD;

    if (!S9xInitMemory() || !S9xInitAPU())
        return 0;
    S9xInitDisplay();
    if (!GFX.SubZBuffer || !S9xInitGFX())
        return 0;
    S9xInitSound();
    return 1;
}

int snes_load(const void *rom, size_t size)
{
    struct retro_game_info game = {NULL, rom, size};

    if (size < 0x8000)
        return 0;
    CPU.Flags = 0;
    if (!LoadROM(&game))
        return 0;
    Settings.FrameTime = Settings.PAL ? Settings.FrameTimePAL : Settings.FrameTimeNTSC;
    S9xSetPlaybackRate(SNES_AUDIO_RATE);
    return 1;
}

int snes_is_pal(void) { return Settings.PAL; }

void snes_reset(void)
{
    CPU.Flags = 0;
    S9xSoftReset();
}

void snes_frame(int draw)
{
    IPPU.RenderThisFrame = draw != 0;
    S9xMainLoop();
}

const uint16_t *snes_pixels(int *width, int *height)
{
    *width = IPPU.RenderedScreenWidth;
    *height = IPPU.RenderedScreenHeight;
    return (const uint16_t *)GFX.Screen;
}

void snes_mix(int16_t *out, int frames) { S9xMixSamples(out, frames * 2); }

uint8_t *snes_sram(size_t *size)
{
    *size = Memory.SRAMSize ? (size_t)(1 << (Memory.SRAMSize + 3)) * 128 : 0;
    if (*size > 0x20000)
        *size = 0x20000;
    return Memory.SRAM;
}

int snes_sram_written(void)
{
    int written = CPU.SRAMModified;
    CPU.SRAMModified = false;
    return written;
}
