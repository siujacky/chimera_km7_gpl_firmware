/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Hardware USB HID ASCII Text Typer & Macro Streamer (SH68F903A) — v2.4
 *
 * - O(1) 95-byte __code ASCII->HID lookup table (saves ~700 B ROM)
 * - Streams Live Config (Fn+P), Quick Guide (Fn+H), and 10 Fn+Key Text Macros
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_TYPER_H
#define CHIMERA_KM7_TYPER_H

#include <stdint.h>

extern __xdata uint8_t g_typer_delay_ms;

void    typer_init(void);
void    typer_reset_defaults(void);
void    typer_step_speed(int8_t dir);
void    typer_start_config(void);
void    typer_start_guide(void);
void    typer_start_xdata(const __xdata uint8_t *buf, uint16_t len);
void    typer_abort(void);
uint8_t typer_is_active(void);

/* Called every 1 ms from main loop; any_key_down=1 while trigger held, esc_down=1 aborts */
void    typer_tick_1ms(uint8_t any_key_down, uint8_t esc_down);

#endif /* CHIMERA_KM7_TYPER_H */
