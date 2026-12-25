#!/usr/bin/env python3
"""Writes the SNES programs the tests run: make_roms.py <folder>

  demo.sfc      behaves like a game: two scrolling layers, a status bar, 64 sprites moved by the CPU,
                see-through colours, music on all 8 voices. Used to measure speed.
  cpu<n>.sfc    random 65816 code. Every register is stored after every few instructions.
  ppu<n>.sfc    random video memory, and random video settings on every frame and (by HDMA) every line.
  apu<n>.sfc    random SPC700 code and random sound settings.
  save.sfc      a battery save and the controller: the first word of the save counts presses of A, the second
                collects every button seen. The screen's colour follows both. save-pal.sfc is a European copy.

The random ones mean nothing by themselves: the tests compare two builds of the emulator on them.
"""
import os
import random
import re
import sys

# ---- 65816 assembler: "mnemonic operand" lines, "label:" lines ----
OPS = {}


def ops(text):
    for item in text.split():
        name, mode, code = item.split('/')
        OPS[name, mode] = int(code, 16)


for base, name in zip(range(0, 0x100, 0x20), 'ora and eor adc sta lda cmp sbc'.split()):
    for off, mode in ((1, '(d,x)'), (3, 'd,s'), (5, 'd'), (7, '[d]'), (9, '#m'), (0xD, 'a'), (0xF, 'l'), (0x11, '(d),y'),
                      (0x12, '(d)'), (0x13, '(d,s),y'), (0x15, 'd,x'), (0x17, '[d],y'), (0x19, 'a,y'), (0x1D, 'a,x'), (0x1F, 'l,x')):
        OPS[name, mode] = base + off
del OPS['sta', '#m']
for base, name in ((0, 'asl'), (0x20, 'rol'), (0x40, 'lsr'), (0x60, 'ror'), (0xC0, 'dec'), (0xE0, 'inc')):
    for off, mode in ((6, 'd'), (0xE, 'a'), (0x16, 'd,x'), (0x1E, 'a,x')):
        OPS[name, mode] = base + off
ops('''asl/-/0a rol/-/2a lsr/-/4a ror/-/6a inc/-/1a dec/-/3a php/-/08 phd/-/0b clc/-/18 tcs/-/1b plp/-/28 pld/-/2b sec/-/38 tsc/-/3b
rti/-/40 pha/-/48 phk/-/4b cli/-/58 phy/-/5a tcd/-/5b rts/-/60 pla/-/68 rtl/-/6b sei/-/78 ply/-/7a tdc/-/7b dey/-/88 txa/-/8a
phb/-/8b tya/-/98 txs/-/9a txy/-/9b tay/-/a8 tax/-/aa plb/-/ab clv/-/b8 tsx/-/ba tyx/-/bb iny/-/c8 dex/-/ca wai/-/cb cld/-/d8 phx/-/da
stp/-/db inx/-/e8 nop/-/ea xba/-/eb sed/-/f8 plx/-/fa xce/-/fb
bpl/r/10 bmi/r/30 bvc/r/50 bvs/r/70 bra/r/80 bcc/r/90 bcs/r/b0 bne/r/d0 beq/r/f0
rep/#8/c2 sep/#8/e2 ldy/#x/a0 ldx/#x/a2 cpy/#x/c0 cpx/#x/e0 bit/#m/89
jsr/a/20 jsl/l/22 jmp/a/4c jml/l/5c jmp/(a)/6c jmp/(a,x)/7c jsr/(a,x)/fc pea/a/f4
bit/d/24 bit/a/2c bit/d,x/34 bit/a,x/3c tsb/d/04 tsb/a/0c trb/d/14 trb/a/1c stz/d/64 stz/d,x/74 stz/a/9c stz/a,x/9e
sty/d/84 stx/d/86 sty/a/8c stx/a/8e sty/d,x/94 stx/d,y/96 ldy/d/a4 ldx/d/a6 ldy/a/ac ldx/a/ae ldy/d,x/b4 ldx/d,y/b6 ldy/a,x/bc ldx/a,y/be
cpy/d/c4 cpy/a/cc cpx/d/e4 cpx/a/ec mvn/mv/54 mvp/mv/44''')


