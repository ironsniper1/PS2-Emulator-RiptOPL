#!/usr/bin/env python3
"""Writes a small original NES game file for testing: make_demo.py <out.nes>

It shows a fixed status bar over a scrolling checkerboard (a sprite-0 split), a square moved with the D-pad, plays
a short tune, changes the square's colour while A is held, and counts how often it was started in battery RAM."""
import sys

FONT = {
    'N': '8CCEEFBC9C8C8C00', 'E': 'FEC0C0FCC0C0FE00', 'S': '7CC6C07C06C67C00', 'O': '7CC6C6C6C6C67C00',
    'K': 'C6CCD8F0D8CCC600', 'T': 'FC30303030303000', 'A': '386CC6FEC6C6C600', 'R': 'FCC6C6FCD8CCC600',
    '0': '7CC6CED6E6C67C00', '1': '3070303030307800', '2': '7CC6061C70C0FE00', '3': '7CC6063C06C67C00',
    '4': '1C3C6CCCFE0C0C00', '5': 'FEC0FC0606C67C00', '6': '7CC0FCC6C6C67C00', '7': 'FE060C1830303000',
    '8': '7CC6C67CC6C67C00', '9': '7CC6C67E06067C00', ' ': '0000000000000000'}
CHARS = '0123456789NESOKTAR '
tile = {c: 0x10 + i for i, c in enumerate(CHARS)}

chr_rom = bytearray(0x2000)
for i in range(8):
    chr_rom[1 * 16 + i] = 0xFF        # tile 1: solid colour 1
    chr_rom[2 * 16 + 8 + i] = 0xFF    # tile 2: solid colour 2
    chr_rom[3 * 16 + i] = chr_rom[3 * 16 + 8 + i] = 0xFF  # tile 3: solid colour 3
for c, t in tile.items():
    chr_rom[t * 16:t * 16 + 8] = bytes.fromhex(FONT[c])

code, labels, fixups = bytearray(), {}, []
ORG = 0xC000


def label(name): labels[name] = ORG + len(code)
def b(*v): code.extend(v)
def absolute(op, name): code.append(op); fixups.append((len(code), name, 'abs')); code.extend(b'\0\0')
def branch(op, name): code.append(op); fixups.append((len(code), name, 'rel')); code.append(0)
def lda(v): b(0xA9, v)
def sta(a): b(0x8D, a & 255, a >> 8)
def store(a, *vals):
    for v in vals:
        lda(v); sta(a)


# zero page: 0 frame, 1 scroll, 2 x, 3 y, 4 pad, 5 note timer, 6 note index
label('reset')
b(0x78, 0xD8, 0xA2, 0xFF, 0x9A)
store(0x2000, 0); store(0x2001, 0); store(0x4017, 0x40)
for i in range(2):
    label(f'vb{i}'); b(0x2C, 0x02, 0x20); branch(0x10, f'vb{i}')
# start counter: valid only with the marker 'NES' in front of it
for i, c in enumerate(b'NES'):
    b(0xAD, i, 0x60, 0xC9, c); branch(0xD0, 'fresh')
absolute(0x4C, 'count')
label('fresh')
for i, c in enumerate(b'NES'):
    store(0x6000 + i, c)
store(0x6003, 0xFF)
label('count')
b(0xEE, 0x03, 0x60, 0xAD, 0x03, 0x60, 0xC9, 10); branch(0x90, 'counted')
store(0x6003, 0)
label('counted')
# palette
store(0x2006, 0x3F, 0x00); b(0xA2, 0)
label('pal'); absolute(0xBD, 'palette'); sta(0x2007); b(0xE8, 0xE0, 32); branch(0xD0, 'pal')
# both name tables: a checkerboard from the row and column bits
store(0x2006, 0x20, 0x00); b(0xA0, 8, 0xA2, 0)
label('nt')
b(0x8A, 0x4A, 0x4A, 0x4A, 0x4A, 0x4A, 0x4A, 0x85, 0x10)  # row / 2 -> $10
b(0x8A, 0x4A, 0x45, 0x10, 0x29, 1, 0x18, 0x69, 1)        # ((x / 2) ^ (row / 2)) & 1, + 1
sta(0x2007); b(0xE8); branch(0xD0, 'nt'); b(0x88); branch(0xD0, 'nt')
# attribute tables: palette 0
for hi in (0x23, 0x27):
    store(0x2006, hi, 0xC0); lda(0); b(0xA2, 64)
    label(f'at{hi}'); sta(0x2007); b(0xCA); branch(0xD0, f'at{hi}')
