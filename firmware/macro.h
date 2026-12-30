/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * 10-Slot Fn + Key Text Macro Recorder, Storage & Streaming Engine (SH68F903A)
 *
 * - 10 persistent slots (0..9), up to 96 ASCII characters each
 * - Stored in dedicated Flash Sectors 0x31 (0x6200, slots 0..4) & 0x32 (0x6400, slots 5..9)
 * - Onboard recording: Fn+Tab -> press target key -> type text -> Fn+Tab saves (Fn+S persists)
 * - Playback: Fn + <Assigned Key> streams text via CapsLock-aware USB HID typer
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_MACRO_H
#define CHIMERA_KM7_MACRO_H

#include <stdint.h>
#include "protocol.h"

#define MACRO_REC_IDLE      0u
#define MACRO_REC_PICK_KEY  1u
#define MACRO_REC_TYPING    2u

typedef struct {
    uint8_t trigger_kc;
    uint8_t len;
    uint8_t text[MACRO_TEXT_MAX];
} macro_slot_t;

extern __xdata macro_slot_t g_macros[MACRO_SLOTS];
extern __xdata uint8_t g_macro_rec_state;
extern __xdata uint8_t g_macro_used_count;

/* Reserved system Fn chords that cannot be shadowed by user text macros */
#define MACRO_IS_RESERVED_KC(kc) \
    ((kc) == 0x29u || (kc) == 0x2Bu || (kc) == 0x16u || (kc) == 0x15u || \
     (kc) == 0x4Cu || (kc) == 0x2Du || (kc) == 0x2Eu)

void    macro_init(void);
void    macro_reset_defaults(void);
void    macro_load_from_flash(void);
void    macro_save_to_flash(void);
void    macro_refresh_count(void);

uint8_t macro_count_used(void);
uint8_t macro_try_trigger(uint8_t kc);
void    macro_play_slot(uint8_t idx);

/* Onboard Fn+Tab Macro Recorder */
void    macro_toggle_record(void);
void    macro_cancel_record(void);
void    macro_on_rec_key(uint8_t kc, uint8_t mods_down, uint8_t fn_down);

#endif /* CHIMERA_KM7_MACRO_H */
