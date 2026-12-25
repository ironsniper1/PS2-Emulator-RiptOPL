/* The few things the Snes9x sources take from libretro's headers. */
#ifndef LIBRETRO_COMPAT_H
#define LIBRETRO_COMPAT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
struct retro_game_info {
    const char *path;
    const void *data;
    size_t size;
};
#endif