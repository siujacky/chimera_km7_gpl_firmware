/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * USB Composite HID Stack for iBUYPOWER Chimera KM7 (SH68F903A)
 *
 * Interface 0 (EP1 IN 0x81, 8B,  1ms): 6KRO Boot Protocol Keyboard + 5 LEDs
 * Interface 1 (EP2 IN 0x82, 16B, 1ms):
 *   - Report ID 1: System Control (Power/Sleep/Wake)
 *   - Report ID 2: Consumer Control (16-bit multimedia usages)
 *   - Report ID 5: 5-byte Vendor Feature Report (ISP jump [0x05, 0x75, ...])
 *   - Report ID 6: 120-bit Bitmap NKRO Keyboard (usages 0x04..0x70)
 *   - Report ID 8: 32-byte Vendor Feature Report (24-zone RGB & live keymap)
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include "usb.h"
#include "sh68f903a.h"
#include "protocol.h"
#include "keymap.h"
#include "rgb.h"
#include "keepawake.h"
#include "nvm.h"

volatile uint8_t g_usb_configured;
volatile uint8_t g_usb_boot_protocol;
volatile uint8_t g_usb_leds;
volatile uint8_t g_usb_isp_requested;
volatile uint8_t g_usb_rgb_dirty;
volatile uint8_t g_usb_rgb_flush_now;
volatile uint8_t g_usb_ka_cfg_updated;
volatile uint8_t g_usb_flash_op;
volatile uint8_t g_status_flags;

__xdata uint8_t g_last_boot_report[8];

/* Interface 0 HID Report Descriptor (67 bytes: standard 6KRO boot keyboard) */
static const __code uint8_t k_hid_desc_if0[67] = {
    0x05u, 0x01u, 0x09u, 0x06u, 0xA1u, 0x01u,
    0x05u, 0x07u, 0x19u, 0xE0u, 0x29u, 0xE7u,
    0x15u, 0x00u, 0x25u, 0x01u, 0x95u, 0x08u, 0x75u, 0x01u, 0x81u, 0x02u,
    0x95u, 0x01u, 0x75u, 0x08u, 0x81u, 0x03u,
    0x95u, 0x06u, 0x75u, 0x08u, 0x15u, 0x00u, 0x26u, 0xFFu, 0x00u,
    0x05u, 0x07u, 0x19u, 0x00u, 0x2Au, 0xFFu, 0x00u, 0x81u, 0x00u,
    0x25u, 0x01u, 0x95u, 0x05u, 0x75u, 0x01u,
    0x05u, 0x08u, 0x19u, 0x01u, 0x29u, 0x05u, 0x91u, 0x02u,
    0x95u, 0x01u, 0x75u, 0x03u, 0x91u, 0x03u,
    0xC0u
};

/* Interface 1 HID Report Descriptor (System 1, Consumer 2, Mouse 3, Feature 5, 160-bit NKRO+Mods 6, Feature 8) */
static const __code uint8_t k_hid_desc_if1[] = {
    /* Report ID 1: System Control */
    0x05u, 0x01u, 0x09u, 0x80u, 0xA1u, 0x01u, 0x85u, 0x01u,
    0x19u, 0x81u, 0x29u, 0x83u, 0x15u, 0x00u, 0x25u, 0x01u,
    0x75u, 0x01u, 0x95u, 0x03u, 0x81u, 0x02u,
    0x95u, 0x05u, 0x81u, 0x01u, 0xC0u,
    /* Report ID 2: Consumer Control */
    0x05u, 0x0Cu, 0x09u, 0x01u, 0xA1u, 0x01u, 0x85u, 0x02u,
    0x19u, 0x00u, 0x2Au, 0x3Cu, 0x02u, 0x15u, 0x00u, 0x26u, 0x3Cu, 0x02u,
    0x95u, 0x01u, 0x75u, 0x10u, 0x81u, 0x00u, 0xC0u,
    /* Report ID 3: Generic Desktop Mouse (5 bytes: [0x03, buttons, dx, dy, wheel]) */
    0x05u, 0x01u, 0x09u, 0x02u, 0xA1u, 0x01u, 0x85u, 0x03u,
    0x09u, 0x01u, 0xA1u, 0x00u,
    0x05u, 0x09u, 0x19u, 0x01u, 0x29u, 0x03u,
    0x15u, 0x00u, 0x25u, 0x01u, 0x95u, 0x03u, 0x75u, 0x01u, 0x81u, 0x02u,
    0x95u, 0x01u, 0x75u, 0x05u, 0x81u, 0x01u,
    0x05u, 0x01u, 0x09u, 0x30u, 0x09u, 0x31u, 0x09u, 0x38u,
    0x15u, 0x81u, 0x25u, 0x7Fu, 0x75u, 0x08u, 0x95u, 0x03u, 0x81u, 0x06u,
    0xC0u, 0xC0u,
    /* Report ID 5: 5-byte Vendor Feature Report (ISP) */
    0x06u, 0x00u, 0xFFu, 0x09u, 0x01u, 0xA1u, 0x01u, 0x85u, 0x05u,
    0x15u, 0x00u, 0x26u, 0xFFu, 0x00u, 0x19u, 0x01u, 0x29u, 0x02u,
    0x75u, 0x08u, 0x95u, 0x05u, 0xB1u, 0x02u, 0xC0u,
    /* Report ID 6: 8-bit Modifiers (0xE0..0xE7) + 160-bit Bitmap NKRO Keyboard (0x00..0x9F) = 22 bytes */
    0x05u, 0x01u, 0x09u, 0x06u, 0xA1u, 0x01u, 0x85u, 0x06u,
    0x05u, 0x07u, 0x19u, 0xE0u, 0x29u, 0xE7u,
    0x15u, 0x00u, 0x25u, 0x01u, 0x75u, 0x01u, 0x95u, 0x08u, 0x81u, 0x02u,
    0x05u, 0x07u, 0x19u, 0x00u, 0x29u, 0x9Fu,
    0x15u, 0x00u, 0x25u, 0x01u, 0x75u, 0x01u, 0x95u, 0xA0u, 0x81u, 0x02u, 0xC0u,
    /* Report ID 8: 32-byte Vendor Feature Report (RGB, Keymap & Keep-Awake Control) */
    0x06u, 0x00u, 0xFFu, 0x09u, 0x01u, 0xA1u, 0x01u, 0x85u, 0x08u,
    0x15u, 0x00u, 0x26u, 0xFFu, 0x00u, 0x09u, 0x00u,
    0x75u, 0x08u, 0x95u, 0x20u, 0xB1u, 0x02u, 0xC0u
};