def assemble(source, origin, symbols=None):
    """Two passes. .a8 .a16 .x8 .x16 set immediate sizes (rep and sep also do); .byte places bytes."""
    labels = dict(symbols or {})
    for final in (False, True):
        out = bytearray()
        wide = {'m': 0, 'x': 0}

        def value(text):
            text = text.strip()
            if text[0] in '<>^':
                return value(text[1:]) >> {'<': 0, '>': 8, '^': 16}[text[0]] & 0xFF
            total, sign = 0, 1
            for part in re.findall(r'[+-]|[^+-]+', text):
                if part in '+-':
                    sign = 1 if part == '+' else -1
                    continue
                part = part.strip()
                total += sign * (int(part[1:], 16) if part[0] == '$' else int(part) if part[0].isdigit() else labels[part] if final else labels.get(part, origin))
            return total

        for line in source.split('\n'):
            line = line.split(';')[0].strip()
            if not line:
                continue
            if line.endswith(':'):
                labels[line[:-1]] = origin + len(out)
                continue
            name, _, arg = line.partition(' ')
            arg = arg.strip()
            if name[0] == '.':
                if name == '.byte':
                    out += bytes(value(v) & 0xFF for v in arg.split(','))
                elif name == '.word':
                    for v in arg.split(','):
                        out += (value(v) & 0xFFFF).to_bytes(2, 'little')
                else:
                    wide['m' if name[1] == 'a' else 'x'] = name.endswith('16')
                continue
            if name in ('rep', 'sep'):
                bits = value(arg[1:])
                if bits & 0x20:
                    wide['m'] = name == 'rep'
                if bits & 0x10:
                    wide['x'] = name == 'rep'
            if name in ('mvn', 'mvp'):
                src, dst = (value(v) for v in arg.split(','))
                out += bytes((OPS[name, 'mv'], dst, src))
                continue
            if (name, 'r') in OPS:
                delta = value(arg) - (origin + len(out) + 2)
                assert not final or -128 <= delta < 128, line
                out += bytes((OPS[name, 'r'], delta & 0xFF))
                continue
            if not arg:
                out.append(OPS[name, '-'])
                continue
            if arg[0] == '#':
                mode = next(m for m in ('#m', '#x', '#8') if (name, m) in OPS)
                size = 2 if mode != '#8' and wide[mode[1]] else 1
                out.append(OPS[name, mode])
                out += (value(arg[1:]) & (0xFFFF if size == 2 else 0xFF)).to_bytes(size, 'little')
                continue
            core = re.sub(r'(,[xys])', '', arg.strip('()[]').replace(')', '').replace(']', ''))
            number = value(core)
            # $xx is direct, $xxxx and labels are absolute, $xxxxxx is long
            digits = len(core) - 1 if core[0] == '$' else 4
            kind, size = ('d', 1) if digits <= 2 else ('a', 2) if digits <= 4 and (name, 'l') not in (('jsl', 'l'), ('jml', 'l')) else ('l', 3)
            mode = arg.replace(core, kind)
            out.append(OPS[name, mode])
            out += (number & (1 << 8 * size) - 1).to_bytes(size, 'little')
    return bytes(out), labels


# ---- cartridge ----
def cartridge(title, code, data=b'', battery=False, region=1):
    """LoROM: code at 00:8000 with labels reset and nmi, data from 01:8000 on"""
    program, labels = assemble(code, 0x8000)
    assert len(program) <= 0x7FC0, len(program)
    rom = bytearray(max(0x40000, 0x8000 + len(data)))
    rom[:len(program)] = program
    rom[0x8000:0x8000 + len(data)] = data
    rom[0x7FC0:0x7FD5] = title.encode().ljust(21)
    rom[0x7FD5:0x7FDC] = bytes((0x20, 2 if battery else 0, 8, 3 if battery else 0, region, 0x33, 0))
    vectors = {0x7FEA: 'nmi', 0x7FEE: 'irq', 0x7FFA: 'nmi', 0x7FFC: 'reset', 0x7FFE: 'irq'}
    for at in range(0x7FE4, 0x8000, 2):
        rom[at:at + 2] = labels.get(vectors.get(at, 'irq'), labels['irq']).to_bytes(2, 'little')
    rom[0x7FDC:0x7FE0] = b'\xff\xff\0\0'
    total = sum(rom) & 0xFFFF
    rom[0x7FDC:0x7FE0] = (total ^ 0xFFFF).to_bytes(2, 'little') + total.to_bytes(2, 'little')
    return bytes(rom)


START = '''
reset:
  sei
  clc
  xce
  rep #$38
  ldx #$1fff
  txs
  lda #$0000
  tcd
  sep #$20
  lda #$8f
  sta $2100
  stz $4200
  stz $420c
  phk
  plb
'''
END = '''
irq:
  rti
'''


def dma(dest, source, size, vram=None, mode=1):
    """Copies from the cartridge's data (an offset) to a video port"""
    text = ''
    while size:
        room = min(size, 0x8000 - source % 0x8000)
        if vram is not None:
            text += f'  ldx #{vram}\n  stx $2116\n'
            vram += room // 2
        text += f'''
  lda #{mode}
  sta $4300
  lda #{dest & 0xFF}
  sta $4301
  ldx #{0x8000 + source % 0x8000}
  stx $4302
  lda #{1 + source // 0x8000}
  sta $4304
  ldx #{room}
  stx $4305
  lda #1
  sta $420b
'''
        source += room
        size -= room
    return text


