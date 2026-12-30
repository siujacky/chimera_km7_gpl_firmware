/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * 21x6 Matrix Keymap & SSP Flash Persistence for iBUYPOWER Chimera KM7 (v2.4)
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_KEYMAP_H
#define CHIMERA_KM7_KEYMAP_H

#include <stdint.h>
#include "protocol.h"

/* 4-byte matrix slot entry: [0]=flags, [1]=modifier_mask, [2]=hid_usage, [3]=aux */
extern __xdata uint8_t g_keymap[CHIMERA_KEYMAP_TABLE_LEN][4];

void     ssp_erase_sector(uint8_t sector_512b);
void     ssp_write_byte(uint16_t addr, uint8_t val);
void     ssp_write_xdata_nz(uint16_t addr, const __xdata uint8_t *src, uint16_t len);

void     keymap_init(void);
void     keymap_reset_defaults(void);
void     keymap_save_to_flash(void);
uint8_t  keymap_count_custom_slots(void);
uint16_t keymap_consumer_usage_by_idx(uint8_t idx);

#endif /* CHIMERA_KM7_KEYMAP_H */
