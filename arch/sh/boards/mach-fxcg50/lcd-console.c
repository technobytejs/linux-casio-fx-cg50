// SPDX-License-Identifier: GPL-2.0-only
/*
 * Casio fx-CG50 LCD console.
 *
 * A polled 396x224 RGB565 console using the 8x16 VGA font.  It is available
 * from the first instruction after BSS is cleared, long before the frame
 * buffer and VT layers are up, and it is the only output device on the
 * calculator (there is no UART).  When the framebuffer driver takes over it
 * sets fxcg50_lcd_console_enabled to false and fbcon redraws the log.
 */
#include <linux/console.h>
#include <linux/font.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/types.h>

#include <asm/fxcg50.h>

#include "fxcg50-lcd.h"

#define FONT_WIDTH	8
#define FONT_HEIGHT	16
#define COLS		(FXCG50_PANEL_WIDTH / FONT_WIDTH)
#define ROWS		(FXCG50_PANEL_HEIGHT / FONT_HEIGHT)

#define CON_FG		0xffff
#define CON_BG		0x0000

static u16 con_fb[FXCG50_PANEL_HEIGHT][FXCG50_PANEL_WIDTH];
static unsigned int con_row, con_col;

static const unsigned char *con_font(void)
{
	return font_vga_8x16.data;
}

static void con_draw_glyph(unsigned int row, unsigned int col, unsigned char c)
{
	const unsigned char *glyph = con_font() + (unsigned int)c * FONT_HEIGHT;
	unsigned int y, x;

	for (y = 0; y < FONT_HEIGHT; y++) {
		unsigned char bits = glyph[y];

		for (x = 0; x < FONT_WIDTH; x++)
			con_fb[row * FONT_HEIGHT + y][col * FONT_WIDTH + x] =
				(bits & (0x80 >> x)) ? CON_FG : CON_BG;
	}
}

static void con_blit_cell(unsigned int row, unsigned int col)
{
	if (!fxcg50_lcd_console_enabled)
		return;
	fxcg50_lcd_blit(col * FONT_WIDTH, row * FONT_HEIGHT,
			FONT_WIDTH, FONT_HEIGHT,
			&con_fb[row * FONT_HEIGHT][col * FONT_WIDTH],
			FXCG50_PANEL_WIDTH);
}

static void con_scroll(void)
{
	memmove(&con_fb[0][0], &con_fb[FONT_HEIGHT][0],
		(FXCG50_PANEL_HEIGHT - FONT_HEIGHT) * FXCG50_PANEL_WIDTH *
		sizeof(con_fb[0][0]));
	memset(&con_fb[FXCG50_PANEL_HEIGHT - FONT_HEIGHT][0], 0,
	       FONT_HEIGHT * FXCG50_PANEL_WIDTH * sizeof(con_fb[0][0]));

	if (fxcg50_lcd_console_enabled)
		fxcg50_lcd_blit(0, 0, FXCG50_PANEL_WIDTH, FXCG50_PANEL_HEIGHT,
				&con_fb[0][0], FXCG50_PANEL_WIDTH);
}

static void con_putc(unsigned char c)
{
	if (c == '\r') {
		con_col = 0;
		return;
	}
	if (c == '\n') {
		con_col = 0;
		con_row++;
		if (con_row >= ROWS) {
			con_row = ROWS - 1;
			con_scroll();
		}
		return;
	}
	if (c == '\b') {
		if (con_col) {
			con_col--;
			con_draw_glyph(con_row, con_col, ' ');
			con_blit_cell(con_row, con_col);
		}
		return;
	}
	if (c == '\t')
		c = ' ';
	if (c < 32 || c > 126)
		c = '?';

	if (con_col >= COLS) {
		con_col = 0;
		con_row++;
		if (con_row >= ROWS) {
			con_row = ROWS - 1;
			con_scroll();
		}
	}

	con_draw_glyph(con_row, con_col, c);
	con_blit_cell(con_row, con_col);
	con_col++;
}

void __init fxcg50_lcd_stage(void)
{
	fxcg50_lcd_init();
	fxcg50_lcd_fill(CON_BG);
	con_row = con_col = 0;

	/* A marker that appears before any kernel console is registered. */
	{
		const char *s = "Linux on Casio fx-CG50\n";

		while (*s)
			con_putc(*s++);
	}
}

static void fxcg50_console_write(struct console *con, const char *s,
				 unsigned int count)
{
	if (!fxcg50_lcd_console_enabled)
		return;
	while (count--)
		con_putc(*s++);
}

static struct console fxcg50_console = {
	.name = "fxlcd",
	.write = fxcg50_console_write,
	.flags = CON_ENABLED | CON_PRINTBUFFER | CON_ANYTIME,
	.index = -1,
};

void __init fxcg50_console_init(void)
{
	register_console(&fxcg50_console);
}
