# F133-B car head unit

- **SoC:** Allwinner F133-B (= D1s, sun20i): one RISC-V C906 core at up
  to 1 GHz, 64 MiB in-package DDR2.
- **Display:** MIPI DSI, 4 lanes, 600x1600 used as 1600x600 landscape.
- **Storage:** 16 MiB SPI NOR holding the factory firmware (Melis RTOS),
  plus a microSD slot.
- **Branch:** `f133b-mainline`, mainline plus `upstream/sunxi-riscv`. The
  unit runs it. The older `f133b` (`d1-wip`, Samuel Holland, plus 5
  patches) is kept for the debug aids below.

Our U-Boot boots from the SD card only. The SPI NOR is never written by
these builds: its device tree node stays disabled. The factory firmware
on the NOR is the unit's recovery image.

## Boot flow

1. The boot ROM tries the SD card first. It loads the SPL from 8 KiB.
2. The SPL initialises DRAM (DDR2, 528 MHz).
3. It loads a FIT image with OpenSBI (`fw_dynamic`) and U-Boot, and gives
   both the unit's device tree (`sun20i-f133b-headunit`).
4. OpenSBI starts U-Boot in supervisor mode.
5. U-Boot runs `boot.scr` (distro boot), which loads the Linux `Image` to
   0x40200000 and the device tree to 0x42000000.

## Recovery menu

`f133b_recovery_defconfig` builds a second U-Boot, wrapped as a kernel
image and stored as `/boot/recovery.img`. `boot.scr` starts it with
`booti` when Linux asked for it through a word in the RTC, so a normal
start does not depend on it.

- **Entries:** start normally, start the previous version, USB flashing
  mode (FEL).
- **Input:** touch. The newest commit adds a USB keyboard, with previous,
  next and select alone being enough; that version is built, not tested
  on the unit.
- **Keep-alive:** the unit's front panel controller switches it off after
  about 15 s without a message, so the menu sends one all the time.
- **USB 5 V:** for a keyboard the menu switches the socket's 5 V on (PB3),
  and off again before a restart. Do not connect a computer while the menu
  is on the screen: both sides would drive 5 V.

State (2026-12-25): the picture and the self-test work on the unit. Touch
was fixed after a first try and has not been tried with a finger again.

## The patches on the older `f133b`

| Patch | What |
|---|---|
| `ram: sun20i_d1: DDR2 for the D1s/F133 in-package DRAM` | Backport of Samuel Holland's 2025 D1s DRAM fixes (bank detection, init with caches on, no address remapping on D1s, size bits). Adds `DRAM_CLK`, `DRAM_ZQ` and `DRAM_SUNXI_MR1` to the RISC-V build. |
| `sunxi: riscv: show SPL progress on the backlight (no-UART boards)` | Debug: see below |
| `sunxi: riscv: SPL stops at a chosen step and enters FEL (debug)` | Debug: see below |
| `sunxi: d1s: boot OpenSBI and U-Boot on the F133-B head unit` | Board device tree and the fixes OpenSBI needed (UART clock-frequency, CLINT node, UART clock ungated before the hand-over) |
| `sunxi: riscv: FEL bisect boots on power-on, FEL only after a hang` | Debug: lets a build with the FEL step debug boot normally |

## DRAM

Values from the factory `sys_config.fex` `[dram_para]`:

| Option | Value |
|---|---|
| `SUNXI_DRAM_TYPE_DDR2` | y |
| `DRAM_CLK` | 528 |
| `DRAM_ZQ` | 8092665 |
| `DRAM_SUNXI_ODT_EN` | 0x0 |
| `DRAM_SUNXI_MR1` | 0x2 |
| `DRAM_SUNXI_TPR0` | 0x00471992 |
| `DRAM_SUNXI_TPR11` | 0x00030010 |
| `DRAM_SUNXI_TPR12` | 0x00000035 |
| `DRAM_SUNXI_TPR13` | 0x34000000 |

MR0 and the timings are computed for DDR2 at 528 MHz and match the
factory values (MR0 0xe73). TPR13 bit 0 is clear, so size, ranks and
width are detected.

## Debugging without a serial console

The unit has no UART on a connector, so the SPL reports through the
backlight and through registers readable over USB FEL.

### Backlight codes (`CONFIG_SUNXI_SPL_STAGE_BACKLIGHT`)

PG15 is the backlight enable and PD22 the PWM pin, driven as plain GPIOs:

| Pattern | Meaning |
|---|---|
| On at entry | SPL started |
| 1 blink | driver model and timer up, DRAM init next |
| 3 slow blinks, then off | DRAM up, loading OpenSBI and U-Boot |
| Endless fast blinking | DRAM init failed |
| 3 fast blinks, then on | about to jump to OpenSBI |

### Breadcrumbs

- The last progress code is in SRAM at 0x3ff00, as `0xb00700NN`:

  | Code | Step |
  |---|---|
  | 11 | entry |
  | 12 | early init |
  | 13 | CPU setup |
  | 14 | console |
  | 15 | CPU probe |
  | 16 | timer |
  | 17 | DRAM ok |
  | 1f | DRAM failed |
  | 18 | handing over |

- A start counter is at 0x3ff04.
- The watchdog is armed at SPL entry (6 s) and disarmed before the
  hand-over, so a hang resets the unit into the boot ROM.

### Stop at a step (`CONFIG_SUNXI_SPL_FEL_BISECT`)

The RTC general-purpose registers survive a reset, but not a power cut:

- **GP_DATA_REG4 (0x07090110):** write `0xb00700NN` to ask the next boot
  to stop at step NN and enter FEL. The request is used once.
- **GP_DATA_REG5:** the last step reached. **REG6:** the request that ran.
- **GP_DATA_REG7:** where a hung boot stopped. Linux keeps the watchdog
  armed until user space, and the next boot then enters FEL instead of
  booting.

A normal power-on always boots.

```sh
xfel write32 0x07090110 0xb0070015   # stop at step 0x15 (CPU probe)
xfel reset                           # FEL comes back = step 0x15 reached
```

To get into FEL in the first place, use an SD card with
`sd_fel_switcher.bin` (from Gamadril's d1s-melis-tools) at 8 KiB. The
boot ROM then drops to USB FEL, and the unit enumerates as 1f3a:efe8.

### Booting from RAM over FEL

Without touching the SD card, the same chain runs from RAM:

```sh
xfel ddr f133                               # DRAM init by xfel
xfel write 0x40000000 fw_jump.bin           # OpenSBI (fw_jump build)
xfel write 0x42e00000 u-boot-dtb.bin        # U-Boot proper
xfel write 0x40200000 Image                 # Linux
xfel write 0x42000000 sun20i-f133b-headunit.dtb
```

Then load a small start stub at 0x43f00000 and `xfel exec 0x43f00000`.
The stub, not OpenSBI, is what FEL executes.

Never use xfel's `spinor erase` or `spinor write` on this unit.

## Known issues

- Standard boot (`CONFIG_BOOTSTD`) hangs while binding its boot methods
  on this tree. It is off, and booting goes through `boot.scr`.
- The kernel device tree needs its own `/memory` node (64 MiB); U-Boot
  doesn't add one.
- The FIT carries only this board's device tree (`OF_LIST`). With
  Nezha's in the list, the SPL hands Nezha's device tree to OpenSBI,
  which then hangs on a UART with no clock-frequency.
