#!/usr/bin/env python3
"""emutest.py - run the PS/2 E BIOS's own fixed-disk code (E000 half) in Unicorn against a fake ATA drive.
  .venv/bin/python tools/emutest.py IMAGE.FL2
Builds the FDPT the way POST does (E000:D995 -> INT 13h AH=25h IDENTIFY), then checks INT 13h AH=08 and
AH=02 reads at logical CHS addresses: the sector the drive was asked for must be the one the translation
promises, and the data must come back."""
import sys, struct
from unicorn import *
from unicorn.x86_const import *

EBDA = 0x9FC0
STOP = 0xE0000 + 0xB7F0          # E000:B7F0 (filler) = return address for near calls into E000
STUB = 0x0700                    # 0000:0700: INT 13h / HLT

class ATA:
    def __init__(s, cyl, heads, spt, lba=True):
        s.cyl, s.heads, s.spt, s.lba_ok = cyl, heads, spt, lba
        s.total = cyl * heads * spt
        s.regs = {i: 0 for i in range(1, 8)}
        s.buf = []; s.wbuf = []; s.wleft = 0; s.err = 0; s.status = 0x50
        s.log = []; s.store = {}
    def identify(s):
        w = [0] * 256
        w[1], w[3], w[6] = s.cyl, s.heads, s.spt
        w[49] = 0x0200 if s.lba_ok else 0
        w[60], w[61] = s.total & 0xFFFF, s.total >> 16
        for i, ch in enumerate(b'FAKE CF CARD'.ljust(40)):
            w[27 + i // 2] |= ch << (8 if i % 2 == 0 else 0)
        return w
    def addr(s):
        r = s.regs
        if r[6] & 0x40:
            return ('lba', r[3] | r[4] << 8 | r[5] << 16 | (r[6] & 0x0F) << 24)
        c, h, sec = r[4] | r[5] << 8, r[6] & 0x0F, r[3]
        return ('chs', (c * s.heads + h) * s.spt + sec - 1, (c, h, sec))
    def sector(s, lba):
        return s.store.get(lba, struct.pack('<I', lba) * 128)
    def command(s, cmd):
        r = s.regs; n = r[2] or 256
        s.err = 0
        if cmd == 0xEC:
            s.buf = s.identify()
        elif cmd in (0x20, 0x21):
            a = s.addr(); s.log.append(('read', a, n))
            s.buf = []
            for k in range(n):
                s.buf += list(struct.unpack('<256H', s.sector(a[1] + k)))
            s.regs[2] = 0
        elif cmd in (0x30, 0x31):
            a = s.addr(); s.log.append(('write', a, n)); s.wlba = a[1]; s.wleft = n * 256; s.wbuf = []
        elif cmd == 0x91:
            s.log.append(('initparams', (r[6] & 0x0F) + 1, r[2]))
        elif cmd == 0x90:
            s.err = 1
        else:
            s.log.append(('cmd', hex(cmd), s.addr() if cmd in (0x40, 0x41, 0x70) else None))
    def inp(s, port):
        if port == 0x1F0:
            if s.buf:
                return s.buf.pop(0)
            return 0
        if port == 0x1F1: return s.err
        if port == 0x1F7 or port == 0x3F6:
            return 0x58 if (s.buf or s.wleft) else 0x50
        if 0x1F2 <= port <= 0x1F6: return s.regs[port - 0x1F0]
        return 0
    def out(s, port, val):
        if port == 0x1F0 and s.wleft:
            s.wbuf.append(val); s.wleft -= 1
            if s.wleft == 0:
                data = struct.pack(f'<{len(s.wbuf)}H', *s.wbuf)
                for k in range(len(data) // 512):
                    s.store[s.wlba + k] = data[k * 512:(k + 1) * 512]
                s.regs[2] = 0                # real drives count the sector count register down
        elif 0x1F1 <= port <= 0x1F6: s.regs[port - 0x1F0] = val & 0xFF
        elif port == 0x1F7: s.command(val & 0xFF)

class Machine:
    def __init__(s, image, drive):
        s.u = u = Uc(UC_ARCH_X86, UC_MODE_16)
        s.drv = drive
        u.mem_map(0, 0x110000)
        u.mem_write(0xE0000, image[:0x10000]); u.mem_write(0xF0000, image[0x10000:])
        bda = bytearray(256)
        struct.pack_into('<H', bda, 0x0E, EBDA)
        u.mem_write(0x400, bytes(bda))
        u.mem_write(0x13 * 4, struct.pack('<HH', 0xDC26, 0xE000))
        u.mem_write(STUB, b'\xcd\x13\xf4')
        s.p61 = 0
        u.hook_add(UC_HOOK_INSN, s.hin, None, 1, 0, UC_X86_INS_IN)
        u.hook_add(UC_HOOK_INSN, s.hout, None, 1, 0, UC_X86_INS_OUT)
        u.hook_add(UC_HOOK_INTR, s.hint)
        u.hook_add(UC_HOOK_MEM_READ, s.hirq, None, 0x48E, 0x48E)
    def hirq(s, u, access, addr, size, value, ud):
        u.mem_write(0x48E, b'\x80')          # IRQ 14 "already happened"
    def hin(s, u, port, size, ud):
        if port == 0x61:
            s.p61 ^= 0x10; return s.p61
        return s.drv.inp(port)
    def hout(s, u, port, size, value, ud):
        s.drv.out(port, value)
    def hint(s, u, intno, ud):
        r = u.reg_read
        if intno == 0x13:                    # vector through the IVT
            ip, cs, fl = r(UC_X86_REG_IP), r(UC_X86_REG_CS), r(UC_X86_REG_FLAGS)
            sp = (r(UC_X86_REG_SP) - 6) & 0xFFFF
            u.mem_write(r(UC_X86_REG_SS) * 16 + sp, struct.pack('<HHH', ip, cs, fl & 0xFFFF))
            u.reg_write(UC_X86_REG_SP, sp)
            off, seg = struct.unpack('<HH', u.mem_read(0x4C, 4))
            u.reg_write(UC_X86_REG_CS, seg); u.reg_write(UC_X86_REG_IP, off)
        elif intno == 0x15:                  # 90xx/91xx device busy/post: return, CF clear
            u.reg_write(UC_X86_REG_FLAGS, r(UC_X86_REG_FLAGS) & ~1)
            u.reg_write(UC_X86_REG_AH, 0)
        else:
            raise RuntimeError(f'INT {intno:#x}')
    def regs(s, **kw):
        for k, v in kw.items():
            s.u.reg_write(getattr(sys.modules['unicorn.x86_const'], 'UC_X86_REG_' + k.upper()), v)
    def near(s, off, **kw):                  # near call into E000 with return to STOP
        s.regs(ss=0, sp=0x7000, ds=0x40, **kw)
        s.u.mem_write(0x7000 - 2, struct.pack('<H', STOP & 0xFFFF))
        s.regs(sp=0x7000 - 2, cs=0xE000)
        s.u.emu_start(0xE0000 + off, STOP, count=2_000_000)
    def int13(s, **kw):
        s.regs(ss=0, sp=0x7000, cs=0, **kw)
        s.u.emu_start(STUB, STUB + 2, count=5_000_000)
        r = s.u.reg_read
        return dict(ax=r(UC_X86_REG_AX), cx=r(UC_X86_REG_CX), dx=r(UC_X86_REG_DX),
                    cf=r(UC_X86_REG_FLAGS) & 1, es=r(UC_X86_REG_ES), bx=r(UC_X86_REG_BX))
    def fdpt(s):
        return bytes(s.u.mem_read(EBDA * 16 + 0x3D, 16))

def chs_of(cx, dx):
    return ((cx >> 8) | ((cx & 0xC0) << 2), dx >> 8, cx & 0x3F)

def run(image, cyl, heads, spt, lba=True, label=''):
    drv = ATA(cyl, heads, spt, lba)
    m = Machine(image, drv)
    m.near(0xD995, edx=0x80)                 # POST: identify + build FDPT for drive 80h
    m.u.mem_write(0x475, b'\x01')            # one fixed disk
    f = m.fdpt()
    print(f'--- {label}: drive {cyl}/{heads}/{spt} ({drv.total} sectors, {drv.total*512/2**20:.0f} MB) LBA={lba}')
    print(f'    FDPT cyl {struct.unpack_from("<H",f,0)[0]} heads {f[2]} spt {f[14]}  logical heads [4]={f[4]} flags [7]={f[7]}')
    g = m.int13(eax=0x0800, edx=0x0080)
    lc, lh, ls = chs_of(g['cx'], g['dx'])
    ncyl, nhead = lc + 1, lh + 1
    print(f'    AH=08: max cyl {lc} max head {lh} spt {ls}  -> {ncyl}x{nhead}x{ls} = {ncyl*nhead*ls*512/2**20:.0f} MB  CF={g["cf"]}')
    ok = True
    tests = [(0, 0, 1), (0, 1, 1), (1, 0, 1), (ncyl // 2, nhead // 3, ls // 2 or 1), (ncyl - 1, nhead - 1, ls)]
    for c, h, sct in tests:
        want = (c * nhead + h) * ls + sct - 1
        cx = (c & 0xFF) << 8 | ((c >> 2) & 0xC0) | sct
        drv.log.clear()
        m.u.mem_write(0x8000, b'\0' * 1024)
        r = m.int13(eax=0x0202, ecx=cx, edx=(h << 8) | 0x80, es=0, ebx=0x8000)
        data = bytes(m.u.mem_read(0x8000, 1024))
        got = struct.unpack_from('<I', data, 0)[0]; got2 = struct.unpack_from('<I', data, 512)[0]
        asked = drv.log[0][1] if drv.log else None
        good = r['cf'] == 0 and got == want and got2 == want + 1 and want + 1 < drv.total
        ok &= good
        print(f'    read C{c} H{h} S{sct} -> LBA {want}: drive got {asked}, data {got},{got2}, AH={r["ax"]>>8:02x} CF={r["cf"]}  {"OK" if good else "FAIL"}')
    # write + read back one sector at the far end
    c, h, sct = tests[-1]
    m.u.mem_write(0x9000, bytes(range(256)) * 2)
    cx = (c & 0xFF) << 8 | ((c >> 2) & 0xC0) | sct
    w = m.int13(eax=0x0301, ecx=cx, edx=(h << 8) | 0x80, es=0, ebx=0x9000)
    m.u.mem_write(0x8000, b'\0' * 512)
    r = m.int13(eax=0x0201, ecx=cx, edx=(h << 8) | 0x80, es=0, ebx=0x8000)
    good = w['cf'] == 0 and r['cf'] == 0 and bytes(m.u.mem_read(0x8000, 512)) == bytes(range(256)) * 2
    ok &= good
    print(f'    write+read back C{c} H{h} S{sct}: {"OK" if good else "FAIL"}')
    return ok

if __name__ == '__main__':
    img = open(sys.argv[1], 'rb').read()
    allok = True
    allok &= run(img, 4066, 16, 63, True, '2 GB CF (the SiliconSystems card)')
    allok &= run(img, 7964, 16, 63, True, '4 GB CF')
    allok &= run(img, 16383, 16, 63, True, '8 GB CF (IDENTIFY capped at 16383 cyl)')
    allok &= run(img, 980, 16, 63, True, '480 MB drive (no translation)')
    allok &= run(img, 4066, 16, 63, False, '2 GB drive without LBA (CHS fallback)')
    print('ALL OK' if allok else 'SOME FAILED')
