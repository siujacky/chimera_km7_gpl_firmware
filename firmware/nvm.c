/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Explicit Non-Volatile EEPROM / Data-Flash Manager for Chimera KM7 (SH68F903A)
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include "nvm.h"
#include "sh68f903a.h"
#include "keymap.h"
#include "rgb.h"
#include "keepawake.h"
#include "usb.h"

volatile uint8_t g_nvm_dirty;
__xdata  uint8_t g_nvm_save_gen;
__xdata  uint8_t g_nvm_active_slot;

static __xdata uint8_t s_rec_buf[FLASH_JOURNAL_SLOT_SIZE];

static uint8_t calc_rec_checksum(const uint8_t *buf)
{
    uint8_t i;
    uint8_t acc = 0x3Cu;
    for (i = 0u; i < 31u; i++) {
        acc = (uint8_t)((acc + buf[i]) ^ (uint8_t)(i * 17u));
    }
    return acc;
}

static uint8_t is_code_slot_valid(uint16_t addr)
{
    const __code uint8_t *p = (const __code uint8_t *)addr;
    uint8_t i;
    uint8_t acc = 0x3Cu;

    if (p[0] != 0xA5u || p[1] != 0x5Au) {
        return 0u;
    }
    for (i = 0u; i < 31u; i++) {
        acc = (uint8_t)((acc + p[i]) ^ (uint8_t)(i * 17u));
    }
    return (acc == p[31]) ? 1u : 0u;
}

/* On Sino Wealth SH68F903A embedded flash, sector erase (0xE6) clears bytes to 0x00,
 * and byte program (0x6E) sets bits 0 -> 1. */
static uint8_t is_code_slot_erased(uint16_t addr)
{
    const __code uint8_t *p = (const __code uint8_t *)addr;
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
        uint16_t addr = (uint16_t)(FLASH_JOURNAL_ADDR + (uint16_t)s * FLASH_JOURNAL_SLOT_SIZE);
        if (is_code_slot_valid(addr)) {
            latest = s;
        }
    }
    return latest;
}

static void pack_current_settings(uint8_t seq)
{
    uint8_t i;
    for (i = 0u; i < FLASH_JOURNAL_SLOT_SIZE; i++) {
        s_rec_buf[i] = 0u;
    }
    s_rec_buf[0]  = 0xA5u;
    s_rec_buf[1]  = 0x5Au;
    s_rec_buf[2]  = seq;
    s_rec_buf[3]  = g_rgb_cfg.mode;
    s_rec_buf[4]  = g_rgb_cfg.brightness;
    s_rec_buf[5]  = g_rgb_cfg.speed;
    s_rec_buf[6]  = g_rgb_cfg.color_idx;
    s_rec_buf[7]  = g_rgb_cfg.static_r;
    s_rec_buf[8]  = g_rgb_cfg.static_g;
    s_rec_buf[9]  = g_rgb_cfg.static_b;
    s_rec_buf[10] = g_rgb_cfg.muted ? 1u : 0u;
    s_rec_buf[11] = (uint8_t)(g_status_flags & (uint8_t)(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP));

    s_rec_buf[12] = g_ka_cfg.flags;
    s_rec_buf[13] = (uint8_t)(g_ka_cfg.mouse_interval_sec & 0xFFu);
    s_rec_buf[14] = (uint8_t)(g_ka_cfg.mouse_interval_sec >> 8);
    s_rec_buf[15] = (uint8_t)(g_ka_cfg.mouse_step_px & 0xFFu);
    s_rec_buf[16] = (uint8_t)(g_ka_cfg.mouse_step_px >> 8);
    s_rec_buf[17] = g_ka_cfg.mouse_led_zone;
    s_rec_buf[18] = g_ka_cfg.mouse_led_r;
    s_rec_buf[19] = g_ka_cfg.mouse_led_g;
    s_rec_buf[20] = g_ka_cfg.mouse_led_b;
    s_rec_buf[21] = (uint8_t)(g_ka_cfg.numlock_interval_sec & 0xFFu);
    s_rec_buf[22] = (uint8_t)(g_ka_cfg.numlock_interval_sec >> 8);
    s_rec_buf[23] = g_ka_cfg.numlock_led_zone;
    s_rec_buf[24] = g_ka_cfg.numlock_led_r;
    s_rec_buf[25] = g_ka_cfg.numlock_led_g;
    s_rec_buf[26] = g_ka_cfg.numlock_led_b;
    s_rec_buf[27] = g_rgb_edit_zone;
    s_rec_buf[31] = calc_rec_checksum(s_rec_buf);
}

