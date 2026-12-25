# NES and SNES games in RiptOPL

## Set up

1. Copy the `NES` folder (with `nes.elf` in it) and the `SNES` folder (with `snes.elf`) to the root of the drive your
   games are on. You only need the ones you have games for.
2. Put `.nes` files in `NES`, and `.sfc` or `.smc` files in `SNES`. Unzip them first; subfolders are not searched.
3. Start `riptopl-packed.elf` the way you start RiptOPL now. Keep your current copy until you are happy with this one.

```
USB drive
  NES/nes.elf
  NES/Some Game.nes
  NES/SAVES/Some Game.sav        made by the emulator
  SNES/snes.elf
  SNES/Other Game.sfc
  SNES/SAVES/Other Game.srm      made by the emulator
  ART/Some Game_COV.png          optional NES cover
  ART/Other Game.sfc_COV.png     optional SNES cover, with .sfc or .smc in its name
```

Each console has its own tab, which appears when a started device has at least one game for it and is hidden
otherwise. After adding or removing games, press SELECT on that device's tab to look again. Each device needs its own
`nes.elf` and `snes.elf`.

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

SNES pictures keep `.sfc` or `.smc` in their name because many games came out on both consoles. The limit is 1024
pixels a side and 3 MB. Hold L3 to switch from the list to larger covers.

## Controls

| PS2 | NES | SNES |
|---|---|---|
| D-pad or left stick | D-pad | D-pad |
| Cross | A | B |
| Circle | A | A |
| Square | B | Y |
| Triangle | B | X |
| L1 or L2, R1 or R2 | | L, R |
| START, SELECT | START, SELECT | START, SELECT |
| L3 + R3 | Reset | Reset |
| L1 + L2 + R1 + R2 + SELECT + START | Save and go back to RiptOPL | The same |

The second controller is player 2. Games with a battery save about 2 seconds after they stop writing to it, and on
exit.

`.srm` saves are plain copies of the cartridge's memory, the same as Snes9x and RetroArch use, so you can move them
between those and the PS2.

## Try it on a PC

Needs PCSX2, already set up with your BIOS.

1. Put games in the `NES` and `SNES` folders next to `pc-test`.
2. Double-click `pc-test/Test on PC.cmd`. It offers to fetch missing covers, then starts RiptOPL.
3. Press right to reach the NES or SNES tab, then Cross to play.

Do not open `riptopl-packed.elf` in PCSX2 yourself: PCSX2 then has no USB stick, so there are no games to show.

It uses your PCSX2 controls but keeps its own settings, so your normal setup is not changed. Close PCSX2 before
starting it again. Game saves stay until you add or remove games or covers; that makes a new virtual stick.

## Which games work

**NES:** mappers 0, 1, 2, 3, 4, 7, 11, 66 and 71. Others show a message with the mapper number.

**SNES:** ordinary cartridges up to 8 MB. Games with an extra chip (Super FX, SA-1, DSP and others) use Snes9x's code for
it, but none have been tried here, and Super FX and SA-1 games will probably be slow. When a scene is too heavy, some
pictures are left out so the game and its music keep their speed.

## Without RiptOPL

Both emulators work from any launcher that can pass a game path as an argument. Like POPSTARTER, a copy of `nes.elf`
renamed to `Some Game.ELF` runs `Some Game.nes` from the same folder, and a renamed copy of `snes.elf` runs the `.sfc` or
`.smc`. Started this way they read USB drives and memory cards.

## License

`snes.elf` is based on Snes9x and is for **non-commercial use only**. Its terms are in `SNES/copyright.txt`, which must stay
with it.
