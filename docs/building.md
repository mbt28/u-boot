# Building

All builds are out of tree (`O=`), so one checkout serves every board.

## Host tools

On Debian or Ubuntu:

```sh
sudo apt install build-essential bc bison flex libssl-dev python3-dev \
    python3-setuptools python3-pyelftools swig device-tree-compiler \
    libgnutls28-dev uuid-dev
```

- **bison:** if the host has none, Buildroot's host bison works. It needs
  its data directory and m4 named explicitly:
  ```sh
  export PATH=<buildroot output>/host/bin:$PATH
  export BISON_PKGDATADIR=<buildroot output>/host/share/bison
  export M4=<buildroot output>/host/bin/m4
  ```
- **gnutls:** `mkeficapsule` needs a gnutls with PKCS#11. Where the host
  lacks it, turn the tool off; none of these boards uses capsule updates:
  ```
  # CONFIG_TOOLS_MKEFICAPSULE is not set
  ```

## Toolchains

| Board | Toolchain prefix (any of these) |
|---|---|
| F1C200s (ARMv5TE, soft-float) | `arm-linux-gnueabi-`, Buildroot `arm-buildroot-linux-gnueabi-` |
| T113 (ARMv7, hard-float) | `arm-linux-gnueabihf-`, Buildroot `arm-buildroot-linux-gnueabihf-` |
| F133-B (RV64GC) | `riscv64-linux-gnu-`, Buildroot `riscv64-buildroot-linux-gnu-` |

## Adding a configuration fragment

The boards' defconfigs are mainline's. Product settings come from a
fragment kept with the OS image, and are merged after the defconfig:

```sh
make O=$B CROSS_COMPILE=$X <board>_defconfig
scripts/kconfig/merge_config.sh -m -O $B $B/.config <fragment>
make O=$B CROSS_COMPILE=$X olddefconfig
make O=$B CROSS_COMPILE=$X -j4
```

After `olddefconfig`, check that every option in the fragment made it into
`$B/.config`. Kconfig silently drops an option whose dependencies are not
met.

## Lctech Pi F1C200s (`f1c200s`)

```sh
git checkout f1c200s
B=../build-f1c X=arm-linux-gnueabi-
make O=$B CROSS_COMPILE=$X lctech_pi_f1c200s_defconfig
# product: merge board/lctech/pi-f1c200s/uboot-sdcard.fragment from the OS repo
make O=$B CROSS_COMPILE=$X -j4
```

- Output: `$B/u-boot-sunxi-with-spl.bin`. It is written to the SD card at
  8 KiB, and must stay below 504 KiB, the space before the first
  partition. With the touch menu, a USB keyboard, and commands nobody
  uses left out, the product build on v2027.01-rc4 is 476 656 bytes
  (489 640 bytes before the touch menu).
- On v2027.01-rc4 and later the product fragment needs `CONFIG_EXPO=y`.
  Without it the settings form (`CONFIG_CEDIT`) disappears without an
  error, because BOOTMETH_VBE, which used to select EXPO, now defaults on
  only for sandbox.
- `CONFIG_DRAM_CLK` sets the DRAM clock (default 156 MHz). The boot
  menu's "Memory speed" option overrides it at boot through the eGON
  header, see [the board page](boards/lctech-pi-f1c200s.md).

## Alientek ATK-DLT113IS (`t113`)

```sh
git checkout t113
B=../build-t113 X=arm-linux-gnueabihf-
make O=$B CROSS_COMPILE=$X mangopi_mq_r_defconfig
# merge board/alientek/dlt113is/uboot.fragment from the OS repo
make O=$B CROSS_COMPILE=$X -j4
```

The fragment selects the board's own device tree. The OS build copies
`board/alientek/dlt113is/dts/sun8i-t113i-alientek-dlt113is.dts` into
`arch/arm/dts`; for a hand build, copy it there first. The fragment also sets
the DDR3 parameters, the PG17/PG18 console and the USB gadget. Output:
`$B/u-boot-sunxi-with-spl.bin`, written at 8 KiB on the TF card or eMMC.

## F133-B head unit (`f133b-mainline`)

The SPL loads OpenSBI and U-Boot from one FIT image, so OpenSBI is built
first:

```sh
git clone -b v1.4 https://github.com/riscv-software-src/opensbi.git
make -C opensbi CROSS_COMPILE=riscv64-linux-gnu- PLATFORM=generic
# -> opensbi/build/platform/generic/firmware/fw_dynamic.bin

git checkout f133b-mainline
B=../build-f133b X=riscv64-linux-gnu-
make O=$B ARCH=riscv CROSS_COMPILE=$X f133b_headunit_defconfig
make O=$B ARCH=riscv CROSS_COMPILE=$X OPENSBI=<path>/fw_dynamic.bin -j4
```

Output: `$B/u-boot-sunxi-with-spl.bin`, written to the SD card at 8 KiB.
No fragment is needed: the defconfig has the unit's DRAM values.

`f133b_recovery_defconfig` builds the recovery menu, a second U-Boot that
is started from the SD card's root file system, see
[the board page](boards/f133b-headunit.md). Only its `u-boot.bin` is used.

The older `f133b` branch builds from `nezha_defconfig` plus
`board/f133b/uboot.fragment` of the OS repo.

## Building every commit

Before a branch is pushed, every commit on it must build with warnings
as errors. A loop like this does it:

```sh
for c in $(git rev-list --reverse <base>..<branch>); do
    git checkout -q $c
    make O=$B CROSS_COMPILE=$X <defconfig> >/dev/null
    make O=$B CROSS_COMPILE=$X KCFLAGS=-Werror -j4 >$B.log 2>&1 \
        && echo "$(git log -1 --format=%h) ok $(stat -c%s $B/u-boot-sunxi-with-spl.bin)" \
        || echo "$(git log -1 --format=%h) FAILED"
done
```
