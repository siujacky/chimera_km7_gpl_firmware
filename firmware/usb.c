/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * USB Composite HID Stack for iBUYPOWER Chimera KM7 (SH68F903A) — v2.4
 *
 * Interface 0 (EP1 IN 0x81, 8B,  1ms / 1000 Hz): 6KRO Boot Protocol Keyboard + 5 LEDs
 * Interface 1 (EP2 IN 0x82, 64B, 1ms / 1000 Hz):
 *   - Report ID 1: System Control (Power/Sleep/Wake)
 *   - Report ID 2: Consumer Control (16-bit multimedia usages)
 *   - Report ID 3: Generic Desktop Mouse (5B relative XY + wheel)
 *   - Report ID 5: 5-byte Vendor Feature Report (ISP jump [0x05, 0x75, ...])
 *   - Report ID 6: 8-bit Mods + 160-bit Bitmap NKRO Keyboard (22B)
 *   - Report ID 8: 32-byte Vendor Feature Report (RGB, Keymap, KeepAwake, Lock & 10 Macros)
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
#include "security.h"
#include "macro.h"
#include "typer.h"

volatile __data  uint8_t g_usb_configured;
volatile __data  uint8_t g_usb_boot_protocol;
volatile __data  uint8_t g_usb_leds;
volatile __data  uint8_t g_usb_isp_requested;
volatile __xdata uint8_t g_usb_rgb_flush_now;
volatile __xdata uint8_t g_usb_ka_cfg_updated;
volatile __xdata uint8_t g_usb_flash_op;
volatile __xdata uint8_t g_usb_reset_seen;
volatile __xdata uint8_t g_usb_macro_changed;
volatile __xdata uint8_t g_usb_locks_req;
volatile __data  uint8_t g_status_flags;

__xdata uint8_t g_last_boot_report[8];
static __xdata uint8_t s_zero_buf[22];
static __xdata uint8_t s_consumer_active;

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

/* Interface 1 HID Report Descriptor */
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
    /* Report ID 3: Generic Desktop Mouse */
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
    /* Report ID 6: 8-bit Modifiers + 160-bit Bitmap NKRO Keyboard (22 bytes) */
    0x05u, 0x01u, 0x09u, 0x06u, 0xA1u, 0x01u, 0x85u, 0x06u,
    0x05u, 0x07u, 0x19u, 0xE0u, 0x29u, 0xE7u,
    0x15u, 0x00u, 0x25u, 0x01u, 0x75u, 0x01u, 0x95u, 0x08u, 0x81u, 0x02u,
    0x05u, 0x07u, 0x19u, 0x00u, 0x29u, 0x9Fu,
    0x15u, 0x00u, 0x25u, 0x01u, 0x75u, 0x01u, 0x95u, 0xA0u, 0x81u, 0x02u, 0xC0u,
    /* Report ID 8: 32-byte Vendor Feature Report */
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
    0x53u, 0x02u,             /* bcdDevice 2.53 (Webcam-Calibrated Serpentine PCB LED Map in ROM) */
    1u, 2u, 3u,
    1u
};

/* USB Configuration Descriptor (59 bytes, bInterval = 1ms / 1000 Hz on EP1 & EP2) */
static const __code uint8_t k_cfg_desc[59] = {
    9u, 0x02u, 59u, 0u, 2u, 1u, 0u, 0xA0u, 250u,
    9u, 0x04u, 0u, 0u, 1u, 0x03u, 0x01u, 0x01u, 0u,
    9u, 0x21u, 0x11u, 0x01u, 0u, 1u, 0x22u, sizeof(k_hid_desc_if0), 0u,
    7u, 0x05u, 0x81u, 0x03u, 8u, 0u, 1u,
    9u, 0x04u, 1u, 0u, 1u, 0x03u, 0x00u, 0x00u, 0u,
    9u, 0x21u, 0x11u, 0x01u, 0u, 1u, 0x22u, (uint8_t)(sizeof(k_hid_desc_if1) & 0xFFu), (uint8_t)(sizeof(k_hid_desc_if1) >> 8),
    7u, 0x05u, 0x82u, 0x03u, EP2_BUF_SIZE, 0u, 1u
};

static const __code uint8_t k_str0[] = { 4u, 0x03u, 0x09u, 0x04u };
static const __code uint8_t k_str1[] = {
    22u, 0x03u, 'C',0,'h',0,'i',0,'m',0,'e',0,'r',0,'a',0,'G',0,'P',0,'L',0
};
static const __code uint8_t k_str2[] = {
    24u, 0x03u, 'C',0,'h',0,'i',0,'m',0,'e',0,'r',0,'a',0,' ',0,'K',0,'M',0,'7',0
};
static const __code uint8_t k_str3[] = {
    22u, 0x03u, 'G',0,'P',0,'L',0,'v',0,'3',0,'-',0,'9',0,'0',0,'3',0,'A',0
};

/* EP0 Control State Machine */
#define EP0_IDLE        0u
#define EP0_DATA_IN     1u
#define EP0_STATUS_OUT  2u
#define EP0_DATA_OUT    3u
#define EP0_STATUS_IN   4u

#define OUT_TARGET_NONE   0u
#define OUT_TARGET_LED    1u
#define OUT_TARGET_ISP05  2u
#define OUT_TARGET_VEND08 3u

static __xdata uint8_t  s_ep0_stage;
static __xdata uint8_t  s_pending_addr;
static __xdata uint8_t  s_addr_pending;
static __xdata uint8_t  s_isp_after_ack;
static __xdata uint8_t  s_idle_rate;

