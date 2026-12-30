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
volatile __data uint8_t g_rgb_dirty;

__xdata rgb_config_t g_rgb_cfg;
__xdata uint8_t g_rgb_edit_zone;
__xdata uint8_t g_zone_r[CHIMERA_RGB_ZONES];
__xdata uint8_t g_zone_g[CHIMERA_RGB_ZONES];
__xdata uint8_t g_zone_b[CHIMERA_RGB_ZONES];
__xdata uint8_t g_custom_r[CHIMERA_RGB_ZONES];
__xdata uint8_t g_custom_g[CHIMERA_RGB_ZONES];
__xdata uint8_t g_custom_b[CHIMERA_RGB_ZONES];
__xdata uint8_t g_slot_to_zone[CHIMERA_KEYMAP_SLOTS];

static __xdata uint8_t s_anim_phase;
static __data  uint8_t s_need_flush;
static __xdata uint8_t s_edit_color_idx;

/* Single-zone / full-board non-destructive spotlight preview state (0xFF = persistent host hold) */
__xdata uint8_t g_spot_frames;
__xdata uint8_t g_spot_zone;
__xdata uint8_t g_spot_r;
__xdata uint8_t g_spot_g;
__xdata uint8_t g_spot_b;

/* Full-keyboard banner blink state (Save=Green, WrongPwd=Red, Unlock=Green) */
static __xdata uint8_t s_ban_frames;
static __xdata uint8_t s_ban_total;
static __xdata uint8_t s_ban_r;
static __xdata uint8_t s_ban_g;
static __xdata uint8_t s_ban_b;

/* v2.5 Per-key reactive typing state (Ripple 4-wave ring + 24-zone Thermal Heatmap) */
static __xdata uint8_t s_heat[CHIMERA_RGB_ZONES];
static __xdata uint8_t s_rip_zone[4];
static __xdata uint8_t s_rip_rad[4];
static __xdata uint8_t s_rip_life[4];
static __xdata uint8_t s_rip_idx;
static __xdata uint8_t s_rip_sub;

static __data  uint8_t ws_byte;

/*
 * Factory hardware-calibrated 2-row clockwise serpentine PCB mapping (126 slots -> Z00..Z23):
 *   Z00..Z09: Bottom half running Right -> Left (Numpad 5/2 -> Arrows -> Space -> LCtrl/LShift)
 *   Z10..Z12: Left edge climbing Bottom-Left -> Top-Left (CapsLock -> Tab/Q -> Esc/`/1)
 *   Z13..Z21: Top half running Left -> Right (F1..F12 & digits/QWERTY -> PrtSc..PgDn -> NumLk..KP-)
 *   Z22..Z23: Right edge descending Top-Right -> Bottom-Right (KP+/KP6 -> KP3/KP./KPEnt)
 */
static const __code uint8_t k_slot_to_zone[CHIMERA_KEYMAP_SLOTS] = {
     8u, 12u,  0u,  4u,  5u,  0u,  7u, 13u, 12u,  1u,  1u,  6u, 14u, 13u,
    15u,  3u,  8u,  2u,  9u, 15u, 15u, 13u,  3u,  4u,  9u, 16u, 17u,  4u,
     5u,  4u,  6u, 16u,  4u,  9u,  5u,  5u,  8u, 14u, 16u,  6u,  9u,  8u,
    11u, 12u, 16u, 15u, 19u, 15u,  8u, 17u, 16u, 14u, 17u, 15u, 13u, 17u,
    17u, 10u, 17u, 16u, 13u, 18u, 18u, 19u, 19u, 19u, 13u,  5u, 18u, 19u,
    19u, 19u, 11u, 15u, 17u, 18u, 18u, 16u,  6u, 19u, 20u, 20u, 20u,  1u,
     7u, 14u, 20u, 20u,  0u,  0u, 14u, 14u, 21u, 21u, 22u, 23u, 14u, 13u,
    21u, 22u, 23u, 23u,  8u, 13u,  4u,  4u,  1u, 23u,  4u, 14u,  2u,  3u,
     2u, 20u, 10u,  5u,  5u,  4u,  1u,  5u,  6u,  4u, 19u, 23u, 23u,  4u
};

