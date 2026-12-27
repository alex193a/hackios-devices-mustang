<!-- SPDX-License-Identifier: MIT-0 -->
# The Pixel 10 Pro XL's (mustang's) own device tree: what its stock tree says

Read from the phone's live `/sys/firmware/fdt` (Android 17, build CP4A.261205.008.B3, boot loader
deepspace-17.4-16433848, slot `_b`, pulled 2026-12-27) and cross-checked against Google's factory image
mustang-cp3a.261005.005 (base DTB LGA B0 with the mustang MP overlay merged, dtbo entry 30, board id 0x70506).
The SoC's shared facts are in `socs/lga/README.md`; this file is what is true of this phone in particular.

| | |
|---|---|
| Model | MUSTANG MP based on LGA |
| Compatible | `google,lga-mustang`, `google,lga` |
| RAM | 16 GiB: eight 2 GiB banks (`memory@80000000` ... `memory@b80000000`), filled by ABL |
| Keys | `gpio_keys` on `cpm_pinctrl@5280000`: volume down pad 0x33, volume up 0x34, power 0x30, active low |
| Panel | DSI0 (`gs-dsi0-connector`), `google,gs-mtea` (label `google-mtea`); live `/chosen/display/panel@0`: mode `1344x2992@60:60`, brightness 4637, panel_rev 0x05010000, panel_id 0x40a1a00a |
| Touch | `touchscreen@0` on lsion SPI 20 (`spi@db31000`), `synaptics,tcm-spi`, avdd/vdd supplies, reset gpio (PMIC pad 0x11 indexed), irq gpio (aoc pad 0x41), firmware `synaptics.img`, SPI mode 0 |
| Display controller | VeriSilicon DC9x00 at `sswrp_dpu` 0xee00000 (+0x200000), same as every lga |
| GPU | `google,lga-gpu` / `img,gpu` 0x34800000 (Rogue registers 0x34f00000), firmware reserved at 0xb9f00000 |
| Haptics | `cs40l27b@43` on lsioe I2C 10 (`cirrus,cs40l27b`, dev-name `cs40l26a`, f0 0x208000, redc 0x68000) |
| GNSS | `gnss@0` on lsios SPI 6 (`samsung,gnss-spi`) |
| Modem | `cpif` (`samsung,exynos-cp`, `mif,name = "s5400"`) on PCIe channel 0, `pcie@c500000`; shared memory `samsung,exynos-cp-shmem` |
| Charger / gauge | MAX77779 on SPMI (`spmi@53f1000`, behind its i2cm bridge), read only |
| Reserved memory | all fixed-address `reserved-memory` nodes of this tree (see `xnuloader/platforms/mustang.c` keep-out) + ABL's `pkvm_guest_firmware` 0x8af00000, `sec_dram` 0xf7000000, `bl31_dram` 0xffe00000 |
| Always-on core | `aoc@9000000` (`google,aoc`): `aoc-board-cfg = "MT5"`, `aoc-board-id = <0x70503>`, `aoc-board-rev = <0x10000>`, `gnss-type = <2>`, `sensor_1v8`/`sensor_3v3` supplies |

## Keys

`gpio_keys` on `cpm_pinctrl@5280000` (`google,lga-cpm-pinctrl`, pads of 0x1000): volume down 0x33, volume up
0x34, power 0x30, active low -- the same three pads as the Pixel 10 (frankel), which is why the shim's chooser
uses the same row values for mustang (`socs/lga/shim/chooser/board.c`).

## Touch

The Pixel 10 Pro XL's touch controller is a Synaptics TCM on lsion SPI 20 (`spi@db31000`), `synaptics,tcm-spi`,
with its reset on a DA9188 GPIO, an interrupt on aoc pad 0x41, and avdd/vdd rails behind the CPM. That is
**not** the Pixel 10's chip: a frankel has a FocalTech FT3683U on the same bus (`focaltech,ts`), for which the
lga touch driver in scion-kernel (`hakios.lga_touch.c`) was written. The protocol the Synaptics uses
(TouchComm v1) is the one the Pixel 9a's rewritten driver in `3kierz/hackios-devices-tegu` speaks; a driver
for this phone is to be written (the bus, the pin controller and the supplies are lga's, already in
scion-kernel).

## Panel

`google,gs-mtea` on DSI0, command mode, 1344 x 2992, 60 Hz in the live tree (the phone reports mode
`1344x2992@60:60`, brightness 4637). The lga panel tables in scion-kernel (`hakios.gs_panels.h`) now carry
`mtea` beside the Pixel 10's `flea` (1080 x 2424) and `fleb` (from Google's `panel-gs-bmea.c`, which holds the
MTEA facts beside BZEA): timings 88/24/44 and 12/4/22, DSC 672 x 34 in two slices, 128 bpp, DSI 1368/1346
Mbps, 4 lanes, brightness 492..13418 normal and 13419..16383 HBM (late), sleep/wake. Its 60/120 Hz switch in
Google's driver is a long B0/B9/BD feature sequence (`bmea_set_panel_feat`); the lga driver now sends the DVT1
and later sequence transcribed from `panel-gs-bmea.c` (unlock, TE setting, early exit, frequency, update, lock),
and refuses the prototypes.

