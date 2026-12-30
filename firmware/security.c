/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Persistent Keyboard Password Lock & Onboard Key/Password Setup (SH68F903A)
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include "security.h"
#include "sh68f903a.h"
#include "keymap.h"
#include "rgb.h"
#include "usb.h"
#include "nvm.h"
#include "typer.h"
#include "macro.h"

volatile __data  uint8_t g_kbd_locked;
volatile __xdata uint8_t g_sec_lock_req;

__xdata uint8_t g_sec_lock_slot;
__xdata uint8_t g_sec_lock_use_fn;
__xdata uint8_t g_sec_pwd_len;
__xdata uint8_t g_sec_rec_mode;

/* Private password storage — never exposed over USB GET_REPORT or text typer */
static __xdata uint8_t  s_pwd_kc[SECURITY_PWD_MAX];
static __xdata uint8_t  s_try_kc[SECURITY_PWD_MAX];
static __xdata uint8_t  s_try_len;
static __xdata uint16_t s_blink_ms;

/* Main-loop helper (NOT called from ISR) to canonicalize numpad digits */
static uint8_t norm_numpad_main(uint8_t v)
{
    if (v >= 0x59u && v <= 0x61u) {
        return (uint8_t)(v - 0x3Bu);
    }
    return (v == 0x62u) ? 0x27u : v;
}

#define IS_FORBIDDEN_PWD_KC(v) \
    ((v) < 0x04u || (v) >= 0xE0u || (v) == 0x28u || (v) == 0x29u || (v) == 0x2Au || (v) == 0x58u)

static uint8_t calc_pwd_checksum(uint8_t len, const __xdata uint8_t *buf)
{
    uint8_t i;
    uint8_t acc = (uint8_t)(0x5Au ^ len);
    for (i = 0u; i < SECURITY_PWD_MAX; i++) {
        uint8_t v = (i < len) ? buf[i] : 0u;
        acc = (uint8_t)((acc + v) ^ (uint8_t)(i * 13u + 7u));
    }
    return acc;
}

void security_reset_defaults(void)
{
    uint8_t i;
    g_kbd_locked      = 0u;
    g_sec_lock_req    = 0u;
    g_sec_lock_slot   = SECURITY_SLOT_NONE;
    g_sec_lock_use_fn = 0u;
    g_sec_pwd_len     = 0u;
    g_sec_rec_mode    = SEC_REC_NONE;
    s_try_len         = 0u;
    s_blink_ms        = 0u;
    for (i = 0u; i < SECURITY_PWD_MAX; i++) {
        s_pwd_kc[i] = 0u;
        s_try_kc[i] = 0u;
    }
}

void security_load_pwd_from_flash(void)
{
    const __code uint8_t *p = (const __code uint8_t *)FLASH_PWD_ADDR;
    uint8_t len, i;

    if (p[0] == 0x50u && p[1] == 0x57u && p[2] <= SECURITY_PWD_MAX) {
        len = p[2];
        for (i = 0u; i < SECURITY_PWD_MAX; i++) {
            s_pwd_kc[i] = (i < len) ? p[4u + i] : 0u;
        }
        if (calc_pwd_checksum(len, s_pwd_kc) == p[3]) {
            uint8_t norm_len = 0u;
            for (i = 0u; i < len; i++) {
                uint8_t nkc = norm_numpad_main(s_pwd_kc[i]);
                if (!IS_FORBIDDEN_PWD_KC(nkc)) {
                    s_pwd_kc[norm_len++] = nkc;
                }
            }
            for (i = norm_len; i < SECURITY_PWD_MAX; i++) {
                s_pwd_kc[i] = 0u;
            }
            g_sec_pwd_len = norm_len;
            return;
        }
    }
    g_sec_pwd_len = 0u;
    for (i = 0u; i < SECURITY_PWD_MAX; i++) {
        s_pwd_kc[i] = 0u;
    }
}

uint8_t security_is_pwd_flash_diff(void)
{
    const __code uint8_t *p = (const __code uint8_t *)FLASH_PWD_ADDR;
    uint8_t i;
    uint8_t chk = calc_pwd_checksum(g_sec_pwd_len, s_pwd_kc);

    if (g_sec_pwd_len == 0u && p[0] == 0x00u && p[1] == 0x00u) {
        return 0u;
    }
    if (p[0] != 0x50u || p[1] != 0x57u || p[2] != g_sec_pwd_len || p[3] != chk) {
        return 1u;
    }
    for (i = 0u; i < g_sec_pwd_len; i++) {
        if (p[4u + i] != s_pwd_kc[i]) {
            return 1u;
        }
    }
    return 0u;
}

