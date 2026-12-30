/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Open-Source GPLv3 Keyboard Firmware v2.4.1 for iBUYPOWER Chimera KM7 (3402:0301)
 * MCU: Sino Wealth SH68F903A (BYK903) @ 24 MHz (1T 8051, --model-small)
 *
 * v2.4.1 Highlights:
 *   - True-1,000.0 Hz matrix scan (~2,376 cycles / ~99-149 us) with 0-tick eager 5ms debounce
 *   - Persistent Keyboard Password Lock (user-defined Lock Key, 3 flashing LEDs,
 *     Green/Red RGB feedback, locked-USB-ISP firewall, Esc-on-plug-in ISP wipe recovery)
 *   - 10-slot Fn+Key Text Macro recorder & player (up to 96 chars each in flash EEPROM)
 *   - Non-blocking USB EP1/EP2 1000 Hz HID reports & split-phase 50 Hz WS2812B RGB
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include <stdint.h>
#include "sh68f903a.h"
#include "protocol.h"
#include "keymap.h"
#include "rgb.h"
#include "usb.h"
#include "keepawake.h"
#include "nvm.h"
#include "typer.h"
#include "security.h"
#include "macro.h"

/*
 * Custom startup: clears IRAM (0x01..0xFF) and XRAM (0x0000..0x0FFF) using DPTR
 * while kicking the watchdog, and returns 1 so SDCC skips paged MOVX @Ri XINIT
 * (since P2 @ 0x98 is a matrix GPIO port on SH68F903A, not an XDATA page latch).
 */
uint8_t __sdcc_external_startup(void) __naked
{
    __asm
        clr  a
        mov  _RSTSTAT, a
        mov  a, _SP
        dec  a
        dec  a
        jz   00004$
        mov  r0, a
        clr  a
    00001$:
        mov  @r0, a
        djnz r0, 00001$
    00004$:
        mov  a, _SP
        inc  a
        mov  r1, a
        mov  r0, #0xFF
        clr  a
    00005$:
        mov  @r0, a
        dec  r0
        mov  a, r0
        cjne a, ar1, 00006$
        sjmp 00007$
    00006$:
        clr  a
        sjmp 00005$
    00007$:
        mov  dptr, #0x0000
        mov  r6, #0x10
        mov  r7, #0x00
    00002$:
        clr  a
        movx @dptr, a
        inc  dptr
        djnz r7, 00002$
        mov  _RSTSTAT, a
        djnz r6, 00002$

        mov  dpl, #0x01
        ret
    __endasm;
}

/* Jump cleanly into the factory SH68F903A HID ISP bootloader at 0x7B00 */
static void isp_jump(void) __naked
{
    __asm
        clr  _EA
        mov  _IEN0, #0x00
        mov  _IEN1, #0x00
        mov  _T2CON, #0x00
        mov  _RSTSTAT, #0x00
        mov  _B, #0xA5
        mov  a, #0x5A
        ljmp 0x7B00
    __endasm;
}

volatile __data uint8_t g_tick_1ms;

void timer2_isr(void) __interrupt(INT_VEC_TIMER2)
{
    TF2 = 0;
    g_tick_1ms = 1u;
}

static void delay_short(uint16_t loops)
{
    while (loops--) {
        __asm
            nop
        __endasm;
    }
}

static void delay_ms_boot(uint8_t ms)
{
    uint8_t m;
    for (m = 0u; m < ms; m++) {
        wdt_kick();
        delay_short(2000u);
    }
}

static void clock_and_ldo_init(void)
{
    wdt_kick();
    REGCON = REGCON_REGEN;
    delay_short(120u);

    CLKCON = CLKCON_HFON;
    delay_short(120u);

    PLLCON = PLLCON_PLLON;
    delay_short(400u);
    wdt_kick();

    PLLCON = (uint8_t)(PLLCON_PLLON | PLLCON_PLLFS);
    CLKCON = (uint8_t)(CLKCON_HFON | CLKCON_FS);
}

static void gpio_init(void)
{
    PCON  = 0u;
    SCON  = 0u;
    SBRTH = 0u;
    SBRTL = 0u;
    SFINE = 0u;
    SADDR = 0u;
    SADEN = 0u;

    P0CR = 0x1Cu;
    P1CR = 0x00u;
    P2CR = 0x00u;
    P3CR = 0x00u;
    P4CR = 0x90u;
    P5CR = 0x67u;
    P6CR = 0x38u;
    P7CR = 0xE0u;

    P0PCR = 0xFCu;
    P1PCR = 0x3Fu;
    P2PCR = 0x3Fu;
    P3PCR = 0x3Fu;
    P4PCR = 0xFFu;
    P5PCR = 0xFFu;
    P6PCR = 0xFFu;
    P7PCR = 0xFFu;

    P0 = 0x1Cu;
    P1 = 0x3Fu;
    P2 = 0x3Fu;
    P3 = 0x3Fu;
    P4 = 0x00u;
    P5 = 0x1Bu;
    P6 = 0x3Fu;
    P7 = 0x3Fu;

    DRVCON = 0x05u; P1DRV = 0x00u;
    DRVCON = 0x45u; P2DRV = 0x00u;
    DRVCON = 0x85u; P3DRV = 0x00u;
    DRVCON = 0xC5u; P5DRV = 0x00u;
    DRVCON = 0x00u;
}

