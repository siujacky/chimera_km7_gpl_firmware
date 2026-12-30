/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * 24-Zone WS2812B RGB Engine for iBUYPOWER Chimera KM7 (SH68F903A, P5.2) — v2.4
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include "rgb.h"
#include "sh68f903a.h"
#include "keymap.h"
#include "keepawake.h"
#include "nvm.h"
#include "security.h"

__data  uint8_t g_rgb_r;
__data  uint8_t g_rgb_g;
__data  uint8_t g_rgb_b;

__xdata rgb_config_t g_rgb_cfg;
__xdata uint8_t g_rgb_edit_zone;
__xdata uint8_t g_zone_r[CHIMERA_RGB_ZONES];
__xdata uint8_t g_zone_g[CHIMERA_RGB_ZONES];
__xdata uint8_t g_zone_b[CHIMERA_RGB_ZONES];
__xdata uint8_t g_custom_r[CHIMERA_RGB_ZONES];
__xdata uint8_t g_custom_g[CHIMERA_RGB_ZONES];
__xdata uint8_t g_custom_b[CHIMERA_RGB_ZONES];

static __xdata uint8_t s_anim_phase;
static __data  uint8_t s_dirty;
static __data  uint8_t s_need_flush;
static __xdata uint8_t s_edit_color_idx;

/* Single-zone spotlight preview state (20ms frames) */
static __xdata uint8_t s_prev_frames;
static __xdata uint8_t s_prev_zone;
static __xdata uint8_t s_prev_r;
static __xdata uint8_t s_prev_g;
static __xdata uint8_t s_prev_b;

/* Full-keyboard banner blink state (Save=Green, WrongPwd=Red, Unlock=Green) */
static __xdata uint8_t s_ban_frames;
static __xdata uint8_t s_ban_total;
static __xdata uint8_t s_ban_r;
static __xdata uint8_t s_ban_g;
static __xdata uint8_t s_ban_b;

static __data  uint8_t ws_byte;

/* 7 Preset RGB Colors: Red, Green, Blue, Yellow, Cyan, Magenta, White */
static const __code uint8_t k_preset_rgb[RGB_PRESET_COLORS][3] = {
    { 255u,   0u,   0u },
    {   0u, 255u,   0u },
    {   0u,   0u, 255u },
    { 255u, 200u,   0u },
    {   0u, 255u, 220u },
    { 255u,   0u, 180u },
    { 255u, 240u, 230u },
};

void rgb_load_preset(uint8_t idx)
{
    while (idx >= RGB_PRESET_COLORS) {
        idx = (uint8_t)(idx - RGB_PRESET_COLORS);
    }
    g_rgb_r = k_preset_rgb[idx][0];
    g_rgb_g = k_preset_rgb[idx][1];
    g_rgb_b = k_preset_rgb[idx][2];
}

void rgb_set_zone_from_globals(uint8_t z)
{
    if (z < CHIMERA_RGB_ZONES) {
        g_zone_r[z] = g_rgb_r;
        g_zone_g[z] = g_rgb_g;
        g_zone_b[z] = g_rgb_b;
    }
}

/* Fast 8-bit colour wheel into __data g_rgb_r/g/b (zero pointer dereferences!) */
static void color_wheel_load(uint8_t pos)
{
    uint8_t p;
    if (pos < 85u) {
        p = (uint8_t)(pos * 3u);
        g_rgb_r = (uint8_t)(255u - p);
        g_rgb_g = p;
        g_rgb_b = 0u;
    } else if (pos < 170u) {
        p = (uint8_t)((pos - 85u) * 3u);
        g_rgb_r = 0u;
        g_rgb_g = (uint8_t)(255u - p);
        g_rgb_b = p;
    } else {
        p = (uint8_t)((pos - 170u) * 3u);
        g_rgb_r = p;
        g_rgb_g = 0u;
        g_rgb_b = (uint8_t)(255u - p);
    }
}

static uint8_t scale_u8(uint8_t val, uint8_t br)
{
    if (br == 0u) { return 0u; }
    if (br >= 4u) { return val; }
    if (br == 3u) { return (uint8_t)((val >> 1) + (val >> 2)); }
    if (br == 2u) { return (uint8_t)(val >> 1); }
    return (uint8_t)(val >> 2);
}

