/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * 24-Zone WS2812B RGB Engine for iBUYPOWER Chimera KM7 (SH68F903A, P5.2)
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include "rgb.h"
#include "sh68f903a.h"
#include "keymap.h"
#include "keepawake.h"
#include "nvm.h"

__xdata rgb_config_t g_rgb_cfg;
__xdata uint8_t g_rgb_edit_zone;
__xdata uint8_t g_zone_r[CHIMERA_RGB_ZONES];
__xdata uint8_t g_zone_g[CHIMERA_RGB_ZONES];
__xdata uint8_t g_zone_b[CHIMERA_RGB_ZONES];
__xdata uint8_t g_custom_r[CHIMERA_RGB_ZONES];
__xdata uint8_t g_custom_g[CHIMERA_RGB_ZONES];
__xdata uint8_t g_custom_b[CHIMERA_RGB_ZONES];

static __xdata uint8_t s_anim_phase;
static __xdata uint8_t s_dirty;
static __xdata uint8_t s_edit_color_idx;

/* Single-zone spotlight preview state (20ms frames) */
static __xdata uint8_t s_prev_frames;
static __xdata uint8_t s_prev_zone;
static __xdata uint8_t s_prev_r;
static __xdata uint8_t s_prev_g;
static __xdata uint8_t s_prev_b;

/* Full-keyboard banner blink state (Save = Green x2, Reload = Cyan x2) */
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

void rgb_get_preset_color(uint8_t idx, uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint8_t k = (uint8_t)(idx % RGB_PRESET_COLORS);
    *r = k_preset_rgb[k][0];
    *g = k_preset_rgb[k][1];
    *b = k_preset_rgb[k][2];
}

/* Fast 8-bit colour wheel (0..255 -> R, G, B) */
static void color_wheel(uint8_t pos, uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint8_t p;
    if (pos < 85u) {
        p = (uint8_t)(pos * 3u);
        *r = (uint8_t)(255u - p);
        *g = p;
        *b = 0u;
    } else if (pos < 170u) {
        pos = (uint8_t)(pos - 85u);
        p = (uint8_t)(pos * 3u);
        *r = 0u;
        *g = (uint8_t)(255u - p);
        *b = p;
    } else {
        pos = (uint8_t)(pos - 170u);
        p = (uint8_t)(pos * 3u);
        *r = p;
        *g = 0u;
        *b = (uint8_t)(255u - p);
    }
}

static uint8_t scale_u8(uint8_t val, uint8_t level_0_to_4)
{
    if (level_0_to_4 == 0u) {
        return 0u;
    }
    if (level_0_to_4 >= 4u) {
        return val;
    }
    if (level_0_to_4 == 3u) {
        return (uint8_t)((val >> 1) + (val >> 2)); /* 75% */
    }
    if (level_0_to_4 == 2u) {
        return (uint8_t)(val >> 1);                /* 50% */
    }
    return (uint8_t)(val >> 2);                    /* 25% */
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
    /* >60 us latch low */
    for (i = 0u; i < 200u; i++) {
        __asm
            nop
        __endasm;
    }
    wdt_kick();
    s_dirty = 0u;
}

void rgb_preview_zone(uint8_t zone, uint8_t r, uint8_t g, uint8_t b)
{
    if (zone >= CHIMERA_RGB_ZONES) {
        return;
    }
    s_prev_zone   = zone;
    s_prev_r      = r;
    s_prev_g      = g;
    s_prev_b      = b;
    s_prev_frames = 25u; /* 500 ms spotlight preview */
    s_dirty       = 1u;
}

void rgb_flash_banner(uint8_t r, uint8_t g, uint8_t b, uint8_t blinks)
{
    s_ban_r      = r;
    s_ban_g      = g;
    s_ban_b      = b;
    s_ban_frames = 0u;
    s_ban_total  = (uint8_t)(blinks * 10u); /* 5 frames (100ms) ON, 5 frames (100ms) OFF per blink */
    s_dirty      = 1u;
}