static void add_heat(uint8_t z, uint8_t d)
{
    if (z < CHIMERA_RGB_ZONES) {
        uint8_t v = s_heat[z];
        s_heat[z] = ((uint8_t)(255u - v) < d) ? 255u : (uint8_t)(v + d);
    }
}

void rgb_notify_keypress(uint8_t slot)
{
    uint8_t z, k;
    if (slot >= CHIMERA_KEYMAP_SLOTS) {
        return;
    }
    z = g_slot_to_zone[slot];
    add_heat(z, 140u);
    add_heat((z == 0u) ? 23u : (uint8_t)(z - 1u), 56u);
    add_heat((z >= 23u) ? 0u : (uint8_t)(z + 1u), 56u);

    k = (uint8_t)((s_rip_idx + 1u) & 3u);
    s_rip_idx     = k;
    s_rip_zone[k] = z;
    s_rip_rad[k]  = 0u;
    s_rip_life[k] = 255u;
    if (g_rgb_cfg.mode >= RGB_MODE_RIPPLE) {
        g_rgb_dirty = 1u;
    }
}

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
    g_rgb_dirty  = 0u;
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
    g_spot_zone   = zone;
    g_spot_r      = g_rgb_r;
    g_spot_g      = g_rgb_g;
    g_spot_b      = g_rgb_b;
    g_spot_frames = 25u;
    g_rgb_dirty   = 1u;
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
    g_rgb_dirty  = 1u;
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
    if (g_spot_frames > 0u) {
        if (g_spot_frames == 0xFFu) {
            clear_all_zones();
        } else {
            for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
                g_zone_r[i] >>= 3;
                g_zone_g[i] >>= 3;
                g_zone_b[i] >>= 3;
            }
        }
        g_rgb_r = g_spot_r;
        g_rgb_g = g_spot_g;
        g_rgb_b = g_spot_b;
        if (g_spot_zone == 0xFFu) {
            fill_zones_from_globals();
        } else {
            rgb_set_zone_from_globals(g_spot_zone);
        }
    }
}

static void scale_rgb_globals(uint8_t br)
{
    if (br < 4u) {
        g_rgb_r = scale_u8(g_rgb_r, br);
        g_rgb_g = scale_u8(g_rgb_g, br);
        g_rgb_b = scale_u8(g_rgb_b, br);
    }
}

static void stamp_sym_zones(uint8_t rz, uint8_t d)
{
    uint8_t zp = (uint8_t)(rz + d);
    rgb_set_zone_from_globals((rz >= d) ? (uint8_t)(rz - d) : (uint8_t)(rz + CHIMERA_RGB_ZONES - d));
    rgb_set_zone_from_globals((zp >= CHIMERA_RGB_ZONES) ? (uint8_t)(zp - CHIMERA_RGB_ZONES) : zp);
}