static void timer2_init(void)
{
    T2CON  = 0x00u;
    T2MOD  = 0x00u;
    RCAP2L = 0x2Fu;
    RCAP2H = 0xF8u;
    TL2    = 0x2Fu;
    TH2    = 0xF8u;
    TF2    = 0;
    ET2    = 1;
    TR2    = 1;
}

/*
 * Compact 21-column GPIO descriptor:
 *   bits 7..6 = port index (0=P1, 1=P2, 2=P3, 3=P6)
 *   bits 5..0 = pin bitmask (0x01..0x20)
 */
static const __code uint8_t k_col_desc[CHIMERA_MATRIX_COLS] = {
    0x00u | 0x10u, /*  0: P1.4 */
    0x00u | 0x20u, /*  1: P1.5 */
    0x40u | 0x01u, /*  2: P2.0 */
    0x40u | 0x02u, /*  3: P2.1 */
    0x40u | 0x04u, /*  4: P2.2 */
    0x40u | 0x08u, /*  5: P2.3 */
    0x40u | 0x10u, /*  6: P2.4 */
    0x40u | 0x20u, /*  7: P2.5 */
    0x80u | 0x01u, /*  8: P3.0 */
    0x80u | 0x02u, /*  9: P3.1 */
    0x80u | 0x04u, /* 10: P3.2 */
    0x80u | 0x08u, /* 11: P3.3 */
    0x80u | 0x10u, /* 12: P3.4 */
    0x80u | 0x20u, /* 13: P3.5 */
    0x00u | 0x08u, /* 14: P1.3 */
    0x00u | 0x04u, /* 15: P1.2 */
    0x00u | 0x02u, /* 16: P1.1 */
    0x00u | 0x01u, /* 17: P1.0 */
    0xC0u | 0x01u, /* 18: P6.0 */
    0xC0u | 0x02u, /* 19: P6.1 */
    0xC0u | 0x04u  /* 20: P6.2 */
};

/* Sample one column in ~3.5 us (<80 us for all 21 columns!) with dual-read EMI filter */
static uint8_t sample_col_fast(uint8_t col)
{
    uint8_t desc  = k_col_desc[col];
    uint8_t mask  = (uint8_t)(desc & 0x3Fu);
    uint8_t nmask = (uint8_t)~mask;
    uint8_t port  = (uint8_t)(desc >> 6);
    uint8_t d, r1, r2;

    if (port == 0u) {
        P1CR |= mask; P1 &= nmask;
    } else if (port == 1u) {
        P2CR |= mask; P2 &= nmask;
    } else if (port == 2u) {
        P3CR |= mask; P3 &= nmask;
    } else {
        P6CR |= mask; P6 &= nmask;
    }

    /* ~1.0 us RC settle @ 24 MHz 1T (plenty for <20 pF * 10k PCB trace settling) */
    d = 4u;
    while (--d) {}

    r1 = (uint8_t)(((uint8_t)~P7 & 0x0Fu) | ((uint8_t)((uint8_t)~P5 << 1) & 0x30u));
    __asm
        nop
        nop
        nop
        nop
    __endasm;
    r2 = (uint8_t)(((uint8_t)~P7 & 0x0Fu) | ((uint8_t)((uint8_t)~P5 << 1) & 0x30u));

    if (port == 0u) {
        P1 |= mask; P1CR &= nmask;
    } else if (port == 1u) {
        P2 |= mask; P2CR &= nmask;
    } else if (port == 2u) {
        P3 |= mask; P3CR &= nmask;
    } else {
        P6 |= mask; P6CR &= nmask;
    }

    __asm
        nop
        nop
        nop
        nop
    __endasm;
    return (uint8_t)(r1 & r2);
}

/*
 * Cold-boot hardware recovery failsafe (runs BEFORE nvm_init()):
 * Holding Escape (Col 1 = P1.5, Row 2 = P7.2) while plugging in USB jumps straight
 * into the SH68F903A ISP bootloader (0603:1020) so flashing wipes any forgotten password!
 */