static void rgb_apply_feedback_overlays(void)
{
    uint8_t i;

    if (s_ban_frames < s_ban_total) {
        uint8_t phase = (uint8_t)(s_ban_frames % 10u);
        uint8_t on = (phase < 5u) ? 1u : 0u;
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            g_zone_r[i] = on ? s_ban_r : 0u;
            g_zone_g[i] = on ? s_ban_g : 0u;
            g_zone_b[i] = on ? s_ban_b : 0u;
        }
        return;
    }

    if (s_prev_frames > 0u && s_prev_zone < CHIMERA_RGB_ZONES) {
        /* Dim background to 12% so the selected physical LED zone stands out clearly */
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

static void rgb_compute_frame(void)
{
    uint8_t i, r, g, b, br, tri;

    if (g_rgb_cfg.muted || g_rgb_cfg.mode == RGB_MODE_OFF || g_rgb_cfg.brightness == 0u) {
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            g_zone_r[i] = 0u;
            g_zone_g[i] = 0u;
            g_zone_b[i] = 0u;
        }
        keepawake_apply_rgb_overlay();
        rgb_apply_feedback_overlays();
        return;
    }

    br = g_rgb_cfg.brightness;

    switch (g_rgb_cfg.mode) {
    case RGB_MODE_WAVE:
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            color_wheel((uint8_t)(s_anim_phase + (uint8_t)(i * 10u)), &r, &g, &b);
            g_zone_r[i] = scale_u8(r, br);
            g_zone_g[i] = scale_u8(g, br);
            g_zone_b[i] = scale_u8(b, br);
        }
        break;

    case RGB_MODE_STATIC:
        r = scale_u8(g_rgb_cfg.static_r, br);
        g = scale_u8(g_rgb_cfg.static_g, br);
        b = scale_u8(g_rgb_cfg.static_b, br);
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            g_zone_r[i] = r;
            g_zone_g[i] = g;
            g_zone_b[i] = b;
        }
        break;

    case RGB_MODE_BREATHE:
        tri = (s_anim_phase & 0x80u) ? (uint8_t)(255u - ((s_anim_phase & 0x7Fu) << 1))
                                     : (uint8_t)((s_anim_phase & 0x7Fu) << 1);
        r = (uint8_t)(((uint16_t)scale_u8(g_rgb_cfg.static_r, br) * tri) >> 8);
        g = (uint8_t)(((uint16_t)scale_u8(g_rgb_cfg.static_g, br) * tri) >> 8);
        b = (uint8_t)(((uint16_t)scale_u8(g_rgb_cfg.static_b, br) * tri) >> 8);
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            g_zone_r[i] = r;
            g_zone_g[i] = g;
            g_zone_b[i] = b;
        }
        break;

    case RGB_MODE_SPECTRUM:
        color_wheel(s_anim_phase, &r, &g, &b);
        r = scale_u8(r, br);
        g = scale_u8(g, br);
        b = scale_u8(b, br);
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            g_zone_r[i] = r;
            g_zone_g[i] = g;
            g_zone_b[i] = b;
        }
        break;

    case RGB_MODE_CUSTOM:
    default:
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            g_zone_r[i] = scale_u8(g_custom_r[i], br);
            g_zone_g[i] = scale_u8(g_custom_g[i], br);
            g_zone_b[i] = scale_u8(g_custom_b[i], br);
        }
        break;
    }

    keepawake_apply_rgb_overlay();
    rgb_apply_feedback_overlays();
}

void rgb_reset_defaults(void)
{
    uint8_t i, r, g, b;
    g_rgb_cfg.magic      = 0xAAu;
    g_rgb_cfg.mode       = RGB_MODE_WAVE;
    g_rgb_cfg.brightness = 4u;
    g_rgb_cfg.speed      = 2u;
    g_rgb_cfg.color_idx  = 4u; /* Cyan */
    g_rgb_cfg.static_r   = k_preset_rgb[4][0];
    g_rgb_cfg.static_g   = k_preset_rgb[4][1];
    g_rgb_cfg.static_b   = k_preset_rgb[4][2];
    g_rgb_cfg.muted      = 0u;
    g_rgb_edit_zone      = 0u;

    for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
        color_wheel((uint8_t)(i * 10u), &r, &g, &b);
        g_custom_r[i] = r;
        g_custom_g[i] = g;
        g_custom_b[i] = b;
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
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            g_custom_r[i] = flash_p[32u + i * 3u];
            g_custom_g[i] = flash_p[33u + i * 3u];
            g_custom_b[i] = flash_p[34u + i * 3u];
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

    rgb_load_custom_zones_from_flash();
    rgb_compute_frame();
    rgb_flush_now();
}

void rgb_tick_20ms(void)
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
        rgb_flush_now();
    }
}

void rgb_mark_dirty(void)
{
    s_dirty = 1u;
}

