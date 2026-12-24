// SPDX-License-Identifier: GPL-2.0+
/*
 * Boot menu and settings form for a display with a Goodix touch screen, a
 * rotary knob or both
 *
 * The text menus (bootmenu, extlinux) and the configuration editor call this
 * first and carry on as usual if there is neither. Every page works with just
 * previous, next and select, so a keyboard does what the knob does: arrows or
 * Tab, Enter, and Esc to go back. Any other key asks for the text version.
 */

#define LOG_CATEGORY	LOGC_BOOT

#include <cli.h>
#include <command.h>
#include <console.h>
#include <dm.h>
#include <env.h>
#include <expo.h>
#include <iomux.h>
#include <i2c.h>
#include <malloc.h>
#include <stdio.h>
#include <stdio_dev.h>
#include <time.h>
#include <touch_ui.h>
#include <usb.h>
#include <video.h>
#include <vsprintf.h>
#include <asm/gpio.h>
#include <dt-bindings/input/linux-event-codes.h>
#include <linux/delay.h>
#include "scene_internal.h"

struct glyph {
	u16 pos;
	u8 w, h;
	s8 x, y;
	u8 adv;
};

#include "touch_font.h"

#define COL_BG		0x0d1115
#define COL_BAR		0x151b21
#define COL_SURFACE	0x1b232b
#define COL_PRESSED	0x3a4a59
#define COL_LINE	0x232c35
#define COL_TEXT	0xeef2f5
#define COL_DIM		0x8e9fac
#define COL_ACCENT	0x2f8bf0
#define COL_ACCENT_P	0x2570c4
#define COL_ON_ACCENT	0xdceafc

#define GOODIX_ID	0x8140
#define GOODIX_X_MAX	0x8146
#define GOODIX_STATUS	0x814e
#define GOODIX_POINT1	0x814f

/* a menu that somebody touched and left starts its default after this */
#define IDLE_S		60
#define MAX_BUTTONS	16

struct button {
	int x, y, w, h;
	const char *title;
	const char *value;	/* on the right; NULL: an arrow */
	bool primary;
	bool focus;		/* the knob is on it */
};

struct page {
	const char *title;
	const char *const *lines;	/* text under the title, NULL at the end */
	struct button btn[MAX_BUTTONS];
	int count;
	int back;			/* what Esc does; 0: the text version */
};

static struct {
	struct udevice *vid, *chip;
	struct gpio_desc rst, irq;
	struct gpio_desc knob[2], key[3];	/* key: press, previous, next */
	bool have_rst, have_irq, have_touch, have_knob, have_keys, on;
	bool knob_reverse;
	int knob_steps;			/* detents per period of the encoder */
	u32 *fb;
	int w, h, stride;
	int xmax, ymax;
	bool large;
} ui;

/* ---- Drawing ---- */

static void blend(int x, int y, u32 col, uint a)
{
	u32 *p, d, r = 0;
	int s;

	if (x < 0 || y < 0 || x >= ui.w || y >= ui.h || !a)
		return;
	p = &ui.fb[y * ui.stride + x];
	d = *p;
	for (s = 0; s < 24; s += 8)
		r |= ((((col >> s) & 0xff) * a +
		       ((d >> s) & 0xff) * (255 - a) + 127) / 255) << s;
	*p = r;
}

static void fill(int x, int y, int w, int h, u32 col)
{
	int i, j;

	for (j = max(y, 0); j < min(y + h, ui.h); j++)
		for (i = max(x, 0); i < min(x + w, ui.w); i++)
			ui.fb[j * ui.stride + i] = col;
}

/* A corner pixel's cover, 0..255, from 4 x 4 samples */
static uint corner_cover(int dx, int dy, int r)
{
	int i, j, n = 0;

	for (j = 0; j < 4; j++)
		for (i = 0; i < 4; i++) {
			int x = 8 * (r - dx) - 2 * i - 1;
			int y = 8 * (r - dy) - 2 * j - 1;

			n += x * x + y * y <= 64 * r * r;
		}

	return n * 255 / 16;
}