void check_boot_escape_hatch(void)
{
    uint8_t i;
    uint8_t held = 1u;

    P1CR |= 0x20u;
    P1   &= (uint8_t)~0x20u;
    delay_short(40u);

    for (i = 0u; i < 60u; i++) {
        wdt_kick();
        if (PIN_ROW2) {
            held = 0u;
            break;
        }
        delay_ms_boot(1u);
    }

    P1   |= 0x20u;
    P1CR &= (uint8_t)~0x20u;
    if (held) {
        isp_jump();
    }
}

/* True-1000 Hz 0-Tick Eager Per-Key Debounce State (1-cycle internal __idata RAM!) */
#define EAGER_DEBOUNCE_MS 5u
#define NKRO_REPORT_LEN   22u

__idata uint8_t g_col_stable[CHIMERA_MATRIX_COLS];
static __xdata uint8_t s_col_db_mask[CHIMERA_MATRIX_COLS];
static __xdata uint8_t s_col_rise[CHIMERA_MATRIX_COLS];
static __data  uint8_t s_active_db_count;
static __data  uint8_t s_matrix_dirty;
static __data  uint8_t s_has_rise;
static __data  uint8_t s_prev_numlock_inj;

static __xdata uint8_t s_col_suppress[CHIMERA_MATRIX_COLS];
static __xdata uint8_t s_col_fn_active[CHIMERA_MATRIX_COLS];
static __xdata uint8_t s_key_db_cnt[CHIMERA_KEYMAP_SLOTS];

static __xdata uint8_t  s_boot_rep[8];
static __xdata uint8_t  s_prev_boot_rep[8];
static __xdata uint8_t  s_nkro_rep[NKRO_REPORT_LEN];
static __xdata uint8_t  s_prev_nkro_rep[NKRO_REPORT_LEN];
static __xdata uint8_t  s_cons_rep[3];
static __xdata uint16_t s_prev_consumer;

static void suppress_currently_held_keys(void)
{
    uint8_t c;
    for (c = 0u; c < CHIMERA_MATRIX_COLS; c++) {
        s_col_suppress[c]  = g_col_stable[c];
        s_col_fn_active[c] = 0u;
        s_col_rise[c]      = 0u;
    }
    s_matrix_dirty = 1u;
}

/*
 * True-1000.0 Hz Matrix Scan + Symmetrical 0-Tick Eager Per-Key Debounce (~2,376 cycles @ 24 MHz 1T)
 */
void scan_matrix_1ms(void)
{
    uint8_t c, r;

    if (s_has_rise) {
        for (c = 0u; c < CHIMERA_MATRIX_COLS; c++) {
            s_col_rise[c] = 0u;
        }
        s_has_rise = 0u;
    }

    for (c = 0u; c < CHIMERA_MATRIX_COLS; c++) {
        uint8_t raw  = sample_col_fast(c);
        uint8_t dbm  = 0u;
        uint8_t diff;

        /* 1. Advance active bounce-lockout timers ONLY when at least one switch is debouncing */
        if (s_active_db_count != 0u) {
            dbm = s_col_db_mask[c];
            if (dbm != 0u) {
                uint8_t base = (uint8_t)(c * 6u);
                for (r = 0u; r < CHIMERA_MATRIX_ROWS; r++) {
                    uint8_t bit = (uint8_t)(1u << r);
                    if (dbm & bit) {
                        uint8_t slot = (uint8_t)(base + r);
                        if (--s_key_db_cnt[slot] == 0u) {
                            dbm &= (uint8_t)~bit;
                            s_active_db_count--;
                        }
                    }
                }
                s_col_db_mask[c] = dbm;
            }
        }

        /* 2. Eagerly accept any edge on switches whose lockout timer is 0 (0-ms latency!) */
        diff = (uint8_t)((raw ^ g_col_stable[c]) & (uint8_t)~dbm);
        if (diff != 0u) {
            uint8_t rise = (uint8_t)(diff & raw);
            uint8_t st   = (uint8_t)(g_col_stable[c] ^ diff);
            uint8_t base = (uint8_t)(c * 6u);

            if (rise != 0u) {
                s_col_rise[c] = rise;
                s_has_rise    = 1u;
            }
            g_col_stable[c]     = st;
            s_col_suppress[c]  &= st; /* Auto-clear suppression bit on key release */
            s_col_fn_active[c] &= st; /* Auto-clear Fn-layer latch bit on key release */
            s_col_db_mask[c]    = (uint8_t)(dbm | diff);
            s_matrix_dirty     = 1u;

            for (r = 0u; r < CHIMERA_MATRIX_ROWS; r++) {
                if (diff & (uint8_t)(1u << r)) {
                    s_key_db_cnt[(uint8_t)(base + r)] = EAGER_DEBOUNCE_MS;
                    s_active_db_count++;
                }
            }
        }
    }
}

