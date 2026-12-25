/* Portable NES core: no OS or PS2 dependencies. */
#ifndef NES_CORE_H
#define NES_CORE_H

#include <stddef.h>
#include <stdint.h>

#define NES_W 256
#define NES_H 240
#define NES_AUDIO_MAX 2048

enum {
    NES_OK = 0,
    NES_ERR_FORMAT = -1, /* not an iNES file, or cut short */
    NES_ERR_MAPPER = -2, /* cartridge type not supported */
};

/* Controller bits, in the order the NES shifts them out */
enum { NES_A = 1, NES_B = 2, NES_SELECT = 4, NES_START = 8, NES_UP = 16, NES_DOWN = 32, NES_LEFT = 64, NES_RIGHT = 128 };

extern uint8_t nes_fb[NES_H][NES_W]; /* palette indices 0..63 */
extern const uint8_t nes_palette[64][3];
extern uint8_t nes_pad[2];

extern int16_t nes_audio[NES_AUDIO_MAX]; /* mono samples made by the last frame */
extern int nes_audio_count;

extern uint8_t nes_wram[0x2000]; /* cartridge RAM: the save file when nes_battery is set */
extern int nes_battery;
extern int nes_wram_dirty; /* set on every write; the frontend clears it */
extern int nes_mapper;

/* The ROM image must stay in memory while the game runs. */
int nes_load(const uint8_t *rom, size_t size);
void nes_reset(void);
/* Runs one video frame. draw = 0 keeps timing and sound but skips the picture. */
void nes_frame(int draw);
void nes_set_sample_rate(int hz);

/* For the tests */
uint8_t nes_peek(uint16_t addr);
void nes_poke(uint16_t addr, uint8_t value);

#endif
