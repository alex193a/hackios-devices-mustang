<!-- SPDX-License-Identifier: MIT-0 -->
# Google Pixel 10 Pro XL (mustang, Tensor G5): HakiOS on the bare metal

HakiOS (Scion's XNU kernel) on the Pixel 10 Pro XL itself: Google's boot loader starts the Tensor G5's boot
shim (`socs/lga/shim`), the shim starts `xnuloader`, the loader starts XNU. This is a **Scion device repository**
for `devices/mustang`: it was moved from the earlier U-Boot route to Scion's base (`Scion-Project/scion-kernel` +
`scion-soc-lga`'s lga layer and shim) on 2026-12-27, reusing the SoC's drivers that already exist there.

**State: written and checked, never run on a phone.** `device.conf` is the record: nothing is `works`. The phone
was read in Android, read-only, on 2026-12-27 (build CP4A.261205.008.B3, bootloader deepspace-17.4-16433848,
slot `_b`, Android 17): its own `/sys/firmware/fdt`, LUN 0's GPT and `/proc/iomem` are in `boot-info/` (kept out
of git: they carry the phone's identifiers).

**The boot loader is locked** (`ro.boot.flash.locked=1`, verified boot green): `fastboot boot` is refused until
`fastboot flashing unlock`, and unlocking **erases the phone**. Nothing in this repository talks to a phone unless
a tool is run by hand (`pull-boot-info.sh`, `pull-firmware.sh`); `mkimage.sh` makes a file.

## Before anything: the phone's data

> Testing this needs an **unlocked boot loader, and unlocking a Pixel wipes it**. `fastboot flashing unlock`
> erases all user data. Use a second phone, or back up first and decide on the wipe deliberately (`tools/backup.py`
> copies off the phone what Android lets a rooted shell read; nothing here unlocks, flashes or wipes).
> Re-locking later wipes it again. OEM unlocking must be allowed first (Settings, Developer options).

## How it starts

```
fastboot boot xnu-mustang.img  ->  ABL (Google's)  ->  shim (socs/lga/shim)  ->  xnuloader ("mustang")  ->  XNU (EL1)
                                    boot image v4,      EL2 kept for PSCI;         found by the device       GICv3/v4, the timer,
                                    AVB footer          UEFI services at EL1       tree's compatible        ABL's framebuffer, root in RAM
```

The SoC layer and its shim are [Scion-Project/scion-soc-lga](https://github.com/Scion-Project/scion-soc-lga),
cloned into `socs/lga/` by `tools/hakios-device.py sync lga`. The reference device repository is
[Scion-Project/scion-frankel](https://github.com/Scion-Project/scion-frankel) (Pixel 10); this repository is the
same shape with this phone's differences.

## Files

| File | What |
|---|---|
| `device.conf` | the phone, and how far each part works (`status` lines) |
| `configs/mustang_defconfig` | `#include common_defconfig`, `lga.config`, `mustang.config`: `make mustang_defconfig` |
| `configs/mustang.config` | this phone's own: drivers in or out, arguments, `CONFIG_DEVICE="mustang"` |
| `configs/mustang_ufs.config`, `mustang_ufs_defconfig` | the same with the kernel's own UFS driver for Google's host, **read only**, and what reads firmware from `/vendor`: `make mustang_ufs_defconfig` |
| `configs/boot_safe.config`, `boot_daily.config` | the two boot profiles: arguments only (`mkimage.sh -p safe`, or `make mustang_safe_defconfig`) |
| `mkimage.sh` | the boot image for one run (`-I` iOS 27, `-p` a boot profile, `-R` where iOS's root is, `-U STEP` the UFS route, `-C` eight cores, ...) |
| `audit-image.py` | refuses an image with a write path to storage, or more than two cores without `lga_thermal=2`; `--ufs-ro` checks the read-only UFS route |
| `run.sh` | sends one image with `fastboot boot`, waits for Android, reads the run's console out of pstore (or a bug report) |
| `first-images.sh`, `FIRST-TEST.md`, `SECOND-TEST.md` | the first evenings' images and what each asks |
| `pull-boot-info.sh` | pulls the phone's own FDT, GPT, `iomem`, props into `boot-info/` (read only) |
| `pull-firmware.sh` | pulls `/vendor/firmware` off the phone into `fw-*/` (never committed) |
| `fetch-ipsw.sh`, `sysimage/ios27.2-n104ap.patch` | downloads the iPhone 11's iOS 27.2 (24B119) IPSW and teaches the kernel tree's `sysimage/unpack.sh` that build |
| `docs/drivers.md` | every lga driver: the setting that builds it, the arguments of its first look and of daily use |
| `docs/stock-device-tree-facts.md` | the Pixel 10 Pro XL's own hardware facts, from its live device tree |
| `STATUS.md` | the phone's facts, what was read and where it came from (2026-12-27) |
| `drivers/input/` | the phone's own Synaptics TCM touch driver (`hakios.mustang_touch.c`, `mustang_touch=N`) |
| `tools/` | the backup, carve and iOS tools of the earlier port; still useful for the phone's storage facts (`tests/install-tools-test.py` passes on the real GPT) |
| `patches/scion-kernel-mustang.patch` | the kernel-side mustang support (loader platform `mustang`, `mkxnuimg` target, board check, the `google,mtea` panel in the lga panel tables and test (brightness, sleep/wake and its long 60/120 Hz feature sequences for DVT1+), `LGA_TOUCH_BUS` needing `LGA_AOC` alone so the phone's touch driver can use it, the AoC firmware told this phone's board id 0x70503, its Wi-Fi port given generation 3 and 0x51 credits, the mustang camera table and SLG51002/OIS rail support, the BCM4390 phone-side files/identity and brcmfmac `bcm4390` patch/build), applied to scion-kernel |
| `patches/scion-soc-lga-mustang.patch` | the shim chooser's row for mustang's key pads, applied to socs/lga |

## The hardware

The SoC's facts (cores, GICv3/v4, timer, UART, watchdogs, DC9x00, UFS, CPM, PMIC) are in the SoC repository's
table (`socs/lga/README.md`). This phone's own:

| What | Value | Source |
|---|---|---|
| Codename | `mustang` = Pixel 10 Pro XL; compatible `"google,lga-mustang", "google,lga"` | the phone's live `/sys/firmware/fdt`; mainline `lga-mustang.dts` |
| RAM | 16 GiB in eight 2 GiB banks (0x80000000, 0x880000000 ... 0xb80000000), filled in by ABL | live FDT |
| Panel | `google,mtea`, **1344 x 2992**, command mode, 60 Hz (brightness 4637, panel_rev 0x05010000, panel_id 0x40a1a00a) | live `/chosen/display/panel@0` |
| Touch | a Synaptics TCM on lsion SPI 20 (`spi@db31000`, `synaptics,tcm-spi`), reset on DA9188 GPIO, supplies behind CPM | live FDT (stock tree) |
| Keys | power 0x30, volume down 0x33, volume up 0x34 on `cpm_pinctrl@5280000` (active low) | live FDT `gpio_keys` |
| Watchdogs | `google,wdt` 0x200c4000 / 0x200c5000 (stopped by the shim) | live FDT |
| Storage | `google,ufshc` 0x3c400000; LUN 0: 62,387,200 x 4096 blocks, 35 partitions at LBA 2, usable 6..62,387,194; **userdata** sda35 LBA 4,597,990..62,387,194 (220.4 GiB), **userdata_exp.ai** sda34 (8 GiB) before it | `pull-boot-info.sh` (2026-12-27) |
| Reserved memory | all DRAM carve-outs of the live tree + ABL's `pkvm_guest_firmware` (0x8af00000), `sec_dram` (0xf7000000) and `bl31_dram` (0xffe00000) | live FDT; `xnuloader/platforms/mustang.c` |

**This phone differs from the Pixel 10 (frankel)** where the lga drivers were written for frankel's tree:
the panel (`google-mtea`, 1344 x 2992 -- added to the panel tables beside flea/fleb; its 60/120 Hz switch,
a long B0/B9/BD feature sequence in Google's driver, is sent for DVT1 and later) and the touch controller (Synaptics TCM) instead of
FocalTech FT3683U. The SoC's own blocks (display controller DC9x00, UFS host, USB, CPM, watchdogs, keys) are
the same. The loader's platform is `mustang` (from this phone's own FDT).

## Applying the kernel-side patches

The two patches are for scion-kernel at its current `main` (2026-12-27) and its lga SoC repository:

```sh
git -C scion-kernel apply /path/to/hackios-devices-mustang/patches/scion-kernel-mustang.patch
git -C socs/lga apply /path/to/hackios-devices-mustang/patches/scion-soc-lga-mustang.patch
tools/hakios-device.py sync lga   # before applying the socs/lga patch, if not already there
ln -s /path/to/hackios-devices-mustang scion-kernel/devices/mustang   # or copy it there
tools/hakios-device.py check mustang
make mustang_defconfig
make kernel        # and: make loader; then devices/mustang/mkimage.sh -k hakios-kernel -r root ...
```

(Until `mustang` is in `devices/manifest.conf`, keep the repository at `devices/mustang` as a copy or symlink.)

## What is not done yet

- the Synaptics TCM touch driver is written (`drivers/input/hakios.mustang_touch.c`; not run on a phone);
  the panel's `google,mtea` is in the tables (brightness, sleep/wake, identity) and its 60/120 Hz switch
  is sent for DVT1 and later (the prototypes are refused);
- the Pixel 10 Pro XL's own camera power/ID table is written (host-tested, not run); its camera modes and settings tables are still the Pixel 10's, while its lens/OIS families and addresses match the Pixel 10's (an extra UW actuator is not driven); its sensor registry confirms the same four sensor chips (plus two not read); its audio board is not checked against the lga drivers; the BCM4390 has its brcmfmac patch/build variant (not compiled or run yet);
- nothing has run on a phone: the boot loader is locked, and unlocking wipes it.