/* USB Device Descriptor (18 bytes) */
static const __code uint8_t k_dev_desc[18] = {
    18u, 0x01u,
    0x10u, 0x01u,             /* bcdUSB 1.10 */
    0x00u, 0x00u, 0x00u,
    8u,                       /* bMaxPacketSize0 = 8 */
    (uint8_t)(CHIMERA_VID & 0xFFu), (uint8_t)(CHIMERA_VID >> 8),
    (uint8_t)(CHIMERA_PID & 0xFFu), (uint8_t)(CHIMERA_PID >> 8),
    /* Device Descriptor: bcdDevice 2.30 */
    0x30u, 0x02u,             /* bcdDevice 2.30 (Full WebHID Control + EEPROM + Typer + 1000px Mouse) */
    1u, 2u, 3u,               /* Manufacturer, Product, Serial strings */
    1u                        /* bNumConfigurations */
};

/* USB Configuration Descriptor (59 bytes) */
static const __code uint8_t k_cfg_desc[59] = {
    /* Configuration 1 */
    9u, 0x02u, 59u, 0u, 2u, 1u, 0u, 0xA0u, 250u,
    /* Interface 0: Boot Keyboard */
    9u, 0x04u, 0u, 0u, 1u, 0x03u, 0x01u, 0x01u, 0u,
    /* HID 0 (offset 18..26) */
    9u, 0x21u, 0x11u, 0x01u, 0u, 1u, 0x22u, sizeof(k_hid_desc_if0), 0u,
    /* Endpoint 1 IN (0x81, Interrupt, 8B, 1ms) */
    7u, 0x05u, 0x81u, 0x03u, 8u, 0u, 1u,
    /* Interface 1: Composite HID + Vendor */
    9u, 0x04u, 1u, 0u, 1u, 0x03u, 0x00u, 0x00u, 0u,
    /* HID 1 (offset 43..51) */
    9u, 0x21u, 0x11u, 0x01u, 0u, 1u, 0x22u, (uint8_t)(sizeof(k_hid_desc_if1) & 0xFFu), (uint8_t)(sizeof(k_hid_desc_if1) >> 8),
    /* Endpoint 2 IN (0x82, Interrupt, 64B, 1ms) */
    7u, 0x05u, 0x82u, 0x03u, EP2_BUF_SIZE, 0u, 1u
};

/* String 0: Language ID 0x0409 */
static const __code uint8_t k_str0[] = { 4u, 0x03u, 0x09u, 0x04u };

/* String 1: "ChimeraGPL" */
static const __code uint8_t k_str1[] = {
    22u, 0x03u,
    'C',0, 'h',0, 'i',0, 'm',0, 'e',0, 'r',0, 'a',0, 'G',0, 'P',0, 'L',0
};

/* String 2: "Chimera KM7 GPL" */
static const __code uint8_t k_str2[] = {
    32u, 0x03u,
    'C',0, 'h',0, 'i',0, 'm',0, 'e',0, 'r',0, 'a',0, ' ',0,
    'K',0, 'M',0, '7',0, ' ',0, 'G',0, 'P',0, 'L',0
};

/* String 3: "GPLv3-SH68F903A" */
static const __code uint8_t k_str3[] = {
    32u, 0x03u,
    'G',0, 'P',0, 'L',0, 'v',0, '3',0, '-',0,
    'S',0, 'H',0, '6',0, '8',0, 'F',0, '9',0, '0',0, '3',0, 'A',0
};

/* EP0 Control State Machine (ISR-private) */
#define EP0_IDLE        0u
#define EP0_DATA_IN     1u
#define EP0_STATUS_OUT  2u
#define EP0_DATA_OUT    3u
#define EP0_STATUS_IN   4u

#define OUT_TARGET_NONE   0u
#define OUT_TARGET_LED    1u
#define OUT_TARGET_ISP05  2u
#define OUT_TARGET_VEND08 3u

static __xdata uint8_t s_ep0_stage;
static __xdata uint8_t s_pending_addr;
static __xdata uint8_t s_addr_pending;
static __xdata uint8_t s_isp_after_ack;
static __xdata uint8_t s_idle_rate;

static const __code uint8_t * __xdata s_in_code_ptr;
static __xdata uint8_t s_in_from_xdata;
static __xdata uint8_t s_in_xdata_off;
static __xdata uint16_t s_in_left;
static __xdata uint8_t s_in_exact_wlen;
static __xdata uint8_t s_in_done;

static __xdata uint8_t s_out_target;
static __xdata uint8_t s_out_expected;
static __xdata uint8_t s_out_got;

static __xdata uint8_t s_ep0_rx_buf[36];
static __xdata uint8_t s_ep0_tx_buf[36];

/* Latched query for next GET_REPORT(Feature, 0x08) */
static __xdata uint8_t s_query_cmd;
static __xdata uint8_t s_query_arg;

static void ep0_stall(void)
{
    s_ep0_stage = EP0_IDLE;
    EP0CON |= (uint8_t)(EPCON_IEPSTL | EPCON_OEPSTL | EPCON_OEPRDY);
}

static void ep0_ack_status_in(void)
{
    EP0CON |= EPCON_OEPRDY;
    s_ep0_stage = EP0_STATUS_IN;
    IEP0CNT &= 0xF0u;
    EP0CON |= EPCON_IEPRDY;
}