static void round_box(int x, int y, int w, int h, int r, u32 col)
{
	int i, j;

	fill(x + r, y, w - 2 * r, h, col);
	fill(x, y + r, r, h - 2 * r, col);
	fill(x + w - r, y + r, r, h - 2 * r, col);
	for (j = 0; j < r; j++)
		for (i = 0; i < r; i++) {
			uint a = corner_cover(i, j, r);

			blend(x + i, y + j, col, a);
			blend(x + w - 1 - i, y + j, col, a);
			blend(x + i, y + h - 1 - j, col, a);
			blend(x + w - 1 - i, y + h - 1 - j, col, a);
		}
}

static const struct glyph *get_glyph(bool large, char c)
{
	if (c < ' ' || c > '~')
		c = '?';

	return (large ? glyphs26 : glyphs17) + c - ' ';
}

static int text_width(bool large, const char *s)
{
	int w = 0;

	while (*s)
		w += get_glyph(large, *s++)->adv;

	return w;
}

/* Text with its top left corner at x, y, cut off at x = end */
static void text(int x, int y, int end, bool large, u32 col, const char *s)
{
	for (; *s; s++) {
		const struct glyph *g = get_glyph(large, *s);
		const u8 *bits = (large ? bits26 : bits17) + g->pos;
		int i;

		if (x + g->adv > end)
			return;
		for (i = 0; i < g->w * g->h; i++) {
			uint a = i & 1 ? bits[i / 2] & 0xf : bits[i / 2] >> 4;

			blend(x + g->x + i % g->w, y + g->y + i / g->w, col,
			      a * 17);
		}
		x += g->adv;
	}
}

/* Bring what was drawn to the display */
static void show(int x, int y, int w, int h)
{
	x = max(x, 0);
	y = max(y, 0);
	video_damage(ui.vid, x, y, min(w, ui.w - x), min(h, ui.h - y));
	video_sync(ui.vid, true);
}

static int text_height(bool large)
{
	return large ? 26 : 17;
}

static void draw_button(const struct button *b, bool pressed)
{
	u32 col = b->primary ? (pressed ? COL_ACCENT_P : COL_ACCENT) :
			       (pressed ? COL_PRESSED : COL_SURFACE);
	u32 dim = b->primary ? COL_ON_ACCENT : COL_DIM;
	bool large = ui.large && b->h >= 40;
	int pad = ui.large ? 20 : 12;
	int ty = b->y + (b->h - text_height(large)) / 2;
	int end = b->x + b->w - pad;
	int i;

	i = min(10, b->h / 4);
	if (b->focus) {
		round_box(b->x, b->y, b->w, b->h, i, COL_TEXT);
		round_box(b->x + 3, b->y + 3, b->w - 6, b->h - 6, i - 3, col);
	} else {
		round_box(b->x, b->y, b->w, b->h, i, col);
	}
	if (b->value) {
		end -= text_width(large, b->value);
		text(end, ty, b->x + b->w, large, COL_ACCENT, b->value);
	} else {
		end -= 12;
		for (i = -8; i <= 8; i++) {
			int k = end + 10 - abs(i), y = b->y + b->h / 2 + i;

			blend(k - 1, y, dim, 110);
			blend(k, y, dim, 255);
			blend(k + 1, y, dim, 255);
			blend(k + 2, y, dim, 110);
		}
	}
	text(b->x + pad, ty, end - 8, large, COL_TEXT, b->title);
}

static void show_button(const struct button *b, bool pressed)
{
	draw_button(b, pressed);
	show(b->x, b->y, b->w, b->h);
}

static int header_height(void)
{
	return ui.large ? 60 : 36;
}

/* The countdown, on the right of the heading; s < 0: none */
static void draw_countdown(int s)
{
	int w = ui.large ? 200 : 130, h = header_height();
	char buf[24];

	fill(ui.w - w, 0, w, h - 1, COL_BAR);
	if (s >= 0) {
		snprintf(buf, sizeof(buf), "Starts in %d s", s);
		text(ui.w - 20 - text_width(false, buf), (h - 17) / 2, ui.w,
		     false, COL_DIM, buf);
	}
}

