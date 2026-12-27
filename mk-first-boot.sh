#!/bin/bash
# The Pixel 10 Pro XL's first HakiOS boot (docs/porting/index.md, step 2): one boot image for `fastboot boot`,
# nothing flashed.
#
#   devices/mustang/mk-first-boot.sh            -> build/mustang/hakios-mustang.img
#
# In it: HakiOS's U-Boot for mustang (devices/mustang/u-boot), and in the ramdisk the HakiOS loader with a
# payload of the kernel as built (make kernel) and the Apple-free `hello` (prebuilt/userland/hello) as user
# space, with this configuration's boot-arguments (configs/mustang.config: no storage), or FIRST_ARGS.
#
# The loader is built with devices/mustang/xnuloader/lga.patch applied (platform mustang: laguna's GIC, cores
# and timer), when it applies; without it the loader knows neither zumapro nor lga and takes the phone for
# QEMU's -- the patch is not optional on this phone.
#
# What to expect on the phone, in order (the screen may not move: the panel is a command-mode one and the
# bootloader's last sent frame stays until a frame is started; hakios_kick=1 in UBOOT_ENV does that):
#   on the screen (when it moves): U-Boot's banner; "[oosexgang] hakios: the container is N bytes into the
#     ramdisk", "payload of ...", "loader of ..."; the loader's "== XNULOADER v3 ==", "CNTFRQ=...",
#     "platform mustang"; the kernel's lines; "Hello from user space on Darwin!"; then the phone waits (the
#     watchdogs are stopped: a hung run is ended with the power button).
#   in pstore either way (Android's /sys/fs/pstore/console-ramoops-0, read back by pull-log.sh): every line
#     above, from U-Boot's banner on -- the ramoops console zone (0x95200000) is the one output this SoC
#     guarantees, for no serial port of it is enabled on the boards sold and the framebuffer is a runtime
#     discovery (hakios_lga.c: the DC9x00's layer, read before U-Boot relocates).
#   A step that is not reached is the one to look at (devices/mustang/README.md, "First boot").
#
# Needs: make kernel (hakios-kernel; prebuilt/hakios-kernel copied there will do for this first run); an
# AArch64 GCC for U-Boot (CROSS_COMPILE=...; LLVM's linker does not link a working U-Boot); clang and lld-link
# for the loader; uefi/ (oosexgang/hakios-uefi) at its main with the commit of its pull request 2 on top
# (`hakios load` finds the container behind U-Boot, as a boot image of header version 4 needs). That pull
# request's branch no longer applies to main, so the commit replayed onto main is kept here:
# u-boot/hakios-uefi-load-behind-kernel.patch. U-Boot is made from this device's board profile
# (uefi-profiles/google/mustang); devices/mustang/u-boot/laguna.patch is put in by this script.
set -e
here=$(cd "$(dirname "$0")" && pwd)
cd "$here/../.."
out=build/mustang
mkdir -p "$out"

[ -f hakios-kernel ] || { echo "mk-first-boot.sh: no hakios-kernel: make kernel first" >&2; exit 1; }
[ -f xnuloader/identity.h ] || PLACEHOLDER=1 xnuloader/mkidentity.sh
# the loader's platform for the Tensor G5 (devices/mustang/xnuloader/lga.patch), once
if ! grep -q platform_mustang xnuloader/loader.c; then
	if patch -p1 --forward --dry-run -s < "$here/xnuloader/lga.patch" >/dev/null 2>&1; then
		patch -p1 --forward -s < "$here/xnuloader/lga.patch" && echo "mk-first-boot.sh: loader: platform mustang added (xnuloader/lga.patch)"
	else
		echo "mk-first-boot.sh: loader: xnuloader/lga.patch does not apply; without it the loader takes this phone for QEMU's (the patch is not optional on laguna)" >&2
		exit 1
	fi
fi
xnuloader/build.sh >/dev/null
python3 tools/hakios-config.py check >/dev/null