static uint8_t apply_wasd_swap(uint8_t kc)
{
    static const __code uint8_t k_wasd[4][2] = {
        { 0x1Au, 0x52u }, { 0x04u, 0x50u }, { 0x16u, 0x51u }, { 0x07u, 0x4Fu }
    };
    uint8_t i;
    for (i = 0u; i < 4u; i++) {
        if (kc == k_wasd[i][0]) { return k_wasd[i][1]; }
        if (kc == k_wasd[i][1]) { return k_wasd[i][0]; }
    }
    return kc;
}

static uint8_t matrix_any_key_down(void)
{
    uint8_t c;
    for (c = 0u; c < CHIMERA_MATRIX_COLS; c++) {
        if (g_col_stable[c] != 0u) {
            return 1u;
        }
    }
    return 0u;
}

static void zero_x(__xdata uint8_t *p, uint8_t n)
{
    while (n--) {
        *p++ = 0u;
    }
}

static uint8_t xbuf_diff_and_sync(__xdata uint8_t *prev, const __xdata uint8_t *cur, uint8_t n, uint8_t do_copy)
{
    uint8_t i;
    for (i = 0u; i < n; i++) {
        if (do_copy) {
            prev[i] = cur[i];
        } else if (prev[i] != cur[i]) {
            return 1u;
        }
    }
    return 0u;
}

static void matrix_clear_prev_reports(void)
{
    zero_x(s_prev_boot_rep, 8u);
    zero_x(s_prev_nkro_rep, NKRO_REPORT_LEN);
    s_prev_consumer = 0u;
    s_matrix_dirty  = 1u;
}

static uint8_t current_held_modifiers(void)
{
    uint8_t c, r, mods = 0u;
    for (c = 0u; c < CHIMERA_MATRIX_COLS; c++) {
        uint8_t bits = g_col_stable[c];
        if (bits == 0u) {
            continue;
        }
        for (r = 0u; r < CHIMERA_MATRIX_ROWS; r++) {
            if (bits & (uint8_t)(1u << r)) {
                mods |= g_keymap[(uint8_t)(c * 6u + r)][1];
            }
        }
    }
    return mods;
}

/* Tier-1 Protected Core Admin Fn Chords (never shadowed by macros or custom Fn layer) */
static uint8_t handle_core_admin_fn(uint8_t kc)
{
    switch (kc) {
    case 0x4Cu: security_lock_now();         suppress_currently_held_keys(); return 1u;
    case 0x2Eu: security_start_pwd_record(); suppress_currently_held_keys(); return 1u;
    case 0x2Du: security_start_key_pick();   suppress_currently_held_keys(); return 1u;
    case 0x2Bu: macro_toggle_record();       suppress_currently_held_keys(); return 1u;
    case 0x16u: g_usb_flash_op = 1u; return 1u; /* Fn + S: Save EEPROM */
    case 0x15u: g_usb_flash_op = 4u; return 1u; /* Fn + R: Reload EEPROM */
    case 0x29u: g_usb_flash_op = 2u; return 1u; /* Fn + Esc: RAM Defaults */
    default:    return 0u;
    }
}

