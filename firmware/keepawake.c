/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Compact Keep-Awake Engine (v2.4)
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include "keepawake.h"
#include "sh68f903a.h"
#include "rgb.h"
#include "usb.h"
#include "nvm.h"
#include "typer.h"
#include "security.h"
#include "macro.h"

__xdata keepawake_cfg_t g_ka_cfg;
__xdata uint16_t g_ka_mouse_cd_sec;
__xdata uint16_t g_ka_numlock_cd_sec;
volatile __xdata uint8_t g_ka_anim_bits;
volatile __xdata uint8_t g_ka_trigger_req;

static __xdata uint16_t s_ms_counter;
static __xdata uint8_t  s_boot_demo_done;
static __xdata uint16_t s_boot_wait_ms;

static __xdata uint8_t  s_demo_active;
static __xdata uint8_t  s_demo_leg;
static __xdata uint16_t s_demo_side;
static __xdata uint16_t s_demo_rem;
static __xdata uint8_t  s_demo_max_chunk;
static __xdata uint8_t  s_demo_ms;

static __xdata uint8_t  s_mpulse_active;
static __xdata uint8_t  s_mpulse_phase;
static __xdata uint16_t s_mpulse_rem;
static __xdata uint8_t  s_mpulse_ms;

static __xdata uint8_t  s_npulse_active;
static __xdata uint8_t  s_npulse_sub;
static __xdata uint8_t  s_npulse_step;

static __xdata uint8_t  s_mcol_idx;
static __xdata uint8_t  s_ncol_idx;
static __xdata uint8_t  s_mouse_rep[REPORT_MOUSE_TOTAL_LEN];

static const __code uint16_t k_range_presets[7] = {
    2u, 10u, 25u, 60u, 120u, 250u, 500u
};

static const __code uint16_t k_interval_presets[6] = {
    5u, 10u, 30u, 60u, 120u, 300u
};

static void send_mouse_delta(int8_t dx, int8_t dy)
{
    if (!g_usb_configured || g_kbd_locked) {
        return;
    }
    s_mouse_rep[0] = REPORT_ID_MOUSE;
    s_mouse_rep[1] = 0u;
    s_mouse_rep[2] = (uint8_t)dx;
    s_mouse_rep[3] = (uint8_t)dy;
    s_mouse_rep[4] = 0u;
    usb_send_ep2_report(s_mouse_rep, REPORT_MOUSE_TOTAL_LEN);
}

void keepawake_reset_defaults(void)
{
    g_ka_cfg.flags                = KA_FLAG_BOOT_DEMO;
    g_ka_cfg.mouse_interval_sec   = 30u;
    g_ka_cfg.mouse_step_px        = 2u;
    g_ka_cfg.mouse_led_zone       = 23u;
    g_ka_cfg.mouse_led_r          = 255u;
    g_ka_cfg.mouse_led_g          = 0u;
    g_ka_cfg.mouse_led_b          = 180u;

    g_ka_cfg.numlock_interval_sec = 30u;
    g_ka_cfg.numlock_led_zone     = 0u;
    g_ka_cfg.numlock_led_r        = 255u;
    g_ka_cfg.numlock_led_g        = 170u;
    g_ka_cfg.numlock_led_b        = 0u;

    keepawake_on_cfg_updated();
}

