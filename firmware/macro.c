/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * 10-Slot Fn + Key Text Macro Recorder, Storage & Streaming Engine (SH68F903A)
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include "macro.h"
#include "sh68f903a.h"
#include "keymap.h"
#include "rgb.h"
#include "usb.h"
#include "nvm.h"
#include "typer.h"
#include "security.h"

__xdata macro_slot_t g_macros[MACRO_SLOTS];
__xdata uint8_t g_macro_rec_state;
__xdata uint8_t g_macro_used_count;

static __xdata uint8_t s_rec_slot;
static __xdata uint8_t s_rec_kc;
static __xdata uint8_t s_rec_len;
static __xdata uint8_t s_rec_buf[MACRO_TEXT_MAX];

/* Compact HID-to-ASCII tables for onboard macro typing */
static const __code char k_shift_digits[] = "!@#$%^&*()";
static const __code char k_punct_norm[]   = "-=[]\\#;'`,./";
static const __code char k_punct_shift[]  = "_+{}|~:\"~<>?";
static const __code char k_numpad_map[]   = "/*-+\n1234567890.";

static uint8_t hid_key_to_ascii(uint8_t kc, uint8_t shift)
{
    uint8_t upper;
    if (kc >= 0x04u && kc <= 0x1Du) {
        upper = shift ? 1u : 0u;
        if (g_usb_leds & 0x02u) {
            upper ^= 1u;
        }
        return (uint8_t)((upper ? 'A' : 'a') + (kc - 0x04u));
    }
    if (kc >= 0x1Eu && kc <= 0x26u) {
        return shift ? (uint8_t)k_shift_digits[kc - 0x1Eu] : (uint8_t)('1' + (kc - 0x1Eu));
    }
    if (kc == 0x27u) {
        return shift ? (uint8_t)')' : (uint8_t)'0';
    }
    if (kc == 0x28u) {
        return (uint8_t)'\n';
    }
    if (kc == 0x2Bu) {
        return (uint8_t)'\t';
    }
    if (kc == 0x2Cu) {
        return (uint8_t)' ';
    }
    if (kc >= 0x2Du && kc <= 0x38u) {
        return (uint8_t)(shift ? k_punct_shift[kc - 0x2Du] : k_punct_norm[kc - 0x2Du]);
    }
    if (kc >= 0x54u && kc <= 0x63u) {
        return (uint8_t)k_numpad_map[kc - 0x54u];
    }
    if (kc == 0x64u) {
        return shift ? (uint8_t)'|' : (uint8_t)'\\';
    }
    return 0u;
}

#define MACRO_BANK_BYTES (5u * sizeof(macro_slot_t)) /* 490 bytes per 5-slot bank */

static uint8_t calc_bank_checksum_ram(const __xdata uint8_t *raw, uint8_t base_slot)
{
    uint16_t rem = MACRO_BANK_BYTES;
    uint8_t idx = 0u;
    uint8_t acc = (uint8_t)(0x4Du ^ base_slot);
    while (rem--) {
        acc = (uint8_t)((acc + *raw++) ^ idx++);
    }
    return acc;
}

static void load_bank_from_flash(uint8_t bank)
{
    uint16_t flash_addr = bank ? FLASH_MACRO_ADDR_1 : FLASH_MACRO_ADDR_0;
    uint8_t  base_slot  = bank ? 5u : 0u;
    const __code uint8_t *p = (const __code uint8_t *)flash_addr;
    const __code uint8_t *fp;
    __xdata uint8_t *dst = (__xdata uint8_t *)&g_macros[base_slot];
    uint16_t rem;
    uint8_t s, idx = 0u, acc;

    if (p[0] != 0x4Du || p[1] != 0x35u || p[2] != base_slot) {
        return;
    }
    acc = (uint8_t)(0x4Du ^ base_slot);
    fp  = p + 4;
    rem = MACRO_BANK_BYTES;
    while (rem--) {
        acc = (uint8_t)((acc + *fp++) ^ idx++);
    }
    if (acc != p[3]) {
        return;
    }
    fp  = p + 4;
    rem = MACRO_BANK_BYTES;
    while (rem--) {
        *dst++ = *fp++;
    }
    {
        __xdata macro_slot_t *ms = &g_macros[base_slot];
        for (s = 0u; s < 5u; s++, ms++) {
            if (ms->len > MACRO_TEXT_MAX || ms->trigger_kc == 0u || MACRO_IS_RESERVED_KC(ms->trigger_kc)) {
                ms->trigger_kc = 0u;
                ms->len        = 0u;
            }
        }
    }
}

