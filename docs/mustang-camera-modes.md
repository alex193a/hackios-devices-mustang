<!-- SPDX-License-Identifier: MIT-0 -->
# The Pixel 10 Pro XL's (mustang's) camera modes and settings lists

Read from this phone's own camera library (`/apex/com.google.pixel.camera.hal.apex`, `lib64/liblyric_hwl.so`),
build CP4A.261205.008.B3, pulled 2026-12-27. The library is stripped and builds each
`SensorSettingsV3` provider's mode array at startup in a static initializer, so the mode records cannot be read
as plain data; they were obtained by running the library's own initializers in a bare-metal ARM64 emulator
(qemu-system-aarch64, `-machine virt -cpu max`; SVE via CPACR_EL1.ZEN and an identity 1 GiB Normal-memory map,
because the initializers spill SVE registers and make unaligned stack stores). The relocated .so image
(RELR relocations applied, PLT stubs patched to C stubs for new/memcpy/delete/guard) was called at the four
provider initializers; the returned `std::vector`-like mode arrays (see below) and their pair vectors were dumped
from guest RAM.

## How the four providers were identified

The static factory that registers the lwis sensor drivers (around `0x107b100` in `liblyric_hwl.so`) names each
sensor by its device node path. Each driver vtable has a "make settings provider" slot whose builder loads the
provider vtable (`adrp`+`add` of the vtable pointer):

| Camera | lwis path | driver vtable | provider builder | provider vtable | initializer |
|---|---|---|---|---|---|
| main (boitata) | `/dev/lwis-sensor-boitata` | `0x18ae658` | `0x107a680` | `0x18b01a0` | `0x10b54a0` |
| front (taotie-front) | `/dev/lwis-sensor-taotie-front` | `0x18ae5c8` | `0x107a350` | `0x18af730` | `0x10af340` |
| ultra-wide (taotie-uw) | `/dev/lwis-sensor-taotie-uw` | `0x18ae6e8` | `0x107aba0` | `0x18b08c0` | `0x10c9f80` |
| telephoto (taotie-tele) | `/dev/lwis-sensor-taotie-tele` | `0x18ae778` | `0x107ae80` | `0x18b0c80` | `0x588630` |

(The `*_v` driver vtables next to each real one are the virtual-camera variants, not the physical sensors.)