static void ep0_send_next_chunk(void)
{
    uint8_t n, i;
    if (s_in_done) {
        s_ep0_stage = EP0_STATUS_OUT;
        return;
    }

    n = (s_in_left > EP0_BUF_SIZE) ? (uint8_t)EP0_BUF_SIZE : (uint8_t)s_in_left;
    if (s_in_from_xdata) {
        for (i = 0u; i < n; i++) {
            EP0_IN_BUF[i] = s_ep0_tx_buf[(uint8_t)(s_in_xdata_off + i)];
        }
        s_in_xdata_off = (uint8_t)(s_in_xdata_off + n);
    } else {
        for (i = 0u; i < n; i++) {
            EP0_IN_BUF[i] = s_in_code_ptr[i];
        }
        s_in_code_ptr += n;
    }

    IEP0CNT = (uint8_t)((IEP0CNT & 0xF0u) | n);
    EP0CON |= EPCON_IEPRDY;

    s_in_left -= n;
    s_in_done = (n < EP0_BUF_SIZE) || (s_in_left == 0u && s_in_exact_wlen);
}

static void ep0_start_in_code(const __code uint8_t *ptr, uint16_t len, uint16_t wlen)
{
    if (wlen == 0u) {
        ep0_ack_status_in();
        return;
    }
    if (len > wlen) {
        len = wlen;
    }
    s_in_from_xdata = 0u;
    s_in_code_ptr   = ptr;
    s_in_left       = len;
    s_in_exact_wlen = (len == wlen) ? 1u : 0u;
    s_in_done       = 0u;
    s_ep0_stage     = EP0_DATA_IN;
    EP0CON |= EPCON_OEPRDY;
    ep0_send_next_chunk();
}

static void ep0_start_in_xdata(uint16_t len, uint16_t wlen)
{
    if (wlen == 0u) {
        ep0_ack_status_in();
        return;
    }
    if (len > wlen) {
        len = wlen;
    }
    s_in_from_xdata = 1u;
    s_in_xdata_off  = 0u;
    s_in_left       = len;
    s_in_exact_wlen = (len == wlen) ? 1u : 0u;
    s_in_done       = 0u;
    s_ep0_stage     = EP0_DATA_IN;
    EP0CON |= EPCON_OEPRDY;
    ep0_send_next_chunk();
}

static void ep0_start_out(uint8_t target, uint16_t wlen)
{
    if (wlen == 0u || wlen > sizeof(s_ep0_rx_buf)) {
        ep0_stall();
        return;
    }
    s_out_target   = target;
    s_out_expected = (uint8_t)wlen;
    s_out_got      = 0u;
    s_ep0_stage    = EP0_DATA_OUT;
    EP0CON |= EPCON_OEPRDY;
}

static void build_vendor08_tx(void)
{
    uint8_t i;
    for (i = 0u; i < REPORT_VENDOR_TOTAL_LEN; i++) {
        s_ep0_tx_buf[i] = 0u;
    }
    s_ep0_tx_buf[0] = REPORT_ID_VENDOR;

    if (s_query_cmd == CMD08_GPL_READ_KEYMAP) {
        uint8_t start = s_query_arg;
        uint8_t count = 0u;
        s_ep0_tx_buf[1] = CMD08_GPL_READ_KEYMAP;
        s_ep0_tx_buf[2] = start;
        for (i = 0u; i < 7u; i++) {
            uint8_t slot = (uint8_t)(start + i);
            if (slot >= CHIMERA_KEYMAP_SLOTS) {
                break;
            }
            s_ep0_tx_buf[4u + i * 4u + 0u] = g_keymap[slot][0];
            s_ep0_tx_buf[4u + i * 4u + 1u] = g_keymap[slot][1];
            s_ep0_tx_buf[4u + i * 4u + 2u] = g_keymap[slot][2];
            s_ep0_tx_buf[4u + i * 4u + 3u] = g_keymap[slot][3];
            count++;
        }
        s_ep0_tx_buf[3] = count;
        s_query_cmd = 0u;
        return;
    }

    if (s_query_cmd == CMD08_GPL_GET_KEEPAWAKE) {
        s_ep0_tx_buf[1]  = CMD08_GPL_GET_KEEPAWAKE;
        s_ep0_tx_buf[2]  = g_ka_cfg.flags;
        s_ep0_tx_buf[3]  = (uint8_t)(g_ka_cfg.mouse_interval_sec & 0xFFu);
        s_ep0_tx_buf[4]  = (uint8_t)(g_ka_cfg.mouse_interval_sec >> 8);
        s_ep0_tx_buf[5]  = g_ka_cfg.mouse_step_px;
        s_ep0_tx_buf[6]  = g_ka_cfg.mouse_led_zone;
        s_ep0_tx_buf[7]  = g_ka_cfg.mouse_led_r;
        s_ep0_tx_buf[8]  = g_ka_cfg.mouse_led_g;
        s_ep0_tx_buf[9]  = g_ka_cfg.mouse_led_b;
        s_ep0_tx_buf[10] = (uint8_t)(g_ka_cfg.numlock_interval_sec & 0xFFu);
        s_ep0_tx_buf[11] = (uint8_t)(g_ka_cfg.numlock_interval_sec >> 8);
        s_ep0_tx_buf[12] = g_ka_cfg.numlock_led_zone;
        s_ep0_tx_buf[13] = g_ka_cfg.numlock_led_r;
        s_ep0_tx_buf[14] = g_ka_cfg.numlock_led_g;
        s_ep0_tx_buf[15] = g_ka_cfg.numlock_led_b;
        s_ep0_tx_buf[16] = (uint8_t)(g_ka_mouse_cd_sec & 0xFFu);
        s_ep0_tx_buf[17] = (uint8_t)(g_ka_mouse_cd_sec >> 8);
        s_ep0_tx_buf[18] = (uint8_t)(g_ka_numlock_cd_sec & 0xFFu);
        s_ep0_tx_buf[19] = (uint8_t)(g_ka_numlock_cd_sec >> 8);
        s_ep0_tx_buf[20] = g_ka_anim_bits;
        s_ep0_tx_buf[21] = (uint8_t)(g_ka_cfg.mouse_step_px >> 8);
        s_ep0_tx_buf[22] = g_nvm_save_gen;
        s_ep0_tx_buf[23] = g_nvm_dirty;
        s_query_cmd = 0u;
        return;
    }

    if (s_query_cmd == CMD08_GPL_READ_ZONES) {
        uint8_t start = s_query_arg;
        uint8_t count = 0u;
        s_ep0_tx_buf[1] = CMD08_GPL_READ_ZONES;
        s_ep0_tx_buf[2] = start;
        for (i = 0u; i < 9u; i++) {
            uint8_t z = (uint8_t)(start + i);
            if (z >= CHIMERA_RGB_ZONES) {
                break;
            }
            s_ep0_tx_buf[4u + i * 3u + 0u] = g_zone_r[z];
            s_ep0_tx_buf[4u + i * 3u + 1u] = g_zone_g[z];
            s_ep0_tx_buf[4u + i * 3u + 2u] = g_zone_b[z];
            count++;
        }
        s_ep0_tx_buf[3] = count;
        s_query_cmd = 0u;
        return;
    }

    /* Default GET_REPORT(0x08): Stock-compatible Chimera KM7 ID + GPLv3 live status */
    s_ep0_tx_buf[1]  = CHIMERA_SIG_BYTE1;
    s_ep0_tx_buf[2]  = CHIMERA_SIG_BYTE2;
    s_ep0_tx_buf[3]  = CHIMERA_RGB_ZONES;
    s_ep0_tx_buf[4]  = CHIMERA_FW_VER_MAJOR;
    s_ep0_tx_buf[5]  = CHIMERA_FW_VER_MINOR;
    s_ep0_tx_buf[6]  = g_rgb_cfg.mode;
    s_ep0_tx_buf[7]  = g_rgb_cfg.brightness;
    s_ep0_tx_buf[8]  = g_rgb_cfg.speed;
    s_ep0_tx_buf[9]  = g_rgb_cfg.color_idx;
    s_ep0_tx_buf[10] = g_rgb_cfg.static_r;
    s_ep0_tx_buf[11] = g_rgb_cfg.static_g;
    s_ep0_tx_buf[12] = g_rgb_cfg.static_b;
    s_ep0_tx_buf[13] = (uint8_t)(g_status_flags | STATUS_FLAG_GPL_FIRMWARE |
                                 (g_rgb_cfg.muted ? STATUS_FLAG_LED_MUTED : 0u) |
                                 (g_nvm_dirty ? STATUS_FLAG_NVM_DIRTY : 0u));
    s_ep0_tx_buf[14] = 'G';
    s_ep0_tx_buf[15] = 'P';
    s_ep0_tx_buf[16] = 'L';
    s_ep0_tx_buf[17] = 'v';
    s_ep0_tx_buf[18] = '3';
    s_ep0_tx_buf[19] = g_nvm_save_gen;
    s_ep0_tx_buf[20] = g_nvm_dirty;
    s_ep0_tx_buf[21] = g_rgb_edit_zone;
}

