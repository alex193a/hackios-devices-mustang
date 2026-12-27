// SPDX-License-Identifier: GPL-2.0+
/*
 * HakiOS on Google's laguna phones (Tensor G5: the Pixel 10, 10 Pro, 10 Pro XL, 10 Pro Fold) in U-Boot's
 * generic Exynos phone board (board/samsung/exynos-mobile) -- the board the Pixel 9a's port used, with every
 * number of it replaced: on laguna nothing sits where zuma had it (devices/mustang/soc/lga.addrs), and the
 * blocks this file touches are not even the same kind.
 *
 * Google's bootloader (ABL, the "deepspace" family) starts U-Boot from RAM (fastboot boot) and leaves behind
 * what this file deals with:
 *
 *   hk_load_base    where the bootloader loaded U-Boot, noted by dram_init() before U-Boot relocates itself
 *                   (u-boot/laguna.patch): the boot image carries the HakiOS container behind U-Boot
 *                   (tools/mkubootimg.py, `container kernel`), and `hakios load` (cmd/hakios.c) looks for it
 *                   there.
 *
 *   lga wdt         the two cluster watchdogs (watchdog_cl0@200c4000, watchdog_cl1@200c5000 in the phone's
 *                   tree, 24 s and 30 s), which the bootloader leaves counting. NOT Samsung's s3c2410 layout
 *                   the zuma phones had: Google's own (its kernel's google_wdt.c) -- an id register at +0x00
 *                   that reads 0x574454 ("WDT"), the control at +0x08 (bit 0 the enable), and every write
 *                   gated by the key 0x00C0FFEE at +0x10 (writing 0 locks it again). Both are stopped; none
 *                   is kept as a net, for the loader and the kernel have no way to feed a google,wdt yet:
 *                   a run that hangs is ended with the power button (the log is in pstore either way).
 *
 *   pstore          a console device writing into Android's ramoops console zone ($hakios_ramoops: address
 *                   and size; ramoops@95200000 in the phone's tree, 4 MiB of it: the console zone first, then
 *                   pmsg), in the layout of Linux's persistent RAM (fs/pstore/ram_core.c: "DBGC", start,
 *                   size, then the text, no ECC), appended to the log already there as Linux's console would.
 *                   The region is reserved "for access by the ABL following a crash-reset", so a warm restart
 *                   keeps it; Android shows it as /sys/fs/pstore/console-ramoops-0 (devices/mustang/pull-log.sh).
 *                   The bootloader's own log buffer ($hakios_bldrlog, bldr_log_reserved@95600000, 1 MiB) is
 *                   written too if its header is the len/room pair the zuma bootloaders used -- laguna's ABL
 *                   is a new family and its layout is not known: the sanity checks decide, and `lga bldrlog`
 *                   shows the buffer either way.
 *
 *   lga dpu         the display: a VeriSilicon DC9x00 (sswrp_dpu@ec00000 + 0x200000 = 0xee00000). The
 *                   bootloader leaves no framebuffer node in any tree of this SoC and its splash buffer's
 *                   address is written nowhere: what it leaves is the controller, with a layer pointing at
 *                   the buffer. The layer is read the way Google's driver does (vs_dc_hw.c): layer 0's
 *                   shadow registers -- address +0x1802C (high byte +0x18030), stride +0x18044, size
 *                   +0x1805C (width 15:0, height 31:16), config +0x18088 (bit 0 enable, format 29:24,
 *                   0 = A8R8G8B8) -- the next layer 0x4000 on; output 0's start +0xB6000, its software panel
 *                   start +0xB6004, the DSI 0 frame counter +0xB6434; and the SMMU that gates the
 *                   controller's reads (0xed80000, SMMU_CR0 bit 0): with it on, the layer's address is not
 *                   the buffer's physical one. When a layer is on, in A8R8G8B8, with the SMMU off, its buffer
 *                   is the bootloader's splash: put into /chosen's framebuffer node (hk_lga_setup_fdt, called
 *                   from board_early_init_f, before relocation, by u-boot/laguna.patch) for U-Boot's console and the loader's. The
 *                   panel is a command-mode one: it shows a frame only when the controller is told to send
 *                   one -- `lga dpu kick` writes OUTPUT0_START and OUTPUT0_SW_CONFIG as Google's
 *                   dc_hw_start_trigger does. Whether the first boot needs the kick is what the first boot
 *                   says (preboot leaves it alone; hakios_kick=1 does it at every stage band).
 *
 *   lga ufs         the storage, READ ONLY: laguna's UFS host (google,ufshc at 0x3c400000: the standard
 *                   UFSHCI at +0, Google's own top block at +0x10000, the PHY's SRAM at +0x300000) behind an
 *                   SMMUv3. It is the boot device, so ABL has had it up; whether it leaves it up is the
 *                   first question. zuma's bring-up (Samsung's CAL, hakios_zuma_ufs.c of the Pixel 9a's
 *                   port) is not this controller's and none of it is here: only a look, no write, no scan.
 */

