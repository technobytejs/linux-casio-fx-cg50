/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _ASM_SH_FXCG50_H
#define _ASM_SH_FXCG50_H

#ifdef CONFIG_SH_FXCG50
void fxcg50_lcd_stage(void);
void fxcg50_console_init(void);
#else
static inline void fxcg50_lcd_stage(void) { }
static inline void fxcg50_console_init(void) { }
#endif

#endif /* _ASM_SH_FXCG50_H */
