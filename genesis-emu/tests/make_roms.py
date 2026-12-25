#!/usr/bin/env python3
"""Writes the Genesis programs the tests run: make_roms.py <folder>

  demo.md       behaves like a game: two layers scrolled line by line, a status bar, 80 sprites moved and checked
                against each other by the CPU, music on five FM voices and the PSG, drums on the DAC, all from the Z80.
                Used to measure speed.
  cpu<n>.md     random 68000 code. Every register is stored after every few instructions.
  vdp<n>.md     random video memory, and random video settings on every frame and (by interrupt) every few lines.
  snd<n>.md     random FM and PSG settings.
  zed<n>.md     random Z80 code.
  still.md      a picture that seldom changes, and then only from some line down.
  direct.md     a picture made without a palette, by changing one colour all the time.
  save.md       a battery save and the controller: the first word of the save counts presses of A, the second
                collects every button seen. The screen's colour follows both. save-pal.md is a European copy.

The random ones mean nothing by themselves: the tests compare two builds of the emulator on them.
"""
import os
import random
import re
import sys

# ---- 68000 assembler: "mnemonic operands" lines, "label:" lines ----
CC = 't f hi ls cc cs ne eq vc vs pl mi ge lt gt le'.split()
SIZE = {'b': 0, 'w': 1, 'l': 2}


class Asm:
    def __init__(self, origin):
        self.origin, self.labels = origin, {}

    def value(self, text):
        total, sign = 0, 1
        for part in re.findall(r'[+-]|[^+-]+', text.strip()):
            if part in '+-':
                sign = 1 if part == '+' else -1
            else:
                part = part.strip()
                total += sign * (int(part[1:], 16) if part[0] == '$' else int(part) if part[0].isdigit() else self.labels.get(part, self.origin) if not self.final else self.labels[part])
                sign = 1
        return total

    def ea(self, text, size):
        """-> mode, register, extension words"""
        text = text.strip()
        m = re.fullmatch(r'([da])(\d)', text)
        if m:
            return 'da'.index(m[1]), int(m[2]), []
        m = re.fullmatch(r'(-?)\(a(\d)\)(\+?)', text)
        if m:
            return 4 if m[1] else 3 if m[3] else 2, int(m[2]), []
        m = re.fullmatch(r'(.*)\(a(\d),([da])(\d)\.([wl])\)', text)
        if m:
            return 6, int(m[2]), ['da'.index(m[3]) << 15 | int(m[4]) << 12 | 'wl'.index(m[5]) << 11 | self.value(m[1] or '0') & 0xFF]
        m = re.fullmatch(r'(.+)\(a(\d)\)', text)
        if m:
            return 5, int(m[2]), [self.value(m[1]) & 0xFFFF]
        if text[0] == '#':
            v = self.value(text[1:])
            return 7, 4, [v >> 16 & 0xFFFF, v & 0xFFFF] if size == 2 else [v & (0xFF if size == 0 else 0xFFFF)]
        v = self.value(text)
        return 7, 1, [v >> 16 & 0xFFFF, v & 0xFFFF]

    def line(self, text):
        name, _, rest = text.partition(' ')
        args = [a.strip() for a in re.split(r',(?![^(]*\))', rest)] if rest.strip() else []
        name, _, size = name.partition('.')
        s = SIZE.get(size, 1)
        pc = self.origin + len(self.out)

        def op(code, *eas):
            words = [code]
            for e in eas:
                words += e[2]
            return words

        if name == 'dc':
            if size == 'b':
                return bytes(self.value(a) & 0xFF for a in args)
            return b''.join((self.value(a) & (0xFFFF if size == 'w' else 0xFFFFFFFF)).to_bytes(2 if size == 'w' else 4, 'big') for a in args)
        if name in ('nop', 'rts', 'rte'):
            return [{'nop': 0x4E71, 'rts': 0x4E75, 'rte': 0x4E73}[name]]
        if name in ('move', 'movea'):
            if args[1] == 'sr':
                e = self.ea(args[0], 1)
                return op(0x46C0 | e[0] << 3 | e[1], e)
            if args[0] == 'sr':
                e = self.ea(args[1], 1)
                return op(0x40C0 | e[0] << 3 | e[1], e)
            a, b = self.ea(args[0], s), self.ea(args[1], s)
            return op((1, 3, 2)[s] << 12 | b[1] << 9 | b[0] << 6 | a[0] << 3 | a[1], a, b)
        if name == 'moveq':
            return [0x7000 | int(args[1][1]) << 9 | self.value(args[0][1:]) & 0xFF]
        if name == 'lea':
            e = self.ea(args[0], 2)
            return op(0x41C0 | int(args[1][1]) << 9 | e[0] << 3 | e[1], e)
        if name in ('jsr', 'jmp'):
            e = self.ea(args[0], 2)
            return op((0x4E80 if name == 'jsr' else 0x4EC0) | e[0] << 3 | e[1], e)
        if name in ('addq', 'subq'):
            e = self.ea(args[1], s)
            return op(0x5000 | (self.value(args[0][1:]) & 7) << 9 | (name == 'subq') << 8 | s << 6 | e[0] << 3 | e[1], e)
        if name in ('addi', 'subi', 'andi', 'ori', 'eori', 'cmpi'):
            a, b = self.ea(args[0], s), self.ea(args[1], s)
            return op({'ori': 0, 'andi': 2, 'subi': 4, 'addi': 6, 'eori': 10, 'cmpi': 12}[name] << 8 | s << 6 | b[0] << 3 | b[1], a, b)
        if name in ('clr', 'tst', 'not', 'neg'):
            e = self.ea(args[0], s)
            return op({'clr': 0x4200, 'tst': 0x4A00, 'not': 0x4600, 'neg': 0x4400}[name] | s << 6 | e[0] << 3 | e[1], e)
        if name in ('swap', 'ext'):
            return [(0x4840 if name == 'swap' else 0x4880 | (s == 2) << 6) | int(args[0][1])]
        if name in ('add', 'sub', 'and', 'or', 'cmp', 'eor', 'mulu', 'muls', 'adda', 'suba', 'cmpa'):
            base = {'add': 0xD000, 'sub': 0x9000, 'and': 0xC000, 'or': 0x8000, 'cmp': 0xB000, 'eor': 0xB000, 'mulu': 0xC0C0, 'muls': 0xC1C0}.get(name.rstrip('a') if name != 'mula' else name)
            if name in ('mulu', 'muls'):
                e = self.ea(args[0], 1)
                return op(base | int(args[1][1]) << 9 | e[0] << 3 | e[1], e)
            if args[1][0] == 'a' and args[1][1:].isdigit():
                e = self.ea(args[0], s)
                return op(base | int(args[1][1]) << 9 | (0x1C0 if s == 2 else 0xC0) | e[0] << 3 | e[1], e)
            if re.fullmatch(r'd\d', args[1]) and name != 'eor':
                e = self.ea(args[0], s)
                return op(base | int(args[1][1]) << 9 | s << 6 | e[0] << 3 | e[1], e)
            e = self.ea(args[1], s)
            return op(base | int(args[0][1]) << 9 | 0x100 | s << 6 | e[0] << 3 | e[1], e)
        if name in ('asl', 'asr', 'lsl', 'lsr', 'rol', 'ror'):
            kind = {'as': 0, 'ls': 1, 'ro': 3}[name[:2]]
            by = (self.value(args[0][1:]) & 7) << 9 if args[0][0] == '#' else int(args[0][1]) << 9 | 0x20
            return [0xE000 | by | (name[2] == 'l') << 8 | s << 6 | kind << 3 | int(args[1][1])]
        if name in ('btst', 'bset', 'bclr', 'bchg'):
            e = self.ea(args[1], 0)
            return [0x0800 | ('btst', 'bchg', 'bclr', 'bset').index(name) << 6 | e[0] << 3 | e[1], self.value(args[0][1:])] + e[2]
        if name == 'movem':  # to memory: registers first
            store = args[1][-1] in ')+' and '(' in args[1] or not re.match(r'[da]\d', args[1])
            regs, mem = args if store else args[::-1]
            mask = 0
            for part in regs.split('/'):
                a, _, b = part.partition('-')
                for r in range('da'.index(a[0]) * 8 + int(a[1]), 'da'.index((b or a)[0]) * 8 + int((b or a)[1]) + 1):
                    mask |= 1 << r
            e = self.ea(mem, 2)
            if e[0] == 4:
                mask = int(f'{mask:016b}'[::-1], 2)
            return [(0x4880 if store else 0x4C80) | (s == 2) << 6 | e[0] << 3 | e[1], mask] + e[2]
        if name[0] == 'b' or name[:2] == 'db':
            if name[:2] == 'db' and name[2:] in CC + ['ra']:
                delta = self.value(args[1]) - pc - 2
                assert not self.final or -0x8000 <= delta < 0x8000
                return [0x50C8 | CC.index(name[2:].replace('ra', 'f')) << 8 | int(args[0][1]), delta & 0xFFFF]
            cc = {'ra': 0, 'sr': 1}.get(name[1:])
            delta = self.value(args[0]) - pc - 2
            return [0x6000 | (CC.index(name[1:]) if cc is None else cc) << 8, delta & 0xFFFF]
        raise ValueError(text)

    def assemble(self, source):
        for self.final in (False, True):
            self.out = bytearray()
            for text in source.split('\n'):
                text = text.split(';')[0].strip()
                if not text:
                    continue
                if text.endswith(':'):
                    self.labels[text[:-1]] = self.origin + len(self.out)
                    continue
                words = self.line(text)
                self.out += words if isinstance(words, bytes) else b''.join(w.to_bytes(2, 'big') for w in words)
        return bytes(self.out)


