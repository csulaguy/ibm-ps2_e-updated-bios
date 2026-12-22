#!/usr/bin/env python3
"""setuptest.py - drive the boot summary + F1 setup of a built image in Unicorn with a key script; print screens.
  .venv/bin/python tools/setuptest.py IMAGE.FL2"""
import sys, struct, os
sys.path.insert(0, os.path.dirname(__file__))
import emutest as E
from unicorn import UcError
from unicorn.x86_const import *

K = dict(F1=0x3B00, F10=0x4400, ENTER=0x1C0D, ESC=0x011B, UP=0x4800, DOWN=0x5000, LEFT=0x4B00, RIGHT=0x4D00,
         PGUP=0x4900, PGDN=0x5100, Y=0x1579, F2=0x3C00, F3=0x3D00, N=0x316E, SPACE=0x3920)
class Reset(Exception): pass
class Boot(Exception): pass
class M(E.Machine):
    def __init__(s, img, drv, cmos, keys, shots):
        super().__init__(img, drv)
        s.cmos = cmos; s.idx = 0; s.keys = list(keys); s.shots = shots; s.screens = []; s.writes = {}; s.nkey = 0
    def hin(s, u, port, size, ud):
        if port == 0x71: return s.cmos[s.idx & 0x7F]
        if port == 0x64: return 0
        if port == 0x92: return 0
        return super().hin(u, port, size, ud)
    def hout(s, u, port, size, value, ud):
        if port == 0x70: s.idx = value
        elif port == 0x71: s.cmos[s.idx & 0x7F] = value; s.writes[s.idx & 0x7F] = value
        elif port == 0x64 and value == 0xFE: raise Reset()
        else: super().hout(u, port, size, value, ud)
    def screen(s):
        v = bytes(s.u.mem_read(0xB8000, 4000))
        return '\n'.join(''.join(bytes([v[(r * 80 + c) * 2]]).decode('cp437') for c in range(80)).rstrip() for r in range(25))
    def hint(s, u, intno, ud):
        r, w = u.reg_read, u.reg_write
        if intno == 0x13: return super().hint(u, intno, ud)
        cf = lambda v: w(UC_X86_REG_FLAGS, (r(UC_X86_REG_FLAGS) & ~1) | v)
        ah = r(UC_X86_REG_AH)
        if intno == 0x12: w(UC_X86_REG_AX, 640)
        elif intno == 0x15 and ah == 0x88: w(UC_X86_REG_AX, 15360); cf(0)
        elif intno == 0x15: w(UC_X86_REG_AH, 0); cf(0)
        elif intno == 0x10:
            if ah == 0: u.mem_write(0xB8000, b'\x20\x07' * 2000)
        elif intno == 0x1A:
            if ah == 2: w(UC_X86_REG_CX, 0x1234); w(UC_X86_REG_DX, 0x5600)
            if ah == 4: w(UC_X86_REG_CX, 0x2026); w(UC_X86_REG_DX, 0x1222)
            cf(0)
        elif intno == 0x16:
            t = struct.unpack('<H', u.mem_read(0x46C, 2))[0]
            u.mem_write(0x46C, struct.pack('<H', (t + 1) & 0xFFFF))
            if ah == 1:
                f = r(UC_X86_REG_FLAGS)
                w(UC_X86_REG_FLAGS, (f & ~0x40) if s.keys else (f | 0x40))
                if s.keys: w(UC_X86_REG_AX, K[s.keys[0]])
            else:
                if not s.keys: raise RuntimeError('out of keys')
                if s.nkey in s.shots: s.screens.append((s.keys[0], s.screen()))
                s.nkey += 1
                w(UC_X86_REG_AX, K[s.keys.pop(0)])
        elif intno == 0x19: raise Boot()
        else: raise RuntimeError(f'INT {intno:#x} AH={ah:#x}')

def run(img, keys, shots):
    cmos = bytearray(open('/root/ps2e_2/CMOS1.BIN', 'rb').read())
    cmos[0x5D] = 0xFF; cmos[0x5E] = 0xFF
    m = M(img, E.ATA(4066, 16, 63, True), cmos, keys, shots)
    m.near(0xD995, edx=0x80)
    u = m.u
    bda = bytearray(256)
    struct.pack_into('<H', bda, 0, 0x3F8); struct.pack_into('<H', bda, 8, 0x3BC)
    struct.pack_into('<H', bda, 0x0E, E.EBDA); struct.pack_into('<H', bda, 0x10, 0x4425)
    bda[0x49] = 3; bda[0x75] = 1
    u.mem_write(0x400, bytes(bda))
    # start where POST does: F000:1DBB (call far E000:summary entry / int 19h), DS = 40h like POST
    m.regs(ss=0, sp=0x7000, cs=0xF000, ds=0x40, es=0)
    end = 'ran off without INT 19h'
    try: u.emu_start(0xF1DBB, 0, count=200_000_000)
    except Reset: end = 'RESET (F10 save)'
    except Boot: end = f'INT 19h reached (boot), SP={u.reg_read(UC_X86_REG_SP):#x}'
    return m, end, cmos

if __name__ == '__main__':
    img = open(sys.argv[1], 'rb').read()
    keys = ['F1', 'ENTER', 'DOWN', 'DOWN', 'PGDN', 'ESC', 'RIGHT', 'ENTER', 'SPACE', 'F10', 'Y']
    shots = {1, 5, 8, 9, 10}
    m, end, cmos = run(img, keys, shots)
    for k, sc in m.screens:
        print('=' * 20, 'screen before key', k); print(sc)
    print('END:', end)
    crc = 0xFFFF
    for b in cmos[0x10:0x32]:
        crc ^= b << 8
        for _ in range(8): crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    print('CMOS writes:', {hex(k): hex(v) for k, v in sorted(m.writes.items())}, 'CRC ok:', crc == (cmos[0x32] << 8 | cmos[0x33]))