#include <command.h>
#include <console.h>
#include <cpu_func.h>
#include <env.h>
#include <event.h>
#include <fdt_support.h>
#include <fdtdec.h>
#include <init.h>
#include <linux/libfdt.h>
#include <membuf.h>
#include <stdio_dev.h>
#include <vsprintf.h>
#include <asm/cache.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/string.h>

DECLARE_GLOBAL_DATA_PTR;

/* set before relocation (U-Boot then runs where the bootloader put it): in .data, not .bss, so that it survives */
unsigned long hk_load_base = 1;

/* the fixup of /chosen's framebuffer, called before relocation (u-boot/laguna.patch: fdtdec_board_setup) */
void hk_lga_setup_fdt(void *fdt);

/* ---- the watchdogs: Google's, not Samsung's ---- */

#define WDT_ID			0x00		/* reads 0x574454, "WDT" */
#define WDT_CONTROL		0x08		/* bit 0: enabled */
#define WDT_KEY			0x10		/* write 0x00C0FFEE to unlock, 0 to lock again */
#define WDT_KEY_UNLOCK		0x00c0ffee
#define WDT_KEY_LOCK		0x00000000
#define WDT_ENABLE		BIT(0)

static void wdt_stop(ulong base)
{
	u32 id = readl(base + WDT_ID), control = readl(base + WDT_CONTROL);

	printf("[oosexgang] watchdog %#lx: id %#x (\"%c%c%c\"), control %#x: %s\n", base, id,
	       (char)(id & 0xff), (char)((id >> 8) & 0xff), (char)((id >> 16) & 0xff), control,
	       control & WDT_ENABLE ? "counting, stopped" : "not counting");
	if (control & WDT_ENABLE) {
		writel(WDT_KEY_UNLOCK, base + WDT_KEY);
		writel(control & ~WDT_ENABLE, base + WDT_CONTROL);
		writel(WDT_KEY_LOCK, base + WDT_KEY);
	}
}

static int do_lga_wdt(struct cmd_tbl *cmdtp, int flag, int argc, char *const argv[])
{
	const char *list = env_get("hakios_wdt");
	char *end;

	if (!list) {
		printf("[oosexgang] watchdog: no $hakios_wdt (the watchdogs' addresses)\n");
		return CMD_RET_FAILURE;
	}
	while (*list) {
		ulong base = hextoul(list, &end);

		if (end == list)
			break;
		wdt_stop(base);
		list = end;
		while (*list == ' ')
			list++;
	}
	printf("[oosexgang] watchdog: none kept as a net (a google,wdt is not fed by anything here yet: a hung run\n"
	       "[oosexgang] watchdog: is ended with the power button; the log is in pstore either way)\n");
	return CMD_RET_SUCCESS;
}

/* ---- the console in RAM (pstore), as the Pixel 9a's board had it, at laguna's addresses ---- */

#define PRAM_SIG		0x43474244	/* "DBGC": Linux's PERSISTENT_RAM_SIG */

struct pram_buffer {
	u32 sig;
	u32 start;			/* where the next byte goes */
	u32 size;			/* how many bytes are valid */
	u8 data[];
};

static struct pram_buffer *pram;
static u32 pram_cap, pram_found;

static void pram_flush(ulong lo, ulong hi)
{
	flush_dcache_range(ALIGN_DOWN(lo, ARCH_DMA_MINALIGN), ALIGN(hi, ARCH_DMA_MINALIGN));
}

static void pram_write(const char *s, size_t n)
{
	if (!pram || !n)
		return;
	if (n > pram_cap) {
		s += n - pram_cap;
		n = pram_cap;
	}
	while (n) {
		size_t chunk = min_t(size_t, n, pram_cap - pram->start);

		memcpy(pram->data + pram->start, s, chunk);
		pram_flush((ulong)pram->data + pram->start, (ulong)pram->data + pram->start + chunk);
		s += chunk;
		n -= chunk;
		pram->size = min(pram->size + (u32)chunk, pram_cap);
		pram->start = (pram->start + chunk) % pram_cap;
	}
	pram_flush((ulong)pram, (ulong)pram->data);
}

/*
 * The bootloader's own log buffer (bldr_log_reserved@95600000, 1 MiB): written as the zuma bootloaders' was
 * (a header of +0 the length of the text, +8 the room for it, the text from +0x10) IF the header there says
 * so -- laguna's ABL ("deepspace") is a new family and its layout is a first-boot question, so the sanity
 * checks below decide, and `lga bldrlog` shows the buffer either way.
 */
struct bldr_log {
	u32 len;
	u32 rsvd0;
	u32 room;
	u32 rsvd1;
	char text[];
};

static struct bldr_log *bldr;
static u32 bldr_found, bldr_dropped;

static void bldr_write(const char *s, size_t n)
{
	size_t take;

	if (!bldr || !n)
		return;
	take = min_t(size_t, n, bldr->room - bldr->len);
	bldr_dropped += n - take;
	if (!take)
		return;
	memcpy(bldr->text + bldr->len, s, take);
	pram_flush((ulong)bldr->text + bldr->len, (ulong)bldr->text + bldr->len + take);
	bldr->len += take;
	pram_flush((ulong)bldr, (ulong)bldr->text);
}

static void log_write(const char *s, size_t n)
{
	pram_write(s, n);
	bldr_write(s, n);
}

static void pstore_putc(struct stdio_dev *dev, const char c)
{
	log_write(&c, 1);
}

static void pstore_puts(struct stdio_dev *dev, const char *s)
{
	log_write(s, strlen(s));
}

static int pstore_start(struct stdio_dev *dev)
{
	return pram || bldr ? 0 : -ENODEV;
}

/* the bootloader's log buffer at $hakios_bldrlog, if it has the header the zuma bootloaders used */
static void bldr_init(void)
{
	const char *where = env_get("hakios_bldrlog");
	ulong addr = where ? hextoul(where, NULL) : 0;
	struct bldr_log *b = (struct bldr_log *)addr;

	if (!addr)
		return;
	invalidate_dcache_range(ALIGN_DOWN(addr, ARCH_DMA_MINALIGN), ALIGN(addr + sizeof(*b), ARCH_DMA_MINALIGN));
	if (b->room < 0x1000 || b->room > 0x100000 || b->len > b->room) {
		printf("[oosexgang] pstore: no bootloader log at %#lx (length %#x, room %#x): not written (lga bldrlog shows it)\n",
		       addr, b->len, b->room);
		return;
	}
	bldr = b;
	bldr_found = b->len;
}

