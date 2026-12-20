// SPDX-License-Identifier: GPL-2.0+
/*
 * The C906 extension CSR settings follow Samuel Holland's D1 support.
 */

#include <asm/csr.h>
#include <linux/bitops.h>

#define CSR_MXSTATUS		0x7c0
#define  CSR_MXSTATUS_THEADISAEE	BIT(22)	/* T-Head ISA extensions */
#define  CSR_MXSTATUS_MAEE		BIT(21)	/* extended page attributes */
#define  CSR_MXSTATUS_CLINTEE	BIT(17)	/* CLINT S-mode interrupts */
#define  CSR_MXSTATUS_UCME		BIT(16)	/* U-mode cache operations */
#define  CSR_MXSTATUS_MM		BIT(15)	/* misaligned access */
#define CSR_MHCR		0x7c1
#define  CSR_MHCR_BTB		BIT(6)	/* branch target prediction */
#define  CSR_MHCR_BPE		BIT(5)	/* branch prediction */
#define  CSR_MHCR_RS		BIT(4)	/* return stack */
#define  CSR_MHCR_WB		BIT(3)	/* dcache write back */
#define  CSR_MHCR_WA		BIT(2)	/* dcache write allocate */
#define  CSR_MHCR_DE		BIT(1)	/* dcache enable */
#define  CSR_MHCR_IE		BIT(0)	/* icache enable */
#define CSR_MCOR		0x7c2
#define  CSR_MCOR_BTB_INV	BIT(17)	/* invalidate the branch target buffer */
#define  CSR_MCOR_BHT_INV	BIT(16)	/* invalidate the branch history table */
#define  CSR_MCOR_INV		BIT(4)	/* invalidate the selected caches */
#define  CSR_MCOR_CACHE_SEL_ALL	(3 << 0)	/* icache and dcache */
#define CSR_MHINT		0x7c5
#define  CSR_MHINT_IWPE		BIT(9)	/* icache way prediction */
#define  CSR_MHINT_IPLD		BIT(8)	/* icache prefetch */

void harts_early_init(void)
{
	/*
	 * Linux relies on the extended page attributes (MAEE) for uncached
	 * mappings and on the T-Head cache operations (THEADISAEE); only
	 * M-mode can turn them on.
	 */
	csr_set(CSR_MXSTATUS, CSR_MXSTATUS_THEADISAEE | CSR_MXSTATUS_MAEE |
			      CSR_MXSTATUS_CLINTEE | CSR_MXSTATUS_UCME |
			      CSR_MXSTATUS_MM);

	/*
	 * Run with the caches on, as OpenSBI and U-Boot expect to be started:
	 * OpenSBI does not get as far as the next stage with them off.
	 */
	csr_write(CSR_MCOR, CSR_MCOR_BTB_INV | CSR_MCOR_BHT_INV |
			    CSR_MCOR_INV | CSR_MCOR_CACHE_SEL_ALL);
	csr_set(CSR_MHCR, CSR_MHCR_BTB | CSR_MHCR_BPE | CSR_MHCR_RS |
			  CSR_MHCR_WB | CSR_MHCR_WA | CSR_MHCR_DE | CSR_MHCR_IE);
	csr_set(CSR_MHINT, CSR_MHINT_IWPE | CSR_MHINT_IPLD);
}
