/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Chimera KM7 USB HID & Vendor Control Protocol Definitions (v2.2)
 * Shared between 8051 Firmware (SDCC) and Linux/Windows/WebHID Host Tools
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_PROTOCOL_H
#define CHIMERA_KM7_PROTOCOL_H

#include <stdint.h>

#define CHIMERA_VID                 0x3402u
#define CHIMERA_PID                 0x0301u

#define CHIMERA_FW_VER_MAJOR        2u
#define CHIMERA_FW_VER_MINOR        3u

/* Hardware Geometry */
#define CHIMERA_MATRIX_COLS         21u
#define CHIMERA_MATRIX_ROWS         6u
#define CHIMERA_KEYMAP_SLOTS        126u
#define CHIMERA_KEYMAP_TABLE_LEN    128u
#define CHIMERA_SLOT_ESC            8u    /* Col 1 (P1.5), Row 2 (P7.2) */
#define CHIMERA_SLOT_FN             105u  /* Col 17 (P1.0), Row 3 (P7.3) */
#define CHIMERA_RGB_ZONES           24u

#define MOUSE_STEP_MAX_PX           1000u

/* HID Report IDs on Interface 1 */
#define REPORT_ID_SYSTEM            0x01u
#define REPORT_ID_CONSUMER          0x02u
#define REPORT_ID_MOUSE             0x03u /* 5 bytes total: [0x03, buttons, dx, dy, wheel] */
#define REPORT_ID_ISP               0x05u /* 6 bytes total (ID + 5 payload) */
#define REPORT_ID_NKRO              0x06u /* 22 bytes total (ID + mods + 20-byte 160-bit bitmap) */
#define REPORT_ID_VENDOR            0x08u /* 33 bytes total (ID + 32 payload) */

#define REPORT_MOUSE_TOTAL_LEN      5u
#define REPORT_ISP_TOTAL_LEN        6u
#define REPORT_VENDOR_TOTAL_LEN     33u

/* Feature Report 0x05 Commands */
#define ISP_CMD_ENTER_BOOTLOADER    0x75u /* [0x05, 0x75, 0, 0, 0, 0] (sinowisp standard) */

/* Feature Report 0x08 Device Info Signature (matches stock Chimera KM7) */
#define CHIMERA_SIG_BYTE1           0x8Du
#define CHIMERA_SIG_BYTE2           0xF8u

/* Stock / HYTE Nexus Compatible Feature Report 0x08 Commands */
#define CMD08_STOCK_ZONE_STREAM     0x08u /* [0x08, 0x08, 0xF8, pkt(1..3), 0, 0, RGB...] */
#define CMD08_STOCK_ZONE_SUB        0xF8u
#define CMD08_STOCK_SW_MODE         0x09u /* [0x08, 0x09, 0xF9, 0=SW / 1=HW, ...] */
#define CMD08_STOCK_SW_SUB          0xF9u
#define CMD08_STOCK_REG_WRITE       0x0Du /* [0x08, 0x0D, offset, value, ...] */

/* GPLv3 Extended Feature Report 0x08 Commands */
#define CMD08_GPL_SET_RGB           0xA0u
/* [0x08, 0xA0, mode, brightness(0..4), speed(0..4), r, g, b, color_idx(0..6), save_flag] */

#define CMD08_GPL_SET_ZONE          0xA1u
/* [0x08, 0xA1, zone(0..23 or 0xFF=all), r, g, b, flush_flag] */

#define CMD08_GPL_READ_ZONES        0xA2u
/* SET_REPORT: [0x08, 0xA2, start_zone(0, 9, 18)]
 * Next GET_REPORT(0x08) returns: [0x08, 0xA2, start_zone, count, R0,G0,B0, ...] */

#define CMD08_GPL_SET_LOCKS         0xA3u
/* SET_REPORT: [0x08, 0xA3, win_lock(0/1), wasd_swap(0/1), rgb_muted(0/1), edit_zone(0..23), save_flag] */

#define CMD08_GPL_READ_KEYMAP       0xB0u
/* SET_REPORT: [0x08, 0xB0, start_slot(0..125)]
 * Next GET_REPORT(0x08) returns: [0x08, 0xB0, start_slot, count(<=7), 7 x 4-byte entries] */

#define CMD08_GPL_WRITE_KEY         0xB1u
/* SET_REPORT: [0x08, 0xB1, slot(0..125), flags, mod_mask, hid_code, aux] */

#define CMD08_GPL_FLASH_OP          0xB2u
/* SET_REPORT: [0x08, 0xB2, action, save_after_reset]
 *   action = 1 (FLASH_OP_SAVE_ALL):       Explicitly save all live settings & keymap to EEPROM
 *   action = 2 (FLASH_OP_RESET_DEFAULTS): Reset live settings & keymap to defaults (save if [3]!=0)
 *   action = 3 (FLASH_OP_RELOAD_EEPROM):  Reload last saved profile from EEPROM
 */
