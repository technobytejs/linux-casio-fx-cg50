// SPDX-License-Identifier: GPL-2.0-only
/*
 * fx-CG50 cold-boot stub: initialise the clock generator, copy the kernel
 * and DTB from NOR flash into DRAM, and enter the Linux kernel at P1.
 *
 * This is the standalone-boot counterpart of the g3a loader: on a calculator
 * the Casio OS has already brought up SDRAM and the PFC, while a cold ROM
 * boot has to do the minimum itself.  The emulator models only the CPG needs;
 * the SDRAM writes below are the values the Casio boot code uses and are
 * harmless on the model.
 */
typedef unsigned int u32;

#define KERNEL_FLASH_P1 0x80100000u
#define KERNEL_PHYS     0x0c001000u
#define DTB_FLASH_P1    0x80800000u
#define DTB_PHYS        0x0c7f0000u

#ifndef KERNEL_WORDS
#define KERNEL_WORDS 0x80000u
#endif
#ifndef DTB_WORDS
#define DTB_WORDS 0x100u
#endif

static void copy_words(volatile u32 *dst, volatile const u32 *src, u32 n)
{
	while (n--)
		*dst++ = *src++;
}

void boot_main(void)
{
	volatile u32 *cpg = (volatile u32 *)0xa4150000u;
	volatile u32 *bsc = (volatile u32 *)0xfec10000u;
	void (*entry)(u32) = (void (*)(u32))0x8c002000u;

	/* CPG: 32.768 kHz reference, FLL 450, PLL 16, Iphi 117.96 MHz,
	 * Pphi 29.4912 MHz.  The OS uses the same final FRQCR. */
	cpg[0x24 / 4] = 0x00005000u;	/* PLLCR: PLLE | FLLE */
	cpg[0x50 / 4] = 0x00004384u;	/* FLLFRQ: SELXM=1, FLF=900 */
	cpg[0x00 / 4] = 0x0f011112u;	/* FRQCR */

	/* SDRAM/bus timing as programmed by the Casio boot code. */
	bsc[0x00 / 4] = 0x00010013u;
	bsc[0x04 / 4] = 0x36da0400u;
	bsc[0x08 / 4] = 0x36da3400u;
	bsc[0x0c / 4] = 0x36db4400u;
	bsc[0x18 / 4] = 0x17df0400u;
	bsc[0x1c / 4] = 0x34d30200u;
	bsc[0x20 / 4] = 0x34d30200u;
	bsc[0x24 / 4] = 0x000003c0u;
	bsc[0x28 / 4] = 0x000003c0u;
	bsc[0x2c / 4] = 0x000024d1u;
	bsc[0x38 / 4] = 0x000203c1u;
	bsc[0x3c / 4] = 0x000302c0u;

	copy_words((volatile u32 *)KERNEL_PHYS,
		   (volatile const u32 *)KERNEL_FLASH_P1, KERNEL_WORDS);
	copy_words((volatile u32 *)DTB_PHYS,
		   (volatile const u32 *)DTB_FLASH_P1, DTB_WORDS);

	entry(DTB_PHYS);	/* r4 = physical DTB address */
	for (;;)
		;
}