static void rgb_compute_frame(void)
{
    uint8_t i, br, mode, tri;

    mode = g_rgb_cfg.mode;
    br   = g_rgb_cfg.brightness;
    if (g_rgb_cfg.muted || mode == RGB_MODE_OFF || br == 0u) {
        clear_all_zones();
        goto overlays;
    }

    if (mode == RGB_MODE_STATIC || mode == RGB_MODE_BREATHE || mode == RGB_MODE_SPECTRUM) {
        if (mode == RGB_MODE_SPECTRUM) {
            color_wheel_load(s_anim_phase);
            scale_rgb_globals(br);
        } else {
            g_rgb_r = g_rgb_cfg.static_r;
            g_rgb_g = g_rgb_cfg.static_g;
            g_rgb_b = g_rgb_cfg.static_b;
            scale_rgb_globals(br);
            if (mode == RGB_MODE_BREATHE) {
                tri = (s_anim_phase & 0x80u) ? (uint8_t)(255u - ((s_anim_phase & 0x7Fu) << 1))
                                             : (uint8_t)((s_anim_phase & 0x7Fu) << 1);
                g_rgb_r = mul8_hi(g_rgb_r, tri);
                g_rgb_g = mul8_hi(g_rgb_g, tri);
                g_rgb_b = mul8_hi(g_rgb_b, tri);
            }
        }
        fill_zones_from_globals();
    } else if (mode == RGB_MODE_RIPPLE) {
        uint8_t sr, sg, sb;
        g_rgb_r = g_rgb_cfg.static_r;
        g_rgb_g = g_rgb_cfg.static_g;
        g_rgb_b = g_rgb_cfg.static_b;
        scale_rgb_globals(br);
        sr = g_rgb_r; sg = g_rgb_g; sb = g_rgb_b;
        g_rgb_r >>= 4; g_rgb_g >>= 4; g_rgb_b >>= 4;
        fill_zones_from_globals();
        for (i = 0u; i < 4u; i++) {
            uint8_t life = s_rip_life[i];
            if (life != 0u) {
                uint8_t rz  = s_rip_zone[i];
                uint8_t rad = s_rip_rad[i];
                g_rgb_r = mul8_hi(sr, life);
                g_rgb_g = mul8_hi(sg, life);
                g_rgb_b = mul8_hi(sb, life);
                stamp_sym_zones(rz, rad);
                if (rad > 0u) {
                    g_rgb_r >>= 1; g_rgb_g >>= 1; g_rgb_b >>= 1;
                    stamp_sym_zones(rz, (uint8_t)(rad - 1u));
                }
            }
        }
    } else {
        /* WAVE, HEATMAP, and CUSTOM share a single per-zone scaling & store loop */
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            if (mode == RGB_MODE_WAVE) {
                color_wheel_load((uint8_t)(s_anim_phase + (uint8_t)(i * 10u)));
            } else if (mode == RGB_MODE_HEATMAP) {
                uint8_t h = s_heat[i];
                if (h == 0u) {
                    g_rgb_r = 0u; g_rgb_g = 4u; g_rgb_b = 20u;
                } else {
                    color_wheel_load((uint8_t)(170u - mul8_hi(h, 170u)));
                }
            } else {
                g_rgb_r = g_custom_r[i];
                g_rgb_g = g_custom_g[i];
                g_rgb_b = g_custom_b[i];
            }
            scale_rgb_globals(br);
            rgb_set_zone_from_globals(i);
        }
    }

overlays:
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
        s_heat[i]     = 0u;
    }
    for (i = 0u; i < 4u; i++) {
        s_rip_life[i] = 0u;
    }
    {
        __xdata uint8_t *dst = g_slot_to_zone;
        const __code uint8_t *src = k_slot_to_zone;
        for (i = 0u; i < CHIMERA_KEYMAP_SLOTS; i++) {
            *dst++ = *src++;
        }
    }
    g_spot_frames        = 0u;
    g_rgb_dirty = 1u;
}

void rgb_load_custom_zones_from_flash(void)
{
    const __code uint8_t *flash_p = (const __code uint8_t *)FLASH_RGB_ADDR;
    const __code uint8_t *fp;
    uint8_t i;

    rgb_reset_defaults();
    if (flash_p[0] == 0xAAu && flash_p[16] == 0xA5u && flash_p[17] == 0x5Au) {
        fp = flash_p + 32;
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            g_custom_r[i] = *fp++;
            g_custom_g[i] = *fp++;
            g_custom_b[i] = *fp++;
        }
    }
    if (flash_p[0xA0] == 0x5Au && flash_p[0xA1] == 0x4Du) {
        __xdata uint8_t *dst = g_slot_to_zone;
        fp = flash_p + 0xA2;
        for (i = 0u; i < CHIMERA_KEYMAP_SLOTS; i++, dst++) {
            uint8_t v = *fp++;
            if (v < CHIMERA_RGB_ZONES) {
                *dst = v;
            }
        }
    }
}