static void handle_vendor08_rx(void)
{
    uint8_t cmd = s_ep0_rx_buf[1];
    uint8_t i;

    if (s_ep0_rx_buf[0] != REPORT_ID_VENDOR) {
        return;
    }

    /* 1. Stock / HYTE Nexus software mode switch: [0x08, 0x09, 0xF9, 0=SW/1=HW] */
    if (cmd == CMD08_STOCK_SW_MODE && s_ep0_rx_buf[2] == CMD08_STOCK_SW_SUB) {
        if (s_ep0_rx_buf[3] == 0u) {
            g_rgb_cfg.mode  = RGB_MODE_CUSTOM;
            g_rgb_cfg.muted = 0u;
        } else {
            g_rgb_cfg.mode  = RGB_MODE_WAVE;
        }
        nvm_mark_dirty(NVM_DIRTY_SETTINGS);
        g_usb_rgb_dirty = 1u;
        return;
    }

    /* 2. Stock / HYTE Nexus 3-packet 24-zone RGB stream: [0x08, 0x08, 0xF8, pkt(1..3), 0, 0, RGB...] */
    if (cmd == CMD08_STOCK_ZONE_STREAM && s_ep0_rx_buf[2] == CMD08_STOCK_ZONE_SUB) {
        uint8_t pkt = s_ep0_rx_buf[3];
        uint8_t base_z, cnt;
        if (pkt == 1u) {
            base_z = 0u;
            cnt    = 9u;
        } else if (pkt == 2u) {
            base_z = 9u;
            cnt    = 9u;
        } else if (pkt == 3u) {
            base_z = 18u;
            cnt    = 6u;
        } else {
            return;
        }
        g_rgb_cfg.mode  = RGB_MODE_CUSTOM;
        g_rgb_cfg.muted = 0u;
        for (i = 0u; i < cnt; i++) {
            uint8_t z   = (uint8_t)(base_z + i);
            uint8_t off = (uint8_t)(6u + i * 3u);
            g_custom_r[z] = s_ep0_rx_buf[off + 0u];
            g_custom_g[z] = s_ep0_rx_buf[off + 1u];
            g_custom_b[z] = s_ep0_rx_buf[off + 2u];
        }
        nvm_mark_dirty((uint8_t)(NVM_DIRTY_SETTINGS | NVM_DIRTY_ZONES));
        g_usb_rgb_dirty = 1u;
        if (pkt == 3u) {
            g_usb_rgb_flush_now = 1u;
        }
        return;
    }

    /* 3. Stock register write compatibility: [0x08, 0x0D, reg, val] */
    if (cmd == CMD08_STOCK_REG_WRITE) {
        uint8_t reg = s_ep0_rx_buf[2];
        uint8_t val = s_ep0_rx_buf[3];
        if (reg == 0x0Cu && val < RGB_MODE_COUNT) {
            g_rgb_cfg.mode = val;
        } else if (reg == 0x0Bu && val < RGB_PRESET_COLORS) {
            g_rgb_cfg.color_idx = val;
        }
        nvm_mark_dirty(NVM_DIRTY_SETTINGS);
        g_usb_rgb_dirty = 1u;
        return;
    }

    /* 4. GPLv3 Set RGB Effect/Color/Brightness/Speed: [0x08, 0xA0, mode, br, spd, r, g, b, cidx, save] */
    if (cmd == CMD08_GPL_SET_RGB) {
        if (s_ep0_rx_buf[2] < RGB_MODE_COUNT) {
            g_rgb_cfg.mode = s_ep0_rx_buf[2];
        }
        if (s_ep0_rx_buf[3] <= RGB_MAX_BRIGHTNESS) {
            g_rgb_cfg.brightness = s_ep0_rx_buf[3];
        }
        if (s_ep0_rx_buf[4] <= RGB_MAX_SPEED) {
            g_rgb_cfg.speed = s_ep0_rx_buf[4];
        }
        g_rgb_cfg.static_r = s_ep0_rx_buf[5];
        g_rgb_cfg.static_g = s_ep0_rx_buf[6];
        g_rgb_cfg.static_b = s_ep0_rx_buf[7];
        if (s_ep0_rx_buf[8] < RGB_PRESET_COLORS) {
            g_rgb_cfg.color_idx = s_ep0_rx_buf[8];
        }
        g_rgb_cfg.muted = 0u;
        nvm_mark_dirty(NVM_DIRTY_SETTINGS);
        g_usb_rgb_dirty = 1u;
        g_usb_rgb_flush_now = 1u;
        if (s_ep0_rx_buf[9]) {
            g_usb_flash_op = 1u;
        }
        return;
    }

    /* 5. GPLv3 Set Single Zone (or 0xFF = All 24 Zones): [0x08, 0xA1, zone, r, g, b, flush] */
    if (cmd == CMD08_GPL_SET_ZONE) {
        uint8_t z = s_ep0_rx_buf[2];
        g_rgb_cfg.mode  = RGB_MODE_CUSTOM;
        g_rgb_cfg.muted = 0u;
        if (z == 0xFFu) {
            for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
                g_custom_r[i] = s_ep0_rx_buf[3];
                g_custom_g[i] = s_ep0_rx_buf[4];
                g_custom_b[i] = s_ep0_rx_buf[5];
            }
        } else if (z < CHIMERA_RGB_ZONES) {
            g_custom_r[z] = s_ep0_rx_buf[3];
            g_custom_g[z] = s_ep0_rx_buf[4];
            g_custom_b[z] = s_ep0_rx_buf[5];
        }
        nvm_mark_dirty((uint8_t)(NVM_DIRTY_SETTINGS | NVM_DIRTY_ZONES));
        g_usb_rgb_dirty = 1u;
        if (s_ep0_rx_buf[6]) {
            g_usb_rgb_flush_now = 1u;
        }
        return;
    }

    /* 6. GPLv3 Latch Zone Read Window: [0x08, 0xA2, start_zone] */
    if (cmd == CMD08_GPL_READ_ZONES) {
        s_query_cmd = CMD08_GPL_READ_ZONES;
        s_query_arg = s_ep0_rx_buf[2];
        return;
    }

    /* 6b. GPLv3 Set Win-Lock / WASD-Swap / RGB Mute / Edit Zone: [0x08, 0xA3, win_lock, wasd_swap, muted, edit_zone, save] */
    if (cmd == CMD08_GPL_SET_LOCKS) {
        if (s_ep0_rx_buf[2]) {
            g_status_flags |= STATUS_FLAG_WIN_LOCK;
        } else {
            g_status_flags &= (uint8_t)~STATUS_FLAG_WIN_LOCK;
        }
        if (s_ep0_rx_buf[3]) {
            g_status_flags |= STATUS_FLAG_WASD_SWAP;
        } else {
            g_status_flags &= (uint8_t)~STATUS_FLAG_WASD_SWAP;
        }
        g_rgb_cfg.muted = s_ep0_rx_buf[4] ? 1u : 0u;
        if (s_ep0_rx_buf[5] < CHIMERA_RGB_ZONES) {
            g_rgb_edit_zone = s_ep0_rx_buf[5];
        }
        nvm_mark_dirty(NVM_DIRTY_SETTINGS);
        g_usb_rgb_dirty     = 1u;
        g_usb_rgb_flush_now = 1u;
        if (s_ep0_rx_buf[6]) {
            g_usb_flash_op = 1u;
        }
        return;
    }

    /* 7. GPLv3 Latch Keymap Read Window: [0x08, 0xB0, start_slot] */
    if (cmd == CMD08_GPL_READ_KEYMAP) {
        s_query_cmd = CMD08_GPL_READ_KEYMAP;
        s_query_arg = s_ep0_rx_buf[2];
        return;
    }

    /* 8. GPLv3 Live Keymap Slot Update: [0x08, 0xB1, slot, flags, mod, hid, aux] */
    if (cmd == CMD08_GPL_WRITE_KEY) {
        uint8_t slot = s_ep0_rx_buf[2];
        if (slot < CHIMERA_KEYMAP_SLOTS && slot != CHIMERA_SLOT_FN) {
            g_keymap[slot][0] = s_ep0_rx_buf[3];
            g_keymap[slot][1] = s_ep0_rx_buf[4];
            g_keymap[slot][2] = s_ep0_rx_buf[5];
            g_keymap[slot][3] = s_ep0_rx_buf[6];
            nvm_mark_dirty(NVM_DIRTY_KEYMAP);
        }
        return;
    }

    /* 9. GPLv3 Explicit EEPROM Save / Factory Reset / Reload: [0x08, 0xB2, action(1=save,2=reset,3=reload), save_after_reset] */
    if (cmd == CMD08_GPL_FLASH_OP) {
        if (s_ep0_rx_buf[2] == FLASH_OP_SAVE_ALL) {
            g_usb_flash_op = 1u;
        } else if (s_ep0_rx_buf[2] == FLASH_OP_RESET_DEFAULTS) {
            g_usb_flash_op = s_ep0_rx_buf[3] ? 3u : 2u;
        } else if (s_ep0_rx_buf[2] == FLASH_OP_RELOAD_EEPROM) {
            g_usb_flash_op = 4u;
        }
        return;
    }

    /* 10. GPLv3 Configure Keep-Awake (Mouse Jiggler 1..1000px + Demo + Auto Num Lock + LEDs) */
    if (cmd == CMD08_GPL_SET_KEEPAWAKE) {
        g_ka_cfg.flags                = (uint8_t)(s_ep0_rx_buf[2] & 0x07u);
        g_ka_cfg.mouse_interval_sec   = (uint16_t)s_ep0_rx_buf[3] | ((uint16_t)s_ep0_rx_buf[4] << 8);
        g_ka_cfg.mouse_step_px        = (uint16_t)s_ep0_rx_buf[5] | ((uint16_t)s_ep0_rx_buf[21] << 8);
        g_ka_cfg.mouse_led_zone       = s_ep0_rx_buf[6];
        g_ka_cfg.mouse_led_r          = s_ep0_rx_buf[7];
        g_ka_cfg.mouse_led_g          = s_ep0_rx_buf[8];
        g_ka_cfg.mouse_led_b          = s_ep0_rx_buf[9];
        g_ka_cfg.numlock_interval_sec = (uint16_t)s_ep0_rx_buf[10] | ((uint16_t)s_ep0_rx_buf[11] << 8);
        g_ka_cfg.numlock_led_zone     = s_ep0_rx_buf[12];
        g_ka_cfg.numlock_led_r        = s_ep0_rx_buf[13];
        g_ka_cfg.numlock_led_g        = s_ep0_rx_buf[14];
        g_ka_cfg.numlock_led_b        = s_ep0_rx_buf[15];
        nvm_mark_dirty(NVM_DIRTY_SETTINGS);
        g_usb_ka_cfg_updated          = 1u;
        if (s_ep0_rx_buf[16]) {
            g_usb_flash_op = 1u;
        }
        return;
    }

    /* 11. GPLv3 Latch Keep-Awake Status Readback */
    if (cmd == CMD08_GPL_GET_KEEPAWAKE) {
        s_query_cmd = CMD08_GPL_GET_KEEPAWAKE;
        return;
    }

    /* 12. GPLv3 Trigger Immediate Keep-Awake Demo / Mouse Pulse / Num Lock Flash */
    if (cmd == CMD08_GPL_TRIGGER_KA) {
        g_ka_trigger_req = s_ep0_rx_buf[2];
        return;
    }
}