static const __code uint8_t * __xdata s_in_code_ptr;
static __xdata uint8_t  s_in_from_xdata;
static __xdata uint8_t  s_in_xdata_off;
static __xdata uint16_t s_in_left;
static __xdata uint8_t  s_in_exact_wlen;
static __xdata uint8_t  s_in_done;

static __xdata uint8_t  s_out_target;
static __xdata uint8_t  s_out_expected;
static __xdata uint8_t  s_out_got;

static __xdata uint8_t  s_ep0_rx_buf[36];
static __xdata uint8_t  s_ep0_tx_buf[36];

static __xdata uint8_t  s_query_cmd;
static __xdata uint8_t  s_query_arg;
static __xdata uint8_t  s_query_arg2;

static void ep0_arm_rx(void)
{
    USBIF1 &= (uint8_t)~USBIF1_OVER;
    EP0CON |= EPCON_OEPRDY;
}

static void ep0_stall(void)
{
    s_ep0_stage = EP0_IDLE;
    EP0CON |= (uint8_t)(EPCON_IEPSTL | EPCON_OEPSTL);
    ep0_arm_rx();
}

static void ep0_ack_status_in(void)
{
    /*
     * SH68F903A USB SIE hardware sequence (verified against OEM 0x42FA & ROM 0x7992):
     * Hold OEPRDY=0 (with OEPSTL=1) while STATUS_IN ZLP is in flight so an overlapping
     * packet during 720 us EA=0 WS2812B bit-bang cannot overwrite EP0_OUT_BUF; then
     * re-arm OEPRDY via ep0_arm_rx() as soon as USBIF2_IEP0 completes STATUS_IN.
     */
    s_ep0_stage = EP0_STATUS_IN;
    IEP0CNT &= 0xF0u;
    EP0CON |= (uint8_t)(EPCON_OEPSTL | EPCON_IEPRDY);
}

