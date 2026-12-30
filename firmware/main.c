/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Open-Source GPLv3 Keyboard Firmware for iBUYPOWER Chimera KM7 (3402:0301)
 * MCU: Sino Wealth SH68F903A (BYK903) @ 24 MHz
 *
 * Features:
 *   - 21x6 key matrix scanner @ 1 kHz with per-key 5 ms debounce
 *   - Simultaneous 6KRO Boot Keyboard (Interface 0) + 120-bit NKRO (Interface 1)
 *   - Full Fn multimedia layer (Fn+F1..F12), Win-Lock (Fn+Win), WASD swap (Fn+W)
 *   - 24-zone WS2812B RGB engine on P5.2 + Num/Caps/Scroll Lock LEDs
 *   - Stock/HYTE Nexus 0x08 RGB protocol + GPLv3 live keymap & flash persistence
 *   - Triple ISP Bootloader entry safeguards:
 *       1. Standard sinowisp USB HID Feature Report [0x05, 0x75, 0, 0, 0, 0]
 *       2. Hardware cold-boot failsafe: hold Escape while plugging in USB
 *       3. Live keyboard chord: Fn + Backspace + Escape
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

/*
 * Custom startup: clears IRAM (0x01..0xFF) and XRAM (0x0000..0x0FFF) using DPTR
 * while kicking the watchdog, and returns 1 so SDCC skips paged MOVX @Ri XINIT
 * (since P2 @ 0x98 is a matrix GPIO port on SH68F903A, not an XDATA page latch).
 */
