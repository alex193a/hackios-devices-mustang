# Device: Google Pixel 10 Pro XL (mustang)

A HakiOS device repository for the **Google Pixel 10 Pro XL** (`mustang`, "MUSTANG MP based on LGA"), running the
**iOS 27.2 (24B119) user space of the iPhone 11** (iPhone12,1, `n104ap`, arm64e) on XNU. Ported from the Pixel 9a port
([3kierz/hackios-devices-tegu](https://github.com/3kierz/hackios-devices-tegu)), itself from the Pixel 8 port
([3kierz/hackios-devices-shiba](https://github.com/3kierz/hackios-devices-shiba)) and the Pixel 8a port by Martin Valba
([Martinvlba/hakios-devices-akita](https://github.com/Martinvlba/hakios-devices-akita)).

> **Status: not yet booted on a Pixel 10 Pro XL.** The phone was read in Android on 2026-12-27 (build
> **CP4A.261205.008.B3**, bootloader **deepspace-17.4-16433848**, slot `_b`, Android 17; `pull-boot-info.sh`): its own
> `/sys/firmware/fdt`, LUN 0's GPT and `/proc/iomem` are the authority for every number below, with Google's **factory
> image for mustang, build CP3A.261005.005** (pulled over HTTP ranges from dl.google.com and unpacked on the computer:
> the bootloader's image, the base device trees and the mustang MP overlay), its **December OTA CP4A.261205.008.B3**
> (the payload's partitions), **mainline Linux's lga.dtsi** (merged for 7.4) and the Scion project's Pixel 10 bring-up
> notes ([Scion-Project/scion-soc-lga](https://github.com/Scion-Project/scion-soc-lga), MIT, read for facts) agreeing
> with it. **The bootloader is locked** (`ro.boot.flash.locked=1`, verified boot green): `fastboot boot` is refused
> until it is unlocked, and unlocking erases the phone. See [STATUS.md](STATUS.md) and [device.conf](device.conf).

| What | Value |
|---|---|
| Board (the tree's `model`) | MUSTANG MP based on LGA |
| SoC | Google Tensor G5 (laguna, `google,lga`): Google's own silicon, the first Tensor not of the Exynos lineage; 2 x Cortex-A520, 5 x Cortex-A725, 1 x Cortex-X4; Imagination PowerVR DXT-48-1536 |
| Compatible | `google,mustang`, `google,lga-mustang`, `google,lga` (the MP overlay, dtbo entry 30, board id 0x70506) |
| RAM | 16 GiB: 8 x 2 GiB from 0x80000000 to 0xbffffffff (the phone's live tree: /memory@80000000 ... /memory@b80000000) |
| Storage | UFS on Google's own host (google,ufshc 0x3c400000, behind an SMMUv3), the boot device; LUN 0 (sda) is 62,387,200 blocks of 4096 (238 GiB, 499,097,600 sectors of 512) in **35 partitions** (GPT at LBA 2, usable 6..62,387,194); **userdata** is sda35, LBA 4,597,990..62,387,194 (57,789,205 blocks, 220.4 GiB), with **userdata_exp.ai** (sda34, 8 GiB) just before it |
| Panel | google-mtea, **1344 x 2992 at 60 Hz** (`/chosen/display/panel@0` on the phone: mode `1344x2992@60:60`, brightness 4637, detection_state ok), command mode, behind a VeriSilicon DC9x00 (0xee00000) -- no splash or framebuffer address anywhere in any tree |
| iOS | 27.2 (24B119) for iPhone12,1 (n104ap, A13, arm64e): `fetch-ipsw.sh` |
| Base kernel | [Martinvlba/hakios-xnu-kernel](https://github.com/Martinvlba/hakios-xnu-kernel), branch `akita-port` (iOS 27) |

## Pixel 10 Pro XL vs Pixel 9a: what was changed

Not a board change this time, a **SoC change to Google's own silicon**: the Pixel 9a's port could lean on zuma's
drivers at zuma's addresses (zumapro kept them all); laguna keeps **nothing** -- no compatible, no address, no
power manager. `soc/lga.addrs`, read from this phone's own tree, against the tegu port's `zumapro.addrs` (in the Pixel 9a's repository) is the whole story:

| Part | Pixel 9a (tegu, zumapro) | Pixel 10 Pro XL (mustang, laguna) | In this port |
|---|---|---|---|
| CPU | 8 cores (4 x A520, 3 x A720, X4) | **8 cores (2 x A520, 5 x A725, X4)**, MPIDR Aff1 | `CONFIG_CPUS=8`; xnuloader/lga.patch: `small_cores` 0x03 (0x0f on tegu) |
| GIC | 0x10400000 / redistributors 0x10440000 | **0x05880000 / 0x05900000**, GICv4 frames of 256 KB | platform mustang (xnuloader/lga.patch) |
| Watchdogs | Samsung's, 0x10060000/0x10070000 (WTCON +0) | **Google's own, 0x200c4000/0x200c5000** (id +0x00, control +0x08, key 0x00C0FFEE at +0x10) | `u-boot/.../hakios_lga.c`: both stopped, **none fed** (a hung run ends with the power button) |
| Power manager | ACPM (mailbox 0x15110000, SRAM 0x15700000) | **the CPM, by MBA mailbox 0x5260000/0x5261000** | no PMIC access anywhere yet (no touch power-up in U-Boot) |
| Display | DECON0 0x19470000, splash at 0xfac00000 | **VeriSilicon DC9x00 0xee00000; no splash address anywhere** | the framebuffer read out of the bootloader's layer at runtime (`hakios_lga.c`), a placeholder in `lga-mustang.dts` |
| Touch | Synaptics S3908, HSI0 USI2 SPI, power via ACPM LDOs | **Synaptics TCM, lsion SPI 20 (spi@db31000)**, reset a DA9188 GPIO | the kernel driver waits (bus and pins to move); nothing powers it in U-Boot |
| USB | DWC3 0x11210000, eUSB2 0x11110000 | **DWC3 0xc400000**, Google's PHY 0xc410000, TI TUSB2E11 on I2C | kernel driver left out until moved |
| Storage | UFS 0x13200000, zuma's CAL brought it up | **google,ufshc 0x3c400000** (HCI + vendor top + PHY SRAM, behind an SMMU) | read-only look (`lga ufs`); **no bring-up: iOS cannot run from the flash yet** |
| GPU | Mali-G715 at 0x1F000000 | **PowerVR DXT-48-1536** (rgx 0x34f00000), firmware via Trusty | no driver (another family altogether) |
| Modem | Exynos 5300 on PCIe | **Exynos 5400 (s5400)** on pcie@c500000 | off; behind the missing PCIe host driver |
| PMIC / battery | S2MPG14/15 via ACPM; MAX77779 on I2C | **DA9188/DA9189 via the CPM; MAX77779 on SPMI** | no reader |
| Timer | 24.576 MHz (in the tree) | **no clock-frequency in any tree**; CNTFRQ_EL0 the firmware's (38.4 MHz inferred) | U-Boot's DTS says 38400000; the loader's `CNTFRQ=` line settles it |
| pstore | ramoops 0xfd3ff000, bootloader log 0xfd800000 | **ramoops 0x95200000** (console 2 MiB + pmsg 2 MiB), bootloader log 0x95600000 | `hakios_lga.c`, `hakios-mustang.env` |

The one thing the two phones share exactly is the boot image: header version 4, the kernel in LZ4, boot_b 64 MiB,
an AVB footer needed even unlocked, no ramdisk in boot -- `u-boot/boot-image` is tegu's in substance.

## Before the first boot

1. **The bootloader unlocked** -- today the phone says `ro.boot.flash.locked=1` (verified boot green), so
   `fastboot boot` is refused. `fastboot flashing unlock` erases the phone: a second phone, or a deliberate wipe.
   `fastboot getvar unlocked` is what counts.
2. **This phone's own facts** -- already pulled on 2026-12-27 into `boot-info/` (kept out of git: they carry the
   phone's identifiers), and `tools/mustang_install.py`'s constants come from them:
   ```sh
   devices/mustang/pull-boot-info.sh     # boot-info/: fdt.dtb, gpt-sda-head/-tail.bin, boot heads, props, iomem
   cp devices/mustang/boot-info/fdt.dtb devices/mustang/prebuilt/device-tree.dtb
   devices/mustang/soc/lga-addrs.py devices/mustang/boot-info/fdt.dtb   # what soc/lga.addrs was generated from
   python3 devices/mustang/tests/install-tools-test.py devices/mustang/boot-info/gpt-sda-head.bin
   ```
   (`tests/install-tools-test.py` holds the storage constants against LUN 0's real table: all pass, 2026-12-27.)
3. **Firmware** (never committed): `devices/mustang/pull-firmware.sh` -- its list is the tree's guess, to be
   corrected against the phone (rgx.fw.signed, synaptics.img, aoc.bin, the bcmdhd files).

## First boot

The kernel tree: `Martinvlba/hakios-xnu-kernel` at `akita-port`, with this repository as `devices/mustang`, and
`uefi/` at oosexgang/hakios-uefi's main with the commit of its pull request 2 on top (`hakios load` finds the
container behind U-Boot, as a boot image of header version 4 needs): `git -C uefi am
devices/mustang/u-boot/hakios-uefi-load-behind-kernel.patch`. The kernel tree's README has the toolchain notes.

```sh
git clone -b akita-port https://github.com/Martinvlba/hakios-xnu-kernel && cd hakios-xnu-kernel
git clone https://github.com/alex193a/hackios-devices-mustang devices/mustang
git clone https://github.com/oosexgang/hakios-uefi uefi && git -C uefi am ../devices/mustang/u-boot/hakios-uefi-load-behind-kernel.patch
make kernel                                             # or: make DEVICE=mustang mustang_defconfig first
FIRST_ARGS="cpus=1" devices/mustang/mk-first-boot.sh    # build/mustang/hakios-mustang.img
adb reboot bootloader
fastboot boot build/mustang/hakios-mustang.img
```

`fastboot boot` runs the image from RAM only. Nothing is flashed, and a restart returns the phone to Android.

**Where to read the run**: the screen may not move at all (the panel is a command-mode one and no splash address
exists on this SoC) -- the one output this phone guarantees is **pstore**: every line, from U-Boot's banner on,
into Android's ramoops console zone, read back in Android (root) with `devices/mustang/pull-log.sh`. If the screen
does move, it is U-Boot drawing on the layer the bootloader left (read out of the DC9x00 before U-Boot relocates).

| Seen | Not seen: look at |
|---|---|
| the ramoops mark `===== HakiOS U-Boot on lga` in `console-ramoops-0` | nothing at all: the image (the AVB footer), then the ramoops address (0x95200000) |
| `lga wdt: ... stopped`, `lga dpu: ...`, `lga ufs: ...` | the corresponding block in `hakios_lga.c` and `soc/lga.addrs` |
| `== XNULOADER v3 ==`, `platform mustang` | `platform qemu-virt`: lga.patch is not in the loader (it is not optional) |
| `CNTFRQ=38400000` | another number: `u-boot/files/.../lga-mustang.dts`'s timer node and the defconfig's `CONFIG_COUNTER_FREQUENCY` |
| `jumping to ...`, the kernel's lines, `Hello from user space on Darwin!` | the log in pstore: `devices/mustang/pull-log.sh` in Android |

Then one core at a time to eight (`cpus=8`), and the parts one at a time -- each of them a driver to write or move
first (drivers/README.md): none is built into this kernel but Trusty's door, PSCI and Darwin's battery service.

## iOS 27.2 from the iPhone 11

```sh
devices/mustang/fetch-ipsw.sh               # Apple's iPhone12,1_27.2_24B119_Restore.ipsw, SHA-256 checked; patches sysimage/unpack.sh
sysimage/unpack.sh ~/ipsw/iPhone12,1_27.2_24B119_Restore.ipsw
xnuloader/mkidentity.sh ~/ipsw/iPhone12,1_27.2_24B119_Restore.ipsw      # n104ap: launchd's hardware target
```

**iOS cannot run from this phone's flash yet**: laguna's UFS host has no driver here (zuma's CAL is not this
controller's), so the flash-root route (tegu's phase 4) waits, and with it [INSTALL-PLAN.md](INSTALL-PLAN.md)'s
destructive steps -- none of which is possible until the storage is read. The plan is kept, its facts half filled.

## Configuration

```
configs/mustang_defconfig      #include common_defconfig / lga.config / mustang.config
configs/mustang.config         CONFIG_DEVICE="mustang", every phone driver left out, and why, line by line
soc/                           the lga layer: soc.conf, configs/lga.config, lga.addrs (from the phone's own tree), lga-addrs.py
u-boot/                        HakiOS's U-Boot for the Pixel 10 Pro XL: lga-mustang.dts, hakios-mustang.env, hakios_lga.c, laguna.patch, boot-image
xnuloader/lga.patch            the loader's platform mustang (laguna's GIC, cores, timer), applied by mk-first-boot.sh
sysimage/ios27.2-n104ap.patch  sysimage/unpack.sh knows iOS 27.2 24B119 for the iPhone 11, applied by fetch-ipsw.sh
```

`tools/hakios-device.py check mustang` passes (2026-12-27).