/* Cycle-accurate 24 MHz 1T 8051 WS2812B byte transmitter on P5.2 (PIN_WS2812) */
static void ws2812_send_byte(uint8_t val)
{
    ws_byte = val;
    __asm
        mov  a, _ws_byte
        mov  r7, #8
    00001$:
        rlc  a
        jc   00002$
        setb _PIN_WS2812
        nop
        nop
        nop
        nop
        clr  _PIN_WS2812
        nop
        nop
        nop
        nop
        nop
        nop
        sjmp 00003$
    00002$:
        setb _PIN_WS2812
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        clr  _PIN_WS2812
        nop
        nop
    00003$:
        djnz r7, 00001$
    __endasm;
}

void rgb_flush_now(void)
{
    uint8_t i;
    __bit saved_ea = EA;
    wdt_kick();
    EA = 0;
    for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
        /* WS2812B wire order on Chimera KM7 PCB: Green, Red, Blue */
        ws2812_send_byte(g_zone_g[i]);
        ws2812_send_byte(g_zone_r[i]);
        ws2812_send_byte(g_zone_b[i]);
    }
    PIN_WS2812 = 0;
    EA = saved_ea;
    s_dirty      = 0u;
    s_need_flush = 0u;
}

void rgb_flush_if_dirty(void)
{
    if (s_need_flush) {
        rgb_flush_now();
    }
}

void rgb_preview_zone_g(uint8_t zone)
{
    if (zone >= CHIMERA_RGB_ZONES) {
        return;
    }
    s_prev_zone   = zone;
    s_prev_r      = g_rgb_r;
    s_prev_g      = g_rgb_g;
    s_prev_b      = g_rgb_b;
    s_prev_frames = 25u;
    s_dirty       = 1u;
}

static const __code uint8_t k_ban_rgb[5][3] = {
    {   0u, 255u,  50u }, /* RGB_BAN_GREEN  */
    { 255u,   0u,   0u }, /* RGB_BAN_RED    */
    { 255u, 170u,   0u }, /* RGB_BAN_AMBER  */
    {   0u, 220u, 255u }, /* RGB_BAN_CYAN   */
    { 180u,   0u, 255u }, /* RGB_BAN_PURPLE */
};

void rgb_banner(uint8_t code)
{
    uint8_t col = (uint8_t)(code & 0x0Fu);
    if (col >= 5u) {
        col = 0u;
    }
    s_ban_r      = k_ban_rgb[col][0];
    s_ban_g      = k_ban_rgb[col][1];
    s_ban_b      = k_ban_rgb[col][2];
    s_ban_frames = 0u;
    s_ban_total  = (uint8_t)((code >> 4) * 10u);
    s_dirty      = 1u;
}

static void fill_zones_from_globals(void)
{
    uint8_t i;
    for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
        g_zone_r[i] = g_rgb_r;
        g_zone_g[i] = g_rgb_g;
        g_zone_b[i] = g_rgb_b;
    }
}

static void clear_all_zones(void)
{
    g_rgb_r = 0u;
    g_rgb_g = 0u;
    g_rgb_b = 0u;
    fill_zones_from_globals();
}

static uint8_t mul8_hi(uint8_t a, uint8_t b)
{
    return (uint8_t)(((uint16_t)a * (uint16_t)b) >> 8);
}

static void rgb_apply_feedback_overlays(void)
{
    uint8_t i;
    if (s_ban_frames < s_ban_total) {
        uint8_t f = s_ban_frames;
        while (f >= 10u) {
            f = (uint8_t)(f - 10u);
        }
        if (f < 5u) {
            g_rgb_r = s_ban_r;
            g_rgb_g = s_ban_g;
            g_rgb_b = s_ban_b;
            fill_zones_from_globals();
        } else {
            clear_all_zones();
        }
        return;
    }
    if (s_prev_frames > 0u && s_prev_zone < CHIMERA_RGB_ZONES) {
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            g_zone_r[i] >>= 3;
            g_zone_g[i] >>= 3;
            g_zone_b[i] >>= 3;
        }
        g_zone_r[s_prev_zone] = s_prev_r;
        g_zone_g[s_prev_zone] = s_prev_g;
        g_zone_b[s_prev_zone] = s_prev_b;
    }
}

