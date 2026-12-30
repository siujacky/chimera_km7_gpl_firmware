/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Hardware USB HID ASCII Text Typer & Macro Streamer (SH68F903A) — v2.4
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include "typer.h"
#include "protocol.h"
#include "usb.h"
#include "rgb.h"
#include "keepawake.h"
#include "keymap.h"
#include "nvm.h"
#include "security.h"
#include "macro.h"

#define TYPER_IDLE          0u
#define TYPER_WAIT_RELEASE  1u
#define TYPER_PRESS         2u
#define TYPER_RELEASE       3u

#define TYPER_CFG_BUF_SIZE  512u

__xdata uint8_t g_typer_delay_ms;

static __data  uint8_t  s_state;
static __xdata uint8_t  s_from_xdata;
static const __code  uint8_t * __xdata s_rom_ptr;
static const __xdata uint8_t * __xdata s_ram_ptr;
static __xdata uint16_t s_buf_idx;
static __xdata uint16_t s_buf_len;
static __xdata uint8_t  s_phase_ms;
static __xdata uint8_t  s_cur_char;

static __xdata uint8_t  s_cfg_buf[TYPER_CFG_BUF_SIZE];
static __xdata uint8_t  s_typer_boot[8];
static __xdata uint8_t  s_typer_nkro[22];

/* Bit 7 (0x80) = Left Shift; Bit 6 (0x40) = Alpha (CapsLock-compensating); Bits 0..5 = HID Usage */
#define SH 0x80u
#define AL 0x40u

static const __code uint8_t k_ascii_hid[95] = {
    /* 0x20 ' ' .. 0x2F '/' */
    0x2Cu,      SH|0x1Eu,   SH|0x34u,   SH|0x20u,   SH|0x21u,   SH|0x22u,   SH|0x24u,   0x34u,
    SH|0x26u,   SH|0x27u,   SH|0x25u,   SH|0x2Eu,   0x36u,      0x2Du,      0x37u,      0x38u,
    /* 0x30 '0' .. 0x3F '?' */
    0x27u,      0x1Eu,      0x1Fu,      0x20u,      0x21u,      0x22u,      0x23u,      0x24u,
    0x25u,      0x26u,      SH|0x33u,   0x33u,      SH|0x36u,   0x2Eu,      SH|0x37u,   SH|0x38u,
    /* 0x40 '@' .. 0x4F 'O' */
    SH|0x1Fu,   SH|AL|0x04u,SH|AL|0x05u,SH|AL|0x06u,SH|AL|0x07u,SH|AL|0x08u,SH|AL|0x09u,SH|AL|0x0Au,
    SH|AL|0x0Bu,SH|AL|0x0Cu,SH|AL|0x0Du,SH|AL|0x0Eu,SH|AL|0x0Fu,SH|AL|0x10u,SH|AL|0x11u,SH|AL|0x12u,
    /* 0x50 'P' .. 0x5F '_' */
    SH|AL|0x13u,SH|AL|0x14u,SH|AL|0x15u,SH|AL|0x16u,SH|AL|0x17u,SH|AL|0x18u,SH|AL|0x19u,SH|AL|0x1Au,
    SH|AL|0x1Bu,SH|AL|0x1Cu,SH|AL|0x1Du,0x2Fu,      0x31u,      0x30u,      SH|0x23u,   SH|0x2Du,
    /* 0x60 '`' .. 0x6F 'o' */
    0x35u,      AL|0x04u,   AL|0x05u,   AL|0x06u,   AL|0x07u,   AL|0x08u,   AL|0x09u,   AL|0x0Au,
    AL|0x0Bu,   AL|0x0Cu,   AL|0x0Du,   AL|0x0Eu,   AL|0x0Fu,   AL|0x10u,   AL|0x11u,   AL|0x12u,
    /* 0x70 'p' .. 0x7E '~' */
    AL|0x13u,   AL|0x14u,   AL|0x15u,   AL|0x16u,   AL|0x17u,   AL|0x18u,   AL|0x19u,   AL|0x1Au,
    AL|0x1Bu,   AL|0x1Cu,   AL|0x1Du,   SH|0x2Fu,   SH|0x31u,   SH|0x30u,   SH|0x35u
};