static void draw_page(const struct page *pg)
{
	int h = header_height(), pad = ui.large ? 24 : 12, i;
	const char *const *l;

	fill(0, 0, ui.w, ui.h, COL_BG);
	fill(0, 0, ui.w, h, COL_BAR);
	fill(0, h - 1, ui.w, 1, COL_LINE);
	fill(pad, h - 4, ui.large ? 56 : 32, 3, COL_ACCENT);
	text(pad, (h - text_height(ui.large)) / 2, ui.w, ui.large, COL_TEXT,
	     pg->title);
	for (l = pg->lines, i = h + 14; l && *l; l++, i += 23)
		text(pad, i, ui.w, false, COL_DIM, *l);
	for (i = 0; i < pg->count; i++)
		draw_button(&pg->btn[i], false);
}

/* ---- Touch ---- */

static int touch_reset(void)
{
	struct dm_i2c_chip *plat = dev_get_parent_plat(ui.chip);
	u8 id[4], res[4];
	int ret;

	/* the level of the interrupt line selects the address */
	if (ui.have_rst) {
		dm_gpio_set_dir_flags(&ui.rst, GPIOD_IS_OUT);
		dm_gpio_set_value(&ui.rst, 0);
		mdelay(20);
		if (ui.have_irq) {
			dm_gpio_set_dir_flags(&ui.irq, GPIOD_IS_OUT);
			dm_gpio_set_value(&ui.irq, plat->chip_addr == 0x14);
		}
		udelay(200);
		dm_gpio_set_value(&ui.rst, 1);
		mdelay(10);
		if (ui.have_irq) {
			dm_gpio_set_value(&ui.irq, 0);
			mdelay(50);
			dm_gpio_set_dir_flags(&ui.irq, GPIOD_IS_IN);
		}
		mdelay(50);
	}

	ret = dm_i2c_read(ui.chip, GOODIX_ID, id, sizeof(id));
	if (!ret)
		ret = dm_i2c_read(ui.chip, GOODIX_X_MAX, res, sizeof(res));
	if (ret)
		return -EIO;
	ui.xmax = res[0] | res[1] << 8;
	ui.ymax = res[2] | res[3] << 8;
	log_debug("touch screen '%.4s', %d x %d\n", id, ui.xmax, ui.ymax);
	if (!ui.xmax || !ui.ymax) {
		ui.xmax = ui.w;
		ui.ymax = ui.h;
	}

	return 0;
}

/* Returns 1 with a finger down, 0 without, -EAGAIN: nothing new, -EIO */
static int touch_read(int *x, int *y)
{
	u8 st, p[5];
	int ret;

	if (dm_i2c_read(ui.chip, GOODIX_STATUS, &st, 1))
		return -EIO;
	if (!(st & 0x80))
		return -EAGAIN;
	ret = 0;
	if (st & 0x0f) {
		ret = dm_i2c_read(ui.chip, GOODIX_POINT1, p, sizeof(p));
		*x = (p[1] | p[2] << 8) * ui.w / ui.xmax;
		*y = (p[3] | p[4] << 8) * ui.h / ui.ymax;
	}
	st &= 0x0f;
	p[0] = 0;
	dm_i2c_write(ui.chip, GOODIX_STATUS, p, 1);
	if (ret)
		return -EAGAIN;

	return st ? 1 : 0;
}

static int touch_start(void)
{
	static const char *const ids[] = { "goodix,gt911", "goodix,gt927",
					   "goodix,gt928", "goodix,gt9271" };
	struct udevice *bus;
	ofnode node;
	uint i;
	int ret;

	for (i = 0; i < ARRAY_SIZE(ids); i++) {
		node = ofnode_by_compatible(ofnode_null(), ids[i]);
		if (ofnode_valid(node))
			break;
	}
	if (!ofnode_valid(node) || !ofnode_is_enabled(node))
		return -ENODEV;

	ret = uclass_get_device_by_ofnode(UCLASS_I2C, ofnode_get_parent(node),
					  &bus);
	if (!ret)
		ret = i2c_get_chip(bus, ofnode_read_u32_default(node, "reg", 0),
				   2, &ui.chip);
	if (ret)
		return ret;
	ui.have_rst = !gpio_request_by_name_nodev(node, "reset-gpios", 0,
						  &ui.rst, 0);
	ui.have_irq = !gpio_request_by_name_nodev(node, "irq-gpios", 0,
						  &ui.irq, 0);

	return touch_reset();
}

/* ---- Rotary knob and keys, as Linux's device tree describes them ---- */

enum { KEY_CLICK, KEY_BACKW, KEY_FWD };