static void scale_rgb_globals(uint8_t br)
{
    g_rgb_r = scale_u8(g_rgb_r, br);
    g_rgb_g = scale_u8(g_rgb_g, br);
    g_rgb_b = scale_u8(g_rgb_b, br);
}

static void rgb_compute_frame(void)
{
    uint8_t i, br, tri;

    if (g_rgb_cfg.muted || g_rgb_cfg.mode == RGB_MODE_OFF || g_rgb_cfg.brightness == 0u) {
        clear_all_zones();
        keepawake_apply_rgb_overlay();
        rgb_apply_feedback_overlays();
        return;
    }

    br = g_rgb_cfg.brightness;

    switch (g_rgb_cfg.mode) {
    case RGB_MODE_WAVE:
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            color_wheel_load((uint8_t)(s_anim_phase + (uint8_t)(i * 10u)));
            scale_rgb_globals(br);
            g_zone_r[i] = g_rgb_r;
            g_zone_g[i] = g_rgb_g;
            g_zone_b[i] = g_rgb_b;
        }
        break;

    case RGB_MODE_STATIC:
        g_rgb_r = g_rgb_cfg.static_r;
        g_rgb_g = g_rgb_cfg.static_g;
        g_rgb_b = g_rgb_cfg.static_b;
        scale_rgb_globals(br);
        fill_zones_from_globals();
        break;

    case RGB_MODE_BREATHE:
        tri = (s_anim_phase & 0x80u) ? (uint8_t)(255u - ((s_anim_phase & 0x7Fu) << 1))
                                     : (uint8_t)((s_anim_phase & 0x7Fu) << 1);
        g_rgb_r = mul8_hi(scale_u8(g_rgb_cfg.static_r, br), tri);
        g_rgb_g = mul8_hi(scale_u8(g_rgb_cfg.static_g, br), tri);
        g_rgb_b = mul8_hi(scale_u8(g_rgb_cfg.static_b, br), tri);
        fill_zones_from_globals();
        break;

    case RGB_MODE_SPECTRUM:
        color_wheel_load(s_anim_phase);
        scale_rgb_globals(br);
        fill_zones_from_globals();
        break;

    case RGB_MODE_CUSTOM:
    default:
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            g_rgb_r = g_custom_r[i];
            g_rgb_g = g_custom_g[i];
            g_rgb_b = g_custom_b[i];
            scale_rgb_globals(br);
            g_zone_r[i] = g_rgb_r;
            g_zone_g[i] = g_rgb_g;
            g_zone_b[i] = g_rgb_b;
        }
        break;
    }

    keepawake_apply_rgb_overlay();
    rgb_apply_feedback_overlays();
}

void rgb_reset_defaults(void)
{
    uint8_t i;
    g_rgb_cfg.magic      = 0xAAu;
    g_rgb_cfg.mode       = RGB_MODE_WAVE;
    g_rgb_cfg.brightness = 4u;
    g_rgb_cfg.speed      = 2u;
    g_rgb_cfg.color_idx  = 4u;
    g_rgb_cfg.static_r   = k_preset_rgb[4][0];
    g_rgb_cfg.static_g   = k_preset_rgb[4][1];
    g_rgb_cfg.static_b   = k_preset_rgb[4][2];
    g_rgb_cfg.muted      = 0u;
    g_rgb_edit_zone      = 0u;

    for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
        color_wheel_load((uint8_t)(i * 10u));
        g_custom_r[i] = g_rgb_r;
        g_custom_g[i] = g_rgb_g;
        g_custom_b[i] = g_rgb_b;
    }
    s_dirty = 1u;
}