/* Complete Quick Guide in Code Flash ROM (every v2.5.0 shortcut + Esc ISP recovery) */
static const __code char k_quick_guide[] =
    "=== KM7 GPLv3 GUIDE (v2.5.0 | 1000Hz) ===\n"
    "[REPO] https://github.com/siujacky/chimera_km7_gpl_firmware\n"
    "[NVM] Fn+S:Save(Grn) Fn+R:Reload(Cyan) Fn+Esc:Defaults\n"
    "[LOCK] Fn+Del/Key:Lock Fn+=:Pwd Fn+-:Key Esc@Boot:ISP Wipe\n"
    "[MACRO] Fn+Tab->Key->Txt->Fn+Tab:Rec Fn+Key:Play Fn+8/9:1..20ms\n"
    "[INFO] Fn+P/PrtSc:Config Fn+H/G:Guide (Esc:Stop)\n"
    "[MOUSE] Fn+M:On Fn+B:Boot Fn+D:Demo Fn+Up/Dn:Px Fn+[/]:Sec Fn+,/.//:LED\n"
    "[NUMLK] Fn+N:On Fn+T:Test Fn+;/':Sec Fn+K/L/O:LED\n"
    "[RGB] Fn+ScrLk/1..7/0:Wave..Cust,Ripple,Heat,Off Fn+Ins/PgUp/Dn/Z/X/C\n"
    "[SYS] Fn+Win:WinLk Fn+W:WASD Fn-Layer Fn+Bksp+Esc:ISP(0603:1020)\n";

static uint8_t send_typer_key(uint8_t mod, uint8_t kc)
{
    uint8_t i;
    if (!g_usb_configured) {
        return 1u;
    }
    if (g_usb_boot_protocol) {
        for (i = 0u; i < 8u; i++) {
            s_typer_boot[i] = 0u;
        }
        s_typer_boot[0] = mod;
        s_typer_boot[2] = kc;
        return usb_try_send_boot_kbd(s_typer_boot);
    }
    s_typer_nkro[0] = REPORT_ID_NKRO;
    s_typer_nkro[1] = mod;
    for (i = 2u; i < 22u; i++) {
        s_typer_nkro[i] = 0u;
    }
    if (kc != 0u && kc <= 0x9Fu) {
        s_typer_nkro[(uint8_t)(2u + (kc >> 3))] |= (uint8_t)(1u << (kc & 7u));
    }
    return usb_try_send_ep2_report(s_typer_nkro, 22u);
}

static uint8_t ascii_to_hid_fast(uint8_t ch, __data uint8_t *mod_out, __data uint8_t *kc_out)
{
    uint8_t entry, mod;
    if (ch == (uint8_t)'\n') {
        *mod_out = 0u;
        *kc_out  = 0x28u;
        return 1u;
    }
    if (ch == (uint8_t)'\t') {
        *mod_out = 0u;
        *kc_out  = 0x2Bu;
        return 1u;
    }
    if (ch < 0x20u || ch > 0x7Eu) {
        return 0u;
    }
    entry = k_ascii_hid[ch - 0x20u];
    mod   = (entry & SH) ? 0x02u : 0x00u;
    if ((entry & AL) && (g_usb_leds & 0x02u)) {
        mod ^= 0x02u;
    }
    *mod_out = mod;
    *kc_out  = (uint8_t)(entry & 0x3Fu);
    return 1u;
}

static void buf_putc(char c)
{
    if (s_buf_len < (TYPER_CFG_BUF_SIZE - 1u)) {
        s_cfg_buf[s_buf_len++] = (uint8_t)c;
    }
}

static void buf_puts_rom(const __code char *s)
{
    while (*s) {
        buf_putc(*s++);
    }
}

static void buf_put_u16(uint16_t v)
{
    static const __code uint16_t k_p10[4] = { 10000u, 1000u, 100u, 10u };
    uint8_t i, started = 0u;
    for (i = 0u; i < 4u; i++) {
        uint16_t p = k_p10[i];
        uint8_t d = 0u;
        while (v >= p) {
            v -= p;
            d++;
        }
        if (d != 0u || started) {
            buf_putc((char)('0' + d));
            started = 1u;
        }
    }
    buf_putc((char)('0' + (uint8_t)v));
}

static void buf_put_hex8(uint8_t v)
{
    static const __code char hex[] = "0123456789ABCDEF";
    buf_putc(hex[v >> 4]);
    buf_putc(hex[v & 0x0Fu]);
}

static void buf_kv_onoff(const __code char *k, uint8_t v)
{
    buf_puts_rom(k);
    buf_puts_rom(v ? "ON" : "OFF");
}

static void buf_kv_u16(const __code char *k, uint16_t v)
{
    buf_puts_rom(k);
    buf_put_u16(v);
}