static int key_role(u32 code)
{
	switch (code) {
	case KEY_ENTER:
	case KEY_OK:
	case KEY_SELECT:
		return KEY_CLICK;
	case KEY_UP:
	case KEY_LEFT:
		return KEY_BACKW;
	case KEY_DOWN:
	case KEY_RIGHT:
		return KEY_FWD;
	default:
		return -1;
	}
}

static void knob_start(void)
{
	ofnode node, sub;
	int role;

	node = ofnode_by_compatible(ofnode_null(), "rotary-encoder");
	if (ofnode_valid(node) && ofnode_is_enabled(node) &&
	    gpio_request_list_by_name_nodev(node, "gpios", ui.knob, 2,
					    GPIOD_IS_IN) == 2) {
		ui.have_knob = true;
		ui.knob_steps = ofnode_read_u32_default(node,
				"rotary-encoder,steps-per-period", 1);
		/* a wheel counts up when it is turned back */
		ui.knob_reverse = ofnode_read_u32_default(node, "linux,axis",
						REL_X) == REL_WHEEL;
	}

	ofnode_for_each_compatible_node(node, "gpio-keys") {
		if (!ofnode_is_enabled(node))
			continue;
		ofnode_for_each_subnode(sub, node) {
			role = key_role(ofnode_read_u32_default(sub,
							"linux,code", 0));
			if (role >= 0 && !dm_gpio_is_valid(&ui.key[role]) &&
			    !gpio_request_by_name_nodev(sub, "gpios", 0,
							&ui.key[role],
							GPIOD_IS_IN))
				ui.have_keys = true;
		}
	}
}

static int knob_state(void)
{
	int a = dm_gpio_get_value(&ui.knob[0]) > 0;
	int b = dm_gpio_get_value(&ui.knob[1]) > 0;

	return a << 1 | (a ^ b);
}

/*
 * One look at the encoder: 1 for a detent forward, -1 back, else 0. The
 * directions are those of Linux's rotary_encoder driver.
 */
static int knob_poll(void)
{
	static int last = -1, moved;
	int state = knob_state(), period = 4 / clamp(ui.knob_steps, 1, 4);
	int turn;

	if (last < 0)
		last = state;
	switch ((state - last) & 3) {
	case 1:
		moved++;
		break;
	case 3:
		moved--;
		break;
	case 2:		/* missed one */
		moved += moved < 0 ? -2 : moved ? 2 : 0;
		break;
	}
	last = state;
	if (state % period || !moved)
		return 0;
	turn = abs(moved) < period - period / 4 ? 0 : moved > 0 ? 1 : -1;
	moved = 0;
	if (period > 1)
		turn = -turn;

	return ui.knob_reverse ? -turn : turn;
}

/* A key's press, once: it has to be up for 20 ms in between */
static bool key_poll(int role, bool restart)
{
	static ulong up_since[3];
	static bool armed[3];

	if (!dm_gpio_is_valid(&ui.key[role]))
		return false;
	if (restart || dm_gpio_get_value(&ui.key[role]) > 0) {
		bool press = armed[role] && !restart;

		armed[role] = false;
		up_since[role] = 0;
		return press;
	}
	if (!up_since[role])
		up_since[role] = get_timer(0) | 1;
	else if (get_timer(up_since[role]) >= 20)
		armed[role] = true;

	return false;
}

/* ---- Keyboard: the console, which includes a USB keyboard ---- */

enum { NAV_NONE, NAV_BACK, NAV_TEXT };

static struct cli_ch_state keys;

/*
 * Turns arrows into *turn and Enter into *press, as the knob does. A new
 * page starts with @restart.
 */
static int console_poll(int *turn, bool *press, bool restart)
{
	static ulong last;
	int c;

	if (restart) {
		cli_ch_init(&keys);
		return NAV_NONE;
	}
	if (tstc()) {
		last = get_timer(0);
		c = cli_ch_process(&keys, getchar());
	} else if (keys.esc_len && get_timer(last) > 50) {
		/* it was the Esc key, not the start of an arrow's code */
		cli_ch_init(&keys);
		return NAV_BACK;
	} else {
		c = 0;
	}

	switch (c) {
	case 0:
		return NAV_NONE;
	case CTL_CH('p'):	/* up */
	case CTL_CH('b'):	/* left */
	case '-':
		(*turn)--;
		return NAV_NONE;
	case CTL_CH('n'):	/* down */
	case CTL_CH('f'):	/* right */
	case '\t':
	case '+':
		(*turn)++;
		return NAV_NONE;
	case '\r':
	case '\n':
	case ' ':
		*press = true;
		return NAV_NONE;
	default:
		return NAV_TEXT;
	}
}