# ---- cartridge ----
def rom(code, data=b'', title='TEST', regions='JUE', sram=False, hint='idle', vint='idle', pads='J6'):
    """Code runs at $200, data is at $10000."""
    asm = Asm(0x200)
    body = asm.assemble('''
start:
  move.w #$2700,sr
  move.b $a10001,d0
  andi.b #$f,d0
  beq nolock
  move.l #$53454741,$a14000
nolock:
''' + code + '''
idle:
  rte
''')
    vectors = [0xFFFF00, asm.labels['start']] + [asm.labels['idle']] * 62
    vectors[28], vectors[30] = asm.labels[hint], asm.labels[vint]
    head = b''.join(v.to_bytes(4, 'big') for v in vectors)
    text = b'SEGA GENESIS    (C)TEST 2026.DEC' + title.ljust(48).encode() * 2 + b'GM 00000000-00' + b'\0\0' + pads.ljust(16).encode()
    text += (0).to_bytes(4, 'big') + (0x3FFFF).to_bytes(4, 'big') + (0xFF0000).to_bytes(4, 'big') + (0xFFFFFF).to_bytes(4, 'big')
    text += b'RA\xf8\x20\x00\x20\x00\x01\x00\x20\x3f\xff' if sram else b' ' * 12
    text = text.ljust(0xF0) + regions.ljust(16).encode()
    out = head + text + body
    assert len(text) == 0x100 and len(out) <= 0x10000, len(out)
    out = out.ljust(0x10000, b'\xff') + data
    return out.ljust(0x40000 if len(out) <= 0x40000 else 0x80000, b'\xff')


def vdp_regs(**changes):
    regs = {0: 0x04, 1: 0x74, 2: 0x30, 3: 0x34, 4: 0x07, 5: 0x6C, 6: 0, 7: 0, 8: 0, 9: 0, 10: 0xFF, 11: 3, 12: 0x81, 13: 0x37, 14: 0, 15: 2, 16: 1, 17: 0, 18: 0}
    regs.update({int(k[1:]): v for k, v in changes.items()})
    return ''.join(f'  move.w #${0x8000 | r << 8 | v:x},$c00004\n' for r, v in regs.items())


def command(kind, address):
    code = {'vram': 1, 'cram': 3, 'vsram': 5, 'vram dma': 0x21, 'cram dma': 0x23, 'vsram dma': 0x25}[kind]
    return f'${(code & 3) << 30 | (address & 0x3FFF) << 16 | (code >> 2) << 4 | address >> 14:x}'


def dma(kind, source, target, length):
    """bytes, from the 68000's side"""
    n, s = length // 2, source >> 1
    regs = (0x9300 | n & 0xFF, 0x9400 | n >> 8, 0x9500 | s & 0xFF, 0x9600 | s >> 8 & 0xFF, 0x9700 | s >> 16 & 0x7F)
    return ''.join(f'  move.w #${r:x},$c00004\n' for r in regs) + f'  move.l #{command(kind + " dma", target)},$c00004\n'


def tile(pixel):
    return b''.join(bytes((pixel(x, y) << 4 | pixel(x + 1, y) for x in range(0, 8, 2))) for y in range(8))


