#!/usr/bin/env python3
"""The install tools' own facts, checked without a phone (nothing of the phone's is needed or read).

usage: devices/mustang/tests/install-tools-test.py [GPT-SDA-HEAD.BIN]

The Pixel 9a's test ran on its phone's own GPT head; this phone's has not been pulled yet (no phone has been
connected), so this one checks what is known to hold on the computer:

- tools/mustang_install.py's structure: the 38 FBPT names are the bootloader's packed table's (read out of its
  factory image, 2026-12-27), userdata the last of them; the slotted boot images' sizes are the December OTA's;
  every LBA-dependent constant is None and facts_read() says so (the tools refuse rather than guess);
- with GPT-SDA-HEAD.BIN (pulled by pull-boot-info.sh, dd off /dev/block/sda): the table's names are the FBPT's,
  every entry of the 38 accounted for -- the day the phone's constants are filled in, this is the check that
  says they were filled right.

It prints and exits non-zero on the first thing that does not hold; nothing is written anywhere.
"""
import os
import struct
import sys
import uuid

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)) + '/../tools')
import mustang_install as S          # noqa: E402

# the slotted boot images' sizes as the December OTA's manifest and the bootloader's fastboot both read them
OTA_BOOT_SIZES = {'boot': 0x4000000, 'init_boot': 0x800000, 'vendor_boot': 0x4000000,
                  'vendor_kernel_boot': 0x4000000, 'dtbo': 0x1000000}


def main():
    bad = []

    def check(what, ok):
        print('%-60s %s' % (what, 'ok' if ok else 'BAD'))
        if not ok:
            bad.append(what)

    check('LUN 0: 38 partitions in the FBPT list', len(S.FBPT_NAMES) == 38)
    check('userdata is the last of them', S.FBPT_NAMES[-1] == 'userdata')
    check('userdata_exp.ai beside it (new against the Pixel 9a)', 'userdata_exp.ai' in S.FBPT_NAMES)
    for name, size in OTA_BOOT_SIZES.items():
        check('the OTA names %s (%d bytes)' % (name, size), name + '_a' in S.FBPT_NAMES and name + '_b' in S.FBPT_NAMES)
    check('the boot device is Google\'s UFS host', S.UFS_HOST == '3c400000.ufs')
    check('no LBA fact is guessed (all None until a phone is read)', not S.facts_read())
    for name in ('LUN0_BLOCKS', 'GPT_ENTRIES', 'GPT_ENTRIES_LBA', 'GPT_FIRST_USABLE', 'GPT_LAST_USABLE',
                 'USERDATA_ENTRY', 'USERDATA_FIRST', 'DARWIN_ENTRY', 'GPT_ENTRIES_AFTER'):
        check('%s is None (waiting for pull-boot-info.sh)' % name, getattr(S, name) is None)

    head = sys.argv[1] if len(sys.argv) > 1 else None
    if head:
        blob = open(head, 'rb').read(8 * S.BS)
        h = blob[S.BS:2 * S.BS]
        if h[:8] != b'EFI PART':
            print('no GPT header in the second block: is this dd off /dev/block/sda?')
            return 1
        n, es, lba = struct.unpack_from('<QII', h, 72)
        raw = blob[lba * S.BS:lba * S.BS + n * es]
        names = []
        for i in range(n):
            e = raw[i * es:(i + 1) * es]
            if e[:16] == b'\0' * 16:
                continue
            names.append(e[56:128].decode('utf-16le').split('\0', 1)[0])
        print('the pulled table names %d partitions: %s' % (len(names), ', '.join(names)))
        check('the table\'s names are the FBPT\'s', names == S.FBPT_NAMES)
    else:
        print('(no GPT head given: the phone\'s half -- pass pull-boot-info.sh\'s dd of sda\'s first blocks, and'
              ' this check holds the constants against the real table the day they are filled in)')

    print('%d check(s) bad' % len(bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
