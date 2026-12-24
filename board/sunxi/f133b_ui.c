// SPDX-License-Identifier: GPL-2.0+
/*
 * Drawing for the F133-B head unit's recovery menu, see f133b_ui.h
 */

#ifdef __UBOOT__
#include <malloc.h>
#include <linux/string.h>
#include <linux/types.h>
#endif
#include "f133b_ui.h"

/* What stb_truetype.h wants from a maths library */
static int tt_floor(double v)
{
	int i = (int)v;

	return i > v ? i - 1 : i;
}

static int tt_ceil(double v)
{
	return -tt_floor(-v);
}

static double tt_fabs(double v)
{
	return v < 0 ? -v : v;
}

static double tt_sqrt(double v)
{
	double r = v > 1 ? v : 1;
	int i;

	for (i = 0; i < 40; i++)
		r = (r + v / r) / 2;

	return r;
}

/* only used for distance fields, which are not used here */
static double tt_unused(double v, ...)
{
	return v;
}

#define STBTT_ifloor		tt_floor
#define STBTT_iceil		tt_ceil
#define STBTT_fabs		tt_fabs
#define STBTT_sqrt		tt_sqrt
#define STBTT_pow		tt_unused
#define STBTT_fmod		tt_unused
#define STBTT_cos		tt_unused
#define STBTT_acos		tt_unused
#define STBTT_malloc(size, u)	((void)(u), malloc(size))
#define STBTT_free(p, u)	((void)(u), free(p))
#define STBTT_assert(x)
#define STBTT_strlen(x)		strlen(x)
#define STBTT_memcpy		memcpy
#define STBTT_memset		memset
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../drivers/video/stb_truetype.h"
#pragma GCC diagnostic pop

static u32 *ui_fb;
static stbtt_fontinfo ui_font;

int ui_init(u32 *fb, const u8 *font)
{
	ui_fb = fb;

	return stbtt_InitFont(&ui_font, font, 0) ? 0 : -1;
}

static void blend(int x, int y, u32 col, uint a)
{
	u32 *p, d, r = 0;
	int s;

	if (x < 0 || y < 0 || x >= UI_W || y >= UI_H || !a)
		return;
	p = &ui_fb[y * UI_W + x];
	d = *p;
	for (s = 0; s < 24; s += 8)
		r |= ((((col >> s) & 0xff) * a +
		       ((d >> s) & 0xff) * (255 - a) + 127) / 255) << s;
	*p = r;
}

static void fill(int x, int y, int w, int h, u32 col)
{
	int i, j;

	for (j = y; j < y + h; j++)
		for (i = x; i < x + w; i++)
			ui_fb[j * UI_W + i] = col;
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

/* Text with its top left corner at x, y; returns the x after it */
static int text(int x, int y, int px, u32 col, const char *s)
{
	float scale = stbtt_ScaleForPixelHeight(&ui_font, px);
	int asc, desc, gap, adv, lsb, w, h, ox, oy, i, j;
	float fx = x;

	stbtt_GetFontVMetrics(&ui_font, &asc, &desc, &gap);
	y += tt_floor(asc * scale + 0.5);
	for (; *s; s++) {
		u8 *bm = stbtt_GetCodepointBitmapSubpixel(&ui_font, scale,
				scale, fx - tt_floor(fx), 0, (u8)*s,
				&w, &h, &ox, &oy);

		if (bm) {
			for (j = 0; j < h; j++)
				for (i = 0; i < w; i++)
					blend(tt_floor(fx) + ox + i, y + oy + j,
					      col, bm[j * w + i]);
			stbtt_FreeBitmap(bm, NULL);
		}
		stbtt_GetCodepointHMetrics(&ui_font, (u8)*s, &adv, &lsb);
		fx += adv * scale;
		if (s[1])
			fx += scale * stbtt_GetCodepointKernAdvance(&ui_font,
							(u8)s[0], (u8)s[1]);
	}

	return tt_ceil(fx);
}

void ui_draw_button(const struct ui_button *b, int pressed)
{
	u32 col = b->primary ? (pressed ? COL_ACCENT_P : COL_ACCENT) :
			       (pressed ? COL_PRESSED : COL_SURFACE);
	u32 title = b->disabled ? 0x566470 : COL_TEXT;
	u32 sub = b->primary ? 0xdceafc : b->disabled ? 0x566470 : COL_DIM;
	int ty = b->y + (b->h - (b->sub ? 40 + 6 + 26 : 40)) / 2;
	int i, cx = b->x + b->w - 44, cy = b->y + b->h / 2;

	round_box(b->x, b->y, b->w, b->h, 14, col);
	text(b->x + 36, ty, 40, title, b->title);
	if (b->sub)
		text(b->x + 36, ty + 46, 26, sub, b->sub);
	if (b->disabled)
		return;
	/* an arrow head */
	for (i = -12; i <= 12; i++) {
		int k = cx + 6 - (i < 0 ? -i : i);

		blend(k - 1, cy + i, sub, 110);
		blend(k, cy + i, sub, 255);
		blend(k + 1, cy + i, sub, 255);
		blend(k + 2, cy + i, sub, 110);
	}
}

/* The ring that a knob or keyboard moves, in the gap around the button */
void ui_draw_focus(const struct ui_button *b, int on)
{
	const int g = 8;

	round_box(b->x - g, b->y - g, b->w + 2 * g, b->h + 2 * g, 14 + g,
		  on ? COL_TEXT : COL_BG);
	if (on)
		round_box(b->x - 3, b->y - 3, b->w + 6, b->h + 6, 14 + 3,
			  COL_BG);
	ui_draw_button(b, 0);
}

void ui_draw_page(const struct ui_page *page, int pressed)
{
	const char *const *l;
	int i, y = 178;

	fill(0, 0, UI_W, UI_H, COL_BG);
	fill(0, 0, 560, UI_H, COL_BAR);
	fill(560, 0, 1, UI_H, COL_LINE);
	fill(64, 72, 56, 6, COL_ACCENT);
	text(64, 92, 58, COL_TEXT, page->title);
	for (l = page->lines; l && *l; l++) {
		if ((*l)[0] == '!')
			text(64, y, 27, COL_WARN, *l + 1);
		else
			text(64, y, 27, COL_DIM, *l);
		y += (*l)[0] ? 38 : 20;
	}
	if (page->footer)
		text(64, UI_H - 54, 20, 0x5f6d78, page->footer);
	for (i = 0; i < page->nbtn; i++)
		ui_draw_button(&page->btn[i], i == pressed);
}

/* Where the finger is */
void ui_draw_dot(int x, int y)
{
	const int r = 14;

	x = x < r ? r : x > UI_W - r ? UI_W - r : x;
	y = y < r ? r : y > UI_H - r ? UI_H - r : y;
	round_box(x - r, y - r, 2 * r, 2 * r, r, COL_TEXT);
}

int ui_hit(const struct ui_page *page, int x, int y)
{
	int i;

	for (i = 0; i < page->nbtn; i++) {
		const struct ui_button *b = &page->btn[i];

		if (!b->disabled && x >= b->x && x < b->x + b->w &&
		    y >= b->y && y < b->y + b->h)
			return i;
	}

	return -1;
}
