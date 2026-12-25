/* Runs a game on the PC and prints a line per checked frame: picture, sound and memory as checksums.
 *   run <rom> <frames> [-s step] [-o out.ppm] [-w out.wav] [-p pad] [-k draw one frame in n]
 * Two builds of the core agree when their lines agree. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../snes.h"
#include "../core/snes9x.h"
#include "../core/memmap.h"
#include "../core/apu.h"

static uint32_t sum(const void *data, size_t size, uint32_t h)
{
    const uint8_t *p = data;
    while (size--)
        h = (h ^ *p++) * 16777619u;
    return h;
}

/* The pristine core draws RGB565, the PS2 one BGR555: compare 5 bits of each */
static uint32_t rgb(uint16_t c)
{
#if defined(SNES_BGR555)
    return (c & 31) << 10 | (c & 0x3E0) | (c >> 10 & 31);
#elif defined(SNES_RGB555) /* the untouched core, built for 15-bit colour */
    return c & 0x7FFF;
#else
    return (c >> 11) << 10 | (c >> 6 & 31) << 5 | (c & 31);
#endif
}

int main(int argc, char **argv)
{
    static int16_t pcm[2 * 700];
    const char *ppm = NULL, *wav = NULL;
    int frames, step = 30, keep = 1, w = 0, h = 0, peak = 0;
    uint32_t sound = 1, picture = 1, pad = 0, bytes = 0;
    FILE *f, *out = NULL;
    size_t size;
    uint8_t *rom = malloc(SNES_ROM_MAX + 512);

    if (argc < 3 || !(f = fopen(argv[1], "rb")))
        return 2;
    size = fread(rom, 1, SNES_ROM_MAX + 512, f);
    fclose(f);
    frames = atoi(argv[2]);
    for (int i = 3; i + 1 < argc; i += 2)
        switch (argv[i][1]) {
        case 's': step = atoi(argv[i + 1]); break;
        case 'o': ppm = argv[i + 1]; break;
        case 'w': wav = argv[i + 1]; break;
        case 'p': pad = strtoul(argv[i + 1], NULL, 0); break;
        case 'k': keep = atoi(argv[i + 1]); break;
        }
    if (!snes_init() || !snes_load(rom, size)) {
        puts("refused");
        return 1;
    }
    free(rom);
    if (wav) {
        out = fopen(wav, "wb");
        fseek(out, 44, SEEK_SET);
    }
    for (int i = 1; i <= frames; i++) {
        int n = 533 + (i % 3 == 0);
        snes_pad[0] = pad;
        snes_frame(i % keep == 0);
        snes_mix(pcm, n);
        sound = sum(pcm, n * 4, sound);
        for (int k = 0; k < n * 2; k++)
            peak = abs(pcm[k]) > peak ? abs(pcm[k]) : peak;
        if (out)
            bytes += 4 * fwrite(pcm, 4, n, out);
        if (i % keep == 0) {
            const uint16_t *p = snes_pixels(&w, &h);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                    picture = (picture ^ rgb(p[y * SNES_PITCH + x])) * 16777619u;
        }
        if (i % step == 0)
            printf("%d %dx%d picture %08x sound %08x ram %08x aram %08x\n", i, w, h, picture, sound, sum(Memory.RAM, 0x20000, 1), sum(IAPU.RAM, 0x10000, 1));
    }
    fprintf(stderr, "peak %d\n", peak);
    if (out) {
        uint32_t head[11] = {0x46464952, bytes + 36, 0x45564157, 0x20746D66, 16, 0x20001, SNES_AUDIO_RATE, SNES_AUDIO_RATE * 4, 0x100004, 0x61746164, bytes};
        rewind(out);
        fwrite(head, 4, 11, out);
        fclose(out);
    }
    if (ppm) {
        const uint16_t *p = snes_pixels(&w, &h);
        f = fopen(ppm, "wb");
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int i = 0; i < w * h; i++) {
            uint32_t c = rgb(p[i / w * SNES_PITCH + i % w]);
            uint8_t b[3] = {(c >> 10) * 255 / 31, (c >> 5 & 31) * 255 / 31, (c & 31) * 255 / 31};
            fwrite(b, 1, 3, f);
        }
        fclose(f);
    }
    return 0;
}