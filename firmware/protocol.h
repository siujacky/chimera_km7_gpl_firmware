/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Chimera KM7 USB HID & Vendor Control Protocol Definitions (v2.4)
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
#define CHIMERA_FW_VER_MINOR        5u
#define CHIMERA_FW_VER_PATCH        2u

/* Hardware Geometry */
#define CHIMERA_MATRIX_COLS         21u
#define CHIMERA_MATRIX_ROWS         6u
#define CHIMERA_KEYMAP_SLOTS        126u
#define CHIMERA_KEYMAP_TABLE_LEN    128u
#define CHIMERA_SLOT_ESC            8u    /* Col 1 (P1.5), Row 2 (P7.2) */
#define CHIMERA_SLOT_BACKSPACE      61u   /* Col 10 (P3.2), Row 1 (P7.1) */
#define CHIMERA_SLOT_FN             105u  /* Col 17 (P1.0), Row 3 (P7.3) */
#define CHIMERA_RGB_ZONES           24u

#define MOUSE_STEP_MAX_PX           1000u

/* v2.4 Text Macros & Keyboard Password Lock Limits */
#define MACRO_SLOTS                 10u
#define MACRO_TEXT_MAX              96u
#define MACRO_CHUNK_MAX             24u

#define SECURITY_PWD_MAX            16u
#define SECURITY_SLOT_NONE          0xFFu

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
/* [0x08, 0xA1, zone(0..23 or 0xFF=all), r, g, b, flush_flag]
 *   flush_flag: 0 = write custom palette RAM
 *               1 = write custom palette RAM + immediate WS2812B flush
 *               2 = non-destructive spotlight overlay (preserves mode, custom palette & dirty mask)
 *               3 = exit spotlight overlay & restore active RGB mode/palette */
#define SET_ZONE_FLUSH_SPOTLIGHT    2u
#define SET_ZONE_FLUSH_SPOT_EXIT    3u

#define CMD08_GPL_READ_ZONES        0xA2u
/* SET_REPORT: [0x08, 0xA2, start_zone(0, 9, 18), custom_palette_only(0=live LEDs, 1=saved/custom palette)]
 * Next GET_REPORT(0x08) returns: [0x08, 0xA2, start_zone, count, R0,G0,B0, ...] */

#define CMD08_GPL_SET_LOCKS         0xA3u
/* SET_REPORT: [0x08, 0xA3, win_lock(0/1), wasd_swap(0/1), rgb_muted(0/1), edit_zone(0..23), save_flag] */

#define CMD08_GPL_READ_ZMAP         0xA4u
/* SET_REPORT: [0x08, 0xA4, start_slot(0..125)]
 * Next GET_REPORT(0x08) returns: [0x08, 0xA4, start_slot, count(<=28), zone0..zone27] */

#define CMD08_GPL_WRITE_ZMAP        0xA5u
/* SET_REPORT: [0x08, 0xA5, start_slot(0..125), count(1..28), save_flag, zone0..zone27] */

#define CMD08_GPL_READ_KEYMAP       0xB0u
/* SET_REPORT: [0x08, 0xB0, start_slot(0..125)]
 * Next GET_REPORT(0x08) returns: [0x08, 0xB0, start_slot, count(<=7), 7 x 4-byte entries] */

#define CMD08_GPL_WRITE_KEY         0xB1u
/* SET_REPORT: [0x08, 0xB1, slot(0..125), fn_attr, base_mod, base_kc, fn_code, layer_mask]
 *   layer_mask: 0=legacy base-only, 1=Base([1..2]), 2=Fn([0],[3]), 3=Both([0..3])
 *   fn_attr:    0x00 (with fn_code==0) = FN_ATTR_DEFAULT (inherit built-in Fn shortcut)
 *               0x00..0xFC (with fn_attr!=0 or fn_code!=0) = 8-bit modifier mask for Fn+Key
 *               0xFD (FN_ATTR_NONE)     = Disable built-in Fn shortcut on this slot
 *               0xFE (FN_ATTR_CONSUMER) = fn_code is Consumer Media index 1..16
 */
#define FN_ATTR_DEFAULT             0x00u
#define FN_ATTR_NONE                0xFDu
#define FN_ATTR_CONSUMER            0xFEu
#define FN_CONSUMER_MAX             16u

#define KEY_LAYER_BASE_LEGACY       0u
#define KEY_LAYER_BASE              1u
#define KEY_LAYER_FN                2u
#define KEY_LAYER_BOTH              3u