# status bar: rows 0-3 solid colour 3, text in row 2
store(0x2006, 0x20, 0x00); lda(tile[' ']); b(0xA2, 128)
label('bar'); sta(0x2007); b(0xCA); branch(0xD0, 'bar')
store(0x2006, 0x20, 0x44)
for c in 'NES OK  START ':
    store(0x2007, tile[c])
b(0xAD, 0x03, 0x60, 0x18, 0x69, tile['0']); sta(0x2007)
store(0x2006, 0x20, 0x60); lda(3); b(0xA2, 32)  # row 3: a solid line for sprite 0 to touch
label('line'); sta(0x2007); b(0xCA); branch(0xD0, 'line')
# sprites off screen, then sprite 0 and the player
lda(0xFF); b(0xA2, 0); label('oam'); b(0x9D, 0x00, 0x02, 0xE8); branch(0xD0, 'oam')
store(0x0200, 25); store(0x0201, 1); store(0x0202, 0x20); store(0x0203, 200)
for z, v in ((0, 0), (1, 0), (2, 120), (3, 120), (4, 0), (5, 1), (6, 0)):
    b(0xA9, v, 0x85, z)
store(0x4015, 0x05); store(0x4001, 0x08); store(0x4008, 0x7F)
store(0x2000, 0x80); store(0x2001, 0x1E)
label('main')
b(0xA5, 0); label('wait'); b(0xC5, 0); branch(0xF0, 'wait')
# split: wait for last frame's flag to clear, then for this frame's hit
label('s1'); b(0x2C, 0x02, 0x20); branch(0x70, 's1')
label('s2'); b(0x2C, 0x02, 0x20); branch(0x50, 's2')
b(0xA5, 1); sta(0x2005); lda(0); sta(0x2005)
absolute(0x4C, 'main')

label('nmi')
b(0x48, 0x8A, 0x48)
store(0x2003, 0); store(0x4014, 2)
store(0x2005, 0, 0); store(0x2000, 0x80)
b(0xE6, 0, 0xE6, 1)
store(0x4016, 1, 0); b(0xA2, 8)
label('pad'); b(0xAD, 0x16, 0x40, 0x4A, 0x26, 4, 0xCA); branch(0xD0, 'pad')  # A is bit 7, right is bit 0
for bit, op, z in ((1, 0xE6, 2), (2, 0xC6, 2), (4, 0xE6, 3), (8, 0xC6, 3)):
    b(0xA5, 4, 0x29, bit); branch(0xF0, f'no{bit}'); b(op, z, op, z); label(f'no{bit}')
b(0xA5, 3); sta(0x0204); store(0x0205, 1); b(0xA5, 2); sta(0x0207)
b(0xA5, 4, 0x0A, 0xA9, 0, 0x2A); sta(0x0206)
b(0xC6, 5); branch(0xD0, 'quiet')
b(0xA9, 12, 0x85, 5, 0xA6, 6, 0xE8, 0xE0, 8); branch(0x90, 'same'); b(0xA2, 0); label('same'); b(0x86, 6)
store(0x4000, 0x86)
absolute(0xBD, 'notes'); sta(0x4002); store(0x4003, 0x08)
absolute(0xBD, 'notes'); sta(0x400A); store(0x400B, 0x08)
label('quiet')
b(0x68, 0xAA, 0x68)
label('irq'); b(0x40)
label('palette')
b(0x0F, 0x01, 0x11, 0x30) ; b(*([0x0F, 0x01, 0x11, 0x30] * 3))
b(0x0F, 0x27, 0x27, 0x27, 0x0F, 0x2A, 0x2A, 0x2A) ; b(*([0x0F, 0x16, 0x16, 0x16] * 2))
label('notes')
b(*(round(1789773 / 16 / f) - 1 - 0x000 & 0xFF for f in (523.3, 659.3, 784.0, 1046.5, 784.0, 659.3, 587.3, 784.0)))

for at, name, kind in fixups:
    to = labels[name]
    if kind == 'abs':
        code[at:at + 2] = to.to_bytes(2, 'little')
    else:
        d = to - (ORG + at + 1)
        assert -128 <= d < 128, name
        code[at] = d & 255
prg = bytearray(b'\xEA' * 0x4000)
prg[:len(code)] = code
for i, name in enumerate(('nmi', 'reset', 'irq')):
    prg[0x3FFA + i * 2:0x3FFC + i * 2] = labels[name].to_bytes(2, 'little')
# 16 KB PRG, 8 KB CHR, vertical mirroring, battery
open(sys.argv[1], 'wb').write(b'NES\x1A\x01\x01\x03\x00' + bytes(8) + prg + chr_rom)
