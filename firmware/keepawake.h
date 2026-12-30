/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Compact Keep-Awake Engine (v2.4): Smooth 1..1000px USB Mouse Jiggler
 * + Scaled Square Demo + Auto Num Lock Double-Tap + Unified Onboard Fn Tuning
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_KEEPAWAKE_H
#define CHIMERA_KM7_KEEPAWAKE_H

#include <stdint.h>
#include "protocol.h"

typedef struct {
    uint8_t  flags;               /* KA_FLAG_MOUSE_EN | KA_FLAG_NUMLOCK_EN | KA_FLAG_BOOT_DEMO */
    uint16_t mouse_interval_sec;  /* 1..3600 (default 30s) */
    uint16_t mouse_step_px;       /* 1..1000 (default 2px) */
    uint8_t  mouse_led_zone;      /* 0..23   (default 23)  */
    uint8_t  mouse_led_r;
    uint8_t  mouse_led_g;
    uint8_t  mouse_led_b;
    uint16_t numlock_interval_sec;/* 1..3600 (default 30s) */
    uint8_t  numlock_led_zone;    /* 0..23   (default 0)   */
    uint8_t  numlock_led_r;
    uint8_t  numlock_led_g;
    uint8_t  numlock_led_b;
} keepawake_cfg_t;

extern __xdata keepawake_cfg_t g_ka_cfg;
extern __xdata uint16_t g_ka_mouse_cd_sec;
extern __xdata uint16_t g_ka_numlock_cd_sec;
extern volatile __xdata uint8_t g_ka_anim_bits;
extern volatile __xdata uint8_t g_ka_trigger_req;

void keepawake_init(void);
void keepawake_reset_defaults(void);
void keepawake_on_cfg_updated(void);
void keepawake_tick_1ms(void);

/* Compact parameterized onboard Fn actions */
void keepawake_toggle_mouse(void);
void keepawake_toggle_boot_demo(void);
void keepawake_toggle_numlock(void);
void keepawake_start_demo(void);
void keepawake_start_mouse_pulse(void);
void keepawake_start_numlock_pulse(void);

void keepawake_step_mouse_range(int8_t dir);
void keepawake_step_interval(uint8_t is_numlock, int8_t dir);
void keepawake_step_zone(uint8_t is_numlock, int8_t dir);
void keepawake_cycle_color(uint8_t is_numlock);

/* Zero-pointer query hooks */
uint8_t keepawake_inject_numlock_pressed(void);
/* Returns 0=no override, 2=override OFF, 3=override ON */
uint8_t keepawake_numlock_led_state(void);
void    keepawake_apply_rgb_overlay(void);

#endif /* CHIMERA_KM7_KEEPAWAKE_H */
