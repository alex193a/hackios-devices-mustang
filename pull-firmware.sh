#!/bin/bash
# devices/mustang/pull-firmware.sh (make firmware DEVICE=mustang): the Pixel 10 Pro XL's firmware off its own
# Android, into the folders userland/build.sh packs into the image's fw/ -- never into git (the vendor's
# files: tools/provenance-check.py).
#
# What /vendor/firmware holds on a Pixel 10 Pro XL: NOT LISTED YET -- no phone has been connected (everything
# this repository knows came out of Google's factory image and its OTA, read on the computer). The list below
# is what the phone's own device tree names and the family's other ports found, to be corrected against the
# phone on the first pull (a file missing is said, not fatal):
#
#   ../fw-gpu      rgx.fw.signed                        the PowerVR DXT's firmware (loaded by way of Trusty; the
#                                                        Android 17 DDK 25.3 ABI 0x21, 356356 bytes, build 15684296 --
#                                                        an Android 18 Beta's ABI 0x29 reboots the phone hard)
#   ../fw-haptic   cs40l27*                             Cirrus's files for the CS40L27B (the CS40L26 driver family)
#   ../fw-audio    aoc.bin, the amplifiers' files       the always-on core's image (aoc@9000000) and the speakers'
#   ../fw-wifi     fw_bcmdhd*, bcmdhd.cal_*, *.hcd      the Broadcom chip's firmware, calibration and Bluetooth
#                                                        patches (which UART it wants is a first-pull question)
#   ../fw-touch    synaptics*.img                       the Synaptics touch controller's firmware (the tree names
#                                                        synaptics.img)
#
# Needs the phone on adb with root (Magisk, KernelSU). Only reads: /vendor/firmware is copied to a staging
# folder by su and pulled. A file missing on the Android build is said, not fatal.
set -e -o pipefail
here=$(cd "$(dirname "$0")" && pwd)
cd "$here/../.."
command -v adb >/dev/null || PATH=$HOME/bin:$PATH
S=/data/local/tmp/hakios-fw
adb get-state >/dev/null

adb shell "su -c 'sh -c \"
rm -rf $S; mkdir -p $S/gpu $S/haptic $S/audio $S/aoc $S/wifi $S/touch
cd /vendor/firmware
for f in rgx.fw.signed rgx*.bin; do cp \\\$f $S/gpu/ 2>/dev/null || echo missing \\\$f; done
for f in cs40l27* cs40l26*; do cp \\\$f $S/haptic/ 2>/dev/null || echo missing \\\$f; done
for f in aoc.bin; do cp \\\$f $S/aoc/ 2>/dev/null || echo missing \\\$f; done
ls *amp* *spk* ti_* 2>/dev/null | while read f; do cp \\\"\\\$f\\\" $S/audio/; done
for f in fw_bcmdhd* bcmdhd* *.hcd; do cp \\\$f $S/wifi/ 2>/dev/null || echo missing \\\$f; done
for f in synaptics*.img focaltech*; do cp \\\$f $S/touch/ 2>/dev/null || echo missing \\\$f; done
ls $S/audio $S/wifi $S/touch > /dev/null
chmod -R a+rX $S\"'" || { echo "pull-firmware.sh: su did not answer (root is needed to read /vendor/firmware)" >&2; exit 1; }
for d in gpu haptic audio aoc wifi touch; do
	mkdir -p fw-$d
	adb pull "$S/$d/." "fw-$d/" >/dev/null
	echo "pull-firmware.sh: fw-$d: $(ls fw-$d | wc -l) files, $(du -sh fw-$d | cut -f1)"
done
adb shell "su -c 'rm -rf $S'" >/dev/null 2>&1 || true
echo "pull-firmware.sh: the list above is the tree's guess -- correct devices/mustang/pull-firmware.sh's list"
echo "pull-firmware.sh: against what the phone really has, as the first pull says it"
