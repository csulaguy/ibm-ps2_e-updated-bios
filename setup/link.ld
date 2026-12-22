/* SPDX-License-Identifier: GPL-2.0-only */
OUTPUT_FORMAT("elf32-i386")
ENTRY(_start)
SECTIONS {
  . = 0;
  .text : { *(.text.entry) *(.text*) }
  .rodata : { *(.rodata*) }
  .data : { *(.data*) }
  . = ALIGN(2);
  _image_end = .;
  _bss_start = .;
  .bss : { *(.bss*) *(COMMON) }
  _bss_end = .;
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
