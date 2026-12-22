# IBM PS/2 E (9533) BIOS work

Tools for modding the PS/2 E's 61G3112 BIOS (128 KB flash, IBM `$0002000.FL2` 03/31/93).

- `tools/xlat.asm`, `tools/ps2epatch.py`: LBA-assisted translation for IDE drives over 528 MB (2/4/8 GB CF),
  patched into IBM's image; new date so UPDTFLSH accepts it.
- `tools/emutest.py`: runs the BIOS's own INT 13h code in Unicorn against a fake ATA drive.
- `tools/ps2edump.asm`: Starter Disk shell that logs CMOS changes and dumps BIOS/CMOS/IDENTIFY/MBR.
- `NOTES.md`: BIOS map, disk code, CMOS layout.

IBM's BIOS is not in this repository; supply your own `$0002000.FL2` from the IBM Starter Disk. Recovery: J22 out
boots the EPROM copy.