# the configuration's arguments, or FIRST_ARGS=... instead (FIRST_ARGS="cpus=1": one core, as every port's first run)
# hello built from source (make hello: hello_wait= and the drivers' sysctls) when there is one, else the prebuilt one
# (userland/hello.arm64 first: userland/build.sh rebuilds userland/hello for the unpacked user space -- arm64e for 16.6.1
# d16ap -- and the kernel refuses that static program as process 1 even with hakios_arm64e=1, EBADARCH, 2026-11-23;
# make hello builds it arm64: cp userland/hello userland/hello.arm64 after it)
hello=userland/hello.arm64; [ -f "$hello" ] || hello=userland/hello; [ -f "$hello" ] || hello=prebuilt/userland/hello
echo "mk-first-boot.sh: user space: $hello"
# FW_IMAGE=userland/root.apfs: the small image carried too, as the second RAM disk (md1), hello staying the root (md0,
# the loader's resident image): the drivers read the phone's firmware from its fw/ without a root mounted
# (drivers/storage/hakios.image.c, hakios_image_file) -- haptic=3, amp=3, aoc=3, the GPU
# FLASH_ROOT=1: iOS from the phone's flash (INSTALL-PLAN.md, phase 4): the boot volume (userland/flashboot.apfs, md0,
# resident) and the small image (userland/root.apfs, md1), both made by
#   NO_SYSTEM=1 CRYPTEXES=flash FLASHBOOT=1 REST=1 userland/build.sh
# and the kernel's built-in root_apfs=ufs_darwin: init mounts Apple's root volume from darwin (ufs=2 among the
# arguments), the two cryptexes behind it. Without ufs_write=1 nothing is written: /private/var is in memory.
# NOT ON THIS PHONE YET: laguna's UFS host has no driver here (hakios_lga.c only looks at it), so iOS's root
# cannot be read from the flash -- the flash-root route waits for one (README.md, "What is not ported yet").
if [ -n "${FLASH_ROOT:-}" ]; then
	echo "mk-first-boot.sh: FLASH_ROOT: not on this phone yet -- laguna's UFS host has no driver (hakios_lga.c: lga ufs)" >&2
	exit 1
elif [ -n "${FW_IMAGE:-}" ]; then
	disks="resident=$hello ramdisk=$FW_IMAGE"
	echo "mk-first-boot.sh: firmware image: $FW_IMAGE ($(( $(stat -c %s "$FW_IMAGE") / 1048576 )) MB, md1)"
else
	disks="ramdisk=$hello"
fi
args=${FIRST_ARGS-$(python3 tools/hakios-config.py args)}
# the Tensor G5 has eight cores (cpu@0 ... cpu@700): never offer a ninth
case " $args " in *" cpus="*) args=$(echo "$args" | sed -E 's/(^| )cpus=(9|1[0-9])( |$)/\1cpus=8\3/');; *) args="$args cpus=8";; esac
# hakios_arm64e=1: the kernel execs arm64e programs only with it, and userland/build.sh builds hello for the unpacked user
# space's architecture (arm64e for 16.6.1 d16ap); harmless for an arm64 one (the 8a's bootrun.sh always gives it)
case "$args" in *hakios_arm64e=*) ;; *) args="$args hakios_arm64e=1";; esac
echo "mk-first-boot.sh: kernel $(strings hakios-kernel | grep -m1 'Darwin Kernel Version' | cut -c1-90)"
# QUIET=1: no -v -- the kernel's log is not shown on the screen (iOS's Apple logo, then its own screens); it is still in
# the kernel's buffer, which devices/mustang/tools/usbmux-log.py -k reads over the cable while iOS runs
verbose=-v; [ -n "${QUIET:-}" ] && verbose=
echo "mk-first-boot.sh: arguments: ${verbose:+$verbose }$args"
xnuloader/mkpayload.py -o "$out/payload.bin" kernel=hakios-kernel $disks --cmdline "${verbose:+$verbose }$args"

# U-Boot, in hakios-uefi's board-profile layout (its main from 2026-11-21): u-boot/apply.sh google/mustang takes
# this device's profile (uefi-profiles/google/mustang, HAKIOS_PROFILE_ROOT), and U-Boot's source is
# build/u-boot-mustang-src: cloned once at hakios-uefi's pin, from the u-boot/ of the earlier layout when there
# is one (no download then). Built here with what its build.sh runs, not build.sh itself: that copies the
# board's files again, and UBOOT_ENV's lines with them.
if grep -q 'PROFILE=' uefi/u-boot/apply.sh; then
	ubsrc=$PWD/build/u-boot-mustang-src
	ubout=$PWD/build/u-boot-mustang
	if [ ! -d "$ubsrc/.git" ] && [ -d u-boot/.git ] && [ "$(git -C u-boot rev-parse HEAD)" = "$(cat uefi/u-boot/BASE_COMMIT)" ]; then
		git clone -q u-boot "$ubsrc"
	fi
	HAKIOS_PROFILE_ROOT="$here/uefi-profiles" U_BOOT="$ubsrc" uefi/u-boot/apply.sh google/mustang