# Sends the SPC700 program at the data offset (its address in sound memory is 0x0200) by the start-up handshake
def spc_upload(source, size, entry=0x0200):
    assert size < 0x8000 and source % 0x8000 == 0
    return f'''
  rep #$30
  lda #$bbaa
spc1:
  cmp $2140
  bne spc1
  sep #$20
  ldx #$0200
  stx $2142
  lda #1
  sta $2141
  lda #$cc
  sta $2140
spc2:
  cmp $2140
  bne spc2
  ldx #0
  lda #{1 + source // 0x8000}
  pha
  plb
spc3:
  lda $8000,x
  sta $2141
  txa
  sta $2140
spc4:
  cmp $2140
  bne spc4
  inx
  cpx #{size}
  bne spc3
  phk
  plb
  ldx #{entry}
  stx $2142
  stz $2141
  txa
  lda #{(size + 1) & 0xFF or 1}
  sta $2140
spc5:
  cmp $2140
  bne spc5
'''


# ---- SPC700 ----
def spc_program(rng, code):
    """Fills in samples: a directory at 0x1000 and BRR data after it. Returns the image for 0x0200."""
    image = bytearray(0x3000)
    image[:len(code)] = code
    at = 0x1100
    for s in range(16):
        blocks = rng.randrange(2, 9)
        image[0xE00 + s * 4:0xE00 + s * 4 + 4] = at.to_bytes(2, 'little') + (at + 9 * rng.randrange(blocks)).to_bytes(2, 'little')
        for b in range(blocks):
            last = b == blocks - 1
            head = rng.randrange(6, 12) << 4 | rng.randrange(4) << 2 | (3 if last else 0)
            image[at - 0x200:at - 0x200 + 9] = bytes([head] + [rng.randrange(256) for _ in range(8)])
            at += 9
    return bytes(image)


def dsp(reg, value):
    return bytes((0x8F, reg, 0xF2, 0x8F, value, 0xF3))  # mov $f2,#reg / mov $f3,#value


def dsp_setup(rng, tame):
    code = b''
    for v in range(8):
        pitch = rng.choice((0x400, 0x600, 0x800, 0xA00, 0xC00, 0x1000, 0x1400)) if tame else rng.randrange(0x4000)
        for r, value in enumerate((rng.randrange(20, 60) if tame else rng.randrange(256), rng.randrange(20, 60) if tame else rng.randrange(256),
                                   pitch & 255, pitch >> 8, rng.randrange(16), 0x8F if tame else rng.randrange(256), 0xE0 if tame else rng.randrange(256), rng.randrange(256))):
            code += dsp(v << 4 | r, value)
    for r, value in ((0x5D, 0x10), (0x0C, 0x50), (0x1C, 0x50), (0x2C, 0x30), (0x3C, 0x30), (0x0D, 0x30), (0x6D, 0x60), (0x7D, 3),
                     (0x0F, 0x7F), (0x1F, 0 if tame else 0x20), (0x2F, 0 if tame else 0xF0), (0x2D, 0), (0x3D, 0), (0x4D, 0x0F if tame else 0xFF), (0x5C, 0), (0x6C, 0), (0x4C, 0xFF)):
        code += dsp(r, value)
    return code


def music(rng):
    """Every 32 ms: next step of a tune, new pitches and keys. Port 0 is echoed, so the CPU can see it is alive."""
    code = bytearray(dsp_setup(rng, True))
    code += bytes((0x8F, 0xFF, 0xFA, 0x8F, 0x81, 0xF1, 0xCD, 0))  # timer 0: 32 ms; x = 0
    loop = len(code)
    code += bytes((0xE4, 0xFD, 0xF0, 0xFC))       # wait: mov a,$fd / beq wait
    code += bytes((0xE4, 0xF4, 0xC4, 0xF4))       # echo port 0
    code += bytes((0x3D, 0x7D, 0x28, 0x07, 0x9F, 0x08, 0x02, 0xC4, 0xF2))  # inc x / a = voice (x & 7) << 4 | 2 / $f2 = a
    table = 0x200 + 0xC00
    code += bytes((0xF5,)) + table.to_bytes(2, 'little') + bytes((0xC4, 0xF3))        # pitch low
    code += bytes((0xAB, 0xF2, 0xF5)) + (table + 0x100).to_bytes(2, 'little') + bytes((0xC4, 0xF3))  # pitch high
    code += bytes((0x8F, 0x4C, 0xF2, 0xF5)) + (table + 0x180).to_bytes(2, 'little')[:0] + (table - 0x100).to_bytes(2, 'little') + bytes((0xC4, 0xF3))  # keys
    code += bytes((0x2F, (loop - len(code) - 2) & 0xFF))
    image = bytearray(spc_program(rng, bytes(code)))
    for i in range(256):
        pitch = int(0x600 * 2 ** (rng.choice((0, 2, 4, 7, 9, 12, 14, 16)) / 12))
        image[0xC00 + i] = pitch & 255
        if i < 256:
            image[0xD00 + i] = pitch >> 8
        image[0xB00 + i] = 1 << (i & 7)
    return bytes(image)