static void handle_setup_packet(void)
{
    uint8_t bmReq  = EP0_OUT_BUF[0];
    uint8_t bReq   = EP0_OUT_BUF[1];
    uint8_t wValL  = EP0_OUT_BUF[2];
    uint8_t wValH  = EP0_OUT_BUF[3];
    uint8_t wIdxL  = EP0_OUT_BUF[4];
    uint16_t wLen  = (uint16_t)EP0_OUT_BUF[6] | ((uint16_t)EP0_OUT_BUF[7] << 8);
    uint8_t req_type = (uint8_t)(bmReq & 0x60u);
    uint8_t recip    = (uint8_t)(bmReq & 0x1Fu);
    uint8_t dir_in   = (uint8_t)(bmReq & 0x80u);

    if (req_type == 0x00u) {
        /* Standard USB Requests */
        switch (bReq) {
        case 0x00u: /* GET_STATUS */
            if (dir_in) {
                s_ep0_tx_buf[0] = 0u;
                s_ep0_tx_buf[1] = 0u;
                if (recip == 0x02u) {
                    if (wIdxL == 0x81u && (EP1CON & EPCON_IEPSTL)) {
                        s_ep0_tx_buf[0] = 1u;
                    } else if (wIdxL == 0x82u && (EP2CON & EPCON_IEPSTL)) {
                        s_ep0_tx_buf[0] = 1u;
                    }
                }
                ep0_start_in_xdata(2u, wLen);
                return;
            }
            break;

        case 0x01u: /* CLEAR_FEATURE */
            if (!dir_in) {
                if (recip == 0x02u && wValL == 0u) {
                    if (wIdxL == 0x81u) {
                        EP1CON &= (uint8_t)~(EPCON_IEPSTL | EPCON_IEPDTG);
                    } else if (wIdxL == 0x82u) {
                        EP2CON &= (uint8_t)~(EPCON_IEPSTL | EPCON_IEPDTG);
                    }
                }
                ep0_ack_status_in();
                return;
            }
            break;

        case 0x03u: /* SET_FEATURE */
            if (!dir_in) {
                if (recip == 0x02u && wValL == 0u) {
                    if (wIdxL == 0x81u) {
                        EP1CON |= EPCON_IEPSTL;
                    } else if (wIdxL == 0x82u) {
                        EP2CON |= EPCON_IEPSTL;
                    }
                }
                ep0_ack_status_in();
                return;
            }
            break;

        case 0x05u: /* SET_ADDRESS (deferred until Status IN completes!) */
            if (!dir_in && recip == 0x00u) {
                s_pending_addr = (uint8_t)(wValL & 0x7Fu);
                s_addr_pending = 1u;
                ep0_ack_status_in();
                return;
            }
            break;

        case 0x06u: /* GET_DESCRIPTOR */
            if (dir_in) {
                if (wValH == 0x01u) {
                    ep0_start_in_code(k_dev_desc, sizeof(k_dev_desc), wLen);
                    return;
                }
                if (wValH == 0x02u) {
                    ep0_start_in_code(k_cfg_desc, sizeof(k_cfg_desc), wLen);
                    return;
                }
                if (wValH == 0x03u) {
                    if (wValL == 0u) {
                        ep0_start_in_code(k_str0, sizeof(k_str0), wLen);
                        return;
                    }
                    if (wValL == 1u) {
                        ep0_start_in_code(k_str1, sizeof(k_str1), wLen);
                        return;
                    }
                    if (wValL == 2u) {
                        ep0_start_in_code(k_str2, sizeof(k_str2), wLen);
                        return;
                    }
                    if (wValL == 3u) {
                        ep0_start_in_code(k_str3, sizeof(k_str3), wLen);
                        return;
                    }
                }
                if (wValH == 0x21u) { /* HID Descriptor */
                    if (wIdxL == 0u) {
                        ep0_start_in_code(&k_cfg_desc[18], 9u, wLen);
                        return;
                    }
                    if (wIdxL == 1u) {
                        ep0_start_in_code(&k_cfg_desc[43], 9u, wLen);
                        return;
                    }
                }
                if (wValH == 0x22u) { /* HID Report Descriptor */
                    if (wIdxL == 0u) {
                        ep0_start_in_code(k_hid_desc_if0, sizeof(k_hid_desc_if0), wLen);
                        return;
                    }
                    if (wIdxL == 1u) {
                        ep0_start_in_code(k_hid_desc_if1, sizeof(k_hid_desc_if1), wLen);
                        return;
                    }
                }
            }
            break;

        case 0x08u: /* GET_CONFIGURATION */
            if (dir_in && recip == 0x00u) {
                s_ep0_tx_buf[0] = g_usb_configured;
                ep0_start_in_xdata(1u, wLen);
                return;
            }
            break;

        case 0x09u: /* SET_CONFIGURATION */
            if (!dir_in && recip == 0x00u) {
                g_usb_configured = (wValL == 1u) ? 1u : 0u;
                EP1CON = 0u;
                EP2CON = 0u;
                ep0_ack_status_in();
                return;
            }
            break;

        case 0x0Au: /* GET_INTERFACE */
            if (dir_in && recip == 0x01u && wIdxL <= 1u) {
                s_ep0_tx_buf[0] = 0u;
                ep0_start_in_xdata(1u, wLen);
                return;
            }
            break;

        case 0x0Bu: /* SET_INTERFACE */
            if (!dir_in && recip == 0x01u && wIdxL <= 1u && wValL == 0u) {
                ep0_ack_status_in();
                return;
            }
            break;
        }
    } else if (req_type == 0x20u && recip == 0x01u) {
        /* HID Class Requests */
        switch (bReq) {
        case 0x01u: /* GET_REPORT */
            if (dir_in) {
                if (wIdxL == 0u && wValH == 0x01u) {
                    uint8_t i;
                    for (i = 0u; i < 8u; i++) {
                        s_ep0_tx_buf[i] = g_last_boot_report[i];
                    }
                    ep0_start_in_xdata(8u, wLen);
                    return;
                }
                if (wIdxL == 1u && wValH == 0x03u && wValL == REPORT_ID_ISP) {
                    uint8_t i;
                    s_ep0_tx_buf[0] = REPORT_ID_ISP;
                    for (i = 1u; i < REPORT_ISP_TOTAL_LEN; i++) {
                        s_ep0_tx_buf[i] = 0u;
                    }
                    ep0_start_in_xdata(REPORT_ISP_TOTAL_LEN, wLen);
                    return;
                }
                if (wIdxL == 1u && wValH == 0x03u && wValL == REPORT_ID_VENDOR) {
                    build_vendor08_tx();
                    ep0_start_in_xdata(REPORT_VENDOR_TOTAL_LEN, wLen);
                    return;
                }
            }
            break;

        case 0x09u: /* SET_REPORT */
            if (!dir_in) {
                if (wIdxL == 0u && (wValH == 0x02u || wLen == 1u)) {
                    ep0_start_out(OUT_TARGET_LED, wLen);
                    return;
                }
                if (wIdxL == 1u && wValH == 0x03u && wValL == REPORT_ID_ISP) {
                    ep0_start_out(OUT_TARGET_ISP05, wLen);
                    return;
                }
                if (wIdxL == 1u && wValH == 0x03u && wValL == REPORT_ID_VENDOR) {
                    ep0_start_out(OUT_TARGET_VEND08, wLen);
                    return;
                }
            }
            break;

        case 0x02u: /* GET_IDLE */
            if (dir_in) {
                s_ep0_tx_buf[0] = s_idle_rate;
                ep0_start_in_xdata(1u, wLen);
                return;
            }
            break;

        case 0x0Au: /* SET_IDLE */
            if (!dir_in) {
                s_idle_rate = wValH;
                ep0_ack_status_in();
                return;
            }
            break;

        case 0x03u: /* GET_PROTOCOL */
            if (dir_in) {
                s_ep0_tx_buf[0] = g_usb_boot_protocol ? 0u : 1u;
                ep0_start_in_xdata(1u, wLen);
                return;
            }
            break;

        case 0x0Bu: /* SET_PROTOCOL */
            if (!dir_in) {
                if (wIdxL == 0u) {
                    g_usb_boot_protocol = (wValL == 0u) ? 1u : 0u;
                }
                ep0_ack_status_in();
                return;
            }
            break;
        }
    }

    ep0_stall();
}