/* set up from $hakios_ramoops and registered as the console device "pstore", once U-Boot is up (before preboot) */
static int pstore_init(void)
{
	static struct stdio_dev dev = {
		.name = "pstore",
		.flags = DEV_FLAGS_OUTPUT,
		.start = pstore_start,
		.putc = pstore_putc,
		.puts = pstore_puts,
	};
	const char *where = env_get("hakios_ramoops");
	ulong addr = 0, size = 0;
	char *end;

	bldr_init();
	if (where) {
		addr = hextoul(where, &end);
		while (*end == ' ')
			end++;
		size = hextoul(end, NULL);
		if (!addr || size <= sizeof(*pram) + 4096) {
			printf("[oosexgang] pstore: $hakios_ramoops is not an address and a size: %s\n", where);
			addr = 0;
		}
	}
	if (!addr)
		goto zone_done;
	pram = (struct pram_buffer *)addr;
	pram_cap = size - sizeof(*pram);
	/*
	 * A log already there (the console zone: Android's own kernel writes its console into it) is written on,
	 * as Linux would: so the next boot keeps HakiOS's lines where the kernel's would be. Anything else is
	 * started afresh.
	 */
	invalidate_dcache_range(ALIGN_DOWN(addr, ARCH_DMA_MINALIGN), ALIGN(addr + sizeof(*pram), ARCH_DMA_MINALIGN));
	if (pram->sig == PRAM_SIG && pram->size <= pram_cap && pram->start <= pram_cap) {
		pram_found = pram->size;
		if (pram->start == pram_cap)
			pram->start = 0;
	} else {
		pram->sig = PRAM_SIG;
		pram->start = 0;
		pram->size = 0;
		pram_flush(addr, addr + sizeof(*pram));
	}
zone_done:
	if (!pram && !bldr)
		return 0;
	{
		static const char mark[] = "\n\n===== HakiOS U-Boot on lga: from here, U-Boot, the loader and the kernel =====\n";

		log_write(mark, sizeof(mark) - 1);
	}

#if CONFIG_IS_ENABLED(CONSOLE_RECORD)
	/* what was printed before this device existed: the console record, which holds it all (not consumed) */
	{
		struct membuf copy = gd->console_out;
		char *data;
		int n;

		while ((n = membuf_getraw(&copy, INT_MAX, true, &data)) > 0)
			log_write(data, n);
	}
#endif
	if (stdio_register(&dev))
		printf("[oosexgang] pstore: could not register the console device\n");
	return 0;
}
EVENT_SPY_SIMPLE(EVT_LAST_STAGE_INIT, pstore_init);

static int do_lga_pstore(struct cmd_tbl *cmdtp, int flag, int argc, char *const argv[])
{
	if (bldr)
		printf("pstore: the bootloader's log at %#lx: %u of %u bytes (%u the bootloader's), %u dropped\n", (ulong)bldr,
		       bldr->len, bldr->room, bldr_found, bldr_dropped);
	if (!pram) {
		printf("pstore: no ramoops zone ($hakios_ramoops)\n");
		return bldr ? CMD_RET_SUCCESS : CMD_RET_FAILURE;
	}
	printf("pstore: %u of %u bytes at %#lx, the next at %u (%u there before U-Boot)\n", pram->size, pram_cap, (ulong)pram,
	       pram->start, pram_found);
	return CMD_RET_SUCCESS;
}

/* ---- the display: a VeriSilicon DC9x00, and the bootloader's layer as the framebuffer ---- */

#define DPU_BASE		0xee00000UL	/* sswrp_dpu@ec00000 + 0x200000 (the DC9x00 core) */
#define DPU_SMMU_CR0		0xed80000UL	/* the SMMU gating the controller's reads: bit 0 SMMUEN */

#define LAYER_STRIDE		0x4000UL	/* the next layer's shadow registers */
#define L0_ADDR			0x1802cUL	/* +0x18030 the high byte */
#define L0_STRIDE		0x18044UL
#define L0_SIZE			0x1805cUL	/* width 15:0, height 31:16 */
#define L0_CONFIG		0x18088UL	/* bit 0 enable, format 29:24 (0 = A8R8G8B8) */
#define OUT0_START		0xb6000UL
#define OUT0_SW_CONFIG		0xb6004UL
#define DSI0_FRAME_CNT		0xb6434UL

#define FORMAT_A8R8G8B8		0u

/* the SMMU on: the layer's address is not the buffer's physical one (its own tables map it) */
static bool dpu_behind_smmu(void)
{
	return (readl(DPU_SMMU_CR0) & 1) != 0;
}

