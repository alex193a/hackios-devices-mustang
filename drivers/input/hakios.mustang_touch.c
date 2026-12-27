/* SPDX-License-Identifier: MIT-0 */
/*
 * The Pixel 10 Pro XL's (mustang, Tensor G5 "lga") touch screen: a Synaptics TCM on lsion SPI bus 20 (spi@db31000),
 * polled. Its fingers reach iOS the way the other phones' do in this tree (hakios.touch_post.h). The TouchComm v1
 * protocol here is the one the Pixel 9a's (tegu) rewritten driver spoke (docs: tegu's hakios.akita_touch.c, commit
 * ed87244 of the tegu port). Needs lga_cpm=3, lga_gpio=2 and lga_spi=3 on the command line.
 *
 *   mustang_touch=1   a look: its supplies and its reset as the PMIC has them, then the chip's identify, version,
 *                     mode and application info (GET_APP_INFO, read only)
 *   mustang_touch=2   ... and the chip told to report touches (its own report format, continuous, ENABLE_REPORT),
 *                     read every POLL_MS; the fingers go to the log only
 *   mustang_touch=3   ... and the fingers go to iOS
 * Nothing is touched without mustang_touch=. mustang_touch_trace=N says the first N changes (100 with 2, none with 3).
 *
 * How the chip is reached: the stock device tree's touchscreen@0 on lsion SPI bus 20 (spi@db31000), 20 MHz
 * (spi-max-frequency 20000000, mode 0), its avdd the PMIC's LDO26S (CPM_PMIC_LDO_S(26), 3.3 V) and vdd LDO27S (27,
 * 1.8 V), its reset the DA9188's pad 17 (synaptics,reset-gpio <&da9188_gpio 0x11 1>, active low), its interrupt aoc pad
 * 65 (synaptics,irq-gpio <&aoc_pinctrl 0x41 1>), the data-in pad the bus's own aoc pad 73 (function 5).
 * Sources: the phone's own /sys/firmware/fdt (read 2026-12-27), Google's factory image mustang-cp3a.261005.005
 * (vendor_kernel_boot's LGA B0 base DTB with the mustang MP overlay, dtbo entry 30); the protocol from Google's
 * Synaptics TouchComm v1 facts as recorded for the Pixel 9a port (TouchComm v1: no CRC, 0xa5 marker, lengths LE16,
 * continued read 0xa5 0x03 ... 0x5a, host clocks 0xff while reading, writes up to 1024 bytes).
 *
 * What it does not do: it switches no supply and drives no reset. Both are the PMIC's (LDO26S/LDO27S, the DA9188's
 * pad 17), so if the PMIC says one is off or the chip is held in reset it stops before the bus is opened: the pads
 * of a chip without power must not be driven. It takes no interrupt (the report is read every 4 ms) and never gives
 * the bus away; the always-on core's firmware, when it runs (lga_aoc=5), is asked for the bus as the Pixel 10's
 * FocalTech driver does (hakios.lga_touch_bus.h), and the pads decide.
 *
 * It does send the chip's own TouchComm commands (IDENTIFY, GET_APP_INFO, SET_TR_CONFIG, SET_DYNAMIC, ENABLE_REPORT,
 * RUN_APP): its configuration registers over SPI, never the PMIC or the storage.
 *
 * Status: written from the phone's own tree and the TouchComm v1 protocol; host-untested, not run on a phone.
 */

#include <stdint.h>
#include <string.h>
#include <kern/clock.h>
#include <kern/startup.h>
#include <kern/thread.h>
#include <kern/thread_call.h>
#include <mach/mach_time.h>
#include <mach/mach_types.h>
#include <machine/machine_routines.h>
#include <pexpert/pexpert.h>
#include <sys/hakios.log.h>
#include <sys/hakios.xnu.h>
#include <sys/sysctl.h>
#include "hakios.cpm_msg.h"
#if __has_include("hakios.dark.h")       /* the iOS 16.5 tree's; the iOS 27 tree has no such question for this phone */
#include "hakios.dark.h"
#define SCREEN_DARK()   hakios_dark_saving()
#else
#define SCREEN_DARK()   false
#endif
#include "hakios.lga_cpm.h"
#include "hakios.lga_gpio.h"
#include "hakios.lga_spi.h"
#include "hakios.lga_touch_bus.h"
#include "hakios.poll_thread.h"
#include "hakios.touch_post.h"

#define TOUCH_BUS               20
#define TOUCH_SPI_HZ            20000000u       /* stock: spi-max-frequency = <0x1312d00> */
#define SUPPLY_ANALOG           CPM_PMIC_LDO_S(26)      /* avdd-supply = <&ldo_26s> */
#define SUPPLY_IO               CPM_PMIC_LDO_S(27)      /* vdd-supply  = <&ldo_27s> */
#define PMIC_RESET_PAD          17              /* synaptics,reset-gpio: da9188_gpio 0x11, active low */
#define DATA_IN_PAD             73              /* aoc, the bus's data-in pad on its SPI function */
#define DATA_IN_FUNCTION        5
#define EVENT_PAD               65              /* aoc: synaptics,irq-gpio 0x41, only looked at */
#define START_WAIT_MS           1500            /* after the bus's own start */
#define IDENTIFY_GAP_MS         100
#define POLL_MS                 4
#define DARK_POLL_MS            32              /* the screen dark and no finger down (touch_dark_poll=) */
#define LOST_POLL_MS            500             /* the chip no longer answers */
#define LOST_AFTER              25              /* failed reads in a row */
#define OWNER_EVERY             256             /* reads between two looks at whose the bus is */
#define SUMMARY_MS              60000
#define TOUCH_PRIORITY          92              /* as the S9's: at the default a finger's moves came in bursts under load */
#define PANEL_WIDTH             1344            /* google,mtea (the phone's own /chosen/display/panel@0) */
#define PANEL_HEIGHT            2992
#define MAX_FINGERS             10

/* ---- the TouchComm v1 protocol (from the Pixel 9a's Synaptics S3908 driver, tegu port ed87244) --------------- */

#define TCM_MARKER              0xa5
#define TCM_MAX_READ            2048
#define TCM_STATUS_IDLE         0x00
#define TCM_STATUS_OK           0x01
#define TCM_STATUS_CONTINUED    0x03
#define TCM_REPORT_IDENTIFY     0x10
#define TCM_REPORT_TOUCH        0x11
#define TCM_CMD_IDENTIFY        0x02
#define TCM_CMD_RUN_APP         0x14
#define TCM_CMD_GET_APP_INFO    0x20
#define TCM_CMD_SET_DYNAMIC     0x24
#define TCM_CMD_GET_TR_CONFIG   0x25
#define TCM_CMD_SET_TR_CONFIG   0x26
#define TCM_CMD_ENABLE_REPORT   0x05
#define TCM_DC_CONTINUOUSLY     0xf5

static uint8_t tcm_tx[TCM_MAX_READ + 8], tcm_rx[TCM_MAX_READ + 8];
static uint8_t tcm_msg[TCM_MAX_READ];   /* the last message's payload */
static uint32_t tcm_msg_length;
static uint8_t tcm_config[256];         /* the touch report's format, as the chip has it */
static uint32_t tcm_config_length, tcm_max_objects = MAX_FINGERS;
static bool tcm_own_format;
static uint32_t tcm_format_max = 13;    /* the app info's max_touch_report_config_size: the format padded to it */
static uint32_t tcm_max_x = PANEL_WIDTH, tcm_max_y = PANEL_HEIGHT;      /* the report's coordinate range */
static uint32_t tcm_codes[6], tcm_unmarked;     /* (diagnosis) messages read: idle, ok, other status, identify, touch, other report */
static uint8_t tcm_last_head[4];

/* ---- the driver's state -------------------------------------------------------------------------------------------- */

static thread_call_t start_call;
static uint32_t mode;
static uint32_t trace_left;
static uint32_t dark_poll_ms = DARK_POLL_MS;

struct finger_state {
	bool down;
	uint16_t x, y;                          /* 0 to 65535, edge to edge */
	uint32_t pixel_x, pixel_y;
};
static struct finger_state fingers[MAX_FINGERS];
static struct {
	uint32_t reads, reports, failed, failed_in_a_row, changes, event_low;
	bool lost;
	bool away;                              /* the bus is not the main CPU's */
} seen;

/* the same name as the S9's and the lga FocalTech driver's: the first-boot report reads it. A kernel has one of them */
static uint32_t touch_events;
SYSCTL_DECL(_kern_hakios);
SYSCTL_UINT(_kern_hakios, OID_AUTO, touch_events, CTLFLAG_RD | CTLFLAG_LOCKED, &touch_events, 0,
    "finger events read from the Synaptics TCM");

/* a kernel built without the always-on core's driver (CONFIG_HAKIOS_LGA_TOUCH_BUS): nobody runs there, nobody to ask */
__attribute__((weak)) const char *
hakios_lga_touch_bus_open(void)
{
	return "this kernel has no driver for the always-on core";
}

