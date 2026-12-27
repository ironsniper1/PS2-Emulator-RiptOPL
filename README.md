# NES, SNES, Genesis and Game Boy games in RiptOPL (PlayStation 2)

Play NES, SNES, Sega Genesis (Mega Drive), Game Boy and Game Boy Color games on a PlayStation 2, straight from the RiptOPL
game list.

This repository has four emulators for the PS2 and a version of
[RiptOPL](https://github.com/NathanNeurotic/RiptOPL) with an **NES tab**, an **SNES tab**, a **Genesis tab**, a
**GameBoy tab** and box art.
It works much like POPS does for PS1 games: put your games in a folder, pick one from the list, and the emulator starts
with that game. The full source of everything is here.

| NES | SNES |
|---|---|
| ![The NES tab in RiptOPL, showing the included demo game](docs/nes-tab.png) | ![The SNES tab in RiptOPL, showing the included demo game](docs/snes-tab.png) |
| **Genesis** | **GameBoy** |
| ![The Genesis tab in RiptOPL, showing the included demo game](docs/genesis-tab.png) | ![The GameBoy tab in RiptOPL, showing the included demo game](docs/gameboy-tab.png) |

> **Status:** works in the PCSX2 emulator on a PC. It has not been confirmed on a real PS2 yet, so speed and sound on a
> console are unknown. [Reports are welcome.](#reporting-a-problem)

**No games, covers or BIOS files are included.** Use games you have the right to use.

## Contents

- [Features](#features)
- [Download](#download)
- [Setting up your drive](#setting-up-your-drive)
- [Playing](#playing): controls, saves
- [Box art](#box-art)
- [Trying it on a PC](#trying-it-on-a-pc)
- [Compatibility](#compatibility): NES, SNES, Genesis, Game Boy
- [Speed](#speed)
- [Troubleshooting](#troubleshooting)
- [Using the emulators without RiptOPL](#using-the-emulators-without-riptopl)
- [Building from source](#building-from-source)
- [How it works](#how-it-works)
- [Credits](#credits) and [license](#license)

## Features

**In RiptOPL**
- A tab for each console, listing the games in the `NES`, `SNES`, `GENESIS` and `GB` folders of your drives. Game Boy and
  Game Boy Color games share one tab.
- A tab only shows when there is at least one game for it
- Box art in the list and in the larger cover view, flat or 3D-style
- Leaving a game returns you to RiptOPL
- Everything else in RiptOPL is still there

**The emulators**

| | NES | SNES | Genesis | Game Boy and Color |
|---|---|---|---|---|
| Program | `nes.elf` | `snes.elf` | `genesis.elf` | `gb.elf` |
| Based on | Written for this project | Snes9x 2005 | PicoDrive | Written for this project |
| Game files | `.nes` | `.sfc`, `.smc` | `.md`, `.gen`, `.smd`, `.bin` | `.gb`, `.gbc` |
| Largest game | 4 MB | 8 MB | 10 MB | 8 MB |
| NTSC, 60 Hz | Yes | Yes | Yes | Yes |
| PAL, 50 Hz | No, runs at 60 Hz | Yes | Yes | Not needed: the same game runs everywhere |
| Controllers | 2 | 2 | 2, with 6 buttons | 1 |
| Sound | Mono, 48 kHz | Stereo, 32 kHz | Stereo, 32 kHz | Stereo, 48 kHz |
| Battery saves | `.sav` | `.srm` | `.srm` | `.sav`, with the clock |

They all show the pixel shape of the real console on a 4:3 screen. When a scene is too heavy, they leave out pictures and
not game time, so games and music keep their speed.

**Windows helpers**
- A script that downloads covers for the games in your folders and shrinks them for the PS2
- A double-click test that runs everything in PCSX2 with its own settings

## Download

Ready-to-use files are on the **[Releases page](https://github.com/ironsniper1/PS2-Emulator-RiptOPL/releases)**. Get the zip
from the latest one; it has the programs, the Windows helpers and a guide.

The release notes say which consoles that version includes. The source here can be newer than the latest release; to use
something that is not released yet, [build it](#building-from-source). The compiled programs are not stored in the
repository itself.

You need:
- A PS2 that can already run homebrew programs such as RiptOPL or Open PS2 Loader
- A drive that RiptOPL can list games from. USB is what has been tested, and only in PCSX2.
- Your own games, unzipped

## Setting up your drive

1. Copy the `NES`, `SNES`, `GENESIS` and `GB` folders from the zip to the root of your drive. You only need the ones you have
   games for. Each has its emulator (`.elf`) in it, which has to stay there.
2. Put your games in them. Subfolders are not searched.
3. Copy `riptopl-packed.elf` to wherever you start RiptOPL from now, and start it the same way. Keep your current copy until
   you are happy with this one.
4. If USB games do not show up, turn on USB in RiptOPL's settings.

```
USB drive
  NES/nes.elf                    the NES emulator
  NES/Some Game.nes              your games
  NES/SAVES/Some Game.sav        made by the emulator
  SNES/snes.elf                  the SNES emulator
  SNES/Other Game.sfc            or .smc
  SNES/SAVES/Other Game.srm      made by the emulator
  GENESIS/genesis.elf            the Genesis emulator
  GENESIS/Third Game.md          or .gen, .smd, .bin
  GENESIS/SAVES/Third Game.srm   made by the emulator
  GB/gb.elf                      the Game Boy and Game Boy Color emulator
  GB/Fourth Game.gb              or .gbc
  GB/SAVES/Fourth Game.sav       made by the emulator
  ART/Some Game_COV.png          optional cover for an NES game
  ART/Other Game.sfc_COV.png     optional cover for an SNES game
  ART/Third Game.md_COV.png      optional cover for a Genesis game
  ART/Fourth Game.gb_COV.png     optional cover for a Game Boy game
```

If you use more than one drive, each one with games on it needs its own copy of the emulators.

## Playing

Move left or right in RiptOPL to the console's tab, pick a game and press Cross. After adding or removing games while RiptOPL is
running, press SELECT on that drive's own tab to look again.

### Controls

| PS2 | NES | SNES | Genesis | Game Boy |
|---|---|---|---|---|
| D-pad or left stick | D-pad | D-pad | D-pad | D-pad |
| Square | B | Y | A | B |
| Cross | A | B | B | A |
| Circle | A | A | C | A |
| Triangle | B | X | Y | B |
| L1 | | L | X | Change the colours |
| R1 | | R | Z | Change the picture size |
| L2 | | L | X | |
| R2 | | R | Z | |
| START | START | START | START | START |
| SELECT | SELECT | SELECT | MODE | SELECT |
| L3 + R3 | Reset | Reset | Reset | Reset |
| **L1 + L2 + R1 + R2 + SELECT + START** | **Save and leave** | **Save and leave** | **Save and leave** | **Save and leave** |

The second controller is player 2, except on Game Boy. The buttons cannot be changed.

On a Game Boy game, L1 goes through six sets of shades, such as grey and the green of the first Game Boy. On a Game Boy Color
game it switches between soft colours, close to the real screen, and full ones.

### Saves

These are the saves the cartridge itself made with a battery. There are no save states.

- They are kept as files in the `SAVES` folder next to the game, one per game, with the game's name.
- They are written about 2 seconds after the game stops changing its save memory, and again when you leave with the button
  combination above. **Leave that way before you switch the console off**, because some games are only saved then.
- The game carries on while a save is written.
- The new save is written beside the old one before replacing it, so losing power half way should not destroy it.
- `.srm` files are plain copies of the cartridge's memory. SNES ones work with Snes9x and RetroArch, and Genesis ones are in
  the form RetroArch's PicoDrive core uses, so you can move your progress between a PC and the PS2.
- Game Boy `.sav` files are also in the usual form, with the clock at the end for games that have one. The clock keeps running
  while the PS2 is off, as long as the PS2's own date and time are set.
- If you rename a game in RiptOPL, its save is renamed with it. If you delete a game there, its save stays.

## Box art

**Automatically, on Windows:** plug in the drive and double-click `covers/Get covers.cmd`. Keep both files in that folder together.
It looks up each game in the [libretro thumbnails](https://github.com/libretro-thumbnails) collection, asks whether you want
flat covers or 3D boxes, shrinks them for the PS2 and saves them in `ART`. At the end it lists the games it could not find.
Full titles such as `Some Game (USA)` match best.

It can also be run from PowerShell:

```powershell
.\Get-Covers.ps1 -Drive E: -Style 3D
```

| Option | What it does |
|---|---|
| `-Drive E:` | The drive, or a folder, that has the game folders in it |
| `-Style Flat` or `-Style 3D` | The kind of cover |
| `-Replace` | Also remakes covers that are already there |
| `-List` | Only shows which picture each game would get |

**By hand:** put a PNG in the `ART` folder at the root of the same drive.

| Game | Picture | Best shape |
|---|---|---|
| `NES/Some Game.nes` | `ART/Some Game_COV.png` | Portrait, 256 x 360 |
| `SNES/Other Game.sfc` | `ART/Other Game.sfc_COV.png` | Square, 256 x 256, with clear space around a wide box |
| `GENESIS/Third Game.md` | `ART/Third Game.md_COV.png` | Portrait, 256 x 360 |
| `GB/Fourth Game.gb` | `ART/Fourth Game.gb_COV.png` | Square, 256 x 256 |

All but the NES pictures keep the ending of the game file in their name, because many games came out on several consoles.
The limit is 1024 pixels a side and 3 MB. Hold L3 in RiptOPL to switch from the list to larger covers.

## Trying it on a PC

This needs Windows and [PCSX2](https://pcsx2.net/), already set up with your own BIOS.

1. Unzip the download and put games in its `NES`, `SNES`, `GENESIS` and `GB` folders.
2. Double-click `pc-test/Test on PC.cmd`. It offers to fetch missing covers, then starts RiptOPL in PCSX2.
3. Press right to reach a console's tab, then Cross to play.

The script packs the folders into a virtual USB stick for PCSX2. It uses the controls you set up in PCSX2 but keeps its own
settings, so your normal setup is not changed. Good to know:

- Do not open `riptopl-packed.elf` in PCSX2 yourself. PCSX2 then has no USB stick, so there are no games to show.
- Close PCSX2 before you start the test again.
- Adding, changing or removing games or covers makes a new virtual stick, and **saves made in earlier tests are lost**.
- If PCSX2 is not in its usual place, start `Test-OnPC.ps1` with `-Pcsx2 <path to pcsx2-qt.exe>`, and with
  `-Settings <folder>` if its settings are not in `Documents\PCSX2`.

## Compatibility

There is no full list of working games yet. The automatic checks use small test programs written for this project; the games
named below were tried by hand in PCSX2.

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

- **Tried:** the first moments of Super Mario Bros. + Duck Hunt (the Mario half), Super Mario Bros. 2 and Super Mario Bros. 3
- No light gun, so Duck Hunt and similar games cannot be played
- Every game runs at NTSC speed (60 Hz), including games made for PAL consoles
- The picture is drawn a line at a time, so games that change it in the middle of a line may show glitches

### SNES

In the test programs, the picture and sound of every frame match the original Snes9x core, which had one bug fixed first (it
read past the end of video memory).

- Ordinary cartridges should do best
- Games with an extra chip (Super FX, SA-1, DSP, S-DD1, SPC7110 and others) use Snes9x's code for it, untested here.
  Super FX and SA-1 games will probably be slow.
- No multitap, mouse or Super Scope
- The clock in the few cartridges that have one is not saved

### Genesis

In the test programs, the picture and sound of every frame match PicoDrive before the changes, except for one frame when a
program starts drawing without a palette.

- **Tried:** Sonic The Hedgehog, which played well
- Cartridges only: no Sega CD, 32X, Master System or Game Gear
- Virtua Racing's extra chip uses PicoDrive's code for it, untested here and probably slow
- No light guns, mouse or multitap

### Game Boy and Game Boy Color

Works with cartridges without a mapper and with MBC1, MBC2, MBC3 (with its clock), MBC5 or HuC1, which is nearly all of them.
Other types show a message.

- **Tried:** the first moments of Donkey Kong Land and Pokemon Crystal
- Game Boy games show in shades of one colour, not in the colours a Game Boy Color gives them
- No link cable, rumble, tilt sensor, camera or printer
- Super Game Boy borders and colours are not shown

## Speed

These tables show the time the PS2's main processor needs for one frame, where 100% is all of a 1/60 second. Lower is better.

**NES**, compared with v0.2.0

| Test | v0.2.0 | v0.2.1 |
|---|---|---|
| Super Mario Bros., average | 61% | 36% |
| Super Mario Bros. 3, average | 62% | 37% |
| Super Mario Bros. 3, heaviest frame | 78% | 43% |
| Demo, average | 63% | 40% |

The SNES and Genesis emulators are ports of existing ones, with their slow parts rewritten for the PS2. Their demos are made to be
heavy: layers filled with small tiles, many sprites and all the sound channels.

**SNES**

| Test | Plain port | This version |
|---|---|---|
| Demo, drawing the picture | 150% | 95% |
| Demo, picture skipped | 30% | 25% |
| Processor test | 35% | 27% |
| Sound test | 47% | 38% |

**Genesis**

| Test | Plain port | This version |
|---|---|---|
| Demo, drawing the picture | 113% | 78% |
| Demo, picture skipped | 58% | 41% |
| Processor test (68000) | 40% | 23% |
| Second processor test (Z80) | 49% | 28% |
| Picture test | 70% | 47% |
| Sound test | 87% | 62% |

**Game Boy**

| Test | This version |
|---|---|
| Donkey Kong Land, average | 23 to 29% |
| Donkey Kong Land, heaviest frame | 33% |
| Pokemon Crystal, average | 19 to 24% |
| Pokemon Crystal, heaviest frame | 34% |
| Heaviest test program | 41 to 44% |

They were measured in PCSX2, which does not imitate the PS2's memory caches. **A real console will be slower than this by an
unknown amount.**

### Changes since v0.3.0

The tables above were made before these changes. NES and SNES now keep their busiest data in the 16 KB of fast memory inside
the PS2's processor, and draw backgrounds with less work. On all four consoles the game no longer waits for the sound chip.

These numbers cannot be compared with the ones above. They come from a simulator that does imitate the PS2's memory caches,
over 250 frames of each game. They leave out the PS2 side: files, sound output and sending the picture to the TV. They are
estimates, not measurements on a console.

| Game | v0.3.0, average | Now, average | v0.3.0, heaviest frame | Now, heaviest frame |
|---|---|---|---|---|
| Super Mario Bros. (NES) | 27% | 20% | 29% | 22% |
| Super Mario Bros. 2 (NES) | 27% | 21% | 31% | 26% |
| Super Mario Bros. 3 (NES) | 32% | 24% | 35% | 27% |
| Super Mario World (SNES) | 76% | 66% | 123% | 110% |
| Zelda: A Link to the Past (SNES) | 56% | 46% | 66% | 54% |
| Super Mario Kart (SNES) | 49% | 43% | 54% | 48% |

By the same estimate, Sonic The Hedgehog takes 39% on average and 74% at most, and the two Game Boy games above about 20%.
Genesis and Game Boy emulation itself did not change.

## Troubleshooting

| What happens | What to try |
|---|---|
| A console's tab is missing | It hides when it finds no games. Check that the folder is at the root of the drive, that the games are unzipped, directly inside it and have an ending from the [table above](#features), and that the drive's own tab works in RiptOPL. |
| New games do not show | Press SELECT on that drive's own tab in RiptOPL to look again. |
| One game is missing from the list | Shorten its file name: names over 160 characters are left out. |
| RiptOPL says the emulator is missing | Put `nes.elf`, `snes.elf`, `genesis.elf` or `gb.elf` back in its folder on the same drive as the game. |
| "this cartridge type is not supported" | That game uses a [mapper](#compatibility) the emulator does not have. |
| "the game file is empty or too large" | The copy may be damaged; copy it again. The size limits are in the [table above](#features). |
| "this is not a valid ... game" | The file may be a zip that was renamed, a damaged copy, or a game for another console. |
| "the save could not be written" | The drive may be full or write-protected. |
| Torn or jumping lines, or crackling sound, in NES games | Update `nes.elf`. Versions before v0.2.1 could do this when a frame took too long. |
| No cover is shown | Compare the picture's name with the [examples](#box-art). All but the NES ones need the `.sfc`, `.md`, `.gb` and so on. |
| No games in PCSX2 | Start it with `Test on PC.cmd`, not by opening `riptopl-packed.elf`. |

### Reporting a problem

[Open an issue](https://github.com/ironsniper1/PS2-Emulator-RiptOPL/issues) and say:
- which console and which game (its name only, please do not attach games)
- what you saw or heard, with a photo or screenshot if you can
- whether it was on a real PS2, and which model, or in PCSX2

Reports of games that work on a real PS2 are just as useful.

## Using the emulators without RiptOPL

Each emulator can be started by any launcher that can pass a game path as an argument:

```
nes.elf <game> [-k] [-r=<elf>]
```

| Argument | Meaning |
|---|---|
| `<game>` | The full path, or just a file name in the emulator's own folder |
| `-k` | Keep the launcher's drivers running, so its drives stay mounted |
| `-r=<elf>` | The program to go back to when leaving. Without it, that is the PS2's own menu. |

They also work like POPSTARTER: a copy of `nes.elf` renamed to `Some Game.ELF` runs `Some Game.nes` from the same folder.
Renamed copies of `snes.elf`, `genesis.elf` and `gb.elf` do the same for their kinds of files. Without `-k`, the emulators load their
own drivers, for USB drives and memory cards.

## Building from source

You only need this to change the code, or to use something newer than the latest release. All of it needs Linux, or WSL on Windows.

### The emulators

Needs the [ps2dev](https://github.com/ps2dev/ps2dev) toolchain with PS2SDK and gsKit, and `PS2DEV`, `PS2SDK` and
`GSKIT` set.

```sh
make -C nes-emu       # writes nes-emu/build/nes.elf
make -C snes-emu      # writes snes-emu/build/snes.elf
make -C genesis-emu   # writes genesis-emu/build/genesis.elf (takes a few minutes)
make -C gb-emu        # writes gb-emu/build/gb.elf
```

### RiptOPL with the tabs

The `RiptOPL` folder is the complete source of RiptOPL at commit `8c64283` with the four tabs already added. It uses its own
SDK, [ps2build](https://github.com/ps2build), which the first script downloads.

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

### Adding the tabs to a newer RiptOPL

```sh
python3 riptopl-nes/apply.py <RiptOPL folder>
```

It stops if something it expects has moved. To see exactly what is changed, read
[riptopl-nes.patch](riptopl-nes/riptopl-nes.patch). Neither is needed for building the `RiptOPL` folder here, which already
has the changes.

### Trying your build

Copy `riptopl-packed.elf` to `release/`, and `nes.elf`, `snes.elf`, `genesis.elf` and `gb.elf` to the folders `NES`, `SNES`,
`GENESIS` and `GB` in it, making those folders if needed. Then add games and go on as in [Trying it on a PC](#trying-it-on-a-pc).

### Tests

The NES and Game Boy tests run on the PC and need only `gcc`, and Python for the Game Boy ones:

```sh
make -C nes-emu test
make -C gb-emu test
```

These write small original programs for trying things out: a demo for each console, and the test programs of all but the NES.

```sh
python3 nes-emu/tests/make_demo.py demo.nes
python3 snes-emu/tests/make_roms.py roms
python3 genesis-emu/tests/make_roms.py roms
python3 gb-emu/tests/make_roms.py roms
```

`snes-emu/tests/run.c` and `genesis-emu/tests/run.c` run a game on the PC and print checksums of each frame, for comparing
two versions of a core. `make -C snes-emu bench` and `make -C genesis-emu bench` build the program that measures
[speed](#speed) on the PS2.

## How it works

1. RiptOPL looks for the `NES`, `SNES`, `GENESIS` and `GB` folders on every drive it has started, and makes one list for each
   console. A tab with an empty list is hidden.
2. When you pick a game, RiptOPL starts the emulator from that game's folder with
   `<emulator>.elf <game> -k -r=<RiptOPL>`. RiptOPL's drivers keep running, so the drive stays available.
3. The emulator reads the whole game into memory and loads its save, if there is one.
4. For every frame it runs the console, queues the sound and has the PS2's graphics chip scale the picture. The sound is
   stretched or shortened very slightly to stay in step with the TV.
5. When you leave, it writes the save and starts RiptOPL again.

| Folder | Contents |
|---|---|
| `nes-emu/core` | The NES itself in portable C: CPU, picture, sound and cartridges. No PS2 code. |
| `nes-emu/ps2` | The PS2 side: files, controllers, video, sound and saves |
| `nes-emu/tests` | Tests for the core, a demo game generator and a command-line runner |
| `snes-emu/core` | Snes9x 2005, with drawing, sound mixing, memory access and timing reworked for speed |
| `snes-emu/ps2`, `snes-emu/tests` | The PS2 side and the speed test; the test programs and a command-line runner |
| `genesis-emu/core` | PicoDrive without the parts for other consoles, with its processors, drawing and sound reworked for speed |
| `genesis-emu/ps2`, `genesis-emu/tests` | The PS2 side and the speed test; the test programs and a command-line runner |
| `gb-emu/core` | The Game Boy and Game Boy Color in portable C, with no PS2 code |
| `gb-emu/ps2`, `gb-emu/tests` | The PS2 side; the tests and the test programs they use |
| `RiptOPL` | The full source of RiptOPL with the four tabs in it |
| `riptopl-nes` | Only the changes to RiptOPL, as a patch and as a script, for adding them to newer versions |
| `release` | The player's guide, cover downloader and PC test that go in the download |

The code of the four tabs is in `romsupport.cpp` and `romsupport.h`, in `riptopl-nes`.

## Credits

- [RiptOPL](https://github.com/NathanNeurotic/RiptOPL) by NathanNeurotic, a fork of
  [Open PS2 Loader](https://github.com/ps2homebrew/Open-PS2-Loader) by Ifcaro, jimmikaelkael and many others.
  The `RiptOPL` folder is their work, modified here to add the four tabs. See its [credits](RiptOPL/CREDITS).
- [Snes9x](https://www.snes9x.com/) by Gary Henderson, Jerremy Koot and many others, through libretro's
  [Snes9x 2005](https://github.com/libretro/snes9x2005) (commit `a79dfe9`), modified here for the PS2
- [PicoDrive](https://github.com/irixxxx/picodrive) by fDave, notaz, irixxxx and others (commit `ea492cc`), modified here for
  the PS2, with the FAME/C and CZ80 processor cores and MAME's sound chips. See its [authors](genesis-emu/AUTHORS).
- [PS2SDK, gsKit and the ps2dev toolchain](https://github.com/ps2dev)
- Covers are downloaded from the
  [libretro thumbnails](https://github.com/libretro-thumbnails) collection and belong to their owners.

## License

Licensed under the Academic Free License version 3.0, the license RiptOPL uses. See [LICENSE](LICENSE). Third-party parts
inside `RiptOPL` keep their own licenses, which are next to their files.

**The exceptions are the SNES and Genesis emulators, which are free for non-commercial use only.** They may not be sold or put
in anything that is.
- `snes-emu` and `snes.elf` are Snes9x and derived from it. Their terms are in [snes-emu/copyright](snes-emu/copyright),
  which has to go with every copy.
- `genesis-emu` and `genesis.elf` are PicoDrive and derived from it. Their terms are in
  [genesis-emu/COPYING](genesis-emu/COPYING); copies of a changed version also have to include its complete source.

This is an unofficial fan project, not connected to or endorsed by Nintendo, Sega, Sony or the RiptOPL project.
