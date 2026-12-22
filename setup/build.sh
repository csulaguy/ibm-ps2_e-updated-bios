#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Build the PS/2 E setup program -> out/psetup.bin (flat, loads at 1000:0000)
set -e
cd "$(dirname "$0")"
CF="-m16 -march=i386 -Os -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -mregparm=0 -Wall -Wno-unused-function -ffunction-sections -fdata-sections"
mkdir -p out
gcc $CF -c crt0.S -o out/crt0.o
gcc $CF -c bios.S -o out/bios.o
gcc $CF $SETUP_CFLAGS -c psetup.c -o out/psetup.o
ld -m elf_i386 -T link.ld -nostdlib --gc-sections -o out/psetup.elf out/crt0.o out/psetup.o out/bios.o
objcopy -O binary -j .text -j .rodata -j .data out/psetup.elf out/psetup.bin
ls -l out/psetup.bin
