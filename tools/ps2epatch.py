#!/usr/bin/env python3
"""ps2epatch.py - build a modified PS/2 E (9533) BIOS from IBM's $0002000.FL2 (61G3112, 03/31/93).
  python3 ps2epatch.py IN.FL2 OUT.FL2 [--date MM/DD/YY]
Adds LBA-assisted translation for IDE drives over 528 MB (tools/xlat.asm), a quick memory test
(tools/quickmem.asm, CMOS 5Dh bit 0) and sets a new BIOS date
(IBM's UPDTFLSH refuses a flash with the same date). IBM's strings, part number and model bytes stay."""
import sys, subprocess, hashlib, os, argparse, struct

IBM_SHA = 'f1a0f44bfeff04305330ae8dc7792359c0eb835b04b679143482ed0a7e995898'
QM_ORG = 0x1DF00            # F000:DF00, end of the zero fill at F000:CBFE-DFFF
SETUP_ORG = 0x0100          # E000:0100, setup program (setup/psetup.c), copied to 1000:0000 by F1
SUM_ORG = 0xA000            # E000:A000, boot summary (tools/psummary.asm)
STUB_ORG = 0x1DF40          # F000:DF40, stub: IBM's call 3D4B, then far call E000:SUM_ORG
XLAT_ORG = 0xB800            # E000:B800, in the CC filler right below IBM's code at E000:C0D0
HERE = os.path.dirname(os.path.abspath(__file__))

def asm():
    out = os.path.join(HERE, '..', 'build', 'xlat.bin')
    subprocess.run(['nasm', '-f', 'bin', f'-DXLAT_ORG={XLAT_ORG:#x}', '-o', out,
                    os.path.join(HERE, 'xlat.asm')], check=True)
    return open(out, 'rb').read()

def asm_qm():
    out = os.path.join(HERE, '..', 'build', 'quickmem.bin')
    subprocess.run(['nasm', '-f', 'bin', f'-DQM_ORG={QM_ORG & 0xFFFF:#x}', '-o', out,
                    os.path.join(HERE, 'quickmem.asm')], check=True)
    return open(out, 'rb').read()

def setup_bin(quickmem=True):
    env = dict(os.environ, SETUP_CFLAGS='' if quickmem else '-DNO_QUICKMEM')
    subprocess.run([os.path.join(HERE, '..', 'setup', 'build.sh')], check=True, stdout=subprocess.DEVNULL, env=env)
    return open(os.path.join(HERE, '..', 'setup', 'out', 'psetup.bin'), 'rb').read()

def asm_sum(setup_len, quickmem=True):
    out = os.path.join(HERE, '..', 'build', 'psummary.bin')
    subprocess.run(['nasm', '-f', 'bin', f'-DSUM_ORG={SUM_ORG:#x}', f'-DSETUP_ORG={SETUP_ORG:#x}',
                    f'-DSETUP_LEN={setup_len:#x}'] + ([] if quickmem else ['-DNO_QUICKMEM']) + ['-o', out,
                    os.path.join(HERE, 'psummary.asm')], check=True)
    return open(out, 'rb').read()

def put(img, off, old, new):
    old = bytes.fromhex(old) if isinstance(old, str) else old
    assert img[off:off + len(old)] == old, f'unexpected bytes at {off:#x}: {img[off:off+len(old)].hex()}'
    assert len(new) == len(old)
    img[off:off + len(new)] = new

def rel16(at, target):        # E8/E9 at 'at' (E000 offsets)
    return ((target - (at + 3)) & 0xFFFF).to_bytes(2, 'little')

