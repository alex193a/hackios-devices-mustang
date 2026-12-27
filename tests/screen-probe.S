/*
 * devices/mustang/tests/screen-probe.S: the first thing to run on the Pixel 10 Pro XL when HakiOS's U-Boot does not get as far
 * as its banner. A bare arm64 Image (Linux's header, as Google's bootloader wants) that shows on the panel alone what it
 * found, and then stays: no reset, no return.
 *
 * The Pixel 10 Pro XL has no splash address written down anywhere (no splash or simple-framebuffer node in any tree of the
 * Tensor G5): what ABL leaves is the VeriSilicon DC9x00 (0xee00000) with a layer pointing at the buffer it drew the splash
 * into. This probe does what u-boot/.../hakios_lga.c does, in fifty lines and with no console: reads the SMMU's CR0
 * (0xed80000, bit 0) and each layer's shadow registers (layer i at 0xee00000 + i * 0x4000: config +0x18088 -- bit 0
 * enable, format 29:24, 0 = A8R8G8B8 --, size +0x1805c width 15:0 / height 31:16, stride +0x18044, buffer address
 * +0x1802c low and +0x18030 high), takes the first enabled A8R8G8B8 layer with the SMMU off, fills it, kicks a frame
 * (OUTPUT0_START 0xb6000, OUTPUT0_SW_CONFIG 0xb6004 -- what Google's dc_hw_start_trigger does; a command-mode panel shows
 * only a sent frame) and blinks a square for ever.
 *
 *   the whole screen   the exception level it was started at: green EL2, blue EL1, red anything else
 *   the top 300 rows   the DSI 0 frame counter (0xb6434): white when it moves across a second after the kick
 *                      (the panel took the frame), yellow when it does not (the kick's registers are not the right ones)
 *   a square, blinking  it is still running
 *   nothing at all     no layer was found (nothing enabled, or not A8R8G8B8, or the SMMU is on and the address is not
 *                      the buffer's): the U-Boot built in this repository prints the layers on pstore instead
 *                      (lga dpu), and that is where to look
 *
 * Writes nothing but the found layer's buffer and those display registers. MMU and caches are off at entry (the arm64
 * boot protocol), so the writes reach RAM, which the display reads.
 *
 * Build: devices/mustang/tests/mk-screen-probe.sh
 */
#define DPU     0xee00000
#define SMMU    0xed80000
#define LAYER_STRIDE    0x4000
#define L_ADDR_LO       0x1802c
#define L_ADDR_HI       0x18030
#define L_STRIDE        0x18044
#define L_SIZE          0x1805c
#define L_CONFIG        0x18088
#define OUT0_START      0xb6000
#define OUT0_SW_CONFIG  0xb6004
#define DSI0_FRAME_CNT  0xb6434

	.text
	.globl _start
_start:
	b	start                   /* code0: past the header */
	.long	0                       /* code1 */
	.quad	0                       /* text_offset */
	.quad	_end - _start           /* image_size */
	.quad	0xa                     /* flags: little-endian, 4 KiB pages, anywhere in RAM */
	.quad	0, 0, 0                 /* reserved */
	.ascii	"ARM\x64"               /* magic */
	.long	0                       /* reserved */

start:
	msr	daifset, #0xf

	/* the colour of the exception level, kept in x20 */
	mrs	x0, CurrentEL
	lsr	x0, x0, #2
	ldr	w20, =0xff0000ff         /* EL1: blue */
	cmp	x0, #1
	b.eq	1f
	ldr	w20, =0xff00ff00         /* EL2: green */
	cmp	x0, #2
	b.eq	1f
	ldr	w20, =0xffff0000         /* else: red */
1:

	/* the SMMU gates the controller's reads: with it on (bit 0) a layer's address is not the buffer's */
	ldr	x21, =SMMU
	ldr	w1, [x21]
	tbnz	w1, #0, nowhere

	/* walk the layers: the first enabled one in A8R8G8B8 */
	mov	x22, #0                  /* layer index */
	ldr	x23, =DPU                /* layer 0's registers */
	mov	x26, #0x18000
