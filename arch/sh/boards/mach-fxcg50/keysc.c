// SPDX-License-Identifier: GPL-2.0-only
/*
 * Casio fx-CG50 keyboard (SH7305 key-scan unit at 0xa44b0000).
 *
 * The SH7305 KEYSC is the SH7724-style unit the Casio OS uses: six 16-bit
 * key-data words hold the 8x12 matrix, with the column/row enables at
 * +0x1a/+0x1c, normal scan mode at +0x10 and the flag/interrupt register at
 * +0x14.  The scan engine only runs while a key is held, so the interrupt
 * is edge- and hold-driven just like on the real calculator.
 *
 * The parser here is deliberately Linux-friendly: SHIFT is a normal
 * modifier, ALPHA is a one-shot (or SHIFT+ALPHA locked) layer that selects
 * the red letter legends, matching the calculator's own keyboard model.
 */
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/timer.h>
#include <linux/string.h>

#define DRV_NAME	"fxcg50-keysc"

#define KEYSC_DATA_WORDS	6
#define KEYSC_REG_CTRL		0x0c
#define KEYSC_REG_MODE		0x10
#define KEYSC_REG_FLAGS		0x14
#define KEYSC_REG_COL_EN	0x1a
#define KEYSC_REG_ROW_EN	0x1c

#define KEYSC_CTRL_ENABLE	0x8000
#define KEYSC_MODE_NORMAL	0x0200
#define KEYSC_IE_DETECT_SCAN	0x0a00

struct fxcg50_keysc {
	void __iomem *base;
	struct input_dev *input;
	u16 pressed[8][12];
	u16 raw[KEYSC_DATA_WORDS];
	struct timer_list timer;
	bool shift_down;
	bool alpha_down;
	bool alpha_pending;
	bool alpha_lock;
};

/*
 * Primary keycode for each matrix position.  Positions are (row, col) as
 * used by the keyboard driver (0-based; AC/ON is 0,0).
 */
static const u16 keys_primary[8][12] = {
	[0][0] = KEY_ESC,		/* AC/ON */
	[1][5] = KEY_TAB,		/* -> */
	[1][6] = KEY_F,			/* tan */
	[1][7] = KEY_RIGHT,		/* RIGHT */
	[1][8] = KEY_UP,		/* UP */
	[1][9] = KEY_F6,		/* F6 */

	[2][1] = KEY_ENTER,		/* EXE */
	[2][2] = KEY_MINUS,		/* - */
	[2][3] = KEY_KPSLASH,		/* / */
	[2][5] = KEY_COMMA,		/* , */
	[2][6] = KEY_E,			/* cos */
	[2][7] = KEY_DOWN,		/* DOWN */
	[2][8] = KEY_LEFT,		/* LEFT */
	[2][9] = KEY_F5,		/* F5 */

	[3][1] = KEY_MINUS,		/* (-) */
	[3][2] = KEY_KPPLUS,		/* + */
	[3][3] = KEY_KPASTERISK,	/* * */
	[3][4] = KEY_BACKSPACE,		/* DEL */
	[3][5] = KEY_KPRIGHTPAREN,	/* ) */
	[3][6] = KEY_D,			/* sin */
	[3][7] = KEY_ESC,		/* EXIT */
	[3][8] = KEY_HOME,		/* MENU */
	[3][9] = KEY_F4,		/* F4 */

	[4][1] = KEY_APOSTROPHE,	/* x10^x */
	[4][2] = KEY_3,			/* 3 */
	[4][3] = KEY_6,			/* 6 */
	[4][4] = KEY_9,			/* 9 */
	[4][5] = KEY_KPLEFTPAREN,	/* ( */
	[4][6] = KEY_C,			/* ln */
	[4][7] = KEY_APOSTROPHE,	/* ^ */
	[4][8] = KEY_F7,		/* VARS */
	[4][9] = KEY_F3,		/* F3 */

	[5][1] = KEY_DOT,		/* . */
	[5][2] = KEY_2,			/* 2 */
	[5][3] = KEY_5,			/* 5 */
	[5][4] = KEY_8,			/* 8 */
	[5][5] = KEY_F8,		/* S<->D */
	[5][6] = KEY_B,			/* log */
	[5][7] = KEY_F9,		/* x^2 */
	[5][8] = KEY_TAB,		/* OPTN */
	[5][9] = KEY_F2,		/* F2 */

	[6][1] = KEY_0,			/* 0 */
	[6][2] = KEY_1,			/* 1 */
	[6][3] = KEY_4,			/* 4 */
	[6][4] = KEY_7,			/* 7 */
	[6][5] = KEY_F10,		/* a b/c */
	[6][6] = KEY_X,			/* X,theta,T */
	[6][9] = KEY_F1,		/* F1 */

	/* [6][7] = ALPHA and [6][8] = SHIFT are handled as modifiers. */
};