/* Compact 2-byte { hid_kc, action_id } table for Tier-4 Built-In Secondary Fn Shortcuts */
static const __code uint8_t k_fn_act_tbl[][2] = {
    { 0x25u,  1u }, /* Fn + 8: Macro Speed Faster (toward 1ms) */
    { 0x26u,  2u }, /* Fn + 9: Macro Speed Slower (toward 20ms KVM) */
    { 0x27u,  3u }, /* Fn + 0: RGB Off */
    { 0x1Au,  4u }, /* Fn + W: WASD Swap */
    { 0x13u,  5u }, /* Fn + P: Type Config */
    { 0x46u,  5u }, /* Fn + PrtSc: Type Config */
    { 0x0Bu,  6u }, /* Fn + H: Type Quick Guide */
    { 0x0Au,  6u }, /* Fn + G: Type Quick Guide */
    { 0x47u,  7u }, /* Fn + ScrLk: RGB Cycle Mode */
    { 0x49u,  8u }, /* Fn + Ins: RGB Cycle Color */
    { 0x4Bu,  9u }, /* Fn + PgUp: Bri+ */
    { 0x4Eu, 10u }, /* Fn + PgDn: Bri- */
    { 0x48u, 11u }, /* Fn + Pause: RGB Mute */
    { 0x50u, 12u }, /* Fn + Left: Spd- */
    { 0x4Fu, 13u }, /* Fn + Right: Spd+ */
    { 0x1Du, 14u }, /* Fn + Z: Edit Zone- */
    { 0x1Bu, 15u }, /* Fn + X: Edit Zone+ */
    { 0x06u, 16u }, /* Fn + C: Edit Zone Color */
    { 0x10u, 17u }, /* Fn + M: Mouse KA Toggle */
    { 0x05u, 18u }, /* Fn + B: Boot Demo Toggle */
    { 0x07u, 19u }, /* Fn + D: Start Square Demo */
    { 0x52u, 20u }, /* Fn + Up: Mouse Range+ */
    { 0x51u, 21u }, /* Fn + Down: Mouse Range- */
    { 0x2Fu, 22u }, /* Fn + [: Mouse Interval- */
    { 0x30u, 23u }, /* Fn + ]: Mouse Interval+ */
    { 0x36u, 24u }, /* Fn + ,: Mouse Zone- */
    { 0x37u, 25u }, /* Fn + .: Mouse Zone+ */
    { 0x38u, 26u }, /* Fn + /: Mouse Color */
    { 0x11u, 27u }, /* Fn + N: NumLock KA Toggle */
    { 0x17u, 28u }, /* Fn + T: NumLock Test Pulse */
    { 0x33u, 29u }, /* Fn + ;: NumLock Interval- */
    { 0x34u, 30u }, /* Fn + ': NumLock Interval+ */
    { 0x0Eu, 31u }, /* Fn + K: NumLock Zone- */
    { 0x0Fu, 32u }, /* Fn + L: NumLock Zone+ */
    { 0x12u, 33u }, /* Fn + O: NumLock Color */
};

static uint8_t handle_fn_shortcut(uint8_t kc)
{
    uint8_t i, act = 0u;
    if (kc >= 0x1Eu && kc <= 0x24u) { /* Fn + 1..7: Wave..Custom, Ripple, Heatmap */
        rgb_set_mode((uint8_t)(kc - 0x1Du));
        return 1u;
    }
    for (i = 0u; i < (uint8_t)(sizeof(k_fn_act_tbl) / 2u); i++) {
        if (k_fn_act_tbl[i][0] == kc) {
            act = k_fn_act_tbl[i][1];
            break;
        }
    }
    if (act == 0u) {
        return 0u;
    }
    switch (act) {
    case  1u: typer_step_speed(-1); break;
    case  2u: typer_step_speed(1);  break;
    case  3u: rgb_set_mode(RGB_MODE_OFF); break;
    case  4u: g_status_flags ^= STATUS_FLAG_WASD_SWAP; nvm_mark_dirty(NVM_DIRTY_SETTINGS); break;
    case  5u: typer_start_config(); suppress_currently_held_keys(); break;
    case  6u: typer_start_guide();  suppress_currently_held_keys(); break;
    case  7u: rgb_cycle_mode();        break;
    case  8u: rgb_cycle_color();       break;
    case  9u: rgb_step_brightness(1);  break;
    case 10u: rgb_step_brightness(-1); break;
    case 11u: rgb_toggle_mute();       break;
    case 12u: rgb_step_speed(-1);      break;
    case 13u: rgb_step_speed(1);       break;
    case 14u: rgb_edit_zone_step(-1);  break;
    case 15u: rgb_edit_zone_step(1);   break;
    case 16u: rgb_edit_zone_cycle_color(); break;
    case 17u: keepawake_toggle_mouse();     break;
    case 18u: keepawake_toggle_boot_demo(); break;
    case 19u: keepawake_start_demo();       break;
    case 20u: keepawake_step_mouse_range(1);  break;
    case 21u: keepawake_step_mouse_range(-1); break;
    case 22u: keepawake_step_interval(0u, -1); break;
    case 23u: keepawake_step_interval(0u, 1);  break;
    case 24u: keepawake_step_zone(0u, -1);     break;
    case 25u: keepawake_step_zone(0u, 1);      break;
    case 26u: keepawake_cycle_color(0u);       break;
    case 27u: keepawake_toggle_numlock();      break;
    case 28u: keepawake_start_numlock_pulse(); break;
    case 29u: keepawake_step_interval(1u, -1); break;
    case 30u: keepawake_step_interval(1u, 1);  break;
    case 31u: keepawake_step_zone(1u, -1);     break;
    case 32u: keepawake_step_zone(1u, 1);      break;
    default:  keepawake_cycle_color(1u);       break;
    }
    return 1u;
}

