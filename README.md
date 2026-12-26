# U-Boot for Allwinner F1C200s, T113 and F133 boards

This is a fork of [U-Boot](https://github.com/u-boot/u-boot) holding the
boot loader for the boards LEHU OS runs on:

| Board | SoC | Branch | Base |
|---|---|---|---|
| Lctech Pi F1C200s with an 800x480 panel | F1C200s (ARM926, suniv) | `f1c200s` | mainline v2027.01-rc4 |
| Alientek ATK-DLT113IS | T113-i (Cortex-A7, sun8i R528) | `t113` | mainline v2027.01-rc4 |
| F133-B car head unit | F133-B / D1s (RISC-V C906, sun20i) | `f133b-mainline` | mainline v2027.01-rc4 plus `upstream/sunxi-riscv` |

This branch (`docs`) holds only documentation. The code is on the
branches below.

## Branches

| Branch | What it is | Rule |
|---|---|---|
| `docs` | This documentation; the default branch | Documentation only, no U-Boot code |
| `main` | Mainline U-Boot, untouched | Updated only from u-boot/u-boot ("Sync fork") |
| `f1c200s` | Mainline plus the F1C200s patches | Rebased onto each mainline release |
| `t113` | Mainline plus the DLT113IS patches | Rebased onto each mainline release |
| `upstream/suniv` | Patch series for mainline: suniv framebuffer and DRAM clock | The commits as mailed |
| `upstream/cedit` | Patch series for mainline: `cedit run` fixes | The commits as mailed |
| `upstream/sunxi-musb-gadget` | Patch for mainline: sunxi MUSB gadget probe | The commit as mailed |
| `upstream/sunxi-riscv` | For mainline: the Allwinner D1/D1s as a RISC-V target, 36 commits (26 of them Samuel Holland's) | In work, not sent |
| `f133b-mainline` | `upstream/sunxi-riscv` plus the F133-B head unit | Rebased with its base |
| `t113-touch` | Work: boot menu for touch, a rotary knob or a keyboard | Goes into `t113` after a board test, then deleted. The same work for the F1C200s passed its test on 2026-12-25 and is in `f1c200s` |
| `d1-wip` | Samuel Holland's D1 work, copied from smaeul/u-boot at 2e89b706 | Never rewritten |
| `f133b` | `d1-wip` plus the F133-B patches | Replaced by `f133b-mainline`; kept for its debug aids |

Mainline U-Boot has no RISC-V Allwinner target. `upstream/sunxi-riscv`
adds one, from Samuel Holland's work and our own, and boots the F133-B
from SD. See [docs/upstream.md](docs/upstream.md).

## Documentation

- [docs/branches.md](docs/branches.md): branch rules, syncing, moving to a new release
- [docs/building.md](docs/building.md): toolchains and build commands for each board
- [docs/testing.md](docs/testing.md): how changes are tested before they are used or sent
- [docs/upstream.md](docs/upstream.md): what has been sent to mainline and what is left
- Boards:
  - [Lctech Pi F1C200s](docs/boards/lctech-pi-f1c200s.md)
  - [Alientek ATK-DLT113IS](docs/boards/alientek-dlt113is.md)
  - [F133-B head unit](docs/boards/f133b-headunit.md)

## Quick start (F1C200s)

```sh
git clone -b f1c200s https://github.com/mbt28/u-boot.git
cd u-boot
make O=../build-f1c CROSS_COMPILE=arm-linux-gnueabi- lctech_pi_f1c200s_defconfig
make O=../build-f1c CROSS_COMPILE=arm-linux-gnueabi- -j4
# ../build-f1c/u-boot-sunxi-with-spl.bin goes to the SD card at 8 KiB
```

The other boards and the product configuration are in
[docs/building.md](docs/building.md).

## License

U-Boot is GPL-2.0+, see `Licenses/README` on any code branch. The
documentation on this branch is under the same license.
