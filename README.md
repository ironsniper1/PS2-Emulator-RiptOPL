# NES, SNES and Genesis games in RiptOPL (PlayStation 2)

Three emulators for the PlayStation 2, for NES, SNES and Sega Genesis (Mega Drive) games, plus a version of
[RiptOPL](https://github.com/NathanNeurotic/RiptOPL) with an **NES tab**, an **SNES tab**, a **Genesis tab** and box art.
The full source of everything is here. It works much like POPS does for PS1 games: put your games in a folder, pick one from the list, and
the emulator starts with that game.

![The NES tab in RiptOPL, showing the included demo game](docs/nes-tab.png)

![The SNES tab in RiptOPL, showing the included demo game](docs/snes-tab.png)

![The Genesis tab in RiptOPL, showing the included demo game](docs/genesis-tab.png)

> **Status:** tested in the PCSX2 emulator only. It has not been confirmed on a real PS2 yet, so speed and sound on
> a console are unknown. Reports are welcome.

**[Download the latest version](https://github.com/ironsniper1/PS2-NES-RiptOPL/releases)**: get the
`PS2-NES-RiptOPL` zip, which has the programs, the Windows helpers and a guide. Its notes say which consoles that version
includes; for anything newer, [build it](#building).

No games, covers or BIOS files are included. Use games you have the right to use.

## Features

**A tab for each console in RiptOPL**
- They list the games in the `NES`, `SNES` and `GENESIS` folders of your drive; each tab hides itself when it has none
- Box art in the list and in the larger cover view, flat or 3D-style
- Leaving a game returns you to RiptOPL

**NES emulator (`nes.elf`)**, written for this project
- All five NES sound channels, two controllers, and battery saves kept as files on the drive

**SNES emulator (`snes.elf`)**, a port of Snes9x 2005 with its slow parts rewritten for the PS2
- `.sfc` and `.smc` games, NTSC at 60 Hz and PAL at 50 Hz, two controllers, stereo sound
- Battery saves as `.srm` files, which Snes9x and RetroArch can also use
- About 1.6 times as fast as the plain port in a heavy test scene ([details](#speed-of-the-snes-emulator))

**Genesis emulator (`genesis.elf`)**, a port of PicoDrive with its slow parts rewritten for the PS2
- `.md`, `.gen`, `.smd` and `.bin` games, NTSC at 60 Hz and PAL at 50 Hz, two 6-button controllers, stereo sound
- Battery saves as `.srm` files, in the form RetroArch's PicoDrive core uses
- About 1.45 times as fast as the plain port in a heavy test scene ([details](#speed-of-the-genesis-emulator))

**All the emulators**
- The pixel shape of the real console on a 4:3 screen
- If a frame runs late they skip drawing, not game time, so games and music keep their speed
- Can also be used without RiptOPL

**Windows helpers**
- A script that downloads covers for the games in your folders and shrinks them for the PS2
- A double-click test that runs everything in PCSX2 with its own settings

## Using it

Unzip the [download](https://github.com/ironsniper1/PS2-NES-RiptOPL/releases), or [build it yourself](#building), then
set up your drive like this:

```
USB drive
  NES/nes.elf                    the NES emulator
  NES/Some Game.nes              your games, unzipped
  NES/SAVES/Some Game.sav        made by the emulator
  SNES/snes.elf                  the SNES emulator
  SNES/Other Game.sfc            or .smc
  SNES/SAVES/Other Game.srm      made by the emulator
  GENESIS/genesis.elf            the Genesis emulator
  GENESIS/Third Game.md          or .gen, .smd, .bin
  GENESIS/SAVES/Third Game.srm   made by the emulator
  ART/Some Game_COV.png          optional cover for an NES game
  ART/Other Game.sfc_COV.png     optional cover for an SNES game
  ART/Third Game.md_COV.png      optional cover for a Genesis game
```

Start `riptopl-packed.elf` the way you normally start RiptOPL. If USB games do not show up, turn on USB in RiptOPL's
settings.

[The player's guide](release/README.md) covers box art, starting games without RiptOPL, and testing on a PC.

### Controls

| PS2 | NES | SNES | Genesis |
|---|---|---|---|
| D-pad or left stick | D-pad | D-pad | D-pad |
| Square | B | Y | A |
| Cross | A | B | B |
| Circle | A | A | C |
| Triangle | B | X | Y |
| L1 or L2, R1 or R2 | | L, R | X, Z |
| START, SELECT | START, SELECT | START, SELECT | START, MODE |
| L3 + R3 | Reset | Reset | Reset |
| L1 + L2 + R1 + R2 + SELECT + START | Save and leave the game | The same | The same |

## Compatibility

### NES

Supported cartridge types (iNES mappers):

| Mapper | Board | Mapper | Board |
|---|---|---|---|
| 0 | NROM | 7 | AxROM |
| 1 | MMC1 | 11 | Color Dreams |
| 2 | UxROM | 66 | GxROM |
| 3 | CNROM | 71 | Camerica |
| 4 | MMC3 | | |

Other types show a message with the mapper number.

Known limits:
- No light gun, so Duck Hunt and similar games cannot be played
- Every game runs at NTSC speed (60 Hz), including games made for PAL consoles
- The picture is drawn a line at a time, so games that change it in the middle of a line may show glitches
- Games up to 4 MB

Tried so far in PCSX2, for the first moments of each game only: Super Mario Bros. + Duck Hunt (the Mario half),
Super Mario Bros. 2 and Super Mario Bros. 3.

### SNES

So far this has been tested only with test programs written for this project, **not with commercial games**. In those,
the picture and sound of every frame match the original Snes9x core, which had one bug fixed first (it read past the end of
video memory).

Known limits:
- Ordinary cartridges should do best. Games with an extra chip (Super FX, SA-1, DSP, S-DD1, SPC7110 and others) use
  Snes9x's code for it, untested here; Super FX and SA-1 games will probably be slow
- No multitap, mouse or Super Scope
- The clock in the few cartridges that have one is not saved
- Games up to 8 MB

### Speed of the SNES emulator

Time the PS2's main processor needs for one frame, measured in PCSX2, where 100% is all of a 1/60 second. The demo is made
to be heavy: every layer filled with random tiles, transparency, many sprites and eight sound channels.

| Test | Plain port | This version |
|---|---|---|
| Demo, drawing the picture | 150% | 95% |
| Demo, picture skipped | 30% | 25% |
| Processor test | 35% | 27% |
| Sound test | 47% | 38% |

PCSX2 does not imitate the PS2's memory caches, so a real console will be slower than this by an unknown amount.

### Genesis

Tested only with test programs written for this project, **not with commercial games**. In those, the picture and sound of
every frame match PicoDrive before the changes, except for one frame when a program starts drawing without a palette.

Known limits:
- Cartridges only: no Sega CD, 32X, Master System or Game Gear
- Virtua Racing's extra chip uses PicoDrive's code for it, untested here and probably slow
- No light guns, mouse or multitap
- Games up to 10 MB

### Speed of the Genesis emulator

Measured the same way as for the SNES. The demo fills both layers and the sprites with small tiles and plays all the sound
channels.

| Test | Plain port | This version |
|---|---|---|
| Demo, drawing the picture | 113% | 78% |
| Demo, picture skipped | 58% | 41% |
| Processor test (68000) | 40% | 23% |
| Second processor test (Z80) | 49% | 28% |
| Picture test | 70% | 47% |
| Sound test | 87% | 62% |

## Building

You only need this to change the code. All of it needs Linux or WSL.

### The emulators

Needs the [ps2dev](https://github.com/ps2dev/ps2dev) toolchain with PS2SDK and gsKit, and `PS2DEV`, `PS2SDK` and
`GSKIT` set.

```sh
make -C nes-emu       # writes nes-emu/build/nes.elf
make -C snes-emu      # writes snes-emu/build/snes.elf
make -C genesis-emu   # writes genesis-emu/build/genesis.elf (takes a few minutes)
```

The NES tests run on the PC and need only `gcc`:

```sh
make -C nes-emu test
```

These write small original programs for trying things out, a demo for each console and the SNES and Genesis test programs:

```sh
python3 nes-emu/tests/make_demo.py demo.nes
python3 snes-emu/tests/make_roms.py roms
python3 genesis-emu/tests/make_roms.py roms
```

`snes-emu/tests/run.c` and `genesis-emu/tests/run.c` run a game on the PC and print checksums of each frame, for comparing
two versions of the core.

### RiptOPL with the tabs

The `RiptOPL` folder is the complete source of RiptOPL at commit `8596171` with the three tabs already added. It uses its own
SDK, [ps2build](https://github.com/ps2build), which the first command downloads.

```sh
cd RiptOPL
export PS2BUILD_HOME=$HOME/ps2build       # a folder that does not exist yet
sh tools/ps2build_sdk.sh "$PS2BUILD_HOME"
export PATH="$PS2BUILD_HOME:$PATH" PS2BUILD_TOOLCHAIN=gcc
pip install -r requirements.txt
python3 tools/assets.py all               # downloads the translations and lwNBD
python3 tools/build.py                    # writes build/bin/riptopl-packed.elf
```

RiptOPL's `ship` folder is left out. It holds compiled programs by other authors, such as Ember and POPSTARTER, which
the build does not use; get them from [RiptOPL's own releases](https://github.com/NathanNeurotic/RiptOPL/releases).

To see exactly what was changed, read [riptopl-nes.patch](riptopl-nes/riptopl-nes.patch). To add the tabs to a
newer RiptOPL, run `python3 riptopl-nes/apply.py <RiptOPL folder>`; it stops if something it expects has moved.

### Testing on a PC

Copy `nes.elf` to `release/NES/`, `snes.elf` to `release/SNES/`, `genesis.elf` to `release/GENESIS/` and
`riptopl-packed.elf` to `release/`, add games to those folders, then double-click `release/pc-test/Test on PC.cmd`. It needs Windows and PCSX2 already set up with your own
BIOS.

## How it works

| Folder | Contents |
|---|---|
| `nes-emu/core` | The NES itself in portable C: CPU, picture, sound and cartridges. No PS2 code. |
| `nes-emu/ps2` | The PS2 side: files, controllers, video, sound and saves |
| `nes-emu/tests` | Tests for the core, a demo game generator and a command-line runner |
| `snes-emu/core` | Snes9x 2005, with drawing, sound mixing, memory access and timing reworked for speed |
| `snes-emu/ps2`, `snes-emu/tests` | The PS2 side and the speed test; the test programs and a command-line runner |
| `genesis-emu/core` | PicoDrive without the parts for other consoles, with its processors, drawing and sound reworked for speed |
| `genesis-emu/ps2`, `genesis-emu/tests` | The PS2 side and the speed test; the test programs and a command-line runner |
| `RiptOPL` | The full source of RiptOPL with the three tabs in it |
| `riptopl-nes` | Only the changes to RiptOPL, as a patch and as a script, for adding them to newer versions |
| `release` | The player's guide, cover downloader and PC test |

RiptOPL starts an emulator with `nes.elf <game.nes> -k -r=<elf>`. `-k` keeps RiptOPL's drivers running, so the drive
stays mounted, and `-r` names the program to return to.

## Credits and license

- [RiptOPL](https://github.com/NathanNeurotic/RiptOPL) by NathanNeurotic, a fork of
  [Open PS2 Loader](https://github.com/ps2homebrew/Open-PS2-Loader) by Ifcaro, jimmikaelkael and many others.
  The `RiptOPL` folder is their work, modified here to add the three tabs. See its [credits](RiptOPL/CREDITS).
- [Snes9x](https://www.snes9x.com/) by Gary Henderson, Jerremy Koot and many others, through libretro's
  [Snes9x 2005](https://github.com/libretro/snes9x2005) (commit `a79dfe9`), modified here for the PS2
- [PicoDrive](https://github.com/irixxxx/picodrive) by fDave, notaz, irixxxx and others (commit `ea492cc`), modified here for
  the PS2, with the FAME/C and CZ80 processor cores and MAME's sound chips. See its [authors](genesis-emu/AUTHORS).
- [PS2SDK, gsKit and the ps2dev toolchain](https://github.com/ps2dev)
- Covers are downloaded from the
  [libretro thumbnails](https://github.com/libretro-thumbnails) collection and belong to their owners.

Licensed under the Academic Free License version 3.0, the license RiptOPL uses. See [LICENSE](LICENSE). Third-party parts
inside `RiptOPL` keep their own licenses, which are next to their files.

**The exceptions are the SNES and Genesis emulators, which are free for non-commercial use only.** They may not be sold or put
in anything that is.
- `snes-emu` and `snes.elf` are Snes9x and derived from it. Their terms are in [snes-emu/copyright](snes-emu/copyright),
  which has to go with every copy.
- `genesis-emu` and `genesis.elf` are PicoDrive and derived from it. Their terms are in
  [genesis-emu/COPYING](genesis-emu/COPYING); copies of a changed version also have to include its complete source.

This is an unofficial fan project, not connected to or endorsed by Nintendo, Sega, Sony or the RiptOPL project.