def build(src, date='12/12/97', quickmem=True):
    img = bytearray(src)
    assert hashlib.sha256(src).hexdigest() == IBM_SHA, 'not IBM 61G3112 03/31/93'
    code = asm()
    end = XLAT_ORG + len(code)
    assert end <= 0xC0D0 and set(img[XLAT_ORG:end]) == {0xCC}, 'filler area not free'
    img[XLAT_ORG:end] = code
    POST, XLAT, GEO = XLAT_ORG, XLAT_ORG + 3, XLAT_ORG + 6
    # 1. end of the FDPT builder: clc / pop si / pop ds / ret  ->  jmp post
    put(img, 0xD9FB, 'f85e1fc3', b'\xe9' + rel16(0xD9FB, POST) + b'\x90')
    # 2. task-file register setup DD4D-DD6F (push ax ... pop ax)  ->  call xlat + nops
    old = img[0xDD4D:0xDD70]
    assert old[:4] == bytes.fromhex('508ac124') and old[-1] == 0x58
    put(img, 0xDD4D, bytes(old), b'\xe8' + rel16(0xDD4D, XLAT) + b'\x90' * (len(old) - 3))
    # 3. INT 13h AH=08 geometry DED4-DEEE  ->  call geo08 + nops
    old = img[0xDED4:0xDEEF]
    assert old[:3] == bytes.fromhex('268b07') and old[-2:] == bytes.fromhex('fece')
    put(img, 0xDED4, bytes(old), b'\xe8' + rel16(0xDED4, GEO) + b'\x90' * (len(old) - 3))
    # 4. quick memory test: F000:13A8 mov cx,8000h -> call quickcx
    qm = asm_qm() if quickmem else b''
    assert not qm or set(img[QM_ORG:QM_ORG + len(qm)]) == {0}
    img[QM_ORG:QM_ORG + len(qm)] = qm
    if quickmem: put(img, 0x113A8, 'b90080', b'\xe8' + rel16(0x13A8, QM_ORG & 0xFFFF))
    # 4b. boot summary: F000:1DBB call 3D4Bh (last POST step before sti / int 19h) -> call stub
    su = setup_bin(quickmem)
    assert SETUP_ORG + len(su) <= SUM_ORG and set(img[SETUP_ORG:SETUP_ORG + len(su)]) == {0xCC}
    img[SETUP_ORG:SETUP_ORG + len(su)] = su
    sm = asm_sum(len(su), quickmem)
    assert SUM_ORG + len(sm) <= XLAT_ORG and set(img[SUM_ORG:SUM_ORG + len(sm)]) == {0xCC}
    img[SUM_ORG:SUM_ORG + len(sm)] = sm
    so = STUB_ORG & 0xFFFF
    stub = b'\xe8' + rel16(so, 0x3D4B) + b'\x9a' + struct.pack('<HH', SUM_ORG, 0xE000) + b'\xc3'
    assert set(img[STUB_ORG:STUB_ORG + len(stub)]) == {0}
    img[STUB_ORG:STUB_ORG + len(stub)] = stub
    put(img, 0x11DBB, 'e88d1f', b'\xe8' + rel16(0x1DBB, so))
    # 5. date: every copy of 03/31/93 (E000 C2CF, C345 and F000:FFF5)
    d = date.encode()
    hits = [i for i in range(len(img) - 8) if img[i:i + 8] == b'03/31/93']
    assert len(hits) == 3, hits
    for i in hits:
        img[i:i + 8] = d
    # 6. checksums: each 64 KB half sums to 00, fix-up byte at its last byte
    for base in (0, 0x10000):
        img[base + 0xFFFF] = 0
        img[base + 0xFFFF] = (-sum(img[base:base + 0x10000])) & 0xFF
        assert sum(img[base:base + 0x10000]) & 0xFF == 0
    return bytes(img)

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('src'); ap.add_argument('dst'); ap.add_argument('--date', default='12/12/97')
    ap.add_argument('--no-quickmem', action='store_true')
    a = ap.parse_args()
    out = build(open(a.src, 'rb').read(), a.date, not a.no_quickmem)
    open(a.dst, 'wb').write(out)
    src = open(a.src, 'rb').read()
    diff = [i for i in range(len(out)) if out[i] != src[i]]
    print(f'{a.dst}: {len(diff)} bytes changed, sha256 {hashlib.sha256(out).hexdigest()}')