#define CMD08_GPL_FLASH_OP          0xB2u
/* SET_REPORT: [0x08, 0xB2, action, save_after_reset]
 *   action = 1 (FLASH_OP_SAVE_ALL):       Explicitly save all live settings, macros, password & keymap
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
#define NVM_DIRTY_MACROS            (1u << 3)
#define NVM_DIRTY_PASSWORD          (1u << 4)

#define CMD08_GPL_SET_KEEPAWAKE     0xC0u
/* SET_REPORT:
 *   [0]  = 0x08, [1] = 0xC0, [2] = ka_flags
 *   [3..4] = mouse_interval_sec (LE), [5] = mouse_step_px & 0xFF, [21] = mouse_step_px >> 8
 *   [6] = mouse_led_zone, [7..9] = mouse RGB
 *   [10..11] = numlock_interval_sec (LE), [12] = numlock_led_zone, [13..15] = numlock RGB
 *   [16] = save_flag
 */

#define CMD08_GPL_GET_KEEPAWAKE     0xC1u
#define CMD08_GPL_TRIGGER_KA        0xC2u

/* Keep-Awake Flags & Triggers */
#define KA_FLAG_MOUSE_EN            (1u << 0)
#define KA_FLAG_NUMLOCK_EN          (1u << 1)
#define KA_FLAG_BOOT_DEMO           (1u << 2)

#define KA_TRIGGER_DEMO             1u
#define KA_TRIGGER_MOUSE_PULSE      2u
#define KA_TRIGGER_NUMLOCK_PULSE    3u
#define KA_TRIGGER_TYPE_CONFIG      4u
#define KA_TRIGGER_TYPE_GUIDE       5u

/* v2.4 Keyboard Lock & Password Security Commands (0xD0..0xD1) */
#define CMD08_GPL_SET_SECURITY      0xD0u
/* SET_REPORT:
 *   sub = 1 (SEC_OP_SET_TRIGGER):  [0x08, 0xD0, 1, lock_slot(0..125 or 0xFF), lock_use_fn(0/1), save_flag]
 *   sub = 2 (SEC_OP_SET_PASSWORD): [0x08, 0xD0, 2, pwd_len(0..16), save_flag, kc0..kc15]
 *   sub = 3 (SEC_OP_LOCK_NOW):     [0x08, 0xD0, 3]
 */
#define SEC_OP_SET_TRIGGER          1u
#define SEC_OP_SET_PASSWORD         2u
#define SEC_OP_LOCK_NOW             3u

#define CMD08_GPL_GET_SECURITY      0xD1u
/* SET_REPORT: [0x08, 0xD1]
 * Next GET_REPORT(0x08) returns:
 *   [0]=0x08, [1]=0xD1, [2]=locked(0/1), [3]=pwd_len(0..16),
 *   [4]=lock_slot(0..125 or 0xFF), [5]=lock_use_fn(0/1),
 *   [6]=macro_used_count(0..10), [7]=onboard_rec_state,
 *   [8..17]=macro_trigger_kc[0..9], [18..27]=macro_text_len[0..9],
 *   [28]=typer_delay_ms(1..20)
 */

/* v2.4 10-Slot Fn+Key Text Macro Commands (0xD2..0xD4) */
#define CMD08_GPL_READ_MACRO        0xD2u
/* SET_REPORT: [0x08, 0xD2, idx(0..9), offset(0,24,48,72)]
 * Next GET_REPORT(0x08) returns:
 *   [0]=0x08, [1]=0xD2, [2]=idx, [3]=offset, [4]=trigger_kc,
 *   [5]=total_len(0..96), [6]=chunk_len(0..24), [7..30]=text_chunk[0..23]
 */

#define CMD08_GPL_WRITE_MACRO       0xD3u
/* SET_REPORT:
 *   [0]=0x08, [1]=0xD3, [2]=idx(0..9), [3]=offset(0,24,48,72),
 *   [4]=trigger_kc, [5]=total_len(0..96), [6]=chunk_len(0..24), [7..30]=text_chunk[0..23]
 *   [31]=save_flag (1 = persist to EEPROM after write)
 */

#define CMD08_GPL_PLAY_MACRO        0xD4u
/* SET_REPORT: [0x08, 0xD4, idx(0..9)] */

#define CMD08_GPL_SET_TYPER         0xD5u
/* SET_REPORT: [0x08, 0xD5, delay_ms(1..20), save_flag] */

#define TYPER_DELAY_MIN_MS          1u
#define TYPER_DELAY_DEFAULT_MS      2u
#define TYPER_DELAY_MAX_MS          20u

/* RGB Lighting Effect Modes */
#define RGB_MODE_OFF                0u
#define RGB_MODE_WAVE               1u
#define RGB_MODE_STATIC             2u
#define RGB_MODE_BREATHE            3u
#define RGB_MODE_SPECTRUM           4u
#define RGB_MODE_CUSTOM             5u
#define RGB_MODE_RIPPLE             6u
#define RGB_MODE_HEATMAP            7u
#define RGB_MODE_COUNT              8u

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
#define STATUS_FLAG_KBD_LOCKED      (1u << 6)
#define STATUS_FLAG_GPL_FIRMWARE    (1u << 7)

#endif /* CHIMERA_KM7_PROTOCOL_H */