#define FLASH_OP_SAVE_ALL           1u
#define FLASH_OP_RESET_DEFAULTS     2u
#define FLASH_OP_RELOAD_EEPROM      3u

/* Dirty bitmask reported in GET_REPORT(0x08) [20] and CMD08_GPL_GET_KEEPAWAKE [23] */
#define NVM_DIRTY_SETTINGS          (1u << 0)
#define NVM_DIRTY_ZONES             (1u << 1)
#define NVM_DIRTY_KEYMAP            (1u << 2)

#define CMD08_GPL_SET_KEEPAWAKE     0xC0u
/* SET_REPORT:
 *   [0]  = 0x08
 *   [1]  = 0xC0
 *   [2]  = ka_flags (KA_FLAG_MOUSE_EN | KA_FLAG_NUMLOCK_EN | KA_FLAG_BOOT_DEMO)
 *   [3]  = mouse_interval_sec & 0xFF
 *   [4]  = mouse_interval_sec >> 8
 *   [5]  = mouse_step_px & 0xFF          (low byte of 1..1000 px)
 *   [6]  = mouse_led_zone (0..23)
 *   [7]  = mouse_led_r
 *   [8]  = mouse_led_g
 *   [9]  = mouse_led_b
 *   [10] = numlock_interval_sec & 0xFF
 *   [11] = numlock_interval_sec >> 8
 *   [12] = numlock_led_zone (0..23)
 *   [13] = numlock_led_r
 *   [14] = numlock_led_g
 *   [15] = numlock_led_b
 *   [16] = save_flag (1 = explicitly persist to EEPROM now; 0 = live RAM only)
 *   [17..20] = 0
 *   [21] = mouse_step_px >> 8            (high byte of 1..1000 px; 0 for <=255)
 */

#define CMD08_GPL_GET_KEEPAWAKE     0xC1u
/* SET_REPORT: [0x08, 0xC1]
 * Next GET_REPORT(0x08) returns bytes [2..15] matching CMD08_GPL_SET_KEEPAWAKE
 * plus:
 *   [16..17] = mouse_countdown_sec (LE)
 *   [18..19] = numlock_countdown_sec (LE)
 *   [20]     = active_anim_state (bit0=demo_active, bit1=mouse_pulse, bit2=numlock_pulse)
 *   [21]     = mouse_step_px >> 8
 *   [22]     = nvm_save_gen (persisted EEPROM generation counter)
 *   [23]     = nvm_dirty_flags (0 = SAVED, non-zero = UNSAVED RAM changes)
 */

#define CMD08_GPL_TRIGGER_KA        0xC2u
/* SET_REPORT: [0x08, 0xC2, action]
 *   action = 1: Trigger visible Mouse Move Demo + LED color change immediately
 *   action = 2: Trigger single Mouse Jiggle Pulse + LED color change immediately
 *   action = 3: Trigger single Num Lock Double-Tap + LED flash immediately
 *   action = 4: Type out full Live Configuration as USB keyboard text (Fn+P)
 *   action = 5: Type out Quick Guide as USB keyboard text (Fn+H)
 */

/* Keep-Awake Flags */
#define KA_FLAG_MOUSE_EN            (1u << 0)
#define KA_FLAG_NUMLOCK_EN          (1u << 1)
#define KA_FLAG_BOOT_DEMO           (1u << 2)

#define KA_TRIGGER_DEMO             1u
#define KA_TRIGGER_MOUSE_PULSE      2u
#define KA_TRIGGER_NUMLOCK_PULSE    3u
#define KA_TRIGGER_TYPE_CONFIG      4u
#define KA_TRIGGER_TYPE_GUIDE       5u

/* RGB Lighting Effect Modes */
#define RGB_MODE_OFF                0u
#define RGB_MODE_WAVE               1u
#define RGB_MODE_STATIC             2u
#define RGB_MODE_BREATHE            3u
#define RGB_MODE_SPECTRUM           4u
#define RGB_MODE_CUSTOM             5u
#define RGB_MODE_COUNT              6u

#define RGB_MAX_BRIGHTNESS          4u
#define RGB_MAX_SPEED               4u
#define RGB_PRESET_COLORS           7u

/* Status Flags in GET_REPORT(0x08) byte 13 */
#define STATUS_FLAG_WIN_LOCK        (1u << 0)
#define STATUS_FLAG_WASD_SWAP       (1u << 1)
#define STATUS_FLAG_LED_MUTED       (1u << 2)
#define STATUS_FLAG_MOUSE_KA        (1u << 3)
#define STATUS_FLAG_NUMLOCK_KA      (1u << 4)
#define STATUS_FLAG_NVM_DIRTY       (1u << 5)
#define STATUS_FLAG_GPL_FIRMWARE    (1u << 7)

#endif /* CHIMERA_KM7_PROTOCOL_H */