static void apply_journal_slot(uint8_t slot)
{
    const __code uint8_t *p = (const __code uint8_t *)(FLASH_JOURNAL_ADDR + (uint16_t)slot * FLASH_JOURNAL_SLOT_SIZE);

    g_nvm_save_gen        = p[2];
    g_rgb_cfg.magic       = 0xAAu;
    g_rgb_cfg.mode        = (p[3] < RGB_MODE_COUNT) ? p[3] : RGB_MODE_WAVE;
    g_rgb_cfg.brightness  = (p[4] <= RGB_MAX_BRIGHTNESS) ? p[4] : 4u;
    g_rgb_cfg.speed       = (p[5] <= RGB_MAX_SPEED) ? p[5] : 2u;
    g_rgb_cfg.color_idx   = (p[6] < RGB_PRESET_COLORS) ? p[6] : 4u;
    g_rgb_cfg.static_r    = p[7];
    g_rgb_cfg.static_g    = p[8];
    g_rgb_cfg.static_b    = p[9];
    g_rgb_cfg.muted       = p[10] ? 1u : 0u;
    g_rgb_edit_zone       = (p[27] < CHIMERA_RGB_ZONES) ? p[27] : 0u;

    g_status_flags &= (uint8_t)~(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP);
    g_status_flags |= (uint8_t)(p[11] & (uint8_t)(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP));

    g_ka_cfg.flags                = (uint8_t)(p[12] & 0x07u);
    g_ka_cfg.mouse_interval_sec   = (uint16_t)p[13] | ((uint16_t)p[14] << 8);
    g_ka_cfg.mouse_step_px        = (uint16_t)p[15] | ((uint16_t)p[16] << 8);
    g_ka_cfg.mouse_led_zone       = p[17];
    g_ka_cfg.mouse_led_r          = p[18];
    g_ka_cfg.mouse_led_g          = p[19];
    g_ka_cfg.mouse_led_b          = p[20];
    g_ka_cfg.numlock_interval_sec = (uint16_t)p[21] | ((uint16_t)p[22] << 8);
    g_ka_cfg.numlock_led_zone     = p[23];
    g_ka_cfg.numlock_led_r        = p[24];
    g_ka_cfg.numlock_led_g        = p[25];
    g_ka_cfg.numlock_led_b        = p[26];

    keepawake_on_cfg_updated();
    rgb_mark_dirty();
}

void nvm_mark_dirty(uint8_t mask)
{
    g_nvm_dirty |= mask;
}

void nvm_init(void)
{
    g_nvm_dirty       = 0u;
    g_nvm_save_gen    = 0u;
    g_nvm_active_slot = find_latest_journal_slot();

    /* Keymap & 24-zone custom RGB palette load from Sectors 0x35 and 0x36 */
    keymap_init();
    keepawake_init();
    rgb_init();

    /* Overlay latest wear-leveled settings journal record if present */
    if (g_nvm_active_slot != 0xFFu) {
        apply_journal_slot(g_nvm_active_slot);
    }
    g_nvm_dirty = 0u;
}

void nvm_reload_all(void)
{
    g_status_flags &= (uint8_t)~(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP);
    keymap_init();
    keepawake_load_from_flash();
    rgb_load_custom_zones_from_flash();

    g_nvm_active_slot = find_latest_journal_slot();
    if (g_nvm_active_slot != 0xFFu) {
        apply_journal_slot(g_nvm_active_slot);
    }
    g_nvm_dirty = 0u;
    rgb_flash_banner(0u, 220u, 255u, 2u); /* 2x Cyan blink = Reloaded from EEPROM */
}

void nvm_save_all(void)
{
    uint8_t next_gen;
    uint8_t target_slot;
    uint16_t addr;
    uint8_t need_settings_write = 1u;
    uint8_t i;

    /* 1. Save 126-slot Keymap to Sector 0x35 (auto-skips erase if unchanged) */
    keymap_save_to_flash();

    /* 2. Save 24-zone Custom RGB Palette to Sector 0x36 (auto-skips erase if unchanged) */
    rgb_save_custom_zones_to_flash();

    /* 3. Save Settings + Keep-Awake + Locks to wear-leveled 32-slot Journal (0x6600..0x69FF) */
    if (g_nvm_active_slot != 0xFFu) {
        const __code uint8_t *cur = (const __code uint8_t *)(FLASH_JOURNAL_ADDR + (uint16_t)g_nvm_active_slot * FLASH_JOURNAL_SLOT_SIZE);
        pack_current_settings(g_nvm_save_gen);
        need_settings_write = 0u;
        for (i = 3u; i <= 27u; i++) {
            if (cur[i] != s_rec_buf[i]) {
                need_settings_write = 1u;
                break;
            }
        }
    }

    if (need_settings_write) {
        next_gen = (uint8_t)(g_nvm_save_gen + 1u);
        if (next_gen == 0u) {
            next_gen = 1u;
        }
        pack_current_settings(next_gen);

        if (g_nvm_active_slot == 0xFFu) {
            target_slot = 0u;
        } else {
            target_slot = (uint8_t)(g_nvm_active_slot + 1u);
        }

        if (target_slot >= FLASH_JOURNAL_SLOTS) {
            ssp_erase_sector(FLASH_JOURNAL_SECTOR_0);
            ssp_erase_sector(FLASH_JOURNAL_SECTOR_1);
            target_slot = 0u;
        }

        addr = (uint16_t)(FLASH_JOURNAL_ADDR + (uint16_t)target_slot * FLASH_JOURNAL_SLOT_SIZE);
        if (!is_code_slot_erased(addr)) {
            ssp_erase_sector(FLASH_JOURNAL_SECTOR_0);
            ssp_erase_sector(FLASH_JOURNAL_SECTOR_1);
            target_slot = 0u;
            addr = FLASH_JOURNAL_ADDR;
        }

        for (i = 0u; i < FLASH_JOURNAL_SLOT_SIZE; i++) {
            ssp_write_byte((uint16_t)(addr + i), s_rec_buf[i]);
        }

        g_nvm_active_slot = target_slot;
        g_nvm_save_gen    = next_gen;
    }

    g_nvm_dirty = 0u;
    rgb_flash_banner(0u, 255u, 60u, 2u); /* 2x Bright Green blink = Saved to EEPROM! */
}
