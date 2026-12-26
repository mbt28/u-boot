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
| p1, 8 MiB FAT | zImage, device tree, `f1c-boot.scr`, `f1c-settings-startup.dtb`, `f1c-settings-performance.dtb`, `f1c-settings.txt` |
| p2 ext4 | root file system |
| p3 ext4 | logs (`/var/log`) |
| p4 extended | swap, a second system's root, and the map partition |

## Boot menu and settings forms

The menu and the settings come from the OS repo's boot script
(`f1c-boot.scr`) and form files; U-Boot only provides the commands.

- The menu draws on the serial console and the panel (`VIDEO_ANSI`).
- "Settings" opens a second menu with two forms, drawn with U-Boot's
  configuration editor (`cedit`) on the panel only; U-Boot has no text
  mode for a form. The second menu is `bootmenu` again with other
  entries, and "Back" puts the boot menu's entries back.
- Keys come from the serial console.

| Form | Settings |
|---|---|
| Start-up settings | system to boot, boot source, safe mode, kernel log level |
| Performance settings | CPU speed (408-792 MHz, set by Linux through cpufreq), memory speed, zram, USB DMA |

There are two forms because of the touch menu below: one page with all
eight settings has rows too low for its large font. Each form has its
own "Save".

The choices of both forms are saved to `f1c-settings.txt` on partition 1 as
`name=value` lines, which can also be edited on a PC. The file ends with
a zero byte; a line added after it is not read. U-Boot's own
environment is never saved. A saved environment would pin the boot
command and kernel arguments over every later U-Boot update.

Needed options:
- `CEDIT`, `CMD_CEDIT`, `OFNODE_MULTI_TREE` (cedit loads the form as a
  second device tree)
- `EXPO` (since v2027.01-rc4)
- `VIDEO_COPY` (see below)
- `NO_NET`: without the network stack the binary fits the 504 KiB slot

### Menu for touch, a rotary knob or a keyboard

On the work branch `f1c200s-touch`. `CONFIG_TOUCH_UI` draws the boot
menu and the settings forms as large buttons on the panel. The boot
scripts stay as they are.

Tested on the board on 2026-12-25 with the touch screen and a USB
keyboard: the boot menu, the settings with "Save", and the menu opened
from Linux ("Reboot to recovery"). The split into two forms came a day
later; on the board it was checked with keys over the serial console,
and saving from each form in the sandbox. The knob was only tested in
the sandbox; the board has none.
The test found four faults outside the menu, fixed on the same branch:
- the I2C controller of suniv clears its interrupt flag with a 0, not a
  1 as the driver did, so no I2C device answered (the touch controller)
- only the first interface of a USB device was offered to the drivers,
  so the keyboard of a receiver with the mouse first was not found
- a keyboard with an Apple or Keychron vendor ID got no interrupt queue
- the USB controller was left running when Linux started, and Linux then
  did not find the device U-Boot had used

- Every page works with just previous, next and select, as a knob gives
  them. The first turn or key only shows the ring.
- **Touch:** a Goodix controller, from its device tree node.
- **Knob:** the nodes Linux uses: `rotary-encoder`, and a `gpio-keys` key
  with `KEY_ENTER` for the press.
- **Keyboard:** on the serial console or on USB. Arrows or Tab move, Enter
  selects, Esc goes back; any other key opens the text version.
- Without any of these, the text version runs as before.
- A page divides its height among its rows. On 800x480 a row under
  40 pixels falls back to the small font, so a page should have no more
  than five rows: four settings and the "Save" row of a form.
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