2:	add	x24, x23, x26            /* the shadow-register block of this layer */
	ldr	w3, [x24, #(L_CONFIG - 0x18000)]
	tbz	w3, #0, 3f               /* not enabled */
	ubfx	x4, x3, #24, #6
	cbnz	x4, 3f                   /* a format that is not A8R8G8B8 */
	b	found
3:	add	x22, x22, #1
	add	x23, x23, #LAYER_STRIDE
	cmp	x22, #8
	b.lt	2b
	b	nowhere

found:
	ldr	w5, [x24, #(L_ADDR_LO - 0x18000)]
	ldr	w6, [x24, #(L_ADDR_HI - 0x18000)]
	orr	x5, x5, x6, lsl #32       /* the buffer, physical */
	ldr	w7, [x24, #(L_STRIDE - 0x18000)]   /* a row, in bytes */
	ldr	w8, [x24, #(L_SIZE - 0x18000)]
	and	x9, x8, #0xffff           /* width */
	lsr	x10, x8, #16              /* height */
	cbz	x9, nowhere
	cbz	x10, nowhere

	/* fill the whole buffer with the exception level's colour, row by row */
	mov	x11, x5
	mov	x12, x10
4:	mov	x13, x9
	mov	x14, x11
5:	str	w20, [x14], #4
	subs	x13, x13, #1
	b.ne	5b
	add	x11, x11, x7
	subs	x12, x12, #1
	b.ne	4b
	dsb	sy

	/* kick a frame, as Google's dc_hw_start_trigger does, and read the DSI 0 counter before and after */
	ldr	x21, =DPU
	ldr	x25, =0xb6000
	add	x21, x21, x25
	ldr	w15, [x21, #(DSI0_FRAME_CNT - 0xb6000)]
	mov	w16, #1
	str	w16, [x21]
	str	w16, [x21, #4]
	ldr	x17, =20000000           /* a wait, whatever the timer */
6:	subs	x17, x17, #1
	b.ne	6b
	ldr	w17, [x21, #(DSI0_FRAME_CNT - 0xb6000)]
	cmp	w17, w15
	b.ne	7f
	ldr	w1, =0xffffff00          /* yellow: the counter did not move */
	b	8f
7:	ldr	w1, =0xffffffff          /* white: the counter moved across the kick */
8:
	/* the top 300 rows say which: fill from x5 (the buffer) with the row stride in x7 */
	mov	x11, x5
	mov	x12, #300
9:	mov	x13, x9
	mov	x14, x11
10:	str	w1, [x14], #4
	subs	x13, x13, #1
	b.ne	10b
	add	x11, x11, x7
	subs	x12, x12, #1
	b.ne	9b
	dsb	sy
	/* kick again so the bands show */
	mov	w16, #1
	str	w16, [x21]
	str	w16, [x21, #4]

	/* the blinking square, 200 x 200 pixels at a quarter down and a third across: black, then magenta, for ever */
	ldr	w18, =0xff000000
	ldr	w19, =0xffff00ff
	lsr	x12, x10, #2             /* y = height / 4 */
	mul	x12, x12, x7             /* its byte offset */
	add	x11, x5, x12
	lsr	x13, x9, #2              /* x = width / 4 */
	add	x11, x11, x13, lsl #2
11:	mov	w0, w18
	mov	x12, #200
	mov	x14, x11
12:	mov	x13, #200
	mov	x15, x14
13:	str	w0, [x15], #4
	subs	x13, x13, #1
	b.ne	13b
	add	x14, x14, x7
	subs	x12, x12, #1
	b.ne	12b
	dsb	sy
	/* kick a frame for the square too */
	mov	w16, #1
	str	w16, [x21]
	str	w16, [x21, #4]
	/* swap black <-> magenta */
	eor	w0, w18, w19
	mov	w18, w19
	mov	w19, w0
	ldr	x17, =100000000
14:	subs	x17, x17, #1
	b.ne	14b
	b	11b

nowhere:
	/* no layer of ours: nothing can be drawn, stay here (the caller sees no USB: it ran) */
	b	.

	.ltorg
	.balign	4096
_end:
