/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Hardware USB HID ASCII Text Typer for Chimera KM7 (SH68F903A)
 * Types out Live Configuration (Fn+P / Fn+PrtSc) and Quick Guide (Fn+H / Fn+G)
 * directly as standard USB HID keystrokes into any focused text window.
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_TYPER_H
#define CHIMERA_KM7_TYPER_H

#include <stdint.h>

void    typer_init(void);
void    typer_start_config(void);
void    typer_start_guide(void);
void    typer_abort(void);
uint8_t typer_is_active(void);
uint8_t typer_is_streaming(void);

/* Called every 1 ms from main loop; any_key_down=1 while user holds trigger keys, esc_down=1 aborts */
void    typer_tick_1ms(uint8_t any_key_down, uint8_t esc_down);

#endif /* CHIMERA_KM7_TYPER_H */
