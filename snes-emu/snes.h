/* What a front end needs from the Snes9x core in core/. No OS or PS2 dependencies. */
#ifndef SNES_H
#define SNES_H

#include <stddef.h>
#include <stdint.h>

#define SNES_PITCH 576 /* 512 pixels, and 64 to spread the rows of a tile over the PS2's data cache */
#define SNES_AUDIO_RATE 32000
#define SNES_ROM_MAX    0x800000

enum {
    SNES_PAD_R = 1 << 4, SNES_PAD_L = 1 << 5, SNES_PAD_X = 1 << 6, SNES_PAD_A = 1 << 7,
    SNES_PAD_RIGHT = 1 << 8, SNES_PAD_LEFT = 1 << 9, SNES_PAD_DOWN = 1 << 10, SNES_PAD_UP = 1 << 11,
    SNES_PAD_START = 1 << 12, SNES_PAD_SELECT = 1 << 13, SNES_PAD_Y = 1 << 14, SNES_PAD_B = 1 << 15
};

extern uint32_t snes_pad[2];

/* 0 when there is not enough memory */
int snes_init(void);
/* 0 when this is not a SNES game. The data is copied and may be freed. */
int snes_load(const void *rom, size_t size);
int snes_is_pal(void);
void snes_reset(void);
/* Runs one video frame. draw = 0 keeps timing and sound but skips the picture. */
void snes_frame(int draw);
/* The picture of the last drawn frame: 16-bit pixels, red in the low 5 bits (the PS2's own order) */
const uint16_t *snes_pixels(int *width, int *height);
/* Makes this many stereo samples from the current sound state */
void snes_mix(int16_t *out, int frames);
/* Battery-backed memory; *size is 0 when the cartridge has none */
uint8_t *snes_sram(size_t *size);
/* 1 when the game has written to it since the last call */
int snes_sram_written(void);

#endif