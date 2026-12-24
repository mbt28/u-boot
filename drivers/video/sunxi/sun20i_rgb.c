// SPDX-License-Identifier: GPL-2.0+
/*
 * Parallel RGB panel on the Allwinner T113 / D1s: DE2 mixer 0 -> TCON-LCD0
 * -> 18 data lines on PD0-PD17, with clock, DE and syncs on PD18-PD21.
 *
 * The sequence follows Linux's sun4i-drm driver.
 */

#include <cpu_func.h>
#include <dm.h>
#include <fdtdec.h>
#include <video.h>
#include <asm/gpio.h>
#include <asm/io.h>
#include <dm/device-internal.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/sizes.h>

#define PIO_PD_CFG	0x02000090UL
#define CCU		0x02001000UL
#define DE		0x05000000UL
#define MIXER		0x05100000UL
#define TCON_TOP	0x05460000UL
#define TCON		0x05461000UL

#define MAX_FB_SIZE	(1024 * 600 * 4)

struct sun20i_rgb_priv {
	struct display_timing timing;
	struct gpio_desc enable, backlight;
};

static void wr(ulong addr, u32 val)
{
	writel(val, (void *)addr);
}

/* PLL_VIDEO0 (1x) runs at 6 MHz x n; returns the divider to the dot clock */
static int pll_init(u32 rate)
{
	u32 best = ~0, diff, n, div, best_n = 0, best_div = 0;
	int i;

	for (n = 42; n <= 99; n++) {
		div = DIV_ROUND_CLOSEST(n * 6000000, rate);
		if (div < 6 || div > 127)
			continue;
		diff = abs((int)(n * 6000000 / div) - (int)rate);
		if (diff < best) {
			best = diff;
			best_n = n;
			best_div = div;
		}
	}
	if (!best_div)
		return -EINVAL;

	wr(CCU + 0x40, 0xe8000000 | (best_n - 1) << 8);
	for (i = 0; i < 1000; i++) {
		if (readl((void *)(CCU + 0x40)) & BIT(28))
			return best_div;
		udelay(10);
	}

	return -ETIMEDOUT;
}

static void clocks_init(void)
{
	wr(CCU + 0x600, 0x81000003);		/* DE */
	setbits_le32((void *)(CCU + 0x60c), BIT(16) | BIT(0));
	setbits_le32((void *)(CCU + 0xabc), BIT(16) | BIT(0));	/* DPSS */
	wr(CCU + 0xb60, 0x80000000);		/* TCON-LCD0: PLL_VIDEO0 */
	setbits_le32((void *)(CCU + 0xb7c), BIT(16) | BIT(0));

	wr(TCON_TOP + 0x1c, 0x20);		/* mixer 0 -> TCON-LCD0 */

	wr(DE + 0x08, BIT(0));			/* mixer 0: reset, bus, clock */
	wr(DE + 0x04, BIT(0));
	wr(DE + 0x00, BIT(0));
	wr(DE + 0x0c, 0);
	wr(DE + 0x10, 0);
}

static void mixer_init(ulong fb, int w, int h)
{
	static const u32 unused[] = { 0xa0000, 0xa2000, 0xa4000, 0xa6000,
				      0xa8000, 0xaa000, 0xb0000 };
	const u32 size = (h - 1) << 16 | (w - 1);
	uint i;

	for (i = 0; i < 0x6000; i += 4)
		wr(MIXER + i, 0);
	for (i = 0; i < ARRAY_SIZE(unused); i++)
		wr(MIXER + unused[i], 0);

	wr(MIXER + 0x0000, 1);
	wr(MIXER + 0x000c, size);
	wr(MIXER + 0x1000, 0x101);		/* blender: pipe 0 only */
	wr(MIXER + 0x1004, 0xff000000);
	wr(MIXER + 0x1008, size);
	wr(MIXER + 0x1080, 1);			/* pipe 0 <- UI channel */
	wr(MIXER + 0x1088, 0xff000000);
	wr(MIXER + 0x108c, size);
	wr(MIXER + 0x1090, 0x03010301);
	wr(MIXER + 0x3000, 0xff000401);		/* XRGB8888 */
	wr(MIXER + 0x3004, size);
	wr(MIXER + 0x300c, w * 4);
	wr(MIXER + 0x3010, fb);
	wr(MIXER + 0x3088, size);
	wr(MIXER + 0x0008, 1);			/* take them */
}

static void tcon_init(const struct display_timing *t, int div)
{
	u32 hbp = t->hback_porch.typ + t->hsync_len.typ;
	u32 vbp = t->vback_porch.typ + t->vsync_len.typ;
	u32 htotal = t->hactive.typ + t->hfront_porch.typ + hbp;
	u32 vtotal = t->vactive.typ + t->vfront_porch.typ + vbp;
	u32 delay = min(vtotal - t->vactive.typ, 30U);
	u32 pol = 0;
	int i;

	wr(TCON + 0x00, 0);
	wr(TCON + 0x04, 0);
	wr(TCON + 0x40, 0);
	wr(TCON + 0x8c, 0xffffffff);
	wr(TCON + 0x44, 0xf0000000 | div);
	wr(TCON + 0x48, (t->hactive.typ - 1) << 16 | (t->vactive.typ - 1));
	wr(TCON + 0x4c, (htotal - 1) << 16 | (hbp - 1));
	wr(TCON + 0x50, (vtotal * 2) << 16 | (vbp - 1));
	wr(TCON + 0x54, (t->hsync_len.typ - 1) << 16 | (t->vsync_len.typ - 1));
	wr(TCON + 0x58, 0);
	wr(TCON + 0x60, 0);
	wr(TCON + 0x84, 0);

	if (t->flags & DISPLAY_FLAGS_HSYNC_HIGH)
		pol |= BIT(25);
	if (t->flags & DISPLAY_FLAGS_VSYNC_HIGH)
		pol |= BIT(24);
	if (t->flags & DISPLAY_FLAGS_DE_LOW)
		pol |= BIT(27);
	if (t->flags & DISPLAY_FLAGS_PIXDATA_NEGEDGE)
		pol |= BIT(26);
	wr(TCON + 0x88, pol);

	/* dither to 6 bits per colour */
	for (i = 0x14; i <= 0x28; i += 4)
		wr(TCON + i, 0x11111111);
	wr(TCON + 0x2c, 0x01010000);
	wr(TCON + 0x30, 0x15151111);
	wr(TCON + 0x34, 0x57575555);
	wr(TCON + 0x38, 0x7f7f7777);
	wr(TCON + 0x10, BIT(31));

	wr(TCON + 0x00, BIT(31));
	wr(TCON + 0x40, BIT(31) | delay << 4);
	wr(TCON + 0x8c, 0);
}

static int sun20i_rgb_probe(struct udevice *dev)
{
	struct video_uc_plat *plat = dev_get_uclass_plat(dev);
	struct video_priv *uc_priv = dev_get_uclass_priv(dev);
	struct sun20i_rgb_priv *priv = dev_get_priv(dev);
	struct display_timing *t = &priv->timing;
	int ret;

	ret = ofnode_decode_display_timing(dev_ofnode(dev), 0, t);
	if (ret)
		return ret;
	if (t->hactive.typ * t->vactive.typ * 4 > MAX_FB_SIZE)
		return -ENOSPC;
	gpio_request_by_name(dev, "enable-gpios", 0, &priv->enable,
			     GPIOD_IS_OUT);
	gpio_request_by_name(dev, "backlight-gpios", 0, &priv->backlight,
			     GPIOD_IS_OUT);

	uc_priv->xsize = t->hactive.typ;
	uc_priv->ysize = t->vactive.typ;
	uc_priv->bpix = VIDEO_BPP32;
	uc_priv->format = VIDEO_X8R8G8B8;
	memset((void *)plat->base, 0, plat->size);
	flush_dcache_range(plat->base, plat->base + plat->size);

	ret = pll_init(t->pixelclock.typ);
	if (ret < 0)
		return ret;
	clocks_init();
	mixer_init(plat->base, uc_priv->xsize, uc_priv->ysize);
	tcon_init(t, ret);

	wr(PIO_PD_CFG + 0, 0x22222222);		/* PD0-PD21: LCD0 */
	wr(PIO_PD_CFG + 4, 0x22222222);
	clrsetbits_le32((void *)(PIO_PD_CFG + 8), 0xffffff, 0x222222);

	if (dm_gpio_is_valid(&priv->enable))
		dm_gpio_set_value(&priv->enable, 1);
	mdelay(50);
	if (dm_gpio_is_valid(&priv->backlight))
		dm_gpio_set_value(&priv->backlight, 1);
	video_set_flush_dcache(dev, true);

	return 0;
}

/* The picture's memory goes to the kernel: stop reading it */
static int sun20i_rgb_remove(struct udevice *dev)
{
	struct sun20i_rgb_priv *priv = dev_get_priv(dev);

	if (dm_gpio_is_valid(&priv->backlight))
		dm_gpio_set_value(&priv->backlight, 0);
	wr(TCON + 0x8c, 0xffffffff);
	wr(TCON + 0x40, 0);
	wr(TCON + 0x00, 0);
	mdelay(20);
	wr(MIXER + 0x0000, 0);

	return 0;
}

static int sun20i_rgb_bind(struct udevice *dev)
{
	struct video_uc_plat *plat = dev_get_uclass_plat(dev);

	plat->size = MAX_FB_SIZE;

	return 0;
}

static const struct udevice_id sun20i_rgb_ids[] = {
	{ .compatible = "u-boot,sun20i-rgb-panel" },
	{ }
};

U_BOOT_DRIVER(sun20i_rgb) = {
	.name		= "sun20i_rgb",
	.id		= UCLASS_VIDEO,
	.of_match	= sun20i_rgb_ids,
	.bind		= sun20i_rgb_bind,
	.probe		= sun20i_rgb_probe,
	.remove		= sun20i_rgb_remove,
	.priv_auto	= sizeof(struct sun20i_rgb_priv),
	.flags		= DM_FLAG_PRE_RELOC | DM_FLAG_OS_PREPARE,
};
