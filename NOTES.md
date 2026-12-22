# PS/2 E (9533) BIOS 61G3112

- IBM image: ibm/$0002000.FL2 (03/31/93, Starter Disk L7GT05A). 128 KB raw, E000 + F000 halves, each sums to 00
  (fix-up byte at xFFFF). Flash = this file. EPROM (J22 out) = same code dated 03/17/93.
- Settings: SC.EXE keeps them in PS/2 extended NVRAM (74h/75h index, 76h data), not in CMOS.

## Fixed disk (E000 half)
- INT 13h fixed-disk entry E000:DC26 (floppy -> INT 40h). Dispatcher DCDF, function table DC93.
- POST: D995 = INT 13h AH=25h (IDENTIFY to 0:7C00) and the FDPT built in the EBDA at [40:0E]:3D (drive 0) / 4D:
  [0] cyl [2] heads [5] precomp [8] control [9] multi [0A] [0C] [0E] spt [0F] from IDENTIFY. Physical geometry.
- Task file: DD4D-DD6F fills bp-8 sector, bp-7/-6 cylinder, bp-5 drive/head; E101 writes bp-0Ah..bp-4 to 1F1-1F7.
- AH=08 (DEBD) returns (cyl-2) in 10 bits: 4066 cyl wraps to 993 (the "528 MB limit": 2 GB card = 489 MB).
- AH=09 (DF0B) INIT DRIVE PARAMETERS from the FDPT. AH=15 (DE7D) = heads*spt*(cyl-1).
- Waits: INT 15h AH=90h, then BDA 8Eh bit 7 (IRQ 14 handler E31C). After a write IBM checks 1F2 == 0.

## Translation (tools/xlat.asm at E000:B800, tools/ps2epatch.py)
- FDPT stays physical; [4] = logical heads (32/64/128/255, 0 = none), [7] bit0 = LBA. post hook at D9FB (JMP),
  xlat at DD4D (CALL, logical CHS -> LBA or physical CHS for sector functions 02-04, 0A-0C), geo08 at DED4.
- tools/emutest.py runs IBM's code in Unicorn with a fake ATA drive (.venv): stock reproduces 993x16x63 for the
  2 GB card; patched gives 1016x64x63 (2 GB), 995x128x63 (4 GB), 1024x255x63 (8 GB), reads/writes on the right LBA.
- Build: python3 tools/ps2epatch.py 'ibm/$0002000.FL2' build/ps2e-xlat-121297.FL2 (date 12/12/97).
  /root/ps2eflash.img = Starter Disk with that file in place of IBM's (543 bytes differ). /root/ps2erestore.img = stock.

