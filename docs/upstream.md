# Upstream status

The aim is to carry as few patches as possible: everything that is not
specific to our boards goes to mainline U-Boot.

## Series for mainline (based on v2027.01-rc4)

| Branch | Series | Patches | To | State |
|---|---|---|---|---|
| `upstream/suniv` | sunxi: suniv: framebuffer and DRAM clock fixes | 3 | Andre Przywara (sunxi), Anatolij Gustschin (video) | Ready, not sent |
| `upstream/cedit` | cedit: fixes for `cedit run` | 2 | Tom Rini, Cc Simon Glass | Ready, not sent |
| `upstream/sunxi-musb-gadget` | sunxi: probe the MUSB gadget in `board_usb_init()` | 1 | Andre Przywara | Ready, not sent |

Mailing lists: u-boot@lists.u-boot-project.org, plus
linux-sunxi@lists.linux.dev for the sunxi patches.

### `upstream/suniv`

1. **video: sunxi: cap the framebuffer reservation on suniv.**
   `sunxi_de_bind()` reserves a 4K framebuffer (about 32 MiB), half the
   RAM of a 32-64 MiB suniv chip. U-Boot then puts the device tree where
   a large kernel decompresses, and Linux dies right after "Starting
   kernel". The reservation is capped at 3 MiB (1024x768x4), and a mode
   that does not fit is refused instead of overrunning the buffer.
2. **video: sunxi: support VIDEO_COPY.** U-Boot draws into one buffer and
   the display scans another, so full-screen redraws don't show as a
   wipe. The reservation is doubled at bind, as sandbox_sdl does; setting
   only `copy_size` does nothing when the driver also sets `size`.
3. **sunxi: suniv: take the DRAM clock from CONFIG_DRAM_CLK.**
   `dram_suniv.c` ignored the option and always ran 156 MHz. It now uses
   it, with a default of 156 for suniv. The driver's fixed timings hold
   up to 180 MHz, and an F1C200s passed a memory soak test there.

Tested: patches 1-2 on the board (chain-loaded U-Boot, Linux booted from
it); patch 3 build-tested on rc4 and run at 156 and 180 MHz on v2026.07.

### `upstream/cedit`

1. **boot: cedit: redraw only after a key.** `cedit run` redrew the whole
   form every 20 ms poll, which flickers on a display without a copy
   buffer. It now redraws after a key press.
2. **cmd: cedit: keep the expo after `cedit run`.** The documented use,
   `cedit run` followed by `cedit write_env` or `write_fdt`, failed with
   "No expo loaded" because `cedit run` freed the form.

Tested: sandbox expo/cedit unit tests give the same results before and
after; on the board the form saves and `cedit write_env` works.

### `upstream/sunxi-musb-gadget`

**sunxi: probe the MUSB gadget in `board_usb_init()`.** `ums` and
`fastboot` call `board_usb_init()` to start the USB device controller,
and sunxi had only the empty default. Only the USB Ethernet gadget
probed the controller, so on a board without it `ums` failed with
"Controller uninitialized". Tested with `ums` writing the DLT113IS eMMC over USB
on v2026.07; build-tested on rc4.

## Product-only patches (not for mainline)

| Branch | Patch | Why it stays here |
|---|---|---|
| `f1c200s` | lctech_pi_f1c200s: enable the 800x480 LCD | The Lctech Pi ships without a panel; this is our panel |
| `f1c200s` | arm: dts: lctech-pi: theme | Settings form layout for our product |
| `f1c200s` | sunxi: suniv: DRAM clock chosen at boot, from the eGON header | Product feature (boot menu "Memory speed") |
| `t113` | sunxi: r528: UART0 console on PG17/PG18 | Goes up only with a DLT113IS board, after its device tree is in Linux |
| `f133b` | all 5 | Need RISC-V Allwinner support in mainline first (below) |

## RISC-V Allwinner (D1, D1s, F133)

Mainline U-Boot has the D1 drivers, because the ARM T113 shares them:
- clocks (`clk_d1.c`)
- pins
- MMC
- DRAM (`dram_sun20i_d1.c`)
- the D1 device trees in `dts/upstream`
- T-Head cache operations (`thead_cmo.c`)

What it lacks:
- the Allwinner Kconfig and board code are ARM-only (`ARCH_SUNXI`, `arch/arm/mach-sunxi`)
- no RISC-V Allwinner target, SPL or OpenSBI hand-over
- no D1/D1s defconfigs

Samuel Holland's `d1-wip` (82 commits on v2024.01) has all of that, partly
as work in progress:
- about 30 commits make the Allwinner Kconfig and board code build for
  any architecture (`ARCH_SUNXI` becomes `BOARD_SUNXI`)
- `TARGET_SUN20I` and temporary RISC-V board code
- drivers adapted for the D1 ("Hack up ..." commits, one marked
  "[BROKEN]")
- defconfigs for several boards

Plan, once Samuel agrees (his commits keep his authorship):

1. **Series A:** shared Allwinner Kconfig and board code, no change in
   behaviour. Check: every ARM Allwinner defconfig gives the same
   `.config` before and after.
2. **Series B:** the RISC-V target, its SPL and OpenSBI loading; the
   adapted drivers rewritten for mainline.
3. **Series C:** D1s in-package DDR2 (our `f133b` DRAM patch, itself a
   backport of Samuel's later work) and a board defconfig.

Test boards: F133-B (D1s) for RISC-V; F1C200s and DLT113IS for the ARM
side. The work goes on a branch `upstream/sunxi-riscv` based on `main`.
When it is merged, `f133b` moves onto mainline.