void keepawake_on_cfg_updated(void)
{
    if (g_ka_cfg.mouse_interval_sec == 0u || g_ka_cfg.mouse_interval_sec > 3600u) {
        g_ka_cfg.mouse_interval_sec = 30u;
    }
    if (g_ka_cfg.mouse_step_px == 0u) {
        g_ka_cfg.mouse_step_px = 2u;
    } else if (g_ka_cfg.mouse_step_px > MOUSE_STEP_MAX_PX) {
        g_ka_cfg.mouse_step_px = MOUSE_STEP_MAX_PX;
    }
    if (g_ka_cfg.mouse_led_zone >= CHIMERA_RGB_ZONES) {
        g_ka_cfg.mouse_led_zone = 23u;
    }
    if (g_ka_cfg.numlock_interval_sec == 0u || g_ka_cfg.numlock_interval_sec > 3600u) {
        g_ka_cfg.numlock_interval_sec = 30u;
    }
    if (g_ka_cfg.numlock_led_zone >= CHIMERA_RGB_ZONES) {
        g_ka_cfg.numlock_led_zone = 0u;
    }

    g_ka_mouse_cd_sec   = g_ka_cfg.mouse_interval_sec;
    g_ka_numlock_cd_sec = g_ka_cfg.numlock_interval_sec;

    g_status_flags &= (uint8_t)~(STATUS_FLAG_MOUSE_KA | STATUS_FLAG_NUMLOCK_KA);
    if (g_ka_cfg.flags & KA_FLAG_MOUSE_EN)   { g_status_flags |= STATUS_FLAG_MOUSE_KA; }
    if (g_ka_cfg.flags & KA_FLAG_NUMLOCK_EN) { g_status_flags |= STATUS_FLAG_NUMLOCK_KA; }
    rgb_mark_dirty();
}

void keepawake_init(void)
{
    s_ms_counter     = 0u;
    s_boot_demo_done = 0u;
    s_boot_wait_ms   = 0u;
    s_demo_active    = 0u;
    s_mpulse_active  = 0u;
    s_npulse_active  = 0u;
    s_mcol_idx       = 5u;
    s_ncol_idx       = 3u;
    g_ka_anim_bits   = 0u;
    g_ka_trigger_req = 0u;
    keepawake_reset_defaults();
}

static void preview_ka_zone(uint8_t is_numlock)
{
    if (is_numlock) {
        rgb_preview_zone(g_ka_cfg.numlock_led_zone,
                         g_ka_cfg.numlock_led_r, g_ka_cfg.numlock_led_g, g_ka_cfg.numlock_led_b);
    } else {
        rgb_preview_zone(g_ka_cfg.mouse_led_zone,
                         g_ka_cfg.mouse_led_r, g_ka_cfg.mouse_led_g, g_ka_cfg.mouse_led_b);
    }
}

void keepawake_start_demo(void)
{
    uint16_t side = (g_ka_cfg.mouse_step_px > 40u) ? g_ka_cfg.mouse_step_px : 40u;
    if (g_kbd_locked) {
        return;
    }
    if (side > MOUSE_STEP_MAX_PX) {
        side = MOUSE_STEP_MAX_PX;
    }
    s_demo_side      = side;
    s_demo_rem       = side;
    s_demo_leg       = 0u;
    s_demo_max_chunk = (side <= 80u) ? (uint8_t)((side + 7u) >> 3) : 50u;
    if (s_demo_max_chunk == 0u) {
        s_demo_max_chunk = 5u;
    }
    s_demo_ms     = 16u;
    s_demo_active = 1u;
    rgb_mark_dirty();
}

void keepawake_start_mouse_pulse(void)
{
    if (g_kbd_locked) {
        return;
    }
    s_mpulse_active = 1u;
    s_mpulse_phase  = 0u;
    s_mpulse_rem    = g_ka_cfg.mouse_step_px;
    s_mpulse_ms     = 12u;
    rgb_mark_dirty();
}

void keepawake_start_numlock_pulse(void)
{
    if (g_kbd_locked) {
        return;
    }
    s_npulse_active = 1u;
    s_npulse_sub    = 0u;
    s_npulse_step   = 0u;
    rgb_mark_dirty();
}

void keepawake_toggle_mouse(void)
{
    g_ka_cfg.flags ^= KA_FLAG_MOUSE_EN;
    keepawake_on_cfg_updated();
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    if (g_ka_cfg.flags & KA_FLAG_MOUSE_EN) {
        keepawake_start_demo();
    } else {
        rgb_preview_zone(g_ka_cfg.mouse_led_zone, 255u, 0u, 0u);
    }
}

void keepawake_toggle_boot_demo(void)
{
    g_ka_cfg.flags ^= KA_FLAG_BOOT_DEMO;
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    rgb_preview_zone(g_ka_cfg.mouse_led_zone,
                     (g_ka_cfg.flags & KA_FLAG_BOOT_DEMO) ? 0u : 255u,
                     (g_ka_cfg.flags & KA_FLAG_BOOT_DEMO) ? 255u : 30u,
                     (g_ka_cfg.flags & KA_FLAG_BOOT_DEMO) ? 60u : 0u);
}

