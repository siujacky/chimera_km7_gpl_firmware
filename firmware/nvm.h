/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Explicit Non-Volatile EEPROM / Data-Flash Manager for Chimera KM7 (SH68F903A)
 *
 * - 32-slot wear-leveled settings journal across Sectors 0x33..0x34 (0x6600..0x69FF)
 * - 126-slot keymap persistence in Sector 0x35 (0x6A00..0x6BFF)
 * - 24-zone custom RGB palette persistence in Sector 0x36 (0x6C00..0x6DFF)
 * - Strictly manual save: ONLY writes to flash when Fn+S or explicit host save is invoked!
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_NVM_H
#define CHIMERA_KM7_NVM_H

#include <stdint.h>
#include "protocol.h"

extern volatile uint8_t g_nvm_dirty;
extern __xdata  uint8_t g_nvm_save_gen;
extern __xdata  uint8_t g_nvm_active_slot; /* 0..31, or 0xFF if blank/defaults */

void nvm_init(void);
void nvm_mark_dirty(uint8_t mask);

/* Explicit user actions (Fn+S Save, Fn+R Reload) */
void nvm_save_all(void);
void nvm_reload_all(void);

#endif /* CHIMERA_KM7_NVM_H */
