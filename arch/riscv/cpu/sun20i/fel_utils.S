/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Utility functions for FEL mode: the SPL saves the boot ROM state on
 * entry, so that it can return to the boot ROM's FEL code when it was
 * started over USB.
 */

#include <asm/asm.h>
#include <asm/encoding.h>
#include <linux/linkage.h>

#define CSR_MHCR	0x7c1

ENTRY(save_boot_params)
	la	t0, fel_stash
	REG_S	sp, 0 * SZREG(t0)
	REG_S	ra, 1 * SZREG(t0)
	REG_S	gp, 2 * SZREG(t0)
	REG_S	tp, 3 * SZREG(t0)
	csrr	t1, CSR_MSTATUS
	REG_S	t1, 4 * SZREG(t0)
	csrr	t1, CSR_MIE
	REG_S	t1, 5 * SZREG(t0)
	csrr	t1, CSR_MTVEC
	REG_S	t1, 6 * SZREG(t0)
	csrr	t1, CSR_MHCR
	REG_S	t1, 7 * SZREG(t0)
	j	save_boot_params_ret
ENDPROC(save_boot_params)

/*
 * The arguments are ignored: everything comes back from fel_stash. The boot
 * ROM runs with the caches off, the SPL with them on (MHCR): write the data
 * cache back before turning it off again.
 */
ENTRY(return_to_fel)
	.long	0x0030000b		/* th.dcache.ciall */
	.long	0x0190000b		/* th.sync.s */
	la	t0, fel_stash
	REG_L	t1, 7 * SZREG(t0)
	csrw	CSR_MHCR, t1
	.long	0x0100000b		/* th.icache.iall */
	.long	0x0190000b		/* th.sync.s */
	REG_L	t1, 6 * SZREG(t0)
	csrw	CSR_MTVEC, t1
	REG_L	t1, 5 * SZREG(t0)
	csrw	CSR_MIE, t1
	REG_L	t1, 4 * SZREG(t0)
	csrw	CSR_MSTATUS, t1
	REG_L	tp, 3 * SZREG(t0)
	REG_L	gp, 2 * SZREG(t0)
	REG_L	ra, 1 * SZREG(t0)
	REG_L	sp, 0 * SZREG(t0)
	ret
ENDPROC(return_to_fel)
