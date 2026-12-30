/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * 24-Zone WS2812B RGB Engine for iBUYPOWER Chimera KM7 (SH68F903A, P5.2) — v2.4
 *
 * - Zero generic pointers: fast __data scratch registers (g_rgb_r/g/b)
 * - Split-phase prepare + flush so 1,000.0 Hz matrix scan never stalls
 * - Co-manages Sector 0x36 (0x6C00) atomically with Password Vault (0x6C80)
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_RGB_H
#define CHIMERA_KM7_RGB_H

#include <stdint.h>
#include "protocol.h"

typedef struct {
    uint8_t magic;       /* 0xAA when valid */
    uint8_t mode;        /* RGB_MODE_* */
    uint8_t brightness;  /* 0..4 */
    uint8_t speed;       /* 0..4 */
    uint8_t color_idx;   /* 0..6 preset color index */
    uint8_t static_r;
    uint8_t static_g;
    uint8_t static_b;
    uint8_t muted;       /* 1 if toggled off via Fn+Pause */
} rgb_config_t;

extern __data  uint8_t g_rgb_r;
extern __data  uint8_t g_rgb_g;
extern __data  uint8_t g_rgb_b;
extern volatile __data uint8_t g_rgb_dirty;

extern __xdata rgb_config_t g_rgb_cfg;
extern __xdata uint8_t g_rgb_edit_zone;
extern __xdata uint8_t g_zone_r[CHIMERA_RGB_ZONES];
extern __xdata uint8_t g_zone_g[CHIMERA_RGB_ZONES];
extern __xdata uint8_t g_zone_b[CHIMERA_RGB_ZONES];
extern __xdata uint8_t g_custom_r[CHIMERA_RGB_ZONES];
extern __xdata uint8_t g_custom_g[CHIMERA_RGB_ZONES];
extern __xdata uint8_t g_custom_b[CHIMERA_RGB_ZONES];
extern __xdata uint8_t g_slot_to_zone[CHIMERA_KEYMAP_SLOTS];
extern __xdata uint8_t g_spot_frames;
extern __xdata uint8_t g_spot_zone;
extern __xdata uint8_t g_spot_r;
extern __xdata uint8_t g_spot_g;
extern __xdata uint8_t g_spot_b;

void rgb_init(void);
void rgb_reset_defaults(void);
void rgb_prepare_20ms(void);
void rgb_flush_if_dirty(void);
void rgb_refresh_now(void);
void rgb_flush_now(void);
#define rgb_mark_dirty() do { g_rgb_dirty = 1u; } while (0)

void rgb_load_custom_zones_from_flash(void);
void rgb_save_custom_zones_to_flash(void);
void rgb_load_preset(uint8_t idx);
void rgb_set_zone_from_globals(uint8_t z);
void rgb_notify_keypress(uint8_t slot);

/* Visual feedback overlays (1-arg register calls -> zero DSEG _PARM spill!) */
#define RGB_BAN_GREEN   0u
#define RGB_BAN_RED     1u
#define RGB_BAN_AMBER   2u
#define RGB_BAN_CYAN    3u
#define RGB_BAN_PURPLE  4u
#define RGB_BAN(col, blinks) ((uint8_t)(((uint8_t)(blinks) << 4) | (uint8_t)(col)))

void rgb_preview_zone_g(uint8_t zone);
void rgb_banner(uint8_t code);

#define rgb_preview_zone(z, r, g, b) do { \
    g_rgb_r = (r); g_rgb_g = (g); g_rgb_b = (b); \
    rgb_preview_zone_g(z); \
} while (0)

/* Onboard keyboard RGB controls */
void rgb_set_mode(uint8_t mode);
void rgb_cycle_mode(void);
void rgb_cycle_color(void);
void rgb_step_brightness(int8_t dir);
void rgb_step_speed(int8_t dir);
void rgb_toggle_mute(void);
void rgb_edit_zone_step(int8_t dir);
void rgb_edit_zone_cycle_color(void);

#endif /* CHIMERA_KM7_RGB_H */
