// SPDX-License-Identifier: GPL-2.0+
/*
 * The F133-B head unit's recovery menu, on its panel and touch screen.
 *
 * The boot script starts a U-Boot of its own for it when the system asked
 * for recovery (RTC GP_DATA_REG7 = "LERC"). The menu asks for the next
 * start in the same way and resets the SoC, so whatever comes next finds
 * the hardware as after any reset. While it is open it sends the front
 * panel MCU its keep-alive: the MCU switches the unit off and on without.
 *
 * Every page works by touch, and with just previous, next and select: the
 * arrows and Enter of a USB keyboard stand for a knob, Esc goes back.
 */

#include <cli.h>
#include <command.h>
#include <cpu_func.h>
#include <dm.h>
#include <env.h>
#include <i2c.h>
#include <stdio_dev.h>
#include <time.h>
#include <usb.h>
#include <version_string.h>
#include <video.h>
#include <vsprintf.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <linux/bitops.h>
#include <linux/delay.h>

#include "f133b_ui.h"

#define PIO			0x02000000UL
#define CCU			0x02001000UL
#define UART1			0x02500400UL
#define RTC_BGR			0x0701020cUL
#define RTC_FEL_REQUEST		0x07090108UL	/* read by the SPL */
#define FEL_REQUEST_MAGIC	0x5aa5a55a
#define RTC_NEXT_START		0x0709011cUL	/* read by the boot script */
#define RTC_PROGRESS		0x07090114UL	/* 0xb008: menu, bit 0: no touch */
#define NEXT_START_PREVIOUS	0x4c455052	/* "LEPR" */
#define NEXT_START_TRIAL	0x4c455431	/* "LET1" */

/* asks for touch_test() instead of the menu */
#define RTC_TEST		0x07090100UL
#define RTC_TEST_MAGIC		0x54455354

/*
 * The console area of Linux's ramoops, which keeps its content over a
 * reset: the next Linux shows this log in /sys/fs/pstore/console-ramoops-0
 */
#define LOG_BASE		0x41f10000UL
#define LOG_SIZE		0x8000

#define TOUCH_STATUS		0x814e
#define TOUCH_POINT1		0x814f

DECLARE_GLOBAL_DATA_PTR;

extern u8 __ttf_nimbus_sans_l_regular_begin[];

static struct udevice *vdev, *touch;
static bool touch_ok;

static void note(const char *fmt, ...)
{
	struct {
		u32 sig, start, size;
		char data[];
	} *log = (void *)LOG_BASE;
	static u32 size;
	va_list args;

	if (size > LOG_SIZE - 512)
		return;
	va_start(args, fmt);
	size += vscnprintf(log->data + size, 256, fmt, args);
	va_end(args);
	log->sig = 0x43474244;
	log->start = size;
	log->size = size;
	flush_dcache_range(LOG_BASE, LOG_BASE + LOG_SIZE);
}

static void mcu_init(void)
{
	/* UART1 on PG12/PG13, 24 MHz / 16 / 13 = 115200 baud */
	setbits_le32((void *)(CCU + 0x90c), BIT(17) | BIT(1));
	clrsetbits_le32((void *)(PIO + 0x124), 0xff << 16, 0x77 << 16);
	writel(0x83, (void *)(UART1 + 0x0c));
	writel(13, (void *)(UART1 + 0x00));
	writel(0, (void *)(UART1 + 0x04));
	writel(0x03, (void *)(UART1 + 0x0c));
	writel(0x07, (void *)(UART1 + 0x08));
}

/* The keep-alive (command A0), every 2 s */
static void mcu_poll(void)
{
	static const u8 ping[] = { 0x02, 0x80, 0xa0, 0x00, 0x20 };
	static ulong last;
	static bool sent;
	uint i;

	if (sent && get_timer(last) < 2000)
		return;
	/* the transmit FIFO holds 64 bytes */
	for (i = 0; i < sizeof(ping); i++)
		writel(ping[i], (void *)(UART1 + 0x00));
	last = get_timer(0);
	sent = true;
}