/* ALPHA layer: the red letter legends, plus a space on the '.' key. */
static const u16 keys_alpha[8][12] = {
	[1][5] = KEY_L,
	[1][6] = KEY_F,
	[2][2] = KEY_Y,
	[2][3] = KEY_T,
	[2][5] = KEY_K,
	[2][6] = KEY_E,
	[3][2] = KEY_X,
	[3][3] = KEY_S,
	[3][5] = KEY_J,
	[3][6] = KEY_D,
	[4][2] = KEY_W,
	[4][3] = KEY_R,
	[4][4] = KEY_O,
	[4][5] = KEY_I,
	[4][6] = KEY_C,
	[5][1] = KEY_SPACE,
	[5][2] = KEY_V,
	[5][3] = KEY_Q,
	[5][4] = KEY_N,
	[5][5] = KEY_H,
	[5][6] = KEY_B,
	[6][1] = KEY_Z,
	[6][2] = KEY_U,
	[6][3] = KEY_P,
	[6][4] = KEY_M,
	[6][5] = KEY_G,
	[6][6] = KEY_A,
};

/*
 * Polled key scan.  gint uses the same approach on the real calculator: the
 * KEYSC unit auto-scans while a key is held, but its interrupt/flag path is
 * delicate and the OS normally owns it.  A 100 Hz timer reading the six
 * matrix words is simpler and has been reliable on hardware.
 */
static void fxcg50_keysc_scan(struct fxcg50_keysc *k)
{
	u16 data[KEYSC_DATA_WORDS];
	bool cur[8][12] = {};
	bool shift, alpha;
	int w, row, col;

	for (w = 0; w < KEYSC_DATA_WORDS; w++)
		data[w] = readw(k->base + w * 2);

	/*
	 * The real key-scan unit has contact bounce.  Ignore the first
	 * scan after a change and process the next identical one; this is
	 * the same edge the OS/gint debouncing exposes, and it still sees
	 * the two extra scans the unit produces after a release.
	 */
	if (memcmp(data, k->raw, sizeof(data))) {
		memcpy(k->raw, data, sizeof(data));
		return;
	}

	for (w = 0; w < KEYSC_DATA_WORDS; w++) {
		u8 lo = data[w] & 0xff;
		u8 hi = data[w] >> 8;

		for (row = 0; row < 8; row++) {
			cur[row][w * 2] = !!(lo & (1 << row));
			if (w * 2 + 1 < 12)
				cur[row][w * 2 + 1] = !!(hi & (1 << row));
		}
	}

	shift = cur[6][8];
	alpha = cur[6][7];

	if (alpha && !k->alpha_down) {
		if (shift) {
			k->alpha_lock = !k->alpha_lock;
			k->alpha_pending = false;
		} else if (k->alpha_lock) {
			k->alpha_lock = false;
			k->alpha_pending = false;
		} else {
			k->alpha_pending = true;
		}
	}
	k->alpha_down = alpha;

	if (shift != k->shift_down) {
		input_report_key(k->input, KEY_LEFTSHIFT, shift);
		k->shift_down = shift;
	}

	for (row = 0; row < 8; row++) {
		for (col = 0; col < 12; col++) {
			u16 code;

			if (row == 6 && (col == 7 || col == 8))
				continue;	/* ALPHA / SHIFT */

			if (!cur[row][col]) {
				if (k->pressed[row][col]) {
					input_report_key(k->input,
							 k->pressed[row][col], 0);
					k->pressed[row][col] = 0;
				}
				continue;
			}
			if (k->pressed[row][col])
				continue;

			code = 0;
			if (k->alpha_pending || k->alpha_lock)
				code = keys_alpha[row][col];
			if (!code)
				code = keys_primary[row][col];
			if (k->alpha_pending)
				k->alpha_pending = false;
			if (!code)
				continue;

			input_report_key(k->input, code, 1);
			k->pressed[row][col] = code;
		}
	}

	input_sync(k->input);
}

