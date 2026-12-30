/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Keep-Awake Engine: Smooth 1..1000px USB Mouse Jiggler + Scaled Square Demo
 * + Auto Num Lock Double-Tap + Full Onboard Fn Tuning & LED Previews
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include "keepawake.h"
#include "sh68f903a.h"
#include "keymap.h"
#include "rgb.h"
#include "usb.h"
#include "nvm.h"
#include "typer.h"

__xdata keepawake_cfg_t g_ka_cfg;
__xdata uint16_t g_ka_mouse_cd_sec;
__xdata uint16_t g_ka_numlock_cd_sec;
volatile uint8_t g_ka_anim_bits;
volatile uint8_t g_ka_trigger_req;

static __xdata uint16_t s_ms_counter;
static __xdata uint8_t  s_boot_demo_done;
static __xdata uint16_t s_boot_wait_ms;

/* Scaled closed-loop square mouse demo (side = max(40, mouse_step_px), up to 1000x1000 px) */
static __xdata uint8_t  s_demo_active;
static __xdata uint8_t  s_demo_leg;
static __xdata uint16_t s_demo_side;
static __xdata uint16_t s_demo_rem;
static __xdata uint8_t  s_demo_max_chunk;
static __xdata uint8_t  s_demo_ms;

/* Smooth multi-step periodic mouse pulse (+mouse_step_px -> hold 120ms -> -mouse_step_px) */
static __xdata uint8_t  s_mpulse_active;
static __xdata uint8_t  s_mpulse_phase; /* 0=+move, 1=hold, 2=-move, 3=tail */
static __xdata uint16_t s_mpulse_rem;
static __xdata uint8_t  s_mpulse_ms;

/* Periodic Num Lock double-tap + 600 ms triple LED flash state */
static __xdata uint8_t  s_npulse_active;
static __xdata uint16_t s_npulse_ms;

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
    if (!g_usb_configured) {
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
    g_ka_cfg.flags                = KA_FLAG_BOOT_DEMO; /* Startup demo ON by default */
    g_ka_cfg.mouse_interval_sec   = 30u;
    g_ka_cfg.mouse_step_px        = 2u;
    g_ka_cfg.mouse_led_zone       = 23u;
    g_ka_cfg.mouse_led_r          = 255u;
    g_ka_cfg.mouse_led_g          = 0u;
    g_ka_cfg.mouse_led_b          = 180u; /* Vivid Magenta pulse on mouse move */

    g_ka_cfg.numlock_interval_sec = 30u;
    g_ka_cfg.numlock_led_zone     = 0u;
    g_ka_cfg.numlock_led_r        = 255u;
    g_ka_cfg.numlock_led_g        = 170u;
    g_ka_cfg.numlock_led_b        = 0u;   /* Vivid Amber flash on Num Lock tap */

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

    if (g_ka_cfg.flags & KA_FLAG_MOUSE_EN) {
        g_status_flags |= STATUS_FLAG_MOUSE_KA;
    } else {
        g_status_flags &= (uint8_t)~STATUS_FLAG_MOUSE_KA;
    }
    if (g_ka_cfg.flags & KA_FLAG_NUMLOCK_EN) {
        g_status_flags |= STATUS_FLAG_NUMLOCK_KA;
    } else {
        g_status_flags &= (uint8_t)~STATUS_FLAG_NUMLOCK_KA;
    }
    rgb_mark_dirty();
}

void keepawake_load_from_flash(void)
{
    const __code uint8_t *p = (const __code uint8_t *)(FLASH_RGB_ADDR + 0x80u);
    if (p[0] == 0x5Au && p[1] == 0xA5u) {
        g_ka_cfg.flags                = p[2];
        g_ka_cfg.mouse_interval_sec   = (uint16_t)p[3] | ((uint16_t)p[4] << 8);
        g_ka_cfg.mouse_step_px        = (uint16_t)p[5] | ((p[16] <= 0x04u) ? ((uint16_t)p[16] << 8) : 0u);
        g_ka_cfg.mouse_led_zone       = p[6];
        g_ka_cfg.mouse_led_r          = p[7];
        g_ka_cfg.mouse_led_g          = p[8];
        g_ka_cfg.mouse_led_b          = p[9];
        g_ka_cfg.numlock_interval_sec = (uint16_t)p[10] | ((uint16_t)p[11] << 8);
        g_ka_cfg.numlock_led_zone     = p[12];
        g_ka_cfg.numlock_led_r        = p[13];
        g_ka_cfg.numlock_led_g        = p[14];
        g_ka_cfg.numlock_led_b        = p[15];
        keepawake_on_cfg_updated();
    } else {
        keepawake_reset_defaults();
    }
}

void keepawake_write_to_flash_sector(void)
{
    uint16_t base = (uint16_t)(FLASH_RGB_ADDR + 0x80u);
    ssp_write_byte(base + 0u,  0x5Au);
    ssp_write_byte(base + 1u,  0xA5u);
    ssp_write_byte(base + 2u,  g_ka_cfg.flags);
    ssp_write_byte(base + 3u,  (uint8_t)(g_ka_cfg.mouse_interval_sec & 0xFFu));
    ssp_write_byte(base + 4u,  (uint8_t)(g_ka_cfg.mouse_interval_sec >> 8));
    ssp_write_byte(base + 5u,  (uint8_t)(g_ka_cfg.mouse_step_px & 0xFFu));
    ssp_write_byte(base + 6u,  g_ka_cfg.mouse_led_zone);
    ssp_write_byte(base + 7u,  g_ka_cfg.mouse_led_r);
    ssp_write_byte(base + 8u,  g_ka_cfg.mouse_led_g);
    ssp_write_byte(base + 9u,  g_ka_cfg.mouse_led_b);
    ssp_write_byte(base + 10u, (uint8_t)(g_ka_cfg.numlock_interval_sec & 0xFFu));
    ssp_write_byte(base + 11u, (uint8_t)(g_ka_cfg.numlock_interval_sec >> 8));
    ssp_write_byte(base + 12u, g_ka_cfg.numlock_led_zone);
    ssp_write_byte(base + 13u, g_ka_cfg.numlock_led_r);
    ssp_write_byte(base + 14u, g_ka_cfg.numlock_led_g);
    ssp_write_byte(base + 15u, g_ka_cfg.numlock_led_b);
    ssp_write_byte(base + 16u, (uint8_t)(g_ka_cfg.mouse_step_px >> 8));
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
    keepawake_load_from_flash();
}

void keepawake_start_demo(void)
{
    uint16_t side = (g_ka_cfg.mouse_step_px > 40u) ? g_ka_cfg.mouse_step_px : 40u;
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
    s_demo_ms        = 16u; /* Fire first step immediately on next 1ms tick */
    s_demo_active    = 1u;
    rgb_mark_dirty();
}

void keepawake_start_mouse_pulse(void)
{
    s_mpulse_active = 1u;
    s_mpulse_phase  = 0u;
    s_mpulse_rem    = g_ka_cfg.mouse_step_px;
    s_mpulse_ms     = 12u; /* Fire first +dx step on next tick */
    rgb_mark_dirty();
}

void keepawake_start_numlock_pulse(void)
{
    s_npulse_active = 1u;
    s_npulse_ms     = 0u;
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
    if (g_ka_cfg.flags & KA_FLAG_BOOT_DEMO) {
        rgb_preview_zone(g_ka_cfg.mouse_led_zone, 0u, 255u, 60u);
    } else {
        rgb_preview_zone(g_ka_cfg.mouse_led_zone, 255u, 30u, 0u);
    }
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
            if (tbl[i] > cur) {
                return tbl[i];
            }
        }
        return tbl[n - 1u];
    } else {
        for (i = n; i > 0u; i--) {
            if (tbl[i - 1u] < cur) {
                return tbl[i - 1u];
            }
        }
        return tbl[0];
    }
}

void keepawake_step_mouse_range(int8_t dir)
{
    g_ka_cfg.mouse_step_px = step_preset_u16(g_ka_cfg.mouse_step_px, k_range_presets, 7u, dir);
    keepawake_on_cfg_updated();
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    rgb_preview_zone(g_ka_cfg.mouse_led_zone,
                     g_ka_cfg.mouse_led_r, g_ka_cfg.mouse_led_g, g_ka_cfg.mouse_led_b);
    keepawake_start_mouse_pulse();
}

void keepawake_step_mouse_interval(int8_t dir)
{
    g_ka_cfg.mouse_interval_sec = step_preset_u16(g_ka_cfg.mouse_interval_sec, k_interval_presets, 6u, dir);
    keepawake_on_cfg_updated();
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    rgb_preview_zone(g_ka_cfg.mouse_led_zone,
                     g_ka_cfg.mouse_led_r, g_ka_cfg.mouse_led_g, g_ka_cfg.mouse_led_b);
}

void keepawake_step_mouse_zone(int8_t dir)
{
    if (dir > 0) {
        g_ka_cfg.mouse_led_zone = (uint8_t)((g_ka_cfg.mouse_led_zone + 1u) % CHIMERA_RGB_ZONES);
    } else {
        g_ka_cfg.mouse_led_zone = (g_ka_cfg.mouse_led_zone == 0u)
                                  ? (uint8_t)(CHIMERA_RGB_ZONES - 1u)
                                  : (uint8_t)(g_ka_cfg.mouse_led_zone - 1u);
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    rgb_preview_zone(g_ka_cfg.mouse_led_zone,
                     g_ka_cfg.mouse_led_r, g_ka_cfg.mouse_led_g, g_ka_cfg.mouse_led_b);
}

void keepawake_cycle_mouse_color(void)
{
    s_mcol_idx = (uint8_t)((s_mcol_idx + 1u) % RGB_PRESET_COLORS);
    rgb_get_preset_color(s_mcol_idx,
                         &g_ka_cfg.mouse_led_r,
                         &g_ka_cfg.mouse_led_g,
                         &g_ka_cfg.mouse_led_b);
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    rgb_preview_zone(g_ka_cfg.mouse_led_zone,
                     g_ka_cfg.mouse_led_r, g_ka_cfg.mouse_led_g, g_ka_cfg.mouse_led_b);
}

void keepawake_step_numlock_interval(int8_t dir)
{
    g_ka_cfg.numlock_interval_sec = step_preset_u16(g_ka_cfg.numlock_interval_sec, k_interval_presets, 6u, dir);
    keepawake_on_cfg_updated();
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    rgb_preview_zone(g_ka_cfg.numlock_led_zone,
                     g_ka_cfg.numlock_led_r, g_ka_cfg.numlock_led_g, g_ka_cfg.numlock_led_b);
}

void keepawake_step_numlock_zone(int8_t dir)
{
    if (dir > 0) {
        g_ka_cfg.numlock_led_zone = (uint8_t)((g_ka_cfg.numlock_led_zone + 1u) % CHIMERA_RGB_ZONES);
    } else {
        g_ka_cfg.numlock_led_zone = (g_ka_cfg.numlock_led_zone == 0u)
                                    ? (uint8_t)(CHIMERA_RGB_ZONES - 1u)
                                    : (uint8_t)(g_ka_cfg.numlock_led_zone - 1u);
    }
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    rgb_preview_zone(g_ka_cfg.numlock_led_zone,
                     g_ka_cfg.numlock_led_r, g_ka_cfg.numlock_led_g, g_ka_cfg.numlock_led_b);
}

void keepawake_cycle_numlock_color(void)
{
    s_ncol_idx = (uint8_t)((s_ncol_idx + 1u) % RGB_PRESET_COLORS);
    rgb_get_preset_color(s_ncol_idx,
                         &g_ka_cfg.numlock_led_r,
                         &g_ka_cfg.numlock_led_g,
                         &g_ka_cfg.numlock_led_b);
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    rgb_preview_zone(g_ka_cfg.numlock_led_zone,
                     g_ka_cfg.numlock_led_r, g_ka_cfg.numlock_led_g, g_ka_cfg.numlock_led_b);
}

void keepawake_tick_1ms(void)
{
    /* Service async trigger requests from USB HID */
    if (g_ka_trigger_req) {
        uint8_t req = g_ka_trigger_req;
        g_ka_trigger_req = 0u;
        if (req == KA_TRIGGER_DEMO) {
            keepawake_start_demo();
        } else if (req == KA_TRIGGER_MOUSE_PULSE) {
            keepawake_start_mouse_pulse();
        } else if (req == KA_TRIGGER_NUMLOCK_PULSE) {
            keepawake_start_numlock_pulse();
        } else if (req == KA_TRIGGER_TYPE_CONFIG) {
            typer_start_config();
        } else if (req == KA_TRIGGER_TYPE_GUIDE) {
            typer_start_guide();
        }
    }

    /* 1. Automatic Startup Mouse Move Demo ~750 ms after USB host configures the keyboard */
    if (!s_boot_demo_done && g_usb_configured) {
        s_boot_wait_ms++;
        if (s_boot_wait_ms >= 750u) {
            s_boot_demo_done = 1u;
            if (g_ka_cfg.flags & KA_FLAG_BOOT_DEMO) {
                keepawake_start_demo();
            }
        }
    }

    /* 2. Step scaled closed-loop square mouse demo (Right -> Down -> Left -> Up, exact 0,0 return) */
    if (s_demo_active) {
        s_demo_ms++;
        if (s_demo_ms >= 16u) {
            uint8_t chunk = (s_demo_rem > s_demo_max_chunk) ? s_demo_max_chunk : (uint8_t)s_demo_rem;
            int8_t dx = 0, dy = 0;
            s_demo_ms = 0u;

            if (s_demo_leg == 0u) {
                dx = (int8_t)chunk;
            } else if (s_demo_leg == 1u) {
                dy = (int8_t)chunk;
            } else if (s_demo_leg == 2u) {
                dx = (int8_t)(-(int8_t)chunk);
            } else {
                dy = (int8_t)(-(int8_t)chunk);
            }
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

    /* 3. Step smooth multi-step periodic mouse pulse (+step_px -> hold 120ms -> -step_px) */
    if (s_mpulse_active) {
        s_mpulse_ms++;
        if (s_mpulse_phase == 0u) {
            if (s_mpulse_ms >= 12u) {
                uint8_t chunk = (s_mpulse_rem > 50u) ? 50u : (uint8_t)s_mpulse_rem;
                s_mpulse_ms = 0u;
                send_mouse_delta((int8_t)chunk, 0);
                s_mpulse_rem -= chunk;
                if (s_mpulse_rem == 0u) {
                    s_mpulse_phase = 1u;
                    rgb_mark_dirty();
                }
            }
        } else if (s_mpulse_phase == 1u) {
            if (s_mpulse_ms >= 120u) {
                s_mpulse_ms    = 12u;
                s_mpulse_rem   = g_ka_cfg.mouse_step_px;
                s_mpulse_phase = 2u;
                rgb_mark_dirty();
            }
        } else if (s_mpulse_phase == 2u) {
            if (s_mpulse_ms >= 12u) {
                uint8_t chunk = (s_mpulse_rem > 50u) ? 50u : (uint8_t)s_mpulse_rem;
                s_mpulse_ms = 0u;
                send_mouse_delta((int8_t)(-(int8_t)chunk), 0);
                s_mpulse_rem -= chunk;
                if (s_mpulse_rem == 0u) {
                    s_mpulse_phase = 3u;
                    rgb_mark_dirty();
                }
            }
        } else {
            if (s_mpulse_ms >= 120u) {
                s_mpulse_active = 0u;
                rgb_mark_dirty();
            }
        }
    }

    /* 4. Step periodic Num Lock double-tap + 600 ms triple LED flash */
    if (s_npulse_active) {
        s_npulse_ms++;
        if ((s_npulse_ms % 100u) == 0u) {
            rgb_mark_dirty();
        }
        if (s_npulse_ms >= 600u) {
            s_npulse_active = 0u;
            rgb_mark_dirty();
        }
    }

    /* 5. 1-second periodic countdown timers */
    g_ka_anim_bits = (uint8_t)((s_demo_active ? 1u : 0u) |
                               (s_mpulse_active ? 2u : 0u) |
                               (s_npulse_active ? 4u : 0u));
    s_ms_counter++;
    if (s_ms_counter >= 1000u) {
        s_ms_counter = 0u;

        if ((g_ka_cfg.flags & KA_FLAG_MOUSE_EN) && g_usb_configured) {
            if (g_ka_mouse_cd_sec > 1u) {
                g_ka_mouse_cd_sec--;
            } else {
                g_ka_mouse_cd_sec = g_ka_cfg.mouse_interval_sec;
                if (!s_demo_active && !s_mpulse_active) {
                    keepawake_start_mouse_pulse();
                }
            }
        }

        if ((g_ka_cfg.flags & KA_FLAG_NUMLOCK_EN) && g_usb_configured && !typer_is_active()) {
            if (g_ka_numlock_cd_sec > 1u) {
                g_ka_numlock_cd_sec--;
            } else {
                g_ka_numlock_cd_sec = g_ka_cfg.numlock_interval_sec;
                keepawake_start_numlock_pulse();
            }
        }
    }
}

/* Injects KC_NUM_LOCK (0x53) press twice: 1..60 ms and 140..200 ms */
uint8_t keepawake_inject_numlock_pressed(void)
{
    if (!s_npulse_active) {
        return 0u;
    }
    if ((s_npulse_ms >= 1u && s_npulse_ms <= 60u) ||
        (s_npulse_ms >= 140u && s_npulse_ms <= 200u)) {
        return 1u;
    }
    return 0u;
}

/* Blinks physical Num Lock indicator LED (P0.2) 3 times during Num Lock keep-awake pulse */
uint8_t keepawake_numlock_led_override(uint8_t *led_on_out)
{
    if (!s_npulse_active) {
        return 0u;
    }
    *led_on_out = (((uint8_t)(s_npulse_ms / 100u) & 1u) == 0u) ? 1u : 0u;
    return 1u;
}

/* Overlays LED light change on mouse_led_zone & flash on numlock_led_zone */
void keepawake_apply_rgb_overlay(void)
{
    uint8_t mz = g_ka_cfg.mouse_led_zone;
    uint8_t nz = g_ka_cfg.numlock_led_zone;

    if (s_demo_active && mz < CHIMERA_RGB_ZONES) {
        /* Change LED color visibly on each leg of the square dance */
        if (s_demo_leg == 0u) {
            g_zone_r[mz] = g_ka_cfg.mouse_led_r;
            g_zone_g[mz] = g_ka_cfg.mouse_led_g;
            g_zone_b[mz] = g_ka_cfg.mouse_led_b;
        } else if (s_demo_leg == 1u) {
            g_zone_r[mz] = 0u;
            g_zone_g[mz] = 255u;
            g_zone_b[mz] = 220u;
        } else if (s_demo_leg == 2u) {
            g_zone_r[mz] = 255u;
            g_zone_g[mz] = 220u;
            g_zone_b[mz] = 0u;
        } else {
            g_zone_r[mz] = 255u;
            g_zone_g[mz] = 255u;
            g_zone_b[mz] = 255u;
        }
    } else if (s_mpulse_active && mz < CHIMERA_RGB_ZONES) {
        /* Two-tone color shift on every auto mouse move */
        if (s_mpulse_phase == 0u || s_mpulse_phase == 3u) {
            g_zone_r[mz] = g_ka_cfg.mouse_led_r;
            g_zone_g[mz] = g_ka_cfg.mouse_led_g;
            g_zone_b[mz] = g_ka_cfg.mouse_led_b;
        } else {
            g_zone_r[mz] = (uint8_t)(255u - g_ka_cfg.mouse_led_r);
            g_zone_g[mz] = 255u;
            g_zone_b[mz] = (uint8_t)(255u - g_ka_cfg.mouse_led_b);
        }
    } else if ((g_ka_cfg.flags & KA_FLAG_MOUSE_EN) && mz < CHIMERA_RGB_ZONES) {
        g_zone_r[mz] = (uint8_t)(g_ka_cfg.mouse_led_r >> 2);
        g_zone_g[mz] = (uint8_t)(g_ka_cfg.mouse_led_g >> 2);
        g_zone_b[mz] = (uint8_t)(g_ka_cfg.mouse_led_b >> 2);
    }

    if (s_npulse_active && nz < CHIMERA_RGB_ZONES) {
        uint8_t on = (((uint8_t)(s_npulse_ms / 100u) & 1u) == 0u) ? 1u : 0u;
        g_zone_r[nz] = on ? g_ka_cfg.numlock_led_r : 0u;
        g_zone_g[nz] = on ? g_ka_cfg.numlock_led_g : 0u;
        g_zone_b[nz] = on ? g_ka_cfg.numlock_led_b : 0u;
    } else if ((g_ka_cfg.flags & KA_FLAG_NUMLOCK_EN) && nz < CHIMERA_RGB_ZONES) {
        g_zone_r[nz] = (uint8_t)(g_ka_cfg.numlock_led_r >> 2);
        g_zone_g[nz] = (uint8_t)(g_ka_cfg.numlock_led_g >> 2);
        g_zone_b[nz] = (uint8_t)(g_ka_cfg.numlock_led_b >> 2);
    }
}

uint8_t keepawake_active_state_bits(void)
{
    uint8_t b = 0u;
    if (s_demo_active)   { b |= 0x01u; }
    if (s_mpulse_active) { b |= 0x02u; }
    if (s_npulse_active) { b |= 0x04u; }
    return b;
}