else
	ubsrc=$PWD/u-boot
	ubout=$ubsrc/build-mustang
	[ -d u-boot ] || uefi/u-boot/apply.sh
	cp -r "$here/u-boot/files/." u-boot/          # this device's U-Boot files, as apply.sh does at the start
	cp uefi/u-boot/files/cmd/hakios.c u-boot/cmd/hakios.c
fi
# UBOOT_ENV="name=value" lines (one per line) added to the environment for one experiment, after the device's own (the
# later of two settings is the one U-Boot keeps); OUT=name.img for the image's name
if [ -n "${UBOOT_ENV:-}" ]; then
	printf '\n/* added by mk-first-boot.sh for this build (UBOOT_ENV) */\n%s\n' "$UBOOT_ENV" \
		>> "$ubsrc/board/samsung/exynos-mobile/hakios-mustang.env"
	echo "mk-first-boot.sh: U-Boot environment added:"; echo "$UBOOT_ENV" | sed 's/^/  /'
fi
# the laguna pieces in the generic Exynos phone board (hakios_lga.c built, U-Boot's peripheral window and
# memory-bank pick laguna's, the framebuffer fixup hooked into board_fdt_blob_setup): once (the board's own
# files back to upstream's first, so that the patch as it is now goes onto them, whatever was applied before)
git -C "$ubsrc" checkout -q -- board/samsung/exynos-mobile/exynos-mobile.c board/samsung/exynos-mobile/Makefile \
	board/samsung/exynos-mobile/Kconfig
git -C "$ubsrc" apply "$here/u-boot/laguna.patch" || { echo "mk-first-boot.sh: devices/mustang/u-boot/laguna.patch does not apply" >&2; exit 1; }
grep -q hk_load_base "$ubsrc/cmd/hakios.c" ||
	{ echo "mk-first-boot.sh: uefi/ has no hakios load for a container behind U-Boot (oosexgang/hakios-uefi pull request 2)" >&2; exit 1; }
if [ "$ubsrc" = "$PWD/u-boot" ]; then
	uefi/u-boot/build.sh mustang
else
	if [ -z "${CROSS_COMPILE:-}" ]; then
		for c in aarch64-elf- aarch64-linux-gnu- aarch64-none-elf-; do
			command -v "${c}gcc" >/dev/null && { CROSS_COMPILE=$c; break; }
		done
		[ -n "${CROSS_COMPILE:-}" ] || { echo "mk-first-boot.sh: no AArch64 GCC on PATH (CROSS_COMPILE=...)" >&2; exit 1; }
	fi
	make -C "$ubsrc" -s O="$ubout" CROSS_COMPILE="$CROSS_COMPILE" hakios_mustang_defconfig
	make -C "$ubsrc" -s O="$ubout" CROSS_COMPILE="$CROSS_COMPILE" -j"$(nproc)"
	[ "$(dd if="$ubout/u-boot.bin" bs=1 count=4 skip=56 2>/dev/null)" = ARMd ] ||
		{ echo "mk-first-boot.sh: $ubout/u-boot.bin has no AArch64 image header" >&2; exit 1; }
	ls -la "$ubout/u-boot.bin"
fi

# mkubootimg.py wants a device tree behind the kernel (a stock Pixel image carries none: the bootloader hands
# over its own); the phone's own tree, pulled by pull-boot-info.sh, is kept out of git (it carries the phone's
# identifiers). U-Boot's own control tree is the lga-mustang.dtb built into it; the appended one is the image's.
if [ ! -f "$here/prebuilt/device-tree.dtb" ]; then
	[ -f "$here/boot-info/fdt.dtb" ] || { echo "mk-first-boot.sh: no boot-info/fdt.dtb: run devices/mustang/pull-boot-info.sh first" >&2; exit 1; }
	cp "$here/boot-info/fdt.dtb" "$here/prebuilt/device-tree.dtb"
fi
python3 tools/mkubootimg.py -d mustang -u "$ubout/u-boot.bin" -p "$out/payload.bin" -o "$out/${OUT:-hakios-mustang.img}"
echo
echo "mk-first-boot.sh: $out/${OUT:-hakios-mustang.img}. On a machine where fastboot reaches the phone:"
echo "  adb reboot bootloader"
echo "  fastboot boot $out/${OUT:-hakios-mustang.img}"
echo "Nothing is flashed: a restart gives the phone back to Android."