void keepawake_toggle_numlock(void)
{
    g_ka_cfg.flags ^= KA_FLAG_NUMLOCK_EN;
    keepawake_on_cfg_updated();
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    if (g_ka_cfg.flags & KA_FLAG_NUMLOCK_EN) {
        keepawake_start_numlock_pulse();
    } else {
        rgb_preview_zone(g_ka_cfg.numlock_led_zone, 255u, 0u, 0u);
    }
}

static uint16_t step_preset_u16(uint16_t cur, const __code uint16_t *tbl, uint8_t n, int8_t dir)
{
    uint8_t i;
    if (dir > 0) {
        for (i = 0u; i < n; i++) {
            if (tbl[i] > cur) { return tbl[i]; }
        }
        return tbl[n - 1u];
    }
    for (i = n; i > 0u; i--) {
        if (tbl[i - 1u] < cur) { return tbl[i - 1u]; }
    }
    return tbl[0];
}

void keepawake_step_mouse_range(int8_t dir)
{
    g_ka_cfg.mouse_step_px = step_preset_u16(g_ka_cfg.mouse_step_px, k_range_presets, 7u, dir);
    keepawake_on_cfg_updated();
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    preview_ka_zone(0u);
    keepawake_start_mouse_pulse();
}

void keepawake_step_interval(uint8_t is_numlock, int8_t dir)
{
    if (is_numlock) {
        g_ka_cfg.numlock_interval_sec = step_preset_u16(g_ka_cfg.numlock_interval_sec, k_interval_presets, 6u, dir);
    } else {
        g_ka_cfg.mouse_interval_sec = step_preset_u16(g_ka_cfg.mouse_interval_sec, k_interval_presets, 6u, dir);
    }
    keepawake_on_cfg_updated();
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    preview_ka_zone(is_numlock);
}

