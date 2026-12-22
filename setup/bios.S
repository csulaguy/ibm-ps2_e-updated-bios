/* SPDX-License-Identifier: GPL-2.0-only
 * void bios_int(u8 n, struct regs *r): load regs, INT n (self-patched), store regs + flags.
 * gcc -m16 uses the i386 cdecl ABI with 32-bit stack slots and a 32-bit return address (calll).
 */
	.code16gcc
	.text
	.globl bios_int
bios_int:
	pushl	%ebp
	movl	%esp, %ebp
	pushal
	pushw	%ds
	pushw	%es
	movb	8(%ebp), %al
	movb	%al, %cs:intno
	movl	12(%ebp), %ebx
	movw	28(%ebx), %ax		/* ES from the struct if nonzero */
	testw	%ax, %ax
	jz	0f
	movw	%ax, %es
0:	pushl	%ebx			/* keep struct pointer */
	movl	4(%ebx), %eax		/* ebx last */
	pushl	%eax
	movl	0(%ebx), %eax
	movl	8(%ebx), %ecx
	movl	12(%ebx), %edx
	movl	16(%ebx), %esi
	movl	20(%ebx), %edi
	popl	%ebx
	jmp	1f			/* flush prefetch after patching */
1:	.byte	0xCD
intno:	.byte	0x00
	pushfl
	pushl	%ebx
	movl	8(%esp), %ebx		/* struct pointer (below saved ebx, flags) */
	movw	%cs, %bx		/* DS may have been changed by the BIOS: restore */
	movw	%bx, %ds
	movl	8(%esp), %ebx
	movl	%eax, 0(%ebx)
	popl	%eax
	movl	%eax, 4(%ebx)
	movl	%ecx, 8(%ebx)
	movl	%edx, 12(%ebx)
	movl	%esi, 16(%ebx)
	movl	%edi, 20(%ebx)
	popl	%eax
	movl	%eax, 24(%ebx)
	movw	%es, %ax
	movzwl	%ax, %eax
	movl	%eax, 28(%ebx)
	addl	$4, %esp
	popw	%es
	popw	%ds
	popal
	popl	%ebp
	retl