static void reset_usb_hw_and_state(void)
{
    g_usb_configured    = 0u;
    g_usb_boot_protocol = 0u;
    s_ep0_stage         = EP0_IDLE;
    s_pending_addr      = 0u;
    s_addr_pending      = 0u;
    s_isp_after_ack     = 0u;
    s_out_target        = OUT_TARGET_NONE;
    s_query_cmd         = 0u;

    USBADDR = 0u;
    USBIF1  = 0u;
    USBIF2  = 0u;
    USBIE1  = (uint8_t)(USBIF1_USBRST | USBIF1_SUSP | USBIF1_RESM |
                        USBIF1_SOF | USBIF1_SETUP | USBIF1_OVER);
    USBIE2  = (uint8_t)(USBIF2_OEP0 | USBIF2_IEP0);
    USBCON  = (uint8_t)(USBCON_ENUSB | USBCON_SW1CON);
    EP0CON  = EPCON_OEPRDY;
    EP1CON  = 0u;
    EP2CON  = 0u;
}

void usb_init(void)
{
    uint8_t i;
    g_usb_leds          = 0u;
    g_usb_isp_requested = 0u;
    g_usb_rgb_dirty      = 0u;
    g_usb_rgb_flush_now  = 0u;
    g_usb_ka_cfg_updated = 0u;
    g_usb_flash_op       = 0u;
    for (i = 0u; i < 8u; i++) {
        g_last_boot_report[i] = 0u;
    }

    reset_usb_hw_and_state();
    IPH1 |= IEN1_EUSB;
    IPL1 |= IEN1_EUSB;
    IEN1 |= IEN1_EUSB;
}

