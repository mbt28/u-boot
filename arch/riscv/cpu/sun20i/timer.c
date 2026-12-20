// SPDX-License-Identifier: GPL-2.0+
/*
 * Without driver model the SPL keeps time with the TIME CSR, which the
 * C906 implements in hardware and which counts at the 24 MHz oscillator.
 */

#include <time.h>
#include <asm/csr.h>
#include <linux/compiler.h>

unsigned long notrace timer_read_counter(void)
{
	return csr_read(CSR_TIME);
}

ulong notrace get_tbclk(void)
{
	return 24000000;
}
