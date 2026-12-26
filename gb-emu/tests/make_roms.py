#!/usr/bin/env python3
"""Writes the Game Boy programs the tests run: make_roms.py <folder>

  cpu<n>.gb/.gbc   random instructions; the registers and the timer are stored after every few of them.
  ppu<n>.gb/.gbc   random video memory, with random video settings on every line.
  irq<n>.gb/.gbc   random interrupts; each one notes the timer, the line and the picture's mode.
  apu<n>.gb/.gbc   random sound settings, noting which channels still play.
  map<n>.gb        one for each kind of cartridge: what every bank of ROM and RAM shows.
  demo.gb/.gbc     behaves like a game: a scrolling background, a status window, 40 sprites, music, a battery save.

The random ones mean nothing by themselves: the tests compare the emulator with what it did before.
"""
import os
import random
import sys


TIMER = not os.environ.get('NOTIMER')


class Asm:
    def __init__(self, org):
        self.org, self.code, self.labels, self.fix, self.n = org, bytearray(), {}, [], 0

    def b(self, *v):
        self.code.extend(x & 255 for x in v)

    def here(self):
        return self.org + len(self.code)

    def label(self, name=None):
        if name is None:
            self.n += 1
            name = f'_{self.n}'
        self.labels[name] = self.here()
        return name

    def jp(self, op, name):
        self.b(op); self.fix.append((len(self.code), name, 2)); self.b(0, 0)

    def jr(self, op, name):
        self.b(op); self.fix.append((len(self.code), name, 1)); self.b(0)

    def out(self, port, v):  # ld a,v; ldh (port),a
        self.b(0x3E, v, 0xE0, port)

    def done(self):
        for at, name, size in self.fix:
            to = self.labels[name]
            if size == 2:
                self.code[at:at + 2] = to.to_bytes(2, 'little')
            else:
                d = to - (self.org + at + 1)
                assert -128 <= d < 128, name
                self.code[at] = d & 255
        return bytes(self.code)


