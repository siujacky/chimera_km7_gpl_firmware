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

/* Complete Quick Guide in Code Flash ROM (every v2.4.1 shortcut + Esc ISP recovery) */
static const __code char k_quick_guide[] =
    "=== CHIMERA KM7 GPLv3 QUICK GUIDE (FW v2.4.1 | 1000Hz EAGER) ===\n"
    "[REPO] https://github.com/siujacky/chimera_km7_gpl_firmware\n"
    "[EEPROM] Fn+S: Save All (Green x2) | Fn+R: Reload Saved (Cyan x2) | Fn+Esc: RAM Defaults\n"
    "[LOCK] Fn+Del or LockKey: Lock (3 LEDs flash; Type Pwd+Enter -> Green=Unlock, Red=Wrong)\n"
    "[LOCK SETUP] Fn+=: Record Pwd+Enter | Fn+-: Set LockKey | Hold Esc on USB plug-in: ISP Wipe\n"
    "[MACROS 10x96B] Fn+Tab -> Key -> Text -> Fn+Tab: Record (0B clears) | Fn+<Key>: Type Text\n"
    "[REPORTS] Fn+P / Fn+PrtSc: Type Live Config | Fn+H / Fn+G: Type Quick Guide (Esc cancels)\n"
    "[MOUSE KA] Fn+M: On/Off | Fn+B: BootDemo | Fn+D: Demo | Fn+Up/Dn: Range | Fn+[/]: Sec | Fn+,/./ /: LED\n"
    "[NUMLOCK KA] Fn+N: On/Off | Fn+T: Test | Fn+;/': Sec | Fn+K/L/O: Zone & Color\n"
    "[RGB] Fn+ScrLk: Mode | Fn+1..5/0: Wave/Static/Breathe/Spec/Custom/Off | Fn+Ins: Color | Fn+PgUp/Dn: Bri | Fn+Z/X/C: Zone\n"
    "[SYSTEM] Fn+Win: WinLock | Fn+W: WASD-Swap | Fn+Bksp+Esc: Enter ISP Bootloader (0603:1020)\n"
    "=== END QUICK GUIDE ===\n";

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