Z80_LOAD = '''
  move.w #$100,$a11100
  move.w #$100,$a11200
  lea {source},a0
  lea $a00000,a1
  move.w #{last},d0
zload:
  move.b (a0)+,(a1)+
  dbra d0,zload
  move.w #0,$a11200
  moveq #40,d0
zwait:
  dbra d0,zwait
  move.w #0,$a11100
  move.w #$100,$a11200
'''


# ---- Z80 programs, by hand: labels and relative jumps only ----
def z80(parts, origin=0):
    labels, out = {}, b''
    for final in (False, True):
        out = bytearray()
        for p in parts:
            if isinstance(p, str):
                labels[p] = origin + len(out)
            elif isinstance(p, tuple):  # (opcode..., label): absolute, or relative after jr and djnz
                out += bytes(p[:-1])
                target = labels.get(p[-1], 0)
                if p[0] in (0x10, 0x18, 0x20, 0x28, 0x30, 0x38):
                    delta = target - origin - len(out) - 1
                    assert not final or -128 <= delta < 128, p
                    out.append(delta & 0xFF)
                else:
                    out += target.to_bytes(2, 'little')
            else:
                out += bytes(p)
    return bytes(out)


def music():
    """Plays: a drum sample to the DAC all the time, and at every vertical interrupt a step of the tune."""
    patch = []  # (part, register, value)
    for ch in range(5):
        part, c = ch // 3, ch % 3
        for op, (mul, tl, ar, dr, sr, rr) in enumerate(((0x71, 0x1E, 0x5F, 0x0A, 0x04, 0x24), (0x02, 0x24, 0x5F, 0x0C, 0x03, 0x24),
                                                         (0x32, 0x1C, 0x5F, 0x08, 0x05, 0x25), (0x01, 0x0A + ch, 0x9F, 0x07, 0x05, 0x37))):
            for reg, v in ((0x30, mul), (0x40, tl), (0x50, ar), (0x60, dr), (0x70, sr), (0x80, rr), (0x90, 0)):
                patch.append((part, reg + op * 4 + c, v))
        patch += [(part, 0xB0 + c, (0x32, 0x3A, 0x34, 0x2C, 0x35)[ch]), (part, 0xB4 + c, (0xC2, 0x81, 0x43, 0xC0, 0xD3)[ch])]
    patch += [(0, 0x22, 0x0B), (0, 0x2B, 0x80), (1, 0xB6, 0xC0)]
    notes = [617, 653, 692, 733, 777, 823, 872, 924, 979, 1037, 1099, 1164]
    tune, rng = [], random.Random(7)
    for step in range(32):
        chord = (0, 3, 7, 10, 12) if step % 16 < 8 else (5, 8, 0, 3, 12)
        for ch in range(5):
            semitone = chord[(ch + step * (ch > 2)) % 5]
            octave = (2, 3, 3, 4, 5)[ch] + semitone // 12
            f = notes[semitone % 12]
            tune += [octave << 3 | f >> 8, f & 0xFF]
        period = (0x1AC >> (step & 1)) + rng.randrange(4)
        tune += [0x80 | period & 15, period >> 4 & 0x3F]
    drum = bytes(max(0, min(255, int(128 + 110 * (1 - i / 2048) * ((1 if (i * i // 900) & 1 else -1) * 0.6 + rng.uniform(-0.4, 0.4))))) for i in range(2048))

    def out_fm(part):  # d = register, e = value
        base = 0x4000 + part * 2
        return [[0x7A, 0x32, base & 0xFF, base >> 8, 0x7B, 0x32, base + 1 & 0xFF, base >> 8]]
    code = [
        [0xF3, 0xED, 0x56, 0x31, 0xF0, 0x1F], (0xC3, 'main'), [0] * (0x38 - 9),
        # interrupt: one note of the tune every 8 frames
        [0xF5, 0xC5, 0xD5, 0xE5], (0x21, 'count'), [0x35], (0x20, 'done'), [0x36, 8], (0x2A, 'position'),
        [0x06, 5, 0x0E, 0],  # b = 5 voices, c = voice
        'voice', [0x79, 0xFE, 3, 0x38, 1, 0x3C, 0x57],  # key off: ld a,c / cp 3 / jr c,+1 / inc a / ld d,a
        [0x3E, 0x28, 0x32, 0, 0x40, 0x7A, 0x32, 1, 0x40],
        [0x79, 0xFE, 3], (0x30, 'high'),
        [0xC6, 0xA4, 0x32, 0, 0x40, 0x7E, 0x23, 0x32, 1, 0x40, 0x79, 0xC6, 0xA0, 0x32, 0, 0x40, 0x7E, 0x23, 0x32, 1, 0x40], (0x18, 'on'),
        'high', [0xC6, 0xA1, 0x32, 2, 0x40, 0x7E, 0x23, 0x32, 3, 0x40, 0x79, 0xC6, 0x9D, 0x32, 2, 0x40, 0x7E, 0x23, 0x32, 3, 0x40],
        'on', [0x3E, 0x28, 0x32, 0, 0x40, 0x7A, 0xF6, 0xF0, 0x32, 1, 0x40, 0x0C], (0x10, 'voice'),
        [0x7E, 0x23, 0x32, 0x11, 0x7F, 0x7E, 0x23, 0x32, 0x11, 0x7F, 0x3E, 0x94, 0x32, 0x11, 0x7F],
        (0x11, 'tune_end'), [0xB7, 0xED, 0x52, 0x19], (0x38, 'keep'), (0x21, 'tune'), 'keep', (0x22, 'position'),
        'done', [0x3E, 0x2A, 0x32, 0, 0x40, 0xE1, 0xD1, 0xC1, 0xF1, 0xFB, 0xC9],
        'main', (0x21, 'patch'), (0x01, 'patch_count'),
        'setup', [0x7E, 0x23, 0x56, 0x23, 0x5E, 0x23, 0xB7], (0x20, 'second'), *out_fm(0), (0x18, 'next'), 'second', *out_fm(1),
        'next', [0x0B, 0x78, 0xB1], (0x20, 'setup'),
        [0x3E, 0x2A, 0x32, 0, 0x40, 0xFB],
        'again', (0x21, 'drum'), [0x01, 0, 8],
        'sample', [0xF3, 0x3E, 0x2A, 0x32, 0, 0x40, 0x7E, 0x32, 1, 0x40, 0xFB, 0x23, 0x16, 16], 'delay', [0x15], (0x20, 'delay'), [0x0B, 0x78, 0xB1], (0x20, 'sample'), (0x18, 'again'),
        'count', [1], 'position', 'tune_pointer', (0, 'tune')]
    # 'position' holds a word: the address of the tune
    code[-1:] = []
    flat = bytes(v for p in patch for v in p)
    tail = ['tune', tune, 'tune_end', 'patch', flat, 'drum', drum]
    head = [p for p in code]
    # sizes are known after one pass: fill in the count and the pointer
    probe = z80([(p[0], 'main') if isinstance(p, tuple) and p[-1] == 'patch_count' else p for p in head] + [[0, 0]] + tail)
    start = len(probe) - len(drum) - len(flat) - len(tune)
    head = [[1, len(patch) & 0xFF, len(patch) >> 8] if isinstance(p, tuple) and p[-1] == 'patch_count' else p for p in head]
    return z80(head + [[start & 0xFF, start >> 8]] + tail)


def demo():
    rng = random.Random(3)
    driver = music()
    assert len(driver) < 0x1F00, len(driver)
    tiles = [tile(lambda x, y: 0)]
    for i in range(1, 64):  # ground and clouds, some half see-through
        kind, a, b = i % 4, rng.randrange(1, 16), rng.randrange(1, 16)
        tiles.append(tile(lambda x, y: (a if (x ^ y) & 4 else b) if kind == 0 else (a if (x + y) & 2 else 0) if kind == 1 else
                          (1 + (x + y * 3 + i) % 15) if kind == 2 else (a if (x - 4) ** 2 + (y - 4) ** 2 < 12 else 0)))
    for i in range(64):  # 16 sprites of 2x2 tiles
        cx, cy = (i // 2 % 2) * 8, (i % 2) * 8
        tiles.append(tile(lambda x, y: (1 + (i // 4 + (x + cx) // 3 + (y + cy) // 3) % 15) if (x + cx - 7.5) ** 2 + (y + cy - 7.5) ** 2 < 56 else 0))
    tiles = b''.join(tiles)
    plane_a = b''.join((0 if y < 10 and rng.random() < 0.8 else rng.randrange(1, 64) | rng.randrange(4) << 13 | rng.randrange(4) << 11 | (rng.random() < 0.2) << 15).to_bytes(2, 'big') for y in range(32) for x in range(64))
    plane_b = b''.join((rng.randrange(1, 64) | rng.randrange(4) << 13).to_bytes(2, 'big') for y in range(32) for x in range(64))
    window = b''.join((rng.randrange(1, 64) | 0x8000).to_bytes(2, 'big') for y in range(32) for x in range(64))
    colours = b''.join((0 if i % 16 == 0 else rng.randrange(8) << 9 | rng.randrange(8) << 5 | rng.randrange(8) << 1).to_bytes(2, 'big') for i in range(64))
    wave = b''.join(int(24 * __import__('math').sin(i * 6.28318 / 256)).to_bytes(2, 'big', signed=True) for i in range(512))
    objects = b''.join(b''.join(v.to_bytes(2, 'big', signed=True) for v in (rng.randrange(16, 300) * 16, rng.randrange(16, 200) * 16, rng.randrange(-40, 40) or 7, rng.randrange(-40, 40) or 5)) for i in range(80))
    data, at = b'', {}
    for name, piece in (('tiles', tiles), ('a', plane_a), ('b', plane_b), ('win', window), ('pal', colours), ('wave', wave), ('objects', objects), ('driver', driver)):
        at[name] = 0x10000 + len(data)
        data += piece + b'\0' * (-len(piece) & 0xFF)
    code = vdp_regs(r1=0x34, r18=3, r11=3) + f'''
  lea $ff0000,a0
  move.w #$3fbf,d0
  moveq #0,d1
wipe:
  move.l d1,(a0)+
  dbra d0,wipe
''' + dma('vram', at['tiles'], 0, len(tiles)) + dma('vram', at['a'], 0xC000, 4096) + dma('vram', at['b'], 0xE000, 4096) + dma('vram', at['win'], 0xD000, 4096) + dma('cram', at['pal'], 0, 128) + f'''
  lea ${at['objects']:x},a0
  lea $ff1000,a1
  move.w #319,d0
copy:
  move.w (a0)+,(a1)+
  dbra d0,copy
''' + Z80_LOAD.format(source=f"${at['driver']:x}", last=len(driver) - 1) + f'''
  move.w #$8174,$c00004
  move.w #$2300,sr
frame:
  ; objects: move, bounce, build the sprite table
  lea $ff1000,a0
  lea $ff2000,a1
  moveq #0,d6
  move.w #79,d7
object:
  move.w (a0),d0
  move.w 2(a0),d1
  add.w 4(a0),d0
  add.w 6(a0),d1
  cmpi.w #0,d0
  blt turnx
  cmpi.w #4864,d0
  blt okx
turnx:
  neg.w 4(a0)
  add.w 4(a0),d0
okx:
  cmpi.w #256,d1
  blt turny
  cmpi.w #3328,d1
  blt oky
turny:
  neg.w 6(a0)
  add.w 6(a0),d1
oky:
  move.w d0,(a0)+
  move.w d1,(a0)+
  addq.l #4,a0
  asr.w #4,d0
  asr.w #4,d1
  addi.w #128,d0
  addi.w #128,d1
  move.w d1,(a1)+
  addq.w #1,d6
  move.w d6,d2
  cmpi.w #80,d2
  bne linked
  moveq #0,d2
linked:
  ori.w #$500,d2
  move.w d2,(a1)+
  move.w d6,d2
  andi.w #15,d2
  lsl.w #2,d2
  addi.w #64,d2
  move.w d6,d3
  andi.w #$33,d3
  lsl.w #8,d3
  lsl.w #1,d3
  or.w d3,d2
  move.w d2,(a1)+
  move.w d0,(a1)+
  dbra d7,object
  ; every eighth object against all the others
  lea $ff1000,a0
  moveq #0,d5
  move.w #9,d7
outer:
  lea $ff1000,a2
  move.w #79,d6
inner:
  move.w (a0),d0
  sub.w (a2),d0
  bpl positive
  neg.w d0
positive:
  cmpi.w #200,d0
  bgt apart
  move.w 2(a0),d1
  sub.w 2(a2),d1
  bpl positive2
  neg.w d1
positive2:
  cmpi.w #200,d1
  bgt apart
  addq.w #1,d5
apart:
  addq.l #8,a2
  dbra d6,inner
  lea 64(a0),a0
  dbra d7,outer
  move.w d5,$ff0010
  ; a line scroll table: each layer at its own speed, the lower half rippling
  lea $ff3000,a1
  lea ${at['wave']:x},a2
  move.w $ff0002,d4
  move.w d4,d0
  neg.w d0
  move.w d0,d1
  asr.w #1,d1
  andi.w #255,d4
  add.w d4,d4
  lea 0(a2,d4.w),a2
  move.w #111,d7
upper:
  move.w d0,(a1)+
  move.w d1,(a1)+
  dbra d7,upper
  move.w #111,d7
lower:
  move.w (a2)+,d2
  add.w d0,d2
  move.w d2,(a1)+
  move.w d1,(a1)+
  dbra d7,lower
  move.w #1,$ff0000
wait:
  tst.w $ff0000
  bne wait
  bra frame
vertical:
  movem.l d0-d1/a0,-(a7)
  tst.w $ff0000
  beq late
''' + dma('vram', 0xFF2000, 0xD800, 640) + dma('vram', 0xFF3000, 0xDC00, 896) + '''
  addq.w #1,$ff0002
  move.w $ff0002,d0
  lsr.w #2,d0
  move.l #$40000010,$c00004
  move.w d0,$c00000
  lsr.w #1,d0
  move.w d0,$c00000
  andi.w #15,d0
  lsl.w #4,d0
  ori.w #$e0,d0
  move.l #$c01e0000,$c00004
  move.w d0,$c00000
  clr.w $ff0000
late:
  movem.l (a7)+,d0-d1/a0
  rte
'''
    return rom(code, data, 'DEMO', vint='vertical')


# ---- random 68000 code ----
def random_cpu(seed):
    rng = random.Random(seed)
    words = []

    def emit(*w):
        words.extend(x & 0xFFFF for x in w)

    def ea(size, kinds):
        """kinds: d a m(emory) c(ontrol memory) p(c and immediate)"""
        choice = []
        if 'd' in kinds: choice += [0] * 4
        if 'a' in kinds and size: choice += [1]
        if 'm' in kinds: choice += [2, 3, 4, 5, 6, 7, 8]
        if 'c' in kinds: choice += [2, 5, 6, 7, 8]
        if 'p' in kinds: choice += [9, 9, 10, 11]
        mode, reg = rng.choice(choice), rng.randrange(6 if True else 8)
        even = lambda v: v & ~1 if size else v
        if mode == 0: return rng.randrange(8), []
        if mode in (1, 2, 3, 4): return mode << 3 | reg, []
        if mode == 5: return 0x28 | reg, [even(rng.randrange(-0x400, 0x400))]
        index = rng.randrange(8) << 12 | (even(rng.randrange(0, 256)) & 0xFF)
        if mode == 6: return 0x30 | reg, [index]
        if mode == 7: return 0x39, [0xFF, even(rng.randrange(0x2000, 0xE000))]
        if mode == 8: return 0x38, [even(rng.randrange(0x8000, 0xE000))]
        if mode == 9: return 0x3C, [rng.randrange(0x10000)] if size < 2 else [rng.randrange(0x10000), rng.randrange(0x10000)]
        if mode == 10: return 0x3A, [even(rng.randrange(-0x100, 0x400))]
        return 0x3B, [index]

    def imm(size):
        return [rng.randrange(0x100)] if size == 0 else [rng.randrange(0x10000) for _ in range(size)]

    def one():
        k, s = rng.randrange(22), rng.randrange(3)
        d, d2 = rng.randrange(8), rng.randrange(8)
        if k < 4:  # move
            a, ax = ea(s, 'damp')
            b, bx = ea(s, 'dm')
            emit((1, 3, 2)[s] << 12 | (b & 7) << 9 | (b >> 3) << 6 | a, *ax, *bx)
        elif k < 7:  # op ea,dn
            a, ax = ea(s, 'dmp')
            emit(rng.choice((0x8000, 0x9000, 0xB000, 0xC000, 0xD000)) | d << 9 | s << 6 | a, *ax)
        elif k == 7:  # op dn,mem
            a, ax = ea(s, 'm')
            emit(rng.choice((0x8100, 0x9100, 0xB100, 0xC100, 0xD100)) | d << 9 | s << 6 | a, *ax)
        elif k == 8:  # immediate
            a, ax = ea(s, 'dm')
            emit(rng.choice((0, 2, 4, 6, 10, 12)) << 8 | s << 6 | a, *imm(s), *ax)
        elif k == 9:  # addq, subq
            a, ax = ea(s, 'dm')
            emit(0x5000 | rng.randrange(16) << 8 | s << 6 | a, *ax)
        elif k == 10:  # shifts
            emit(0xE000 | rng.randrange(16) << 8 | s << 6 | rng.randrange(8) << 3 | d)
        elif k == 11:
            a, ax = ea(1, 'm')
            emit(0xE0C0 | rng.randrange(8) << 8 | a, *ax)
        elif k == 12:  # negx clr neg not tst
            a, ax = ea(s, 'dm')
            emit(rng.choice((0x4000, 0x4200, 0x4400, 0x4600, 0x4A00)) | s << 6 | a, *ax)
        elif k == 13:  # bits
            if rng.random() < .5:
                a, ax = ea(0, 'dm')
                emit(0x0100 | d << 9 | rng.randrange(4) << 6 | a, *ax)
            else:
                a, ax = ea(0, 'dm')
                emit(0x0800 | rng.randrange(4) << 6 | a, rng.randrange(32), *ax)
        elif k == 14:  # mul
            a, ax = ea(1, 'dmp')
            emit(rng.choice((0xC0C0, 0xC1C0)) | d << 9 | a, *ax)
        elif k == 15:  # div by a register that is not zero
            emit(0x0040 | d2, 0x11)  # ori.w #$11
            emit(rng.choice((0x80C0, 0x81C0)) | d << 9 | d2)
        elif k == 16:  # addx subx abcd sbcd cmpm exg
            emit(rng.choice((0xD100 | s << 6, 0x9100 | s << 6, 0xD108 | s << 6, 0x9108 | s << 6, 0xC100, 0x8100, 0xC108, 0x8108)) | rng.randrange(6) << 9 | rng.randrange(6))
        elif k == 17:
            emit(rng.choice((0xB108 | s << 6 | rng.randrange(6) << 9 | rng.randrange(6), 0xC140 | d << 9 | d2, 0x4840 | d, 0x4880 | d, 0x48C0 | d, 0x7000 | d << 9 | rng.randrange(256))))
        elif k == 18:  # scc, nbcd, tas on a register
            a, ax = ea(0, 'dm')
            emit(rng.choice((0x50C0 | rng.randrange(16) << 8, 0x4800)) | a, *ax)
        elif k == 19:  # adda suba cmpa movea lea
            r = rng.randrange(6)
            a, ax = ea(1 + (s & 1), 'damp')
            emit(rng.choice((0xB0C0, 0xB0C0)) | r << 9 | (s & 1) << 8 | a, *ax)
            emit(rng.choice((0x90C0, 0xD0C0)) | r << 9, )
            emit(0x207C | r << 9, 0xFF, rng.randrange(0x3000, 0xC000) & ~1)
        elif k == 20:  # branches over one instruction
            emit(0x6000 | rng.randrange(2, 16) << 8 | 2, 0x5240 | d)
        else:
            c = rng.randrange(3)
            if c == 0:  # movem
                emit(0x48D0 | rng.randrange(2) << 6 & 0x40 | rng.randrange(6), rng.randrange(0x10000))
            elif c == 1:
                emit(0x4C98 | (s & 1) << 6 | rng.randrange(6), rng.randrange(256))
            else:
                emit(0x44FC, rng.randrange(32))  # move #,ccr

    blocks = 220
    for b in range(blocks):
        for r in range(6):
            emit(0x207C | r << 9, 0xFF, rng.randrange(0x3000, 0xC000) & ~1)
        if b % 8 == 0:
            for r in range(8):
                emit(0x203C | r << 9, rng.randrange(0x10000), rng.randrange(0x10000))
        for _ in range(8):
            one()
        # sr first: movem leaves the flags alone but needs a7's area
        at = 0xE000 + b * 32 % 0x1C00
        emit(0x40F9, 0xFF, at)
        emit(0x48F9, 0x3FFF, 0xFF, at + 2)
    body = '\n'.join('  dc.w ' + ','.join(f'${w:x}' for w in words[i:i + 16]) for i in range(0, len(words), 16))
    return rom(vdp_regs(r1=0x44) + '''
  lea $ff0000,a0
  move.w #$3fbf,d0
  move.l #$12345678,d1
fill:
  move.l d1,(a0)+
  addi.l #$1357acef,d1
  dbra d0,fill
  move.w #$2700,sr
  clr.w $ff1000
again:
''' + body + '''
  addq.w #1,$ff1000
  jmp again
''', title='CPU')


# ---- random video ----
def random_vdp(seed):
    rng = random.Random(seed)
    vram = bytearray(rng.randrange(256) if rng.random() < .8 else 0 for _ in range(0x10000))
    for base in range(0, 0x10000, 0x20):  # see-through parts, or one plane would hide everything
        if rng.random() < .3:
            vram[base:base + 32] = bytes(32)
        elif rng.random() < .4:
            for i in range(32):
                vram[base + i] &= rng.choice((0x0F, 0xF0, 0xFF, 0))
    tables = []
    for t in range(64):  # what one frame sets
        h40 = 0x81 if rng.random() < .7 else 0
        shadow = 8 if rng.random() < .4 else 0
        lace = rng.choice((0, 0, 0, 0, 0, 2, 6))
        regs = {0: 0x14, 1: 0x74, 2: rng.randrange(8) << 3, 3: rng.randrange(32) << 1, 4: rng.randrange(8), 5: rng.randrange(128), 7: rng.randrange(64),
                10: rng.randrange(6, 60), 11: rng.randrange(4) | rng.choice((0, 4)), 12: h40 | shadow | lace, 13: rng.randrange(64), 16: rng.choice((0, 1, 0x10, 0x11, 3, 0x30)),
                17: rng.choice((0, 0, 0x80, 0)) | rng.randrange(21), 18: rng.choice((0, 0, 0x80)) | rng.randrange(30)}
        tables.append([0x8000 | r << 8 | v for r, v in regs.items()])
    hits = []
    for t in range(512):  # what one horizontal interrupt sets
        k = rng.randrange(5)
        if k == 0: v = (0xC0000000 | rng.randrange(64) << 17, rng.randrange(0x1000))
        elif k == 1: v = (0x40000010 | rng.randrange(40) << 17, rng.randrange(0x400))
        elif k == 2: v = (0x80008000 | rng.choice((0x0700, 0x0D00, 0x0200, 0x0400)) << 16 | rng.choice((0x0700, 0x0300)) | rng.randrange(8) << 16 | rng.randrange(64), None)
        else: v = (0x40000000 | (rng.randrange(0x10000) & 0x3FFE) << 16 | rng.randrange(4), rng.randrange(0x10000))
        hits.append(v[0].to_bytes(4, 'big') + (v[1] or 0).to_bytes(2, 'big') + (v[1] is not None).to_bytes(2, 'big'))
    colours = b''.join((rng.randrange(8) << 9 | rng.randrange(8) << 5 | rng.randrange(8) << 1).to_bytes(2, 'big') for _ in range(64))
    # a plausible sprite list for the frames that use this place
    sprites = b''
    for i in range(80):
        sprites += (rng.randrange(100, 380)).to_bytes(2, 'big') + (rng.randrange(16) << 8 | (i + 1) % 80).to_bytes(2, 'big') + rng.randrange(0x10000).to_bytes(2, 'big') + (rng.randrange(90, 460) if rng.random() < .97 else 0).to_bytes(2, 'big')
    vram[0xF800:0xF800 + 640] = sprites
    for t in tables[::2]:
        t[5] = 0x8500 | 0x7C
    data = bytes(vram) + b''.join(b''.join(w.to_bytes(2, 'big') for w in t).ljust(32, b'\0') for t in tables) + b''.join(hits) + colours
    n = len(tables[0])
    return rom(vdp_regs(r1=0x34) + dma('vram', 0x10000, 0, 0x8000) + dma('vram', 0x18000, 0x8000, 0x8000) + dma('cram', 0x20000 + 64 * 32 + 4096, 0, 128) + f'''
  clr.l $ff0000
  lea $20800,a6
  moveq #0,d6
  move.w #$2300,sr
loop:
  addq.l #1,$ff0010
  bra loop
vertical:
  movem.l d0-d1/a0,-(a7)
  move.w $ff0000,d0
  addq.w #1,$ff0000
  lsr.w #1,d0
  andi.w #63,d0
  lsl.w #5,d0
  lea $20000,a0
  lea 0(a0,d0.w),a0
  moveq #{n - 1},d1
set:
  move.w (a0)+,$c00004
  dbra d1,set
  move.w $ff0000,d0
  andi.w #15,d0
  cmpi.w #3,d0
  bne nofill
  move.w #$8f01,$c00004
  move.w #$93ff,$c00004
  move.w #$9401,$c00004
  move.w #$9780,$c00004
  move.l #$60000082,$c00004
  move.w $ff0010,$c00000
nofill:
  cmpi.w #9,d0
  bne nocopy
  move.w #$8f01,$c00004
  move.w #$9380,$c00004
  move.w #$9402,$c00004
  move.w #$9500,$c00004
  move.w #$9640,$c00004
  move.w #$97c0,$c00004
  move.l #$500000c1,$c00004
nocopy:
busy:
  move.w $c00004,d0
  btst #1,d0
  bne busy
  move.w #$8f02,$c00004
  movem.l (a7)+,d0-d1/a0
  rte
horizontal:
  move.l d0,-(a7)
  move.l 0(a6,d6.w),$c00004
  move.w 6(a6,d6.w),d0
  beq nodata
  move.w 4(a6,d6.w),$c00000
nodata:
  addq.w #8,d6
  andi.w #$fff,d6
  move.w $c00008,$ff0020
  move.l (a7)+,d0
  rte
''', data, 'VDP', hint='horizontal', vint='vertical')


# ---- random sound ----
def random_snd(seed):
    rng = random.Random(seed)
    writes = []
    for ch in range(6):  # audible to begin with
        part, c = ch // 3, ch % 3
        for op in range(4):
            for reg, v in ((0x30, rng.randrange(128)), (0x40, rng.randrange(50)), (0x50, 0x1F | rng.randrange(4) << 6), (0x60, rng.randrange(256)), (0x70, rng.randrange(32)), (0x80, rng.randrange(256)), (0x90, rng.randrange(16) if rng.random() < .4 else 0)):
                writes.append((part, reg + op * 4 + c, v))
        writes += [(part, 0xB0 + c, rng.randrange(64)), (part, 0xB4 + c, 0xC0 | rng.randrange(64)), (part, 0xA4 + c, rng.randrange(64)), (part, 0xA0 + c, rng.randrange(256)), (0, 0x28, 0xF0 | part << 2 | c)]
    for _ in range(3000):
        k, part = rng.randrange(12), rng.randrange(2)
        if k < 3: writes.append((0, 0x28, rng.choice((0, 0xF0, 0xF0, rng.randrange(16) << 4)) | rng.choice((0, 1, 2, 4, 5, 6))))
        elif k < 6: writes.append((part, 0xA4 + rng.randrange(3), rng.randrange(64))); writes.append((part, 0xA0 + rng.randrange(3), rng.randrange(256)))
        elif k == 6: writes.append((0, 0x22, rng.randrange(16)))
        elif k == 7: writes.append((0, 0x27, rng.choice((0, 0x40, 0x15, 0x2A, 0x3F))))
        elif k == 8: writes.append((2, 0, rng.randrange(0x80, 0x100))); writes.append((2, 0, rng.randrange(0x40)))
        elif k == 9: writes.append((0, rng.choice((0x2A, 0x2A, 0x2B, 0x24, 0x25, 0x26)), rng.randrange(256)))
        else:
            reg = rng.randrange(0x30, 0xB8)
            if reg & 3 != 3 and not 0xA0 <= reg < 0xB0:
                writes.append((part, reg, rng.randrange(256) & (0x3F if 0x40 <= reg < 0x50 else 0x0F if 0x90 <= reg < 0xA0 else 0xFF)))
    data = b''.join(bytes((*w, 0)) for w in writes)
    return rom(vdp_regs() + f'''
  move.w #$100,$a11100
  move.w #$100,$a11200
restart:
  lea $10000,a0
  move.w #{len(writes) - 1},d7
next:
  move.b (a0)+,d0
  move.b (a0)+,d1
  move.b (a0)+,d2
  move.b (a0)+,d3
  cmpi.b #2,d0
  beq psg
fmbusy:
  btst #7,$a04000
  bne fmbusy
  tst.b d0
  bne second
  move.b d1,$a04000
  move.b d2,$a04001
  bra pause
second:
  move.b d1,$a04002
  move.b d2,$a04003
  bra pause
psg:
  move.b d2,$c00011
pause:
  move.w d2,d3
  andi.w #127,d3
delay:
  dbra d3,delay
  addq.l #1,$ff0000
  dbra d7,next
  bra restart
''', data, 'SOUND')


# ---- random Z80 code ----
def random_zed(seed):
    rng = random.Random(seed)
    out = bytearray((0xF3, 0x31, 0xF0, 0x1F))  # di, ld sp
    loop = len(out)
    byte = lambda: rng.randrange(256)
    simple = [op for op in range(256) if op not in (0x10, 0x18, 0x20, 0x28, 0x30, 0x38, 0x76, 0xF3, 0xFB, 0xC9, 0xE9, 0xF9, 0x31, 0xD3, 0xDB, 0xCB, 0xDD, 0xED, 0xFD, 0x33, 0x3B, 0xE3)
              and op & 0xC7 not in (0xC0, 0xC2, 0xC4, 0xC7) and op & 0xCF not in (0xC1, 0xC5) and op not in (0xC3, 0xCD)]
    while len(out) < 0x1200:
        # pointers into $1400-$1bff
        for op in ((0x21,), (0x11,), (0x01,), (0xDD, 0x21), (0xFD, 0x21)):
            out += bytes((*op, byte(), rng.randrange(0x15, 0x1B)))
        out += bytes((0x3E, byte()))
        for _ in range(rng.randrange(3, 7)):
            k = rng.randrange(10)
            if k < 5:
                op = rng.choice(simple)
                out.append(op)
                if op in (0x01, 0x11, 0x21, 0x22, 0x2A, 0x32, 0x3A): out += bytes((byte(), rng.randrange(0x15, 0x1B)))
                elif op & 0xC7 in (0x06, 0xC6): out.append(byte())
                if op in (0x02, 0x12, 0x0A, 0x1A, 0x09, 0x19, 0x29, 0x39, 0xEB, 0xD9, 0x08): pass
                if op in (0xD9, 0x08, 0xEB, 0x09, 0x19, 0x29, 0x39) or op & 0xC0 == 0x40 and op >> 3 & 7 in (0, 2, 4) or op & 0xC7 in (4, 5, 6) and op < 0x40:
                    out += bytes((0x21, byte(), rng.randrange(0x15, 0x1B), 0x11, byte(), rng.randrange(0x15, 0x1B), 0x01, byte(), rng.randrange(0x15, 0x1B)))
            elif k < 7:
                out += bytes((0xCB, byte()))
                if out[-1] & 7 in (0, 2, 4): out += bytes((0x21, byte(), rng.randrange(0x15, 0x1B), 0x11, byte(), rng.randrange(0x15, 0x1B), 0x01, byte(), rng.randrange(0x15, 0x1B)))
            elif k == 7:
                p = rng.choice((0xDD, 0xFD))
                q = rng.randrange(3)
                if q == 0: out += bytes((p, rng.choice((0x86, 0x8E, 0x96, 0x9E, 0xA6, 0xAE, 0xB6, 0xBE, 0x34, 0x35, 0x46, 0x4E, 0x56, 0x5E, 0x7E, 0x70, 0x71, 0x72, 0x73, 0x77)), byte()))
                elif q == 1: out += bytes((p, 0xCB, byte(), byte() | 6))
                else: out += bytes((p, rng.choice((0x7C, 0x7D, 0x84, 0x85, 0x94, 0xAC, 0xB5, 0xBC))))
            elif k == 8:
                op = rng.choice((0x44, 0x42, 0x52, 0x4A, 0x5A, 0x67, 0x6F, 0xA0, 0xA8, 0xA1, 0xA9, 0x57, 0x47))
                out += bytes((0xED, op))
                out += bytes((0x21, byte(), rng.randrange(0x15, 0x1B), 0x11, byte(), rng.randrange(0x15, 0x1B)))
            else:  # a short block move
                out += bytes((0x01, rng.randrange(1, 20), 0, 0xED, rng.choice((0xB0, 0xB8, 0xB1, 0xB9)), 0x01, byte(), rng.randrange(0x15, 0x1B)))
        # everything to the stack area, which moves on
        out += bytes((0xF5, 0xC5, 0xD5, 0xE5, 0xDD, 0xE5, 0xFD, 0xE5, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1))
        out += bytes((0xF5, 0xE1, 0x22, byte(), rng.randrange(0x15, 0x1B)))
    out += bytes((0xC3, loop & 255, loop >> 8))
    data = bytes(out).ljust(0x2000, b'\x5a')
    return rom(vdp_regs() + Z80_LOAD.format(source='$10000', last=0x1FFF) + '''
hang:
  addq.l #1,$ff0000
  bra hang
''', data, 'Z80')


def still():
    """A picture that mostly stays the same, which the emulator does not draw again. Now and then colours change part of
    the way down, or one tile does."""
    rng = random.Random(9)
    tiles = b''.join(tile(lambda x, y: (i + x // 2 + y) % 16) for i in range(64))
    plane = b''.join((rng.randrange(64) | rng.randrange(4) << 13).to_bytes(2, 'big') for _ in range(2048))
    colours = b''.join((rng.randrange(8) << 9 | rng.randrange(8) << 5 | rng.randrange(8) << 1).to_bytes(2, 'big') for i in range(64))
    data = tiles.ljust(4096, b'\0') + plane + colours
    return rom(vdp_regs(r1=0x34) + dma('vram', 0x10000, 0, 4096) + dma('vram', 0x11000, 0xC000, 4096) + dma('vram', 0x11000, 0xE000, 4096) + dma('cram', 0x12000, 0, 128) + '''
  clr.l $ff0000
  move.l #$1234567,d7
  move.w #$8174,$c00004
  move.w #$2300,sr
hang:
  bra hang
vertical:
  addq.w #1,$ff0000
  clr.w $ff0002
  move.w $ff0000,d0
  lsr.w #2,d0
  andi.w #7,d0
  move.w #$8004,$c00004
  cmpi.w #5,d0
  blt nolines
  move.w #$8014,$c00004
  lsl.w #4,d0
  addi.w #$8a00,d0
  move.w d0,$c00004
nolines:
  rte
horizontal:
  addq.w #1,$ff0002
  mulu #1103,d7
  addi.l #12345,d7
  move.w $ff0000,d0
  btst #1,d0
  beq tilechange
  move.l #$c0020000,$c00004
  move.w d7,$c00000
  rte
tilechange:
  move.l #$41000003,$c00004
  move.w d7,$c00000
  rte
''', data, 'STILL', hint='horizontal', vint='vertical')


def direct():
    """Colours sent straight to the screen: one colour is changed all the time while the picture is shown."""
    line = lambda y: b''.join(((x // 12 + y // 25) % 8 << 9 | (y // 28) % 8 << 5 | (x // 20) % 8 << 1).to_bytes(2, 'big') for x in range(198))
    data = bytes(0x10000) + b''.join(line(y) for y in range(200))
    return rom(vdp_regs(r1=0x34, r15=0) + '''
  move.w #1,$ff0000
wait:
  move.b $c00008,d0
  cmpi.b #$d8,d0
  bne wait
shown:
  move.b $c00008,d0
  cmpi.b #8,d0
  bne shown
''' + dma('cram', 0x20000, 0, 198 * 200 * 2) + '''
  bra wait
''', data, 'DIRECT')


def save(regions):
    return rom(vdp_regs(r1=0x74) + '''
  move.b #$40,$a10009
  move.b #$40,$a10003
  move.b #1,$a130f1
  moveq #0,d7
  move.w #$2300,sr
hang:
  bra hang
vertical:
  move.b #$40,$a10003
  nop
  nop
  move.b $a10003,d0
  move.b #0,$a10003
  nop
  nop
  move.b $a10003,d1
  andi.w #$3f,d0
  andi.w #$30,d1
  lsl.w #2,d1
  or.w d1,d0
  not.b d0
  andi.w #$ff,d0
  move.w d0,d1
  eor.w d7,d1
  and.w d0,d1
  move.w d0,d7
  move.b $200003,d2
  or.b d0,d2
  cmp.b $200003,d2
  beq same
  move.b d2,$200003
same:
  btst #6,d1
  beq show
  addq.b #1,$200001
show:
  moveq #0,d3
  move.b $200001,d3
  andi.w #7,d3
  lsl.w #1,d3
  move.b d2,d4
  andi.w #$ee,d4
  lsl.w #4,d4
  or.w d4,d3
  move.l #$c0000000,$c00004
  move.w d3,$c00000
  rte
''', title='SAVE', regions=regions, sram=True, vint='vertical')


def main(folder):
    os.makedirs(folder, exist_ok=True)
    roms = {'demo': demo(), 'still': still(), 'direct': direct(), 'save': save('JUE'), 'save-pal': save('E')}
    for n in range(4):
        roms[f'cpu{n}'] = random_cpu(100 + n)
        roms[f'vdp{n}'] = random_vdp(200 + n)
        roms[f'snd{n}'] = random_snd(300 + n)
        roms[f'zed{n}'] = random_zed(400 + n)
    for name, data in roms.items():
        with open(os.path.join(folder, name + '.md'), 'wb') as f:
            f.write(data)


if __name__ == '__main__':
    main(sys.argv[1])