void rgb_init(void)
{
    PIN_WS2812       = 0;
    s_anim_phase     = 0u;
    g_spot_frames    = 0u;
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
    uint8_t i;

    if (s_ban_frames < s_ban_total) {
        s_ban_frames++;
        g_rgb_dirty = 1u;
    }
    if (g_spot_frames > 0u && g_spot_frames != 0xFFu) {
        g_spot_frames--;
        g_rgb_dirty = 1u;
    }
    if (g_rgb_cfg.mode == RGB_MODE_WAVE ||
        g_rgb_cfg.mode == RGB_MODE_BREATHE ||
        g_rgb_cfg.mode == RGB_MODE_SPECTRUM) {
        s_anim_phase = (uint8_t)(s_anim_phase + step);
        g_rgb_dirty = 1u;
    } else if (g_rgb_cfg.mode == RGB_MODE_RIPPLE) {
        uint8_t adv = 1u;
        uint8_t dec = (uint8_t)(10u + g_rgb_cfg.speed * 4u);
        s_rip_sub++;
        if (g_rgb_cfg.speed < 3u && (s_rip_sub & 1u) != 0u) {
            adv = 0u;
        }
        for (i = 0u; i < 4u; i++) {
            if (s_rip_life[i] != 0u) {
                if (adv) {
                    s_rip_rad[i]++;
                }
                s_rip_life[i] = (s_rip_life[i] > dec) ? (uint8_t)(s_rip_life[i] - dec) : 0u;
                g_rgb_dirty = 1u;
            }
        }
    } else if (g_rgb_cfg.mode == RGB_MODE_HEATMAP) {
        uint8_t cool = (uint8_t)(2u + g_rgb_cfg.speed * 2u);
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            if (s_heat[i] != 0u) {
                s_heat[i] = (s_heat[i] > cool) ? (uint8_t)(s_heat[i] - cool) : 0u;
                g_rgb_dirty = 1u;
            }
        }
    }
    if (g_rgb_dirty) {
        g_rgb_dirty  = 0u;
        rgb_compute_frame();
        s_need_flush = 1u;
    }
}

void rgb_refresh_now(void)
{
    rgb_compute_frame();
    rgb_flush_now();
}

/* Atomically persists 24-zone Custom RGB (0x6C00), Password Vault (0x6C80) & Slot->Zone Map (0x6CA0) in Sector 0x36 */
void rgb_save_custom_zones_to_flash(void)
{
    const __code uint8_t *flash_p = (const __code uint8_t *)FLASH_RGB_ADDR;
    const __code uint8_t *fp = flash_p + 32;
    uint16_t addr;
    uint8_t i;
    uint8_t diff = security_is_pwd_flash_diff();

    if (!diff) {
        if (flash_p[0] != 0xAAu || flash_p[16] != 0xA5u || flash_p[17] != 0x5Au ||
            flash_p[0xA0] != 0x5Au || flash_p[0xA1] != 0x4Du) {
            diff = 1u;
        } else {
            for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
                if (*fp++ != g_custom_r[i] || *fp++ != g_custom_g[i] || *fp++ != g_custom_b[i]) {
                    diff = 1u;
                    break;
                }
            }
            if (!diff) {
                const __xdata uint8_t *sp = g_slot_to_zone;
                fp = flash_p + 0xA2;
                for (i = 0u; i < CHIMERA_KEYMAP_SLOTS; i++) {
                    if (*fp++ != *sp++) {
                        diff = 1u;
                        break;
                    }
                }
            }
        }
    }
    if (!diff) {
        return;
    }

    ssp_erase_sector(FLASH_RGB_SECTOR);
    ssp_write_byte(FLASH_RGB_ADDR + 0u, 0xAAu);
    ssp_write_xdata_nz(FLASH_RGB_ADDR + 1u, &g_rgb_cfg.mode, 8u);
    ssp_write_byte(FLASH_RGB_ADDR + 16u, 0xA5u);
    ssp_write_byte(FLASH_RGB_ADDR + 17u, 0x5Au);

    addr = FLASH_RGB_ADDR + 32u;
    for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
        ssp_write_byte(addr++, g_custom_r[i]);
        ssp_write_byte(addr++, g_custom_g[i]);
        ssp_write_byte(addr++, g_custom_b[i]);
    }
    security_write_pwd_to_sector36();
    ssp_write_byte(FLASH_RGB_ADDR + 0xA0u, 0x5Au);
    ssp_write_byte(FLASH_RGB_ADDR + 0xA1u, 0x4Du);
    ssp_write_xdata_nz(FLASH_RGB_ADDR + 0xA2u, g_slot_to_zone, CHIMERA_KEYMAP_SLOTS);
}