static void save_bank_to_flash(uint8_t bank)
{
    uint8_t  sector     = bank ? FLASH_MACRO_SECTOR_1 : FLASH_MACRO_SECTOR_0;
    uint16_t flash_addr = bank ? FLASH_MACRO_ADDR_1 : FLASH_MACRO_ADDR_0;
    uint8_t  base_slot  = bank ? 5u : 0u;
    const __code uint8_t *p = (const __code uint8_t *)flash_addr;
    const __xdata uint8_t *src = (const __xdata uint8_t *)&g_macros[base_slot];
    uint8_t chk = calc_bank_checksum_ram(src, base_slot);
    uint16_t rem;
    uint8_t s;
    __xdata uint8_t diff = 0u;
    __xdata uint8_t all_empty = 1u;

    {
        const __xdata macro_slot_t *ms = &g_macros[base_slot];
        for (s = 0u; s < 5u; s++, ms++) {
            if (ms->trigger_kc != 0u && ms->len > 0u) {
                all_empty = 0u;
            }
        }
    }
    if (all_empty && p[0] == 0x00u && p[1] == 0x00u) {
        return;
    }
    if (p[0] != 0x4Du || p[1] != 0x35u || p[2] != base_slot || p[3] != chk) {
        diff = 1u;
    } else {
        const __code uint8_t *fp = p + 4;
        const __xdata uint8_t *sp = src;
        rem = MACRO_BANK_BYTES;
        while (rem--) {
            if (*fp++ != *sp++) {
                diff = 1u;
                break;
            }
        }
    }
    if (!diff) {
        return;
    }

    ssp_erase_sector(sector);
    if (all_empty) {
        return;
    }
    ssp_write_byte(flash_addr + 0u, 0x4Du);
    ssp_write_byte(flash_addr + 1u, 0x35u);
    ssp_write_byte(flash_addr + 2u, base_slot);
    ssp_write_byte(flash_addr + 3u, chk);
    ssp_write_xdata_nz((uint16_t)(flash_addr + 4u), src, MACRO_BANK_BYTES);
}

void macro_refresh_count(void)
{
    uint8_t s, cnt = 0u;
    const __xdata macro_slot_t *ms = g_macros;
    for (s = 0u; s < MACRO_SLOTS; s++, ms++) {
        if (ms->trigger_kc != 0u && ms->len > 0u) {
            cnt++;
        }
    }
    g_macro_used_count = cnt;
}

void macro_reset_defaults(void)
{
    uint16_t i;
    __xdata uint8_t *raw = (__xdata uint8_t *)g_macros;
    g_macro_rec_state  = MACRO_REC_IDLE;
    g_macro_used_count = 0u;
    s_rec_slot         = 0u;
    s_rec_kc           = 0u;
    s_rec_len          = 0u;
    for (i = 0u; i < (uint16_t)sizeof(g_macros); i++) {
        raw[i] = 0u;
    }
}

void macro_load_from_flash(void)
{
    uint8_t s, j;
    __xdata macro_slot_t *ms = g_macros;
    macro_reset_defaults();
    load_bank_from_flash(0u);
    load_bank_from_flash(1u);
    /* Deduplicate trigger keycodes across banks */
    for (s = 0u; s < MACRO_SLOTS; s++, ms++) {
        uint8_t tk = ms->trigger_kc;
        if (tk != 0u && ms->len > 0u) {
            __xdata macro_slot_t *mj = ms + 1;
            for (j = (uint8_t)(s + 1u); j < MACRO_SLOTS; j++, mj++) {
                if (mj->trigger_kc == tk) {
                    mj->trigger_kc = 0u;
                    mj->len        = 0u;
                }
            }
        }
    }
    macro_refresh_count();
}

void macro_save_to_flash(void)
{
    save_bank_to_flash(0u);
    save_bank_to_flash(1u);
}

void macro_init(void)
{
    macro_load_from_flash();
}

void macro_play_slot(uint8_t idx)
{
    const __xdata macro_slot_t *ms;
    if (g_kbd_locked || idx >= MACRO_SLOTS) {
        return;
    }
    ms = &g_macros[idx];
    if (ms->len > 0u) {
        typer_start_xdata(ms->text, ms->len);
    }
}

uint8_t macro_try_trigger(uint8_t kc)
{
    uint8_t s;
    const __xdata macro_slot_t *ms = g_macros;
    if (kc == 0u || g_kbd_locked) {
        return 0u;
    }
    for (s = 0u; s < MACRO_SLOTS; s++, ms++) {
        if (ms->trigger_kc == kc && ms->len > 0u) {
            typer_start_xdata(ms->text, ms->len);
            return 1u;
        }
    }
    return 0u;
}

void macro_cancel_record(void)
{
    g_macro_rec_state = MACRO_REC_IDLE;
    s_rec_len         = 0u;
}

