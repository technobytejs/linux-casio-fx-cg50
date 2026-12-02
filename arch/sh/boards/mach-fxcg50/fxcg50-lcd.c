// SPDX-License-Identifier: GPL-2.0-only
/*
 * Casio fx-CG50 R61524 LCD panel.
 *
 * The R61524 sits on bus area 5 at 0xb4000000.  The PFC pin at 0xa405013c
 * bit 4 is the register-select line: low selects the register index latch,
 * high selects the data port.  The Casio OS uses the same protocol.
 *
 * The controller is programmed for ORG=1, horizontal decrement (the OS's
 * own orientation: the panel's H address is mirrored relative to the
 * logical x coordinate), vertical increment (entry mode 0x00a0).  A window
 * then streams our left-to-right pixels onto the panel's left-to-right
 * pixels.
 */
#include <linux/io.h>
#include <linux/types.h>

#include "fxcg50-lcd.h"

#define FXCG50_LCD_BASE		0xb4000000
#define FXCG50_PFC_BASE		0xa4050000
#define FXCG50_PFC_RS		0xa405013c
#define FXCG50_PFC_BACKLIGHT	0xa405012e

#define LCD_REG_ENTRY_MODE	0x003
#define LCD_REG_DISPLAY_CTRL	0x007
#define LCD_REG_HSA		0x210
#define LCD_REG_HEA		0x211
#define LCD_REG_VSA		0x212
#define LCD_REG_VEA		0x213
#define LCD_REG_ADDR_H		0x200
#define LCD_REG_ADDR_V		0x201
#define LCD_REG_WRITE_DATA	0x202

/*
 * The RS line is PRDR, an 8-bit PFC data register.  A 16-bit access here
 * would also touch the adjacent PFC register and can corrupt the keyboard
 * and LCD pin setup; use byte accesses like the Casio OS and gint.
 */
static inline void lcd_sync(void)
{
	__asm__ __volatile__("synco" ::: "memory");
}

static inline void lcd_rs(int data)
{
	u8 v = __raw_readb((void __iomem *)FXCG50_PFC_RS);

	if (data)
		v |= 0x10;
	else
		v &= ~0x10;
	__raw_writeb(v, (void __iomem *)FXCG50_PFC_RS);
	lcd_sync();
}

static void lcd_select(u16 reg)
{
	lcd_rs(0);
	__raw_writew(reg, (void __iomem *)FXCG50_LCD_BASE);
	lcd_sync();
	lcd_rs(1);
}

static void lcd_write_reg(u16 reg, u16 val)
{
	lcd_select(reg);
	__raw_writew(val, (void __iomem *)FXCG50_LCD_BASE);
	lcd_sync();
}

static void lcd_set_window(int x, int y, int w, int h)
{
	/*
	 * Entry mode 0x00a0 decrements H, and the panel's H address is
	 * mirrored relative to the logical x coordinate (gint and the Casio
	 * OS use H = 395 - x).  Map a logical rectangle to that mirrored
	 * window so partial blits land where the framebuffer says they do.
	 */
	int hsa = FXCG50_PANEL_WIDTH - 1 - (x + w - 1);
	int hea = FXCG50_PANEL_WIDTH - 1 - x;

	lcd_write_reg(LCD_REG_HSA, hsa);
	lcd_write_reg(LCD_REG_HEA, hea);
	lcd_write_reg(LCD_REG_VSA, y);
	lcd_write_reg(LCD_REG_VEA, y + h - 1);
	lcd_write_reg(LCD_REG_ADDR_H, 0);
	lcd_write_reg(LCD_REG_ADDR_V, 0);
}

void fxcg50_lcd_init(void)
{
	u16 pfc;

	/* Backlight on (active high on the PFC pin the OS uses). */
	pfc = __raw_readw((void __iomem *)FXCG50_PFC_BACKLIGHT);
	__raw_writew(pfc | 0x20, (void __iomem *)FXCG50_PFC_BACKLIGHT);
	lcd_sync();

	/* ORG=1, I/D1=1 (V increment), I/D0=0 (H decrement). */
	lcd_write_reg(LCD_REG_ENTRY_MODE, 0x00a0);

	/* Display on, no partial mode, no scrolling. */
	lcd_write_reg(LCD_REG_DISPLAY_CTRL, 0x0100);

	lcd_set_window(0, 0, FXCG50_PANEL_WIDTH, FXCG50_PANEL_HEIGHT);
}

void fxcg50_lcd_blit(int x, int y, int w, int h, const u16 *pix, int stride)
{
	int row, col;

	if (w <= 0 || h <= 0)
		return;
	if (x < 0 || y < 0 || x + w > FXCG50_PANEL_WIDTH ||
	    y + h > FXCG50_PANEL_HEIGHT)
		return;

	lcd_set_window(x, y, w, h);
	lcd_select(LCD_REG_WRITE_DATA);
	lcd_sync();
	for (row = 0; row < h; row++) {
		const u16 *src = pix + row * stride;

		for (col = 0; col < w; col++)
			__raw_writew(src[col], (void __iomem *)FXCG50_LCD_BASE);
	}
	lcd_sync();
}

void fxcg50_lcd_fill(u16 colour)
{
	static u16 line[FXCG50_PANEL_WIDTH];
	int i;

	for (i = 0; i < FXCG50_PANEL_WIDTH; i++)
		line[i] = colour;
	for (i = 0; i < FXCG50_PANEL_HEIGHT; i++)
		fxcg50_lcd_blit(0, i, FXCG50_PANEL_WIDTH, 1, line,
				FXCG50_PANEL_WIDTH);
}

bool fxcg50_lcd_console_enabled = true;
