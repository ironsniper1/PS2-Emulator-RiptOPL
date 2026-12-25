/* What a front end needs from the PicoDrive core in core/. No OS or PS2 dependencies. */
#ifndef GEN_H
#define GEN_H

#include <stddef.h>
#include <stdint.h>

#define GEN_PITCH      384 /* pixels from one line to the next */
#define GEN_LEFT       8   /* where a line starts */
#define GEN_LINES      240
#define GEN_AUDIO_RATE 32000
#define GEN_AUDIO_MAX  (GEN_AUDIO_RATE / 50 + 2) /* most stereo samples in a frame */
#define GEN_ROM_MAX    0xA00000

enum {
    GEN_PAD_UP = 1 << 0, GEN_PAD_DOWN = 1 << 1, GEN_PAD_LEFT = 1 << 2, GEN_PAD_RIGHT = 1 << 3,
    GEN_PAD_B = 1 << 4, GEN_PAD_C = 1 << 5, GEN_PAD_A = 1 << 6, GEN_PAD_START = 1 << 7,
    GEN_PAD_Z = 1 << 8, GEN_PAD_Y = 1 << 9, GEN_PAD_X = 1 << 10, GEN_PAD_MODE = 1 << 11
};

extern uint16_t gen_pad[2];

/* 0 when there is not enough memory */
int gen_init(void);
/* 0 when this is not a Genesis game. The data is copied and may be freed. */
int gen_load(const void *rom, size_t size);
int gen_is_pal(void);
void gen_reset(void);
/* Runs one video frame. draw = 0 keeps timing and sound but skips the picture. */
void gen_frame(int draw);
/* The picture of the last drawn frame. A pixel is a number in the palette that its line has; colours are 16-bit, red in
 * the low 5 bits (the PS2's own order). The pixels of line y start at pixels[y * GEN_PITCH + GEN_LEFT]. */
typedef struct {
    int width, height;
    const uint8_t *pixels, *line_palette;
    const uint16_t (*palettes)[256];
    int palette_count;
    const uint16_t *colours; /* not NULL: the game shows colours without a palette, and this is the picture */
} gen_picture_t;
void gen_picture(gen_picture_t *picture);
/* The same as colours, for tests: GEN_PITCH from one line to the next, the first pixel first */
const uint16_t *gen_pixels(int *width, int *height);
/* The sound of the last frame: stereo samples */
const int16_t *gen_sound(int *count);
/* Battery-backed memory; *size is 0 when the cartridge has none */
uint8_t *gen_sram(size_t *size);
/* 1 when the game has written to it since the last call */
int gen_sram_written(void);

#endif