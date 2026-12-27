# The zuma drivers, and why none of them is built for the Pixel 10 Pro XL

Every file here is the Pixel 9a port's (3kierz/hackios-devices-tegu, 2026-12-23), unchanged: the zuma family's
drivers (`hakios.akita_*`, the name the base kernel knows them by). Their comments record where their numbers came
from on the Pixel 8, 8a and 9a, and say so; they have not been rewritten for the Pixel 10 Pro XL -- and on this
phone they cannot simply be "tried", the way the Pixel 9a could try zuma's at zuma's addresses.

The Tensor G5 (laguna) is Google's own silicon, the first Tensor not of the Samsung Exynos lineage: **no block of
it sits where zuma or zumapro had one, and the power manager is another thing altogether** (the CPM, by mailbox:
no ACPM). `soc/lga.addrs`, made from this phone's own device tree, against the tegu port's `zumapro.addrs` is the
whole story. What the Pixel 10 Pro XL shares with them, from its own tree (Google's factory image
cp3a.261005.005 with the mustang MP overlay merged, 2026-12-27):

| Driver | what this phone has instead | In `configs/mustang.config` |
|---|---|---|
| usb, usbmux, ptp | a DWC3 at **0xc400000** (zuma: 0x11210000) with Google's own PHY (google,usb_phy-lga at 0xc410000) and a TI TUSB2E11 repeater on lsioe I2C | left out: the addresses and PHY steps to move first |
| keys | the pads 0x30/0x33/0x34 of **cpm_pinctrl@5280000** (zuma: gpa4/gpa6 of the alive bank at 0x154D0000) | left out: a cpm_pinctrl reader to write |
| acpm, thermal, dvfs, mct, rtc | **no ACPM**: the CPM, Google's power manager, by mailbox (google,mba-ctrl 0x5260000/0x5261000); PMICs a DA9188 and a DA9189; the arch timer, not an MCT | left out: nothing of the protocol carries |
| gpu (Mali) | an **Imagination PowerVR DXT-48-1536** (rgx at 0x34f00000), firmware rgx.fw.signed by way of Trusty | left out: another driver altogether |
| display | not DECON/DSIM: a **VeriSilicon DC9x00** at 0xee00000 (sswrp_dpu@ec00000 + 0x200000) with Synopsys DSI hosts; the panel google-mtea, 1344 x 2992, command mode | left out: a driver to write (U-Boot reads the bootloader's layer out of it: `u-boot/.../hakios_lga.c`) |
| wifi, bluetooth | a Broadcom chip on **pcie@3c500000** behind Google's own PCIe host (google,lga-pcie) | left out: no host driver yet |
| modem | an **Exynos 5400** (s5400) on pcie@c500000, Samsung's shared-memory protocol | left out: behind the same host driver |
| aoc, trusty | the always-on core is here (aoc@9000000, memory at 0x8d200000); Trusty is described (android,trusty-smc-v1) and starts the GPU's firmware | trusty built, off; aoc left out |
| touch | a **Synaptics TCM** on lsion SPI 20 (spi@db31000): the same TouchComm protocol the Pixel 9a's rewritten driver speaks (touchscreen=2) | left out: the bus, the pins and the supplies are all other ones |
| battery, charger | a **MAX77779 on SPMI** (spmi@53f1000, behind a max77779i2cm bridge), not on an I2C the reader drives | left out: another transport to write |
| haptic | a **CS40L27B** on lsioe I2C 10 (0x43): the driver's chip family at another bus | left out until moved |
| torch | the flash's LM3644 on I2C bus 7 | left out until moved |
| camera, gnss | other sensors; GNSS a Samsung KEPLER on a SPI of its own | left out |

A driver that programs a USI's clocks or talks to a power manager writes zuma's CMU and ACPM: on laguna both are
other things, so "moved to its Pixel 10 Pro XL bus" means a driver of its own, written from this phone's tree and
Google's kernel for it, not an address swapped.