/*
 * The messages of what runs behind a page go to the serial console only, not
 * across the page
 */
static void console_on_display(bool on)
{
	const char *out = env_get("stdout");

	if (!IS_ENABLED(CONFIG_CONSOLE_MUX) || !out ||
	    !strstr(out, "vidconsole"))
		return;
	iomux_doenv(stdout, on ? out : "serial");
}

/* Look for a USB keyboard, once, while the first page is up */
static void keyboard_start(void)
{
	static bool done;

	if (!IS_ENABLED(CONFIG_USB_KEYBOARD) || done)
		return;
	done = true;
	usb_init();
}

/* The serial console alone does not count: nobody may be at the display */
static bool have_control(void)
{
	if (ui.have_touch || ui.have_knob || ui.have_keys)
		return true;
	keyboard_start();

	return IS_ENABLED(CONFIG_USB_KEYBOARD) && stdio_get_by_name("usbkbd");
}

/* Wait for 5 ms with an eye on the knob; returns the detents turned */
static int controls_wait(bool *press)
{
	int i, turn = 0;

	for (i = 0; i < 20; i++) {
		if (ui.have_knob)
			turn += knob_poll();
		udelay(250);
	}
	*press = key_poll(KEY_CLICK, false);
	turn -= key_poll(KEY_BACKW, false);
	turn += key_poll(KEY_FWD, false);

	return turn;
}

static int ui_start(void)
{
	struct video_priv *priv;
	int ret;

	if (ui.on) {
		if (ui.have_touch && touch_reset())
			ui.have_touch = false;
		return have_control() ? 0 : -ENODEV;
	}

	/* without any of them the display stays as it is */
	ui.have_touch = !touch_start();
	if (!ui.have_knob && !ui.have_keys)
		knob_start();
	if (!have_control())
		return -ENODEV;
	ret = uclass_first_device_err(UCLASS_VIDEO, &ui.vid);
	if (ret) {
		log_debug("no display: %d\n", ret);
		return -ENODEV;
	}
	priv = dev_get_uclass_priv(ui.vid);
	if (priv->bpix != VIDEO_BPP32 || priv->xsize < 480 || priv->ysize < 272)
		return -ENODEV;
	ui.fb = priv->fb;
	ui.w = priv->xsize;
	ui.h = priv->ysize;
	ui.stride = priv->line_length / 4;
	ui.large = ui.w >= 640 && ui.h >= 400;
	if (!ui.xmax || !ui.ymax) {
		ui.xmax = ui.w;
		ui.ymax = ui.h;
	}
	ui.on = true;

	return 0;
}

static int hit(const struct page *pg, int x, int y)
{
	int i;

	for (i = 0; i < pg->count; i++) {
		const struct button *b = &pg->btn[i];

		if (x >= b->x && x < b->x + b->w && y >= b->y &&
		    y < b->y + b->h)
			return i;
	}

	return -1;
}

/*
 * Show a page and return the button that was tapped. A tap has to start on
 * this page and end on the button it started on: a finger still down from the
 * page before does not count. The knob moves a ring over the buttons and
 * round; its first detent or press only shows the ring, on @focus. With
 * @def >= 0 that button is returned after @delay seconds without a touch.
 */
