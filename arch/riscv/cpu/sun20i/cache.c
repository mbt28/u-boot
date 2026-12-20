// SPDX-License-Identifier: GPL-2.0+
/*
 * The C906 enables its caches through a T-Head CSR; the range maintenance
 * operations are the common T-Head ones (SYS_CACHE_THEAD_CMO).
 */

#include <asm/csr.h>
#include <cpu_func.h>
#include <linux/bitops.h>

#define CSR_MHCR		0x7c1
#define  CSR_MHCR_IE		BIT(0)
#define  CSR_MHCR_DE		BIT(1)

/*
 * th.dcache.ciall: write back and invalidate the whole data cache. The DRAM
 * driver needs it when it changes the address mapping with the cache on.
 */
void flush_dcache_all(void)
{
	asm volatile(".long 0x0030000b\n\t"	/* th.dcache.ciall */
		     ".long 0x0190000b"		/* th.sync.s */
		     ::: "memory");
}

#if CONFIG_IS_ENABLED(RISCV_MMODE)
void icache_enable(void)
{
	csr_set(CSR_MHCR, CSR_MHCR_IE);
}

void dcache_enable(void)
{
	csr_set(CSR_MHCR, CSR_MHCR_DE);
}

int icache_status(void)
{
	return (csr_read(CSR_MHCR) & CSR_MHCR_IE) != 0;
}

int dcache_status(void)
{
	return (csr_read(CSR_MHCR) & CSR_MHCR_DE) != 0;
}
#endif /* CONFIG_IS_ENABLED(RISCV_MMODE) */