static void route_special_mode_edges(uint8_t fn_down)
{
    uint8_t c, r, mods;
    if (!s_has_rise) {
        return;
    }
    mods = current_held_modifiers();

    for (c = 0u; c < CHIMERA_MATRIX_COLS; c++) {
        uint8_t rise = (uint8_t)(s_col_rise[c] & (uint8_t)~s_col_suppress[c]);
        if (rise == 0u) {
            continue;
        }
        for (r = 0u; r < CHIMERA_MATRIX_ROWS; r++) {
            if (rise & (uint8_t)(1u << r)) {
                uint8_t slot = (uint8_t)(c * 6u + r);
                uint8_t kc;
                if (slot == CHIMERA_SLOT_FN) {
                    continue;
                }
                kc = g_keymap[slot][2];
                if (g_kbd_locked) {
                    security_on_locked_key(kc);
                    if (!g_kbd_locked) { goto mode_done; }
                } else if (g_sec_rec_mode != SEC_REC_NONE) {
                    security_on_rec_key(slot, kc, fn_down);
                    if (g_sec_rec_mode == SEC_REC_NONE) { goto mode_done; }
                } else if (g_macro_rec_state != MACRO_REC_IDLE) {
                    macro_on_rec_key(kc, mods, fn_down);
                    if (g_macro_rec_state == MACRO_REC_IDLE) { goto mode_done; }
                }
            }
        }
    }
    return;
mode_done:
    suppress_currently_held_keys();
    matrix_clear_prev_reports();
}