void usb_isr(void) __interrupt(INT_VEC_USB)
{
    uint8_t if1 = USBIF1;
    uint8_t if2;

    if (if1 & (uint8_t)(USBIF1_USBRST | USBIF1_PUP)) {
        USBIF1 &= (uint8_t)~(USBIF1_USBRST | USBIF1_PUP);
        USBCON |= USBCON_SWRST;
        __asm
            nop
            nop
            nop
            nop
            nop
            nop
        __endasm;
        USBCON &= (uint8_t)~USBCON_SWRST;
        reset_usb_hw_and_state();
        return;
    }

    if (if1 & USBIF1_SOF) {
        USBIF1 &= (uint8_t)~USBIF1_SOF;
    }
    if (if1 & USBIF1_RESM) {
        USBIF1 &= (uint8_t)~USBIF1_RESM;
    }
    if (if1 & USBIF1_SUSP) {
        USBIF1 &= (uint8_t)~USBIF1_SUSP;
    }

    if (if1 & USBIF1_SETUP) {
        /* Complete any prior Status IN before starting new SETUP */
        if ((USBIF2 & USBIF2_IEP0) && s_ep0_stage == EP0_STATUS_IN) {
            if (s_addr_pending) {
                s_addr_pending = 0u;
                USBADDR = s_pending_addr;
            }
            if (s_isp_after_ack) {
                s_isp_after_ack = 0u;
                g_usb_isp_requested = 1u;
            }
        }
        USBIF1 &= (uint8_t)~(USBIF1_SETUP | USBIF1_OVER | USBIF1_OW);
        USBIF2 &= (uint8_t)~(USBIF2_IEP0 | USBIF2_OEP0);
        s_ep0_stage     = EP0_IDLE;
        s_addr_pending  = 0u;
        s_isp_after_ack = 0u;
        handle_setup_packet();
    }

    if2 = USBIF2;

    if (if2 & USBIF2_OEP0) {
        USBIF2 &= (uint8_t)~USBIF2_OEP0;
        if (s_ep0_stage == EP0_DATA_OUT) {
            uint8_t cnt = (uint8_t)(OEP0CNT & 0x0Fu);
            uint8_t i;
            for (i = 0u; i < cnt; i++) {
                if ((uint8_t)(s_out_got + i) < sizeof(s_ep0_rx_buf)) {
                    s_ep0_rx_buf[(uint8_t)(s_out_got + i)] = EP0_OUT_BUF[i];
                }
            }
            s_out_got = (uint8_t)(s_out_got + cnt);

            if (s_out_got >= s_out_expected || cnt < EP0_BUF_SIZE) {
                if (s_out_target == OUT_TARGET_LED && s_out_got >= 1u) {
                    g_usb_leds = s_ep0_rx_buf[0];
                } else if (s_out_target == OUT_TARGET_ISP05 && s_out_got >= 2u) {
                    if (s_ep0_rx_buf[0] == REPORT_ID_ISP &&
                        s_ep0_rx_buf[1] == ISP_CMD_ENTER_BOOTLOADER) {
                        s_isp_after_ack = 1u;
                    }
                } else if (s_out_target == OUT_TARGET_VEND08 && s_out_got >= 2u) {
                    handle_vendor08_rx();
                }
                s_out_target = OUT_TARGET_NONE;
                ep0_ack_status_in();
            } else {
                EP0CON |= EPCON_OEPRDY;
            }
        } else {
            s_ep0_stage = EP0_IDLE;
            EP0CON |= EPCON_OEPRDY;
        }
    }

    if (if2 & USBIF2_IEP0) {
        USBIF2 &= (uint8_t)~USBIF2_IEP0;
        if (s_ep0_stage == EP0_DATA_IN) {
            ep0_send_next_chunk();
        } else if (s_ep0_stage == EP0_STATUS_IN) {
            s_ep0_stage = EP0_IDLE;
            if (s_addr_pending) {
                s_addr_pending = 0u;
                USBADDR = s_pending_addr;
            }
            if (s_isp_after_ack) {
                s_isp_after_ack = 0u;
                g_usb_isp_requested = 1u;
            }
        }
    }

    if (if2 & USBIF2_IEP1) {
        USBIF2 &= (uint8_t)~USBIF2_IEP1;
    }
    if (if2 & USBIF2_IEP2) {
        USBIF2 &= (uint8_t)~USBIF2_IEP2;
    }
}