void rgb_load_custom_zones_from_flash(void)
{
    const __code uint8_t *flash_p = (const __code uint8_t *)FLASH_RGB_ADDR;
    uint8_t i;

    if (flash_p[0] == 0xAAu && flash_p[16] == 0xA5u && flash_p[17] == 0x5Au) {
        g_rgb_cfg.magic      = 0xAAu;
        g_rgb_cfg.mode       = (flash_p[1] < RGB_MODE_COUNT) ? flash_p[1] : RGB_MODE_WAVE;
        g_rgb_cfg.brightness = (flash_p[2] <= RGB_MAX_BRIGHTNESS) ? flash_p[2] : 4u;
        g_rgb_cfg.speed      = (flash_p[3] <= RGB_MAX_SPEED) ? flash_p[3] : 2u;
        g_rgb_cfg.color_idx  = (flash_p[4] < RGB_PRESET_COLORS) ? flash_p[4] : 0u;
        g_rgb_cfg.static_r   = flash_p[5];
        g_rgb_cfg.static_g   = flash_p[6];
        g_rgb_cfg.static_b   = flash_p[7];
        g_rgb_cfg.muted      = flash_p[8] ? 1u : 0u;
        uint8_t off = 32u;
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++, off = (uint8_t)(off + 3u)) {
            g_custom_r[i] = flash_p[off];
            g_custom_g[i] = flash_p[(uint8_t)(off + 1u)];
            g_custom_b[i] = flash_p[(uint8_t)(off + 2u)];
        }
        s_dirty = 1u;
    } else {
        rgb_reset_defaults();
    }
}

void rgb_init(void)
{
    PIN_WS2812       = 0;
    s_anim_phase     = 0u;
    s_prev_frames    = 0u;
    s_ban_frames     = 0u;
    s_ban_total      = 0u;
    s_edit_color_idx = 0u;
    s_need_flush     = 0u;

    rgb_load_custom_zones_from_flash();
    rgb_compute_frame();
    rgb_flush_now();
}

void rgb_prepare_20ms(void)
{
    uint8_t step = (uint8_t)(1u + g_rgb_cfg.speed * 2u);

    if (s_ban_frames < s_ban_total) {
        s_ban_frames++;
        s_dirty = 1u;
    }
    if (s_prev_frames > 0u) {
        s_prev_frames--;
        s_dirty = 1u;
    }
    if (g_rgb_cfg.mode == RGB_MODE_WAVE ||
        g_rgb_cfg.mode == RGB_MODE_BREATHE ||
        g_rgb_cfg.mode == RGB_MODE_SPECTRUM) {
        s_anim_phase = (uint8_t)(s_anim_phase + step);
        s_dirty = 1u;
    }
    if (s_dirty) {
        rgb_compute_frame();
        s_dirty      = 0u;
        s_need_flush = 1u;
    }
}

void rgb_tick_20ms(void)
{
    rgb_prepare_20ms();
    rgb_flush_if_dirty();
}

void rgb_refresh_now(void)
{
    rgb_compute_frame();
    rgb_flush_now();
}

void rgb_mark_dirty(void)
{
    s_dirty = 1u;
}

/* Atomically persists both 24-zone Custom RGB (0x6C00) and Password Vault (0x6C80) in Sector 0x36 */
void rgb_save_custom_zones_to_flash(void)
{
    const __code uint8_t *flash_p = (const __code uint8_t *)FLASH_RGB_ADDR;
    uint8_t i, off;
    uint8_t diff = security_is_pwd_flash_diff();

    if (!diff) {
        if (flash_p[0] != 0xAAu || flash_p[16] != 0xA5u || flash_p[17] != 0x5Au) {
            diff = 1u;
        } else {
            off = 32u;
            for (i = 0u; i < CHIMERA_RGB_ZONES; i++, off = (uint8_t)(off + 3u)) {
                if (flash_p[off] != g_custom_r[i] ||
                    flash_p[(uint8_t)(off + 1u)] != g_custom_g[i] ||
                    flash_p[(uint8_t)(off + 2u)] != g_custom_b[i]) {
                    diff = 1u;
                    break;
                }
            }
        }
    }
    if (!diff) {
        return;
    }

    ssp_erase_sector(FLASH_RGB_SECTOR);
    ssp_write_byte(FLASH_RGB_ADDR + 0u, 0xAAu);
    for (i = 0u; i < 8u; i++) {
        ssp_write_byte((uint16_t)(FLASH_RGB_ADDR + 1u + i), ((const __xdata uint8_t *)&g_rgb_cfg.mode)[i]);
    }
    ssp_write_byte(FLASH_RGB_ADDR + 16u, 0xA5u);
    ssp_write_byte(FLASH_RGB_ADDR + 17u, 0x5Au);

    off = 32u;
    for (i = 0u; i < CHIMERA_RGB_ZONES; i++, off = (uint8_t)(off + 3u)) {
        ssp_write_byte((uint16_t)(FLASH_RGB_ADDR + off), g_custom_r[i]);
        ssp_write_byte((uint16_t)(FLASH_RGB_ADDR + off + 1u), g_custom_g[i]);
        ssp_write_byte((uint16_t)(FLASH_RGB_ADDR + off + 2u), g_custom_b[i]);
    }
    security_write_pwd_to_sector36();
}