static void ep0_send_next_chunk(void)
{
    uint8_t n, i;
    if (s_in_done) {
        s_ep0_stage = EP0_STATUS_OUT;
        ep0_arm_rx();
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

static void ep0_start_in(uint8_t from_xdata, uint16_t len, uint16_t wlen)
{
    if (wlen == 0u) {
        ep0_ack_status_in();
        return;
    }
    if (len > wlen) {
        len = wlen;
    }
    s_in_from_xdata = from_xdata;
    s_in_xdata_off  = 0u;
    s_in_left       = len;
    s_in_exact_wlen = (len == wlen) ? 1u : 0u;
    s_in_done       = 0u;
    s_ep0_stage     = EP0_DATA_IN;
    ep0_arm_rx();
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
    ep0_arm_rx();
}

static void build_vendor08_tx(void)
{
    uint8_t i, slot, count;
    uint8_t qcmd = s_query_cmd;
    s_query_cmd  = 0u;

    for (i = 0u; i < REPORT_VENDOR_TOTAL_LEN; i++) {
        s_ep0_tx_buf[i] = 0u;
    }
    s_ep0_tx_buf[0] = REPORT_ID_VENDOR;

    if (qcmd == CMD08_GPL_READ_KEYMAP || qcmd == CMD08_GPL_READ_ZMAP) {
        __xdata uint8_t *dst = &s_ep0_tx_buf[4];
        slot  = s_query_arg;
        count = 0u;
        s_ep0_tx_buf[1] = qcmd;
        s_ep0_tx_buf[2] = slot;
        if (qcmd == CMD08_GPL_READ_ZMAP) {
            while (count < 28u && slot < CHIMERA_KEYMAP_SLOTS) {
                *dst++ = g_slot_to_zone[slot++];
                count++;
            }
        } else {
            while (count < 7u && slot < CHIMERA_KEYMAP_SLOTS) {
                const __xdata uint8_t *kp = g_keymap[slot++];
                *dst++ = kp[0];
                *dst++ = kp[1];
                *dst++ = kp[2];
                *dst++ = kp[3];
                count++;
            }
        }
        s_ep0_tx_buf[3] = count;
        return;
    }

    if (qcmd == CMD08_GPL_GET_KEEPAWAKE) {
        const __xdata uint8_t *ka_raw = (const __xdata uint8_t *)&g_ka_cfg;
        _Static_assert(sizeof(keepawake_cfg_t) == 15u, "keepawake_cfg_t must be 15 packed bytes");
        s_ep0_tx_buf[1] = CMD08_GPL_GET_KEEPAWAKE;
        for (i = 0u; i < 14u; i++) {
            s_ep0_tx_buf[2u + i] = ka_raw[(i < 4u) ? i : (uint8_t)(i + 1u)];
        }
        s_ep0_tx_buf[16] = (uint8_t)(g_ka_mouse_cd_sec & 0xFFu);
        s_ep0_tx_buf[17] = (uint8_t)(g_ka_mouse_cd_sec >> 8);
        s_ep0_tx_buf[18] = (uint8_t)(g_ka_numlock_cd_sec & 0xFFu);
        s_ep0_tx_buf[19] = (uint8_t)(g_ka_numlock_cd_sec >> 8);
        s_ep0_tx_buf[20] = g_ka_anim_bits;
        s_ep0_tx_buf[21] = ka_raw[4];
        s_ep0_tx_buf[22] = g_nvm_save_gen;
        s_ep0_tx_buf[23] = g_nvm_dirty;
        return;
    }

    if (qcmd == CMD08_GPL_READ_ZONES) {
        const __xdata uint8_t *rp = s_query_arg2 ? g_custom_r : g_zone_r;
        const __xdata uint8_t *gp = s_query_arg2 ? g_custom_g : g_zone_g;
        const __xdata uint8_t *bp = s_query_arg2 ? g_custom_b : g_zone_b;
        __xdata uint8_t *dst = &s_ep0_tx_buf[4];
        slot  = s_query_arg;
        count = 0u;
        s_ep0_tx_buf[1] = CMD08_GPL_READ_ZONES;
        s_ep0_tx_buf[2] = slot;
        while (count < 9u && slot < CHIMERA_RGB_ZONES) {
            *dst++ = rp[slot];
            *dst++ = gp[slot];
            *dst++ = bp[slot];
            slot++;
            count++;
        }
        s_ep0_tx_buf[3] = count;
        return;
    }

    if (qcmd == CMD08_GPL_GET_SECURITY) {
        const __xdata macro_slot_t *mp = g_macros;
        count = g_sec_rec_mode;
        if (count == 0u && g_macro_rec_state != 0u) {
            count = (uint8_t)(2u + g_macro_rec_state);
        }
        s_ep0_tx_buf[1] = CMD08_GPL_GET_SECURITY;
        s_ep0_tx_buf[2] = g_kbd_locked ? 1u : 0u;
        s_ep0_tx_buf[3] = g_sec_pwd_len;
        s_ep0_tx_buf[4] = g_sec_lock_slot;
        s_ep0_tx_buf[5] = g_sec_lock_use_fn ? 1u : 0u;
        s_ep0_tx_buf[6] = g_macro_used_count;
        s_ep0_tx_buf[7] = count;
        for (i = 0u; i < MACRO_SLOTS; i++, mp++) {
            s_ep0_tx_buf[8u + i]  = mp->trigger_kc;
            s_ep0_tx_buf[18u + i] = mp->len;
        }
        s_ep0_tx_buf[28] = g_typer_delay_ms;
        return;
    }

    if (qcmd == CMD08_GPL_READ_MACRO && !g_kbd_locked) {
        slot  = s_query_arg;
        count = 0u;
        s_ep0_tx_buf[1] = CMD08_GPL_READ_MACRO;
        s_ep0_tx_buf[2] = slot;
        s_ep0_tx_buf[3] = s_query_arg2;
        if (slot < MACRO_SLOTS) {
            const __xdata macro_slot_t *ms = &g_macros[slot];
            uint8_t tot = ms->len;
            s_ep0_tx_buf[4] = ms->trigger_kc;
            s_ep0_tx_buf[5] = tot;
            if (s_query_arg2 < tot) {
                count = (uint8_t)(tot - s_query_arg2);
                if (count > MACRO_CHUNK_MAX) {
                    count = MACRO_CHUNK_MAX;
                }
                for (i = 0u; i < count; i++) {
                    s_ep0_tx_buf[7u + i] = ms->text[(uint8_t)(s_query_arg2 + i)];
                }
            }
            s_ep0_tx_buf[6] = count;
        }
        return;
    }

    /* Default GET_REPORT(0x08): Stock-compatible Chimera KM7 ID + GPLv3 v2.5 telemetry */
    {
        static const __code uint8_t k_hdr5[5] = {
            CHIMERA_SIG_BYTE1, CHIMERA_SIG_BYTE2, CHIMERA_RGB_ZONES,
            CHIMERA_FW_VER_MAJOR, CHIMERA_FW_VER_MINOR
        };
        static const __code char k_tag5[5] = { 'G', 'P', 'L', 'v', '3' };
        uint8_t st_flags = g_status_flags;
        if (g_usb_locks_req & 0x80u) {
            st_flags = (uint8_t)((st_flags & (uint8_t)~(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP)) |
                                 (g_usb_locks_req & (uint8_t)(STATUS_FLAG_WIN_LOCK | STATUS_FLAG_WASD_SWAP)));
        }
        for (i = 0u; i < 5u; i++) {
            s_ep0_tx_buf[1u + i]  = k_hdr5[i];
            s_ep0_tx_buf[14u + i] = (uint8_t)k_tag5[i];
        }
        for (i = 0u; i < 7u; i++) {
            s_ep0_tx_buf[6u + i] = (&g_rgb_cfg.mode)[i];
        }
        s_ep0_tx_buf[13] = (uint8_t)(st_flags | STATUS_FLAG_GPL_FIRMWARE |
                                     (g_rgb_cfg.muted ? STATUS_FLAG_LED_MUTED : 0u) |
                                     (g_nvm_dirty ? STATUS_FLAG_NVM_DIRTY : 0u) |
                                     (g_kbd_locked ? STATUS_FLAG_KBD_LOCKED : 0u));
        s_ep0_tx_buf[19] = g_nvm_save_gen;
        s_ep0_tx_buf[20] = g_nvm_dirty;
        s_ep0_tx_buf[21] = g_rgb_edit_zone;
        s_ep0_tx_buf[22] = g_sec_lock_slot;
        s_ep0_tx_buf[23] = g_sec_pwd_len;
        s_ep0_tx_buf[24] = g_macro_used_count;
        s_ep0_tx_buf[25] = g_sec_lock_use_fn ? 1u : 0u;
        s_ep0_tx_buf[26] = g_typer_delay_ms;
        s_ep0_tx_buf[27] = CHIMERA_FW_VER_PATCH;
    }
}

/*
 * Synchronous EP0 SET_REPORT(0x08) handler executed BEFORE ep0_ack_status_in()
 * so USB hardware flow-control guarantees zero back-to-back packet races,
 * using static __xdata locals so ISR DSEG cost is ZERO bytes!
 */
static void handle_vendor08_rx_isr(void)
{
    static __xdata uint8_t cmd, i, sub, idx, off, tk, tot, cnt, z, end_z;

    if (s_ep0_rx_buf[0] != REPORT_ID_VENDOR) {
        return;
    }
    cmd = s_ep0_rx_buf[1];

    if (cmd == CMD08_GPL_READ_ZONES || cmd == CMD08_GPL_READ_ZMAP ||
        cmd == CMD08_GPL_READ_KEYMAP || cmd == CMD08_GPL_GET_KEEPAWAKE ||
        cmd == CMD08_GPL_GET_SECURITY) {
        s_query_cmd  = cmd;
        s_query_arg  = s_ep0_rx_buf[2];
        s_query_arg2 = s_ep0_rx_buf[3];
        return;
    }
    if (cmd == CMD08_GPL_READ_MACRO) {
        if (!g_kbd_locked) {
            s_query_cmd  = CMD08_GPL_READ_MACRO;
            s_query_arg  = s_ep0_rx_buf[2];
            s_query_arg2 = s_ep0_rx_buf[3];
        }
        return;
    }
    if (g_kbd_locked) {
        return;
    }

    if (cmd == CMD08_STOCK_SW_MODE && s_ep0_rx_buf[2] == CMD08_STOCK_SW_SUB) {
        g_rgb_cfg.mode = (s_ep0_rx_buf[3] == 0u) ? RGB_MODE_CUSTOM : RGB_MODE_WAVE;
        if (s_ep0_rx_buf[3] == 0u) {
            g_rgb_cfg.muted = 0u;
        }
        goto mark_rgb_dirty;
    }

    if (cmd == CMD08_STOCK_ZONE_STREAM && s_ep0_rx_buf[2] == CMD08_STOCK_ZONE_SUB) {
        sub = s_ep0_rx_buf[3];
        if      (sub == 1u) { z = 0u;  end_z = 9u; }
        else if (sub == 2u) { z = 9u;  end_z = 18u; }
        else if (sub == 3u) { z = 18u; end_z = 24u; }
        else { return; }
        g_rgb_cfg.mode  = RGB_MODE_CUSTOM;
        g_rgb_cfg.muted = 0u;
        off = 6u;
        while (z < end_z) {
            g_custom_r[z] = s_ep0_rx_buf[off];
            g_custom_g[z] = s_ep0_rx_buf[(uint8_t)(off + 1u)];
            g_custom_b[z] = s_ep0_rx_buf[(uint8_t)(off + 2u)];
            off = (uint8_t)(off + 3u);
            z++;
        }
        g_nvm_dirty |= NVM_DIRTY_ZONES;
        if (sub == 3u) {
            goto mark_rgb_flush;
        }
        goto mark_rgb_dirty;
    }

    if (cmd == CMD08_STOCK_REG_WRITE) {
        if (s_ep0_rx_buf[2] == 0x0Cu && s_ep0_rx_buf[3] < RGB_MODE_COUNT) {
            g_rgb_cfg.mode = s_ep0_rx_buf[3];
        } else if (s_ep0_rx_buf[2] == 0x0Bu && s_ep0_rx_buf[3] < RGB_PRESET_COLORS) {
            g_rgb_cfg.color_idx = s_ep0_rx_buf[3];
        }
        goto mark_rgb_dirty;
    }

    if (cmd == CMD08_GPL_SET_RGB) {
        if (s_ep0_rx_buf[2] < RGB_MODE_COUNT)      { g_rgb_cfg.mode       = s_ep0_rx_buf[2]; }
        if (s_ep0_rx_buf[3] <= RGB_MAX_BRIGHTNESS) { g_rgb_cfg.brightness = s_ep0_rx_buf[3]; }
        if (s_ep0_rx_buf[4] <= RGB_MAX_SPEED)      { g_rgb_cfg.speed      = s_ep0_rx_buf[4]; }
        g_rgb_cfg.static_r = s_ep0_rx_buf[5];
        g_rgb_cfg.static_g = s_ep0_rx_buf[6];
        g_rgb_cfg.static_b = s_ep0_rx_buf[7];
        if (s_ep0_rx_buf[8] < RGB_PRESET_COLORS)   { g_rgb_cfg.color_idx  = s_ep0_rx_buf[8]; }
        g_rgb_cfg.muted = 0u;
        if (s_ep0_rx_buf[9]) { g_usb_flash_op = 1u; }
        goto mark_rgb_flush;
    }

    if (cmd == CMD08_GPL_SET_ZONE) {
        z   = s_ep0_rx_buf[2];
        sub = s_ep0_rx_buf[6];
        if (sub >= SET_ZONE_FLUSH_SPOTLIGHT) {
            g_spot_frames = (sub == SET_ZONE_FLUSH_SPOTLIGHT && (z < CHIMERA_RGB_ZONES || z == 0xFFu)) ? 0xFFu : 0u;
            g_spot_zone   = z;
            g_spot_r      = s_ep0_rx_buf[3];
            g_spot_g      = s_ep0_rx_buf[4];
            g_spot_b      = s_ep0_rx_buf[5];
            g_usb_rgb_flush_now = 1u;
            g_rgb_dirty         = 1u;
            return;
        }
        g_rgb_cfg.mode  = RGB_MODE_CUSTOM;
        g_rgb_cfg.muted = 0u;
        for (i = 0u; i < CHIMERA_RGB_ZONES; i++) {
            if (z == 0xFFu || z == i) {
                g_custom_r[i] = s_ep0_rx_buf[3];
                g_custom_g[i] = s_ep0_rx_buf[4];
                g_custom_b[i] = s_ep0_rx_buf[5];
            }
        }
        g_nvm_dirty |= NVM_DIRTY_ZONES;
        if (sub) {
            goto mark_rgb_flush;
        }
        goto mark_rgb_dirty;
    }

    if (cmd == CMD08_GPL_SET_LOCKS) {
        g_usb_locks_req = (uint8_t)(0x80u |
                                    (s_ep0_rx_buf[2] ? STATUS_FLAG_WIN_LOCK : 0u) |
                                    (s_ep0_rx_buf[3] ? STATUS_FLAG_WASD_SWAP : 0u));
        g_rgb_cfg.muted = s_ep0_rx_buf[4] ? 1u : 0u;
        if (s_ep0_rx_buf[5] < CHIMERA_RGB_ZONES) {
            g_rgb_edit_zone = s_ep0_rx_buf[5];
        }
        if (s_ep0_rx_buf[6]) { g_usb_flash_op = 1u; }
        goto mark_rgb_flush;
    }

    if (cmd == CMD08_GPL_WRITE_ZMAP) {
        off = s_ep0_rx_buf[2];
        cnt = s_ep0_rx_buf[3];
        if (cnt > 0u && cnt <= 28u && (uint16_t)off + (uint16_t)cnt <= CHIMERA_KEYMAP_SLOTS) {
            for (i = 0u; i < cnt; i++) {
                z = s_ep0_rx_buf[5u + i];
                if (z < CHIMERA_RGB_ZONES) {
                    g_slot_to_zone[(uint8_t)(off + i)] = z;
                }
            }
            g_nvm_dirty |= NVM_DIRTY_ZONES;
            if (s_ep0_rx_buf[4]) {
                g_usb_flash_op = 1u;
            }
        }
        return;
    }

    if (cmd == CMD08_GPL_WRITE_KEY) {
        idx = s_ep0_rx_buf[2];
        if (idx < CHIMERA_KEYMAP_SLOTS && idx != CHIMERA_SLOT_FN) {
            sub = s_ep0_rx_buf[7];
            if (sub == 0u) {
                sub = KEY_LAYER_BASE;
            }
            if (sub & KEY_LAYER_FN) {
                tk  = s_ep0_rx_buf[3];
                tot = s_ep0_rx_buf[6];
                if (tk == 0xFFu ||
                    (tk == FN_ATTR_CONSUMER && (tot == 0u || tot > FN_CONSUMER_MAX))) {
                    return;
                }
                if (tk == FN_ATTR_NONE) {
                    tot = 0u;
                }
                g_keymap[idx][0] = tk;
                g_keymap[idx][3] = tot;
            }
            if (sub & KEY_LAYER_BASE) {
                g_keymap[idx][1] = s_ep0_rx_buf[4];
                g_keymap[idx][2] = s_ep0_rx_buf[5];
            }
            g_nvm_dirty |= NVM_DIRTY_KEYMAP;
        }
        return;
    }

    if (cmd == CMD08_GPL_FLASH_OP) {
        if      (s_ep0_rx_buf[2] == FLASH_OP_SAVE_ALL)       { g_usb_flash_op = 1u; }
        else if (s_ep0_rx_buf[2] == FLASH_OP_RESET_DEFAULTS) { g_usb_flash_op = s_ep0_rx_buf[3] ? 3u : 2u; }
        else if (s_ep0_rx_buf[2] == FLASH_OP_RELOAD_EEPROM)  { g_usb_flash_op = 4u; }
        return;
    }

    if (cmd == CMD08_GPL_SET_KEEPAWAKE) {
        /* Clamped before next 1ms tick in main() via g_usb_ka_cfg_updated -> keepawake_on_cfg_updated() */
        __xdata uint8_t *ka_raw = (__xdata uint8_t *)&g_ka_cfg;
        ka_raw[0] = (uint8_t)(s_ep0_rx_buf[2] & 0x07u);
        ka_raw[4] = s_ep0_rx_buf[21];
        for (i = 1u; i < 14u; i++) {
            ka_raw[(i < 4u) ? i : (uint8_t)(i + 1u)] = s_ep0_rx_buf[2u + i];
        }
        g_nvm_dirty         |= NVM_DIRTY_SETTINGS;
        g_usb_ka_cfg_updated = 1u;
        if (s_ep0_rx_buf[16]) { g_usb_flash_op = 1u; }
        return;
    }

    if (cmd == CMD08_GPL_TRIGGER_KA) {
        g_ka_trigger_req = s_ep0_rx_buf[2];
        return;
    }

    if (cmd == CMD08_GPL_SET_SECURITY) {
        sub = s_ep0_rx_buf[2];
        if (sub == SEC_OP_SET_TRIGGER) {
            idx = s_ep0_rx_buf[3];
            g_sec_lock_slot   = (idx < CHIMERA_KEYMAP_SLOTS && idx != CHIMERA_SLOT_FN) ? idx : SECURITY_SLOT_NONE;
            g_sec_lock_use_fn = s_ep0_rx_buf[4] ? 1u : 0u;
            g_nvm_dirty      |= NVM_DIRTY_SETTINGS;
            if (s_ep0_rx_buf[5]) { g_usb_flash_op = 1u; }
        } else if (sub == SEC_OP_SET_PASSWORD) {
            security_set_password_from_host(&s_ep0_rx_buf[5], s_ep0_rx_buf[3]);
            if (s_ep0_rx_buf[4]) { g_usb_flash_op = 1u; }
        } else if (sub == SEC_OP_LOCK_NOW) {
            g_sec_lock_req = 1u;
        }
        return;
    }

    if (cmd == CMD08_GPL_WRITE_MACRO) {
        static __xdata macro_slot_t * __xdata ms;
        static __xdata macro_slot_t * __xdata mp;
        idx = s_ep0_rx_buf[2];
        off = s_ep0_rx_buf[3];
        tk  = s_ep0_rx_buf[4];
        tot = s_ep0_rx_buf[5];
        cnt = s_ep0_rx_buf[6];
        if (idx >= MACRO_SLOTS || tot > MACRO_TEXT_MAX || cnt > MACRO_CHUNK_MAX) {
            return;
        }
        ms = &g_macros[idx];
        if (tot == 0u || tk == 0u) {
            if (off != 0u) {
                return;
            }
        } else if (MACRO_IS_RESERVED_KC(tk) || cnt == 0u ||
                   off >= tot || (uint16_t)off + (uint16_t)cnt > (uint16_t)tot) {
            return;
        }
        if (off == 0u) {
            ms->trigger_kc = 0u;
            ms->len        = 0u;
            for (i = 0u; i < MACRO_TEXT_MAX; i++) {
                ms->text[i] = 0u;
            }
        }
        if (tot != 0u && tk != 0u) {
            for (i = 0u; i < cnt; i++) {
                ms->text[(uint8_t)(off + i)] = s_ep0_rx_buf[7u + i];
            }
            if ((uint16_t)off + (uint16_t)cnt >= (uint16_t)tot) {
                ms->trigger_kc = tk;
                ms->len        = tot;
            }
        }
        cnt = 0u;
        mp  = g_macros;
        for (i = 0u; i < MACRO_SLOTS; i++, mp++) {
            if (off == 0u && tot > 0u && tk != 0u && i != idx && mp->trigger_kc == tk) {
                mp->trigger_kc = 0u;
                mp->len        = 0u;
            }
            if (mp->trigger_kc != 0u && mp->len > 0u) {
                cnt++;
            }
        }
        g_macro_used_count  = cnt;
        g_usb_macro_changed = 1u;
        g_nvm_dirty        |= NVM_DIRTY_MACROS;
        if (s_ep0_rx_buf[31]) {
            g_usb_flash_op = 1u;
        }
        return;
    }

    if (cmd == CMD08_GPL_PLAY_MACRO) {
        if (s_ep0_rx_buf[2] < MACRO_SLOTS) {
            g_ka_trigger_req = (uint8_t)(0x10u | s_ep0_rx_buf[2]);
        }
        return;
    }

    if (cmd == CMD08_GPL_SET_TYPER) {
        sub = s_ep0_rx_buf[2];
        if (sub >= TYPER_DELAY_MIN_MS && sub <= TYPER_DELAY_MAX_MS) {
            g_typer_delay_ms = sub;
            g_nvm_dirty |= NVM_DIRTY_SETTINGS;
            if (s_ep0_rx_buf[3]) {
                g_usb_flash_op = 1u;
            }
        }
    }
    return;

mark_rgb_flush:
    g_usb_rgb_flush_now = 1u;
mark_rgb_dirty:
    g_spot_frames = 0u;
    g_nvm_dirty  |= NVM_DIRTY_SETTINGS;
    g_rgb_dirty   = 1u;
}

static void handle_setup_packet(void)
{
    uint8_t bmReq    = EP0_OUT_BUF[0];
    uint8_t bReq     = EP0_OUT_BUF[1];
    uint8_t wValL    = EP0_OUT_BUF[2];
    uint8_t wValH    = EP0_OUT_BUF[3];
    uint8_t wIdxL    = EP0_OUT_BUF[4];
    uint16_t wLen    = (uint16_t)EP0_OUT_BUF[6] | ((uint16_t)EP0_OUT_BUF[7] << 8);
    uint8_t req_type = (uint8_t)(bmReq & 0x60u);
    uint8_t recip    = (uint8_t)(bmReq & 0x1Fu);
    uint8_t dir_in   = (uint8_t)(bmReq & 0x80u);
    uint8_t tx_len   = 0u;

    if (req_type == 0x00u) {
        switch (bReq) {
        case 0x00u: /* GET_STATUS */
            if (dir_in) {
                s_ep0_tx_buf[0] = 0u;
                s_ep0_tx_buf[1] = 0u;
                if (recip == 0x02u &&
                    ((wIdxL == 0x81u && (EP1CON & EPCON_IEPSTL)) ||
                     (wIdxL == 0x82u && (EP2CON & EPCON_IEPSTL)))) {
                    s_ep0_tx_buf[0] = 1u;
                }
                tx_len = 2u;
            }
            break;

        case 0x01u: /* CLEAR_FEATURE */
        case 0x03u: /* SET_FEATURE */
            if (!dir_in) {
                if (recip == 0x02u && wValL == 0u) {
                    if (wIdxL == 0x81u) {
                        EP1CON = (bReq == 0x01u) ? (uint8_t)(EP1CON & (uint8_t)~(EPCON_IEPSTL | EPCON_IEPDTG))
                                                 : (uint8_t)(EP1CON | EPCON_IEPSTL);
                    } else if (wIdxL == 0x82u) {
                        EP2CON = (bReq == 0x01u) ? (uint8_t)(EP2CON & (uint8_t)~(EPCON_IEPSTL | EPCON_IEPDTG))
                                                 : (uint8_t)(EP2CON | EPCON_IEPSTL);
                    }
                }
                ep0_ack_status_in();
                return;
            }
            break;

        case 0x05u: /* SET_ADDRESS */
            if (!dir_in && recip == 0x00u) {
                s_pending_addr = (uint8_t)(wValL & 0x7Fu);
                s_addr_pending = 1u;
                ep0_ack_status_in();
                return;
            }
            break;

        case 0x06u: /* GET_DESCRIPTOR */
            if (dir_in) {
                static const __code uint8_t * const __code k_strs[4] = {
                    k_str0, k_str1, k_str2, k_str3
                };
                const __code uint8_t *dp = 0;
                uint8_t dlen = 0u;
                if      (wValH == 0x01u) { dp = k_dev_desc; dlen = sizeof(k_dev_desc); }
                else if (wValH == 0x02u) { dp = k_cfg_desc; dlen = sizeof(k_cfg_desc); }
                else if (wValH == 0x03u && wValL < 4u) { dp = k_strs[wValL]; dlen = dp[0]; }
                else if (wValH == 0x21u && wIdxL <= 1u) { dp = &k_cfg_desc[wIdxL ? 43u : 18u]; dlen = 9u; }
                else if (wValH == 0x22u && wIdxL <= 1u) {
                    dp   = wIdxL ? k_hid_desc_if1 : k_hid_desc_if0;
                    dlen = wIdxL ? (uint8_t)sizeof(k_hid_desc_if1) : (uint8_t)sizeof(k_hid_desc_if0);
                }
                if (dlen != 0u) {
                    s_in_code_ptr = dp;
                    ep0_start_in(0u, dlen, wLen);
                    return;
                }
            }
            break;

        case 0x08u: /* GET_CONFIGURATION */
            if (dir_in && recip == 0x00u) {
                s_ep0_tx_buf[0] = g_usb_configured;
                tx_len = 1u;
            }
            break;

        case 0x09u: /* SET_CONFIGURATION */
            if (!dir_in && recip == 0x00u) {
                g_usb_configured  = (wValL == 1u) ? 1u : 0u;
                g_usb_reset_seen  = 1u;
                s_consumer_active = 0u;
                EP1CON = 0u;
                EP2CON = 0u;
                ep0_ack_status_in();
                return;
            }
            break;

        case 0x0Au: /* GET_INTERFACE */
            if (dir_in && recip == 0x01u && wIdxL <= 1u) {
                s_ep0_tx_buf[0] = 0u;
                tx_len = 1u;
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
        uint8_t i;
        switch (bReq) {
        case 0x01u: /* GET_REPORT */
            if (dir_in) {
                if (wIdxL == 0u && wValH == 0x01u) {
                    for (i = 0u; i < 8u; i++) {
                        s_ep0_tx_buf[i] = g_last_boot_report[i];
                    }
                    tx_len = 8u;
                } else if (wIdxL == 1u && wValH == 0x03u && wValL == REPORT_ID_ISP) {
                    s_ep0_tx_buf[0] = REPORT_ID_ISP;
                    for (i = 1u; i < REPORT_ISP_TOTAL_LEN; i++) {
                        s_ep0_tx_buf[i] = 0u;
                    }
                    tx_len = REPORT_ISP_TOTAL_LEN;
                } else if (wIdxL == 1u && wValH == 0x03u && wValL == REPORT_ID_VENDOR) {
                    build_vendor08_tx();
                    tx_len = REPORT_VENDOR_TOTAL_LEN;
                }
            }
            break;

        case 0x09u: /* SET_REPORT */
            if (!dir_in) {
                uint8_t tgt = 0u;
                if      (wIdxL == 0u && (wValH == 0x02u || wLen == 1u))          { tgt = OUT_TARGET_LED; }
                else if (wIdxL == 1u && wValH == 0x03u && wValL == REPORT_ID_ISP){ tgt = OUT_TARGET_ISP05; }
                else if (wIdxL == 1u && wValH == 0x03u && wValL == REPORT_ID_VENDOR){ tgt = OUT_TARGET_VEND08; }
                if (tgt != 0u) {
                    ep0_start_out(tgt, wLen);
                    return;
                }
            }
            break;

        case 0x02u: /* GET_IDLE */
            if (dir_in) {
                s_ep0_tx_buf[0] = s_idle_rate;
                tx_len = 1u;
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
                tx_len = 1u;
            }
            break;

        case 0x0Bu: /* SET_PROTOCOL */
            if (!dir_in) {
                if (wIdxL == 0u) {
                    g_usb_boot_protocol = (wValL == 0u) ? 1u : 0u;
                    g_usb_reset_seen    = 1u;
                }
                ep0_ack_status_in();
                return;
            }
            break;
        }
    }

    if (tx_len != 0u) {
        ep0_start_in(1u, tx_len, wLen);
        return;
    }
    ep0_stall();
}

static void reset_usb_hw_and_state(void)
{
    g_usb_configured    = 0u;
    g_usb_boot_protocol = 0u;
    g_usb_leds          = 0u;
    g_usb_reset_seen    = 1u;
    s_ep0_stage         = EP0_IDLE;
    s_pending_addr      = 0u;
    s_addr_pending      = 0u;
    s_isp_after_ack     = 0u;
    s_idle_rate         = 0u;
    s_out_target        = OUT_TARGET_NONE;
    s_query_cmd         = 0u;
    s_consumer_active   = 0u;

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
    g_usb_leds           = 0u;
    g_usb_isp_requested  = 0u;
    g_usb_rgb_flush_now  = 0u;
    g_usb_ka_cfg_updated = 0u;
    g_usb_flash_op       = 0u;
    g_usb_macro_changed  = 0u;
    g_usb_locks_req      = 0u;
    for (i = 0u; i < 8u; i++) {
        g_last_boot_report[i] = 0u;
    }
    reset_usb_hw_and_state();
    IPH1 |= IEN1_EUSB;
    IPL1 |= IEN1_EUSB;
    IEN1 |= IEN1_EUSB;
}

static void apply_pending_status_in(void)
{
    if (s_addr_pending) {
        s_addr_pending = 0u;
        USBADDR = s_pending_addr;
    }
    if (s_isp_after_ack) {
        s_isp_after_ack = 0u;
        g_usb_isp_requested = 1u;
    }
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

    /* Always clear OVER/OW too so a solo USBIF1_OVER (enabled in USBIE1=0x5F) can never ISR-livelock! */
    if (if1 & (uint8_t)(USBIF1_SOF | USBIF1_RESM | USBIF1_SUSP | USBIF1_OVER | USBIF1_OW)) {
        USBIF1 &= (uint8_t)~(USBIF1_SOF | USBIF1_RESM | USBIF1_SUSP | USBIF1_OVER | USBIF1_OW);
    }

    if (if1 & USBIF1_SETUP) {
        if ((USBIF2 & USBIF2_IEP0) && s_ep0_stage == EP0_STATUS_IN) {
            apply_pending_status_in();
        }
        /* SH68F903A SIE does not auto-clear EP0 STALL bits on SETUP; clear explicitly per USB 2.0 8.5.3 */
        EP0CON &= (uint8_t)~(EPCON_IEPSTL | EPCON_OEPSTL);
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
                    if (!g_kbd_locked &&
                        s_ep0_rx_buf[0] == REPORT_ID_ISP &&
                        s_ep0_rx_buf[1] == ISP_CMD_ENTER_BOOTLOADER) {
                        s_isp_after_ack = 1u;
                    }
                } else if (s_out_target == OUT_TARGET_VEND08 && s_out_got >= 2u) {
                    handle_vendor08_rx_isr();
                }
                s_out_target = OUT_TARGET_NONE;
                ep0_ack_status_in();
            } else {
                ep0_arm_rx();
            }
        } else {
            s_ep0_stage = EP0_IDLE;
            ep0_arm_rx();
        }
    }

    if (if2 & USBIF2_IEP0) {
        USBIF2 &= (uint8_t)~USBIF2_IEP0;
        if (s_ep0_stage == EP0_DATA_IN) {
            ep0_send_next_chunk();
        } else if (s_ep0_stage == EP0_STATUS_IN) {
            s_ep0_stage = EP0_IDLE;
            apply_pending_status_in();
            EP0CON &= (uint8_t)~EPCON_OEPSTL;
            ep0_arm_rx();
        }
    }

    if (if2 & (uint8_t)(USBIF2_IEP1 | USBIF2_IEP2)) {
        USBIF2 &= (uint8_t)~(USBIF2_IEP1 | USBIF2_IEP2);
    }
}

uint8_t usb_try_send_boot_kbd(const __xdata uint8_t *report8)
{
    uint8_t i;
    if (!g_usb_configured) {
        return 1u;
    }
    if (EP1CON & EPCON_IEPRDY) {
        return 0u;
    }
    for (i = 0u; i < 8u; i++) {
        uint8_t b = report8[i];
        EP1_IN_BUF[i] = b;
        g_last_boot_report[i] = b;
    }
    IEP1CNT = (uint8_t)((IEP1CNT & 0xE0u) | 8u);
    EP1CON |= EPCON_IEPRDY;
    return 1u;
}

uint8_t usb_try_send_ep2_report(const __xdata uint8_t *buf, uint8_t len)
{
    uint8_t i;
    if (!g_usb_configured || len > EP2_BUF_SIZE) {
        return 1u;
    }
    if (EP2CON & EPCON_IEPRDY) {
        return 0u;
    }
    if (len >= 3u && buf[0] == REPORT_ID_CONSUMER) {
        s_consumer_active = (buf[1] != 0u || buf[2] != 0u) ? 1u : 0u;
    }
    for (i = 0u; i < len; i++) {
        EP2_IN_BUF[i] = buf[i];
    }
    IEP2CNT = (uint8_t)((IEP2CNT & 0x80u) | len);
    EP2CON |= EPCON_IEPRDY;
    return 1u;
}

void usb_send_ep2_report(const __xdata uint8_t *buf, uint8_t len)
{
    uint16_t wait_loops = 0u;
    while (!usb_try_send_ep2_report(buf, len) && wait_loops < 8000u) {
        wdt_kick();
        wait_loops++;
    }
}

void usb_release_all_hid(void)
{
    uint8_t i;
    uint16_t wait_loops = 0u;
    if (!g_usb_configured) {
        return;
    }
    for (i = 0u; i < 22u; i++) {
        s_zero_buf[i] = 0u;
    }
    while (!usb_try_send_boot_kbd(s_zero_buf) && wait_loops < 8000u) {
        wdt_kick();
        wait_loops++;
    }
    s_zero_buf[0] = REPORT_ID_NKRO;
    usb_send_ep2_report(s_zero_buf, 22u);
    if (s_consumer_active) {
        s_zero_buf[0] = REPORT_ID_CONSUMER;
        usb_send_ep2_report(s_zero_buf, 3u);
    }
}
