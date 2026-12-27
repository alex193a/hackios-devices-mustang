# Pixel 10 Pro XL (mustang): status

HakiOS (the iOS 27.2 user space of the iPhone 11, 24B119, n104ap, arm64e, on XNU) on the Google Pixel 10 Pro XL
(Google Tensor G5 "laguna", Imagination PowerVR DXT-48-1536). Last update: 2026-12-27.

**Nothing has run on a Pixel 10 Pro XL. No phone has even been connected.** This file is the plan, and every fact
in it read off the computer: Google's factory image for mustang (cp3a.261005.005, pulled over HTTP ranges and
unpacked: the bootloader, the OTA payload's partitions, the base device trees, the mustang MP overlay), its
December OTA (cp4a.261205.008.b3), mainline Linux's lga.dtsi, and the Scion project's Pixel 10 notes. The Pixel
9a's port ([3kierz/hackios-devices-tegu](https://github.com/3kierz/hackios-devices-tegu)) is the ancestor: on it
iOS 27.2 boots from the phone's own flash with display, touch, GPU, USB and Wi-Fi working.

## The SoC change, in one paragraph

The Pixel 9a's port could lean on zuma: zumapro kept zuma's addresses for every block it touched, so a dozen
drivers built for the Pixel 8 "fit as they were". The Tensor G5 (laguna) is Google's own silicon, the first
Tensor not of the Exynos lineage, and **nothing carries over**: the GIC moved (0x10400000 → 0x05880000, the
redistributors GICv4 frames of 256 KB), the watchdogs are Google's own design (not Samsung's WTCON: an id
register, the control at +0x08, a key at +0x10), the power manager is the CPM by mailbox (no ACPM at all), the
display is a VeriSilicon DC9x00 (not DECON) with **no splash address anywhere**, the UFS host is Google's own
(not Samsung's, whose CAL tegu's port used), the GPU is an Imagination (not a Mali), and the cores are 2 + 5 + 1
(tegu's 4 + 3 + 1). So where tegu's first boot had twelve built drivers and a screen from the bootloader, this
port's first boot has the kernel, PSCI, Trusty's door, Darwin's battery service with no reader -- and pstore.

## What the facts were read from (2026-12-27, all on the computer)

- **The factory image** `mustang-cp3a.261005.005-factory-099acc44.zip` (11.4 GB, SHA-256 checked against Google's
  page): pulled over HTTP ranges from dl.google.com, its bootloader image (deepspace-17.4-16119390) unpacked on
  the computer -- inside it a packed partition table ("FBPT") naming LUN 0's 38 partitions, userdata the last of
  them, and `userdata_exp.ai`, a partition the earlier Pixels do not have. The inner image zip's boot chain
  (boot v4, LZ4, no ramdisk; vendor_boot v4 page 2048 with a 16K ramdisk; vendor_kernel_boot v4 with two base
  DTBs, LGA A0 and LGA B0) read the same way.
- **The December OTA** `mustang-ota-cp4a.261205.008.b3-d0e25231.zip` (3.4 GB): its payload.bin unpacked with the
  AOSP update_metadata protobuf (compiled on the fly), the partitions extracted: 38 of them, the slotted boot
  images' sizes as the bootloader's fastboot also reads them (boot 64 MiB, init_boot 8 MiB, vendor_boot and
  vendor_kernel_boot 64 MiB, dtbo 16 MiB).
- **The device trees**: vendor_kernel_boot's two base DTBs split apart, the mustang MP overlay (dtbo entry 30,
  board id 0x70506, "MUSTANG MP based on LGA") merged over the B0 base with fdtoverlay, and decompiled -- every
  fact of soc/lga.addrs, u-boot/.../lga-mustang.dts and device.conf read out of the result (the GIC, the
  watchdogs, the eight memory banks, every fixed-address reserved-memory region, the DC9x00, the touch, the
  battery, the PCIe hosts, the UFS host, the pads of the keys).
- **Mainline Linux** `arch/arm64/boot/dts/google/lga.dtsi` (merged for 7.4): the SoC's own description, written
  by Google -- the compatible strings, the cores, PSCI, the timer, the GIC.