static void process_keys_and_send_reports(void)
{
    uint8_t c, r, i;
    uint8_t base_slot = 0u;
    uint8_t fn_down   = (g_col_stable[17] & 0x08u) ? 1u : 0u;
    uint8_t num_inj   = keepawake_inject_numlock_pressed();
    uint8_t boot_proto;
    uint8_t boot_idx  = 2u;
    uint8_t mods_acc  = 0u;
    uint16_t consumer_code = 0u;

    /* Runtime ISP bootloader chord (unlocked only): Fn + Backspace + Escape */
    if (!g_kbd_locked && fn_down && (g_col_stable[10] & 0x02u) && (g_col_stable[1] & 0x04u)) {
        isp_jump();
    }

    /* Intercept all input when Locked, Recording Password/LockKey, or Recording Macro */
    if (g_kbd_locked || g_sec_rec_mode != SEC_REC_NONE || g_macro_rec_state != MACRO_REC_IDLE) {
        route_special_mode_edges(fn_down);
        return;
    }

    /* Ultra-fast idle skip: zero 126-slot work when no switch changed on this 1ms frame! */
    if (!s_matrix_dirty && num_inj == s_prev_numlock_inj) {
        return;
    }
    s_matrix_dirty     = 0u;
    s_prev_numlock_inj = num_inj;
    boot_proto         = g_usb_boot_protocol;

    zero_x(s_boot_rep, 8u);
    zero_x(s_nkro_rep, NKRO_REPORT_LEN);
    s_nkro_rep[0] = REPORT_ID_NKRO;

    for (c = 0u; c < CHIMERA_MATRIX_COLS; c++, base_slot = (uint8_t)(base_slot + 6u)) {
        uint8_t col_bits = (uint8_t)(g_col_stable[c] & (uint8_t)~s_col_suppress[c]);
        uint8_t rise_bits;
        if (col_bits == 0u) {
            continue;
        }
        rise_bits = s_col_rise[c];

        for (r = 0u; r < CHIMERA_MATRIX_ROWS; r++) {
            uint8_t bit = (uint8_t)(1u << r);
            uint8_t slot, is_rise, mod, kc;
            const __xdata uint8_t *kp;

            if (!(col_bits & bit)) {
                continue;
            }
            slot = (uint8_t)(base_slot + r);
            if (slot == CHIMERA_SLOT_FN) {
                continue;
            }
            is_rise = (rise_bits & bit) ? 1u : 0u;
            if (is_rise) {
                rgb_notify_keypress(slot);
            }

            /* Check User-Defined Keyboard Lock Key */
            if (is_rise && slot == g_sec_lock_slot) {
                if ((g_sec_lock_use_fn && fn_down) || (!g_sec_lock_use_fn && !fn_down)) {
                    security_lock_now();
                    suppress_currently_held_keys();
                    matrix_clear_prev_reports();
                    return;
                }
            }

            kp  = g_keymap[slot];
            mod = kp[1];
            kc  = kp[2];

            if (is_rise && fn_down) {
                /* Tier 1: Core Admin Chords (Win-Lock, Lock, Password, Macro Rec, Save/Reload/Reset) */
                if ((mod & 0x08u) != 0u) {
                    s_col_suppress[c] |= bit;
                    g_status_flags ^= STATUS_FLAG_WIN_LOCK;
                    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
                    continue;
                }
                if (handle_core_admin_fn(kc)) {
                    s_col_suppress[c] |= bit;
                    if (g_kbd_locked || g_sec_rec_mode != SEC_REC_NONE || g_macro_rec_state != MACRO_REC_IDLE) {
                        return;
                    }
                    continue;
                }
                /* Tier 2: User-Recorded 10-Slot Fn+Key Text Macros */
                if (macro_try_trigger(kc)) {
                    suppress_currently_held_keys();
                    return;
                }
                /* Tier 3: Programmable Secondary Fn Layer (kp[0]=fn_attr/mod, kp[3]=fn_code) */
                if (kp[0] != 0u || kp[3] != 0u) {
                    s_col_fn_active[c] |= bit;
                } else if (handle_fn_shortcut(kc)) {
                    /* Tier 4: Default Built-In Secondary Fn Shortcuts */
                    s_col_suppress[c] |= bit;
                    if (typer_is_active()) {
                        return;
                    }
                    continue;
                }
            }
            if (s_col_fn_active[c] & bit) {
                if (fn_down) {
                    uint8_t fa = kp[0];
                    uint8_t fc = kp[3];
                    if (fa == FN_ATTR_CONSUMER) {
                        uint16_t cu = keymap_consumer_usage_by_idx(fc);
                        if (cu != 0u) {
                            consumer_code = cu;
                        }
                        continue;
                    }
                    if (fa == FN_ATTR_NONE) {
                        continue;
                    }
                    mod = fa;
                    kc  = fc;
                } else {
                    /* Fn released while key still held: drop Fn key cleanly & suppress base ghosting */
                    continue;
                }
            } else {
                if (kc != 0u && (g_status_flags & STATUS_FLAG_WASD_SWAP)) {
                    kc = apply_wasd_swap(kc);
                }
            }

            if (g_status_flags & STATUS_FLAG_WIN_LOCK) {
                mod &= (uint8_t)~0x88u;
            }
            mods_acc |= mod;

            if (kc != 0u) {
                if (boot_proto || kc > 0x9Fu) {
                    if (boot_idx < 8u) {
                        s_boot_rep[boot_idx++] = kc;
                    }
                } else {
                    s_nkro_rep[(uint8_t)(2u + (kc >> 3))] |= (uint8_t)(1u << (kc & 7u));
                }
            }
        }
    }

    if (boot_proto) {
        s_boot_rep[0] = mods_acc;
    } else {
        s_nkro_rep[1] = mods_acc;
    }

    if (num_inj) {
        if (boot_proto) {
            uint8_t present = 0u;
            for (i = 2u; i < boot_idx; i++) {
                if (s_boot_rep[i] == 0x53u) { present = 1u; }
            }
            if (!present && boot_idx < 8u) {
                s_boot_rep[boot_idx++] = 0x53u;
            }
        } else {
            s_nkro_rep[(uint8_t)(2u + (0x53u >> 3))] |= (uint8_t)(1u << (0x53u & 7u));
        }
    }

    if (xbuf_diff_and_sync(s_prev_boot_rep, s_boot_rep, 8u, 0u)) {
        if (usb_try_send_boot_kbd(s_boot_rep)) {
            xbuf_diff_and_sync(s_prev_boot_rep, s_boot_rep, 8u, 1u);
        } else {
            s_matrix_dirty = 1u;
        }
    }

    if (xbuf_diff_and_sync(&s_prev_nkro_rep[1], &s_nkro_rep[1], (uint8_t)(NKRO_REPORT_LEN - 1u), 0u)) {
        if (usb_try_send_ep2_report(s_nkro_rep, NKRO_REPORT_LEN)) {
            xbuf_diff_and_sync(&s_prev_nkro_rep[1], &s_nkro_rep[1], (uint8_t)(NKRO_REPORT_LEN - 1u), 1u);
        } else {
            s_matrix_dirty = 1u;
        }
    }

    if (consumer_code != s_prev_consumer) {
        s_cons_rep[0] = REPORT_ID_CONSUMER;
        s_cons_rep[1] = (uint8_t)(consumer_code & 0xFFu);
        s_cons_rep[2] = (uint8_t)(consumer_code >> 8);
        if (usb_try_send_ep2_report(s_cons_rep, 3u)) {
            s_prev_consumer = consumer_code;
        } else {
            s_matrix_dirty = 1u;
        }
    }
}

static void update_indicator_leds(void)
{
    uint8_t sec_mask = security_led_override_mask();
    uint8_t leds, ka_num;

    /* Active-LOW indicator LEDs: P0.2 = Num Lock, P0.3 = Caps Lock, P7.5 = Scroll Lock */
    if (sec_mask & 0x08u) {
        PIN_LED_NUM    = (sec_mask & 0x01u) ? 0 : 1;
        PIN_LED_CAPS   = (sec_mask & 0x02u) ? 0 : 1;
        PIN_LED_SCROLL = (sec_mask & 0x04u) ? 0 : 1;
        return;
    }

    leds   = g_usb_leds;
    ka_num = keepawake_numlock_led_state();
    if (ka_num != 0u) {
        PIN_LED_NUM = (ka_num & 1u) ? 0 : 1;
    } else {
        PIN_LED_NUM = (leds & 0x01u) ? 0 : 1;
    }
    PIN_LED_CAPS   = (leds & 0x02u) ? 0 : 1;
    PIN_LED_SCROLL = (g_macro_rec_state != MACRO_REC_IDLE || (leds & 0x04u)) ? 0 : 1;
}