void security_write_pwd_to_sector36(void)
{
    uint8_t i;
    uint8_t chk = calc_pwd_checksum(g_sec_pwd_len, s_pwd_kc);

    if (g_sec_pwd_len == 0u) {
        return; /* Leave 0x6C80 erased (0x00) when no password is set */
    }
    ssp_write_byte(FLASH_PWD_ADDR + 0u, 0x50u);
    ssp_write_byte(FLASH_PWD_ADDR + 1u, 0x57u);
    ssp_write_byte(FLASH_PWD_ADDR + 2u, g_sec_pwd_len);
    ssp_write_byte(FLASH_PWD_ADDR + 3u, chk);
    for (i = 0u; i < g_sec_pwd_len; i++) {
        ssp_write_byte((uint16_t)(FLASH_PWD_ADDR + 4u + i), s_pwd_kc[i]);
    }
}

void security_init(void)
{
    security_reset_defaults();
    security_load_pwd_from_flash();
}

void security_tick_1ms(void)
{
    if (g_kbd_locked || g_sec_rec_mode != SEC_REC_NONE) {
        s_blink_ms++;
        if (s_blink_ms >= 500u) {
            s_blink_ms = 0u;
        }
    }
}

/* Returns bit3=override_active | bit2=Scroll | bit1=Caps | bit0=Num */
uint8_t security_led_override_mask(void)
{
    if (g_kbd_locked) {
        /* Flash all 3 physical indicator LEDs continuously (250ms ON / 250ms OFF) */
        return (s_blink_ms < 250u) ? 0x0Fu : 0x08u;
    }
    if (g_sec_rec_mode != SEC_REC_NONE) {
        /* Fast 3-LED chase during onboard password/lock-key setup */
        if (s_blink_ms < 166u) {
            return 0x09u;
        }
        if (s_blink_ms < 332u) {
            return 0x0Au;
        }
        return 0x0Cu;
    }
    return 0u;
}

void security_set_password_from_host(const __xdata uint8_t *kcs, uint8_t len)
{
    static __xdata uint8_t i, valid_len, kc;
    valid_len = 0u;
    if (g_kbd_locked) {
        return;
    }
    if (len > SECURITY_PWD_MAX) {
        len = SECURITY_PWD_MAX;
    }
    for (i = 0u; i < SECURITY_PWD_MAX; i++) {
        kc = (i < len) ? kcs[i] : 0u;
        if (kc >= 0x59u && kc <= 0x61u) { kc = (uint8_t)(kc - 0x3Bu); }
        else if (kc == 0x62u) { kc = 0x27u; }
        if (!IS_FORBIDDEN_PWD_KC(kc)) {
            s_pwd_kc[valid_len++] = kc;
        }
    }
    for (i = valid_len; i < SECURITY_PWD_MAX; i++) {
        s_pwd_kc[i] = 0u;
    }
    g_sec_pwd_len = valid_len;
    g_nvm_dirty  |= (uint8_t)(NVM_DIRTY_PASSWORD | NVM_DIRTY_SETTINGS);
}

void security_lock_now(void)
{
    if (g_sec_pwd_len == 0u) {
        /* Prevent accidental lockout when no password has been configured yet */
        rgb_flash_banner(255u, 160u, 0u, 2u);
        return;
    }
    typer_abort();
    macro_cancel_record();
    g_sec_rec_mode = SEC_REC_NONE;
    s_try_len      = 0u;
    s_blink_ms     = 0u;
    usb_release_all_hid();

    /* Ensure the active password is committed to Sector 0x36 before persisting locked=1! */
    if (security_is_pwd_flash_diff()) {
        rgb_save_custom_zones_to_flash();
        g_nvm_dirty &= (uint8_t)~NVM_DIRTY_PASSWORD;
    }

    g_kbd_locked = 1u;
    nvm_write_journal_only();
    rgb_flash_banner(255u, 0u, 0u, 1u);
}

void security_start_pwd_record(void)
{
    if (g_kbd_locked) {
        return;
    }
    typer_abort();
    macro_cancel_record();
    usb_release_all_hid();
    s_try_len      = 0u;
    s_blink_ms     = 0u;
    g_sec_rec_mode = SEC_REC_PWD;
    rgb_flash_banner(180u, 0u, 255u, 1u); /* Purple = Type new password + Enter */
}

void security_start_key_pick(void)
{
    if (g_kbd_locked) {
        return;
    }
    typer_abort();
    macro_cancel_record();
    usb_release_all_hid();
    s_blink_ms     = 0u;
    g_sec_rec_mode = SEC_REC_PICK_KEY;
    rgb_flash_banner(0u, 220u, 255u, 1u); /* Cyan = Press desired Lock Key (Esc clears) */
}

