# Alientek ATK-DLT113IS

- **SoC:** Allwinner T113-i (sun8i R528): dual Cortex-A7, external DDR3
  (256 or 512 MiB).
- **Storage:** eMMC (4 or 8 GiB) on SDC2; TF card slot on SDC0.
- **Branch:** `t113`, on mainline's `mangopi_mq_r_defconfig`. The OS image
  build (mbt28/f1c200s-linux) keeps the fragment and the board device tree:
  - `board/alientek/dlt113is/uboot.fragment`
  - `board/alientek/dlt113is/dts/`

## Console

- UART0 on PG17/PG18 (pin function 7), through the on-board CH343 USB
  serial, 115200 8N1.
- Mainline's SPL only knew UART0 on PE2/PE3 and PF2/PF4, so the `t113`
  branch adds `CONFIG_UART0_PORT_G`. It cannot be combined with
  `CONFIG_UART0_PORT_F`.
- U-Boot's pinctrl must use function 7 for this pin pair. Function 6,
  the D1 default for "uart0", kills the console after relocation.

## DRAM

The MangoPi values are for the T113-S3's in-package DDR3 and do not work
here. The fragment uses Allwinner's T113-i EVB values: 792 MHz, ZQ
8092667, ODT on, TPR0 0x004a2195, TPR11 0x770000, TPR12 0x2, TPR13
0x34050100. TPR13 bit 18 selects the address remap table the T113-i
needs. Size, ranks and width are detected. Tested with 512 MiB.

## Boot media

- The boot ROM tries the TF card first, then the eMMC. A card can be
  tested without touching the eMMC.
- In the U-Boot environment the TF card is `mmc 0` and the eMMC `mmc 1`
  (`CONFIG_MMC_SUNXI_SLOT_EXTRA=2`).
- Linux numbers them from the device tree aliases; the eMMC is always
  `mmcblk1`.

## Flashing the eMMC over USB (no TF card needed)

1. Hold the UPDATE key at power-on. The boot ROM enters USB FEL on the
   OTG Type-C port.
2. Start U-Boot from RAM with a script that runs `ums 0 mmc 1`:
   ```sh
   sunxi-fel uboot u-boot-sunxi-with-spl.bin write 0x43100000 boot.scr
   ```
3. The eMMC appears on the host as a USB disk (USB ID 1f3a:1010). Write
   the image with `dd` and compare.

The OS repo's `board/alientek/dlt113is/flash-emmc.sh` does all of this.

`ums` needs the `t113` branch's MUSB gadget patch. Without it, sunxi
never probes the USB device controller for `ums`, and it fails with
"Controller uninitialized".

## Testing without writing anything

USB FEL runs the SPL and U-Boot from RAM:

```sh
sunxi-fel uboot u-boot-sunxi-with-spl.bin
```

This also tests DRAM settings. If the SPL stops at DRAM, try
`CONFIG_DRAM_CLK=528`.