# ---- the programs ----
def demo():
    rng = random.Random(1)
    data = bytearray(music(rng).ljust(0x8000, b'\0'))
    # tiles: 4 bits per pixel, 512 of them, with solid, see-through and patterned ones as games have
    tiles = bytearray()
    for t in range(512):
        rows = [[0] * 8 for _ in range(8)]
        kind = t % 8
        a, b = rng.randrange(1, 16), rng.randrange(1, 16)
        for y in range(8):
            for x in range(8):
                rows[y][x] = (0, a, a if (x ^ y) & 4 else b, a if x + y > 6 else 0, rng.choice((a, b, 0)), a if y > 3 else b, a if (x - 4) ** 2 + (y - 4) ** 2 < 14 else 0, rng.randrange(16))[kind]
        for lo in (0, 2):
            for y in range(8):
                for p in (lo, lo + 1):
                    tiles.append(sum((rows[y][x] >> p & 1) << 7 - x for x in range(8)))
    maps = bytearray()
    for layer in range(3):
        for i in range(0x400):
            t = (rng.choice((1, 2, 5, 7, 9, 10, 13)) if layer == 0 else rng.choice((0, 0, 0, 3, 6, 11)) if layer == 1 else (rng.randrange(1, 64) if i < 96 else 0)) + (8 * rng.randrange(20) if layer < 2 else 0)
            maps += (t | rng.randrange(8) << 10 | rng.choice((0, 0, 0x4000, 0x8000)) | (0x2000 if layer == 2 else 0)).to_bytes(2, 'little')
    colours = b''.join(rng.randrange(0x8000).to_bytes(2, 'little') for _ in range(256))
    tiles_at = len(data)
    data += tiles
    maps_at = len(data)
    data += maps
    colours_at = len(data)
    data += colours
    code = START + dma(0x2118, tiles_at, len(tiles), 0) + dma(0x2118, maps_at, len(maps), 0x4000) + '  stz $2121\n' + dma(0x2122, colours_at, 512, mode=0)
    code = code.replace('  stx $2116\n', '  stx $2116\n  lda #$80\n  sta $2115\n')
    code += spc_upload(0, 0x3000) + '''
  lda #$09
  sta $2105
  lda #$40
  sta $2107
  lda #$44
  sta $2108
  lda #$48
  sta $2109
  stz $210b
  stz $210c
  stz $2101
  lda #$17
  sta $212c
  lda #$02
  sta $212d
  lda #$02
  sta $2130
  lda #$51
  sta $2131
  rep #$30
  ldx #0
  lda #$1234
make:
  sta $1000,x      ; position, speed of 64 objects, 8 bytes each
  asl
  bcc noeor
  eor #$1021
noeor:
  inx
  inx
  cpx #$0200
  bne make
  sep #$20
  lda #$81
  sta $4200
  lda #$0f
  sta $2100
  cli

main:
  rep #$30
  ldx #0
  ldy #0
object:
  lda $1000,x      ; x += speed, 8.8 fixed point
  clc
  adc $1004,x
  sta $1000,x
  lda $1002,x
  clc
  adc $1006,x
  sta $1002,x
  sep #$20
  lda $1001,x
  sta $0800,y
  lda $1003,x
  cmp #$d8
  bcc inside
  lda #$08
  sta $1003,x
inside:
  sta $0801,y
  txa
  lsr
  lsr
  clc
  adc #$09
  sta $0802,y
  tya
  and #$0e
  ora #$30
  sta $0803,y
  rep #$20
  phx              ; look for others near this one, as collision checks do
  phy
  lda $1000,x
  and #$ff00
  sta $10
  ldy #12
near:
  txa
  clc
  adc #$0008
  and #$01ff
  tax
  lda $1000,x
  and #$ff00
  sec
  sbc $10
  bpl positive
  eor #$ffff
  inc
positive:
  cmp #$0800
  bcs far
  inc $12
far:
  dey
  bne near
  ply
  plx
  txa
  clc
  adc #$0008
  tax
  iny
  iny
  iny
  iny
  cpx #$0200
  bne object
  inc $20
  sep #$20
  lda $20
  sta $2140
wait:
  lda $22          ; set by the NMI
  beq wait
  stz $22
  jmp main

nmi:
  rep #$30
  pha
  phx
  phy
  phd
  phb
  lda #$0000
  tcd
  sep #$20
  phk
  plb
  lda $4210
  stz $2102
  stz $2103
  ldx #$0400
  stx $4300
  ldx #$0800
  stx $4302
  stz $4304
  ldx #$0100
  stx $4305
  lda #1
  sta $420b
  rep #$20
  inc $24
  lda $24
  sep #$20
  sta $210d
  xba
  sta $210d
  xba
  lsr
  sta $210e
  stz $210e
  lda $24
  asl
  sta $210f
  stz $210f
  stz $2111
  stz $2111
  inc $22
  rep #$30
  plb
  pld
  ply
  plx
  pla
  rti
''' + END
    return cartridge('PORT SPEED DEMO', code, bytes(data))