/*
 * The layer the bootloader left on, as a framebuffer: read as Google's driver does (vs_dc_hw.c). Returns 0
 * with *addr/*width/*height/*stride when a layer is enabled in A8R8G8B8 with the SMMU off -- the splash the
 * bootloader drew, wherever it put it. Raw reads: this runs before relocation too (MMU off), so no casting
 * through the MMU window is assumed here.
 */
static int dpu_layer(uint64_t *addr, u32 *width, u32 *height, u32 *stride)
{
	for (int layer = 0; layer < 8; layer++) {
		ulong base = DPU_BASE + (ulong)layer * LAYER_STRIDE;
		u32 config = readl(base + L0_CONFIG);

		if (!(config & 1))
			continue;
		if (((config >> 24) & 0x3f) != FORMAT_A8R8G8B8)
			continue;	/* not a format a simple framebuffer can say (a8r8g8b8 only) */
		if (dpu_behind_smmu())
			continue;	/* the address is the SMMU's, not the buffer's */
		*addr = (uint64_t)readl(base + L0_ADDR) | (uint64_t)readl(base + L0_ADDR + 4) << 32;
		*stride = readl(base + L0_STRIDE);
		u32 size = readl(base + L0_SIZE);
		*width = size & 0xffff;
		*height = size >> 16;
		if (*addr == 0 || *width < 100 || *width > 4096 || *height < 100 || *height > 4096 || *stride < *width * 4)
			continue;
		return layer;
	}
	return -1;
}

/*
 * /chosen's framebuffer node (lga-mustang.dts puts a placeholder there): filled in with the layer the
 * bootloader left on, or made unbindable when there is none. Called from fdtdec_board_setup (u-boot/laguna.patch),
 * at the end of fdtdec_setup and before DM binds anything -- the MMU off, the controller read raw -- so that
 * U-Boot's own video console and the loader both find it in the tree.
 */
void hk_lga_setup_fdt(void *fdt)
{
	uint64_t addr = 0;
	u32 width = 0, height = 0, stride = 0;
	int chosen, node, layer;

	if (!fdt || fdt_check_header(fdt))
		return;
	chosen = fdt_path_offset(fdt, "/chosen");
	if (chosen < 0)
		return;
	node = fdt_subnode_offset(fdt, chosen, "framebuffer0");
	if (node < 0)
		return;

	layer = dpu_layer(&addr, &width, &height, &stride);
	if (layer < 0) {
		/* no layer of ours: the node is made unbindable (nothing reads it, the console is pstore only) */
		fdt_setprop_string(fdt, node, "compatible", "hakios,none");
		return;
	}
	u64 reg[2] = { cpu_to_fdt64(addr), cpu_to_fdt64((uint64_t)height * stride) };

	fdt_setprop(fdt, node, "reg", reg, sizeof(reg));
	fdt_setprop_u32(fdt, node, "width", width);
	fdt_setprop_u32(fdt, node, "height", height);
	fdt_setprop_u32(fdt, node, "stride", stride);
	fdt_setprop_string(fdt, node, "format", "a8r8g8b8");
}