static void buf_put_onoff(uint8_t v)
{
    buf_puts_rom(v ? "ON" : "OFF");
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

static void buf_put_rgb_hex(uint8_t r, uint8_t g, uint8_t b)
{
    buf_putc('#');
    buf_put_hex8(r);
    buf_put_hex8(g);
    buf_put_hex8(b);
}

static void buf_sep(void)
{
    buf_puts_rom(" | ");
}

static void format_live_config(void)
{
    static const __code char * const __code k_modes[6] = {
        "off", "wave", "static", "breathe", "spectrum", "custom"
    };
    uint8_t remaps, macros, s;
    s_buf_len = 0u;

    buf_puts_rom("=== CHIMERA KM7 GPLv3 LIVE CONFIG (FW v2.4.1 | 1000Hz EAGER) ===\n[EEPROM] ");
    if (g_nvm_dirty) {
        buf_puts_rom("UNSAVED (Fn+S to save)");
    } else {
        buf_puts_rom(g_nvm_save_gen ? "SAVED" : "DEFAULT");
    }
    buf_puts_rom(" | Saves=");
    buf_put_u16(g_nvm_save_gen);
    buf_puts_rom(" | Slot=");
    if (g_nvm_active_slot == 0xFFu) {
        buf_puts_rom("none\n");
    } else {
        buf_put_u16(g_nvm_active_slot);
        buf_puts_rom("/31\n");
    }

    buf_puts_rom("[RGB] Mode=");
    buf_puts_rom(k_modes[(g_rgb_cfg.mode < 6u) ? g_rgb_cfg.mode : 5u]);
    buf_puts_rom(" | Br=");
    buf_put_u16(g_rgb_cfg.brightness);
    buf_puts_rom("/4 | Spd=");
    buf_put_u16(g_rgb_cfg.speed);
    buf_puts_rom("/4 | Color=");
    buf_put_rgb_hex(g_rgb_cfg.static_r, g_rgb_cfg.static_g, g_rgb_cfg.static_b);
    buf_puts_rom(" | Mute=");
    buf_put_onoff(g_rgb_cfg.muted);
    buf_putc('\n');

    buf_puts_rom("[SECURITY] Password=");
    if (g_sec_pwd_len > 0u) {
        buf_puts_rom("SET(");
        buf_put_u16(g_sec_pwd_len);
        buf_puts_rom(" keys)");
    } else {
        buf_puts_rom("NONE");
    }
    buf_puts_rom(" | LockKey=");
    if (g_sec_lock_slot == SECURITY_SLOT_NONE) {
        buf_puts_rom("Fn+Del");
    } else {
        if (g_sec_lock_use_fn) {
            buf_puts_rom("Fn+");
        }
        buf_putc('S');
        buf_put_u16(g_sec_lock_slot);
    }
    buf_puts_rom(" | WinLock=");
    buf_put_onoff((uint8_t)(g_status_flags & STATUS_FLAG_WIN_LOCK));
    buf_puts_rom(" | WASD=");
    buf_put_onoff((uint8_t)(g_status_flags & STATUS_FLAG_WASD_SWAP));
    buf_putc('\n');

    macros = macro_count_used();
    buf_puts_rom("[MACROS] Active=");
    buf_put_u16(macros);
    buf_puts_rom("/10");
    if (macros > 0u) {
        buf_puts_rom(" (");
        for (s = 0u; s < MACRO_SLOTS; s++) {
            if (g_macros[s].trigger_kc != 0u && g_macros[s].len > 0u) {
                buf_puts_rom(" M");
                buf_put_u16((uint16_t)(s + 1u));
                buf_puts_rom(":0x");
                buf_put_hex8(g_macros[s].trigger_kc);
                buf_putc('[');
                buf_put_u16(g_macros[s].len);
                buf_puts_rom("B]");
            }
        }
        buf_puts_rom(" )");
    }
    buf_putc('\n');

    buf_puts_rom("[MOUSE] ");
    buf_put_onoff((uint8_t)(g_ka_cfg.flags & KA_FLAG_MOUSE_EN));
    buf_puts_rom(" | BootDemo=");
    buf_put_onoff((uint8_t)(g_ka_cfg.flags & KA_FLAG_BOOT_DEMO));
    buf_sep();
    buf_put_u16(g_ka_cfg.mouse_interval_sec);
    buf_putc('s');
    buf_sep();
    buf_put_u16(g_ka_cfg.mouse_step_px);
    buf_puts_rom("px | Z");
    buf_put_u16(g_ka_cfg.mouse_led_zone);
    buf_puts_rom(" | [NUMLOCK] ");
    buf_put_onoff((uint8_t)(g_ka_cfg.flags & KA_FLAG_NUMLOCK_EN));
    buf_sep();
    buf_put_u16(g_ka_cfg.numlock_interval_sec);
    buf_puts_rom("s | Z");
    buf_put_u16(g_ka_cfg.numlock_led_zone);
    buf_putc('\n');

    remaps = keymap_count_custom_slots();
    buf_puts_rom("[KEYMAP] CustomSlots=");
    buf_put_u16(remaps);
    buf_puts_rom(" | === END CONFIG (Fn+H: Quick Guide | Fn+S: Save) ===\n");
    s_cfg_buf[s_buf_len] = 0u;
}

void typer_init(void)
{
    s_state      = TYPER_IDLE;
    s_from_xdata = 0u;
    s_buf_idx    = 0u;
    s_buf_len    = 0u;
    s_phase_ms   = 0u;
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

void typer_start_xdata(const __xdata uint8_t *buf, uint16_t len)
{
    if (!g_usb_configured || g_kbd_locked || len == 0u) {
        return;
    }
    if (s_state != TYPER_IDLE) {
        typer_abort();
        return;
    }
    s_from_xdata = 1u;
    s_ram_ptr    = buf;
    s_buf_idx    = 0u;
    s_buf_len    = len;
    s_phase_ms   = 0u;
    s_state      = TYPER_WAIT_RELEASE;
    usb_release_all_hid();
}

void typer_start_config(void)
{
    if (!g_usb_configured || g_kbd_locked) {
        return;
    }
    if (s_state != TYPER_IDLE) {
        typer_abort();
        return;
    }
    format_live_config();
    typer_start_xdata(s_cfg_buf, s_buf_len);
}

void typer_start_guide(void)
{
    if (!g_usb_configured || g_kbd_locked) {
        return;
    }
    if (s_state != TYPER_IDLE) {
        typer_abort();
        return;
    }
    s_from_xdata = 0u;
    s_rom_ptr    = (const __code uint8_t *)k_quick_guide;
    s_buf_idx    = 0u;
    s_phase_ms   = 0u;
    s_state      = TYPER_WAIT_RELEASE;
    usb_release_all_hid();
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
        if (s_phase_ms >= 2u) {
            if (send_typer_key(0u, 0u)) {
                s_phase_ms = 0u;
                s_state    = TYPER_RELEASE;
            }
        }
        return;
    }

    if (s_state == TYPER_RELEASE) {
        uint8_t wait_target = (s_cur_char == (uint8_t)'\n') ? 8u : 2u;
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
