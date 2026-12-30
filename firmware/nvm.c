/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Explicit Non-Volatile EEPROM / Data-Flash Manager for Chimera KM7 (SH68F903A) — v2.4
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include "nvm.h"
#include "sh68f903a.h"
#include "keymap.h"
#include "rgb.h"
#include "keepawake.h"
#include "usb.h"
#include "security.h"
#include "macro.h"
#include "typer.h"

volatile __data uint8_t g_nvm_dirty;
__xdata  uint8_t g_nvm_save_gen;
__xdata  uint8_t g_nvm_active_slot;

static __xdata uint8_t s_rec_buf[FLASH_JOURNAL_SLOT_SIZE];

static uint8_t calc_rec_checksum(const __xdata uint8_t *buf)
{
    uint8_t i, k = 0u, acc = 0x3Cu;
    for (i = 0u; i < 31u; i++, k = (uint8_t)(k + 17u)) {
        acc = (uint8_t)((acc + buf[i]) ^ k);
    }
    return acc;
}

static const __code uint8_t *journal_slot_ptr(uint8_t s)
{
    return (const __code uint8_t *)(uint16_t)(FLASH_JOURNAL_ADDR + ((uint16_t)s << 5));
}

static uint8_t is_code_slot_valid(const __code uint8_t *p)
{
    uint8_t i, k = 0u, acc = 0x3Cu;

    if (p[0] != 0xA5u || p[1] != 0x5Au) {
        return 0u;
    }
    for (i = 0u; i < 31u; i++, k = (uint8_t)(k + 17u)) {
        acc = (uint8_t)((acc + p[i]) ^ k);
    }
    return (acc == p[31]) ? 1u : 0u;
}

/* SH68F903A SSP sector erase clears bytes to 0x00; byte program sets bits 0 -> 1 */
static uint8_t is_code_slot_erased(const __code uint8_t *p)
{
    uint8_t i;
    for (i = 0u; i < FLASH_JOURNAL_SLOT_SIZE; i++) {
        if (p[i] != 0x00u) {
            return 0u;
        }
    }
    return 1u;
}

static uint8_t find_latest_journal_slot(void)
{
    uint8_t s;
    uint8_t latest = 0xFFu;
    for (s = 0u; s < FLASH_JOURNAL_SLOTS; s++) {
        if (is_code_slot_valid(journal_slot_ptr(s))) {
            latest = s;
        }
    }
    return latest;
}

static void pack_current_settings(uint8_t seq)
{
    const __xdata uint8_t *rgb_raw = (const __xdata uint8_t *)&g_rgb_cfg.mode;
    const __xdata uint8_t *ka_raw  = (const __xdata uint8_t *)&g_ka_cfg;
    uint8_t i;

    s_rec_buf[0] = 0xA5u;
    s_rec_buf[1] = 0x5Au;
    s_rec_buf[2] = seq;
    for (i = 0u; i < 8u; i++) {
        s_rec_buf[3u + i] = rgb_raw[i];
    }
    s_rec_buf[11] = (uint8_t)(g_status_flags & (uint8_t)(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP));
    for (i = 0u; i < 15u; i++) {
        s_rec_buf[12u + i] = ka_raw[i];
    }
    s_rec_buf[27] = g_rgb_edit_zone;
    /* Encode lock_slot ^ 0xFF so v2.3 records (0x00) decode as 0xFF = SECURITY_SLOT_NONE;
     * pack typer_delay_ms (1..20) in bits 2..7 of [29] so v2.4 records (0) decode as default 2ms. */
    s_rec_buf[28] = (uint8_t)(g_sec_lock_slot ^ 0xFFu);
    s_rec_buf[29] = (uint8_t)((g_sec_lock_use_fn ? 1u : 0u) | (uint8_t)(g_typer_delay_ms << 2));
    s_rec_buf[30] = (g_kbd_locked && g_sec_pwd_len > 0u) ? 1u : 0u;
    s_rec_buf[31] = calc_rec_checksum(s_rec_buf);
}

