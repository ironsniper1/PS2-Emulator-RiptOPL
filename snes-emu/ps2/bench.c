/* bench.elf: runs the test programs beside it on the PS2 (or PCSX2, with host files on) as fast as it can.
 * Prints checksums to compare with the PC's, and where the time goes, in thousandths of a 1/60 s frame. */
#include <fcntl.h>
#include <kernel.h>
#include <malloc.h>
#include <sifrpc.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../snes.h"
#include "../core/snes9x.h"
#include "../core/memmap.h"
#include "../core/apu.h"

#define SHARE(t, count) (int)((t) * 1000 / (count) / (294912000 / 60))

static u32 ticks(void)
{
    u32 t;
    __asm__ volatile("mfc0 %0, $9" : "=r"(t));
    return t;
}

static u32 sum(const void *data, size_t size, u32 h)
{
    const u8 *p = data;
    while (size--)
        h = (h ^ *p++) * 16777619u;
    return h;
}

int main(void)
{
    static const char *const names[] = {"demo", "cpu0", "cpu1", "ppu0", "ppu1", "ppu2", "ppu3", "apu0", "apu1"};
    static s16 pcm[2 * 700];
    static u8 rom[0x40000];
    int ready;

    SifInitRpc(0);
    ready = snes_init();
    for (unsigned n = 0; n < sizeof(names) / sizeof(*names) && ready; n++) {
        char path[64];
        int fd, size, w = 0, h = 0, frames = n ? 60 : 180;
        u32 picture = 1, sound = 1;
        u64 drawn = 0, skipped = 0, mixing = 0;

        snprintf(path, sizeof(path), "host:%s.sfc", names[n]);
        if ((fd = open(path, O_RDONLY)) < 0 || (size = read(fd, rom, sizeof(rom))) <= 0) {
            printf("BENCH no %s\n", path);
            continue;
        }
        close(fd);
        snes_load(rom, size);
        for (int i = 1; i <= frames; i++) {
            int count = 533 + (i % 3 == 0);
            u32 a = ticks(), b, c;
            /* pictures are left out for the last third of the demo, to tell drawing from the rest */
            int draw = n || i <= 120;
            snes_frame(draw);
            b = ticks();
            snes_mix(pcm, count);
            c = ticks();
            if (i > 30) {
                if (draw)
                    drawn += b - a;
                else
                    skipped += b - a;
                mixing += c - b;
            }
            sound = sum(pcm, count * 4, sound);
            if (draw) {
                const u16 *p = snes_pixels(&w, &h);
                for (int y = 0; y < h; y++)
                    for (int x = 0; x < w; x++) {
                        u16 v = p[y * SNES_PITCH + x];
                        picture = (picture ^ ((v & 31) << 10 | (v & 0x3E0) | (v >> 10 & 31))) * 16777619u;
                    }
            }
            if (i == 60)
                printf("SUM %s picture %08lx sound %08lx ram %08lx aram %08lx\n", names[n], (long)picture, (long)sound,
                       (long)sum(Memory.RAM, 0x20000, 1), (long)sum(IAPU.RAM, 0x10000, 1));
        }
        if (n == 0)
            printf("BENCH %s frame with picture %d, without %d, sound %d (of 1000)\n", names[n], SHARE(drawn, 90), SHARE(skipped, 60), SHARE(mixing, 150));
        else
            printf("BENCH %s frame %d, sound %d (of 1000)\n", names[n], SHARE(drawn, 30), SHARE(mixing, 30));
    }
    printf("BENCH end\n");
    SleepThread();
}