/* a look at the controller, and (with `kick') one frame started the way Google's dc_hw_start_trigger does */
static int do_lga_dpu(struct cmd_tbl *cmdtp, int flag, int argc, char *const argv[])
{
	uint64_t addr = 0;
	u32 width = 0, height = 0, stride = 0;
	int layer = dpu_layer(&addr, &width, &height, &stride);

	printf("[oosexgang] dpu: DC9x00 at %#lx, the SMMU's CR0 %#x (%s)\n", DPU_BASE, readl(DPU_SMMU_CR0),
	       dpu_behind_smmu() ? "ON: the layers' addresses are not physical" : "off: the layers' addresses are physical");
	for (int i = 0; i < 8; i++) {
		ulong base = DPU_BASE + (ulong)i * LAYER_STRIDE;
		u32 config = readl(base + L0_CONFIG);

		if (config == 0)
			continue;
		u64 a = (uint64_t)readl(base + L0_ADDR) | (uint64_t)readl(base + L0_ADDR + 4) << 32;
		u32 size = readl(base + L0_SIZE), st = readl(base + L0_STRIDE);

		printf("[oosexgang] dpu: layer %d: config %#x (enable %u, format %#x), buffer %#llx, %u x %u, stride %u\n",
		       i, config, config & 1, (config >> 24) & 0x3f, a, size & 0xffff, size >> 16, st);
	}
	printf("[oosexgang] dpu: output 0: start %#x, sw_config %#x, the DSI 0 frame counter %u\n",
	       readl(DPU_BASE + OUT0_START), readl(DPU_BASE + OUT0_SW_CONFIG), readl(DPU_BASE + DSI0_FRAME_CNT));
	if (layer < 0) {
		printf("[oosexgang] dpu: no layer of ours (enabled, A8R8G8B8, the SMMU off): no framebuffer taken\n");
	} else {
		printf("[oosexgang] dpu: the bootloader's layer %d is the framebuffer: %#llx, %u x %u, stride %u\n",
		       layer, addr, width, height, stride);
	}
	if (argc > 1 && !strcmp(argv[1], "kick")) {
		u32 before = readl(DPU_BASE + DSI0_FRAME_CNT);

		writel(1, DPU_BASE + OUT0_START);
		writel(1, DPU_BASE + OUT0_SW_CONFIG);
		mdelay(100);
		printf("[oosexgang] dpu: a frame started (start, then sw_config): the DSI 0 counter %u -> %u\n", before,
		       readl(DPU_BASE + DSI0_FRAME_CNT));
	}
	return CMD_RET_SUCCESS;
}

/* ---- the storage, read only ---- */

#define UFSHCI			0x3c400000UL	/* google,ufshc: the standard UFSHCI at +0 */
#define UFS_TOP			0x3c410000UL	/* Google's own block: version at +0, card detect at +4 */

static int do_lga_ufs(struct cmd_tbl *cmdtp, int flag, int argc, char *const argv[])
{
	u32 cap = readl(UFSHCI + 0x00), ver = readl(UFSHCI + 0x08), hcs = readl(UFSHCI + 0x30);
	u32 hce = readl(UFSHCI + 0x34), is = readl(UFSHCI + 0x20), ie = readl(UFSHCI + 0x24);

	printf("[oosexgang] ufs: UFSHCI at %#lx: CAP %#x (slots %u, task slots %u) VER %#x (%u.%u)\n", UFSHCI, cap,
	       (cap & 0x1f) + 1, ((cap >> 16) & 0x7) + 1, ver, (ver >> 8) & 0xf, (ver >> 4) & 0xf);
	printf("[oosexgang] ufs: HCE %#x (enabled %u)  HCS %#x (device present %u, UTRL ready %u, UTMRL ready %u, UIC cmd ready %u, power-mode status %u)\n",
	       hce, hce & 1, hcs, hcs & 1, (hcs >> 1) & 1, (hcs >> 2) & 1, (hcs >> 3) & 1, (hcs >> 8) & 7);
	printf("[oosexgang] ufs: IS %#x IE %#x  UTRLBA %#x:%08x  UTMRLBA %#x:%08x  UICCMD %#x\n",
	       is, ie, readl(UFSHCI + 0x54), readl(UFSHCI + 0x50), readl(UFSHCI + 0x74), readl(UFSHCI + 0x70),
	       readl(UFSHCI + 0x90));
	printf("[oosexgang] ufs: Google's top at %#lx: version %#x, card detect %#x; the PHY's SRAM at %#lx (+0x300000)\n",
	       UFS_TOP, readl(UFS_TOP), readl(UFS_TOP + 4), UFSHCI + 0x300000);
	printf("[oosexgang] ufs: the inf SMMU gates its DMA (identity-mapped in the phone's tree): a host to adopt, not\n"
	       "[oosexgang] ufs: to bring up -- zuma's CAL is not this controller's. Nothing here writes, nothing scans\n");
	if ((hce & 1) && (hcs & 0xf) == 0xf)
		printf("[oosexgang] ufs: LEFT UP: the controller enabled, the device present, the lists and UIC ready\n");
	else
		printf("[oosexgang] ufs: NOT left up as a whole (the bits above say which part is down)\n");
	return CMD_RET_SUCCESS;
}

