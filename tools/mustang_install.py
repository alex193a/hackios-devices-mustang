"""What the Pixel 10 Pro XL's install tools share: the facts of this phone's storage, and the kernel tree's own tools.

The tools in the kernel tree (tools/backup-partitions.py, userdata-carve.py, darwin-write.py) were written for the POCO
X5 Pro: their partition lists and darwin's position are that phone's. The Pixel 10 Pro XL's tools in devices/mustang/tools/
load them and give them this phone's facts instead, so that every check and refusal they make stays the tested one.

The facts below were read from a Pixel 10 Pro XL in Android (root, 2026-12-27; bootloader deepspace-17.4-16433848, slot
_b, Android 17): LUN 0 (sda) is 499,097,600 sectors of 512 = 62,387,200 blocks of 4096 (238 GiB); its GPT has 35 entries
at LBA 2 (128 bytes each), usable 6..62,387,194, the backup header at LBA 62,387,199; userdata is entry 35 (sda35) from
LBA 4,597,990 to 62,387,194 = 57,789,205 blocks (220.4 GiB, the size fastboot also reads: 0x371cb15000 bytes), the last
partition; userdata_exp.ai (entry 34, 8 GiB) sits just before it -- a partition the earlier Pixels do not have.
devices/mustang/pull-boot-info.sh pulled the table (gpt-sda-head.bin and gpt-sda-tail.bin, 8 KiB each side), and
tests/install-tools-test.py holds these constants against it.

carve.py checks the real table against these facts before it does anything.
"""

import importlib.util
import os
import sys

BS = 4096
LUN0_BLOCKS = 62387200                # sda: blockdev --getsz = 499,097,600 sectors of 512
GPT_ENTRIES = 35                      # the GPT's entry count
GPT_ENTRIES_LBA = 2                   # where the entries start (35 x 128 bytes = LBA 2..3)
GPT_FIRST_USABLE = 6                  # after the 4 blocks the entries may grow into
GPT_LAST_USABLE = 62387194            # userdata's own last LBA; the backup header is at 62387199
USERDATA_ENTRY = 35                   # sda35, the last partition
USERDATA_FIRST = 4597990              # userdata's first LBA: 57,789,205 blocks = 220.4 GiB
DARWIN_ENTRY = 36                     # sda36: the first free entry once the table is made longer
GPT_ENTRIES_AFTER = 64                # the table made longer: 64 entries, LBA 2..3 (darwin-write.py reads LBA 1..3)
UFS_HOST = '3c400000.ufs'             # sysfs: /sys/class/block/sda/device leads through the UFS controller's node
USERDATA_BYTES = 0x371cb15000         # fastboot getvar partition-size:userdata: 236,704,583,680 bytes (220.4 GiB)
GPT_NAMES = [                         # LUN 0's 35 partitions, in the GPT's own order (the phone's table, 2026-12-27)
    'persist', 'klog', 'misc', 'frp', 'efs', 'efs_backup', 'modem_userdata', 'trusty_persist', 'trusty_userdata',
    'metadata', 'boot_a', 'init_boot_a', 'vendor_boot_a', 'vendor_kernel_boot_a', 'dtbo_a', 'vbmeta_a',
    'vbmeta_system_a', 'vbmeta_vendor_a', 'pvmfw_a', 'modem_a', 'boot_b', 'init_boot_b', 'vendor_boot_b',
    'vendor_kernel_boot_b', 'dtbo_b', 'vbmeta_b', 'vbmeta_system_b', 'vbmeta_vendor_b', 'pvmfw_b', 'modem_b',
    'super', 'ufs_internal', 'bl_data', 'userdata_exp.ai', 'userdata',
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
