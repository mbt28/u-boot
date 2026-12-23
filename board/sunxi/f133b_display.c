// SPDX-License-Identifier: GPL-2.0+
/*
 * Display of the F133-B head unit: DE2 mixer 0 -> TCON-LCD0 -> MIPI DSI,
 * 4 lanes -> 600x1600 panel. The panel stands on its side in the unit, so
 * U-Boot draws 1600x600 and f133b_display_show() turns that into the frame
 * buffer the mixer reads.
 *
 * The sequence follows Linux's sun4i-drm and sun6i-mipi-dphy drivers. The
 * values are for this one mode (71.069 MHz, 724 x 1636, RGB888, sync
 * pulses, continuous clock) and were compared with the registers Linux
 * leaves behind.
 */

#include <cpu_func.h>
#include <dm.h>
#include <video.h>
#include <asm/io.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/errno.h>

#include "f133b_ui.h"
#include "f133b_panel_init.h"

#define PANEL_W		600
#define PANEL_H		1600
#define FB_SIZE		(PANEL_W * PANEL_H * 4)

#define PIO		0x02000000UL
#define PWM		0x02000c00UL
#define CCU		0x02001000UL
#define DE		0x05000000UL
#define MIXER		0x05100000UL
#define DSI		0x05450000UL
#define DPHY		0x05451000UL
#define TCON_TOP	0x05460000UL
#define TCON		0x05461000UL

#define DSI_BASIC_CTL0	0x010
#define DSI_INST_FUNC0	0x020
#define DSI_JUMP_SEL	0x048
#define DSI_CMD_CTL	0x200
#define DSI_CMD_TX	0x300

struct reg_val {
	u16 reg;
	u32 val;
};

static void wr(ulong addr, u32 val)
{
	writel(val, (void *)addr);
}

static void wr_table(ulong base, const struct reg_val *t, int n)
{
	for (; n--; t++)
		wr(base + t->reg, t->val);
}

static void clocks_init(void)
{
	int i;

	/* PLL_VIDEO0: the pixel clock's PLL; bit 28 = locked */
	wr(CCU + 0x40, 0xe8004600);
	for (i = 0; i < 1000 && !(readl((void *)(CCU + 0x40)) & BIT(28)); i++)
		udelay(10);

	wr(CCU + 0x600, 0x81000003);		/* DE */
	setbits_le32((void *)(CCU + 0x60c), BIT(16) | BIT(0));
	setbits_le32((void *)(CCU + 0xabc), BIT(16) | BIT(0));	/* DPSS */
	wr(CCU + 0xb60, 0x80000000);		/* TCON-LCD0 */
	setbits_le32((void *)(CCU + 0xb7c), BIT(16) | BIT(0));
	wr(CCU + 0xb24, 0x81000003);		/* DSI / D-PHY, 150 MHz */
	setbits_le32((void *)(CCU + 0xb4c), BIT(16) | BIT(0));

	wr(TCON_TOP + 0x1c, 0x20);		/* mixer 0 -> TCON-LCD0 */
	wr(TCON_TOP + 0x20, BIT(16));		/* DSI clock gate */

	wr(DE + 0x08, BIT(0));			/* mixer 0: reset, bus, clock */
	wr(DE + 0x04, BIT(0));
	wr(DE + 0x00, BIT(0));
	wr(DE + 0x0c, 0);
	wr(DE + 0x10, 0);
}

static void mixer_init(ulong fb)
{
	static const u32 unused[] = { 0xa0000, 0xa2000, 0xa4000, 0xa6000,
				      0xa8000, 0xaa000, 0xb0000 };
	const u32 size = (PANEL_H - 1) << 16 | (PANEL_W - 1);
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
	wr(MIXER + 0x300c, PANEL_W * 4);
	wr(MIXER + 0x3010, fb);
	wr(MIXER + 0x3088, size);
	wr(MIXER + 0x0008, 1);			/* take them */
}

static void tcon_init(void)
{
	static const struct reg_val regs[] = {
		{ 0x000, 0 }, { 0x004, 0 }, { 0x008, 0 },
		{ 0x08c, 0xffffffff },
		{ 0x044, 0x80000004 },		/* dot clock: PLL / 4 */
		{ 0x048, (PANEL_W - 1) << 16 | (PANEL_H - 1) },
		{ 0x010, 0 },
		{ 0x040, 0x01000000 },		/* 8080 interface */
		{ 0x0f8, BIT(3) },
		{ 0x060, 0x10010005 },		/* ... to the DSI block */
		{ 0x160, 0x01bd0257 },
		{ 0x164, PANEL_H - 1 },
		{ 0x168, 0x128c000a },
		{ 0x1f0, 0x0bb80003 },
		{ 0x08c, 0xe0000000 },
		{ 0x000, 0x80000000 },
		{ 0x040, 0x81000000 },
	};

	wr_table(TCON, regs, ARRAY_SIZE(regs));
}