/* ---- a look at the bootloader's own log buffer ---- */

static int do_lga_bldrlog(struct cmd_tbl *cmdtp, int flag, int argc, char *const argv[])
{
	const char *at = env_get("hakios_bldrlog");
	ulong base = argc > 2 ? hextoul(argv[1], NULL) : at ? hextoul(at, NULL) : 0x95600000;
	ulong size = argc > 2 ? hextoul(argv[2], NULL) : 0x100000;
	static const char key[] = "Starting Linux kernel";
	const u8 *p = (const u8 *)base;
	const u32 *w = (const u32 *)base;
	long last = -1, hits = 0;
	ulong i, end;

	if (!base)
		return CMD_RET_FAILURE;
	invalidate_dcache_range(base, base + size);
	printf("bldrlog at %#lx, %#lx bytes; the first words:\n", base, size);
	for (i = 0; i < 16; i++)
		printf("  +%02lx: %08x%s", i * 4, w[i], i % 4 == 3 ? "\n" : "");
	printf("  as text: \"");
	for (i = 0; i < 48 && i < size; i++)
		putc(p[i] >= 32 && p[i] < 127 ? p[i] : '.');
	printf("\"\n");
	for (i = 0; i + sizeof(key) - 1 <= size; i++) {
		if (p[i] == 'S' && !memcmp(p + i, key, sizeof(key) - 1)) {
			last = i;
			hits++;
		}
	}
	if (last < 0) {
		printf("no \"%s\" in it (the deepspace ABL may say something else)\n", key);
		return CMD_RET_SUCCESS;
	}
	for (end = last; end < size && p[end] && p[end] != '\n'; end++)
		;
	printf("\"%s\": %ld times, the last at +%#lx, that line ends at +%#lx\n", key, hits, last, end);
	printf("  after it: \"");
	for (i = end; i < end + 40 && i < size; i++)
		putc(p[i] >= 32 && p[i] < 127 ? p[i] : '.');
	printf("\"\n  (is the length of the text at +0 and its room at +8, the zuma bootloaders' layout? pstore says so above)\n");
	return CMD_RET_SUCCESS;
}

static struct cmd_tbl cmd_lga_sub[] = {
	U_BOOT_CMD_MKENT(bldrlog, 3, 0, do_lga_bldrlog, "", ""),
	U_BOOT_CMD_MKENT(dpu, 2, 0, do_lga_dpu, "", ""),
	U_BOOT_CMD_MKENT(pstore, 1, 0, do_lga_pstore, "", ""),
	U_BOOT_CMD_MKENT(ufs, 1, 0, do_lga_ufs, "", ""),
	U_BOOT_CMD_MKENT(wdt, 1, 0, do_lga_wdt, "", ""),
};

static int do_lga(struct cmd_tbl *cmdtp, int flag, int argc, char *const argv[])
{
	struct cmd_tbl *c;

	if (argc < 2)
		return CMD_RET_USAGE;
	c = find_cmd_tbl(argv[1], cmd_lga_sub, ARRAY_SIZE(cmd_lga_sub));
	if (!c)
		return CMD_RET_USAGE;
	return c->cmd(cmdtp, flag, argc - 1, argv + 1);
}

U_BOOT_CMD(lga, 7, 0, do_lga,
	"HakiOS on Google's laguna phones (Tensor G5)",
	"wdt - stop the watchdogs in $hakios_wdt (none kept as a net: a google,wdt is fed by nothing here)\n"
	"lga pstore - where the console in RAM is\n"
	"lga dpu - the DC9x00, its layers, output 0 and the SMMU; the bootloader's layer as the framebuffer\n"
	"lga dpu kick - the same, and one frame started (a command-mode panel shows only a sent frame)\n"
	"lga ufs - Google's UFS host as the bootloader left it (read only; no bring-up, no scan)\n"
	"lga bldrlog [addr size] - a look at the bootloader's log buffer (default bldr_log_reserved@95600000)"
);