static void format_live_config(void)
{
    static const __code char k_modes_flat[] =
        "off\0\0\0\0\0wave\0\0\0\0static\0\0breathe\0spectrumcustom\0\0ripple\0\0heatmap";
    uint8_t m = (g_rgb_cfg.mode < RGB_MODE_COUNT) ? g_rgb_cfg.mode : 5u;
    uint8_t s;
    s_buf_len = 0u;

    buf_puts_rom("=== KM7 GPLv3 v2.5.0 (1000Hz) ===\n[NVM] ");
    buf_puts_rom(g_nvm_dirty ? "UNSAVED(Fn+S)" : (g_nvm_save_gen ? "SAVED" : "DEFAULT"));
    buf_kv_u16(" Gen=", g_nvm_save_gen);
    if (g_nvm_active_slot != 0xFFu) {
        buf_kv_u16(" Slot=", g_nvm_active_slot);
    }

    buf_puts_rom("\n[RGB] ");
    buf_puts_rom(&k_modes_flat[(uint8_t)(m << 3)]);
    buf_kv_u16(" Br=", g_rgb_cfg.brightness);
    buf_kv_u16(" Spd=", g_rgb_cfg.speed);
    buf_puts_rom(" #");
    buf_put_hex8(g_rgb_cfg.static_r);
    buf_put_hex8(g_rgb_cfg.static_g);
    buf_put_hex8(g_rgb_cfg.static_b);
    buf_kv_onoff(" Mute=", g_rgb_cfg.muted);

    buf_kv_u16("\n[LOCK] Pwd=", g_sec_pwd_len);
    buf_puts_rom(" Key=");
    if (g_sec_lock_slot == SECURITY_SLOT_NONE) {
        buf_puts_rom("Fn+Del");
    } else {
        if (g_sec_lock_use_fn) { buf_puts_rom("Fn+"); }
        buf_kv_u16("S", g_sec_lock_slot);
    }
    buf_kv_onoff(" WinLk=", (uint8_t)(g_status_flags & STATUS_FLAG_WIN_LOCK));
    buf_kv_onoff(" WASD=", (uint8_t)(g_status_flags & STATUS_FLAG_WASD_SWAP));

    buf_kv_u16("\n[MACRO] ", g_macro_used_count);
    buf_kv_u16("/10 Spd=", g_typer_delay_ms);
    buf_puts_rom("ms");
    if (g_macro_used_count > 0u) {
        const __xdata macro_slot_t *ms = g_macros;
        for (s = 1u; s <= MACRO_SLOTS; s++, ms++) {
            if (ms->trigger_kc != 0u && ms->len > 0u) {
                buf_kv_u16(" M", s);
                buf_putc(':');
                buf_put_hex8(ms->trigger_kc);
            }
        }
    }

    buf_kv_onoff("\n[MOUSE] ", (uint8_t)(g_ka_cfg.flags & KA_FLAG_MOUSE_EN));
    buf_kv_onoff(" Boot=", (uint8_t)(g_ka_cfg.flags & KA_FLAG_BOOT_DEMO));
    buf_kv_u16(" ", g_ka_cfg.mouse_interval_sec);
    buf_kv_u16("s ", g_ka_cfg.mouse_step_px);
    buf_kv_u16("px Z", g_ka_cfg.mouse_led_zone);
    buf_kv_onoff(" | [NUMLK] ", (uint8_t)(g_ka_cfg.flags & KA_FLAG_NUMLOCK_EN));
    buf_kv_u16(" ", g_ka_cfg.numlock_interval_sec);
    buf_kv_u16("s Z", g_ka_cfg.numlock_led_zone);
    buf_kv_u16("\n[KEYMAP] Custom=", keymap_count_custom_slots());
    buf_putc('\n');
    s_cfg_buf[s_buf_len] = 0u;
}

static const __code uint8_t k_typer_presets[6] = { 1u, 2u, 5u, 10u, 15u, 20u };

void typer_reset_defaults(void)
{
    g_typer_delay_ms = TYPER_DELAY_DEFAULT_MS;
}

void typer_init(void)
{
    if (g_typer_delay_ms < TYPER_DELAY_MIN_MS || g_typer_delay_ms > TYPER_DELAY_MAX_MS) {
        g_typer_delay_ms = TYPER_DELAY_DEFAULT_MS;
    }
    s_state      = TYPER_IDLE;
    s_from_xdata = 0u;
    s_buf_idx    = 0u;
    s_buf_len    = 0u;
    s_phase_ms   = 0u;
}