static int run_page(struct page *pg, int def, int delay, int focus)
{
	int down = -1, was = 0, x = 0, y = 0, errors = 0, resets = 0;
	int left, shown = -1;
	bool ready = false, press;
	ulong start, idle;
	int turn, i, nav;

	console_poll(NULL, NULL, true);
	for (i = 0; i < ARRAY_SIZE(ui.key); i++)
		key_poll(i, true);
	draw_page(pg);
	show(0, 0, ui.w, ui.h);
	start = get_timer(0);
	idle = start;
	keyboard_start();

	for (;;) {
		int st, now;

		if (def >= 0) {
			/* only the menu itself starts something */
			left = delay - (int)(get_timer(idle) / 1000);
			if (left <= 0 && down < 0)
				return def;
			if (!pg->lines && left != shown) {
				shown = left;
				draw_countdown(max(left, 0));
				show(0, 0, ui.w, header_height());
			}
		}
		turn = controls_wait(&press);
		nav = console_poll(&turn, &press, false);
		if (nav == NAV_BACK && pg->back)
			return pg->back;
		if (nav != NAV_NONE)
			return -EINTR;
		if (turn || press) {
			idle = get_timer(0);
			delay = max(delay, IDLE_S);
			if (!pg->btn[focus].focus) {
				turn = 0;
			} else if (press) {
				show_button(&pg->btn[focus], true);
				return focus;
			}
			pg->btn[focus].focus = false;
			show_button(&pg->btn[focus], false);
			focus = (focus + turn % pg->count + pg->count) %
				pg->count;
			pg->btn[focus].focus = true;
			show_button(&pg->btn[focus], false);
		}
		if (!ui.have_touch)
			continue;
		st = touch_read(&x, &y);
		if (st != -EIO) {
			errors = 0;
		} else if (++errors == 50) {
			errors = 0;
			if (touch_reset() && ++resets == 3) {
				ui.have_touch = false;
				if (!have_control())
					return -EIO;
			}
		}
		if (st == 1) {
			idle = get_timer(0);
			delay = max(delay, IDLE_S);
		}
		if (!ready) {
			if (st == 1)
				start = get_timer(0);
			ready = get_timer(start) > 200;
			continue;
		}
		if (st < 0)
			continue;
		now = st ? hit(pg, x, y) : -1;
		if (st && !was) {
			down = now;
			log_debug("tap %d,%d button %d\n", x, y, down);
			if (down >= 0)
				show_button(&pg->btn[down], true);
		} else if (st && down >= 0 && now != down) {
			/* moved off it: no tap */
			show_button(&pg->btn[down], false);
			down = -1;
		} else if (!st && down >= 0) {
			return down;
		}
		was = st;
	}
}

/* ---- Pages ---- */

/* Full-width buttons below @top, as tall as fits */
static void lay_out(struct page *pg, int top)
{
	int gap = ui.large ? 10 : 6, pad = ui.large ? 24 : 12;
	int h = (ui.h - top - gap) / pg->count - gap;
	int i;

	h = min(h, ui.large ? 76 : 54);
	for (i = 0; i < pg->count; i++) {
		struct button *b = &pg->btn[i];

		b->x = pad;
		b->y = top + gap + i * (h + gap);
		b->w = ui.w - 2 * pad;
		b->h = h;
	}
}

static void leave(const char *title)
{
	struct page pg = { .title = title };

	draw_page(&pg);
	show(0, 0, ui.w, ui.h);
}

/*
 * The board's extra entry for the end of the menu: touch_extra holds
 * "title=command", touch_extra_text a line about it
 */
static int run_extra(const char *title, const char *cmd)
{
	const char *text = env_get("touch_extra_text");
	const char *const lines[] = { text ? text : "", NULL };
	struct page pg = { .title = title, .lines = lines, .count = 2,
			   .back = 1 };
	int ret;

	pg.btn[0].title = "Start";
	pg.btn[1].title = "Back";
	pg.btn[1].primary = true;
	lay_out(&pg, header_height() + 40);
	ret = run_page(&pg, 1, IDLE_S, 1);
	if (ret)
		return ret;
	leave(title);
	run_command(cmd, 0);

	return 0;
}

int touch_ui_menu(const char *title, const char *const items[], int count,
		  int def, int delay)
{
	const char *extra = env_get("touch_extra");
	char name[48];
	int ret, i;

	if (!delay || count < 1 || count > MAX_BUTTONS - 1)
		return -ENODEV;
	if (def < 0 || def >= count)
		def = 0;
	ret = ui_start();
	if (ret)
		return ret;
	if (delay < 0)
		delay = IDLE_S;
	if (extra && !strchr(extra, '='))
		extra = NULL;
	console_on_display(false);
	puts("Boot menu on the display: arrows and Enter, or T for the text menu\n");

	for (;;) {
		struct page pg = { .title = title, .count = count };

		for (i = 0; i < count; i++) {
			pg.btn[i].title = items[i];
			pg.btn[i].primary = i == def;
		}
		if (extra) {
			strlcpy(name, extra, min(sizeof(name), (size_t)
				(strchr(extra, '=') - extra + 1)));
			pg.btn[pg.count++].title = name;
		}
		lay_out(&pg, header_height());
		ret = run_page(&pg, def, delay, def);
		if (ret < 0)
			break;
		if (ret < count) {
			leave(items[ret]);
			console_on_display(true);
			return ret;
		}
		ret = run_extra(name, strchr(extra, '=') + 1);
		if (ret < 0)
			break;
		delay = IDLE_S;
	}
	video_clear(ui.vid);
	console_on_display(true);

	return ret;
}

