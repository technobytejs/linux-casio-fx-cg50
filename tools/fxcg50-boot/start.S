/* SPDX-License-Identifier: GPL-2.0-only
 *
 * fx-CG50 cold-boot stub.  The SH7305 starts at P1 0x80000000 (physical 0)
 * with the MMU off.  Set a DRAM stack and enter C.
 */
	.section .text
	.global _start
_start:
	mov.l	.Lsr, r0
	ldc	r0, sr
	mov.l	.Lstack, r15
	mov.l	.Lmain, r0
	jmp	@r0
	 nop
	.align 2
.Lsr:	.long	0x400080f0
.Lstack:.long	0x8c7f0000
.Lmain:	.long	boot_main

	.section .note.GNU-stack,"",@progbits