void security_on_rec_key(uint8_t slot, uint8_t kc, uint8_t fn_down)
{
    uint8_t i;

    if (g_sec_rec_mode == SEC_REC_PICK_KEY) {
        if (slot == CHIMERA_SLOT_FN) {
            return;
        }
        if (kc == 0x29u) { /* Escape clears custom lock key (Fn+Delete remains active) */
            g_sec_lock_slot   = SECURITY_SLOT_NONE;
            g_sec_lock_use_fn = 0u;
            g_sec_rec_mode    = SEC_REC_NONE;
            nvm_mark_dirty(NVM_DIRTY_SETTINGS);
            rgb_flash_banner(255u, 160u, 0u, 2u);
            return;
        }
        /* Do not allow binding Fn+S / Fn+R / Fn+= / Fn+- as Lock Key */
        if (fn_down && (kc == 0x16u || kc == 0x15u || kc == 0x2Eu || kc == 0x2Du || kc == 0x2Bu)) {
            rgb_flash_banner(255u, 0u, 0u, 2u);
            g_sec_rec_mode = SEC_REC_NONE;
            return;
        }
        g_sec_lock_slot   = slot;
        g_sec_lock_use_fn = fn_down ? 1u : 0u;
        g_sec_rec_mode    = SEC_REC_NONE;
        nvm_mark_dirty(NVM_DIRTY_SETTINGS);
        rgb_flash_banner(0u, 255u, 40u, 2u);
        return;
    }

    if (g_sec_rec_mode == SEC_REC_PWD) {
        if (kc == 0u) {
            return;
        }
        if (kc == 0x29u) { /* Escape cancels password recording */
            g_sec_rec_mode = SEC_REC_NONE;
            s_try_len      = 0u;
            rgb_flash_banner(255u, 160u, 0u, 1u);
            return;
        }
        if (kc == 0x2Au) { /* Backspace removes last key */
            if (s_try_len > 0u) {
                s_try_len--;
            }
            return;
        }
        if (kc == 0x28u || kc == 0x58u) { /* Enter / KP Enter confirms */
            g_sec_pwd_len = s_try_len;
            for (i = 0u; i < SECURITY_PWD_MAX; i++) {
                s_pwd_kc[i] = (i < s_try_len) ? s_try_kc[i] : 0u;
            }
            s_try_len      = 0u;
            g_sec_rec_mode = SEC_REC_NONE;
            nvm_mark_dirty((uint8_t)(NVM_DIRTY_PASSWORD | NVM_DIRTY_SETTINGS));
            if (g_sec_pwd_len > 0u) {
                rgb_flash_banner(0u, 255u, 40u, 2u);  /* Green x2 = Password set! */
            } else {
                rgb_flash_banner(255u, 160u, 0u, 2u); /* Amber x2 = Password cleared! */
            }
            return;
        }
        if (kc < 0x04u || kc >= 0xE0u) {
            return;
        }
        kc = norm_numpad_main(kc);
        if (s_try_len < SECURITY_PWD_MAX) {
            s_try_kc[s_try_len++] = kc;
            rgb_preview_zone((uint8_t)(s_try_len % CHIMERA_RGB_ZONES), 180u, 0u, 255u);
        } else {
            rgb_flash_banner(255u, 0u, 0u, 1u);
        }
    }
}

void security_on_locked_key(uint8_t kc)
{
    uint8_t i, diff;

    if (kc == 0u) {
        return;
    }
    if (kc == 0x29u) { /* Escape clears current attempt */
        s_try_len = 0u;
        return;
    }
    if (kc == 0x2Au) { /* Backspace deletes last entered key */
        if (s_try_len > 0u && s_try_len <= SECURITY_PWD_MAX) {
            s_try_len--;
        } else {
            s_try_len = 0u;
        }
        return;
    }
    if (kc == 0x28u || kc == 0x58u) { /* Enter / KP Enter checks password */
        diff = (uint8_t)(s_try_len ^ g_sec_pwd_len);
        if (g_sec_pwd_len == 0u) {
            diff = 0u;
        }
        for (i = 0u; i < g_sec_pwd_len; i++) {
            uint8_t entered = (i < s_try_len && s_try_len <= SECURITY_PWD_MAX) ? s_try_kc[i] : 0u;
            diff |= (uint8_t)(entered ^ s_pwd_kc[i]);
        }
        s_try_len = 0u;
        if (diff == 0u) {
            /* Correct password: show all RGB Green, stop 3-LED blink, persist unlocked! */
            g_kbd_locked = 0u;
            nvm_write_journal_only();
            rgb_flash_banner(0u, 255u, 40u, 3u);
        } else {
            /* Wrong password: show all RGB Red, keep 3 LEDs flashing! */
            rgb_flash_banner(255u, 0u, 0u, 3u);
        }
        return;
    }

    if (kc < 0x04u || kc >= 0xE0u) {
        return;
    }
    kc = norm_numpad_main(kc);
    if (s_try_len < SECURITY_PWD_MAX) {
        s_try_kc[s_try_len++] = kc;
    } else {
        s_try_len = (uint8_t)(SECURITY_PWD_MAX + 1u); /* Overflow taints attempt until Esc/Enter */
    }
}
