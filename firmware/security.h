/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Persistent Keyboard Password Lock & Onboard Key/Password Setup (SH68F903A)
 *
 * - User-definable Lock Key (single-press or Fn+Key) + built-in Fn+Delete lock
 * - Continuous 3-LED (Num + Caps + Scroll) warning flash while locked
 * - Type password (1..16 keys) + Enter to unlock:
 *     * Correct -> All 24 RGB zones show Green & unlock persisted to EEPROM
 *     * Wrong   -> All 24 RGB zones show Red & 3 LEDs continue flashing
 * - Hold Escape on USB plug-in -> jumps to 0x7B00 ISP bootloader to reflash & wipe
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_SECURITY_H
#define CHIMERA_KM7_SECURITY_H

#include <stdint.h>
#include "protocol.h"

#define SEC_REC_NONE        0u
#define SEC_REC_PWD         1u
#define SEC_REC_PICK_KEY    2u

extern volatile __data  uint8_t g_kbd_locked;
extern volatile __xdata uint8_t g_sec_lock_req;

extern __xdata uint8_t g_sec_lock_slot;    /* 0..125, or SECURITY_SLOT_NONE (0xFF) */
extern __xdata uint8_t g_sec_lock_use_fn;  /* 0 = direct single-key press, 1 = Fn + Key */
extern __xdata uint8_t g_sec_pwd_len;      /* 0..16 (0 = no password configured) */
extern __xdata uint8_t g_sec_rec_mode;     /* SEC_REC_* */

void    security_init(void);
void    security_reset_defaults(void);
void    security_tick_1ms(void);

void    security_lock_now(void);
void    security_start_pwd_record(void);
void    security_start_key_pick(void);

/* Host USB SET_REPORT(0x08, 0xD0, ...) setter (only allowed while unlocked!) */
void    security_set_password_from_host(const __xdata uint8_t *kcs, uint8_t len);

/* Matrix rising-edge hooks */
void    security_on_locked_key(uint8_t kc);
void    security_on_rec_key(uint8_t slot, uint8_t kc, uint8_t fn_down);

/* Indicator LED override: returns 1 and writes 3-bit mask (bit0=Num,1=Caps,2=Scroll) when active */
uint8_t security_led_override_mask(void);

/* Sector 0x36 (0x6C80) Password Vault helpers (co-managed atomically with Custom RGB) */
void    security_load_pwd_from_flash(void);
uint8_t security_is_pwd_flash_diff(void);
void    security_write_pwd_to_sector36(void);

#endif /* CHIMERA_KM7_SECURITY_H */
