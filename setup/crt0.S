/* SPDX-License-Identifier: GPL-2.0-only
 * PS/2 E setup entry. The boot summary (psummary.asm) copies this program from ROM to 1000:0000 and far-calls
 * 1000:0000 with its own stack. We run with CS=DS=ES=SS=1000, SP=FFF0 and return with RETF (AX = 0) to boot.
 */
	.code16gcc
	.section .text.entry,"ax"
	.globl _start
_start:
	cli
	movw	%sp, %cs:caller_sp
	movw	%ss, %cs:caller_ss
	cld
	movw	%cs, %ax
	movw	%ax, %ds
	movw	%ax, %es
	movw	%ax, %ss
	movl	$0xFFF0, %esp
	/* clear .bss */
	movw	$_bss_start, %di
	movw	$_bss_end, %cx
	subw	%di, %cx
	xorb	%al, %al
	rep stosb
	sti
	calll	ps_main
	.globl	ps_return
ps_return:
	cli
	movw	%cs:caller_ss, %ss
	movw	%cs:caller_sp, %sp
	sti
	xorw	%ax, %ax
	lretw

	.section .data
caller_sp:	.word 0
caller_ss:	.word 0