void usb_send_boot_kbd(const __xdata uint8_t *report8)
{
    uint16_t wait_loops = 0u;
    uint8_t i;
    if (!g_usb_configured) {
        return;
    }
    while ((EP1CON & EPCON_IEPRDY) && wait_loops < 2500u) {
        wdt_kick();
        wait_loops++;
    }
    if (EP1CON & EPCON_IEPRDY) {
        return;
    }
    for (i = 0u; i < 8u; i++) {
        uint8_t b = report8[i];
        EP1_IN_BUF[i] = b;
        g_last_boot_report[i] = b;
    }
    IEP1CNT = (uint8_t)((IEP1CNT & 0xE0u) | 8u);
    EP1CON |= EPCON_IEPRDY;
}

void usb_send_ep2_report(const __xdata uint8_t *buf, uint8_t len)
{
    uint16_t wait_loops = 0u;
    uint8_t i;
    if (!g_usb_configured || len > EP2_BUF_SIZE) {
        return;
    }
    while ((EP2CON & EPCON_IEPRDY) && wait_loops < 2500u) {
        wdt_kick();
        wait_loops++;
    }
    if (EP2CON & EPCON_IEPRDY) {
        return;
    }
    for (i = 0u; i < len; i++) {
        EP2_IN_BUF[i] = buf[i];
    }
    IEP2CNT = (uint8_t)((IEP2CNT & 0x80u) | len);
    EP2CON |= EPCON_IEPRDY;
}
