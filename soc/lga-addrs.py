#!/usr/bin/env python3
"""Print the lga (Google Tensor G5) block addresses of the Pixel 10 Pro XL (mustang), from its own device tree.

usage: devices/mustang/soc/lga-addrs.py DEVICE-TREE.dtb [> devices/mustang/soc/lga.addrs]

NOTES, NOT BOOT-ARGUMENTS. No driver of the kernel reads any of these names. These are the addresses an lga
driver will need, read out of the phone's tree so that the head of such a driver can say where its numbers came from.

Made from the Pixel 9a port's soc/zumapro-addrs.py. The Tensor G5 is Google's own silicon, not Samsung's: almost no
compatible of zuma or zumapro carries over (only the GIC's arm,gic-v3 and the PSCI/timer nodes are generic), and
no address is where zuma had it. The tree this was first run on: the base DTB of Google's factory image
cp3a.261005.005 (vendor_kernel_boot, DTB[1] "LGA B0") with the mustang MP overlay (dtbo entry 30, board id
0x70506) merged -- pulled apart without a phone, 2026-12-27; a live /sys/firmware/fdt from the phone itself
(pull-boot-info.sh) gives the same nodes with ABL's additions (/memory filled in, pkvm_guest_firmware, sec_dram,
bl31_dram: not fixed-address, so not here).

Every address is read with the #address-cells of the node's parent. Reserved-memory regions are looked up under
/reserved-memory only. A name whose node is not in the tree is said so on stderr. Only numbers are read out.
"""
import struct
import sys

FDT_MAGIC = 0xd00dfeed


def nodes_of(blob):
    """Every node of a flattened device tree: {path: {property: bytes}}."""
    magic, _, off_struct, off_strings = struct.unpack('>IIII', blob[:16])
    if magic != FDT_MAGIC:
        sys.exit('lga-addrs.py: not a flattened device tree')
    out, path, at = {}, [], off_struct
    while True:
        token = struct.unpack('>I', blob[at:at + 4])[0]
        at += 4
        if token == 1:                                  # FDT_BEGIN_NODE
            end = blob.index(b'\0', at)
            path.append(blob[at:end].decode())
            at = (end + 4) & ~3
            out['/'.join(path) or '/'] = {}
        elif token == 2:                                # FDT_END_NODE
            path.pop()
        elif token == 3:                                # FDT_PROP
            length, name_off = struct.unpack('>II', blob[at:at + 8])
            at += 8
            name = blob[off_strings + name_off:blob.index(b'\0', off_strings + name_off)].decode()
            out['/'.join(path) or '/'][name] = blob[at:at + length]
            at = (at + length + 3) & ~3
        elif token == 4:                                # FDT_NOP
            continue
        elif token == 9:                                # FDT_END
            return out
        else:
            sys.exit(f'lga-addrs.py: unexpected token {token}')


def parent(path):
    return path.rsplit('/', 1)[0] or '/'


def address_cells(nodes, path):
    """The #address-cells that applies to `path`'s reg: its parent's (2 when the parent does not say)."""
    value = nodes.get(parent(path), {}).get('#address-cells')
    return struct.unpack('>I', value)[0] if value else 2


def first_address(nodes, path):
    reg = nodes[path].get('reg', b'')
    cells = address_cells(nodes, path)
    if len(reg) < cells * 4:
        return None
    value = 0
    for i in range(cells):
        value = (value << 32) | struct.unpack_from('>I', reg, i * 4)[0]
    return value


def by_compatible(nodes, compatible):
    for path, props in nodes.items():
        if compatible.encode() in props.get('compatible', b'').split(b'\0') and 'reg' in props:
            return path
    return None


def by_name(nodes, leaf, under=None):
    for path in nodes:
        if under is not None and parent(path) != under:
            continue
        if path.rsplit('/', 1)[-1].split('@', 1)[0] == leaf and 'reg' in nodes[path]:
            return path
    return None


def by_exact(nodes, name):
    """A root node by its whole name with the unit address (uart@db61000): twenty UARTs share one compatible."""
    return '/' + name if '/' + name in nodes else None


def by_name_loose(nodes, leaf):
    """A node by its leaf name, reg or not (the simple-bus subsystems have only their unit address)."""
    for path in nodes:
        if path.rsplit('/', 1)[-1].split('@', 1)[0] == leaf:
            return path
    return None


def unit_address(path):
    """The @hex of a node's name: the only address a simple-bus node (sswrp_dpu, sswrp_tpu: ranges, no reg) has."""
    unit = path.rsplit('/', 1)[-1].split('@', 1)
    return int(unit[1], 16) if len(unit) == 2 and unit[1] else None


