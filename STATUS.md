# Pixel 10 Pro XL (mustang): status and the phone's facts

HakiOS (the iOS 27.2 user space of the iPhone 11, 24B119, n104ap, arm64e, on XNU) on the Google Pixel 10 Pro XL
(Google Tensor G5 "laguna", Imagination PowerVR DXT-48-1536). Last update: 2026-12-27.

**Nothing has run on a Pixel 10 Pro XL. The phone was read in Android on 2026-12-27** (build
CP4A.261205.008.B3, bootloader deepspace-17.4-16433848, slot `_b`, Android 17, security patch 2026-12-01,
`ro.boot.flash.locked=1` -- the bootloader is **locked**): `pull-boot-info.sh` pulled its own `/sys/firmware/fdt`,
LUN 0's GPT and `/proc/iomem` into `boot-info/` (kept out of git).

**Route (2026-12-27): Scion base.** The port started on the HakiOS U-Boot route (tegu's device repository ported
to laguna; commits up to `62ca954`). It now uses Scion's base: [Scion-Project/scion-kernel] with
[Scion-Project/scion-soc-lga] (`socs/lga`: the Tensor G5's drivers, `socs/lga/configs/lga.config`, the boot
shim `socs/lga/shim`) and this repository as `devices/mustang`. The U-Boot board files, the lga address layer
and the loader patch of the earlier route are in git history, not in the tree: the SoC layer is `socs/lga`'s now.
The kernel-side mustang changes (loader platform `mustang`, `mkxnuimg.py` target, the board check, the `google,mtea`
panel, `LGA_TOUCH_BUS` needing only `LGA_AOC`, the AoC firmware told this phone's board id 0x70503, the Wi-Fi PCIe
port given generation 3 and 0x51 credits, the shim chooser row) are in `patches/`.

## 2026-12-27, the phone's own facts (read in Android, read only)

- **The device tree** (`/sys/firmware/fdt`, ~900 KB): root compatible `google,lga-mustang`, `google,lga`; model
  "MUSTANG MP based on LGA"; eight `/memory@...` nodes of 2 GiB each (0x80000000, 0x880000000, 0x900000000,
  0x980000000, 0xa00000000, 0xa80000000, 0xb00000000, 0xb80000000); the GIC (dist 0x05880000, redistributors
  0x05900000 + 2 MB, GICv4 frames), the watchdogs (google,wdt 0x200c4000/0x200c5000), the UFS host
  (google,ufshc 0x3c400000), the DC9x00 (0xee00000), the CPM mailbox (0x5260000/0x5261000) and every other
  address as the factory tree gave them; ABL adds three reserved regions the factory tree lacks:
  **pkvm_guest_firmware** 0x8af00000 (0xb0000), **sec_dram** 0xf7000000 (0x8e00000) and **bl31_dram**
  0xffe00000 (0x127000) -- all in `xnuloader/platforms/mustang.c`'s keep-out list (`patches/`).
- **The panel**, from `/chosen/display/panel@0`: `google-mtea`, mode `1344x2992@60:60`, brightness 4637,
  detection_state ok, panel_rev 0x05010000, panel_id 0x40a1a00a. No framebuffer node anywhere, as expected (the
  framebuffer is found in the DC9x00's enabled layer or given with `scion.fb=`). The panel node in the stock tree
  is `google,gs-mtea` (label `google-mtea`) on DSI0 (`gs-dsi0-connector`), with `reset-gpios`, `tout-gpios`,
  `vddi`/`vci`/`vddd` supplies.
- **The touch screen** (stock tree): `touchscreen@0` on lsion SPI 20 (`spi@db31000`), compatible
  `synaptics,tcm-spi`, `synaptics,avdd-name = "avdd"`, `vdd`, reset gpio `<&pmic 0x11 ...>`, irq gpio
  `<&aoc 0x41 ...>`, firmware name `synaptics.img`, spi mode 0.
- **The keys** (live tree): `gpio_keys` on `cpm_pinctrl@5280000`: volume down pad 0x33, volume up 0x34, power
  0x30, active low -- the same three pads as the Pixel 10.
- **LUN 0's GPT** (head and tail pulled, `dd if=` only): 62,387,200 blocks of 4096 (238 GiB, `blockdev --getsz`
  = 499,097,600 sectors), 35 entries at LBA 2 (128 bytes each), usable 6..62,387,194, backup header at
  62,387,199. The 35 partitions in order: persist, klog, misc, frp, efs, efs_backup, modem_userdata,
  trusty_persist, trusty_userdata, metadata, boot_a, init_boot_a, vendor_boot_a, vendor_kernel_boot_a, dtbo_a,
  vbmeta_a, vbmeta_system_a, vbmeta_vendor_a, pvmfw_a, modem_a, boot_b, init_boot_b, vendor_boot_b,
  vendor_kernel_boot_b, dtbo_b, vbmeta_b, vbmeta_system_b, vbmeta_vendor_b, pvmfw_b, modem_b, super,
  ufs_internal, bl_data, **userdata_exp.ai**, **userdata**. **userdata** = entry 35, LBA
  4,597,990..62,387,194 (57,789,205 blocks = 220.4 GiB = 0x371cb15000 bytes); userdata_exp.ai = entry 34,
  8 GiB, ending the block before it. Next free entry 36 (`tools/mustang_install.py` holds these constants;
  `tests/install-tools-test.py gpt-sda-head.bin` passes on the real table; `tools/carve.py` checked it and made
  the new one on the computer: darwin sda36 as 32 GiB = 53,998,080..62,387,194, userdata 188.45 GiB).
- **`/proc/iomem`**: the System RAM ranges with the carve-outs, as the tree says; `/proc/bldrlog` does not exist.
- **The bootloader is locked** (`ro.boot.flash.locked=1`, `ro.boot.verifiedbootstate=green`): `fastboot boot`
  is refused until `fastboot flashing unlock` -- which erases the phone.

## What the facts were read from (2026-12-27, on the computer)

- **The factory image** `mustang-cp3a.261005.005-factory-099acc44.zip` (11.4 GB, SHA-256 checked): pulled over
  HTTP ranges from dl.google.com; its boot loader image (deepspace-17.4-16119390) holds a packed partition
  table ("FBPT") naming 38 partitions, userdata the last, and `userdata_exp.ai`; the boot chain is boot v4,
  LZ4, no ramdisk; vendor_kernel_boot v4 has the base DTBs (LGA A0 and B0).
- **The December OTA** `mustang-ota-cp4a.261205.008.b3-d0e25231.zip` (3.4 GB): payload.bin unpacked with the
  AOSP update_metadata protobuf; 38 partitions; boot image sizes (boot 64 MiB, init_boot 8 MiB, vendor_boot and
  vendor_kernel_boot 64 MiB, dtbo 16 MiB).
- **The device trees**: the LGA B0 base DTB with the mustang MP overlay (dtbo entry 30, board id 0x70506,
  "MUSTANG MP based on LGA") merged, plus the live phone's `/sys/firmware/fdt` -- every address of
  `socs/lga` and the hardware facts above.
- **Mainline Linux** `arch/arm64/boot/dts/google/lga.dtsi` (merged for 7.4): the SoC's own description
  (compatible, cores, PSCI, timer, GIC).
- **Scion's Tensor G5 layer** (`Scion-Project/scion-soc-lga`, MIT; `Scion-Project/scion-kernel`): the shim, the
  lga drivers and their limits, and the Pixel 10 device repository (MIT-0), read for facts and shape.

## What is written and checked on the computer

- `tools/hakios-device.py check mustang` passes (with this repository at `devices/mustang` and `socs/lga` synced).
- `make mustang_defconfig`, `mustang_ufs_defconfig`, `mustang_safe_defconfig`, `mustang_daily_defconfig` all
  build a `.config` with `CONFIG_DEVICE="mustang"` and `hakios-config.py check` passes.
- `xnuloader/platforms/mustang.c`'s keep-out list was checked against every reserved-memory node of the phone's
  live `fdt.dtb` with an address in DRAM: all covered, no overlap, nothing over the payload (0xf0000000) or
  XNU's high bank (0x880000000).
- `socs/lga/shim`'s tests pass with mustang's chooser row.
- `tests/install-tools-test.py` passes against the phone's own GPT head.

## Next

1. Unlock the bootloader (it erases the phone: `fastboot flashing unlock`), then `pull-firmware.sh` with its
   real list.
2. The Synaptics TCM touch driver is written (`devices/mustang/drivers/input/hakios.mustang_touch.c`,
   `mustang_touch=N`, needs lga_cpm/lga_gpio/lga_spi) but not compiled in a kernel or run on a phone;
   `mustang_ufs.config` builds LGA_TOUCH_BUS for it (the patch relaxes that driver's requirement from
   LGA_TOUCH to LGA_AOC).
3. Build the loader/kernel with the patches, make an image with `mkimage.sh`, run `run.sh`.
4. The `google,mtea` panel is in the panel tables (`patches/scion-kernel-mustang.patch`: 1344 x 2992, DSC,
   brightness 492..13418 normal / 13419..16383 HBM, sleep/wake) and tested on the host; its 60/120 Hz rate
   switch (Google's long feature sequence) is not sent by the lga panel driver yet.