void rgb_save_custom_zones_to_flash(void)
{
    const __code uint8_t *flash_p = (const __code uint8_t *)FLASH_RGB_ADDR;
    uint8_t i;
    uint8_t diff = 0u;

    if (flash_p[0] != 0xAAu || flash_p[16] != 0xA5u || flash_p[17] != 0x5Au) {
        diff = 1u;
    } else {
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            if (flash_p[32u + i * 3u] != g_custom_r[i] ||
                flash_p[33u + i * 3u] != g_custom_g[i] ||
                flash_p[34u + i * 3u] != g_custom_b[i]) {
                diff = 1u;
                break;
            }
        }
    }

    if (!diff) {
        return;
    }

    ssp_erase_sector(FLASH_RGB_SECTOR);
    ssp_write_byte(FLASH_RGB_ADDR + 0u, 0xAAu);
    ssp_write_byte(FLASH_RGB_ADDR + 1u, g_rgb_cfg.mode);
    ssp_write_byte(FLASH_RGB_ADDR + 2u, g_rgb_cfg.brightness);
    ssp_write_byte(FLASH_RGB_ADDR + 3u, g_rgb_cfg.speed);
    ssp_write_byte(FLASH_RGB_ADDR + 4u, g_rgb_cfg.color_idx);
    ssp_write_byte(FLASH_RGB_ADDR + 5u, g_rgb_cfg.static_r);
    ssp_write_byte(FLASH_RGB_ADDR + 6u, g_rgb_cfg.static_g);
    ssp_write_byte(FLASH_RGB_ADDR + 7u, g_rgb_cfg.static_b);
    ssp_write_byte(FLASH_RGB_ADDR + 8u, g_rgb_cfg.muted);
    ssp_write_byte(FLASH_RGB_ADDR + 16u, 0xA5u);
    ssp_write_byte(FLASH_RGB_ADDR + 17u, 0x5Au);

    for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
        uint16_t base = (uint16_t)(FLASH_RGB_ADDR + 32u + (uint16_t)i * 3u);
        ssp_write_byte(base + 0u, g_custom_r[i]);
        ssp_write_byte(base + 1u, g_custom_g[i]);
        ssp_write_byte(base + 2u, g_custom_b[i]);
    }
    keepawake_write_to_flash_sector();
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
    g_rgb_cfg.static_r  = k_preset_rgb[idx][0];
    g_rgb_cfg.static_g  = k_preset_rgb[idx][1];
    g_rgb_cfg.static_b  = k_preset_rgb[idx][2];
    if (g_rgb_cfg.mode != RGB_MODE_STATIC && g_rgb_cfg.mode != RGB_MODE_BREATHE) {
        g_rgb_cfg.mode = RGB_MODE_STATIC;
    }
    g_rgb_cfg.muted = 0u;
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    s_dirty = 1u;
}

void rgb_brightness_up(void)
{
    g_rgb_cfg.muted = 0u;
    if (g_rgb_cfg.brightness < RGB_MAX_BRIGHTNESS) {
        g_rgb_cfg.brightness++;
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    s_dirty = 1u;
}

void rgb_brightness_down(void)
{
    if (g_rgb_cfg.brightness > 0u) {
        g_rgb_cfg.brightness--;
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    s_dirty = 1u;
}

void rgb_speed_up(void)
{
    if (g_rgb_cfg.speed < RGB_MAX_SPEED) {
        g_rgb_cfg.speed++;
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
}

void rgb_speed_down(void)
{
    if (g_rgb_cfg.speed > 0u) {
        g_rgb_cfg.speed--;
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
}

void rgb_toggle_mute(void)
{
    g_rgb_cfg.muted = g_rgb_cfg.muted ? 0u : 1u;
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
    uint8_t r, g, b;
    s_edit_color_idx = (uint8_t)((s_edit_color_idx + 1u) % (uint8_t)(RGB_PRESET_COLORS + 1u));
    if (s_edit_color_idx == RGB_PRESET_COLORS) {
        r = 0u; g = 0u; b = 0u; /* Allow turning an individual custom zone OFF */
    } else {
        rgb_get_preset_color(s_edit_color_idx, &r, &g, &b);
    }
    g_rgb_cfg.mode  = RGB_MODE_CUSTOM;
    g_rgb_cfg.muted = 0u;
    g_custom_r[g_rgb_edit_zone] = r;
    g_custom_g[g_rgb_edit_zone] = g;
    g_custom_b[g_rgb_edit_zone] = b;
    nvm_mark_dirty((uint8_t)(NVM_DIRTY_SETTINGS | NVM_DIRTY_ZONES));
    rgb_preview_zone(g_rgb_edit_zone, r, g, b);
}
