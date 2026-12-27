"""What the Pixel 10 Pro XL's install tools share: the facts of this phone's storage, and the kernel tree's own tools.

The tools in the kernel tree (tools/backup-partitions.py, userdata-carve.py, darwin-write.py) were written for the POCO
X5 Pro: their partition lists and darwin's position are that phone's. The Pixel 10 Pro XL's tools in devices/mustang/tools/
load them and give them this phone's facts instead, so that every check and refusal they make stays the tested one.

THE FACTS ARE HALF READ. No phone has been connected: what is known came out of Google's factory image for mustang,
build CP3A.261005.005 (read over HTTP ranges from dl.google.com, 2026-12-27, nothing run on a phone) and its December
OTA (CP4A.261205.008.B3, payload unpacked on the computer):

- the storage is UFS on Google's own host (google,ufshc at 0x3c400000, the boot device: androidboot.boot_devices
  names 3c400000.ufs); LUN 0 (sda) carries the system and the data, and the boot chain sits on the LUNs behind it --
  the same shape as every Pixel since the 6.
- the bootloader's own image carries a packed partition table (an "FBPT" block in bootloader-mustang-deepspace-17.4-
  16119390.img) naming LUN 0's 38 partitions, userdata the last of them: persist, klog, misc, frp, protect_f,
  protect_s, nvram, nvcfg, modem_userdata, trusty_persist, trusty_userdata, metadata, the eleven slotted boot images
  a and b (boot, init_boot, vendor_boot, vendor_kernel_boot, dtbo, vbmeta, vbmeta_system, vbmeta_vendor, pvmfw,
  modem), super, ufs_internal, nvdata, bl_data, userdata_exp.ai (a partition the earlier Pixels do not have), and
  userdata. A rooted phone's report (omamobile's NOTES, community bring-up) calls userdata /dev/sda35 -- whether the
  FBPT's order is the GPT's, and the last four's numbering, is what the phone's own table says (it is the authority:
  carve.py checks the real table against these facts before it does anything).
- the slotted boot images' sizes (the OTA's own manifest, and slot B's partitions as fastboot reads them): boot,
  vendor_boot and vendor_kernel_boot 0x4000000 (64 MiB) each, init_boot 0x800000 (8 MiB), dtbo 0x1000000 (16 MiB).
- userdata's size as fastboot reads it: 0x371cb15000 bytes (220.4 GiB).

NOT READ YET, and left None below until a phone is (devices/mustang/pull-boot-info.sh pulls the real first blocks of
LUN 0, and the tools refuse rather than guess): LUN 0's block count, the GPT's shape (entries, their LBA, the usable
range), userdata's first LBA and entry number, and darwin's entry. The day they are read, this file's constants are
filled in and the tools work as the Pixel 9a's did (its tegu_install.py was filled exactly that way).
"""
import importlib.util
import os
import sys

BS = 4096
LUN0_BLOCKS = None                    # to be read from the phone (pull-boot-info.sh): sda's blocks of 4096
GPT_ENTRIES = None                    # ... the GPT's entry count (the FBPT names 38 partitions on LUN 0)
GPT_ENTRIES_LBA = None                # ... where the entries start (the Pixel 9a's was 2)
GPT_FIRST_USABLE = None               # ... the first usable LBA (the Pixel 9a's was 6)
GPT_LAST_USABLE = None                # ... the last usable one (userdata's own last LBA)
USERDATA_ENTRY = None                 # ... userdata's entry number (a rooted phone's report says /dev/sda35)
USERDATA_FIRST = None                 # ... userdata's first LBA
DARWIN_ENTRY = None                   # sda's next free entry once the table is made longer: to be chosen when the real one is read
GPT_ENTRIES_AFTER = None              # the table made longer (the Pixel 9a's went 34 -> 64): same day
UFS_HOST = '3c400000.ufs'             # sysfs: /sys/class/block/sda/device leads through the UFS controller's node
USERDATA_BYTES = 0x371cb15000         # fastboot getvar partition-size:userdata (the December OTA's phone, 220.4 GiB)
FBPT_NAMES = [                        # LUN 0's 38 partitions as the bootloader's packed table orders them
    'persist', 'klog', 'misc', 'frp', 'protect_f', 'protect_s', 'nvram', 'nvcfg', 'modem_userdata',
    'trusty_persist', 'trusty_userdata', 'metadata', 'boot_a', 'init_boot_a', 'vendor_boot_a',
    'vendor_kernel_boot_a', 'dtbo_a', 'vbmeta_a', 'vbmeta_system_a', 'vbmeta_vendor_a', 'pvmfw_a', 'modem_a',
    'boot_b', 'init_boot_b', 'vendor_boot_b', 'vendor_kernel_boot_b', 'dtbo_b', 'vbmeta_b', 'vbmeta_system_b',
    'vbmeta_vendor_b', 'pvmfw_b', 'modem_b', 'super', 'ufs_internal', 'nvdata', 'bl_data', 'userdata_exp.ai',
    'userdata',
]


def facts_read():
    """Whether the phone's own table has been read into the constants above (the tools refuse until it has)."""
    return None not in (LUN0_BLOCKS, GPT_ENTRIES, GPT_ENTRIES_LBA, GPT_FIRST_USABLE, GPT_LAST_USABLE,
                        USERDATA_ENTRY, USERDATA_FIRST, DARWIN_ENTRY, GPT_ENTRIES_AFTER)


def tree():
    """The kernel tree these tools run in: the first directory up from here (as called, not resolved: devices/mustang is
    a link into the tree) that has tools/userdata-carve.py, or $HAKIOS_TREE."""
    d = os.path.dirname(os.path.abspath(sys.argv[0] if sys.argv and sys.argv[0] else __file__))
    for _ in range(6):
        if os.path.isfile(os.path.join(d, 'tools', 'userdata-carve.py')) and os.path.isdir(os.path.join(d, 'devices')):
            return d
        d = os.path.dirname(d)
    t = os.environ.get('HAKIOS_TREE')
    if t and os.path.isfile(os.path.join(t, 'tools', 'userdata-carve.py')):
        return t
    sys.exit('the kernel tree was not found: run this as devices/mustang/tools/... from it, or set HAKIOS_TREE')


def upstream(name):
    """The kernel tree's tools/NAME.py, loaded as a module (nothing runs: each has a __main__ guard)."""
    path = os.path.join(tree(), 'tools', name + '.py')
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod
