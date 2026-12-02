/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Casio fx-CG50 platform support.
 *
 * The CPU is an SH7305 (SH-4A little-endian? no: big-endian, no FPU) with
 * 8 MiB of SDRAM at physical 0x0c000000, 32 MiB of NOR flash at 0, the
 * R61524 LCD on bus area 5 and an SH7724-style key-scan unit.
 */
#include <linux/init.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/sh_intc.h>
#include <linux/of_fdt.h>

#include <asm/irq.h>
#include <asm/machvec.h>

#include "fxcg50-lcd.h"

/*
 * The TMU and the INTC are registered by arch/sh/kernel/cpu/sh4a/setup-sh7305.c
 * (the SH7305 CPU support), so this file only has to describe the board
 * devices: display, keyboard and RTC.
 */

static struct platform_device fxcg50_fb_device = {
	.name		= "fxcg50-fb",
	.id		= -1,
};

static struct resource fxcg50_keysc_resources[] = {
	DEFINE_RES_MEM(0xa44b0000, 0x1000),
	DEFINE_RES_IRQ(evt2irq(0xbe0)),
};

static struct platform_device fxcg50_keysc_device = {
	.name		= "fxcg50-keysc",
	.id		= -1,
	.resource	= fxcg50_keysc_resources,
	.num_resources	= ARRAY_SIZE(fxcg50_keysc_resources),
};

static struct resource fxcg50_rtc_resources[] = {
	DEFINE_RES_MEM(0xa413fec0, 0x40),
	DEFINE_RES_IRQ(evt2irq(0xaa0)),
	DEFINE_RES_IRQ(evt2irq(0xaa0)),
	DEFINE_RES_IRQ(evt2irq(0xaa0)),
};

static struct platform_device fxcg50_rtc_device = {
	.name		= "sh-rtc",
	.id		= -1,
	.resource	= fxcg50_rtc_resources,
	.num_resources	= ARRAY_SIZE(fxcg50_rtc_resources),
};

static struct platform_device *fxcg50_devices[] __initdata = {
	&fxcg50_fb_device,
	&fxcg50_keysc_device,
	&fxcg50_rtc_device,
};

static int __init fxcg50_devices_setup(void)
{
	/*
	 * The RTC is kept running by the boot loader on a real calculator.
	 * Start it here too, so a cold kernel boot has a valid calendar.
	 */
	__raw_writew(0x0000, (void __iomem *)0xa413fec0 + 0x1c); /* RCR1 */
	__raw_writew(0x0009, (void __iomem *)0xa413fec0 + 0x1e); /* RTCEN|START, PES=0 */

	return platform_add_devices(fxcg50_devices,
				    ARRAY_SIZE(fxcg50_devices));
}
device_initcall(fxcg50_devices_setup);

static void __init fxcg50_mem_reserve(void)
{
	early_init_fdt_reserve_self();
	early_init_fdt_scan_reserved_mem();
}

static struct sh_machine_vector mv_fxcg50 __initmv = {
	.mv_name	= "Casio fx-CG50",
	.mv_mem_reserve	= fxcg50_mem_reserve,
};