void macro_toggle_record(void)
{
    uint8_t i;
    if (g_kbd_locked) {
        return;
    }
    if (g_macro_rec_state == MACRO_REC_IDLE) {
        typer_abort();
        usb_release_all_hid();
        g_macro_rec_state = MACRO_REC_PICK_KEY;
        s_rec_len         = 0u;
        rgb_banner(RGB_BAN(RGB_BAN_AMBER, 1u)); /* Gold = Press target key for Fn+Key macro */
        return;
    }

    if (g_macro_rec_state == MACRO_REC_PICK_KEY) {
        macro_cancel_record();
        rgb_banner(RGB_BAN(RGB_BAN_AMBER, 1u));
        return;
    }

    /* Finishing MACRO_REC_TYPING */
    {
        __xdata macro_slot_t *ms = &g_macros[s_rec_slot];
        g_macro_rec_state = MACRO_REC_IDLE;
        if (s_rec_len > 0u) {
            __xdata macro_slot_t *mp = g_macros;
            for (i = 0u; i < MACRO_SLOTS; i++, mp++) {
                if (i != s_rec_slot && mp->trigger_kc == s_rec_kc) {
                    mp->trigger_kc = 0u;
                    mp->len        = 0u;
                }
            }
            ms->trigger_kc = s_rec_kc;
            ms->len        = s_rec_len;
        } else {
            ms->trigger_kc = 0u;
            ms->len        = 0u;
        }
        for (i = 0u; i < MACRO_TEXT_MAX; i++) {
            ms->text[i] = (i < s_rec_len) ? s_rec_buf[i] : 0u;
        }
        macro_refresh_count();
        nvm_mark_dirty(NVM_DIRTY_MACROS);
        rgb_banner(s_rec_len ? RGB_BAN(RGB_BAN_GREEN, 2u) : RGB_BAN(RGB_BAN_AMBER, 2u));
    }
}

void macro_on_rec_key(uint8_t kc, uint8_t mods_down, uint8_t fn_down)
{
    uint8_t s, ch;

    /* Fn + Tab finishes or cancels recording */
    if (fn_down && kc == 0x2Bu) {
        macro_toggle_record();
        return;
    }
    if (kc == 0u) {
        return;
    }
    if (kc == 0x29u) { /* Escape cancels recording */
        macro_cancel_record();
        rgb_banner(RGB_BAN(RGB_BAN_AMBER, 1u));
        return;
    }

    if (g_macro_rec_state == MACRO_REC_PICK_KEY) {
        uint8_t free_slot = 0xFFu;
        /* Protect reserved system Fn chords from being shadowed (0x29 Esc handled above) */
        if (kc == 0x2Bu || kc == 0x16u || kc == 0x15u ||
            kc == 0x4Cu || kc == 0x2Du || kc == 0x2Eu) {
            macro_cancel_record();
            rgb_banner(RGB_BAN(RGB_BAN_RED, 2u));
            return;
        }
        {
            const __xdata macro_slot_t *ms = g_macros;
            for (s = 0u; s < MACRO_SLOTS; s++, ms++) {
                if (ms->trigger_kc == kc) {
                    free_slot = s;
                    break;
                }
                if (free_slot == 0xFFu && (ms->trigger_kc == 0u || ms->len == 0u)) {
                    free_slot = s;
                }
            }
        }
        if (free_slot == 0xFFu) {
            /* All 10 slots already occupied by other keys */
            macro_cancel_record();
            rgb_banner(RGB_BAN(RGB_BAN_RED, 2u));
            return;
        }
        s_rec_slot        = free_slot;
        s_rec_kc          = kc;
        s_rec_len         = 0u;
        g_macro_rec_state = MACRO_REC_TYPING;
        rgb_banner(RGB_BAN(RGB_BAN_CYAN, 1u)); /* Cyan = Type macro text now, Fn+Tab to finish */
        return;
    }

    if (g_macro_rec_state == MACRO_REC_TYPING) {
        if (fn_down) {
            return;
        }
        if (kc == 0x2Au) { /* Backspace deletes last recorded char */
            if (s_rec_len > 0u) {
                s_rec_len--;
            }
            return;
        }
        ch = hid_key_to_ascii(kc, (uint8_t)(mods_down & 0x22u));
        if (ch != 0u) {
            if (s_rec_len < MACRO_TEXT_MAX) {
                uint8_t pz = s_rec_len;
                while (pz >= CHIMERA_RGB_ZONES) {
                    pz = (uint8_t)(pz - CHIMERA_RGB_ZONES);
                }
                s_rec_buf[s_rec_len++] = ch;
                rgb_preview_zone(pz, 0u, 220u, 255u);
            } else {
                rgb_banner(RGB_BAN(RGB_BAN_RED, 1u)); /* 96-char limit reached */
            }
        }
    }
}