## Settings (SC.EXE captures 2026-12-22, /root/ps2e_2 + photos)
- Extended NVRAM (74h/75h/76h) reads all FF on the E; SC only uses it on other models. Everything is in CMOS.
- BIOS CMOS helpers: F000:2025/2040 read (AL = index, bit 7 forced = NMI off), F000:205B/2063 write (AH = value).
- 10h: diskette types, high nibble = drive 0, low nibble = drive 1 (4 = 1.44 MB, 6 = 2.88 MB, 1 = 360 KB 5.25").
  1Bh mirrors 10h; 1Ch/1Dh = 10h when drive 2 = external 360 KB. 14h bits 7-6 = number of diskettes - 1.
- 0Eh bit 5 = POST configuration mismatch (set when the external 360s were absent).
- 21h (SC routine 422A builds it): bits 2-0 = XGA instance (Video I/O 2100h + 10h*n: 6 = 2160 default),
  bits 4-3 = coprocessor ROM/registers: ROM C6000h + n*8000h, registers C7C00 + n*8000 (11 = DFC00 default,
  10 = D7C00, 01 = CFC00, 00 = C7C00), bits 7-5 = 1 MB VRAM aperture at (8 + n) MB, 7 = disabled (default).
  BIOS F000:B20E reads 21h & 7 for the XGA instance.
- 22h bit 0 = coprocessor ROM/RAM select (1 = RAM default, 0 = ROM); other bits stay 1.
- 31h = system board POS 102h image: bit 0 board enable, bit 1 diskette, bit 2 serial enable, bit 3 serial select
  (1 = SERIAL_1, 0 = SERIAL_2), bit 4 parallel enable, bits 6-5 parallel (00 = PARALLEL_1, 01 = _2, 10 = _3),
  bit 7 parallel mode. Default 9F. (34h bit 4 dropped to 0 once with serial disabled + PARALLEL_2: unexplained.)
- 32h/33h = CRC-16/CCITT (poly 1021h, init FFFFh, no reflection) over 10h-31h, big-endian (32h = high byte).
  Verified on all 7 distinct captures. Anything the setup writes in 10h-31h must update it.
- Free for the new setup: 5Dh-79h (29 bytes) stay FF in every capture, and neither BIOS nor SC.EXE addresses
  them (BIOS uses 00-3F, 54, 7A-7E; SC uses 0E-22, 31, 35, 36, 42, 53-56, 5B, 5C).
- POST-computed, not settings: 17h/18h and 35h/36h = extended memory KB (aperture at 8/9 MB cuts it to 7/8 MB),
  31h-33h and 40h/41h change with everything (checksums/CRC), 4Bh-54h = memory map.

## Quick memory test (tools/quickmem.asm at F000:DF00)
- POST tests extended memory per 64 KB block in protected mode: loop F000:133F-13D6, block test F000:56C2
  (CX = words: 8000h = whole block; data-line patterns, FF00 byte lanes, AA55 fill + read back, parity check),
  second pass 13F6-1451 only checks the first word. Ctrl+Alt+Del ([40:72] = 1234h) already skips all of it.
- Patch: 13A8 mov cx,8000h -> call DF00 (quickmem.asm v3: zero-fills the block, CX = 40h when CMOS 5Dh bit 0 = 1).
  Must read CMOS with index DDh (bit 7 set): F000:2025 restores NMI mask from bit 7; v1/v2 used 5Dh -> NMI on -> hang.
  is 1 and 8000h when 0. 5Dh is FF until our setup writes it, so quick is the default.

## Boot summary (tools/psummary.asm at E000:A000, test: tools/sumtest.py)
- Hook: F000:1DBB "call 3D4Bh / sti / int 19h / hlt" -> "call far E000:A000 / int 19h". The entry jumps to IBM's
  3D4Bh with F000:3633 (an existing RETF) as its return address, then runs the summary. No new code in F000.
- F000:CC00-DFFF (zero fill) is NOT free: F000:4FB5 makes segment FCC0 = that area, POST scratch RAM once the
  BIOS is shadowed. quickmem v1-v3 lived at F000:DF00 and got overwritten mid-test -> PM exception, hang after
  640 KB, then error 115 on the next (EPROM) boot. Any future F000 code must go elsewhere (check E065-, F0FC-).
- ThinkPad tpsetup layout: box with CPU, NPU, floppies (CMOS 10h), XGA I/O (CMOS 21h), part number, BIOS date,
  memory test mode (5Dh) | base/ext memory, hard disks from the FDPT (MB, LBA/CHS), COM/LPT from the BDA; under
  the box the drive model (INT 13h AH=25h IDENTIFY to 0:7C00) and drive vs BIOS C/H/S. Countdown CMOS 5Eh
  (10xsssss, 2-30 s; default 5), Enter boots, Space holds. F1 setup comes with the setup module.

## Setup (setup/psetup.c, gcc -m16, at E000:0100, ~10 KB; test: tools/setuptest.py)
- F1 on the summary (or while held) copies it to 1000:0000 and far-calls it; Esc / Exit Without Saving returns
  and the summary boots. F10 / Save: writes changed bytes 0Eh-7Fh, CRC 32h/33h, then 8042 reset (FEh), port 92h.
- Pages: Standard (RTC date/time via INT 1Ah, written at once; diskette A/B -> 10h, 1Bh mirror, 14h count),
  Devices (31h serial/parallel), Video (21h instance/aperture/coprocessor, 22h ROM/RAM), Boot and Memory (5Dh
  memory test, 5Eh summary delay). Changed rows: marker + yellow, count on the main menu.
- Presets: DOS/Win 3.11, OS/2 Warp, Win 95, IBM Defaults (table in psetup.c). They differ only in memory test and
  summary delay: the E has no other settings that matter per OS; all reset ports/XGA to IBM's values.

## Setup 1.1 (12/18/97 test build)
- Same screens as tpsetup: header "BIOS SETUP UTILITIES", two-column main menu with key-legend box and help bar,
  setting pages with the "Available Options" panel, Y/N boxes, F2/F3 color schemes (tpsetup's 8; saved at once
  in CMOS 5Fh as A0h|n, outside the CRC range), System Information page (CPU, memory, drives with IDENTIFY and
  BIOS geometry, ports, XGA-2, INT 15h C0h IDs).
- Boot summary matches the ThinkPad's: title line "... Setup 1.1", left column CPU/NPU/clock/drive A/display/
  part number/date, prompt "Press <F1> for SETUP, <Enter> to boot now ... n" (Space still holds, undocumented).