void typer_step_speed(int8_t dir)
{
    uint8_t i, idx = 1u;
    if (dir > 0) {
        idx = 5u;
        for (i = 0u; i < 6u; i++) {
            if (k_typer_presets[i] > g_typer_delay_ms) {
                idx = i;
                break;
            }
        }
    } else {
        idx = 0u;
        for (i = 6u; i > 0u; i--) {
            if (k_typer_presets[i - 1u] < g_typer_delay_ms) {
                idx = (uint8_t)(i - 1u);
                break;
            }
        }
    }
    g_typer_delay_ms = k_typer_presets[idx];
    nvm_mark_dirty(NVM_DIRTY_SETTINGS);
    rgb_preview_zone(idx, (idx <= 1u) ? 0u : 255u, (idx <= 1u) ? 255u : 170u, (idx <= 1u) ? 180u : 0u);
}

void typer_abort(void)
{
    if (s_state != TYPER_IDLE) {
        s_state = TYPER_IDLE;
        usb_release_all_hid();
    }
}

uint8_t typer_is_active(void)
{
    return (s_state != TYPER_IDLE) ? 1u : 0u;
}

static uint8_t typer_ready_or_toggle(void)
{
    if (!g_usb_configured || g_kbd_locked) {
        return 0u;
    }
    if (s_state != TYPER_IDLE) {
        typer_abort();
        return 0u;
    }
    s_buf_idx  = 0u;
    s_phase_ms = 0u;
    s_state    = TYPER_WAIT_RELEASE;
    usb_release_all_hid();
    return 1u;
}

void typer_start_xdata(const __xdata uint8_t *buf, uint16_t len)
{
    if (len != 0u && typer_ready_or_toggle()) {
        s_from_xdata = 1u;
        s_ram_ptr    = buf;
        s_buf_len    = len;
    }
}

void typer_start_config(void)
{
    if (typer_ready_or_toggle()) {
        format_live_config();
        s_from_xdata = 1u;
        s_ram_ptr    = s_cfg_buf;
    }
}

void typer_start_guide(void)
{
    if (typer_ready_or_toggle()) {
        s_from_xdata = 0u;
        s_rom_ptr    = (const __code uint8_t *)k_quick_guide;
    }
}

static uint8_t fetch_next_char(void)
{
    if (s_from_xdata) {
        if (s_buf_idx >= s_buf_len) {
            return 0u;
        }
        return s_ram_ptr[s_buf_idx++];
    }
    if (s_rom_ptr[s_buf_idx] == 0u) {
        return 0u;
    }
    return s_rom_ptr[s_buf_idx++];
}

void typer_tick_1ms(uint8_t any_key_down, uint8_t esc_down)
{
    if (s_state == TYPER_IDLE) {
        return;
    }
    if (esc_down || g_kbd_locked) {
        typer_abort();
        return;
    }

    if (s_state == TYPER_WAIT_RELEASE) {
        if (!any_key_down) {
            s_phase_ms++;
            if (s_phase_ms >= 25u) {
                s_phase_ms = 0u;
                s_state    = TYPER_RELEASE;
                s_cur_char = 0u;
            }
        } else {
            s_phase_ms = 0u;
        }
        return;
    }

    if (s_state == TYPER_PRESS) {
        s_phase_ms++;
        if (s_phase_ms >= g_typer_delay_ms) {
            if (send_typer_key(0u, 0u)) {
                s_phase_ms = 0u;
                s_state    = TYPER_RELEASE;
            }
        }
        return;
    }

    if (s_state == TYPER_RELEASE) {
        uint8_t d = g_typer_delay_ms;
        uint8_t wait_target = (s_cur_char == (uint8_t)'\n') ? ((d < 4u) ? 8u : (uint8_t)(d << 1)) : d;
        s_phase_ms++;
        if (s_phase_ms >= wait_target) {
            __data uint8_t mod = 0u;
            __data uint8_t kc  = 0u;
            uint8_t ch;

            while (1) {
                ch = fetch_next_char();
                if (ch == 0u) {
                    s_state = TYPER_IDLE;
                    send_typer_key(0u, 0u);
                    return;
                }
                if (ascii_to_hid_fast(ch, &mod, &kc)) {
                    if (send_typer_key(mod, kc)) {
                        s_cur_char = ch;
                        s_phase_ms = 0u;
                        s_state    = TYPER_PRESS;
                    } else {
                        /* Endpoint busy on this 1ms frame: rewind 1 byte and retry next 1ms tick */
                        s_buf_idx--;
                    }
                    return;
                }
            }
        }
    }
}