void main(void)
{
    uint8_t rgb_ms_acc = 0u;

    EA = 0;
    clock_and_ldo_init();
    gpio_init();

    /* Hardware cold-boot recovery check: hold Escape on plug-in -> ISP mode (wipes lock on reflash!) */
    check_boot_escape_hatch();

    nvm_init();
    typer_init();
    s_matrix_dirty = 1u;
    timer2_init();
    usb_init();
    EA = 1;

    while (1) {
        wdt_kick();

        if (g_usb_isp_requested) {
            isp_jump();
        }

        if (g_usb_reset_seen) {
            g_usb_reset_seen = 0u;
            matrix_clear_prev_reports();
        }

        if (g_usb_macro_changed) {
            g_usb_macro_changed = 0u;
            typer_abort();
        }

        if (g_usb_locks_req & 0x80u) {
            uint8_t lreq = g_usb_locks_req;
            g_usb_locks_req = 0u;
            g_status_flags &= (uint8_t)~(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP);
            g_status_flags |= (uint8_t)(lreq & (uint8_t)(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP));
            s_matrix_dirty  = 1u;
        }

        if (g_sec_lock_req) {
            g_sec_lock_req = 0u;
            if (!g_kbd_locked) {
                security_lock_now();
                suppress_currently_held_keys();
                matrix_clear_prev_reports();
            }
        }

        if (g_usb_ka_cfg_updated) {
            g_usb_ka_cfg_updated = 0u;
            keepawake_on_cfg_updated();
        }

        if (g_usb_flash_op && !g_kbd_locked) {
            uint8_t op = g_usb_flash_op;
            g_usb_flash_op = 0u;
            if (op == 1u) {
                nvm_save_all();
            } else if (op <= 4u) {
                typer_abort();
                usb_release_all_hid();
                suppress_currently_held_keys();
                matrix_clear_prev_reports();
                if (op == 4u) {
                    nvm_reload_all();
                } else {
                    keymap_reset_defaults();
                    keepawake_reset_defaults();
                    security_reset_defaults();
                    macro_reset_defaults();
                    typer_reset_defaults();
                    rgb_reset_defaults();
                    g_status_flags = 0u;
                    keepawake_on_cfg_updated();
                    nvm_mark_dirty((uint8_t)(NVM_DIRTY_SETTINGS | NVM_DIRTY_ZONES |
                                             NVM_DIRTY_KEYMAP | NVM_DIRTY_MACROS | NVM_DIRTY_PASSWORD));
                    rgb_banner(RGB_BAN(RGB_BAN_AMBER, 2u));
                    if (op == 3u) {
                        nvm_save_all();
                    }
                }
            }
        }

        if (g_usb_rgb_flush_now) {
            g_usb_rgb_flush_now = 0u;
            rgb_refresh_now();
        }

        update_indicator_leds();

        if (g_tick_1ms) {
            uint8_t was_typing = typer_is_active();
            g_tick_1ms = 0u;

            if (g_usb_ka_cfg_updated) {
                g_usb_ka_cfg_updated = 0u;
                keepawake_on_cfg_updated();
            }
            security_tick_1ms();
            keepawake_tick_1ms();
            scan_matrix_1ms();

            if (typer_is_active()) {
                uint8_t fn_down  = (g_col_stable[17] & 0x08u) ? 1u : 0u;
                uint8_t esc_only = (!fn_down && (g_col_stable[1] & 0x04u)) ? 1u : 0u;
                typer_tick_1ms(matrix_any_key_down(), esc_only);
                if (!typer_is_active()) {
                    suppress_currently_held_keys();
                    matrix_clear_prev_reports();
                }
            } else {
                if (was_typing) {
                    matrix_clear_prev_reports();
                }
                process_keys_and_send_reports();
            }

            /* Split 50 Hz RGB compute (ms 19) and WS2812B DMA/bitbang flush (ms 20) */
            rgb_ms_acc++;
            if (rgb_ms_acc == 19u) {
                rgb_prepare_20ms();
            } else if (rgb_ms_acc >= 20u) {
                rgb_ms_acc = 0u;
                rgb_flush_if_dirty();
            }
        }
    }
}