static void dphy_init(void)
{
	static const struct reg_val regs[] = {
		{ 0x04, 0x10000000 }, { 0x10, 0x0a06000e },
		{ 0x14, 0x0a033207 }, { 0x18, 0x0000001e },
		{ 0x1c, 0x00000000 }, { 0x20, 0x00000303 },
		{ 0x5c, 0x044635ee }, { 0x54, 0x00000010 },
		{ 0x54, 0x00000012 }, { 0x58, 0x03040000 },
		{ 0x4c, 0x00000044 }, { 0x110, 0x00000001 },
		{ 0x104, 0x00f78e82 }, { 0x10c, 0x00000000 },
		{ 0x5c, 0x844635ee }, { 0x110, 0x0000000b },
		{ 0x118, 0x00000014 },
	};

	wr_table(DPHY, regs, ARRAY_SIZE(regs));
	udelay(1);
	wr(DPHY + 0x58, 0xfb040000);
	udelay(1);
	wr(DPHY + 0x58, 0xff040000);
	udelay(1);
	setbits_le32((void *)(DPHY + 0x50), BIT(31));
	wr(DPHY + 0x54, 0x0f000012);
	wr(DPHY + 0x00, 0x31);
}

static void dsi_init(void)
{
	static const struct reg_val regs[] = {
		{ 0x000, 0x00000001 }, { 0x010, 0x00030000 },
		{ 0x060, 0x0000000a }, { 0x078, 0x00000000 },
		{ 0x020, 0x0000001f }, { 0x024, 0x10000001 },
		{ 0x028, 0x20000010 }, { 0x02c, 0x2000000f },
		{ 0x030, 0x30100001 }, { 0x034, 0x40000010 },
		{ 0x038, 0x0000000f }, { 0x03c, 0x5000001f },
		{ 0x04c, 0x00560001 }, { 0x2f8, 0x000000ff },
		{ 0x014, 0x00006557 }, { 0x07c, 0x1000001c },
		{ 0x040, 0x30000002 }, { 0x044, 0x00310031 },
		{ 0x054, 0x00310031 }, { 0x090, 0x1c07083e },
		{ 0x098, 0x0000ffff }, { 0x09c, 0xffffffff },
		{ 0x080, 0x00010008 }, { 0x00c, 0x00000000 },
		{ 0x0b0, 0x12000021 }, { 0x0b4, 0x01000031 },
		{ 0x0b8, 0x07000001 }, { 0x0bc, 0x14000011 },
		{ 0x018, 0x00100004 }, { 0x01c, 0x06640640 },
		{ 0x0c0, 0x00000e19 }, { 0x0c4, 0x56950000 },
		{ 0x0c8, 0x3a00a819 }, { 0x0cc, 0xff600000 },
		{ 0x0d0, 0x0a009e19 }, { 0x0d4, 0xb1300000 },
		{ 0x0e0, 0x17085a19 }, { 0x0e4, 0x49150000 },
		{ 0x0e8, 0x1a000019 }, { 0x0ec, 0xffff0000 },
	};

	wr_table(DSI, regs, ARRAY_SIZE(regs));
}

static void dsi_start(u32 jump)
{
	wr(DSI + DSI_JUMP_SEL, jump);
	clrbits_le32((void *)(DSI + DSI_BASIC_CTL0), BIT(0));
	setbits_le32((void *)(DSI + DSI_BASIC_CTL0), BIT(0));
}

static u32 dsi_ecc(u32 data)
{
	static const u32 field[] = { 0xf12cb7, 0xf2555b, 0x749a6d,
				     0xb8e38e, 0xdf03f0, 0xeffc00 };
	u32 ecc = 0;
	uint i;

	for (i = 0; i < ARRAY_SIZE(field); i++)
		ecc |= (hweight32(data & field[i]) & 1) << i;

	return ecc;
}

/* A short DCS write in low power mode; param < 0: none */
static int dcs_write(u8 cmd, int param)
{
	u32 pkt = param < 0 ? 0x05 | cmd << 8 : 0x15 | cmd << 8 | param << 16;
	int i;

	wr(DSI + DSI_CMD_TX, pkt | dsi_ecc(pkt) << 24);
	clrsetbits_le32((void *)(DSI + DSI_CMD_CTL), 0xff, 4 - 1);
	dsi_start(0x000f0004);			/* LP11 -> LPDT -> end */

	for (i = 0; i < 500; i++) {
		if (!(readl((void *)(DSI + DSI_BASIC_CTL0)) & BIT(0)))
			return 0;
		udelay(10);
	}
	clrbits_le32((void *)(DSI + DSI_BASIC_CTL0), BIT(0));

	return -ETIMEDOUT;
}