uint8_t __sdcc_external_startup(void) __naked
{
    __asm
        /* Preserve LCALL return address on stack (SP-1, SP); clear IRAM below & above it */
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

volatile uint8_t g_tick_1ms;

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

/* Bring up 3.3V USB LDO and 24 MHz PLL (settles by bounded delay, safe in uCsim & silicon) */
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

/* Exact GPIO configuration matching Chimera KM7 PCB */
static void gpio_init(void)
{
    /* Disable EUART so P5.5/P5.6 remain plain GPIOs */
    PCON  = 0u;
    SCON  = 0u;
    SBRTH = 0u;
    SBRTL = 0u;
    SFINE = 0u;
    SADDR = 0u;
    SADEN = 0u;

    /* Direction: 1 = Output, 0 = Input */
    P0CR = 0x1Cu; /* P0.2 NumLED, P0.3 CapsLED, P0.4 out; P0.0/P0.1 USB D+/D- in */
    P1CR = 0x00u; /* P1.0..P1.5 matrix cols idle high-Z input */
    P2CR = 0x00u; /* P2.0..P2.5 matrix cols idle high-Z input */
    P3CR = 0x00u; /* P3.0..P3.5 matrix cols idle high-Z input */
    P4CR = 0x90u;
    P5CR = 0x67u; /* P5.2 WS2812 out; P5.3/P5.4 matrix rows 4..5 input */
    P6CR = 0x38u; /* P6.0..P6.2 matrix cols idle high-Z input; P6.3..P6.5 out */
    P7CR = 0xE0u; /* P7.5 ScrollLED out; P7.0..P7.3 matrix rows 0..3 input */

    /* Pull-ups */
    P0PCR = 0xFCu; /* No pull-up on USB P0.0/P0.1 */
    P1PCR = 0x3Fu;
    P2PCR = 0x3Fu;
    P3PCR = 0x3Fu;
    P4PCR = 0xFFu;
    P5PCR = 0xFFu;
    P6PCR = 0xFFu;
    P7PCR = 0xFFu;

    /* Initial output levels: Lock LEDs off (high), WS2812 low, matrix col latches high */
    P0 = 0x1Cu;
    P1 = 0x3Fu;
    P2 = 0x3Fu;
    P3 = 0x3Fu;
    P4 = 0x00u;
    P5 = 0x1Bu; /* P5.2 = 0 (WS2812 idle low); P5.3/P5.4 row latches high */
    P6 = 0x3Fu;
    P7 = 0x3Fu; /* P7.5 = 1 (Scroll LED off); P7.0..P7.4 row latches high */

    /* Standard 25 mA GPIO drive */
    DRVCON = 0x05u; P1DRV = 0x00u;
    DRVCON = 0x45u; P2DRV = 0x00u;
    DRVCON = 0x85u; P3DRV = 0x00u;
    DRVCON = 0xC5u; P5DRV = 0x00u;
    DRVCON = 0x00u;
}

/* Timer2 @ 1.000 ms auto-reload (24 MHz / 12 = 2 MHz -> 65536 - 2001 = 0xF82F) */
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

/* Drive one of the 21 matrix columns active-LOW (drive_low=1) or release high-Z (drive_low=0) */
static void matrix_set_col(uint8_t col, uint8_t drive_low)
{
    switch (col) {
    case  0u: if (drive_low) { P1CR |= 0x10u; P1 &= (uint8_t)~0x10u; } else { P1 |= 0x10u; P1CR &= (uint8_t)~0x10u; } break; /* P1.4 */
    case  1u: if (drive_low) { P1CR |= 0x20u; P1 &= (uint8_t)~0x20u; } else { P1 |= 0x20u; P1CR &= (uint8_t)~0x20u; } break; /* P1.5 */
    case  2u: if (drive_low) { P2CR |= 0x01u; P2 &= (uint8_t)~0x01u; } else { P2 |= 0x01u; P2CR &= (uint8_t)~0x01u; } break; /* P2.0 */
    case  3u: if (drive_low) { P2CR |= 0x02u; P2 &= (uint8_t)~0x02u; } else { P2 |= 0x02u; P2CR &= (uint8_t)~0x02u; } break; /* P2.1 */
    case  4u: if (drive_low) { P2CR |= 0x04u; P2 &= (uint8_t)~0x04u; } else { P2 |= 0x04u; P2CR &= (uint8_t)~0x04u; } break; /* P2.2 */
    case  5u: if (drive_low) { P2CR |= 0x08u; P2 &= (uint8_t)~0x08u; } else { P2 |= 0x08u; P2CR &= (uint8_t)~0x08u; } break; /* P2.3 */
    case  6u: if (drive_low) { P2CR |= 0x10u; P2 &= (uint8_t)~0x10u; } else { P2 |= 0x10u; P2CR &= (uint8_t)~0x10u; } break; /* P2.4 */
    case  7u: if (drive_low) { P2CR |= 0x20u; P2 &= (uint8_t)~0x20u; } else { P2 |= 0x20u; P2CR &= (uint8_t)~0x20u; } break; /* P2.5 */
    case  8u: if (drive_low) { P3CR |= 0x01u; P3 &= (uint8_t)~0x01u; } else { P3 |= 0x01u; P3CR &= (uint8_t)~0x01u; } break; /* P3.0 */
    case  9u: if (drive_low) { P3CR |= 0x02u; P3 &= (uint8_t)~0x02u; } else { P3 |= 0x02u; P3CR &= (uint8_t)~0x02u; } break; /* P3.1 */
    case 10u: if (drive_low) { P3CR |= 0x04u; P3 &= (uint8_t)~0x04u; } else { P3 |= 0x04u; P3CR &= (uint8_t)~0x04u; } break; /* P3.2 */
    case 11u: if (drive_low) { P3CR |= 0x08u; P3 &= (uint8_t)~0x08u; } else { P3 |= 0x08u; P3CR &= (uint8_t)~0x08u; } break; /* P3.3 */
    case 12u: if (drive_low) { P3CR |= 0x10u; P3 &= (uint8_t)~0x10u; } else { P3 |= 0x10u; P3CR &= (uint8_t)~0x10u; } break; /* P3.4 */
    case 13u: if (drive_low) { P3CR |= 0x20u; P3 &= (uint8_t)~0x20u; } else { P3 |= 0x20u; P3CR &= (uint8_t)~0x20u; } break; /* P3.5 */
    case 14u: if (drive_low) { P1CR |= 0x08u; P1 &= (uint8_t)~0x08u; } else { P1 |= 0x08u; P1CR &= (uint8_t)~0x08u; } break; /* P1.3 */
    case 15u: if (drive_low) { P1CR |= 0x04u; P1 &= (uint8_t)~0x04u; } else { P1 |= 0x04u; P1CR &= (uint8_t)~0x04u; } break; /* P1.2 */
    case 16u: if (drive_low) { P1CR |= 0x02u; P1 &= (uint8_t)~0x02u; } else { P1 |= 0x02u; P1CR &= (uint8_t)~0x02u; } break; /* P1.1 */
    case 17u: if (drive_low) { P1CR |= 0x01u; P1 &= (uint8_t)~0x01u; } else { P1 |= 0x01u; P1CR &= (uint8_t)~0x01u; } break; /* P1.0 */
    case 18u: if (drive_low) { P6CR |= 0x01u; P6 &= (uint8_t)~0x01u; } else { P6 |= 0x01u; P6CR &= (uint8_t)~0x01u; } break; /* P6.0 */
    case 19u: if (drive_low) { P6CR |= 0x02u; P6 &= (uint8_t)~0x02u; } else { P6 |= 0x02u; P6CR &= (uint8_t)~0x02u; } break; /* P6.1 */
    case 20u: if (drive_low) { P6CR |= 0x04u; P6 &= (uint8_t)~0x04u; } else { P6 |= 0x04u; P6CR &= (uint8_t)~0x04u; } break; /* P6.2 */
    default: break;
    }
}

static uint8_t matrix_read_rows_once(void)
{
    uint8_t m = 0u;
    if (!PIN_ROW0) { m |= 0x01u; }
    if (!PIN_ROW1) { m |= 0x02u; }
    if (!PIN_ROW2) { m |= 0x04u; }
    if (!PIN_ROW3) { m |= 0x08u; }
    if (!PIN_ROW4) { m |= 0x10u; }
    if (!PIN_ROW5) { m |= 0x20u; }
    return m;
}

/*
 * Cold-boot hardware recovery failsafe:
 * If Escape (Col 1 = P1.5, Row 2 = P7.2) is held down continuously for ~60 ms
 * when plugging in the USB cable, enter the SH68F903A ISP bootloader immediately.
 */
void check_boot_escape_hatch(void)
{
    uint8_t i;
    uint8_t held = 1u;

    matrix_set_col(1u, 1u);
    delay_short(40u);

    for (i = 0u; i < 60u; i++) {
        wdt_kick();
        if (PIN_ROW2) {
            held = 0u;
            break;
        }
        delay_ms_boot(1u);
    }

    matrix_set_col(1u, 0u);
    if (held) {
        isp_jump();
    }
}

/* Matrix debounce & HID report state */
#define DEBOUNCE_TICKS 5u

static __xdata uint8_t s_col_stable[CHIMERA_MATRIX_COLS];
static __xdata uint8_t s_col_raw_prev[CHIMERA_MATRIX_COLS];
static __xdata uint8_t s_col_db_cnt[CHIMERA_MATRIX_COLS];
static __xdata uint8_t s_fn_handled[CHIMERA_KEYMAP_SLOTS];

#define NKRO_REPORT_LEN 22u

static __xdata uint8_t s_boot_rep[8];
static __xdata uint8_t s_prev_boot_rep[8];
static __xdata uint8_t s_nkro_rep[NKRO_REPORT_LEN];
static __xdata uint8_t s_prev_nkro_rep[NKRO_REPORT_LEN];
static __xdata uint8_t s_cons_rep[3];
static __xdata uint16_t s_prev_consumer;

static void scan_col_once(uint8_t c)
{
    uint8_t r1, r2, raw;
    matrix_set_col(c, 1u);
    delay_short(25u);
    r1 = matrix_read_rows_once();
    delay_short(6u);
    r2 = matrix_read_rows_once();
    raw = (uint8_t)(r1 & r2);
    matrix_set_col(c, 0u);
    delay_short(12u);

    if (raw == s_col_raw_prev[c]) {
        if (s_col_db_cnt[c] < DEBOUNCE_TICKS) {
            s_col_db_cnt[c]++;
            if (s_col_db_cnt[c] == DEBOUNCE_TICKS) {
                s_col_stable[c] = raw;
            }
        }
    } else {
        s_col_raw_prev[c] = raw;
        s_col_db_cnt[c]   = 0u;
    }
}

static void scan_matrix_1ms(void)
{
    uint8_t c;
    if (typer_is_streaming()) {
        /* Fast-scan Escape (col 1) & Fn (col 17) during active typing so tick stays true 1.0 ms */
        scan_col_once(1u);
        scan_col_once(17u);
        return;
    }
    for (c = 0u; c < CHIMERA_MATRIX_COLS; c++) {
        scan_col_once(c);
    }
}

static uint8_t apply_wasd_swap(uint8_t kc)
{
    switch (kc) {
    case 0x1Au: return 0x52u; /* W -> Up */
    case 0x04u: return 0x50u; /* A -> Left */
    case 0x16u: return 0x51u; /* S -> Down */
    case 0x07u: return 0x4Fu; /* D -> Right */
    case 0x52u: return 0x1Au; /* Up -> W */
    case 0x50u: return 0x04u; /* Left -> A */
    case 0x51u: return 0x16u; /* Down -> S */
    case 0x4Fu: return 0x07u; /* Right -> D */
    default:    return kc;
    }
}

static uint8_t matrix_any_key_down(void)
{
    uint8_t c;
    for (c = 0u; c < CHIMERA_MATRIX_COLS; c++) {
        if (s_col_stable[c] != 0u) {
            return 1u;
        }
    }
    return 0u;
}

static void matrix_clear_prev_reports(void)
{
    uint8_t i;
    for (i = 0u; i < 8u; i++) {
        s_prev_boot_rep[i] = 0u;
    }
    for (i = 0u; i < NKRO_REPORT_LEN; i++) {
        s_prev_nkro_rep[i] = 0u;
    }
}

static uint8_t handle_fn_shortcut(uint8_t kc)
{
    if (kc >= 0x1Eu && kc <= 0x22u) { /* Fn + 1..5: Wave/Static/Breathe/Spectrum/Custom */
        g_rgb_cfg.muted = 0u;
        g_rgb_cfg.mode  = (uint8_t)(kc - 0x1Du);
        nvm_mark_dirty(NVM_DIRTY_SETTINGS);
        rgb_mark_dirty();
        return 1u;
    }

    switch (kc) {
    case 0x1Au: /* Fn + W: Toggle WASD <-> Arrow Swap */
        g_status_flags ^= STATUS_FLAG_WASD_SWAP;
        nvm_mark_dirty(NVM_DIRTY_SETTINGS);
        return 1u;
    case 0x16u: /* Fn + S: Explicit Save ALL Settings & Keymap to EEPROM */
        g_usb_flash_op = 1u;
        return 1u;
    case 0x15u: /* Fn + R: Reload Last Saved Settings from EEPROM */
        g_usb_flash_op = 4u;
        return 1u;
    case 0x13u: /* Fn + P: Type Out Live Config */
    case 0x46u: /* Fn + PrintScreen: Type Out Live Config */
        typer_start_config();
        return 1u;
    case 0x0Bu: /* Fn + H: Type Out Quick Guide */
    case 0x0Au: /* Fn + G: Type Out Quick Guide */
        typer_start_guide();
        return 1u;
    case 0x47u: /* Fn + Scroll Lock: Cycle RGB mode */
        rgb_cycle_mode();
        return 1u;
    case 0x49u: /* Fn + Insert: Cycle static/breathe color */
        rgb_cycle_color();
        return 1u;
    case 0x4Bu: /* Fn + Page Up: Brightness Up */
        rgb_brightness_up();
        return 1u;
    case 0x4Eu: /* Fn + Page Down: Brightness Down */
        rgb_brightness_down();
        return 1u;
    case 0x48u: /* Fn + Pause: Toggle Backlight Mute */
        rgb_toggle_mute();
        return 1u;
    case 0x50u: /* Fn + Left: Animation Speed Down */
        rgb_speed_down();
        return 1u;
    case 0x4Fu: /* Fn + Right: Animation Speed Up */
        rgb_speed_up();
        return 1u;
    case 0x29u: /* Fn + Escape: Reset live settings & keymap to factory defaults */
        g_usb_flash_op = 2u;
        return 1u;
    case 0x27u: /* Fn + 0: RGB Off */
        g_rgb_cfg.mode = RGB_MODE_OFF;
        nvm_mark_dirty(NVM_DIRTY_SETTINGS);
        rgb_mark_dirty();
        return 1u;
    case 0x1Du: /* Fn + Z: Custom Per-Zone Edit - Previous Zone */
        rgb_edit_zone_step(-1);
        return 1u;
    case 0x1Bu: /* Fn + X: Custom Per-Zone Edit - Next Zone */
        rgb_edit_zone_step(1);
        return 1u;
    case 0x06u: /* Fn + C: Custom Per-Zone Edit - Cycle Zone Color */
        rgb_edit_zone_cycle_color();
        return 1u;
    case 0x10u: /* Fn + M: Toggle Auto Mouse Move */
        keepawake_toggle_mouse();
        return 1u;
    case 0x05u: /* Fn + B: Toggle Startup Mouse Demo on Boot */
        keepawake_toggle_boot_demo();
        return 1u;
    case 0x07u: /* Fn + D: Trigger Visible Mouse Move Demo */
        keepawake_start_demo();
        return 1u;
    case 0x52u: /* Fn + Up: Mouse Move Range Up (2..500 px) */
        keepawake_step_mouse_range(1);
        return 1u;
    case 0x51u: /* Fn + Down: Mouse Move Range Down (2..500 px) */
        keepawake_step_mouse_range(-1);
        return 1u;
    case 0x2Fu: /* Fn + [: Mouse Move Interval Down */
        keepawake_step_mouse_interval(-1);
        return 1u;
    case 0x30u: /* Fn + ]: Mouse Move Interval Up */
        keepawake_step_mouse_interval(1);
        return 1u;
    case 0x36u: /* Fn + ,: Mouse Indicator LED Zone Prev */
        keepawake_step_mouse_zone(-1);
        return 1u;
    case 0x37u: /* Fn + .: Mouse Indicator LED Zone Next */
        keepawake_step_mouse_zone(1);
        return 1u;
    case 0x38u: /* Fn + /: Cycle Mouse Indicator LED Color */
        keepawake_cycle_mouse_color();
        return 1u;
    case 0x11u: /* Fn + N: Toggle Auto Num Lock Double-Tap + LED Flash */
        keepawake_toggle_numlock();
        return 1u;
    case 0x17u: /* Fn + T: Test Single Auto Num Lock Double-Tap + LED Flash */
        keepawake_start_numlock_pulse();
        return 1u;
    case 0x33u: /* Fn + ;: Num Lock Interval Down */
        keepawake_step_numlock_interval(-1);
        return 1u;
    case 0x34u: /* Fn + ': Num Lock Interval Up */
        keepawake_step_numlock_interval(1);
        return 1u;
    case 0x0Eu: /* Fn + K: Num Lock Flash LED Zone Prev */
        keepawake_step_numlock_zone(-1);
        return 1u;
    case 0x0Fu: /* Fn + L: Num Lock Flash LED Zone Next */
        keepawake_step_numlock_zone(1);
        return 1u;
    case 0x12u: /* Fn + O: Cycle Num Lock Flash LED Color */
        keepawake_cycle_numlock_color();
        return 1u;
    default:
        return 0u;
    }
}

static void process_keys_and_send_reports(void)
{
    uint8_t c, r, i;
    uint8_t fn_down = (s_col_stable[17] & 0x08u) ? 1u : 0u;
    uint8_t boot_proto = g_usb_boot_protocol;
    uint8_t boot_idx = 2u;
    uint8_t mods_acc = 0u;
    uint16_t consumer_code = 0u;
    uint8_t boot_changed = 0u;
    uint8_t nkro_changed = 0u;

    for (i = 0u; i < 8u; i++) {
        s_boot_rep[i] = 0u;
    }
    s_nkro_rep[0] = REPORT_ID_NKRO;
    for (i = 1u; i < NKRO_REPORT_LEN; i++) {
        s_nkro_rep[i] = 0u;
    }

    /* Runtime ISP bootloader chord: Fn + Backspace (slot 61: c=10,r=1) + Escape (slot 8: c=1,r=2) */
    if (fn_down && (s_col_stable[10] & 0x02u) && (s_col_stable[1] & 0x04u)) {
        isp_jump();
    }

    for (c = 0u; c < CHIMERA_MATRIX_COLS; c++) {
        uint8_t col_bits = s_col_stable[c];
        for (r = 0u; r < CHIMERA_MATRIX_ROWS; r++) {
            uint8_t slot = (uint8_t)(c * 6u + r);
            uint8_t pressed = (col_bits & (uint8_t)(1u << r)) ? 1u : 0u;
            uint8_t mod, kc;

            if (slot == CHIMERA_SLOT_FN) {
                continue;
            }
            if (!pressed) {
                s_fn_handled[slot] = 0u;
                continue;
            }

            mod = g_keymap[slot][1];
            kc  = g_keymap[slot][2];

            if (fn_down) {
                uint16_t cu = keymap_fn_consumer_usage(kc);
                if (cu != 0u) {
                    consumer_code = cu;
                    continue;
                }

                /* Edge-triggered Fn hardware control shortcuts */
                if (s_fn_handled[slot]) {
                    continue;
                }
                if ((mod & 0x08u) != 0u) { /* Fn + Left Win: Toggle Win-Lock */
                    s_fn_handled[slot] = 1u;
                    g_status_flags ^= STATUS_FLAG_WIN_LOCK;
                    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
                    continue;
                }
                if (handle_fn_shortcut(kc)) {
                    s_fn_handled[slot] = 1u;
                    continue;
                }
            }

            /* Apply Win-Lock */
            if (g_status_flags & STATUS_FLAG_WIN_LOCK) {
                mod &= (uint8_t)~0x88u; /* mask Left/Right GUI */
            }
            mods_acc |= mod;

            if (kc != 0u) {
                if (g_status_flags & STATUS_FLAG_WASD_SWAP) {
                    kc = apply_wasd_swap(kc);
                }

                if (boot_proto || kc > 0x9Fu) {
                    /* BIOS/GRUB 6KRO Boot Protocol (or rare usages > 0x9F) on Interface 0 */
                    if (boot_idx < 8u) {
                        s_boot_rep[boot_idx++] = kc;
                    }
                } else {
                    /* Report Protocol: unified 160-bit NKRO + 8-bit Mods on Interface 1 (Report ID 6) */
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

    /* Inject synthetic Num Lock (0x53) press during Auto Num Lock keep-awake double-tap */
    if (keepawake_inject_numlock_pressed()) {
        if (boot_proto) {
            uint8_t present = 0u;
            for (i = 2u; i < boot_idx; i++) {
                if (s_boot_rep[i] == 0x53u) {
                    present = 1u;
                }
            }
            if (!present && boot_idx < 8u) {
                s_boot_rep[boot_idx++] = 0x53u;
            }
        } else {
            s_nkro_rep[(uint8_t)(2u + (0x53u >> 3))] |= (uint8_t)(1u << (0x53u & 7u));
        }
    }

    for (i = 0u; i < 8u; i++) {
        if (s_boot_rep[i] != s_prev_boot_rep[i]) {
            boot_changed = 1u;
        }
    }
    if (boot_changed) {
        usb_send_boot_kbd(s_boot_rep);
        for (i = 0u; i < 8u; i++) {
            s_prev_boot_rep[i] = s_boot_rep[i];
        }
    }

    for (i = 1u; i < NKRO_REPORT_LEN; i++) {
        if (s_nkro_rep[i] != s_prev_nkro_rep[i]) {
            nkro_changed = 1u;
        }
    }
    if (nkro_changed) {
        usb_send_ep2_report(s_nkro_rep, NKRO_REPORT_LEN);
        for (i = 0u; i < NKRO_REPORT_LEN; i++) {
            s_prev_nkro_rep[i] = s_nkro_rep[i];
        }
    }

    if (consumer_code != s_prev_consumer) {
        s_cons_rep[0] = REPORT_ID_CONSUMER;
        s_cons_rep[1] = (uint8_t)(consumer_code & 0xFFu);
        s_cons_rep[2] = (uint8_t)(consumer_code >> 8);
        usb_send_ep2_report(s_cons_rep, 3u);
        s_prev_consumer = consumer_code;
    }
}

static void update_indicator_leds(void)
{
    uint8_t leds = g_usb_leds;
    uint8_t num_override_on = 0u;
    /* Active-LOW indicator LEDs: P0.2 = Num Lock, P0.3 = Caps Lock, P7.5 = Scroll Lock */
    if (keepawake_numlock_led_override(&num_override_on)) {
        PIN_LED_NUM = num_override_on ? 0 : 1;
    } else {
        PIN_LED_NUM = (leds & 0x01u) ? 0 : 1;
    }
    PIN_LED_CAPS   = (leds & 0x02u) ? 0 : 1;
    PIN_LED_SCROLL = (leds & 0x04u) ? 0 : 1;
}

void main(void)
{
    uint8_t rgb_ms_acc = 0u;

    EA = 0;
    clock_and_ldo_init();
    gpio_init();

    /* Hardware cold-boot recovery check: hold Escape on plug-in -> ISP mode */
    check_boot_escape_hatch();

    nvm_init();
    typer_init();
    timer2_init();
    usb_init();
    EA = 1;

    while (1) {
        wdt_kick();

        if (g_usb_isp_requested) {
            isp_jump();
        }

        if (g_usb_ka_cfg_updated) {
            g_usb_ka_cfg_updated = 0u;
            keepawake_on_cfg_updated();
        }

        if (g_usb_flash_op) {
            uint8_t op = g_usb_flash_op;
            g_usb_flash_op = 0u;
            if (op == 1u) {
                nvm_save_all();
            } else if (op == 2u || op == 3u) {
                keymap_reset_defaults();
                keepawake_reset_defaults();
                rgb_reset_defaults();
                g_status_flags = 0u;
                keepawake_on_cfg_updated();
                nvm_mark_dirty((uint8_t)(NVM_DIRTY_SETTINGS | NVM_DIRTY_ZONES | NVM_DIRTY_KEYMAP));
                rgb_flash_banner(255u, 160u, 0u, 2u); /* 2x Amber blink = Factory Defaults Loaded */
                if (op == 3u) {
                    nvm_save_all();
                }
            } else if (op == 4u) {
                nvm_reload_all();
            }
        }

        if (g_usb_rgb_dirty) {
            g_usb_rgb_dirty = 0u;
            rgb_mark_dirty();
        }

        if (g_usb_rgb_flush_now) {
            g_usb_rgb_flush_now = 0u;
            rgb_tick_20ms();
        }

        update_indicator_leds();

        if (g_tick_1ms) {
            uint8_t was_typing = typer_is_active();
            g_tick_1ms = 0u;
            keepawake_tick_1ms();
            scan_matrix_1ms();

            if (typer_is_active()) {
                uint8_t fn_down  = (s_col_stable[17] & 0x08u) ? 1u : 0u;
                uint8_t esc_only = (!fn_down && (s_col_stable[1] & 0x04u)) ? 1u : 0u;
                typer_tick_1ms(matrix_any_key_down(), esc_only);
                if (!typer_is_active()) {
                    matrix_clear_prev_reports();
                }
            } else {
                if (was_typing) {
                    matrix_clear_prev_reports();
                }
                process_keys_and_send_reports();
            }

            rgb_ms_acc++;
            if (rgb_ms_acc >= 20u) {
                rgb_ms_acc = 0u;
                rgb_tick_20ms();
            }
        }
    }
}