static void rgb_cfg_changed(void)
{
    if (g_spot_frames == 0xFFu) {
        g_spot_frames = 0u;
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    g_rgb_dirty = 1u;
}

void rgb_set_mode(uint8_t mode)
{
    if (mode != RGB_MODE_OFF) {
        g_rgb_cfg.muted = 0u;
    }
    g_rgb_cfg.mode = mode;
    rgb_cfg_changed();
}

static void rgb_step_u8_max4(__xdata uint8_t *p, int8_t dir)
{
    if (dir > 0) {
        if (*p < 4u) { (*p)++; }
    } else if (*p > 0u) {
        (*p)--;
    }
}

void rgb_cycle_mode(void)
{
    uint8_t m = (uint8_t)(g_rgb_cfg.mode + 1u);
    if (m >= RGB_MODE_COUNT || m == RGB_MODE_OFF) {
        m = RGB_MODE_WAVE;
    }
    rgb_set_mode(m);
}

void rgb_cycle_color(void)
{
    uint8_t idx = (uint8_t)(g_rgb_cfg.color_idx + 1u);
    if (idx >= RGB_PRESET_COLORS) {
        idx = 0u;
    }
    g_rgb_cfg.color_idx = idx;
    rgb_load_preset(idx);
    g_rgb_cfg.static_r  = g_rgb_r;
    g_rgb_cfg.static_g  = g_rgb_g;
    g_rgb_cfg.static_b  = g_rgb_b;
    if (g_rgb_cfg.mode != RGB_MODE_STATIC && g_rgb_cfg.mode != RGB_MODE_BREATHE) {
        g_rgb_cfg.mode = RGB_MODE_STATIC;
    }
    g_rgb_cfg.muted = 0u;
    rgb_cfg_changed();
}

void rgb_step_brightness(int8_t dir)
{
    if (dir > 0) {
        g_rgb_cfg.muted = 0u;
    }
    rgb_step_u8_max4(&g_rgb_cfg.brightness, dir);
    rgb_cfg_changed();
}

void rgb_step_speed(int8_t dir)
{
    rgb_step_u8_max4(&g_rgb_cfg.speed, dir);
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
}

void rgb_toggle_mute(void)
{
    g_rgb_cfg.muted ^= 1u;
    rgb_cfg_changed();
}

void rgb_edit_zone_step(int8_t dir)
{
    uint8_t z = g_rgb_edit_zone;
    if (dir > 0) {
        z++;
        if (z >= CHIMERA_RGB_ZONES) {
            z = 0u;
        }
    } else {
        z = (z == 0u) ? (uint8_t)(CHIMERA_RGB_ZONES - 1u) : (uint8_t)(z - 1u);
    }
    g_rgb_edit_zone = z;
    g_rgb_cfg.mode  = RGB_MODE_CUSTOM;
    g_rgb_cfg.muted = 0u;
    g_rgb_r = g_custom_r[z];
    g_rgb_g = g_custom_g[z];
    g_rgb_b = g_custom_b[z];
    rgb_cfg_changed();
    rgb_preview_zone_g(z);
}

void rgb_edit_zone_cycle_color(void)
{
    uint8_t z = g_rgb_edit_zone;
    s_edit_color_idx = (uint8_t)((s_edit_color_idx + 1u) & 7u);
    if (s_edit_color_idx == RGB_PRESET_COLORS) {
        g_rgb_r = 0u; g_rgb_g = 0u; g_rgb_b = 0u;
    } else {
        rgb_load_preset(s_edit_color_idx);
    }
    g_rgb_cfg.mode  = RGB_MODE_CUSTOM;
    g_rgb_cfg.muted = 0u;
    g_custom_r[z]   = g_rgb_r;
    g_custom_g[z]   = g_rgb_g;
    g_custom_b[z]   = g_rgb_b;
    nvm_mark_dirty((uint8_t)(NVM_DIRTY_SETTINGS | NVM_DIRTY_ZONES));
    rgb_preview_zone_g(z);
}