static void pg_level(int pin, int level)
{
	clrsetbits_le32((void *)(PIO + 0x120 + pin / 8 * 4),
			0xf << (pin % 8 * 4), 1 << (pin % 8 * 4));
	clrsetbits_le32((void *)(PIO + 0x130), BIT(pin), level ? BIT(pin) : 0);
}

/* Goodix GT927: reset PG8; its interrupt line PG7 selects address 0x14 */
static int touch_init(void)
{
	struct udevice *bus;
	u8 id[4] = "";
	int ret;

	pg_level(8, 0);
	mdelay(20);
	pg_level(7, 1);
	mdelay(1);
	pg_level(8, 1);
	mdelay(10);
	pg_level(7, 0);
	mdelay(50);
	clrbits_le32((void *)(PIO + 0x120), 0xfU << 28);	/* PG7: input */
	mdelay(50);

	/* TWI3 on PG10 (SCL) and PG11 (SDA) */
	clrsetbits_le32((void *)(PIO + 0x124), 0xff << 8, 0x33 << 8);
	ret = uclass_get_device_by_name(UCLASS_I2C, "i2c@2502c00", &bus);
	if (!ret)
		ret = i2c_get_chip(bus, 0x14, 2, &touch);
	if (!ret)
		ret = dm_i2c_read(touch, 0x8140, id, 3);
	note("touch: %d id '%s'\n", ret, id);

	return ret;
}

/* Returns 1 with a finger down, 0 without, -EAGAIN: nothing new, -EIO */
static int touch_read(int *x, int *y)
{
	u8 st, p[5];
	int ret;

	ret = dm_i2c_read(touch, TOUCH_STATUS, &st, 1);
	if (ret)
		return -EIO;
	if (!(st & 0x80))
		return -EAGAIN;
	if (st & 0x0f) {
		ret = dm_i2c_read(touch, TOUCH_POINT1, p, 5);
		*x = p[1] | p[2] << 8;
		*y = p[3] | p[4] << 8;
	}
	dm_i2c_write(touch, TOUCH_STATUS, (u8[]){ 0 }, 1);
	if (ret)
		return -EAGAIN;

	return st & 0x0f ? 1 : 0;
}

/* Keys of the keyboard that make a turn or a press */
enum { KEY_NONE, KEY_PREV, KEY_NEXT, KEY_SELECT, KEY_BACK };

static struct stdio_dev *keyboard;

/* Takes up to a second when nothing is connected; the MCU allows 15 */
static void keyboard_init(void)
{
	mcu_poll();
	usb_init();
	mcu_poll();
	keyboard = stdio_get_by_name("usbkbd");
	note("USB keyboard: %s\n", keyboard ? "yes" : "no");
}

static int keyboard_poll(bool restart)
{
	static struct cli_ch_state cch;
	static ulong last;
	int c = 0;

	if (restart)
		cli_ch_init(&cch);
	if (!keyboard || restart)
		return KEY_NONE;
	if (keyboard->tstc(keyboard)) {
		last = get_timer(0);
		c = cli_ch_process(&cch, keyboard->getc(keyboard));
	} else if (cch.esc_len && get_timer(last) > 50) {
		cli_ch_init(&cch);
		return KEY_BACK;
	}

	switch (c) {
	case CTL_CH('p'):
	case CTL_CH('b'):
		return KEY_PREV;
	case CTL_CH('n'):
	case CTL_CH('f'):
	case '\t':
		return KEY_NEXT;
	case '\r':
	case '\n':
	case ' ':
		return KEY_SELECT;
	default:
		return KEY_NONE;
	}
}

/* The next button that can be chosen, round the page */
static int next_button(const struct ui_page *page, int i, int step)
{
	do {
		i = (i + step + page->nbtn) % page->nbtn;
	} while (page->btn[i].disabled);

	return i;
}

