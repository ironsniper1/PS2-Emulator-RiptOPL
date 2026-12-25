/* Runs a .nes file on the PC: run_rom <rom> <frames> <out.ppm> [pad bits held from frame 10] */
#include "nes.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    static uint8_t rom[4 << 20];
    FILE *f;
    size_t n;
    int err, peak = 0;

    if (argc < 4 || !(f = fopen(argv[1], "rb")))
        return 2;
    n = fread(rom, 1, sizeof(rom), f);
    fclose(f);
    if ((err = nes_load(rom, n)) < 0) {
        printf("refused: %d (mapper %d)\n", err, nes_mapper);
        return 1;
    }
    for (int i = 0; i < atoi(argv[2]); i++) {
        nes_pad[0] = argc > 4 && i >= 10 ? atoi(argv[4]) : 0;
        nes_frame(1);
        for (int k = 0; k < nes_audio_count; k++)
            peak = abs(nes_audio[k]) > peak ? abs(nes_audio[k]) : peak;
    }
    f = fopen(argv[3], "wb");
    fprintf(f, "P6\n%d %d\n255\n", NES_W, NES_H);
    for (int i = 0; i < NES_W * NES_H; i++)
        fwrite(nes_palette[nes_fb[i / NES_W][i % NES_W] & 63], 1, 3, f);
    fclose(f);
    printf("mapper %d, battery %d, audio peak %d, wram %02x %02x %02x %02x\n", nes_mapper, nes_battery, peak, nes_wram[0], nes_wram[1], nes_wram[2], nes_wram[3]);
    return 0;
}