## Memory and storage

Eight 2 GiB banks from 0x80000000; XNU's window is the high bank (0x880000000 and up). Every fixed reserved
region of the live tree is in the loader's keep-out list (`xnuloader/platforms/mustang.c`, from the live
`fdt.dtb`), including the three ABL adds (pkvm guest firmware, sec DRAM, BL31 DRAM).

UFS: `google,ufshc` 0x3c400000, behind an SMMUv3, the boot device. LUN 0's own table was read from the phone
(`pull-boot-info.sh`): 62,387,200 blocks of 4096, 35 partitions, `userdata` sda35 LBA 4,597,990..62,387,194
and `userdata_exp.ai` sda34 (8 GiB) before it; `tools/mustang_install.py` holds the constants.

## Cameras

The four lwis camera nodes of the live tree (the common lga camera table is the Pixel 10's and names other sensors). The
camera library (`liblyric_hwl.so`) gives their register widths and numbers: boitata `0x08ef` at `0x0000` (16-bit),
all three taotie `0x08, 0x58` at `0x0016`/`0x0017` (8-bit values):

| Camera | node-name | Bus | Address | Notes |
|---|---|---|---|---|
| main | `sensor-boitata` | I3C `i3c-master@3bf11000` (bus 1, reg `0x3bf14000`) | 0x3d | 16-bit registers, ID 0x08ef at 0x0000; reset `lsios` pad 13; MCLK2 (`lsios_mclk2_clk`); `ois_enable` DA9188 pad 1; `gpio4` supply; `lwis,power-up-to-suspend`; resume reset 7000 us; `i3c-dcr=0x82` |
| front | `sensor-taotie-front` | I2C 8 (`i2c@3a311000`) | 0x1a | 8-bit registers, ID 0x08,0x58 at 0x0016/0x0017; reset `lsioe` pad 6; MCLK3 |
| ultra-wide | `sensor-taotie-uw` | I2C 13 (`i2c@3a361000`) | 0x1a | 8-bit registers, ID 0x08,0x58 at 0x0016/0x0017; reset `lsioe` pad 10; MCLK1; `gpio4` supply; `lwis,power-up-to-suspend`; resume reset 5000 us |
| telephoto | `sensor-taotie-tele` | I2C 3 (`i2c@3bf31000`) | 0x33 | 8-bit registers, ID 0x08,0x58 at 0x0016/0x0017; reset `lsios` pad 21; MCLK6; OIS reset `lsios` pad 30; `gpio3` supply; `lwis,power-up-to-suspend`; resume reset 5000 us |

Power: an SLG51002 at I2C 7 0x75 (pad 8) has LDO 1..8 at 2850/2850/2900/2900/2850/1150/1150/1150 mV
(ldo1..5 1200 mV base step 10, ldo6..8 400 mV base step 5) and GPIO 3/4 as switches at registers 0x1712/0x1713;
PP3200_CAM_BB (RT6160, pad 9), PP1350_CAM (pad 15), PP2200_RCAM_ANA (pad 2), PP0950_RCAM (pad 5), L22S_CAMIO 1.85 V (LDO 22S).
Each module's power sequence lists its rails, pads and delays (module_power_seq@0 main, @2 ultra-wide, @3 telephoto, @4 front).

Lenses: the camera library names the same families and addresses as the Pixel 10's: main `ois-djinn` is LC8981-family
(bus 1, 0x24), telephoto `ois-humbaba` SEM121-family (bus 3, 0x61), front `act-cornerfolk-taotie-front` AK73-family (bus 8,
0x0c) with its EEPROM at 0x51; the ultra-wide has an extra actuator `act-cornerfolk-taotie-uw` at bus 13, 0x0f and an
EEPROM at 0x50, and the main EEPROM is at bus 1, 0x24. The stock main sensor and lens are on I3C.

Flash: `flash-lm3644` on I2C bus 7 (`lsioe_cli7_i2c`), 0x63, enable `lsios` pad 22 (the common driver's bus,
address and pad already match).

The sensors' own modes and settings lists were read from the phone's camera library (`liblyric_hwl.so`) by
running its four SensorSettingsV3 provider static initializers in an ARM64 emulator: see
`docs/mustang-camera-modes.md` for the provider/init-list/mode-list offsets, the chosen 4:3 15-30 fps RAW10
mode of each sensor (boitata 4080x3072, frame lines 10928, line pixels 6120, pixel clock 2007040 kHz; taotie
front 3840x2736 / 3900 / 7500 / 878180 kHz; uw 4032x3024 / 3900 / 7500 / 878180 kHz; tele 4032x3024 / 3882 /
7500 / 877360 kHz), the first/last pairs and lengths of their long lists, and that all four are C-PHY 3-trio
sensors (boitata ~2720 Msym/s, taotie 1962 Msym/s). The scion driver now carries these mustang modes and their init/mode lists
(`lga_cam_mode_for(cam, mustang)`, table probes for duplicate-looking lists, 8-bit pair writes for taotie); the C-PHY
PHY settings for those two symbol rates remain to be extracted, and the link numbers/exposure limits/gaps still use the
Pixel 10's values.

## PCIe ports

Both `google,lga-pcie` ports at the same addresses as every lga; this phone's own tree:
- port 0 (modem, `pcie@c500000`): 1 lane, max-link-speed 4, 0x51 receive credits, PERST# `hsion` pad 2.
- port 1 (Wi-Fi, `pcie@3c500000`): 1 lane, **max-link-speed 3**, **0x51 receive credits** (the Pixel 10 overlay
  gives 2 and 0x49), `google,skip-link-equalization`, PERST# `hsios` pad 11, regulator enable `hsios` pad 13
  (`wl_reg_on`), aux clock 0x10, PHY firmware clock; `android,bcmdhd_wlan` with `ch-num = 1`.

## Always-on core

`aoc@9000000` (`google,aoc`, memory at 0x8d200000) is told the board's numbers at start: this phone's own tree has
`aoc-board-cfg = "MT5"`, `aoc-board-id = <0x70503>` and `aoc-board-rev = <0x10000>` (the Pixel 10's is 0x70303). The
kernel's AoC parameters (`hakios.aoc_params.h`, key 0x1001/0x1002) take them from the loader's board name
(`lga_board_aoc()`: mustang 0x70503, frankel 0x70303, revision 0x10000 both; in `patches/scion-kernel-mustang.patch`).

## Modem, Wi-Fi and Bluetooth

The modem is a Samsung S5400 (`mif,name = "s5400"`, `samsung,exynos-cp`) on PCIe channel 0 (`pcie@c500000`),
with its shared-memory node; the same lga modem driver (s5400) covers it.

Wi-Fi: a Broadcom chip on PCIe port 1 (`pcie@3c500000`); the phone's tree names its glue
(`android,bcmdhd_wlan`) and pins but not the chip model. Bluetooth: the same chip's other half on a UART
(`goog,nitrous`). The lga drivers were written from the Pixel 10's tree (BCM4383); this phone's chip and
firmware files are to be read before the driver is tried on it.

## Still to read from the phone

- the Wi-Fi chip's PCI id and its firmware/calibration file names;
- which UART Bluetooth uses and its firmware file;
- whether the camera, audio and sensor blocks of the Pixel 10 Pro XL match the lga drivers' tables.

## Sensors

From the phone's own sensor registry (`/vendor/etc/sensors/registry/mustang_common.reg` in the vendor image): the same
four chips the lga sensor driver was written for are listed (ICM-45631 accelerometer/gyroscope, MMC5616WA compass,
SPL07003 barometer, TMD3743 light/proximity), on buses i2c2, i3c0/i3c4 and spi3. In addition the registry has a VD6282
spectral/flicker sensor and an MLX90632 FIR temperature sensor, which scion's lga sensor driver does not read.

## Wi-Fi and Bluetooth

`vendor_dlkm/etc/init.insmod.mustang.cfg` loads `bcmdhd4390.ko` (the Pixel 10 loads `bcmdhd4383.ko`). Its PCI table is
14e4:4390 (BCM4390), and `/vendor/firmware` has revision b1's files: `fw_bcmdhd.bin_4390_b1` (2,525,684 bytes),
`bcmdhd.cal_4390_b1` (22,335), `bcmdhd_clm.blob_4390_b1` (27,996), `bcmdhd_txcap.blob_4390_b1` (2,883). The PCIe port is
port 1 with generation 3 and 0x51 receive credits (see above). Bluetooth is the BCM4390's other half on the same UART
(0x3a352000, LSIO_E CLI12, 2 words / pads as every lga) and the same DA9188 lines (pads 19/20 virtual, wire 38/39,
`da9188_vgpio` `VBR_ON_IN`/`VBR_ON_LE`); its patch is `/vendor/firmware/brcm/BCM.hcd` (824,184 bytes in
CP4A.261205.008.B3). The phone-side files/IDs/chip name are in scion (`hakios.bcm4390.h`); the shared brcmfmac chip
tables still need BCM4390's chip ID 0x4390, RAM base and power-domain entries.