static void apply_journal_slot(uint8_t slot)
{
    const __code uint8_t *p = journal_slot_ptr(slot);
    __xdata uint8_t *rgb_raw = (__xdata uint8_t *)&g_rgb_cfg.mode;
    __xdata uint8_t *ka_raw  = (__xdata uint8_t *)&g_ka_cfg;
    uint8_t i, lslot;

    g_nvm_save_gen  = p[2];
    g_rgb_cfg.magic = 0xAAu;
    for (i = 0u; i < 8u; i++) {
        rgb_raw[i] = p[3u + i];
    }
    if (g_rgb_cfg.mode >= RGB_MODE_COUNT)        { g_rgb_cfg.mode       = RGB_MODE_WAVE; }
    if (g_rgb_cfg.brightness > RGB_MAX_BRIGHTNESS){ g_rgb_cfg.brightness = 4u; }
    if (g_rgb_cfg.speed > RGB_MAX_SPEED)         { g_rgb_cfg.speed      = 2u; }
    if (g_rgb_cfg.color_idx >= RGB_PRESET_COLORS){ g_rgb_cfg.color_idx  = 4u; }
    g_rgb_cfg.muted = g_rgb_cfg.muted ? 1u : 0u;
    g_rgb_edit_zone = (p[27] < CHIMERA_RGB_ZONES) ? p[27] : 0u;

    g_status_flags &= (uint8_t)~(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP);
    g_status_flags |= (uint8_t)(p[11] & (uint8_t)(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP));

    for (i = 0u; i < 15u; i++) {
        ka_raw[i] = p[12u + i];
    }
    g_ka_cfg.flags &= 0x07u;

    lslot             = (uint8_t)(p[28] ^ 0xFFu);
    g_sec_lock_slot   = (lslot < CHIMERA_KEYMAP_SLOTS && lslot != CHIMERA_SLOT_FN) ? lslot : SECURITY_SLOT_NONE;
    g_sec_lock_use_fn = (p[29] & 1u) ? 1u : 0u;
    i                 = (uint8_t)(p[29] >> 2);
    g_typer_delay_ms  = (i >= TYPER_DELAY_MIN_MS && i <= TYPER_DELAY_MAX_MS) ? i : TYPER_DELAY_DEFAULT_MS;
    g_kbd_locked      = (p[30] && g_sec_pwd_len > 0u) ? 1u : 0u;

    keepawake_on_cfg_updated();
    rgb_mark_dirty();
}

void nvm_init(void)
{
    g_nvm_dirty       = 0u;
    g_nvm_save_gen    = 0u;
    g_nvm_active_slot = find_latest_journal_slot();

    keymap_init();
    keepawake_init();
    security_init();
    macro_init();
    typer_reset_defaults();
    rgb_init();

    if (g_nvm_active_slot != 0xFFu) {
        apply_journal_slot(g_nvm_active_slot);
    }
    g_nvm_dirty = 0u;
}

void nvm_reload_all(void)
{
    if (g_kbd_locked) {
        return;
    }
    g_status_flags &= (uint8_t)~(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP);
    keymap_init();
    keepawake_reset_defaults();
    security_load_pwd_from_flash();
    macro_load_from_flash();
    typer_reset_defaults();
    rgb_load_custom_zones_from_flash();

    g_nvm_active_slot = find_latest_journal_slot();
    if (g_nvm_active_slot != 0xFFu) {
        apply_journal_slot(g_nvm_active_slot);
    }
    g_nvm_dirty = 0u;
    rgb_banner(RGB_BAN(RGB_BAN_CYAN, 2u)); /* Cyan x2 = Reloaded from EEPROM */
}

void nvm_write_journal_only(void)
{
    uint8_t next_gen, target_slot, i;
    uint16_t addr;
    uint8_t need_write = 1u;

    if (g_nvm_active_slot != 0xFFu) {
        const __code uint8_t *cur = journal_slot_ptr(g_nvm_active_slot);
        pack_current_settings(g_nvm_save_gen);
        need_write = 0u;
        for (i = 3u; i <= 30u; i++) {
            if (cur[i] != s_rec_buf[i]) {
                need_write = 1u;
                break;
            }
        }
    }
    if (!need_write) {
        return;
    }

    next_gen = (uint8_t)(g_nvm_save_gen + 1u);
    if (next_gen == 0u) {
        next_gen = 1u;
    }
    pack_current_settings(next_gen);

    target_slot = (g_nvm_active_slot == 0xFFu) ? 0u : (uint8_t)(g_nvm_active_slot + 1u);
    addr = (uint16_t)journal_slot_ptr(target_slot);
    if (target_slot >= FLASH_JOURNAL_SLOTS || !is_code_slot_erased((const __code uint8_t *)addr)) {
        ssp_erase_sector(FLASH_JOURNAL_SECTOR_0);
        ssp_erase_sector(FLASH_JOURNAL_SECTOR_1);
        target_slot = 0u;
        addr = FLASH_JOURNAL_ADDR;
    }

    ssp_write_xdata_nz(addr, s_rec_buf, FLASH_JOURNAL_SLOT_SIZE);
    g_nvm_active_slot = target_slot;
    g_nvm_save_gen    = next_gen;
}

void nvm_save_all(void)
{
    __bit saved_ea;
    if (g_kbd_locked) {
        return;
    }
    /* Clear dirty mask atomically BEFORE ~20ms SSP writes so mid-save USB edits stay dirty */
    saved_ea    = EA;
    EA          = 0;
    g_nvm_dirty = 0u;
    EA          = saved_ea;

    keymap_save_to_flash();
    macro_save_to_flash();
    rgb_save_custom_zones_to_flash(); /* Also commits Password Vault @ 0x6C80 */
    nvm_write_journal_only();

    rgb_banner(RGB_BAN(RGB_BAN_GREEN, 2u)); /* Bright Green x2 = All Saved to EEPROM */
}
