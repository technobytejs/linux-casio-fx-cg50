/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Casio fx-CG50 (Prizm) R61524 LCD panel helpers.
 *
 * The panel is a 396x224 RGB565 display driven by the R61524 controller on
 * bus area 5 (0xb4000000).  The register/data line (RS) is PFC 0xa405013c
 * bit 4, exactly as the Casio OS drives it.  This file is shared by the
 * early polled console and the framebuffer driver.
 */
#ifndef _ASM_SH_FXCG50_LCD_H
#define _ASM_SH_FXCG50_LCD_H

#include <linux/types.h>

#define FXCG50_PANEL_WIDTH	396
#define FXCG50_PANEL_HEIGHT	224

/* Initialise the controller (window, entry mode, display on, backlight). */
void fxcg50_lcd_init(void);

/* Push an RGB565 rectangle.  stride is in pixels. */
void fxcg50_lcd_blit(int x, int y, int w, int h, const u16 *pix, int stride);

/* Fill the whole panel with one RGB565 colour. */
void fxcg50_lcd_fill(u16 colour);

/* Set when the framebuffer driver has taken the panel over. */
extern bool fxcg50_lcd_console_enabled;

#endif /* _ASM_SH_FXCG50_LCD_H */