Each provider's mode array elements are 1432 bytes (`0x598`). An element starts with floats `fps_min, fps_max`
(`+0x000`, `+0x004`), `width, height` as u32 (`+0x008`, `+0x00c`), and at `+0x130` u32 `frame_lines`,
`+0x134` u32 `line_pixels`, `+0x150` u32 pixel clock (Hz; /1000 gives the driver's `pixel_khz`), `+0x158` u32
"link bits/s divided by bits per pixel" (see C-PHY below). Three/five `{begin,end,cap}` vectors of 16-byte
`{uint64 reg, uint64 value}` pairs sit in the element at `+0x1e8` (the mode's settings list), `+0x228`,
`+0x278`, `+0x388` and `+0x3a8`.

The mode counts are: boitata 16, taotie-front 6, taotie-uw 7, taotie-tele 6.

## The C-PHY links and rates

All four sensors signal **C-PHY, 3 trios**. Evidence:

- The taotie init lists (below) write CCS `0x0111 = 3` (CSI_SIGNALLING_MODE = C-PHY) and the mode lists write
  `0x0114 = 2` (CSI_LANE_MODE = lanes - 1 => 3 lanes/trios), and `0x0112/0x0113 = 0x0a0a` (RAW10).
- The taotie mode list writes CCS PLL registers: `VT`: `PRE_PLL_CLK_DIV=3`, `PLL_MULTIPLIER=0x010c=268`,
  `VT_PIX_CLK_DIV=5`, `VT_SYS_CLK_DIV=2` -> pixel clock `2 * 24.576 MHz * 268 / 3 / 5 = 878.1824 MHz`
  (the mode record's `+0x150` = 878,180,000 for front and uw; tele's `+0x0305=4`, `0x0306/7=0x0165=357`
  -> 877.36 MHz). `OP`: `OP_SYS_CLK_DIV=2`, `OP_PRE_PLL_CLK_DIV=6`, `OP_PLL_MULTIPLIER=0x03be=958`
  -> 1962 Msym/s per trio; with C-PHY's 16/7 bits per symbol and 3 trios that is 13.4536 Gb/s, and the mode
  records' `+0x158` = 1,345,360,000 = that total / 10 bits per pixel (for RAW10).
- Boitata's mode record `+0x158` = 1,864,970,000 at 10 bpp -> 18.6497 Gb/s total. That is 3 C-PHY trios at
  ~2720 Msym/s (`3 * 2720e6 * 16/7 / 10 = 1.86514e9`, within 0.01%). The 12-bit boitata modes have the same
  link and `+0x158` = 1,554,141,666 = 18.6497 Gb/s / 12.

The Pixel 10's `hakios.lga_cam_phy.h` has C-PHY settings only for 2740 Msym/s (its main camera, `LGA_CPHY_MSPS`).
Mustang needs C-PHY settings for ~2720 (main) and 1962 (taotie) Msym/s; those have not been extracted yet, and
`lga_cam_link_up()` currently refuses any C-PHY rate other than 2740. The D-PHY rate table is not involved.

## Per-camera lists and the chosen mode (4:3 whole picture, 15-30 fps, RAW10)

All values `reg=value` are the pairs as stored in the library (`uint64 reg`, `uint64 val`, little-endian).
Register widths: boitata 16-bit values (Samsung-style, page register `0xfcfc`); taotie 8-bit values (each CCS
16-bit register is two consecutive byte registers, high byte at the lower address, e.g. `0340=0f 0341=3c` =
`0x0f3c` = 3900 lines).

### main - boitata

- init list: 4578 pairs at library offset `0x22ee90`; first pairs `136=1800 13e=240 6214=ffff 6216=ffff 6218=ffff 621a=0`;
  last `8d44=0`. (Starts with the clock/VT init; contains a long run of `6f12=<16-bit>` writes.) Unique among all
  starts when keyed by its first 6 pairs + length + last pair.
- chosen mode: element 5 (index from 0): `fps 15.0-30.0`, `4080 x 3072`, `frame_lines=10928 (0x2ab0)`,
  `line_pixels=6120 (0x17e8)`, `pixel_khz=2007040` (`+0x150` = 2,007,040,000 Hz).
  - settings list = 591 pairs at library offset `0x217dd0` (identical to the static block t3):
    first 6 `fcfc=4000 6000=5 6214=ffff 6216=ffff 6218=ffff 621a=0`, last `6000=85`.
  - duplicate trap: the 591-pair block at `0x21a2c0` (boitata 16:9 mode) has the same first 6 and last pairs.
    They differ at pair index 546 (0-based): t3 has `340=2ab0` (10928), the other `340=1558` (5464); also at
    index 399 (`7c30=c00` vs `8f0`, i.e. height 3072 vs 2288).
  - extra per-mode override pairs (constructed in code, not contiguous in the file): `fcfc=4000, 310=af` and
    `fcfc=4000, 31c=3f`. The t3 block itself carries `310=a6` and `31c=43`, so these two writes change the PLL
    registers after the main list.
  - `+0x138`/`+0x144` = 48 / 164, `+0x1a0` = 1,000,000 (max exposure us?), `+0x19c` = 2.
- 16 modes available, e.g. full 8160x6144 (7.5-24 fps, element 11, list t9 at `0x225b20`, 589 pairs),
  4080x3072 7.5-30 fps (elements 0/9/10/15: 589/589/592/592-pair lists t7/t7/t8/t8), 4080x2288 15-60/60/30
  (elements 1/6/13/12), 8160x4576 (element 7), 2016x1136 120-240 (element 2), 2032x1536 (element 3),
  1280x720@480 (element 8). One 4080x2288 mode (element 1) uses a 590-pair list built from the block at
  `0x240cc8` with its last pair value patched at runtime (the library computes the last value from a debug
  system property path); its field at `+0x168` = 392 (a `before`-list count, as in the Pixel 10 main list).

### front - taotie-front (3840x2736)

- init list: 236 pairs at `0x20d068`; first 6 `136=18 137=93 3304=0 33f0=7 33f1=5 111=3`, last `1248=0`.
  Unique when keyed as above. (This list is 8-bit-value register writes; `111=3` is CCS C-PHY.)
- chosen mode: element 0: `fps 7.5-30.0`, `3840 x 2736`, `frame_lines=3900 (0x0f3c)`,
  `line_pixels=7500 (0x1d4c)`, `pixel_khz=878180`. Settings list = 143 pairs at `0x20df28`:
  first 6 `112=a 113=a 114=2 3239=0 342=1d 343=4c`, last `859=29`.
  - duplicate trap: 143-pair list at `0x20ef78` (same first 6 & last); differs at pair index 12 (`346=1` vs
    `346=3`), 13 (`347=50` vs `347=90`), etc.
  - extra per-mode lists constructed in code: `30b=1 30d=9 30f=b8 ...` (17 pairs) and `346=1 347=50 ...` (51 pairs).
- other modes: 3840x2160 (elements 1/2, 118/143 pairs), 1920x1368 (118), 1920x1080 (118), 1656x1240 (118).

### ultra-wide - taotie-uw (4032x3024)

- init list: 365 pairs at `0x2431e8`; first 6 `136=18 137=93 f800=f4 f801=f4 f802=29 f803=fa`, last `1248=0`. Unique.
- chosen mode: element 0: `fps 7.5-30.0`, `4032 x 3024`, `frame_lines=3900`, `line_pixels=7500`,
  `pixel_khz=878180`. Settings list = 129 pairs at `0x2448b8`: first 6 `112=a 113=a 114=2 3239=0 342=1d 343=4c`,
  last `859=29`. Unique with these keys + length + last pair.
  - extra per-mode lists (in code): `30b=1 30d=9 30f=b8 ...` (14 pairs) and `342=1d 343=4c ...` (65 pairs).
- other modes: 4032x2272 (15-60 fps, 131 pairs; 7.5-30 fps, 131), 2016x1512 (15-60, 131; 7.5-30, 131),
  1920x1080 (131).

### telephoto - taotie-tele (4032x3024)

- init list: 228 pairs at `0x2479b8`; first 6 `136=18 137=93 3304=0 33f0=2 33f1=5 111=3`, last `520d=7`. Unique.
- chosen mode: element 0: `fps 7.5-30.0`, `4032 x 3024`, `frame_lines=3882 (0x0f2a)`, `line_pixels=7500`,
  `pixel_khz=877360`. Settings list = 117 pairs at `0x2487f8`: first 6 `112=a 113=a 114=2 3239=0 342=1d 343=4c`,
  last `859=29`.
  - duplicate trap: 117-pair list at `0x24a538`; differs at pair index 12 (`346=0` vs `346=3`), 13 (`347=30` vs
    `347=20`), 17 (`34b=cf` vs `34b=df`).
  - extra per-mode lists (in code): `30b=1 30d=4 30e=1 30f=a7 ...` (15 pairs) and `342=1d 343=4c ...` (67 pairs).
- other modes: 4032x2272 (elements 1 and 5), 1920x1080 (element 3), 2016x1512 (element 4). All six mode
  lists are 117 pairs; the mode records differ in their fields.

## What the scion driver now has and what is still open

1. `hakios.lga_cam_table.h` has the eight mustang lists (four init + four mode) and an optional probe
   (index + expected pair) for the duplicate-looking mode lists; `lga_cam_search.h` passes over a candidate
   whose probe does not match. The Pixel 10's lists are unchanged.
2. `hakios.lga_cam_mode.h` has `lga_cam_mode_for(cam, mustang)` with the mustang modes above; `lga_cam_mode(cam)`
   stays the Pixel 10's. `lga_cam_mode_set()` takes the init list too and `lga_cam_pairs()` writes three bytes a
   pair to an 8-bit sensor (the taotie lists). Driver callers (`hakios.lga_cam_capture.c`,
   `hakios.lga_cam_live.c`) fetch both lists through `hakios_lga_cam_table()`; raw test has mustang checks
   (429 checks, 76 planted mistakes).
3. Still open:
   - C-PHY PHY settings for 2720 and 1962 Msym/s are not in the Pixel 10-derived `hakios.lga_cam_phy.h`, and
     `lga_cam_link_up()` accepts only 2740 Msym/s for C-PHY; mustang's own C-PHY register values must be read
     from its library before the links can be brought up on a phone. The mustang mode's `link` fields follow the
     Pixel 10's camera placement as a placeholder (main 1, uw 4, front/tele 6).
   - Per-mode extra lists (`+0x228`/`+0x278`/`+0x388`) are built in code (not contiguous in the file); whether
     they are extra register writes the HAL sends or metadata is not yet known. For boitata they override PLL
     registers 0x310/0x31c (the driver sends them as two words after the mode list).
   - Exposure limits / margins / gains (the mode header uses the Pixel 10's same-family values) and
     `gap_frame`/`gap_line` (also Pixel 10's) are not yet extracted for the mustang modes; only `+0x138` = 48
     (boitata and taotie) and `+0x144` = 164 (boitata) were read.