def rom(code, color=False, kind=0, ram=0, banks=2, vectors=None, name=b'TEST'):
    """code starts at 0x150; vectors: {address: bytes} below 0x100"""
    r = bytearray(b'\xFF' * (banks * 0x4000))
    for a, v in (vectors or {}).items():
        r[a:a + len(v)] = v
    r[0x100:0x104] = b'\x00\xC3\x50\x01'
    r[0x104:0x150] = bytes(0x4C)
    r[0x134:0x134 + len(name)] = name
    r[0x143] = 0xC0 if color else 0
    r[0x147], r[0x149] = kind, ram
    r[0x148] = (banks // 2 - 1).bit_length()
    assert 0x150 + len(code) <= len(r)
    r[0x150:0x150 + len(code)] = code
    s = 0
    for x in r[0x134:0x14D]:
        s = s - x - 1 & 255
    r[0x14D] = s
    return r


def wait_vblank(a):
    n = a.label(); a.b(0xF0, 0x44, 0xFE, 144); a.jr(0x20, n)


def copy(a, src, dst, size):  # with the screen off
    a.b(0x21, src, src >> 8, 0x11, dst, dst >> 8, 0x01, size, size >> 8)
    n = a.label(); a.b(0x2A, 0x12, 0x13, 0x0B, 0x78, 0xB1); a.jr(0x20, n)


def clear(a):  # work memory and high memory; no stack needed
    a.b(0x21, 0x00, 0xC0)
    n = a.label(); a.b(0xAF, 0x22, 0x7C, 0xFE, 0xE0); a.jr(0x20, n)
    a.b(0x0E, 0x80)
    n = a.label(); a.b(0xAF, 0xE2, 0x0C, 0x79, 0xFE, 0xFF); a.jr(0x20, n)


def stop_here(a):
    a.b(0xF3)
    n = a.label(); a.jr(0x18, n)


def cpu(seed, color):
    q = random.Random(seed)
    a = Asm(0x150)
    a.b(0xF3, 0x31, 0x00, 0xDF)
    a.out(0x40, 0); a.out(0x26, 0); clear(a)
    a.jp(0xC3, 'start')
    a.label('fold')  # the checksum is in 0xFFF8, where to store it in 0xFFFA
    a.b(0xF0, 0xF8, 0x5F, 0x0E, 0xF0)
    n = a.label()
    a.b(0xF2, 0xAB, 0x07, 0x83, 0x5F, 0x0C, 0x79, 0xFE, 0xFA); a.jr(0x20, n)
    a.b(0x7B, 0xE0, 0xF8, 0xF0, 0xFA, 0x6F, 0xF0, 0xFB, 0xE6, 0x07, 0xF6, 0xD0, 0x67, 0x73, 0x23, 0x7D, 0xE0, 0xFA, 0x7C, 0xE0, 0xFB, 0xC9)
    a.label('start')
    if color and seed & 1:  # double speed
        a.out(0x4D, 1); a.b(0x10, 0)
    a.out(0x06, 0); a.out(0x07, 5); a.out(0x05, 0)
    plain = [o for o in range(0x100) if o not in (0x10, 0x76, 0xF3, 0xFB, 0xCB, 0x18, 0x20, 0x28, 0x30, 0x38, 0x31, 0xF9, 0xE9, 0xD3, 0xDB, 0xDD,
             0xE3, 0xE4, 0xEB, 0xEC, 0xED, 0xF4, 0xFC, 0xFD, 0xC0, 0xC8, 0xD0, 0xD8, 0xC9, 0xD9, 0xC2, 0xCA, 0xD2, 0xDA, 0xC3, 0xC4, 0xCC, 0xD4,
             0xDC, 0xCD, 0xE0, 0xE2, 0xF2, 0x02, 0x12, 0x0A, 0x1A, 0x08, 0xEA, 0xFA, 0xF0, 0xE8, 0xF8, 0xC1, 0xD1, 0xE1, 0xF1) and o & 0xC7 != 0xC7]
    while len(a.code) < 0x7E00:
        for op in (0x01, 0x11):
            a.b(op, q.randrange(256), q.randrange(256))
        a.b(0xC5, 0xF1, 0x01, q.randrange(256), 0xC0, 0x21, q.randrange(256), 0xC0)  # af = bc; bc, hl: work memory
        for _ in range(q.randrange(2, 7)):
            k = q.random()
            if k < 0.25:
                op = q.randrange(256)
                a.b(0xCB, op)
                if op & 7 == 4 and (op < 0x40 or op >= 0x80): a.b(0x26, 0xC0)
                if op & 7 == 0 and (op < 0x40 or op >= 0x80): a.b(0x06, 0xC0)
            elif k < 0.33:
                a.b(q.choice((0x18, 0x20, 0x28, 0x30, 0x38)), 1, q.choice((0x04, 0x0C, 0x14, 0x1C, 0x3C, 0x3D)))
                a.b(0x06, 0xC0)
            elif k < 0.40:  # over an absolute jump, call or return
                op = q.choice((0xC2, 0xCA, 0xD2, 0xDA, 0xC3, 0xC4, 0xCC, 0xD4, 0xDC, 0xCD))
                to = a.here() + 4
                a.b(op, to, to >> 8, 0x3C)
                if op in (0xC4, 0xCC, 0xD4, 0xDC, 0xCD):
                    a.b(0x31, 0, 0xDF)
            elif k < 0.44:
                to = a.here() + 5
                a.b(0x11, to, to >> 8, 0xD5, q.choice((0xC0, 0xC8, 0xD0, 0xD8, 0xC9)))
            elif k < 0.50:
                a.b(q.choice((0x08, 0xEA, 0xFA)), q.randrange(256), 0xC0)
            elif k < 0.55:
                a.b(q.choice((0xE0, 0xF0)), q.randrange(0x80, 0xF0))
            elif k < 0.6:
                a.b(q.choice((0x02, 0x0A)))
            elif k < 0.65:
                a.b(q.choice((0xE8, 0xF8)), q.randrange(256), 0x26, 0xC0)
            else:
                op = q.choice(plain)
                a.b(op)
                if op & 0xC7 in (0x06, 0xC6): a.b(q.randrange(256))
                if op in (0x01, 0x11, 0x21): a.b(q.randrange(256), 0xC0)
                a.b(0x06, 0xC0, 0x26, 0xC0)  # both still point to work memory
        # fold everything into a running checksum at 0xFFF8, and store that
        a.b(0x31, 0xF8, 0xFF, 0xF5, 0xC5, 0xD5, 0xE5)  # push at 0xFFF0-0xFFF7
        a.b(0xF0 if TIMER else 0x3E, 0x05, 0xE0, 0xF9)                    # the timer
        a.jp(0xCD, 'fold')
        a.b(0x31, 0x00, 0xDF)
    stop_here(a)
    return rom(a.done(), color)


def ppu(seed, color):
    q = random.Random(seed)
    a = Asm(0x150)
    a.b(0xF3, 0x31, 0x00, 0xE0)
    wait_vblank(a); a.out(0x40, 0); clear(a)
    banks = 2 if color else 1
    for k in range(banks):
        if color: a.out(0x4F, k)
        copy(a, 0x4000 + k * 0x1000, 0x8000, 0x1000)
        copy(a, 0x5000 - k * 0x800, 0x9000, 0x1000)
    if color:
        for r in (0x68, 0x6A):
            a.out(r, 0x80); a.b(0x21, 0x00, 0x70 if r == 0x68 else 0x71, 0x06, 64)
            n = a.label(); a.b(0x2A, 0xE0, r + 1, 0x05); a.jr(0x20, n)
    copy(a, 0x7200, 0xC000, 160)
    a.b(0x21, 0x00, 0xC1); a.b(0x36, 0x00)
    # the DMA routine in high memory
    a.b(0x21); a.fix.append((len(a.code), 'dma', 2)); a.b(0, 0, 0x0E, 0x80, 0x06, 10)
    n = a.label(); a.b(0x2A, 0xE2, 0x0C, 0x05); a.jr(0x20, n)
    a.out(0x47, 0xE4); a.out(0x48, 0xD2); a.out(0x49, 0x1B)
    a.out(0x4A, q.randrange(0, 150)); a.out(0x4B, q.randrange(0, 175))
    a.out(0x40, 0x80 | q.randrange(128) | (0 if q.random() < .2 else 1))
    a.out(0x41, 0x08); a.out(0xFF, 3); a.out(0x0F, 0)
    a.b(0x26, 0x60, 0xFB)
    n = a.label(); a.b(0x76, 0x00); a.jr(0x18, n)
    a.label('dma'); a.b(0x3E, 0xC0, 0xE0, 0x46, 0x3E, 0x28, 0x3D, 0x20, 0xFD, 0xC9)
    a.label('hblank')  # hl walks a table of what to write where
    ports = [0x42, 0x43, 0x43, 0x4B, 0x47, 0x48] if not color else [0x42, 0x43, 0x43, 0x4B]
    a.b(0xF0, 0x44, 0xFE, 143, 0x20, 1, 0xD9)  # the last line: nothing
    a.b(0x2A, 0xE0, q.choice(ports))
    a.b(0xD9)
    a.label('vblank')
    a.b(0xCD, 0x80, 0xFF)
    a.b(0xFA, 0x00, 0xC1, 0x3C, 0xEA, 0x00, 0xC1, 0x6F, 0x26, 0x60)
    # move the sprites
    a.b(0xE5, 0x21, 0x00, 0xC0, 0x06, 40)
    n = a.label(); a.b(0x34, 0x23, 0x35, 0x23, 0x23, 0x23, 0x05); a.jr(0x20, n)
    a.b(0xE1)
    for r in q.sample([0x40, 0x42, 0x43, 0x4A, 0x4B], 3):
        a.b(0x2A)
        if r == 0x40: a.b(0xF6, 0x80)
        if r == 0x40 and not color: a.b(0xF6, 0x01)
        if r == 0x4A: a.b(0xE6, 0x7F)
        a.b(0xE0, r)
    a.b(0xD9)
    code = a.done()
    h, v = a.labels['hblank'], a.labels['vblank']
    r = rom(code, color, vectors={0x40: bytes((0xC3, v & 255, v >> 8)), 0x48: bytes((0xC3, h & 255, h >> 8))})
    data = bytearray()
    while len(data) < 0x2000:  # tiles: some noise, some plain
        data += bytes(q.choice((0, 0xFF, q.randrange(256))) for _ in range(16))
    r[0x4000:0x6000] = data
    r[0x6000:0x7000] = bytes(q.randrange(256) for _ in range(0x1000))
    r[0x7000:0x7080] = bytes(q.randrange(256) for _ in range(0x80))
    r[0x7100:0x7140] = bytes(q.randrange(256) for _ in range(0x40))
    r[0x7200:0x72A0] = b''.join(bytes((q.randrange(170), q.randrange(180), q.randrange(256), q.randrange(256))) for _ in range(40))
    return r


def irq(seed, color):
    q = random.Random(seed)
    a = Asm(0x150)
    a.b(0xF3, 0x31, 0x00, 0xDF)
    a.out(0x40, 0)
    if color and seed & 1:
        a.out(0x4D, 1); a.b(0x10, 0)
    clear(a); a.b(0x21, 0x00, 0xC0)
    a.out(0x06, q.choice((0, 0, 0x80, 0xF0))); a.out(0x07, q.choice((4, 5, 5, 6, 7))); a.out(0x05, 0)
    a.out(0x45, q.randrange(0, 154)); a.out(0x43, q.randrange(8))
    a.out(0x41, q.choice((0x40, 0x08, 0x20, 0x10, 0x48, 0x60, 0x50, 0x78)))
    a.out(0x0F, 0); a.out(0xFF, q.randrange(1, 16) & 7 or 2)
    a.out(0x40, q.choice((0x91, 0x81, 0xB1))); a.b(0xFB)
    n = a.label()
    for _ in range(12):
        a.b(*q.choice(((0x76, 0x00), (0x76, 0x3C), (0x00,), (0x04, 0x05), (0xF0, 0x41), (0xF3, 0x00, 0x00, 0xFB), (0xF3, 0x76, 0x04, 0xFB), (0xC5, 0xC1))))
    a.b(0x7C, 0xFE, 0xDE); a.jr(0x38, n)
    stop_here(a)
    code = a.done()
    vec = {}
    for i in range(3):
        at = 0x80 + i * 0x18
        body = bytes((0xF5, 0xF0, 0x44, 0x22, 0xF0, 0x05, 0x22, 0xF0, 0x41, 0x22, 0x78, 0xEE, i << 4, 0x22, 0xF1, 0xD9))
        vec[at] = body
        vec[0x40 + i * 8] = bytes((0xC3, at, 0))
    vec[0x58] = b'\xD9'
    vec[0x60] = b'\xD9'
    return rom(code, color, vectors=vec)


def apu(seed, color):
    q = random.Random(seed)
    a = Asm(0x150)
    a.b(0xF3, 0x31, 0xF0, 0xFF)
    a.out(0x40, 0)
    clear(a); a.b(0x21, 0x00, 0xC0)
    a.out(0x26, 0); a.out(0x26, 0x80); a.out(0x25, 0xFF); a.out(0x24, 0x77)
    for i in range(16): a.out(0x30 + i, q.randrange(256))
    only = seed if seed < 4 else None  # the first four use one voice each
    for _ in range(420):
        r = q.choice([0x10, 0x11, 0x12, 0x13, 0x14, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25] +
                     [0x14, 0x19, 0x1E, 0x23] * 3)
        if only is not None and r < 0x24 and (r - 0x10) // 5 != only:
            r = 0x10 + only * 5 + q.choice((1, 2, 3, 4, 4))
        v = q.randrange(256)
        if r in (0x14, 0x19, 0x1E, 0x23): v = (v & 0x47) | q.choice((0, 0x80, 0x80))
        if r in (0x12, 0x17, 0x21): v |= 0x40
        if r == 0x1A: v |= q.choice((0, 0x80, 0x80))
        if r == 0x24: v = q.choice((0x77, 0x33, 0x47))
        if r == 0x25: v |= q.choice((0xFF, 0xF0, 0x0F, 0))
        if r == 0x22 and v >> 4 > 13: v &= 0x7F
        a.out(r, v)
        a.b(0xF0, 0x26, 0x22)
        if q.random() < .6:
            a.b(0x01, q.randrange(256), q.choice((1, 2, 4, 8, 16)))
            n = a.label(); a.b(0x0B, 0x78, 0xB1); a.jr(0x20, n)
            a.b(0xF0, 0x26, 0x22)
        a.b(0xF0, q.randrange(0x10, 0x26), 0x22)
    stop_here(a)
    return rom(a.done(), color)


def mapper(seed):
    q = random.Random(seed)
    kind, ram, banks = [(1, 0, 32), (3, 3, 32), (3, 2, 128), (6, 0, 16), (0x13, 3, 128), (0x1B, 4, 512), (0x1B, 3, 64), (0x1E, 3, 64)][seed]
    a = Asm(0x150)
    a.b(0xF3, 0x31, 0xF0, 0xFF)
    wait_vblank(a); a.out(0x40, 0)
    clear(a); a.b(0x21, 0x00, 0xC0)
    for i in range(330):
        reg = {1: (0x2000, 0x3FFF, 0x4000, 0x6000, 0x0000), 3: (0x2000, 0x3FFF, 0x4000, 0x6000, 0x0000), 6: (0x2100, 0x0000, 0x2100, 0x3F00, 0x0100),
               0x13: (0x2000, 0x3000, 0x4000, 0x4000, 0x0000)}.get(kind, (0x2000, 0x3000, 0x2FFF, 0x4000, 0x0000))
        at = q.choice(reg)
        v = q.randrange(256)
        if at == 0 or at == 0x100: v = q.choice((0x0A, 0x0A, 0x0A, 0, 0x1A, 0xA0))
        if kind == 0x13 and at == 0x4000: v &= 3
        if kind == 0x1E and at == 0x4000: v &= 3
        a.b(0x3E, v, 0xEA, at, at >> 8)
        a.b(0xFA, 0x00, 0x40, 0x22, 0xFA, 0x01, 0x40, 0x22, 0xFA, 0x00, 0x20, 0x22, 0xFA, 0xF0, 0x3F, 0x22)
        cell = 0xA000 + q.choice((0, 1, 0x1FF, 0x200, 0x1FFF))
        if q.random() < .6 and kind != 1: a.b(0x3E, i, 0xEA, cell, cell >> 8)
        if kind != 1: a.b(0xFA, cell, cell >> 8, 0x22)
    stop_here(a)
    r = rom(a.done(), False, kind, ram, banks)
    code = bytes(r[:0x4000])
    for k in range(1, banks):
        r[k * 0x4000], r[k * 0x4000 + 1], = k & 255, k >> 8
        r[k * 0x4000 + 0x3FF0] = k & 255
    if len(a.code) + 0x150 > 0x3FF0: raise SystemExit('mapper test too long')
    if kind in (1, 3):  # its first bank can change as well: the program must be there too
        for k in range(32, banks, 32):
            r[k * 0x4000:k * 0x4000 + 0x3FF0] = code[:0x3FF0]
    return r


FONT = {'A': '386CC6FEC6C6C600', 'B': 'FCC6C6FCC6C6FC00', 'C': '7CC6C0C0C0C67C00', 'E': 'FEC0C0FCC0C0FE00', 'G': '7CC6C0DEC6C67C00',
        'K': 'C6CCD8F0D8CCC600', 'L': 'C0C0C0C0C0C0FE00', 'M': 'C6EEFED6C6C6C600', 'O': '7CC6C6C6C6C67C00', 'R': 'FCC6C6FCD8CCC600',
        'S': '7CC6C07C06C67C00', 'T': 'FC30303030303000', 'Y': 'CCCCCC7830303000', ' ': '0000000000000000',
        '0': '7CC6CED6E6C67C00', '1': '3070303030307800', '2': '7CC6061C70C0FE00', '3': '7CC6063C06C67C00', '4': '1C3C6CCCFE0C0C00',
        '5': 'FEC0FC0606C67C00', '6': '7CC0FCC6C6C67C00', '7': 'FE060C1830303000', '8': '7CC6C67CC6C67C00', '9': '7CC6C67E06067C00'}
CHARS = '0123456789ABCEGKLMORSTY '


def demo(color):
    a = Asm(0x150)
    a.b(0xF3, 0x31, 0x00, 0xDF)
    wait_vblank(a); a.out(0x40, 0); clear(a)
    copy(a, 0x4000, 0x8000, 0x400)
    copy(a, 0x4400, 0x9800, 0x800)
    if color:
        a.out(0x4F, 1); copy(a, 0x4C00, 0x9800, 0x800); a.out(0x4F, 0)
        for r, at in ((0x68, 0x40), (0x6A, 0x80)):
            a.out(r, 0x80); a.b(0x21, at, 0x5F, 0x06, 64)
            n = a.label(); a.b(0x2A, 0xE0, r + 1, 0x05); a.jr(0x20, n)
    copy(a, 0x5400, 0xC000, 160)
    # the battery save: 'GB' and how often it was started
    a.b(0x3E, 0x0A, 0xEA, 0x00, 0x00, 0x21, 0x00, 0xA0)
    a.b(0x2A, 0xFE, 0x47); a.jr(0x20, 'fresh'); a.b(0x2A, 0xFE, 0x42); a.jr(0x28, 'count')
    a.label('fresh'); a.b(0x21, 0x00, 0xA0, 0x36, 0x47, 0x23, 0x36, 0x42, 0x23, 0x36, 0xFF)
    a.label('count'); a.b(0x21, 0x02, 0xA0, 0x34, 0x7E, 0xFE, 10); a.jr(0x38, 'counted'); a.b(0x36, 0, 0xAF)
    a.label('counted'); a.b(0xEA, 0x00 + 17, 0x9C)
    a.b(0x21); a.fix.append((len(a.code), 'dma', 2)); a.b(0, 0, 0x0E, 0x80, 0x06, 10)
    n = a.label(); a.b(0x2A, 0xE2, 0x0C, 0x05); a.jr(0x20, n)
    for z in range(0x90, 0xA0): a.out(z, 0)
    a.out(0x47, 0xE4); a.out(0x48, 0xD0); a.out(0x49, 0xE0)
    a.out(0x4A, 128); a.out(0x4B, 7)
    a.out(0x26, 0x80); a.out(0x25, 0xF3); a.out(0x24, 0x55)
    a.out(0x1A, 0)
    for i in range(16): a.out(0x30 + i, (0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF, 0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10)[i])
    a.out(0x1A, 0x80); a.out(0x45, 40); a.out(0x41, 0x40)
    a.out(0x40, 0xF3); a.out(0x0F, 0); a.out(0xFF, 3); a.b(0xFB)
    a.label('main')
    a.b(0x76, 0x00, 0xF0, 0x90, 0xA7); a.jr(0x28, 'main'); a.b(0xAF, 0xE0, 0x90)
    # work: move 39 sprites along, three times over the list as a game's own checks would
    for part in range(3):
        a.b(0x21, 0x04, 0xC0, 0x06, 39)
        n = a.label()
        if part == 0: a.b(0x34, 0x23, 0x7E, 0xC6, 0x01, 0x77, 0x23, 0x23, 0x23)
        else: a.b(0xFA, 0x00, 0xC0, 0x96, 0xFE, 0x08, 0x30, 0x01, 0x14, 0x23, 0x23, 0x23, 0x23)
        a.b(0x05); a.jr(0x20, n)
    # the player: D-pad moves it, A changes its colour
    a.b(0x3E, 0x20, 0xE0, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x2F, 0x47)
    for bit, addr, op in ((0, 1, 0x34), (1, 1, 0x35), (2, 0, 0x35), (3, 0, 0x34)):
        a.b(0x21, addr, 0xC0, 0xCB, 0x40 + bit * 8, 0x28, 2, op, op)
    a.b(0x3E, 0x10, 0xE0, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x2F, 0xE6, 1, 0x47, 0xCB, 0x37, 0xB0, 0xEA, 0x03, 0xC0, 0x3E, 0x30, 0xE0, 0x00)
    # a note every 12 pictures
    a.b(0xF0, 0x92, 0x3C, 0xE0, 0x92, 0xFE, 12); a.jp(0xC2, 'main')
    a.b(0xAF, 0xE0, 0x92, 0xF0, 0x93, 0x3C, 0xE6, 7, 0xE0, 0x93, 0x87, 0x5F, 0x16, 0x5F, 0x1A, 0x6F, 0x13, 0x1A, 0x67)
    a.out(0x11, 0x80); a.out(0x12, 0xA2); a.b(0x7D, 0xE0, 0x13, 0x7C, 0xF6, 0x80, 0xE0, 0x14)
    a.out(0x1C, 0x40); a.b(0x7D, 0xE0, 0x1D, 0x7C, 0xF6, 0x80, 0xE0, 0x1E)
    a.b(0xF0, 0x93, 0xE6, 1); a.jp(0xC2, 'main')
    a.out(0x21, 0x51); a.out(0x22, 0x41); a.out(0x23, 0x80)
    a.jp(0xC3, 'main')
    a.label('dma'); a.b(0x3E, 0xC0, 0xE0, 0x46, 0x3E, 0x28, 0x3D, 0x20, 0xFD, 0xC9)
    a.label('vblank')
    a.b(0xF5, 0xCD, 0x80, 0xFF, 0xF0, 0x91, 0x3C, 0xE0, 0x91, 0x0F, 0xE6, 0x7F, 0xE0, 0x43, 0x3E, 1, 0xE0, 0x90, 0xF1, 0xD9)
    a.label('stat')  # below line 40 the ground moves faster than the sky
    a.b(0xF5, 0xF0, 0x91, 0xE0, 0x43, 0xF1, 0xD9)
    code = a.done()
    v, h = a.labels['vblank'], a.labels['stat']
    r = rom(code, color, 0x1B, 2, vectors={0x40: bytes((0xC3, v & 255, v >> 8)), 0x48: bytes((0xC3, h & 255, h >> 8))}, name=b'DEMO')
    tiles = bytearray(0x400)
    for y in range(8):
        tiles[0x10 + y * 2] = 0xFF if y < 4 else 0xF0               # 1: brick
        tiles[0x20 + y * 2 + 1] = 0xAA if y & 1 else 0x55           # 2: sky
        ball = (0x3C, 0x7E, 0xFF, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C)[y]
        tiles[0x30 + y * 2], tiles[0x30 + y * 2 + 1] = ball, ball & 0x7E
        tiles[0x40 + y * 2 + 1] = ball                              # 4: a ball in another shade
    for i, c in enumerate(CHARS):
        for y, x in enumerate(bytes.fromhex(FONT[c])):
            tiles[0x100 + i * 16 + y * 2] = tiles[0x101 + i * 16 + y * 2] = x
    r[0x4000:0x4400] = tiles
    ground = bytes(2 if y < 5 else 1 + ((x // 2 ^ y // 2) & 1) for y in range(32) for x in range(32))
    text = 'GAME BOY COLOR ' if color else 'GAME BOY '
    bar = bytes(16 + CHARS.index(c) for c in text.ljust(32)) + bytes([16 + CHARS.index(' ')]) * 992
    r[0x4400:0x4C00] = ground + bar
    r[0x4C00:0x5400] = bytes((y // 4 + x // 8) & 7 for y in range(32) for x in range(32)) + bytes([7]) * 1024
    r[0x5400:0x54A0] = bytes((80, 80, 3, 0)) + b''.join(bytes((16 + i * 29 % 150, 8 + i * 47 % 160, 3 + i % 2, i & 7 | i << 4 & 0x10)) for i in range(39))
    c = lambda r, g, b: (r | g << 5 | b << 10).to_bytes(2, 'little')
    hues = [(31, 8, 8), (8, 28, 8), (10, 14, 31), (31, 28, 6), (28, 10, 28), (8, 28, 28), (31, 18, 6), (20, 20, 20)]
    pals = b''.join(c(29, 31, 31) + c(*h) + c(*(x * 2 // 3 for x in h)) + c(2, 2, 6) for h in hues)
    r[0x5F40:0x5F80] = r[0x5F80:0x5FC0] = pals
    notes = [2048 - round(131072 / f) for f in (523.3, 659.3, 784.0, 1046.5, 784.0, 659.3, 587.3, 784.0)]
    r[0x5F00:0x5F10] = b''.join(n.to_bytes(2, 'little') for n in notes)
    return r


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)

    def write(name, data):
        with open(os.path.join(out, name), 'wb') as f:
            f.write(data)
    for color, ext in ((False, 'gb'), (True, 'gbc')):
        for i in range(12):
            write(f'cpu{i}.{ext}', cpu(i, color))
            write(f'ppu{i}.{ext}', ppu(i, color))
            write(f'irq{i}.{ext}', irq(i, color))
            write(f'apu{i}.{ext}', apu(i, color))
        write(f'demo.{ext}', demo(color))
    for i in range(8):
        write(f'map{i}.gb', mapper(i))


if __name__ == '__main__':
    main()