def cpu(seed):
    """Random instructions with random data, in 8 and 16 bits, decimal mode included"""
    rng = random.Random(seed)
    blocks, calls = [], []
    memory = [m for m in OPS if m[0] not in ('jsr', 'jsl', 'jmp', 'jml', 'mvn', 'mvp', 'pea', 'rep', 'sep') and m[1] not in ('-', 'r')]
    implied = 'asl rol lsr ror inc dec clc sec clv sed cld dey txa tya txy tay tax iny dex inx nop xba tyx tcd tdc tsc'.split()
    for b in range(120):
        text = [f'block{b}:', '  rep #$30', f'  lda #{rng.randrange(65536)}', f'  ldx #{rng.randrange(0x600)}', f'  ldy #{rng.randrange(0x600)}', '  clc']
        # direct page at 0; pointers there lead to 0x0a00-0x0fff
        text += [f'  lda #{0x0A00 + rng.randrange(0x400)}', '  sta $40', '  sta $43', '  sta $50', '  lda #$0000', '  sta $42', '  tcd', f'  lda #{rng.randrange(65536)}']
        wide = [True, True]
        for i in range(24):
            if rng.random() < 0.15:
                bits, op = rng.choice((0x20, 0x10, 0x30)), rng.choice(('rep', 'sep'))
                text.append(f'  {op} #{bits}')
                for k, bit in enumerate((0x20, 0x10)):
                    if bits & bit:
                        wide[k] = op == 'rep'
            if rng.random() < 0.35:
                op = rng.choice(implied)
                text.append('  ' + op)
                if op == 'tcd':
                    text.append('  pea $0000\n  pld')
            else:
                op, mode = rng.choice(memory)
                # indexed forms need small indexes to stay in RAM
                if ',x' in mode or ',y' in mode:
                    text.append(f'  ld{"x" if ",x" in mode else "y"} #{rng.randrange(0x100)}')
                if mode == '#m' or mode == '#x':
                    arg = f'#{rng.randrange(65536 if wide[mode == "#x"] else 256)}'
                elif 'l' in mode:
                    arg = mode.replace('l', '$7e%04x' % rng.randrange(0x0800, 0x0F00))
                elif 'a' in mode:
                    arg = mode.replace('a', '$%04x' % rng.randrange(0x0800, 0x0F00))
                elif mode == '(d,x)':
                    text.append('  ldx #0')
                    arg = '($40,x)'
                elif mode == '(d,s),y':
                    text.append('  pea $0a80')
                    arg = '($01,s),y'
                elif mode == 'd,s':
                    arg = '$%02x,s' % rng.randrange(1, 0x40)
                elif '(' in mode or '[' in mode:
                    arg = mode.replace('d', rng.choice(('$40', '$50')) if '[' not in mode else '$40')
                else:
                    arg = mode.replace('d', '$%02x' % rng.randrange(0x60, 0x78 if ',' in mode else 0xFE))
                text.append(f'  {op} {arg}')
                if mode == '(d,s),y':
                    text.append(f'  {"plx" if wide[1] else "plx" + chr(10) + "  plx"}')
            if rng.random() < 0.2:
                text.append(f'  {rng.choice(("bne", "beq", "bcc", "bcs", "bpl", "bmi", "bvc", "bvs"))} skip{b}_{i}\n  inc $0e00\nskip{b}_{i}:')
        text += ['  jsr store']
        blocks.append('\n'.join(text))
    code = START + '''
  rep #$30
  ldx #0
  lda #$3579
fill:
  sta $0800,x
  asl
  bcc fill2
  eor #$1021
fill2:
  inx
  inx
  cpx #$0800
  bne fill
  stz $30
  sep #$20
  lda #$0f
  sta $2100
again:
''' + '\n'.join(blocks) + '''
  jmp again
store:             ; every register goes into a running mix at 7f:0000
  php
  rep #$30
  phx
  phy
  pha
  lda #$0000
  tcd
  ldx $30
  pla
  eor $7f0000,x
  adc $7f0002,x
  sta $7f0002,x
  pla
  eor $7f0004,x
  sta $7f0004,x
  pla
  eor $7f0006,x
  sta $7f0006,x
  sep #$20
  pla
  eor $7f0008,x
  sta $7f0008,x
  rep #$20
  cld
  txa
  clc
  adc #$000a
  and #$7fff
  sta $30
  ldx #$1ffd
  tsc
  cmp #$1000
  bcs stackok
  stz $2100
stackok:
  rts
nmi:
  rti
''' + END
    return cartridge(f'CPU TEST {seed}', code)