/*
 * Show a page and return the button that was tapped. A tap has to start on
 * this page: what the controller saw while the page was drawn, or a finger
 * still down from the page before, does not count. The first key only shows
 * the ring, on @focus; the last button is what Esc does if @back is set.
 */
static int run_page(const struct ui_page *page, int focus, bool back)
{
	int down = -1, was = 0, x = 0, y = 0, errors = 0;
	ulong start = get_timer(0);
	bool ready = false, ring = false;

	keyboard_poll(true);
	ui_draw_page(page, -1);
	f133b_display_show(vdev);
	note("page '%s' drawn in %lu ms\n", page->title, get_timer(start));
	start = get_timer(0);

	for (;;) {
		int st, now, key;

		mcu_poll();
		mdelay(5);
		key = keyboard_poll(false);
		if (key == KEY_BACK && back)
			return page->nbtn - 1;
		if (key == KEY_SELECT && ring) {
			note("%lu key: button %d\n", get_timer(0), focus);
			ui_draw_button(&page->btn[focus], 1);
			f133b_display_show(vdev);
			return focus;
		}
		if (key != KEY_NONE && key != KEY_BACK) {
			if (ring) {
				ui_draw_focus(&page->btn[focus], 0);
				focus = next_button(page, focus,
						    key == KEY_PREV ? -1 : 1);
			}
			ring = true;
			ui_draw_focus(&page->btn[focus], 1);
			f133b_display_show(vdev);
		}
		if (!touch_ok)
			continue;
		st = touch_read(&x, &y);
		if (st != -EIO) {
			errors = 0;
		} else if (++errors == 50) {
			errors = 0;
			touch_init();
		}
		if (!ready) {
			if (st == 1)
				start = get_timer(0);
			ready = get_timer(start) > 400;
			continue;
		}
		if (st < 0)
			continue;
		now = st ? ui_hit(page, x, y) : -1;
		if (st && !was) {
			down = now;
			note("%lu tap %d,%d button %d\n", get_timer(0), x, y, down);
			if (down >= 0)
				ui_draw_button(&page->btn[down], 1);
			ui_draw_dot(x, y);
			f133b_display_show(vdev);
		} else if (st && down >= 0 && now != down) {
			/* moved off it: no tap */
			ui_draw_button(&page->btn[down], 0);
			f133b_display_show(vdev);
			down = -1;
		} else if (!st && down >= 0) {
			return down;
		} else if (!st && was) {
			ui_draw_page(page, -1);
			ring = false;
			f133b_display_show(vdev);
		}
		was = st;
	}
}

static void note_hex(const u8 *d, int n)
{
	char line[3 * 32 + 1];
	int i;

	for (i = 0; i < n && i < 32; i++)
		sprintf(line + 3 * i, "%02x ", d[i]);
	note("  %s\n", line);
}

static void touch_watch(const char *what, ulong ms)
{
	ulong start = get_timer(0);
	int polls = 0, errors = 0, ready = 0, shown = 0;
	u8 d[10];

	while (get_timer(start) < ms) {
		mcu_poll();
		polls++;
		if (dm_i2c_read(touch, TOUCH_STATUS, d, 10)) {
			errors++;
			continue;
		}
		if (d[0] & 0x80) {
			ready++;
			if (shown++ < 40)
				note_hex(d, 10);
			dm_i2c_write(touch, TOUCH_STATUS, (u8[]){ 0 }, 1);
		}
		mdelay(5);
	}
	note("%s: %d polls, %d errors, %d ready\n", what, polls, errors, ready);
}

