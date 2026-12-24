// SPDX-License-Identifier: GPL-2.0+
/*
 * Leave U-Boot for the boot ROM's FEL (USB) mode
 */
#include <command.h>
#include <cpu_func.h>
#include <dm.h>
#include <dm/root.h>
#include <asm/system.h>
#include <linux/delay.h>

/* the entry that the "magic binary" for SD cards jumps to as well */
#define FEL_ENTRY	0xffff0020

static int do_fel(struct cmd_tbl *cmdtp, int flag, int argc,
		  char *const argv[])
{
	puts("Entering FEL mode. Reset or power-cycle the board to leave it.\n");
	mdelay(20);

	dm_remove_devices_flags(DM_REMOVE_ACTIVE_ALL);
	/* interrupts and caches off, as the boot ROM starts */
	cleanup_before_linux();
	/* the boot ROM's own vectors, at 0xffff0000 */
	set_cr(get_cr() | CR_V);
	((void (*)(void))FEL_ENTRY)();

	return CMD_RET_FAILURE;
}

U_BOOT_CMD(fel, 1, 0, do_fel, "enter the boot ROM's USB (FEL) mode", "");