def ppu(seed):
    rng = random.Random(1000 + seed)
    # Mostly sparse tiles: fully random ones would hide every layer but the front one
    video = bytearray()
    for t in range(0x800):
        fill = rng.randrange(5)
        video += bytes(32) if fill == 0 else bytes(rng.randrange(256) & (rng.randrange(256) if fill < 3 else 255) for _ in range(32))
    colours = bytes(rng.randrange(256) for _ in range(512))
    sprites = bytes(rng.randrange(256) for _ in range(0x220))
    frames = 64
    regs = (0x2101, 0x2105, 0x2106, 0x2107, 0x2108, 0x2109, 0x210A, 0x210B, 0x210C, 0x210D, 0x210E, 0x210F, 0x2110, 0x2111, 0x2112, 0x2113, 0x2114, 0x211A,
            0x211B, 0x211C, 0x211D, 0x211E, 0x211F, 0x2120, 0x2123, 0x2124, 0x2125, 0x2126, 0x2127, 0x2128, 0x2129, 0x212A, 0x212B, 0x212C, 0x212D, 0x212E,
            0x212F, 0x2130, 0x2131, 0x2132, 0x2133, 0x2100)
    table = bytearray()
    for f in range(frames):
        for r in regs:
            a, b = rng.randrange(256), rng.randrange(256)
            if r == 0x2105:
                a = b = (f + seed) % 8 | rng.choice((0, 8)) | rng.choice((0, 0, 0x10, 0x30, 0xF0))
            elif r == 0x2106:
                a = b = rng.choice((0, 0, 0, a))
            elif r in (0x211B, 0x211E):  # mode 7: near life size, or nothing would show
                b = rng.choice((0, 1, 2, 0xFF))
            elif r in (0x211C, 0x211D):
                b = rng.choice((0, 0, 0xFF))
            elif r == 0x212C:
                a = b = a | 0x11
            elif r in (0x212E, 0x212F):
                a = b = rng.choice((0, a))
            elif r == 0x2133:
                a = b = rng.choice((0, 0, 0, 4, 8, 0x40, 1))
            elif r == 0x2100:
                a = b = rng.choice((15, 15, 15, 8, 3))
            table += bytes((r & 0xFF, a, b, 0))
    # HDMA: one line table per channel; each changes one register every few lines
    hdma = []
    for _ in range(24):
        r = rng.choice((0x210D, 0x210E, 0x210F, 0x2110, 0x2126, 0x2128, 0x2132, 0x212C, 0x2121, 0x2131, 0x2105, 0x211B))
        mode = 3 if r == 0x2121 else 2 if r in (0x210D, 0x210E, 0x210F, 0x2110, 0x211B) else 1 if r in (0x2126, 0x2128) else 0
        lines, body = 0, bytearray()
        while lines < 224:
            n = rng.randrange(1, 48)
            lines += n
            body.append(n)
            v = [rng.randrange(256) for _ in range((1, 2, 2, 4)[mode])]
            if r == 0x2121:
                v[1] = v[0]
            if r == 0x2105:
                v[0] &= 0x0F
            if r == 0x211B:
                v[1] &= 1
            body += bytes(v)
        hdma.append((mode, r & 0xFF, bytes(body + b'\0')))
    data = bytearray(video) + colours + sprites
    table_at = len(data) + 0x7FFF & ~0x7FFF
    data = data.ljust(table_at, b'\0') + table
    hdma_at = table_at + 0x4000
    data = data.ljust(hdma_at, b'\0')
    heads = b''
    for mode, r, body in hdma:
        heads += bytes((mode, r)) + (0x8000 + len(data) % 0x8000).to_bytes(2, 'little')
        data += body
    heads_at = len(data)
    data += heads
    bank = 1 + table_at // 0x8000
    code = START + dma(0x2118, 0, len(video), 0) + '  stz $2121\n' + dma(0x2122, 0x10000, 512, mode=0) + '  stz $2102\n  stz $2103\n' + dma(0x2104, 0x10200, 0x220, mode=0)
    code = code.replace('  stx $2116\n', '  stx $2116\n  lda #$80\n  sta $2115\n')
    code += f'''
  rep #$30
  stz $20
  stz $22
  sep #$20
  lda #$80
  sta $4200
loop:
  wai
  jmp loop
nmi:
  sep #$20
  rep #$10
  lda $4210
  lda #{bank}
  pha
  plb
  ldx $20
  ldy #{len(regs)}
each:
  lda $8000,x
  sta $24
  lda #$21
  sta $25
  lda $8001,x
  sta ($24)
  lda $8002,x
  sta ($24)
  inx
  inx
  inx
  inx
  dey
  bne each
  cpx #{len(table)}
  bne more
  ldx #0
more:
  stx $20
  ldx $22          ; three of the line tables
  ldy #0
channel:
  rep #$20
  lda {0x8000 + heads_at % 0x8000},x
  phx
  tyx
  sta $004320,x
  plx
  lda {0x8002 + heads_at % 0x8000},x
  phx
  tyx
  sta $004322,x
  sep #$20
  lda #{bank}
  sta $004324,x
  plx
  inx
  inx
  inx
  inx
  rep #$20
  tya
  clc
  adc #$0010
  tay
  sep #$20
  cpy #$0030
  bne channel
  cpx #{len(heads)}
  bne more2
  ldx #0
more2:
  stx $22
  lda #$1c
  sta $00420c
  lda $20          ; a sprite and some video memory change too
  sta $002102
  lda #0
  sta $002103
  lda $22
  sta $002104
  sta $002104
  lda #$80
  sta $002115
  rep #$20
  lda $20
  sta $002116
  sta $002118
  rti
''' + END
    # absolute addresses below 0x2000 and the registers are not in the data bank set above
    code = code.replace('  lda {', '  lda {')
    return cartridge(f'PPU TEST {seed}', code, bytes(data))


