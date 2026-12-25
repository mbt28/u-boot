# Lctech Pi F1C200s

- **SoC:** Allwinner F1C200s (suniv): ARM926EJ-S, 64 MiB in-package DDR1.
- **Panel:** 5.0" 800x480 EastRising ER-TFT050-6, 16-bit RGB565.
- **Storage:** microSD; on-board SPI NAND.
- **Branch:** `f1c200s`. The OS image build (LEHU-OS) keeps the
  configuration fragment and the boot menu files, under
  `buildroot/board/lctech-pi-f1c200s/`.

## Console

UART1 on PA2/PA3 through the on-board CH340 USB serial (USB-C), 115200 8N1.
The defconfig sets `CONS_INDEX=2`, and Linux calls the same port `ttyS0`.

On this board the USB serial's DTR and RTS lines reset the SoC. Open the
port with both deasserted, or opening it reboots the board.

## Boot flow

1. The boot ROM tries the SD card first, then the SPI NAND. It loads the
   SPL from SD offset 8 KiB and checks the eGON header checksum. If the
   checksum is bad, it moves on to the next device.
2. The SPL sets the CPU clock (`CONFIG_SYS_CLK_FREQ`, 408 MHz) and the
   DRAM clock, then initialises DRAM and loads U-Boot proper.
3. U-Boot's `PREBOOT` defines two boot commands:
   - `sd_boot`: zImage and device tree from SD partition 1
   - `nand_boot`: a FIT image from the SPI NAND

   It then sources `f1c-boot.scr` from partition 1, which adds the boot
   menu.
4. The menu boots the first entry after 3 s, unless a key is pressed.

## SD card layout

| Where | What |
|---|---|
| 8 KiB | `u-boot-sunxi-with-spl.bin` (SPL + U-Boot), outside the partition table; at most 504 KiB |
| p1, 8 MiB FAT | zImage, device tree, `f1c-boot.scr`, `f1c-settings.dtb`, `f1c-settings.txt` |
| p2 ext4 | root file system |
| p3 ext4 | logs (`/var/log`) |
| p4 extended | swap, a second system's root, and the map partition |

## Boot menu and settings form

- The menu draws on the serial console and the panel (`VIDEO_ANSI`).
- "Settings" opens a form drawn with U-Boot's configuration editor
  (`cedit`), on the panel only; U-Boot has no text mode for it.
- Keys come from the serial console.

Settings:
- system to boot
- CPU speed (408-792 MHz, set by Linux through cpufreq)
- memory speed
- safe mode
- zram
- kernel log level
- boot source

The form's choices are saved to `f1c-settings.txt` on partition 1 as
`name=value` lines, which can also be edited on a PC. U-Boot's own
environment is never saved. A saved environment would pin the boot
command and kernel arguments over every later U-Boot update.

Needed options:
- `CEDIT`, `CMD_CEDIT`, `OFNODE_MULTI_TREE` (cedit loads the form as a
  second device tree)
- `EXPO` (since v2027.01-rc4)
- `VIDEO_COPY` (see below)
- `NO_NET`: without the network stack the binary fits the 504 KiB slot

### Menu for touch, a rotary knob or a keyboard

On the work branch `f1c200s-touch`, not tested on a board yet. `CONFIG_TOUCH_UI`
draws the boot menu and the settings form as large buttons on the panel. The boot scripts
stay as they are.

- Every page works with just previous, next and select, as a knob gives
  them. The first turn or key only shows the ring.
- **Touch:** a Goodix controller, from its device tree node.
- **Knob:** the nodes Linux uses: `rotary-encoder`, and a `gpio-keys` key
  with `KEY_ENTER` for the press.
- **Keyboard:** on the serial console or on USB. Arrows or Tab move, Enter
  selects, Esc goes back; any other key opens the text version.
- Without any of these, the text version runs as before.
- `touch_extra` in the environment ("title=command") adds an entry of the
  board: here, USB flashing mode through the new `fel` command.

### VIDEO_COPY

U-Boot draws into one framebuffer and the display engine scans a second
one, which only receives finished frames. Without it, every full-form
redraw shows as a top-to-bottom wipe. It costs a second 3 MiB at the top
of DRAM.

Check: `bdinfo` shows both `FB base` and `FB copy`, and the display
engine's layer 0 address register (0x01e60850, address in bits) points
at the copy. Before the fix on the `f1c200s` branch, the option was set
but no copy buffer was ever allocated.

## Memory speed (DRAM clock)

- The DRAM clock defaults to `CONFIG_DRAM_CLK` (156 MHz).
- The SPL reads an override from the last word of its own eGON header
  (offset 0x5c): `0x4452 << 16 | MHz`. 156, 168 and 180 are accepted;
  0 means the default.
- The boot script rewrites that word, with the header checksum adjusted,
  when the "Memory speed" setting changes. It reads the sector back and
  restarts once.
- If DRAM fails its check at the chosen clock, the SPL falls back to
  `CONFIG_DRAM_CLK`.
- `DRAM:` in the SPL output shows the clock in use.

180 MHz passed a one-hour soak test, a memory pattern test with the
video engine decoding at the same time. Above 180 the driver's fixed
timings (tRFC 13 cycles >= 70 ns) no longer hold.

## Memory map at boot

| Address | Use |
|---|---|
| 0x80008000 | zImage |
| 0x80C00000 | device tree as loaded |
| below 0x81800000 | device tree after U-Boot's copy (`fdt_high`) |
| 0x81000000 | FIT image on the NAND path |
| top of DRAM | U-Boot, framebuffer and copy (U-Boot is gone after `bootz`) |

`fdt_high=0x81800000` matters. U-Boot's LMB keeps everything from its
stack pointer minus `CONFIG_STACK_SIZE` (16 MiB) to the end of RAM. So
without it, the device tree copy lands at about 0x8296a000, and Linux
keeps that page reserved. A 4 MiB-aligned CMA area of more than 24 MiB
then no longer fits. With `fdt_high`, `cma=28M` reserves
0x82400000-0x84000000.

## SPI NAND

- `mtd` support (`DM_MTD`, `MTD_SPI_NAND`, `CMD_MTD`) costs about 36 KiB.
- U-Boot's `mtd bad` reports false bad blocks on the board's GigaDevice
  chip, where Linux reports none. Never drive a NAND write from U-Boot's
  bad-block map: flash the NAND from Linux.
