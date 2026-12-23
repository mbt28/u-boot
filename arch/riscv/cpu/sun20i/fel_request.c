// SPDX-License-Identifier: GPL-2.0+
/*
 * Enter the boot ROM's FEL (USB) mode on request. A board that boots from
 * an SD card and has no FEL button can only get there through software: the
 * request is the word Allwinner's own boot0 uses, in an RTC register that
 * keeps its value over a warm reset. From the U-Boot prompt:
 *
 *	mw.l 0x07090108 0x5aa5a55a; reset
 */

#include <cpu_func.h>
#include <asm/io.h>
#include <linux/bitops.h>

#define RTC_BGR_REG		0x0701020c
#define RTC_FEL_REQUEST		0x07090108	/* GP_DATA_REG2 */
#define FEL_REQUEST_MAGIC	0x5aa5a55a

#define CCU_AHB_CLK_REG		0x02001510
#define CCU_APB0_CLK_REG	0x02001520
#define CCU_CPU_AXI_CFG_REG	0x02001d00
#define CCU_USB_BGR_REG		0x02001a8c
#define CLK_SRC_DIV_MASK	((3 << 24) | (3 << 8) | 3)

/*
 * Call this before the clocks are set up. The boot ROM's SD card loader has
 * run, so its bus clocks go back to their reset values first, and the stack
 * leaves the SRAM that the FEL code uses for itself.
 */
void sun20i_fel_request(void)
{
	setbits_le32((void *)RTC_BGR_REG, BIT(16) | BIT(0));
	if (readl((void *)RTC_FEL_REQUEST) != FEL_REQUEST_MAGIC)
		return;
	writel(0, (void *)RTC_FEL_REQUEST);	/* only once */

	clrbits_le32((void *)CCU_AHB_CLK_REG, CLK_SRC_DIV_MASK);
	clrbits_le32((void *)CCU_APB0_CLK_REG, CLK_SRC_DIV_MASK);
	writel(0x0301, (void *)CCU_CPU_AXI_CFG_REG);
	setbits_le32((void *)CCU_USB_BGR_REG, BIT(16));
	for (int i = 0; i < 240000; i++)
		asm volatile("nop");
	setbits_le32((void *)CCU_USB_BGR_REG, BIT(0));
	for (int i = 0; i < 2400000; i++)
		asm volatile("nop");

	/* the boot ROM runs with the caches off */
	flush_dcache_all();
	dcache_disable();
	icache_disable();
	asm volatile("li sp, 0x28000\n\tli t0, 0x20\n\tjr t0" ::: "memory");
	__builtin_unreachable();
}
