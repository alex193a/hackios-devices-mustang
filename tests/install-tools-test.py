#!/usr/bin/env python3
"""The install tools' own facts, held against the phone's own table (read from a Pixel 10 Pro XL, 2026-12-27).

usage: devices/mustang/tests/install-tools-test.py [GPT-SDA-HEAD.BIN]

Two halves:

- the constants of tools/mustang_install.py against what the phone said: LUN 0's 62,387,200 blocks, the GPT's 35
  entries at LBA 2, usable 6..62,387,194, userdata entry 35 from LBA 4,597,990 to the last usable one, darwin's next
  free entry 36 -- and the partition names in their order, userdata the last;
- with GPT-SDA-HEAD.BIN (devices/mustang/pull-boot-info.sh's gpt-sda-head.bin: the first 8 blocks of sda): the table
  parses, its CRC and its entries' CRC hold, the header says what the constants say, every partition is where the
  names list says, and userdata's range is its own size (57,789,205 blocks, 0x371cb15000 bytes -- the figure fastboot
  also reads).

It prints and exits non-zero on the first thing that does not hold; nothing is written anywhere.
"""
import os
import struct
import sys
import uuid
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)) + '/../tools')
import mustang_install as S          # noqa: E402

# the slotted boot images' sizes as the December OTA's manifest and the bootloader's own partitions both read them
OTA_BOOT_SIZES = {'boot': 0x4000000, 'init_boot': 0x800000, 'vendor_boot': 0x4000000,
                  'vendor_kernel_boot': 0x4000000, 'dtbo': 0x1000000}


def main():
    bad = []

    def check(what, ok):
        print('%-64s %s' % (what, 'ok' if ok else 'BAD'))
        if not ok:
            bad.append(what)

    check('LUN 0: 62,387,200 blocks of 4096 (499,097,600 sectors)', S.LUN0_BLOCKS == 62387200)
    check('the GPT: 35 entries at LBA 2, usable 6..62,387,194',
          (S.GPT_ENTRIES, S.GPT_ENTRIES_LBA, S.GPT_FIRST_USABLE, S.GPT_LAST_USABLE) == (35, 2, 6, 62387194))
    check('userdata: entry 35 from LBA 4,597,990 to the last usable one',
          (S.USERDATA_ENTRY, S.USERDATA_FIRST) == (35, 4597990) and S.GPT_LAST_USABLE == 62387194)
    check('userdata: 57,789,205 blocks = 0x371cb15000 bytes (the size fastboot reads)',
          (S.GPT_LAST_USABLE - S.USERDATA_FIRST + 1) * S.BS == S.USERDATA_BYTES == 0x371cb15000)
    check('darwin is the next free entry (36), the table grown to 64 entries',
          (S.DARWIN_ENTRY, S.GPT_ENTRIES_AFTER) == (36, 64))
    check('the GPT names: 35 of them, userdata the last', len(S.GPT_NAMES) == 35 and S.GPT_NAMES[-1] == 'userdata')
    check('userdata_exp.ai beside it (new against the Pixel 9a)', 'userdata_exp.ai' in S.GPT_NAMES)
    check('efs and efs_backup there (not in the bootloader\'s packed list)',
          'efs' in S.GPT_NAMES and 'efs_backup' in S.GPT_NAMES)
    for name, size in OTA_BOOT_SIZES.items():
        check('the OTA names %s (%d bytes)' % (name, size), name + '_a' in S.GPT_NAMES and name + '_b' in S.GPT_NAMES)
    check('the boot device is Google\'s UFS host', S.UFS_HOST == '3c400000.ufs')
    check('the facts are read (facts_read() true: the tools will run)', S.facts_read())

    head = sys.argv[1] if len(sys.argv) > 1 else None
    if head:
        blob = open(head, 'rb').read(8 * S.BS)
        h = blob[S.BS:2 * S.BS]
        if h[:8] != b'EFI PART':
            print('no GPT header in the second block: is this dd off /dev/block/sda?')
            return 1
        size = struct.unpack_from('<I', h, 12)[0]
        hh = bytearray(h[:size])
        want = struct.unpack_from('<I', hh, 16)[0]
        hh[16:20] = b'\0\0\0\0'
        check('the primary header\'s CRC', (zlib.crc32(bytes(hh)) & 0xffffffff) == want)
        my, alt, first, last = struct.unpack_from('<QQQQ', h, 24)
        lba, n, es = struct.unpack_from('<QII', h, 72)
        check('the header agrees with the constants (my=1, alt=last block, entries, usable range)',
              (my, alt, first, last, lba, n, es) == (1, S.LUN0_BLOCKS - 1, S.GPT_FIRST_USABLE, S.GPT_LAST_USABLE,
                                                     S.GPT_ENTRIES_LBA, S.GPT_ENTRIES, 128))
        raw = blob[lba * S.BS:lba * S.BS + n * es]
        check('the entries table\'s CRC', (zlib.crc32(raw) & 0xffffffff) == struct.unpack_from('<I', h, 88)[0])
        names, spans = [], []
        for i in range(n):
            e = raw[i * es:(i + 1) * es]
            span = struct.unpack_from('<QQ', e, 32)
            names.append(e[56:128].decode('utf-16le').split('\0', 1)[0])
            spans.append(span)
        check('the table\'s names are the constants\' 35, in order', names == S.GPT_NAMES)
        check('userdata\'s entry is entry 35 and its span the constants\'',
              (spans[S.USERDATA_ENTRY - 1][0], spans[S.USERDATA_ENTRY - 1][1]) == (S.USERDATA_FIRST, S.GPT_LAST_USABLE))
        check('every partition sits inside the usable range, in order',
              all(a <= b and S.GPT_FIRST_USABLE <= a <= S.GPT_LAST_USABLE and S.GPT_FIRST_USABLE <= b <= S.GPT_LAST_USABLE
                  for a, b in spans)
              and all(spans[i][1] < spans[i + 1][0] for i in range(n - 1)))
        check('userdata_exp.ai ends just before userdata (8 GiB)',
              spans[S.GPT_NAMES.index('userdata_exp.ai')][1] + 1 == S.USERDATA_FIRST
              and spans[S.GPT_NAMES.index('userdata_exp.ai')][1] - spans[S.GPT_NAMES.index('userdata_exp.ai')][0] + 1
              == 2097152)
        tail_from = S.GPT_ENTRIES_LBA * S.BS + n * es
        tail_to = S.GPT_FIRST_USABLE * S.BS
        check('the room past entry 35 is zeros and the 64-entry table fits in it',
              S.GPT_ENTRIES_AFTER * es <= tail_to - S.GPT_ENTRIES_LBA * S.BS
              and blob[tail_from:tail_to] == bytes(tail_to - tail_from))
    else:
        print('(no GPT head given: pass devices/mustang/boot-info/gpt-sda-head.bin to hold them against the table)')

    print('%d check(s) bad' % len(bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
