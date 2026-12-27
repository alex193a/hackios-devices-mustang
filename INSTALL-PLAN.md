# Full iOS 27.2 on the Pixel 10 Pro XL: the install plan (kept, and blocked)

Written 2026-12-27, from the Pixel 9a's plan (which was carried out to the end: iOS booting from the Pixel 9a's own
flash). **Nothing in this document can be done to the phone yet, and nothing has been.** Two things block every
destructive phase: laguna's UFS host has no driver here (zuma's CAL is not this controller's), so HakiOS cannot read
the flash at all, and the phone's own GPT has not been read (no phone has been connected: `tools/mustang_install.py`'s
LBA facts are None and the tools refuse rather than guess). The plan is kept so the shape of it is agreed before a
single block is written; each phase ends at a point where you decide whether to go on.

## What changes, in one paragraph

iOS's system is too big for `fastboot boot` (about 10 GB against a 64 MB boot image), so it lives on the phone's own
storage, in a partition of its own (`darwin`) cut from the end of Android's `userdata`. **Cutting it erases everything
in Android's data partition.** Android itself (system, vendor, the bootloader, both slots) is not touched, and the
phone keeps booting Android exactly as now; HakiOS starts only when you `fastboot boot` its image from the computer.

## The facts this rests on (read off the computer, 2026-12-27; the phone's half still to read)

| | |
|---|---|
| Storage | UFS on Google's own host (google,ufshc at 0x3c400000, behind an SMMUv3); LUN 0 (`sda`) carries the system and the data |
| LUN 0's partitions | 38, userdata the last of them (the bootloader's own packed table, read out of its factory image): persist, klog, misc, frp, protect_f/s, nvram, nvcfg, modem_userdata, trusty_persist, trusty_userdata, metadata, the slotted boot images, super, ufs_internal, nvdata, bl_data, **userdata_exp.ai** (a partition the earlier Pixels do not have), userdata |
| `userdata` | `/dev/sda35` by a rooted phone's report; **220.4 GiB** (0x371cb15000, fastboot's own reading); its LBAs not yet read |
| Identity/radio partitions | `persist`, `efs`, `efs_backup`, `modem_userdata`, `trusty_persist`, `trusty_userdata`, `mfg_data`, `fips`, `ufs_internal`: never written |
| Boot chain | The bootloader's own image (deepspace-17.4-16119390) on the LUNs behind sda: never written |
| The iOS | **27.2 (24B119), iPhone12,1 (n104ap)**: the same as the Pixel 9a's (root volume 141-08279-215.dmg.aea 7.99 GB, OS cryptex 141-10128-227 2.42 GB, App cryptex 141-08824-244 17 MB; DeviceTree.n104ap.im4p) |

## What is different from the Pixel 9a's run

| | Pixel 9a | Pixel 10 Pro XL |
|---|---|---|
| Storage read by HakiOS | U-Boot brought zuma's UFS up with Samsung's CAL; the kernel read the flash through the loader (ufs=2) | **no driver**: Google's own host, another controller; the door to every phase below |
| iOS's root | from the flash (darwin, ufs=2) | in RAM or over USB until the host has a driver |
| GPT facts | read off the phone on day one | **None** in `tools/mustang_install.py` until `pull-boot-info.sh` pulls LUN 0's first and last blocks |
| The screen iOS draws | 1080 x 2424, the bootloader's splash | 1344 x 2992 (the iPhone 11's 828 x 1792 at @2x scaled, as the 9a's was); the framebuffer itself a runtime discovery (the DC9x00's layer) |
| userdata's neighbours | userdata the last of 34 | **userdata_exp.ai** sits beside it (the last of 38): the carve's checks take it in |
| U-Boot's UFS writes | allowed only inside darwin from block 4194304 | nothing: no driver, nothing to allow |

## Phase 0: back up (you, then the tools; nothing written to the phone)

1. **Your own data.** After phase 3 it is gone from the phone.
2. **The partitions that cannot be made again** and the tables: `devices/mustang/tools/backup.py OUTDIR
   --with-bootchain` (read only; its plan is checked against this phone's partition names -- the 38 of them are in
   `tools/mustang_install.py` -- and LUN 0's real table once pulled).
3. **A way back that does not need Android:** Google's factory image for your build and `flash-all`.

## Phase 1: the storage driver (the new one, before anything else)

The UFS host Google built: the HCI at 0x3c400000, its own top block (+0x10000: version, card detect), the PHY's SRAM
(+0x300000, a patched image: `google,phy-patching-mode = <2>`), behind an SMMUv3 that the tree says is
identity-mapped for it. U-Boot's `lga ufs` (hakios_lga.c) looks at it as the bootloader leaves it: the host is the
boot device, so ABL has had it up, and whether it leaves it up is the first line of the first run. Two ways: adopt a
left-up host (tegu's `hakios_zuma_ufs.c` adopted one for its writes), or bring it up from cold -- Google's own
sequence, read out of its kernel. Read only first: LUN 0's GPT, the blocks hashed in Android and in U-Boot compared.

## Phase 2: the tools (the phone's half of the facts)

`tools/mustang_install.py` holds this phone's facts; `backup.py`, `carve.py` and `darwin-write.py` are the Pixel 9a's
with them. The day `pull-boot-info.sh` pulls LUN 0's first and last blocks, the constants are filled, and
`tests/install-tools-test.py` runs on the real table as the 9a's did on its own.

## Phase 3: the partition (the one destructive step, your decision)

As the Pixel 9a's: Android's own kernel shrinks the f2fs on userdata online (`tools/f2fs-shrink/`), then
`tools/carve.py --keep-data BACKUPDIR N` makes the table for the shrunk filesystem and its three `dd` commands write
it in the same Android session -- before any restart, since fs_mgr grows userdata's f2fs to its partition at every
boot. The size (32 GiB gave the 9a Apple's volumes below 16 GiB and the data volume from 16 GiB on) is decided the
same way; `userdata_exp.ai` beside userdata is taken into the checks, never written.

## Phase 4: iOS on the partition

As the Pixel 9a's: `fetch-ipsw.sh`, `sysimage/unpack.sh`, `xnuloader/mkidentity.sh`, the user space built with the
same STOCK_DENY list (imagent out -- it spins without an Apple ID; siriactionsd in -- SpringBoard aborted without
it), the root volume and both cryptexes written into darwin with every check `darwin-write.py` makes, and
`FLASH_ROOT=1 ... mk-first-boot.sh` -- the moment the storage driver of phase 1 exists.

## Risks, and what limits each

| Risk | Limited by |
|---|---|
| Losing your data | Phase 0.1; it is lost by design in phase 3 |
| A broken partition table | Backups of LUN 0's first and last blocks; the carve checked on the computer first; only two GPT entries change |
| Writing the wrong place | `darwin-write.py`'s refusals: the partition's number, name, GUIDs, place and size all checked at write time; U-Boot never writes |
| The phone not booting Android | Android's slots, bootloader and system partitions are never written |
| Identity (IMEI, calibration) | Those partitions are never written, and are backed up in phase 0.2 |
| Slot-B fallback corrupting userdata | A community finding on this very phone (the December bring-up): if slot B exhausts its retry-count and the bootloader falls back to stock on slot A, userdata's superblock is lost -- keep backups before any risky slot-B experiment |
| No touch in iOS | USB and the keys; the Synaptics driver (the same TouchComm protocol as the 9a's) once its bus is moved |
