/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Drawing for the F133-B head unit's recovery menu: filled round boxes and
 * TrueType text on a 32-bit frame buffer. No U-Boot calls besides malloc,
 * so it also builds on a PC, to look at the screens.
 */
#ifndef __F133B_UI_H
#define __F133B_UI_H

enum { UI_W = 1600, UI_H = 600 };

/* LEHU's colours */
#define COL_BG		0x0d1115
#define COL_BAR		0x151b21
#define COL_SURFACE	0x1b232b
#define COL_PRESSED	0x26303a
#define COL_LINE	0x232c35
#define COL_TEXT	0xeef2f5
#define COL_DIM		0x8e9fac
#define COL_ACCENT	0x2f8bf0
#define COL_ACCENT_P	0x2570c4
#define COL_WARN	0xffb300

struct ui_button {
	int x, y, w, h;
	const char *title;
	const char *sub;
	int primary;
	int disabled;
};

struct ui_page {
	const char *title;
	const char *const *lines;	/* left column, NULL at the end */
	const struct ui_button *btn;
	int nbtn;
	const char *footer;
};

struct udevice;

void f133b_display_show(struct udevice *dev);
int ui_init(u32 *fb, const u8 *font);
void ui_draw_page(const struct ui_page *page, int pressed);
void ui_draw_button(const struct ui_button *b, int pressed);
void ui_draw_focus(const struct ui_button *b, int on);
void ui_draw_dot(int x, int y);
int ui_hit(const struct ui_page *page, int x, int y);

#endif