void keepawake_step_zone(uint8_t is_numlock, int8_t dir)
{
    uint8_t z = is_numlock ? g_ka_cfg.numlock_led_zone : g_ka_cfg.mouse_led_zone;
    if (dir > 0) {
        z = (uint8_t)((z + 1u) % CHIMERA_RGB_ZONES);
    } else {
        z = (z == 0u) ? (uint8_t)(CHIMERA_RGB_ZONES - 1u) : (uint8_t)(z - 1u);
    }
    if (is_numlock) {
        g_ka_cfg.numlock_led_zone = z;
    } else {
        g_ka_cfg.mouse_led_zone = z;
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    preview_ka_zone(is_numlock);
}

void keepawake_cycle_color(uint8_t is_numlock)
{
    if (is_numlock) {
        s_ncol_idx = (uint8_t)((s_ncol_idx + 1u) % RGB_PRESET_COLORS);
        rgb_load_preset(s_ncol_idx);
        g_ka_cfg.numlock_led_r = g_rgb_r;
        g_ka_cfg.numlock_led_g = g_rgb_g;
        g_ka_cfg.numlock_led_b = g_rgb_b;
    } else {
        s_mcol_idx = (uint8_t)((s_mcol_idx + 1u) % RGB_PRESET_COLORS);
        rgb_load_preset(s_mcol_idx);
        g_ka_cfg.mouse_led_r = g_rgb_r;
        g_ka_cfg.mouse_led_g = g_rgb_g;
        g_ka_cfg.mouse_led_b = g_rgb_b;
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    preview_ka_zone(is_numlock);
}

void keepawake_tick_1ms(void)
{
    if (g_kbd_locked) {
        s_demo_active    = 0u;
        s_mpulse_active  = 0u;
        s_npulse_active  = 0u;
        g_ka_trigger_req = 0u;
        g_ka_anim_bits   = 0u;
        return;
    }

    if (g_ka_trigger_req) {
        uint8_t req = g_ka_trigger_req;
        g_ka_trigger_req = 0u;
        if      (req == KA_TRIGGER_DEMO)          { keepawake_start_demo(); }
        else if (req == KA_TRIGGER_MOUSE_PULSE)   { keepawake_start_mouse_pulse(); }
        else if (req == KA_TRIGGER_NUMLOCK_PULSE) { keepawake_start_numlock_pulse(); }
        else if (req == KA_TRIGGER_TYPE_CONFIG)   { typer_start_config(); }
        else if (req == KA_TRIGGER_TYPE_GUIDE)    { typer_start_guide(); }
        else if ((req & 0xF0u) == 0x10u)          { macro_play_slot((uint8_t)(req & 0x0Fu)); }
    }

    if (!s_boot_demo_done && g_usb_configured) {
        s_boot_wait_ms++;
        if (s_boot_wait_ms >= 750u) {
            s_boot_demo_done = 1u;
            if (g_ka_cfg.flags & KA_FLAG_BOOT_DEMO) {
                keepawake_start_demo();
            }
        }
    }

    if (s_demo_active) {
        s_demo_ms++;
        if (s_demo_ms >= 16u) {
            uint8_t chunk = (s_demo_rem > s_demo_max_chunk) ? s_demo_max_chunk : (uint8_t)s_demo_rem;
            int8_t dx = 0, dy = 0;
            s_demo_ms = 0u;
            if      (s_demo_leg == 0u) { dx = (int8_t)chunk; }
            else if (s_demo_leg == 1u) { dy = (int8_t)chunk; }
            else if (s_demo_leg == 2u) { dx = (int8_t)(-(int8_t)chunk); }
            else                       { dy = (int8_t)(-(int8_t)chunk); }
            send_mouse_delta(dx, dy);
            s_demo_rem -= chunk;
            if (s_demo_rem == 0u) {
                s_demo_leg++;
                rgb_mark_dirty();
                if (s_demo_leg >= 4u) {
                    s_demo_active = 0u;
                } else {
                    s_demo_rem = s_demo_side;
                }
            }
        }
    }

    if (s_mpulse_active) {
        s_mpulse_ms++;
        if (s_mpulse_phase == 0u || s_mpulse_phase == 2u) {
            if (s_mpulse_ms >= 12u) {
                uint8_t chunk = (s_mpulse_rem > 50u) ? 50u : (uint8_t)s_mpulse_rem;
                s_mpulse_ms = 0u;
                send_mouse_delta((s_mpulse_phase == 0u) ? (int8_t)chunk : (int8_t)(-(int8_t)chunk), 0);
                s_mpulse_rem -= chunk;
                if (s_mpulse_rem == 0u) {
                    s_mpulse_phase++;
                    rgb_mark_dirty();
                }
            }
        } else if (s_mpulse_ms >= 120u) {
            if (s_mpulse_phase == 1u) {
                s_mpulse_ms    = 12u;
                s_mpulse_rem   = g_ka_cfg.mouse_step_px;
                s_mpulse_phase = 2u;
            } else {
                s_mpulse_active = 0u;
            }
            rgb_mark_dirty();
        }
    }

    if (s_npulse_active) {
        s_npulse_sub++;
        if (s_npulse_sub >= 100u) {
            s_npulse_sub = 0u;
            s_npulse_step++;
            if (s_npulse_step >= 6u) {
                s_npulse_active = 0u;
            }
            rgb_mark_dirty();
        }
    }

    g_ka_anim_bits = (uint8_t)((s_demo_active ? 1u : 0u) |
                               (s_mpulse_active ? 2u : 0u) |
                               (s_npulse_active ? 4u : 0u));

    s_ms_counter++;
    if (s_ms_counter >= 1000u) {
        __bit saved_ea;
        uint16_t next_cd;
        s_ms_counter = 0u;
        if ((g_ka_cfg.flags & KA_FLAG_MOUSE_EN) && g_usb_configured) {
            if (g_ka_mouse_cd_sec > 1u) {
                next_cd = (uint16_t)(g_ka_mouse_cd_sec - 1u);
                saved_ea = EA; EA = 0; g_ka_mouse_cd_sec = next_cd; EA = saved_ea;
            } else {
                next_cd = g_ka_cfg.mouse_interval_sec;
                saved_ea = EA; EA = 0; g_ka_mouse_cd_sec = next_cd; EA = saved_ea;
                if (!s_demo_active && !s_mpulse_active) {
                    keepawake_start_mouse_pulse();
                }
            }
        }
        if ((g_ka_cfg.flags & KA_FLAG_NUMLOCK_EN) && g_usb_configured && !typer_is_active()) {
            if (g_ka_numlock_cd_sec > 1u) {
                next_cd = (uint16_t)(g_ka_numlock_cd_sec - 1u);
                saved_ea = EA; EA = 0; g_ka_numlock_cd_sec = next_cd; EA = saved_ea;
            } else {
                next_cd = g_ka_cfg.numlock_interval_sec;
                saved_ea = EA; EA = 0; g_ka_numlock_cd_sec = next_cd; EA = saved_ea;
                keepawake_start_numlock_pulse();
            }
        }
    }
}

uint8_t keepawake_inject_numlock_pressed(void)
{
    if (!s_npulse_active || g_kbd_locked) {
        return 0u;
    }
    if (s_npulse_step == 0u) {
        return (s_npulse_sub >= 1u && s_npulse_sub <= 60u) ? 1u : 0u;
    }
    if (s_npulse_step == 1u) {
        return (s_npulse_sub >= 40u) ? 1u : 0u;
    }
    return 0u;
}

uint8_t keepawake_numlock_led_state(void)
{
    if (!s_npulse_active) {
        return 0u;
    }
    return ((s_npulse_step & 1u) == 0u) ? 3u : 2u;
}

void keepawake_apply_rgb_overlay(void)
{
    uint8_t mz = g_ka_cfg.mouse_led_zone;
    uint8_t nz = g_ka_cfg.numlock_led_zone;

    if (s_demo_active || s_mpulse_active || (g_ka_cfg.flags & KA_FLAG_MOUSE_EN)) {
        if (s_demo_active) {
            if      (s_demo_leg == 0u) { g_rgb_r = g_ka_cfg.mouse_led_r; g_rgb_g = g_ka_cfg.mouse_led_g; g_rgb_b = g_ka_cfg.mouse_led_b; }
            else if (s_demo_leg == 1u) { g_rgb_r = 0u;   g_rgb_g = 255u; g_rgb_b = 220u; }
            else if (s_demo_leg == 2u) { g_rgb_r = 255u; g_rgb_g = 220u; g_rgb_b = 0u; }
            else                       { g_rgb_r = 255u; g_rgb_g = 255u; g_rgb_b = 255u; }
        } else if (s_mpulse_active) {
            if (s_mpulse_phase == 0u || s_mpulse_phase == 3u) {
                g_rgb_r = g_ka_cfg.mouse_led_r; g_rgb_g = g_ka_cfg.mouse_led_g; g_rgb_b = g_ka_cfg.mouse_led_b;
            } else {
                g_rgb_r = (uint8_t)(255u - g_ka_cfg.mouse_led_r);
                g_rgb_g = 255u;
                g_rgb_b = (uint8_t)(255u - g_ka_cfg.mouse_led_b);
            }
        } else {
            g_rgb_r = (uint8_t)(g_ka_cfg.mouse_led_r >> 2);
            g_rgb_g = (uint8_t)(g_ka_cfg.mouse_led_g >> 2);
            g_rgb_b = (uint8_t)(g_ka_cfg.mouse_led_b >> 2);
        }
        rgb_set_zone_from_globals(mz);
    }

    if (s_npulse_active || (g_ka_cfg.flags & KA_FLAG_NUMLOCK_EN)) {
        if (s_npulse_active) {
            if ((s_npulse_step & 1u) == 0u) {
                g_rgb_r = g_ka_cfg.numlock_led_r; g_rgb_g = g_ka_cfg.numlock_led_g; g_rgb_b = g_ka_cfg.numlock_led_b;
            } else {
                g_rgb_r = 0u; g_rgb_g = 0u; g_rgb_b = 0u;
            }
        } else {
            g_rgb_r = (uint8_t)(g_ka_cfg.numlock_led_r >> 2);
            g_rgb_g = (uint8_t)(g_ka_cfg.numlock_led_g >> 2);
            g_rgb_b = (uint8_t)(g_ka_cfg.numlock_led_b >> 2);
        }
        rgb_set_zone_from_globals(nz);
    }
}
