/* bench.elf: runs the test programs beside it on the PS2 (or PCSX2, with host files on) as fast as it can.
 * Prints checksums to compare with the PC's, and where the time goes, in thousandths of a 1/60 s frame. */
#include <fcntl.h>
#include <kernel.h>
#include <malloc.h>
#include <sifrpc.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <pico/pico_int.h>
#include "../gen.h"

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
    static const char *const names[] = {"demo", "cpu0", "cpu1", "vdp0", "vdp1", "snd0", "snd1", "zed0", "zed1"};
    static u8 rom[0x80000];
    int ready;

    SifInitRpc(0);
    ready = gen_init();
    for (unsigned n = 0; n < sizeof(names) / sizeof(*names) && ready; n++) {
        char path[64];
        int fd, size, w = 0, h = 0, count, frames = n ? 60 : 180;
        u32 picture = 1, sound = 1;
        u64 drawn = 0, skipped = 0;

        snprintf(path, sizeof(path), "host:%s.md", names[n]);
        if ((fd = open(path, O_RDONLY)) < 0 || (size = read(fd, rom, sizeof(rom))) <= 0) {
            printf("BENCH no %s\n", path);
            continue;
        }
        close(fd);
        gen_load(rom, size);
        for (int i = 1; i <= frames; i++) {
            /* pictures are left out for the last third of the demo, to tell drawing from the rest */
            int draw = n || i <= 120;
            u32 a = ticks(), b;
            gen_frame(draw);
            b = ticks();
            if (i > 30) {
                if (draw)
                    drawn += b - a;
                else
                    skipped += b - a;
            }
            if (i <= 60) {
                const s16 *pcm = gen_sound(&count);
                const u16 *p = gen_pixels(&w, &h);
                sound = sum(pcm, count * 4, sound);
                for (int y = 0; y < h; y++)
                    picture = sum(p + y * GEN_PITCH, w * 2, picture);
            }
            if (i == 60)
                printf("SUM %s picture %08lx sound %08lx ram %08lx zram %08lx\n", names[n], (long)picture, (long)sound,
                       (long)sum(PicoMem.ram, 0x10000, 1), (long)sum(PicoMem.zram, 0x2000, 1));
        }
        if (n == 0)
            printf("BENCH %s frame with picture %d, without %d (of 1000)\n", names[n], SHARE(drawn, 90), SHARE(skipped, 60));
        else
            printf("BENCH %s frame %d (of 1000)\n", names[n], SHARE(drawn, 30));
    }
    printf("BENCH end\n");
    SleepThread();
}