__attribute__((weak)) bool
hakios_lga_touch_bus_unsettled(void)
{
	return false;
}

__attribute__((weak)) const char *
hakios_lga_touch_bus_ask(void)
{
	return "there is no always-on core to ask for the bus";
}

static void
msleep(uint32_t ms)
{
	delay_for_interval(ms, NSEC_PER_MSEC);
}

static void
usleep(uint32_t us)
{
	delay_for_interval(us, NSEC_PER_USEC);
}

static uint64_t
now_ms(void)
{
	uint64_t ns;

	absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
	return ns / NSEC_PER_MSEC;
}

static uint16_t
le16(const uint8_t *p)
{
	return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t
le32(const uint8_t *p)
{
	return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

/* one message over the bus: bytes out and in at the same time, the chip select held throughout by the bus driver */
static bool
touch_xfer(const uint8_t *tx, uint8_t *rx, size_t n)
{
	static const struct dw_ssi_mode spi = { TOUCH_SPI_HZ, false, false, false };

	return hakios_lga_spi_transfer(TOUCH_BUS, &spi, tx, rx, n) == NULL;
}

/* a message from the chip: its code (0xff: none, or not one), its payload in tcm_msg */
static uint8_t
tcm_read_message(void)
{
	uint32_t length;
	uint8_t code;

	memset(tcm_tx, 0xff, 4);
	if (!touch_xfer(tcm_tx, tcm_rx, 4)) {
		return 0xff;
	}
	memcpy(tcm_last_head, tcm_rx, 4);
	if (tcm_rx[0] != TCM_MARKER) {
		tcm_unmarked++;
		return 0xff;
	}
	code = tcm_rx[1];
	tcm_codes[code == 0 ? 0 : code == 1 ? 1 : code < 0x10 ? 2 : code == 0x10 ? 3 : code == 0x11 ? 4 : 5]++;
	length = tcm_rx[2] | tcm_rx[3] << 8;
	tcm_msg_length = 0;
	if (length == 0) {
		return code;
	}
	if (length + 3 > TCM_MAX_READ) {
		say("mustang_touch: a message of %u bytes (code %#x): too long\n", length, code);
		return 0xff;
	}
	usleep(80);                             /* the bus's turnaround */
	memset(tcm_tx, 0xff, length + 3);
	if (!touch_xfer(tcm_tx, tcm_rx, length + 3) || tcm_rx[0] != TCM_MARKER || tcm_rx[1] != TCM_STATUS_CONTINUED) {
		static unsigned said;

		if (said++ < 8) {
			say("mustang_touch: the rest of a message (code %#x, %u bytes) did not come: %02x %02x\n", code, length,
			    tcm_rx[0], tcm_rx[1]);
		}
		return 0xff;
	}
	memcpy(tcm_msg, tcm_rx + 2, length);
	tcm_msg_length = length;
	return code;
}

static void tcm_touch_report(void);

/* no finger is left down for good when the reports stop coming */
static void
lift_all(void)
{
	for (uint32_t i = 0; i < MAX_FINGERS; i++) {
		if (!fingers[i].down) {
			continue;
		}
		fingers[i].down = false;
		const struct hakios_touch_place at = { fingers[i].x, fingers[i].y, fingers[i].pixel_x, fingers[i].pixel_y };
		if (trace_left > 0) {
			trace_left--;
			say("mustang_touch: t %llu ms: finger %u up at %u,%u\n", (unsigned long long)now_ms(), i,
			    at.pixel_x, at.pixel_y);
		}
		if (mode >= 3) {
			hakios_touch_post_finger(HAKIOS_TOUCH_UP, i, &at);
		}
		seen.changes++;
		touch_events++;
	}
}

/* a command, and its answer's code (0xff: none in 3 s); touch reports that come meanwhile are handled */
static uint8_t
tcm_command(uint8_t command, const uint8_t *payload, uint32_t n)
{
	if (n + 3 > 1024) {
		return 0xff;
	}
	tcm_tx[0] = command;
	tcm_tx[1] = (uint8_t)n;
	tcm_tx[2] = (uint8_t)(n >> 8);
	if (n) {
		memcpy(tcm_tx + 3, payload, n);
	}
	if (!touch_xfer(tcm_tx, NULL, n + 3)) {
		return 0xff;
	}
	for (int tries = 0; tries < 1500; tries++) {
		uint8_t code;

		msleep(2);
		code = tcm_read_message();
		if (code == 0xff || code == TCM_STATUS_IDLE) {
			continue;
		}
		if (code == TCM_REPORT_TOUCH) {
			tcm_touch_report();
			continue;
		}
		if (code >= 0x10) {             /* another report (an identify after a reset): not the answer */
			continue;
		}
		return code;
	}
	return 0xff;
}

/* bits from the report, least significant first (syna_tcm_get_touch_data) */
static uint32_t
tcm_bits(const uint8_t *report, uint32_t size, uint32_t offset, uint32_t bits)
{
	uint32_t out = 0, done = 0;

	if (bits == 0 || bits > 32 || offset + bits > size * 8) {
		return 0;
	}
	while (done < bits) {
		uint32_t byte = report[(offset + done) / 8], shift = (offset + done) % 8, take = 8 - shift;

		if (take > bits - done) {
			take = bits - done;
		}
		out |= ((byte >> shift) & ((1u << take) - 1)) << done;
		done += take;
	}
	return out;
}

struct tcm_object {
	uint32_t id, cls, x, y;
};

/* the objects of a touch report, as the chip's format or the one set here describes them */
static uint32_t
tcm_decode(struct tcm_object *o, uint32_t max)
{
	const uint8_t *r = tcm_msg;
	uint32_t size = tcm_msg_length, count = 0;

	if (tcm_own_format) {
		uint32_t n = size ? r[0] : 0;

		if (size == 0 || n > (size - 1) / 6) {
			return 0;               /* a count longer than the report: drop it whole */
		}
		for (uint32_t i = 0; i < n && count < max; i++) {
			const uint8_t *b = r + 1 + 6 * i;

			o[count++] = (struct tcm_object){ b[0], b[1], (uint32_t)b[2] | (uint32_t)b[3] << 8,
				(uint32_t)b[4] | (uint32_t)b[5] << 8 };
		}
		return count;
	}
	/* the chip's own format, walked as syna_tcm_parse_touch_report does (unknown fields skipped by their bits) */
	{
		uint32_t idx = 0, offset = 0, loop_start = 0, active = 0, done = 0, obj = 0, ox = 0, oy = 0, oc = 0;
		bool have_active = false, in_loop = false;

		while (idx < tcm_config_length && count < max) {
			uint8_t code = tcm_config[idx++];
			uint32_t bits, v;

			if (code == 0x00) {
				break;
			}
			if (code == 0x01 || code == 0x02) {
				loop_start = idx;
				in_loop = true;
				done = 0;
				continue;
			}
			if (code == 0x03) {
				if (oc != 0) {
					o[count++] = (struct tcm_object){ obj, oc, ox, oy };
				}
				oc = 0;
				done++;
				if (in_loop && ((have_active && done < active) ||
				    (!have_active && offset + 8 <= size * 8 && done < tcm_max_objects))) {
					idx = loop_start;
				} else {
					in_loop = false;
				}
				continue;
			}
			if (code == 0x04) {
				offset = (offset + 7) / 8 * 8;
				continue;
			}
			if (idx >= tcm_config_length) {
				break;
			}
			bits = tcm_config[idx++];
			v = tcm_bits(r, size, offset, bits);
			offset += bits;
			switch (code) {
			case 0x06: obj = v; break;
			case 0x07: oc = v; break;
			case 0x08: ox = v; break;
			case 0x09: oy = v; break;
			case 0x18: active = v; have_active = true; break;
			default: break;
			}
		}
	}
	return count;
}

static void
tell_finger(uint32_t type, uint32_t id, uint32_t raw_x, uint32_t raw_y)
{
	uint32_t px = (uint32_t)((uint64_t)raw_x * PANEL_WIDTH / (tcm_max_x > 0 ? tcm_max_x : PANEL_WIDTH));
	uint32_t py = (uint32_t)((uint64_t)raw_y * PANEL_HEIGHT / (tcm_max_y > 0 ? tcm_max_y : PANEL_HEIGHT));
	struct finger_state *f = &fingers[id];

	if (px >= PANEL_WIDTH) {
		px = PANEL_WIDTH - 1;
	}
	if (py >= PANEL_HEIGHT) {
		py = PANEL_HEIGHT - 1;
	}
	uint16_t sx = (uint16_t)((uint64_t)px * 65535u / (PANEL_WIDTH - 1));
	uint16_t sy = (uint16_t)((uint64_t)py * 65535u / (PANEL_HEIGHT - 1));
	const struct hakios_touch_place at = { sx, sy, px, py };
	static const char *const what[] = {
		[HAKIOS_TOUCH_DOWN] = "down", [HAKIOS_TOUCH_MOVE] = "moved", [HAKIOS_TOUCH_UP] = "up",
	};

	if (trace_left > 0) {
		trace_left--;
		say("mustang_touch: t %llu ms: finger %u %s at %u,%u\n", (unsigned long long)now_ms(), id,
		    what[type], px, py);
	}
	if (mode >= 3) {
		hakios_touch_post_finger(type, id, &at);
	}
	seen.changes++;
	touch_events++;
	f->down = type != HAKIOS_TOUCH_UP;
	f->x = sx;
	f->y = sy;
	f->pixel_x = px;
	f->pixel_y = py;
}

/* a touch report: the objects in it become fingers, those absent from it lifted */
static void
tcm_touch_report(void)
{
	struct tcm_object o[MAX_FINGERS];
	uint32_t n = tcm_decode(o, MAX_FINGERS), present = 0;

	seen.reports++;
	for (uint32_t i = 0; i < n; i++) {
		uint32_t id = o[i].id;

		/* 1 finger, 2 gloved, 5 a small object; not 0 (lifted), 3 a stylus, 6 a palm, 8 an edge, 9 hovering */
		if (!(o[i].cls == 1 || o[i].cls == 2 || o[i].cls == 5) || id >= MAX_FINGERS || (present & (1u << id))) {
			continue;
		}
		present |= 1u << id;
	}
	for (uint32_t id = 0; id < MAX_FINGERS; id++) {
		if (fingers[id].down && !(present & (1u << id))) {
			const struct hakios_touch_place at = { fingers[id].x, fingers[id].y, fingers[id].pixel_x,
				fingers[id].pixel_y };
			if (trace_left > 0) {
				trace_left--;
				say("mustang_touch: t %llu ms: finger %u up at %u,%u\n", (unsigned long long)now_ms(), id,
				    at.pixel_x, at.pixel_y);
			}
			if (mode >= 3) {
				hakios_touch_post_finger(HAKIOS_TOUCH_UP, id, &at);
			}
			seen.changes++;
			touch_events++;
			fingers[id].down = false;
		}
	}
	for (uint32_t i = 0; i < n; i++) {
		uint32_t id = o[i].id;

		if (!(present & (1u << id)) || !(o[i].cls == 1 || o[i].cls == 2 || o[i].cls == 5)) {
			continue;
		}
		tell_finger(fingers[id].down ? HAKIOS_TOUCH_MOVE : HAKIOS_TOUCH_DOWN, id, o[i].x, o[i].y);
	}
}

/* the chip after a reset, or seen first: identified, in its application firmware, its size known, the report's format
 * set, every scan reported and the touch report enabled */
static const char *
tcm_configure(void)
{
	static const uint8_t format[] = {
		0x18, 8,                /* the number of active objects */
		0x01,                   /* for each active object: */
		0x06, 8, 0x07, 8,       /*   its index, its class */
		0x08, 16, 0x09, 16,     /*   x, y */
		0x03, 0x00,
	};
	uint8_t code = 0xff;

	code = tcm_read_message();
	if (code != TCM_REPORT_IDENTIFY) {
		code = tcm_command(TCM_CMD_IDENTIFY, NULL, 0);
	}
	if (code != TCM_STATUS_OK && code != TCM_REPORT_IDENTIFY) {
		return "no TouchComm chip answers (identify): is it powered and out of reset?";
	}
	if (tcm_msg_length >= 24) {
		say("mustang_touch: TouchComm v%u, mode %#x, \"%.16s\", build %u, writes of %u bytes at most\n", tcm_msg[0],
		    tcm_msg[1], (const char *)tcm_msg + 2, le32(tcm_msg + 18), le16(tcm_msg + 22));
	}
	if (tcm_msg_length >= 2 && tcm_msg[1] != 0x01) {
		say("mustang_touch: not in its application firmware (mode %#x): started\n", tcm_msg[1]);
		(void)tcm_command(TCM_CMD_RUN_APP, NULL, 0);
		msleep(200);
		code = tcm_command(TCM_CMD_IDENTIFY, NULL, 0);
		if (code != TCM_STATUS_OK || tcm_msg_length < 2 || tcm_msg[1] != 0x01) {
			return "the chip did not come up in its application firmware";
		}
	}
	code = tcm_command(TCM_CMD_GET_APP_INFO, NULL, 0);
	if (code == TCM_STATUS_OK && tcm_msg_length >= 38) {
		tcm_max_x = le16(tcm_msg + 32) + 1;
		tcm_max_y = le16(tcm_msg + 34) + 1;
		tcm_max_objects = le16(tcm_msg + 36);
		tcm_format_max = le16(tcm_msg + 12);
		say("mustang_touch: application status %u, %u x %u, %u objects at most\n", le16(tcm_msg + 2), tcm_max_x,
		    tcm_max_y, tcm_max_objects);
		if (tcm_max_x < 100 || tcm_max_y < 100) {
			tcm_max_x = PANEL_WIDTH;
			tcm_max_y = PANEL_HEIGHT;
		}
		if (tcm_max_objects == 0 || tcm_max_objects > MAX_FINGERS) {
			tcm_max_objects = MAX_FINGERS;
		}
	} else {
		tcm_max_x = PANEL_WIDTH;
		tcm_max_y = PANEL_HEIGHT;
		say("mustang_touch: no application info (%#x); %u x %u taken\n", code, tcm_max_x, tcm_max_y);
	}
	{
		/* padded with zeros (TOUCH_REPORT_END) to the chip's size for it, as Google's driver sends it */
		static uint8_t padded[256];
		uint32_t n = tcm_format_max >= sizeof(format) && tcm_format_max <= sizeof(padded) ? tcm_format_max :
		    (uint32_t)sizeof(format);

		memset(padded, 0, sizeof(padded));
		memcpy(padded, format, sizeof(format));
		code = tcm_command(TCM_CMD_SET_TR_CONFIG, padded, n);
		say("mustang_touch: the report's format sent, %u bytes (the chip's size %u): %#x\n", n, tcm_format_max, code);
	}
	tcm_own_format = code == TCM_STATUS_OK;
	if (tcm_own_format) {
		say("mustang_touch: the report's format set: a count, then index, class, x, y\n");
	} else {
		code = tcm_command(TCM_CMD_GET_TR_CONFIG, NULL, 0);
		tcm_config_length = code == TCM_STATUS_OK && tcm_msg_length <= sizeof(tcm_config) ? tcm_msg_length : 0;
		memcpy(tcm_config, tcm_msg, tcm_config_length);
		say("mustang_touch: the report's format: ours not taken; the chip's, %u bytes\n", tcm_config_length);
		if (tcm_config_length == 0) {
			return "the chip has no readable touch report format";
		}
	}
	{
		/* every scan reported, a resting finger too (Android: "Enable continuous report") */
		const uint8_t dc[3] = { TCM_DC_CONTINUOUSLY, 1, 0 };

		code = tcm_command(TCM_CMD_SET_DYNAMIC, dc, sizeof(dc));
		say("mustang_touch: continuous reports %s (%#x)\n", code == TCM_STATUS_OK ? "on" : "NOT on", code);
	}
	{
		const uint8_t touch = TCM_REPORT_TOUCH;

		code = tcm_command(TCM_CMD_ENABLE_REPORT, &touch, 1);
		say("mustang_touch: touch reports enabled: %#x\n", code);
	}
	return NULL;
}

/* a look with no configuration sent: the chip's identify and application info only (mode 1) */
static const char *
tcm_look(void)
{
	uint8_t code = tcm_read_message();

	if (code != TCM_REPORT_IDENTIFY) {
		code = tcm_command(TCM_CMD_IDENTIFY, NULL, 0);
	}
	if (code != TCM_STATUS_OK && code != TCM_REPORT_IDENTIFY) {
		return "no TouchComm chip answers (identify): is it powered and out of reset?";
	}
	if (tcm_msg_length >= 24) {
		say("mustang_touch: TouchComm v%u, mode %#x, \"%.16s\", build %u, writes of %u bytes at most\n", tcm_msg[0],
		    tcm_msg[1], (const char *)tcm_msg + 2, le32(tcm_msg + 18), le16(tcm_msg + 22));
	}
	if (tcm_msg_length >= 2 && tcm_msg[1] != 0x01) {
		return "the chip is not in its application firmware (mustang_touch=2 starts it)";
	}
	code = tcm_command(TCM_CMD_GET_APP_INFO, NULL, 0);
	if (code == TCM_STATUS_OK && tcm_msg_length >= 38) {
		tcm_max_x = le16(tcm_msg + 32) + 1;
		tcm_max_y = le16(tcm_msg + 34) + 1;
		tcm_max_objects = le16(tcm_msg + 36);
		tcm_format_max = le16(tcm_msg + 12);
		say("mustang_touch: application status %u, %u x %u, %u objects at most\n", le16(tcm_msg + 2), tcm_max_x,
		    tcm_max_y, tcm_max_objects);
	} else {
		say("mustang_touch: no application info (%#x)\n", code);
	}
	return NULL;
}

/* ---- the bus, the power and the thread ----------------------------------------------------------------------------- */

/* false only if the PMIC says it is off; a PMIC that cannot be asked is said and does not stop anything */
static bool
supply_ok(const char *name, uint16_t rail)
{
	bool on = false;
	const char *why = hakios_lga_cpm_rail_is_on(rail, &on);
	if (why != NULL) {
		say("mustang_touch: is %s on? %s\n", name, why);
		return true;
	}
	say("mustang_touch: %s is %s\n", name, on ? "on" : "off");
	return on;
}

static const char *
powered(void)
{
	struct cpm_pmic_pad reset;
	uint32_t aoc = 0;
	const char *why = hakios_lga_cpm_power_get(CPM_SS_AOC, &aoc);
	if (why != NULL) {
		return why;             /* no CPM, no bus either */
	}
	say("mustang_touch: the always-on core's subsystem is in state %u\n", aoc);
	if (aoc != 2 && aoc != 3) {
		return "the always-on core's part of the chip has no power: its pads not touched";
	}
	bool analog = supply_ok("LDO26S (avdd, 3.3 V)", SUPPLY_ANALOG), io = supply_ok("LDO27S (vdd, 1.8 V)", SUPPLY_IO);
	if (!analog || !io) {
		return "the chip has no power, and switching a supply on is a PMIC write this kernel does not make";
	}
	why = hakios_lga_cpm_pmic_pad(PMIC_RESET_PAD, &reset);
	if (why != NULL) {
		say("mustang_touch: is it held in reset? %s\n", why);
		return NULL;
	}
	say("mustang_touch: its reset, the PMIC's pad %u, is %s, %s\n", PMIC_RESET_PAD, reset.output ? "driven" : "an input",
	    reset.high ? "high" : "low");
	return reset.output && !reset.high ? "the chip is held in reset, and letting it go is a PMIC write this kernel does not make" :
	    NULL;
}

static bool
bus_is_ours(void)
{
	struct lga_pad_state pad;
	return hakios_lga_gpio_read(LGA_GPIO_AOC, DATA_IN_PAD, &pad) == NULL &&
	       lga_pad_function_of(pad.function) == DATA_IN_FUNCTION;
}

/* the always-on core asked for the bus; its pads put back on SPI if it had them. The end of it is what the pads say */
static void
get_bus(void)
{
	const char *why = hakios_lga_touch_bus_ask();
	if (why == NULL && !bus_is_ours()) {
		why = hakios_lga_spi_pads_back(TOUCH_BUS);
	}
	bool away = !bus_is_ours();
	if (!away) {
		say("mustang_touch: the bus is the main CPU's%s%s\n", why != NULL ? " by its pads, though " : "",
		    why != NULL ? why : "");
	} else if (!seen.away) {
		say("mustang_touch: the data pad is not on SPI: every finger lifted, nothing read, the bus asked for every %u ms: %s\n",
		    LOST_POLL_MS, why != NULL ? why : "it did not go back to SPI");
	}
	seen.away = away;
}

/* true: the bus may be used now */
static bool
have_bus(void)
{
	bool look = seen.away || seen.reads % OWNER_EVERY == 0 || seen.failed_in_a_row > 0;
	bool unsettled = hakios_lga_touch_bus_unsettled();
	if (unsettled || (look && !bus_is_ours())) {
		lift_all();
		get_bus();
	} else if (look) {
		seen.away = false;
	}
	return !seen.away;
}

static void
look_at_event_pad(void)
{
	struct lga_pad_state pad;
	if (mode == 2 && hakios_lga_gpio_read(LGA_GPIO_AOC, EVENT_PAD, &pad) == NULL && !pad.level) {
		seen.event_low++;
	}
}

static uint32_t
pause_ms(void)
{
	bool any = false;
	for (uint32_t i = 0; i < MAX_FINGERS; i++) {
		any = any || fingers[i].down;
	}
	if (seen.lost) {
		return LOST_POLL_MS;
	}
	return dark_poll_ms > POLL_MS && !any && SCREEN_DARK() ? dark_poll_ms : POLL_MS;
}

static void
summary(void)
{
	say("mustang_touch: a minute: %u looks, %u reports, %u failed, %u changes; messages: idle %u, ok %u, other status %u, "
	    "identify %u, touch %u, other report %u; no marker %u; the last header %02x %02x %02x %02x; interrupt low %u times\n",
	    seen.reads, seen.reports, seen.failed, seen.changes, tcm_codes[0], tcm_codes[1], tcm_codes[2], tcm_codes[3],
	    tcm_codes[4], tcm_codes[5], tcm_unmarked, tcm_last_head[0], tcm_last_head[1], tcm_last_head[2], tcm_last_head[3],
	    seen.event_low);
}

/* a message if there is one: a touch report handled, the chip's own reset noticed and set up again */
static void
read_once(void)
{
	uint8_t code;

	seen.reads++;
	code = tcm_read_message();
	if (code == 0xff) {
		seen.failed++;
		if (++seen.failed_in_a_row == LOST_AFTER) {
			say("mustang_touch: %u reads failed in a row: every finger lifted, asked every %u ms from now on\n",
			    LOST_AFTER, LOST_POLL_MS);
			seen.lost = true;
			lift_all();
		}
		return;
	}
	if (seen.lost) {
		say("mustang_touch: the chip answers again\n");
	}
	seen.lost = false;
	seen.failed_in_a_row = 0;
	if (code == TCM_REPORT_TOUCH) {
		tcm_touch_report();
	} else if (code == TCM_REPORT_IDENTIFY) {
		say("mustang_touch: the chip reset itself: set up again\n");
		lift_all();
		const char *why = tcm_configure();
		if (why != NULL) {
			say("mustang_touch: %s\n", why);
		}
	}
}

static void
watch(void)
{
	uint64_t last = now_ms(), said = last;
	for (;;) {
		if (!have_bus()) {
			delay_for_interval(LOST_POLL_MS, NSEC_PER_MSEC);
			continue;
		}
		uint64_t now = now_ms();
		look_at_event_pad();
		read_once();
		last = now;
		if (now - said >= SUMMARY_MS) {
			said = now;
			if (seen.changes > 0 || seen.failed > 0) {
				summary();
			}
		}
		delay_for_interval(pause_ms(), NSEC_PER_MSEC);
	}
}

static void
service(void *arg __unused, wait_result_t result __unused)
{
	struct lga_pad_state pad;
	const char *why = powered();
	if (why == NULL) {
		why = hakios_lga_spi_open(TOUCH_BUS);
	}
	if (why == NULL) {
		why = mode >= 2 ? tcm_configure() : tcm_look();
	}
	if (why == NULL && hakios_lga_gpio_read(LGA_GPIO_AOC, EVENT_PAD, &pad) == NULL) {
		say("mustang_touch: its interrupt's pad: function %u, %s\n", lga_pad_function_of(pad.function),
		    pad.level ? "high" : "low");
	}
	if (why == NULL && mode >= 2) {
		say("mustang_touch: read every %u ms, the fingers go to %s\n", POLL_MS, mode >= 3 ? "iOS" : "the log only");
		const char *alone = hakios_lga_touch_bus_open();
		if (alone != NULL) {
			say("mustang_touch: the bus is not shared: %s\n", alone);
		}
		watch();
	}
	if (why != NULL) {
		say("mustang_touch: %s\n", why);
	}
	thread_terminate(current_thread());
}

static void
start(thread_call_param_t p0 __unused, thread_call_param_t p1 __unused)
{
	thread_t thread;
	if (kernel_thread_start_priority(service, NULL, TOUCH_PRIORITY, &thread) != KERN_SUCCESS) {
		say("mustang_touch: no thread to work in: nothing started\n");
		return;
	}
	thread_deallocate(thread);
}

__startup_func
static void
mustang_touch_init(void)
{
	uint64_t deadline;
	if (!PE_parse_boot_argn("mustang_touch", &mode, sizeof(mode)) || mode == 0) {
		return;
	}
	trace_left = mode == 2 ? 100 : 0;
	PE_parse_boot_argn("mustang_touch_trace", &trace_left, sizeof(trace_left));
	PE_parse_boot_argn("touch_dark_poll", &dark_poll_ms, sizeof(dark_poll_ms));
	start_call = thread_call_allocate(start, NULL);
	if (start_call == NULL) {
		say("mustang_touch: no call to start from: nothing started\n");
		return;
	}
	clock_interval_to_deadline(START_WAIT_MS, NSEC_PER_MSEC, &deadline);
	thread_call_enter_delayed(start_call, deadline);
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, mustang_touch_init);
