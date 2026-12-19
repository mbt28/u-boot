# Testing

Every change goes through these steps before an image uses it or it is
mailed to mainline. A step that could not be run is written down in the
commit message or the series cover letter, not skipped silently.

## 1. Build every commit

- Each commit on the branch builds with `KCFLAGS=-Werror` and gives no
  new warnings: the loop in [building.md](building.md#building-every-commit).
- Build both the board's plain mainline defconfig and the product
  configuration (defconfig plus fragment). Then a patch can't depend on
  an option only the product enables.
- Write down the size of `u-boot-sunxi-with-spl.bin` for each commit, and
  check it against the board's slot (504 KiB on the F1C200s SD card).

## 2. checkpatch

```sh
git format-patch -o /tmp/p <base>..<branch>
scripts/checkpatch.pl /tmp/p/*.patch
```

Only "Missing Signed-off-by" is expected before the author signs. Any
other warning is fixed, or explained under the `---` line of the patch.

## 3. Unit tests on sandbox

Changes to common code (expo, cedit, the video uclass) are run against
U-Boot's own tests on the sandbox build:

```sh
make O=../build-sb sandbox_defconfig
make O=../build-sb -j4
../build-sb/u-boot -T -c "ut bootstd cedit_base"
```

- The expo and cedit tests are only built with `CONFIG_VIDEO_SANDBOX_SDL`,
  so SDL2 development headers are needed.
- Run the same tests on the base without the patches too. A test that
  fails on both (for example `cedit_render_lineedit`, which counts
  pixels and depends on the host fonts) is not a regression.
- `ut bootstd` as a whole needs the disk images that the pytest suite
  creates (`test/py`). Without them, run single tests by name.

## 4. On the board

### U-Boot proper, without writing the boot media

A new U-Boot proper can run from the board's existing U-Boot, so nothing
in the boot area of the SD card or flash is written:

1. Wrap `u-boot.bin` as a legacy kernel image loading at the board's
   `CONFIG_TEXT_BASE` (0x81700000 on the F1C200s):
   ```sh
   mkimage -A arm -O linux -T kernel -C none \
       -a 0x81700000 -e 0x81700000 -d u-boot.bin u-boot.uimg
   ```
2. Copy it to a file system the old U-Boot can read.
3. At the old U-Boot prompt, load it and arm the watchdog, so a hang
   resets the board (16 s on the F1C200s):
   ```
   load mmc 0:2 0x81000000 /boot/test/u-boot.uimg
   mw.l 0x01c20cb4 1; mw.l 0x01c20cb8 0xb1; mw.l 0x01c20cb0 0x14af
   bootm 0x81000000 - 0x80C00000
   ```
   Use `bootm`, not `go`: `bootm` cleans and turns off the caches before
   it jumps. The new U-Boot's start code invalidates the caches without
   cleaning them, so data still in the cache after `go` is lost.

   The three writes are the F1C200s watchdog: config (0x01c20cb4) = 1
   resets the whole system, mode (0x01c20cb8) = 0xb1 picks the 16 s
   interval and enables it, and control (0x01c20cb0) = 0x14af restarts
   the count (key 0xa57). Build the test U-Boot with
   `CONFIG_WATCHDOG_AUTOSTART=y`, so it keeps the watchdog fed once it is
   running. Linux's watchdog driver takes over after it boots.
4. For a test build, disable the boot delay and the boot menu
   (`CONFIG_BOOTDELAY=-1`, `CONFIG_PREBOOT=""`), so the prompt stays
   until the test commands are typed.

Delete the test files from the board afterwards.

### SPL and boot loader changes

The SPL (DRAM init, clock setup) runs before any U-Boot, so it cannot be
chain-loaded. It is tested by booting the full image from boot media:

- **F1C200s:** an SD card written from the image, with a known-good copy
  of the card's boot area (the first 1 MiB) kept to restore. Never let
  the SPL write to the card it boots from: an SPL that left the card in
  a bad state once stopped the board from booting.
- **T113:** USB FEL (`sunxi-fel uboot u-boot-sunxi-with-spl.bin`) runs
  SPL and U-Boot from RAM, with nothing written to the board.
- **F133-B:** USB FEL, with the SPL debug options described on
  [the board page](boards/f133b-headunit.md).

DRAM clock changes need a memory soak test, not just a boot: at least
one hour of a pattern test over most of the free RAM, with the video
engine decoding at the same time.

### What to check

- The banner shows the expected version and commit.
- `bdinfo`: RAM size, relocation address, framebuffer address (and the
  copy buffer with `VIDEO_COPY`).
- The feature the change is about, on the board, plus a full Linux boot
  from the new U-Boot, so the memory U-Boot leaves reserved still fits the
  kernel (CMA size, device tree location).