static void touch_test(void)
{
	u8 buf[186] = "", first[186] = "";
	int i, j, bad_id = 0, err = 0, bad_sum = 0, diff = 0;
	ulong t;

	if (!touch) {
		note("no I2C bus\n");
		run_command("reset", 0);
	}
	note("PG cfg %08x %08x dat %08x drv %08x %08x pull %08x\n",
	     readl((void *)(PIO + 0x120)), readl((void *)(PIO + 0x124)),
	     readl((void *)(PIO + 0x130)), readl((void *)(PIO + 0x134)),
	     readl((void *)(PIO + 0x138)), readl((void *)(PIO + 0x144)));
	for (i = 0; i < 4; i++) {
		t = timer_get_us();
		j = dm_i2c_read(touch, 0x8140, buf, 3);
		t = timer_get_us() - t;
		note("one read: %d, %lu us\n", j, t);
		mcu_poll();
	}
	t = get_timer(0);
	for (i = 0; i < 500 && get_timer(t) < 1500; i++) {
		if (dm_i2c_read(touch, 0x8140, buf, 3))
			err++;
		else if (memcmp(buf, "927", 3))
			bad_id++;
	}
	note("id: %d reads, %d errors, %d wrong, %lu ms\n", i, err, bad_id,
	     get_timer(t));
	mcu_poll();
	err = 0;
	t = get_timer(0);
	for (i = 0; i < 20 && get_timer(t) < 1500; i++) {
		u8 sum = 0;

		if (dm_i2c_read(touch, 0x8047, buf, 186)) {
			err++;
			continue;
		}
		for (j = 0; j < 185; j++)
			sum += buf[j];
		bad_sum += sum != 0;
		if (!i)
			memcpy(first, buf, 186);
		diff += memcmp(first, buf, 186) != 0;
	}
	note("config: %d reads, %d errors, %d bad sums, %d differ, %lu ms\n", i,
	     err, bad_sum, diff, get_timer(t));
	mcu_poll();
	for (i = 0; i < 186; i += 31)
		note_hex(first + i, 31);
	touch_watch("no finger, display on", 4000);
	clrbits_le32((void *)(PIO + 0x130), BIT(15));
	touch_watch("no finger, backlight off", 2000);
	run_command("reset", 0);
}

static void restart(const char *what, bool fel)
{
	static const char *const fel_lines[] = {
		"The screen goes dark now. The unit is",
		"in USB flashing mode.",
		"",
		"Switch the power off and on for a",
		"normal start.",
		NULL
	};
	static const char *const lines[] = { "One moment.", NULL };
	struct ui_page page = { .title = what,
				.lines = fel ? fel_lines : lines };

	ui_draw_page(&page, -1);
	f133b_display_show(vdev);
	mcu_poll();
	/*
	 * The USB socket's own 5 V (PB3) off, well before a computer is
	 * connected that brings its own
	 */
	usb_stop();
	clrbits_le32((void *)(PIO + 0x40), BIT(3));
	clrsetbits_le32((void *)(PIO + 0x30), 0xf << 12, 1 << 12);
	mdelay(fel ? 4000 : 800);
	mcu_poll();
	mdelay(5);
	clrbits_le32((void *)(PIO + 0x130), BIT(15));	/* backlight off */
	run_command("reset", 0);
}

/* "Linux 7.4.0" from ".../vmlinuz-7.4.0" */
static void kernel_name(char *out, int size, const char *var, const char *none)
{
	const char *p = env_get(var);

	p = p ? strstr(p, "vmlinuz-") : NULL;
	if (p)
		snprintf(out, size, "Linux %s", p + 8);
	else
		strlcpy(out, none, size);
}

