#!/usr/bin/env python3
"""sumtest.py - run the boot summary from a built image in Unicorn and print the text screen.
  .venv/bin/python tools/sumtest.py IMAGE.FL2 [SUM_ORG]"""
import sys, struct
sys.path.insert(0, __import__('os').path.dirname(__file__))
import emutest as E
from unicorn.x86_const import *

class M(E.Machine):
    def __init__(s, img, drv, cmos):
        super().__init__(img, drv)
        s.cmos = cmos; s.idx = 0; s.keys = 0; s.cursor = None; s.snap = None
    def hin(s, u, port, size, ud):
        if port == 0x71: return s.cmos[s.idx & 0x7F]
        return super().hin(u, port, size, ud)
    def hout(s, u, port, size, value, ud):
        if port == 0x70: s.idx = value
        else: super().hout(u, port, size, value, ud)
    def hint(s, u, intno, ud):
        r, w = u.reg_read, u.reg_write
        if intno == 0x13: return super().hint(u, intno, ud)
        cf = lambda v: w(UC_X86_REG_FLAGS, (r(UC_X86_REG_FLAGS) & ~1) | v)
        ah = r(UC_X86_REG_AH)
        if intno == 0x12: w(UC_X86_REG_AX, 640)
        elif intno == 0x15 and ah == 0x88: w(UC_X86_REG_AX, 15360); cf(0)
        elif intno == 0x15: w(UC_X86_REG_AH, 0); cf(0)
        elif intno == 0x10:
            if ah == 2: s.cursor = (r(UC_X86_REG_DH), r(UC_X86_REG_DL))
        elif intno == 0x16:
            t = struct.unpack('<H', u.mem_read(0x46C, 2))[0]
            u.mem_write(0x46C, struct.pack('<H', (t + 1) & 0xFFFF))      # a tick per keyboard poll
            if ah == 1 and t == 30 and not s.snap: s.snap = bytes(u.mem_read(0xB8000, 4000))
            if ah == 1:
                f = r(UC_X86_REG_FLAGS) | 0x40                           # ZF = no key
                w(UC_X86_REG_FLAGS, f)
            else: w(UC_X86_REG_AX, 0x1C0D)
        else: raise RuntimeError(f'INT {intno:#x} AH={ah:#x}')

def main():
    img = open(sys.argv[1], 'rb').read()
    org = int(sys.argv[2], 0) if len(sys.argv) > 2 else 0xA000
    cmos = bytearray(open('/root/ps2e_2/CMOS1.BIN', 'rb').read())
    cmos[0x5D] = 0xFF
    drv = E.ATA(4066, 16, 63, True)
    m = M(img, drv, cmos)
    m.near(0xD995, edx=0x80)
    u = m.u
    bda = bytearray(256)
    struct.pack_into('<4H', bda, 0, 0x3F8, 0, 0, 0)       # COM1
    struct.pack_into('<3H', bda, 8, 0x3BC, 0, 0)          # LPT1
    struct.pack_into('<H', bda, 0x0E, E.EBDA)
    struct.pack_into('<H', bda, 0x10, 0x4425)              # equipment: no 387
    bda[0x49] = 3; bda[0x75] = 1
    bda[0x6C] = 0
    u.mem_write(0x400, bytes(bda))
    u.mem_write(0xB8000, b'\x20\x07' * 2000)
    # far call E000:org from 0:0600 (retf lands on HLT)
    u.mem_write(0x600, b'\x9a' + struct.pack('<HH', org, 0xE000) + b'\xf4')
    m.regs(ss=0, sp=0x7000, cs=0, ds=0, es=0)
    u.emu_start(0x600, 0x605, count=50_000_000)
    cp = lambda c: bytes([c]).decode('cp437')
    for name, v in (('during countdown', m.snap), ('at boot', bytes(u.mem_read(0xB8000, 4000)))):
        print('=' * 30, name)
        for row in range(25):
            print(''.join(cp(v[(row * 80 + c) * 2]) for c in range(80)).rstrip())
    print('cursor', m.cursor, 'IP', hex(u.reg_read(UC_X86_REG_IP)), 'SP', hex(u.reg_read(UC_X86_REG_SP)))
main()