void rgb_cycle_mode(void)
{
    g_rgb_cfg.muted = 0u;
    g_rgb_cfg.mode++;
    if (g_rgb_cfg.mode >= RGB_MODE_COUNT || g_rgb_cfg.mode == RGB_MODE_OFF) {
        g_rgb_cfg.mode = RGB_MODE_WAVE;
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    s_dirty = 1u;
}

void rgb_cycle_color(void)
{
    uint8_t idx = (uint8_t)((g_rgb_cfg.color_idx + 1u) % RGB_PRESET_COLORS);
    g_rgb_cfg.color_idx = idx;
    rgb_load_preset(idx);
    g_rgb_cfg.static_r  = g_rgb_r;
    g_rgb_cfg.static_g  = g_rgb_g;
    g_rgb_cfg.static_b  = g_rgb_b;
    if (g_rgb_cfg.mode != RGB_MODE_STATIC && g_rgb_cfg.mode != RGB_MODE_BREATHE) {
        g_rgb_cfg.mode = RGB_MODE_STATIC;
    }
    g_rgb_cfg.muted = 0u;
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    s_dirty = 1u;
}

void rgb_step_brightness(int8_t dir)
{
    if (dir > 0) {
        g_rgb_cfg.muted = 0u;
        if (g_rgb_cfg.brightness < RGB_MAX_BRIGHTNESS) {
            g_rgb_cfg.brightness++;
        }
    } else if (g_rgb_cfg.brightness > 0u) {
        g_rgb_cfg.brightness--;
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    s_dirty = 1u;
}

void rgb_step_speed(int8_t dir)
{
    if (dir > 0) {
        if (g_rgb_cfg.speed < RGB_MAX_SPEED) {
            g_rgb_cfg.speed++;
        }
    } else if (g_rgb_cfg.speed > 0u) {
        g_rgb_cfg.speed--;
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
}

void rgb_toggle_mute(void)
{
    g_rgb_cfg.muted ^= 1u;
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    s_dirty = 1u;
}

void rgb_edit_zone_step(int8_t dir)
{
    if (dir > 0) {
        g_rgb_edit_zone = (uint8_t)((g_rgb_edit_zone + 1u) % CHIMERA_RGB_ZONES);
    } else {
        g_rgb_edit_zone = (g_rgb_edit_zone == 0u) ? (uint8_t)(CHIMERA_RGB_ZONES - 1u)
                                                  : (uint8_t)(g_rgb_edit_zone - 1u);
    }
    g_rgb_cfg.mode  = RGB_MODE_CUSTOM;
    g_rgb_cfg.muted = 0u;
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    rgb_preview_zone(g_rgb_edit_zone,
                     g_custom_r[g_rgb_edit_zone],
                     g_custom_g[g_rgb_edit_zone],
                     g_custom_b[g_rgb_edit_zone]);
}

void rgb_edit_zone_cycle_color(void)
{
    s_edit_color_idx = (uint8_t)((s_edit_color_idx + 1u) % (uint8_t)(RGB_PRESET_COLORS + 1u));
    if (s_edit_color_idx == RGB_PRESET_COLORS) {
        g_rgb_r = 0u; g_rgb_g = 0u; g_rgb_b = 0u;
    } else {
        rgb_load_preset(s_edit_color_idx);
    }
    g_rgb_cfg.mode  = RGB_MODE_CUSTOM;
    g_rgb_cfg.muted = 0u;
    g_custom_r[g_rgb_edit_zone] = g_rgb_r;
    g_custom_g[g_rgb_edit_zone] = g_rgb_g;
    g_custom_b[g_rgb_edit_zone] = g_rgb_b;
    nvm_mark_dirty((uint8_t)(NVM_DIRTY_SETTINGS | NVM_DIRTY_ZONES));
    rgb_preview_zone_g(g_rgb_edit_zone);
}
