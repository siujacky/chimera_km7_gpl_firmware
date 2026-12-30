/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Explicit Non-Volatile EEPROM / Data-Flash Manager for Chimera KM7 (SH68F903A) — v2.4
 *
 * - 32-slot wear-leveled settings & lock-state journal (Sectors 0x33..0x34: 0x6600..0x69FF)
 * - 10-slot Fn+Key Text Macros (Sectors 0x31..0x32: 0x6200..0x65FF)
 * - 126-slot Live Keymap (Sector 0x35: 0x6A00..0x6BFF)
 * - 24-zone Custom RGB + Password Vault (Sector 0x36: 0x6C00..0x6DFF)
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_NVM_H
#define CHIMERA_KM7_NVM_H

#include <stdint.h>
#include "protocol.h"

extern volatile __data uint8_t g_nvm_dirty;
extern __xdata  uint8_t g_nvm_save_gen;
extern __xdata  uint8_t g_nvm_active_slot; /* 0..31, or 0xFF if blank/defaults */

#define nvm_mark_dirty(mask) do { g_nvm_dirty |= (uint8_t)(mask); } while (0)

void nvm_init(void);

/* Fast 32-byte journal-only commit used when Keyboard Lock/Unlock state toggles */
void nvm_write_journal_only(void);

/* Explicit user actions (Fn+S Save All, Fn+R Reload All) */
void nvm_save_all(void);
void nvm_reload_all(void);

#endif /* CHIMERA_KM7_NVM_H */