def apu(seed):
    rng = random.Random(2000 + seed)
    code = bytearray(dsp_setup(rng, seed % 2 == 0))
    code += bytes((0x8F, 0x40, 0xFA, 0x8F, 0x23, 0xFB, 0x8F, 0x11, 0xFC, 0x8F, 0x87, 0xF1))  # all three timers
    top = len(code)
    # opcode: operand kinds (i any byte, d direct page 0x20-0xdf, a absolute 0x0400-0x07ff, b bit address there)
    forms = {}
    for hi in range(16):
        h = hi << 4
        for lo, even, odd in ((4, 'd', 'd'), (5, 'a', 'a'), (6, '', 'a'), (8, 'i', 'id'), (9, 'dd', ''), (0xB, 'd', 'd')):
            forms[h | lo] = odd if hi & 1 else even
        forms[h | 2] = 'd'
    for op, args in ((0x0A, 'b'), (0x2A, 'b'), (0x4A, 'b'), (0x6A, 'b'), (0x8A, 'b'), (0xAA, 'b'), (0xCA, 'b'), (0xEA, 'b'), (0x1A, 'd'), (0x3A, 'd'), (0x5A, 'd'),
                     (0x7A, 'd'), (0x9A, 'd'), (0xBA, 'd'), (0xDA, 'd'), (0xFA, 'dd'), (0x0C, 'a'), (0x2C, 'a'), (0x4C, 'a'), (0x6C, 'a'), (0x8C, 'a'), (0xAC, 'a'), (0x0E, 'a'), (0x4E, 'a'),
                     (0x1C, ''), (0x3C, ''), (0x5C, ''), (0x7C, ''), (0x9C, ''), (0xBC, ''), (0x1D, ''), (0x3D, ''), (0xDC, ''), (0xFC, ''), (0x60, ''), (0x80, ''), (0xE0, ''), (0xED, ''), (0x9F, ''),
                     (0xCF, ''), (0x9E, ''), (0xDF, ''), (0xBE, ''), (0x5D, ''), (0x7D, ''), (0xDD, ''), (0xFD, ''), (0x8D, 'i'), (0xCD, 'i'), (0xE8, 'i'), (0x8F, 'id'), (0xCC, 'a'), (0xEC, 'a'),
                     (0xE9, 'a'), (0xC9, 'a'), (0x3E, 'd'), (0x7E, 'd'), (0x1E, 'a'), (0x5E, 'a'), (0xC8, 'i'), (0xAD, 'i'), (0xF8, 'd'), (0xD8, 'd'), (0xEB, 'd'), (0xCB, 'd'), (0x78, 'id'), (0x38, 'id'),
                     (0x18, 'id'), (0x58, 'id'), (0x98, 'id'), (0xB8, 'id'), (0x69, 'dd'), (0x29, 'dd'), (0x09, 'dd'), (0x49, 'dd'), (0x89, 'dd'), (0xA9, 'dd'), (0xD9, 'd'), (0xF9, 'd')):
        forms[op] = args
    for op in (0xD5, 0xD6, 0xF5, 0xF6, 0xC6, 0xD4, 0xDB, 0xD9, 0xF4, 0xFB, 0xF9, 0x15, 0x16, 0x35, 0x36, 0x55, 0x56, 0x75, 0x76, 0x95, 0x96, 0xB5, 0xB6):
        forms[op] = 'a' if op & 15 in (5, 6) else 'd'
    for op in (0xC6, 0xE6, 0x06, 0x26, 0x46, 0x66, 0x86, 0xA6, 0x9A, 0xBA, 0xB2, 0x92):
        forms.pop(op, None)  # (x) forms need x tamed; done below
    # indexed writes could reach the program: keep x and y small around them
    keys = sorted(forms)
    while len(code) < 0x900:
        op = rng.choice(keys)
        if op & 0x10:
            code += bytes((0xCD, rng.randrange(0x20), 0x8D, rng.randrange(0x20)))
        code.append(op)
        for kind in forms[op]:
            if kind == 'i':
                code.append(rng.randrange(256))
            elif kind == 'd':
                code.append(rng.randrange(0x20, 0xB0))
            else:
                code += (0xF00 + rng.randrange(0xE0)).to_bytes(2, 'little')
        if rng.random() < 0.06:  # sound settings
            reg = rng.choice([v << 4 | r for v in range(8) for r in range(8)] + [0x4C] * 12 + [0x5C, 0x0D, 0x2C, 0x3C, 0x2D, 0x3D, 0x4D, 0x7D, 0x0F, 0x1F, 0x2F, 0x3F, 0x4F, 0x5F, 0x6F, 0x7F])
            code += dsp(reg, 0x04 if reg == 0x5C and seed % 2 == 0 else rng.randrange(256) & (3 if reg == 0x7D else 255))
        if rng.random() < 0.04:  # talk to the CPU and read a timer
            code += bytes((0xE4, 0xF4 + rng.randrange(4), 0xC4, 0xF4 + rng.randrange(4), 0xE4, 0xFD + rng.randrange(3), 0xC4, 0x18))
        if rng.random() < 0.03:  # a branch that may be taken
            code += bytes((rng.choice((0x10, 0x30, 0x50, 0x70, 0x90, 0xB0, 0xD0, 0xF0)), 2, 0xAB, 0x19))
    code += b'\x5F' + (0x200 + top).to_bytes(2, 'little')
    image = bytearray(spc_program(rng, bytes(code)))
    assert len(code) <= 0xD00
    poke = START + spc_upload(0, 0x3000) + '''
  rep #$30
  stz $20
  sep #$20
  lda #$0f
  sta $2100
talk:              ; every answer is kept
  rep #$20
  inc $20
  lda $2140
  ldx $20
  eor $7f0000,x
  sta $7f0000,x
  lda $2142
  eor $7f0002,x
  sta $7f0002,x
  lda $20
  sta $2140
  xba
  sta $2142
  and #$003f
  tay
pause:
  dey
  bpl pause
  jmp talk
nmi:
  rti
''' + END
    return cartridge(f'APU TEST {seed}', poke, bytes(image))


