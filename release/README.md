# NES games in RiptOPL

## Set up

1. Copy the `NES` folder (with `nes.elf` in it) to the root of the drive your games are on.
2. Put your `.nes` files in that same `NES` folder. Unzip them first; subfolders are not searched.
3. Start `riptopl-packed.elf` the way you start RiptOPL now. Keep your current copy until you are happy with this one.

```
USB drive
  NES/nes.elf
  NES/Some Game.nes
  NES/SAVES/Some Game.sav    made by the emulator
  ART/Some Game_COV.png      optional cover
```

The NES tab appears when a started device has at least one `.nes` file in `NES`, and is hidden otherwise. After
adding or removing games, press SELECT on that device's tab to look again. Each device needs its own `nes.elf`.

## Box art

To get covers automatically, plug the drive into a Windows PC and double-click `covers/Get NES covers.cmd` (keep both
files in that folder together). It looks up each game in the libretro thumbnails collection on GitHub, asks whether you
want flat covers or 3D boxes, shrinks them for the PS2 and saves them in `ART`. It lists any games it could not find.
Full game titles match best.

To add one yourself, put a PNG in the `ART` folder at the root of the same drive, named exactly like the game file with `_COV` added:
`NES/Some Game.nes` uses `ART/Some Game_COV.png`. Portrait covers fit best; 256 x 360 is plenty, and the limit is
1024 pixels a side and 3 MB. Hold L3 to switch from the list to larger covers.

## Controls

| PS2 | NES |
|---|---|
| D-pad or left stick | D-pad |
| Cross or Circle | A |
| Square or Triangle | B |
| START, SELECT | START, SELECT |
| L3 + R3 | Reset |
| L1 + L2 + R1 + R2 + SELECT + START | Save and go back to RiptOPL |

The second controller is player 2. Games with a battery save about 2 seconds after they stop writing to it, and on exit.

## Try it on a PC

Needs PCSX2, already set up with your BIOS.

1. Put `.nes` files in the `NES` folder next to `pc-test`.
2. Double-click `pc-test/Test on PC.cmd`. It offers to fetch missing covers, then starts RiptOPL.
3. Press right to reach the NES tab, then Cross to play.

Do not open `riptopl-packed.elf` in PCSX2 yourself: PCSX2 then has no USB stick, so there are no games to show.

It uses your PCSX2 controls but keeps its own settings, so your normal setup is not changed. Close PCSX2 before
starting it again. Game saves stay until you add or remove games or covers; that makes a new virtual stick.

## Supported cartridges

Mappers 0, 1, 2, 3, 4, 7, 11, 66 and 71. Others show a message with the mapper number.

## Without RiptOPL

`nes.elf` works from any launcher that can pass a game path as an argument. Like POPSTARTER, a copy renamed to
`Some Game.ELF` runs `Some Game.nes` from the same folder. Started this way it reads USB drives and memory cards.
