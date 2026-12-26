/* Portable Game Boy and Game Boy Color core: no OS or PS2 dependencies. */
#ifndef GB_CORE_H
#define GB_CORE_H

#include <stddef.h>
#include <stdint.h>

#define GB_W 160
#define GB_H 144
#define GB_PITCH 192
#define GB_AUDIO_MAX 4096
#define GB_PALETTES 6
#define GB_CLOCK_SIZE 48

enum {
    GB_OK = 0,
    GB_ERR_FORMAT = -1, /* not a Game Boy cartridge, or cut short */
    GB_ERR_MAPPER = -2, /* cartridge type not supported */
};

enum { GB_RIGHT = 1, GB_LEFT = 2, GB_UP = 4, GB_DOWN = 8, GB_A = 16, GB_B = 32, GB_SELECT = 64, GB_START = 128 };

extern uint16_t gb_fb[GB_H][GB_PITCH]; /* 5 bits each of red (lowest), green and blue; the top bit is always set */
extern uint8_t gb_pad;
extern int16_t gb_audio[GB_AUDIO_MAX][2]; /* left and right samples made by the last frame */
extern int gb_audio_count;

extern uint8_t gb_ram[0x20000]; /* cartridge RAM: the first gb_ram_size bytes are the save file when gb_battery is set */
extern int gb_ram_size, gb_battery;
extern int gb_ram_dirty; /* set on every write; the frontend clears it */
extern int gb_type;      /* the cartridge type in the header */
extern int gb_is_color, gb_has_clock;

/* The ROM image must stay in memory while the game runs. */
int gb_load(const uint8_t *rom, size_t size);
void gb_reset(void);
/* Runs to the end of the picture. draw = 0 keeps timing and sound but skips the picture. */
void gb_frame(int draw);
void gb_set_sample_rate(int hz);
/* Original games: which four shades, 0 to GB_PALETTES - 1. Color games: 0 soft, as on the real screen; 1 the full colours. */
void gb_set_palette(int n);

/* The cartridge's clock in the form other emulators add to the end of a save. now: seconds since 1970, or 0 if not known */
void gb_clock_save(uint8_t out[GB_CLOCK_SIZE], int64_t now);
void gb_clock_load(const uint8_t in[GB_CLOCK_SIZE], int64_t now);

/* For the tests */
uint8_t gb_peek(uint16_t addr);
void gb_poke(uint16_t addr, uint8_t value);

#endif