def save(region):
    code = START + '''
  rep #$30
  stz $20
  lda $700004      ; a new save starts at zero
  cmp #$5a5a
  beq kept
  lda #$5a5a
  sta $700004
  lda #$0000
  sta $700000
  sta $700002
kept:
  sep #$20
  lda #$0f
  sta $2100
  lda #$81
  sta $4200
loop:
  wai
  jmp loop
nmi:
  rep #$30
  sep #$20
  lda $4210
busy:
  lda $4212
  and #$01
  bne busy
  rep #$20
  lda $4218
  tay
  eor $20          ; newly pressed
  sty $20
  and $20
  and #$0080
  beq noa
  lda $700000
  inc
  sta $700000
noa:
  tya
  beq none
  ora $700002
  sta $700002
none:
  lda $700000      ; colour: the count in green, the buttons in red and blue
  asl
  asl
  asl
  asl
  asl
  asl
  and #$03e0
  sta $22
  tya
  xba
  and #$7c1f
  ora $22
  sep #$20
  stz $2121
  sta $2122
  xba
  sta $2122
  rep #$20
  rti
''' + END
    return cartridge('SAVE TEST', code, battery=True, region=region)


if __name__ == '__main__':
    folder = sys.argv[1]
    os.makedirs(folder, exist_ok=True)
    roms = {'demo': demo(), 'save': save(1), 'save-pal': save(2)}
    for n in range(4):
        roms[f'cpu{n}'], roms[f'ppu{n}'], roms[f'apu{n}'] = cpu(n), ppu(n), apu(n)
    for name, rom in roms.items():
        with open(os.path.join(folder, name + '.sfc'), 'wb') as f:
            f.write(rom)