static int do_headunit_recovery(struct cmd_tbl *cmdtp, int flag, int argc,
				char *const argv[])
{
	static const char *const main_lines[] = {
		"The unit is in its boot menu.",
		"Nothing on the card is changed here.",
		"",
		"Switching the power off and on also",
		"starts the unit normally.",
		NULL
	};
	static const char *const fel_lines[] = {
		"For a computer with a flashing tool,",
		"on the unit's USB socket.",
		"",
		"!Unplug the phone and anything else",
		"!from the USB socket first. Connect",
		"!the computer when the screen is dark.",
		NULL
	};
	char cur[48], prev[48], footer[80];
	struct ui_button main_btn[] = {
		{ 608, 40, 944, 160, "Start normally", cur, 1 },
		{ 608, 220, 944, 160, "Start the previous version", prev },
		{ 608, 400, 944, 160, "USB flashing mode (FEL)",
		  "To write the unit from a computer" },
	};
	static const struct ui_button fel_btn[] = {
		{ 608, 40, 944, 160, "Start USB flashing mode",
		  "The unit restarts and the screen goes dark" },
		/* under the button that led here: a second tap is harmless */
		{ 608, 400, 944, 160, "Back", "To the boot menu", 1 },
	};
	struct ui_page main_page = { "Boot menu", main_lines, main_btn, 3,
				     footer };
	struct ui_page fel_page = { "USB flashing", fel_lines, fel_btn, 2,
				    footer };
	struct video_uc_plat *plat;
	bool trial, test;
	int ret, i;

	mcu_init();
	mcu_poll();
	setbits_le32((void *)RTC_BGR, BIT(16) | BIT(0));

	ret = uclass_first_device_err(UCLASS_VIDEO, &vdev);
	if (ret) {
		printf("no display: %d\n", ret);
		return CMD_RET_FAILURE;
	}
	plat = dev_get_uclass_plat(vdev);
	if (ui_init((u32 *)plat->base, __ttf_nimbus_sans_l_regular_begin))
		return CMD_RET_FAILURE;

	kernel_name(cur, sizeof(cur), "kernel_image", "");
	kernel_name(prev, sizeof(prev), "kernel_image2",
		    "There is none on this card");
	/* a new version on trial starts again only with the word for it */
	trial = !run_command("test -e mmc 0:1 /boot/lehu-try", 0);
	main_btn[1].disabled = !env_get("kernel_image2");
	snprintf(footer, sizeof(footer), "%.60s", version_string);

	writel(0xb0080000, (void *)RTC_PROGRESS);
	note("%s, RAM %lu MiB\n", version_string, (ulong)gd->ram_size >> 20);

	test = readl((void *)RTC_TEST) == RTC_TEST_MAGIC;
	writel(0, (void *)RTC_TEST);
	for (i = 0; i < 3; i++) {
		mcu_poll();
		ret = touch_init();
		if (!ret)
			break;
	}
	if (test)
		touch_test();

	touch_ok = !ret;

	keyboard_init();

	/* a menu that cannot be used must not keep the unit */
	if (!touch_ok && !keyboard) {
		static const char *const no_touch[] = {
			"The touch screen does not answer.", "",
			"The unit starts normally in 15 seconds.",
			NULL
		};

		writel(0xb0080001, (void *)RTC_PROGRESS);
		main_page.lines = no_touch;
		main_page.nbtn = 0;
		ui_draw_page(&main_page, -1);
		f133b_display_show(vdev);
		for (i = 0; i < 150; i++) {
			mcu_poll();
			mdelay(100);
		}
		if (trial)
			writel(NEXT_START_TRIAL, (void *)RTC_NEXT_START);
		restart("Restarting", false);
	}

	for (;;) {
		switch (run_page(&main_page, 0, false)) {
		case 0:
			if (trial)
				writel(NEXT_START_TRIAL,
				       (void *)RTC_NEXT_START);
			restart("Restarting", false);
			break;
		case 1:
			writel(NEXT_START_PREVIOUS, (void *)RTC_NEXT_START);
			restart("Restarting", false);
			break;
		case 2:
			if (run_page(&fel_page, 1, true) != 0)
				break;
			writel(FEL_REQUEST_MAGIC, (void *)RTC_FEL_REQUEST);
			restart("USB flashing", true);
			break;
		}
	}

	return 0;
}

U_BOOT_CMD(headunit_recovery, 1, 0, do_headunit_recovery,
	   "the F133-B head unit's recovery menu on its screen", "");