static void fxcg50_keysc_timer(struct timer_list *t)
{
	struct fxcg50_keysc *k = container_of(t, struct fxcg50_keysc, timer);

	fxcg50_keysc_scan(k);
	mod_timer(&k->timer, jiffies + 1);
}

static int fxcg50_keysc_probe(struct platform_device *pdev)
{
	struct fxcg50_keysc *k;
	struct input_dev *input;
	struct resource *res;
	int ret, row, col;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res)
		return -ENXIO;

	k = devm_kzalloc(&pdev->dev, sizeof(*k), GFP_KERNEL);
	if (!k)
		return -ENOMEM;

	k->base = devm_ioremap(&pdev->dev, res->start, resource_size(res));
	if (!k->base)
		return -ENOMEM;

	input = devm_input_allocate_device(&pdev->dev);
	if (!input)
		return -ENOMEM;

	input->name = "fxcg50-keysc";
	input->phys = "fxcg50-keysc/input0";
	input->id.bustype = BUS_HOST;
	input->id.vendor = 0x0001;
	input->id.product = 0x0001;
	input->id.version = 0x0100;
	input->dev.parent = &pdev->dev;

	input_set_capability(input, EV_KEY, KEY_LEFTSHIFT);
	for (row = 0; row < 8; row++) {
		for (col = 0; col < 12; col++) {
			if (keys_primary[row][col])
				input_set_capability(input, EV_KEY,
						     keys_primary[row][col]);
			if (keys_alpha[row][col])
				input_set_capability(input, EV_KEY,
						     keys_alpha[row][col]);
		}
	}

	k->input = input;
	platform_set_drvdata(pdev, k);

	/* All matrix columns and rows enabled (the OS uses 0x0fff/0xff). */
	writew(0x0fff, k->base + KEYSC_REG_COL_EN);
	writew(0x00ff, k->base + KEYSC_REG_ROW_EN);

	/* Enable the unit and normal auto-scan; clear flags, no IRQ needed. */
	writew(KEYSC_CTRL_ENABLE, k->base + KEYSC_REG_CTRL);
	writew(KEYSC_MODE_NORMAL, k->base + KEYSC_REG_MODE);
	writew(0x00ff, k->base + KEYSC_REG_FLAGS);

	ret = input_register_device(input);
	if (ret)
		return ret;

	timer_setup(&k->timer, fxcg50_keysc_timer, 0);
	mod_timer(&k->timer, jiffies + 1);

	dev_info(&pdev->dev, "SH7305 key-scan, polled\n");
	return 0;
}

static void fxcg50_keysc_remove(struct platform_device *pdev)
{
	struct fxcg50_keysc *k = platform_get_drvdata(pdev);

	timer_delete_sync(&k->timer);
	writew(0, k->base + KEYSC_REG_MODE);
	writew(0x00ff, k->base + KEYSC_REG_FLAGS);
}

static struct platform_driver fxcg50_keysc_driver = {
	.probe = fxcg50_keysc_probe,
	.remove = fxcg50_keysc_remove,
	.driver = {
		.name = DRV_NAME,
	},
};

static int __init fxcg50_keysc_init(void)
{
	return platform_driver_register(&fxcg50_keysc_driver);
}
device_initcall(fxcg50_keysc_init);