- **Scion's Pixel 10 bring-up** (github.com/Scion-Project/scion-soc-lga, MIT): the boot shim's facts, read for
  the watchdog register layout, the DC9x00 register offsets (Google's driver's), the CNTFRQ question, and the
  keep-out memory list -- each cross-checked against the trees above before it was used.

## The first boot, as planned

One boot image (`mk-first-boot.sh`), `fastboot boot`, nothing flashed. In it: U-Boot (the generic Exynos phone
board with the laguna pieces of `u-boot/.../hakios_lga.c` and `u-boot/laguna.patch` -- the peripheral window
0x04000000..0x40000000, the highest of the eight 2 GiB banks, the framebuffer fixup hooked before relocation),
and the loader with the kernel and `hello` (xnuloader's platform mustang, `xnuloader/lga.patch`).

What is different from every Pixel port before it, and why:

1. **The screen may not move.** No splash address exists on this SoC; the framebuffer is read out of the DC9x00's
   enabled layer at runtime (before U-Boot even relocates), and the panel is a command-mode one that shows only a
   sent frame. The plan's one guaranteed output is **pstore** (the ramoops console zone at 0x95200000, kept
   across a warm restart): every line from U-Boot's banner on, read back with `pull-log.sh`. `hakios_kick=1`
   (UBOOT_ENV) starts a frame at boot for the runs after the first.
2. **No watchdog net.** laguna's watchdogs are Google's own design and nothing feeds one: both are stopped, so a
   hung run is ended with the power button (held until the phone restarts). The log is in pstore either way.
3. **No storage.** Google's UFS host has no driver here (zuma's CAL is not this controller's): the flash-root
   route of tegu's INSTALL-PLAN waits, and with it every destructive step of the install. `lga ufs` looks at the
   host as the bootloader left it (the boot device: ABL has had it up; whether it leaves it up is a first-boot
   line).
4. **One core** (`cpus=1`) to start, as every port's first run; eight is `cpus=8` (the loader orders them by
   distance from the boot core, PSCI CPU_ON by SMC).

Then, one at a time and each a driver first (drivers/README.md): the USB (the DWC3 at 0xc400000 -- the kernel's
driver is zuma's at another address, and with it usbmux, the way in that tegu's iOS runs used), the touch (a
Synaptics TCM again, the same TouchComm protocol, another SPI), the keys (cpm_pinctrl pads), the battery (a
MAX77779 on SPMI), the GPU (an Imagination, through Trusty), the storage (Google's UFS host, adopted as ABL
leaves it or brought up), the modem (an Exynos 5400 behind Google's PCIe host).

## What is written and checked on the computer

- `u-boot/laguna.patch` applies to hakios-uefi's pinned U-Boot (v2026.07) cleanly (generated against it and
  `patch --dry-run`-checked, 2026-12-27); `xnuloader/lga.patch` the same against the akita-port loader.
- `soc/lga-addrs.py` runs on the merged mustang tree and every block it names is found (soc/lga.addrs is its
  output, not a hand-typed list).
- The reserved-memory regions of `u-boot/.../lga-mustang.dts` are the merged tree's, one by one; HakiOS's payload
  (64 MiB at 0xf0000000) sits clear of all of them.
- `tools/hakios-device.py check mustang` passes.

## Next

1. A phone: unlock (it erases it), `pull-boot-info.sh`, `lga-addrs.py` on the live tree, LUN 0's blocks for
   `mustang_install.py`, `pull-firmware.sh` with the real list.
2. `FIRST_ARGS="cpus=1" mk-first-boot.sh`, `fastboot boot`, `pull-log.sh`: the ramoops mark, `lga wdt`/`lga dpu`/
   `lga ufs`'s lines, `platform mustang`, `CNTFRQ=`, `Hello from user space on Darwin!`.
3. The CNTFRQ number into the DTS and the defconfig if it is not 38.4 MHz; the framebuffer's reality against the
   DC9x00 lines (and `hakios_kick=1` if the panel needs a frame started).
4. The USB: the DWC3 moved to 0xc400000 and Google's PHY -- usbmux is the way into everything after that, as
   tegu's runs showed.
5. The storage: Google's UFS host, read only, adopted as ABL leaves it or brought up -- the door to the
   INSTALL-PLAN and iOS from the flash.
