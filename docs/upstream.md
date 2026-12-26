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
| `f133b-mainline` | the F133-B head unit and its recovery menu | An aftermarket unit's board; the target it builds on goes up |
| `f1c200s-touch`, `t113-touch` | boot menu for touch, a rotary knob or a keyboard | Common code, so a candidate. Board-tested on the F1C200s on 2026-12-25; not on the T113 yet |

## Fixes found by the F1C200s menu test (2026-12-25)

On `f1c200s-touch` (the last three also on `t113-touch` and
`f133b-mainline`). All four are independent of the menu and are
candidates for mainline; none is split out as a series yet.

| Patch | To |
|---|---|
| i2c: mvtwsi: Fix the interrupt flag on suniv | i2c, sunxi |
| usb: Look at all interfaces when searching for a driver | usb |
| usb: kbd: Create the interrupt queue for Apple and Keychron IDs too | usb |
| usb: musb-new: sunxi: Stop the controller before the OS starts | usb, sunxi |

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

`upstream/sunxi-riscv` adds these, in 36 commits on `main`:
- 20 commits by Samuel Holland that make the Allwinner Kconfig and board
  code build for any architecture (`ARCH_SUNXI` becomes `BOARD_SUNXI`)
- 10 by Mehmet Tekbaş: the rest of that change, small RISC-V fixes, the
  sun20i CPU, the D1 in the SoC code and the D1 target
- 6 by Samuel Holland for the DRAM driver, among them the in-package DDR2
  of the D1s

State (2026-12-25): it boots the F133-B from SD to Linux, warm and cold.
It has not been sent. Samuel Holland is asked before anything goes out;
his commits keep his authorship. The DRAM changes also touch the T113 and
still need a test on the DLT113IS.

Open: a board for mainline. The F133-B is an aftermarket unit, so the
plan is the LCTECH D1s board, once it is here.

Test boards: F133-B (D1s) for RISC-V; F1C200s and DLT113IS for the Arm
side. When it is merged, only the board commits of `f133b-mainline` are left.