static int panel_on(void)
{
	int ret = 0;
	uint i;

	for (i = 0; i < ARRAY_SIZE(panel_init); i++)
		ret |= dcs_write(panel_init[i][0], panel_init[i][1]);
	ret |= dcs_write(0x11, -1);		/* leave sleep */
	mdelay(120);
	ret |= dcs_write(0x29, -1);		/* display on */
	mdelay(5);

	dsi_start(0x00000f02);			/* clock lane to high speed */
	clrbits_le32((void *)(DSI + DSI_INST_FUNC0), BIT(4));
	mdelay(1);
	dsi_start(0x63f07006);			/* pixels */

	return ret ? -EIO : 0;
}

/*
 * Half brightness, as in Linux: at full brightness the backlight pulses
 * when the unit runs on USB power. PWM channel 7 on PD22; PG15 = enable.
 */
static void backlight_on(void)
{
	setbits_le32((void *)(CCU + 0x7ac), BIT(16) | BIT(0));
	setbits_le32((void *)(PWM + 0x40), BIT(7));
	wr(PWM + 0x1e0, 0x100);
	wr(PWM + 0x1e4, 0x07cf03eb);
	setbits_le32((void *)(PWM + 0x80), BIT(7));
	clrsetbits_le32((void *)(PIO + 0x98), 0xf << 24, 5 << 24);
	setbits_le32((void *)(PIO + 0x130), BIT(15));
	clrsetbits_le32((void *)(PIO + 0x124), 0xfU << 28, 1 << 28);
}

/*
 * Show what was drawn. The mixer's picture stands on its side: (x, y) is at
 * (599 - y, x). This is not the uclass's video_sync(): that also runs from
 * udelay(), through the cyclic framework, and turning a picture takes 50 ms.
 */
void f133b_display_show(struct udevice *dev)
{
	struct video_uc_plat *plat = dev_get_uclass_plat(dev);
	const u32 *src = (u32 *)plat->base;
	u32 *dst = (u32 *)(plat->base + FB_SIZE);
	int x, y, bx;

	/* a strip at a time, to keep both sides in the cache */
	for (bx = 0; bx < PANEL_H; bx += 16)
		for (y = 0; y < PANEL_W; y++)
			for (x = bx; x < bx + 16; x++)
				dst[x * PANEL_W + PANEL_W - 1 - y] =
					src[y * PANEL_H + x];
	flush_dcache_range((ulong)dst, (ulong)dst + FB_SIZE);
}

static int f133b_display_probe(struct udevice *dev)
{
	struct video_uc_plat *plat = dev_get_uclass_plat(dev);
	struct video_priv *priv = dev_get_uclass_priv(dev);
	int ret;

	priv->xsize = PANEL_H;
	priv->ysize = PANEL_W;
	priv->bpix = VIDEO_BPP32;
	priv->format = VIDEO_X8R8G8B8;

	/* dark until there is a picture */
	clrbits_le32((void *)(PIO + 0x130), BIT(15));
	memset((void *)plat->base, 0, 2 * FB_SIZE);
	flush_dcache_range(plat->base, plat->base + 2 * FB_SIZE);

	wr(PIO + 0x90, 0x44444444);		/* PD0-PD9: DSI */
	clrsetbits_le32((void *)(PIO + 0x94), 0xff, 0x44);
	wr(PIO + 0xa4, 0x22222222);
	clrsetbits_le32((void *)(PIO + 0xa8), 0xff, 0x22);

	clocks_init();
	mixer_init(plat->base + FB_SIZE);
	tcon_init();
	dsi_init();
	dphy_init();
	ret = panel_on();
	if (ret)
		printf("panel: some commands were not taken\n");
	backlight_on();

	return 0;
}

static int f133b_display_bind(struct udevice *dev)
{
	struct video_uc_plat *plat = dev_get_uclass_plat(dev);

	/* what is drawn, and what the mixer reads */
	plat->size = 2 * FB_SIZE;

	return 0;
}

static const struct udevice_id f133b_display_ids[] = {
	{ .compatible = "f133b,headunit-display" },
	{ }
};

U_BOOT_DRIVER(f133b_display) = {
	.name		= "f133b_display",
	.id		= UCLASS_VIDEO,
	.of_match	= f133b_display_ids,
	.bind		= f133b_display_bind,
	.probe		= f133b_display_probe,
	.flags		= DM_FLAG_PRE_RELOC,
};