#if CONFIG_IS_ENABLED(CEDIT)
static const char *txt_str(struct scene *scn, uint id)
{
	struct scene_obj_txt *txt = scene_obj_find(scn, id, SCENEOBJT_NONE);
	const char *str = txt ? expo_get_str(scn->expo, txt->gen.str_id) : NULL;

	return str ? str : "";
}

static struct scene_menitem *menu_item(struct scene_obj_menu *menu)
{
	struct scene_menitem *item;

	list_for_each_entry(item, &menu->item_head, sibling)
		if (item->id == menu->cur_item_id)
			return item;

	return list_first_entry(&menu->item_head, struct scene_menitem,
				sibling);
}

int touch_ui_form(struct expo *exp, struct scene *scn)
{
	struct scene_obj_menu *menu[MAX_BUTTONS];
	int n = 0, ret, i, gap, focus = -1;
	struct scene_obj *obj;
	uint id;

	list_for_each_entry(obj, &scn->obj_head, sibling) {
		struct scene_obj_menu *m = (struct scene_obj_menu *)obj;

		if (obj->type == SCENEOBJT_TEXTLINE)
			return -ENODEV;
		if (obj->type != SCENEOBJT_MENU || obj->id == EXPOID_SAVE ||
		    obj->id == EXPOID_DISCARD || list_empty(&m->item_head))
			continue;
		if (n == MAX_BUTTONS - 2)
			return -ENODEV;
		menu[n++] = m;
	}
	if (!n)
		return -ENODEV;
	ret = ui_start();
	if (ret)
		return ret;
	console_on_display(false);
	puts("Settings on the display: arrows and Enter, or T for the text form\n");

	for (;;) {
		struct page pg = { .title = txt_str(scn, scn->title_id),
				   .count = n + 1, .back = n + 1 };

		for (i = 0; i < n; i++) {
			pg.btn[i].title = txt_str(scn, menu[i]->title_id);
			pg.btn[i].value = txt_str(scn,
						  menu_item(menu[i])->label_id);
		}
		/* the last row holds two buttons */
		lay_out(&pg, header_height());
		gap = pg.btn[0].x / 2;
		pg.btn[n + 1] = pg.btn[n];
		pg.btn[n].title = "Save";
		pg.btn[n].primary = true;
		pg.btn[n].w = (pg.btn[n].w - gap) / 2;
		pg.btn[n + 1].title = "Leave without saving";
		pg.btn[n + 1].w = pg.btn[n].w;
		pg.btn[n + 1].x += pg.btn[n].w + gap;
		pg.count++;

		/* a knob stays on the row that it just changed */
		pg.btn[max(focus, 0)].focus = focus >= 0;
		ret = run_page(&pg, -1, 0, max(focus, 0));
		if (ret < 0) {
			video_clear(ui.vid);
			console_on_display(true);
			return ret;
		}
		/* write_env stores what is current, also where nothing changed */
		for (i = 0; i < n; i++) {
			id = menu_item(menu[i])->id;
			menu[i]->cur_item_id = id;
		}
		if (ret >= n) {
			console_on_display(true);
			return ret == n ? 0 : -EACCES;
		}

		/* a tap goes to the next choice, and round */
		if (list_is_last(&menu_item(menu[ret])->sibling,
				 &menu[ret]->item_head))
			id = list_first_entry(&menu[ret]->item_head,
					      struct scene_menitem,
					      sibling)->id;
		else
			id = list_next_entry(menu_item(menu[ret]),
					     sibling)->id;
		menu[ret]->cur_item_id = id;
		focus = pg.btn[ret].focus ? ret : -1;
	}
}
#endif
