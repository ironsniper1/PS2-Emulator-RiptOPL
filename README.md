# NES games in RiptOPL (PlayStation 2)

A small NES emulator for the PlayStation 2, plus a version of
[RiptOPL](https://github.com/NathanNeurotic/RiptOPL) with an **NES tab** and box art. The full source of both is here. It works much like POPS does for
PS1 games: put your games in a folder, pick one from the list, and the emulator starts with that game.

![The NES tab in RiptOPL, showing the included demo game](docs/nes-tab.png)

> **Status:** tested in the PCSX2 emulator only. It has not been confirmed on a real PS2 yet, so speed and sound on
> a console are unknown. Reports are welcome.

**[Download the latest version](https://github.com/ironsniper1/PS2-NES-RiptOPL/releases)**: get the
`PS2-NES-RiptOPL` zip, which has both programs, the Windows helpers and a guide.

No games, covers or BIOS files are included. Use games you have the right to use.

## Features

**NES tab in RiptOPL**
- Lists every `.nes` file in the `NES` folder of your drive, and hides itself when there are none
- Box art in the list and in the larger cover view, flat or 3D-style
- Leaving a game returns you to RiptOPL

**Emulator (`nes.elf`)**
- All five NES sound channels, two controllers, and battery saves kept as files on the drive
- 60 Hz picture with the pixel shape of a real NES on a 4:3 screen
- If a frame runs late it skips drawing, not game time, so games and music keep their speed
- Can also be used without RiptOPL

**Windows helpers**
- A script that downloads covers for the games in your `NES` folder and shrinks them for the PS2
- A double-click test that runs everything in PCSX2 with its own settings

## Using it

Unzip the [download](https://github.com/ironsniper1/PS2-NES-RiptOPL/releases), or [build it yourself](#building), then
set up your drive like this:

```
USB drive
  NES/nes.elf                the emulator
  NES/Some Game.nes          your games, unzipped
  NES/SAVES/Some Game.sav    made by the emulator
  ART/Some Game_COV.png      optional cover
```

Start `riptopl-packed.elf` the way you normally start RiptOPL. If USB games do not show up, turn on USB in RiptOPL's
settings.

[The player's guide](release/README.md) covers box art, starting games without RiptOPL, and testing on a PC.

### Controls

| PS2 | NES |
|---|---|
| D-pad or left stick | D-pad |
| Cross or Circle | A |
| Square or Triangle | B |
| START, SELECT | START, SELECT |
| L3 + R3 | Reset |
| L1 + L2 + R1 + R2 + SELECT + START | Save and leave the game |

## Compatibility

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

## Building

You only need this to change the code. Both builds need Linux or WSL.

### The emulator

Needs the [ps2dev](https://github.com/ps2dev/ps2dev) toolchain with PS2SDK and gsKit, and `PS2DEV`, `PS2SDK` and
`GSKIT` set.

```sh
cd nes-emu
make          # writes build/nes.elf
```

The tests run on the PC and need only `gcc`:

```sh
make test
```

`tests/make_demo.py` writes a small original NES game for trying things out:

```sh
python3 tests/make_demo.py demo.nes
```

### RiptOPL with the NES tab

The `RiptOPL` folder is the complete source of RiptOPL at commit `8596171` with the NES tab already added. It uses its
own SDK, [ps2build](https://github.com/ps2build), which the first command downloads.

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

To see exactly what was changed, read [riptopl-nes.patch](riptopl-nes/riptopl-nes.patch). To add the NES tab to a
newer RiptOPL, run `python3 riptopl-nes/apply.py <RiptOPL folder>`; it stops if something it expects has moved.
### Testing on a PC

Copy `nes.elf` to `release/NES/` and `riptopl-packed.elf` to `release/`, add `.nes` files to `release/NES/`, then
double-click `release/pc-test/Test on PC.cmd`. It needs Windows and PCSX2 already set up with your own BIOS.

## How it works

| Folder | Contents |
|---|---|
| `nes-emu/core` | The NES itself in portable C: CPU, picture, sound and cartridges. No PS2 code. |
| `nes-emu/ps2` | The PS2 side: files, controllers, video, sound and saves |
| `nes-emu/tests` | Tests for the core, a demo game generator and a command-line runner |
| `RiptOPL` | The full source of RiptOPL with the NES tab in it |
| `riptopl-nes` | Only the changes to RiptOPL, as a patch and as a script, for adding them to newer versions |
| `release` | The player's guide, cover downloader and PC test |

RiptOPL starts the emulator with `nes.elf <game.nes> -k -r=<elf>`. `-k` keeps RiptOPL's drivers running, so the drive
stays mounted, and `-r` names the program to return to.

## Credits and license

- [RiptOPL](https://github.com/NathanNeurotic/RiptOPL) by NathanNeurotic, a fork of
  [Open PS2 Loader](https://github.com/ps2homebrew/Open-PS2-Loader) by Ifcaro, jimmikaelkael and many others.
  The `RiptOPL` folder is their work, modified here to add the NES tab. See its [credits](RiptOPL/CREDITS).
- [PS2SDK, gsKit and the ps2dev toolchain](https://github.com/ps2dev)
- Covers are downloaded from the
  [libretro thumbnails](https://github.com/libretro-thumbnails/Nintendo_-_Nintendo_Entertainment_System) collection
  and belong to their owners.

Licensed under the Academic Free License version 3.0, the license RiptOPL uses. See [LICENSE](LICENSE). Third-party parts
inside `RiptOPL` keep their own licenses, which are next to their files.

This is an unofficial fan project, not connected to or endorsed by Nintendo, Sony or the RiptOPL project.