# name, how it is found, what. The laguna tree is flat (no soc bus): peripherals are root nodes, and the
# compatibility strings are Google's own (google,lga-*) where zuma's were Samsung's.
BLOCKS = [
    ('lga_gic',             ('compatible', 'arm,gic-v3'),        'GICv3 distributor (the redistributors 0x10000 on)'),
    ('lga_wdt_cl0',         ('name', 'watchdog_cl0'),            'cluster 0 watchdog (google,wdt: id +0x00, control +0x08, key +0x10)'),
    ('lga_wdt_cl1',         ('name', 'watchdog_cl1'),            'cluster 1 watchdog'),
    ('lga_uart0',           ('exact', 'uart@db61000'),           'the console UART, serial0 (a DesignWare 16550 at +0x2000 of the USI block; MP boards disable it)'),
    ('lga_ufs',             ('compatible', 'google,ufshc'),      'UFS host: HCI + Google top + PHY SRAM (behind an SMMUv3)'),
    ('lga_usb',             ('compatible', 'snps,dwc3'),         'DWC3 USB controller'),
    ('lga_usb_phy',         ('compatible', 'google,usb_phy-lga'), 'the USB PHY block'),
    ('lga_pcie0',           ('name', 'pcie'),                    'PCIe host 0 (the modem)'),
    ('lga_gpu',             ('compatible', 'img,gpu'),           'PowerVR DXT-48-1536 (rgx registers first in its reg)'),
    ('lga_cpm_ap',          ('exact', 'cpm_ap_ns_req_mba_client_0@5260000'), 'the AP\'s mailbox to the CPM, Google\'s power manager (no ACPM on this SoC; the answer comes back at 0x5261000)'),
    ('lga_chipinfo',        ('compatible', 'google,chip-info'),  'the chip id block'),
    ('lga_gsa',             ('compatible', 'google,gs101-gsa-v1'), 'the security processor (the one gs-name laguna keeps)'),
    ('lga_spmi',            ('name', 'spmi'),                    'the SPMI bus the PMICs hang on'),
    ('lga_tpu',             ('unit', 'sswrp_tpu'),               'the Edge TPU subsystem (a simple-bus: the address is its unit one)'),
    ('lga_dpu',             ('unit', 'sswrp_dpu'),               'the display subsystem (a simple-bus at 0xec00000; the VeriSilicon DC9x00 core is at +0x200000)'),
    ('lga_aoc',             ('exact', 'aoc@9000000'),            'the always-on core (a root node; its memory is the reserved aoc@8d200000)'),
    ('lga_ramoops_mem',     ('reserved', 'ramoops'),             'reserved memory: ramoops (console 2 MiB, then pmsg 2 MiB)'),
    ('lga_bldr_log_mem',    ('reserved', 'bldr_log_reserved'),   'reserved memory: the bootloader\'s log'),
    ('lga_abl_mem',         ('reserved', 'abl'),                 'reserved memory: ABL (its 16 MiB against the panel\'s 1344 x 2992 x 4)'),
    ('lga_aoc_mem',         ('reserved', 'aoc'),                 'reserved memory: always-on compute'),
    ('lga_tpu_fw_mem',      ('reserved', 'tpu_fw'),              'reserved memory: TPU firmware'),
    ('lga_gsa_mem',         ('reserved', 'gsa-gme'),             'reserved memory: the security processor'),
    ('lga_gpu_fw_mem',      ('reserved', 'gpu_fw'),              'reserved memory: the GPU\'s firmware (rgx.fw.signed)'),
]


def main():
    sys.stdout.reconfigure(newline='\n')        # LF on Windows too
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    nodes = nodes_of(open(sys.argv[1], 'rb').read())
    found = 0
    print(f'# lga block addresses, by devices/mustang/soc/lga-addrs.py from {sys.argv[1]}: notes, not boot-arguments')
    for name, (how, key), what in BLOCKS:
        if how == 'compatible':
            path = by_compatible(nodes, key)
        elif how == 'exact':
            path = by_exact(nodes, key)
        elif how == 'unit':
            path = by_name_loose(nodes, key)
        elif how == 'name':
            path = by_name(nodes, key)
        else:
            path = by_name(nodes, key, under='/reserved-memory')
        address = None
        if path:
            address = first_address(nodes, path)
            if address is None:
                address = unit_address(path)
        if address is None:
            print(f'lga-addrs.py: {name}: no node in the tree ({how} {key})', file=sys.stderr)
            continue
        print(f'{name}={address:#x}\t# {what}: {path}')
        found += 1
    if not found:
        sys.exit('lga-addrs.py: found none of the expected nodes; is this the Pixel 10\'s own device tree?')


if __name__ == '__main__':
    main()
