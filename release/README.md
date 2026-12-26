# NES, SNES, Genesis and Game Boy games in RiptOPL

## Set up

1. Copy the `NES`, `SNES`, `GENESIS` and `GB` folders, each with its emulator (`.elf`) in it, to the root of the drive your games are on. You only need the ones you have games for.
2. Put your games in them. Unzip them first; subfolders are not searched.
   - `NES`: `.nes`
   - `SNES`: `.sfc` or `.smc`
   - `GENESIS` (Mega Drive): `.md`, `.gen`, `.smd` or `.bin`
   - `GB`: `.gb` (Game Boy) and `.gbc` (Game Boy Color), together in the GameBoy tab
3. Start `riptopl-packed.elf` the way you start RiptOPL now. Keep your current copy until you are happy with this one.

```
USB drive
  NES/nes.elf
  NES/Some Game.nes
  NES/SAVES/Some Game.sav        made by the emulator
  SNES/snes.elf
  SNES/Other Game.sfc
  SNES/SAVES/Other Game.srm      made by the emulator
  GENESIS/genesis.elf
  GENESIS/Third Game.md
  GENESIS/SAVES/Third Game.srm   made by the emulator
  GB/gb.elf
  GB/Fourth Game.gb
  GB/SAVES/Fourth Game.sav       made by the emulator
  GB/Fifth Game.gbc
  ART/Some Game_COV.png          optional NES cover
  ART/Other Game.sfc_COV.png     optional SNES cover, with .sfc or .smc in its name
  ART/Third Game.md_COV.png      optional Genesis cover, also with .md and so on
  ART/Fourth Game.gb_COV.png     optional Game Boy cover, with .gb or .gbc in its name
```

Each console has its own tab, which appears when a started device has at least one game for it and is hidden
otherwise. After adding or removing games, press SELECT on that device's tab to look again. Each device needs its own
copy of the emulators.

## Box art

To get covers automatically, plug the drive into a Windows PC and double-click `covers/Get covers.cmd` (keep both
files in that folder together). It looks up each game in the libretro thumbnails collection on GitHub, asks whether you
want flat covers or 3D boxes, shrinks them for the PS2 and saves them in `ART`. It lists any games it could not find.
Full game titles match best.

To add one yourself, put a PNG in the `ART` folder at the root of the same drive:

| Game | Picture | Best shape |
|---|---|---|
| `NES/Some Game.nes` | `ART/Some Game_COV.png` | Portrait, 256 x 360 |
| `SNES/Other Game.sfc` | `ART/Other Game.sfc_COV.png` | Square, 256 x 256, with clear space around a wide box |
| `GENESIS/Third Game.md` | `ART/Third Game.md_COV.png` | Portrait, 256 x 360 |
| `GB/Fourth Game.gb` | `ART/Fourth Game.gb_COV.png` | Square, 256 x 256 |
| `GB/Fifth Game.gbc` | `ART/Fifth Game.gbc_COV.png` | Square, 256 x 256 |

All but the NES pictures keep the ending of the game file in their name, because many games came out on several consoles.
The limit is 1024 pixels a side and 3 MB. Hold L3 to switch from the list to larger covers.

## Controls

| PS2 | NES | SNES | Genesis | GameBoy |
|---|---|---|---|---|
| D-pad or left stick | D-pad | D-pad | D-pad | D-pad |
| Square | B | Y | A | B |
| Cross | A | B | B | A |
| Circle | A | A | C | A |
| Triangle | B | X | Y | B |
| L1 | | L | X | Change the colours |
| R1 | | R | Z | Change the picture size |
| L2, R2 | | L, R | X, Z | |
| START, SELECT | START, SELECT | START, SELECT | START, MODE | START, SELECT |
| L3 + R3 | Reset | Reset | Reset | Reset |
| L1 + L2 + R1 + R2 + SELECT + START | Save and go back to RiptOPL | The same | The same | The same |

On a Game Boy game, L1 goes through six sets of shades, such as grey and the green of the first Game Boy. On a Game Boy
Color game it switches between soft colours, close to the real screen, and full ones.

The second controller is player 2, except on Game Boy. Games with a battery save about 2 seconds after they stop writing to it, and on
exit.

`.srm` saves are plain copies of the cartridge's memory, as Snes9x and RetroArch use, so you can move them between
those and the PS2. The `.sav` files of Game Boy games are also in the usual form, with the clock at the end for games that
have one. The clock keeps running while the PS2 is off, as long as the PS2's own date and time are set.

## Try it on a PC

Needs PCSX2, already set up with your BIOS.

1. Put games in the `NES`, `SNES`, `GENESIS` and `GB` folders next to `pc-test`.
2. Double-click `pc-test/Test on PC.cmd`. It offers to fetch missing covers, then starts RiptOPL.
3. Press right to reach the tab you want, then Cross to play.

Do not open `riptopl-packed.elf` in PCSX2 yourself: PCSX2 then has no USB stick, so there are no games to show.

It uses your PCSX2 controls but keeps its own settings, so your normal setup is not changed. Close PCSX2 before
starting it again. Game saves stay until you add or remove games or covers; that makes a new virtual stick.

## Which games work

**NES:** mappers 0, 1, 2, 3, 4, 7, 11, 66 and 71. Others show a message with the mapper number.

**SNES:** ordinary cartridges up to 8 MB. Games with an extra chip (Super FX, SA-1, DSP and others) use Snes9x's code for
it, but none have been tried here, and Super FX and SA-1 games will probably be slow. When a scene is too heavy, some
pictures are left out so the game and its music keep their speed.

**Genesis:** ordinary cartridges up to 10 MB, NTSC and PAL. No Sega CD, 32X, Master System or Game Gear games, no light
guns or mouse. Sonic The Hedgehog has been tried in PCSX2 and played well.

**Game Boy and Game Boy Color:** cartridges without a mapper and with MBC1, MBC2, MBC3 (with its clock), MBC5 or HuC1,
which is nearly all of them. Others show a message. There is no link cable, rumble, tilt sensor, camera or printer, and
Super Game Boy borders and colours are not shown. Donkey Kong Land and Pokemon Crystal have been tried in PCSX2.

## Without RiptOPL

All the emulators work from any launcher that can pass a game path as an argument. Like POPSTARTER, a copy of `nes.elf`
renamed to `Some Game.ELF` runs `Some Game.nes` from the same folder, and renamed copies of the others do
the same for their kinds of files. Started this way they read USB drives and memory cards.

## License

`snes.elf` is based on Snes9x and `genesis.elf` on PicoDrive. Both are for **non-commercial use only**. Their terms are in
`SNES/copyright.txt` and `GENESIS/copyright.txt`, which must stay with them. The changed source of both is at
https://github.com/ironsniper1/PS2-Emulator-RiptOPL.
