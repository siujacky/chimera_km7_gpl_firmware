/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Hardware USB HID ASCII Text Typer for Chimera KM7 (SH68F903A)
 *
 * - Caps-Lock aware: automatically compensates for host Caps Lock LED state
 * - Auto-indent safe: every line starts at column 0 (no leading spaces/tabs)
 * - Esc emergency cancel: pressing Escape immediately aborts and releases keys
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

#define TYPER_IDLE          0u
#define TYPER_WAIT_RELEASE  1u
#define TYPER_PRESS         2u
#define TYPER_RELEASE       3u

#define TYPER_CFG_BUF_SIZE  640u

static __xdata uint8_t  s_state;
static __xdata uint8_t  s_from_xdata;
static const __code uint8_t * __xdata s_rom_ptr;
static __xdata uint16_t s_buf_idx;
static __xdata uint16_t s_buf_len;
static __xdata uint16_t s_phase_ms;
static __xdata uint8_t  s_cur_char;

static __xdata uint8_t  s_cfg_buf[TYPER_CFG_BUF_SIZE];
static __xdata uint8_t  s_typer_boot[8];
static __xdata uint8_t  s_typer_nkro[22];

/* Complete Quick Guide stored in Code Flash ROM (zero RAM footprint) */
static const __code char k_quick_guide[] =
    "=== CHIMERA KM7 GPLv3 QUICK GUIDE (FW v2.2) ===\n"
    "[REPO] https://github.com/siujacky/chimera_km7_gpl_firmware\n"
    "[SAVE / RELOAD EEPROM] Fn+S: Save Settings to EEPROM (Green x2) | Fn+R: Reload Saved (Cyan x2)\n"
    "[TYPE-OUT REPORTS] Fn+P or Fn+PrtSc: Type Live Config | Fn+H or Fn+G: Type Quick Guide (Esc cancels)\n"
    "[MOUSE KEEP-AWAKE] Fn+M: Toggle Mouse Move | Fn+B: Toggle Boot Demo | Fn+D: Run Square Demo\n"
    "[MOUSE TUNING] Fn+Up/Down: Range (2..500px) | Fn+[/]: Interval (5..300s) | Fn+,/.: LED Zone | Fn+/: LED Color\n"
    "[NUMLOCK KEEP-AWAKE] Fn+N: Toggle NumLock Flash | Fn+T: Test Flash | Fn+;/': Interval | Fn+K/L: Zone | Fn+O: Color\n"
    "[RGB MODES] Fn+ScrLk: Cycle Mode | Fn+1..5: Wave/Static/Breathe/Spectrum/Custom | Fn+0: Off | Fn+Ins: Color\n"
    "[RGB TUNING] Fn+PgUp/PgDn: Brightness | Fn+Left/Right: Speed | Fn+Pause: Mute | Fn+Z/X/C: Custom Zone Prev/Next/Color\n"
    "[LOCKS & RESET] Fn+Win: WinLock | Fn+W: WASD-Swap | Fn+Esc: Reset Defaults (then Fn+S to save)\n"
    "[BOOTLOADER] Fn+Backspace+Esc (or hold Esc while plugging USB): Enter ISP Flash Mode\n"
    "[WEB / UI / CLI] Open readme.html, run python3 gui/chimera_km7_ui.py, or chimera-km7-ctl\n"
    "=== END QUICK GUIDE ===\n";

static void send_typer_key(uint8_t mod, uint8_t kc)
{
    uint8_t i;
    if (!g_usb_configured) {
        return;
    }
    if (g_usb_boot_protocol) {
        for (i = 0u; i < 8u; i++) {
            s_typer_boot[i] = 0u;
        }
        s_typer_boot[0] = mod;
        s_typer_boot[2] = kc;
        usb_send_boot_kbd(s_typer_boot);
    } else {
        s_typer_nkro[0] = REPORT_ID_NKRO;
        s_typer_nkro[1] = mod;
        for (i = 2u; i < 22u; i++) {
            s_typer_nkro[i] = 0u;
        }
        if (kc != 0u && kc <= 0x9Fu) {
            s_typer_nkro[(uint8_t)(2u + (kc >> 3))] |= (uint8_t)(1u << (kc & 7u));
        }
        usb_send_ep2_report(s_typer_nkro, 22u);
    }
}

/* Convert printable ASCII + '\n' to US QWERTY (mod, hid_keycode) with Caps Lock compensation */
static uint8_t ascii_to_hid(uint8_t ch, uint8_t *mod_out, uint8_t *kc_out)
{
    uint8_t mod = 0u;
    uint8_t kc  = 0u;
    uint8_t is_alpha = 0u;

    if (ch >= (uint8_t)'a' && ch <= (uint8_t)'z') {
        kc = (uint8_t)(0x04u + (ch - (uint8_t)'a'));
        is_alpha = 1u;
    } else if (ch >= (uint8_t)'A' && ch <= (uint8_t)'Z') {
        mod = 0x02u; /* Left Shift */
        kc  = (uint8_t)(0x04u + (ch - (uint8_t)'A'));
        is_alpha = 1u;
    } else if (ch >= (uint8_t)'1' && ch <= (uint8_t)'9') {
        kc = (uint8_t)(0x1Eu + (ch - (uint8_t)'1'));
    } else if (ch == (uint8_t)'0') {
        kc = 0x27u;
    } else {
        switch (ch) {
        case '\n': kc = 0x28u; break;
        case ' ':  kc = 0x2Cu; break;
        case '!':  mod = 0x02u; kc = 0x1Eu; break;
        case '@':  mod = 0x02u; kc = 0x1Fu; break;
        case '#':  mod = 0x02u; kc = 0x20u; break;
        case '$':  mod = 0x02u; kc = 0x21u; break;
        case '%':  mod = 0x02u; kc = 0x22u; break;
        case '^':  mod = 0x02u; kc = 0x23u; break;
        case '&':  mod = 0x02u; kc = 0x24u; break;
        case '*':  mod = 0x02u; kc = 0x25u; break;
        case '(':  mod = 0x02u; kc = 0x26u; break;
        case ')':  mod = 0x02u; kc = 0x27u; break;
        case '-':  kc = 0x2Du; break;
        case '_':  mod = 0x02u; kc = 0x2Du; break;
        case '=':  kc = 0x2Eu; break;
        case '+':  mod = 0x02u; kc = 0x2Eu; break;
        case '[':  kc = 0x2Fu; break;
        case '{':  mod = 0x02u; kc = 0x2Fu; break;
        case ']':  kc = 0x30u; break;
        case '}':  mod = 0x02u; kc = 0x30u; break;
        case '\\': kc = 0x31u; break;
        case '|':  mod = 0x02u; kc = 0x31u; break;
        case ';':  kc = 0x33u; break;
        case ':':  mod = 0x02u; kc = 0x33u; break;
        case '\'': kc = 0x34u; break;
        case '"':  mod = 0x02u; kc = 0x34u; break;
        case '`':  kc = 0x35u; break;
        case '~':  mod = 0x02u; kc = 0x35u; break;
        case ',':  kc = 0x36u; break;
        case '<':  mod = 0x02u; kc = 0x36u; break;
        case '.':  kc = 0x37u; break;
        case '>':  mod = 0x02u; kc = 0x37u; break;
        case '/':  kc = 0x38u; break;
        case '?':  mod = 0x02u; kc = 0x38u; break;
        default:   return 0u;
        }
    }

    if (is_alpha && (g_usb_leds & 0x02u)) {
        mod ^= 0x02u; /* Invert Shift when host Caps Lock is active */
    }
    *mod_out = mod;
    *kc_out  = kc;
    return 1u;
}

/* Tiny zero-printf XDATA buffer formatting helpers */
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
    if (v) {
        buf_puts_rom("ON");
    } else {
        buf_puts_rom("OFF");
    }
}

static void buf_put_u16(uint16_t v)
{
    char digits[5];
    uint8_t n = 0u;
    if (v == 0u) {
        buf_putc('0');
        return;
    }
    while (v > 0u && n < 5u) {
        digits[n++] = (char)('0' + (uint8_t)(v % 10u));
        v /= 10u;
    }
    while (n > 0u) {
        n--;
        buf_putc(digits[n]);
    }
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

static void format_live_config(void)
{
    uint8_t remaps;
    uint8_t s;
    s_buf_len = 0u;

    buf_puts_rom("=== CHIMERA KM7 GPLv3 LIVE CONFIG (FW v2.2) ===\n");
    buf_puts_rom("[REPO] https://github.com/siujacky/chimera_km7_gpl_firmware\n");

    buf_puts_rom("[EEPROM] Status=");
    if (g_nvm_dirty) {
        buf_puts_rom("UNSAVED (Press Fn+S to save, Fn+R to reload)");
    } else if (g_nvm_save_gen == 0u) {
        buf_puts_rom("FACTORY_DEFAULT (Press Fn+S to save)");
    } else {
        buf_puts_rom("SAVED");
    }
    buf_puts_rom(" | SaveCount=");
    buf_put_u16(g_nvm_save_gen);
    buf_puts_rom(" | JournalSlot=");
    if (g_nvm_active_slot == 0xFFu) {
        buf_puts_rom("none\n");
    } else {
        buf_put_u16(g_nvm_active_slot);
        buf_puts_rom("/31\n");
    }

    buf_puts_rom("[RGB] Mode=");
    switch (g_rgb_cfg.mode) {
    case RGB_MODE_OFF:      buf_puts_rom("off"); break;
    case RGB_MODE_WAVE:     buf_puts_rom("wave"); break;
    case RGB_MODE_STATIC:   buf_puts_rom("static"); break;
    case RGB_MODE_BREATHE:  buf_puts_rom("breathe"); break;
    case RGB_MODE_SPECTRUM: buf_puts_rom("spectrum"); break;
    default:                buf_puts_rom("custom"); break;
    }
    buf_puts_rom(" | Bright=");
    buf_put_u16(g_rgb_cfg.brightness);
    buf_puts_rom("/4 | Speed=");
    buf_put_u16(g_rgb_cfg.speed);
    buf_puts_rom("/4 | StaticColor=");
    buf_put_rgb_hex(g_rgb_cfg.static_r, g_rgb_cfg.static_g, g_rgb_cfg.static_b);
    buf_puts_rom(" | Mute=");
    buf_put_onoff(g_rgb_cfg.muted);
    buf_puts_rom(" | EditZone=Z");
    buf_put_u16(g_rgb_edit_zone);
    buf_putc('\n');

    buf_puts_rom("[LOCKS] WinLock=");
    buf_put_onoff((uint8_t)(g_status_flags & STATUS_FLAG_WIN_LOCK));
    buf_puts_rom(" | WASD-Swap=");
    buf_put_onoff((uint8_t)(g_status_flags & STATUS_FLAG_WASD_SWAP));
    buf_putc('\n');

    buf_puts_rom("[MOUSE] KeepAwake=");
    buf_put_onoff((uint8_t)(g_ka_cfg.flags & KA_FLAG_MOUSE_EN));
    buf_puts_rom(" | BootDemo=");
    buf_put_onoff((uint8_t)(g_ka_cfg.flags & KA_FLAG_BOOT_DEMO));
    buf_puts_rom(" | Every=");
    buf_put_u16(g_ka_cfg.mouse_interval_sec);
    buf_puts_rom("s | Range=");
    buf_put_u16(g_ka_cfg.mouse_step_px);
    buf_puts_rom("px | LED=Z");
    buf_put_u16(g_ka_cfg.mouse_led_zone);
    buf_putc(' ');
    buf_put_rgb_hex(g_ka_cfg.mouse_led_r, g_ka_cfg.mouse_led_g, g_ka_cfg.mouse_led_b);
    buf_puts_rom(" | NextIn=");
    buf_put_u16(g_ka_mouse_cd_sec);
    buf_puts_rom("s\n");

    buf_puts_rom("[NUMLOCK] KeepAwake=");
    buf_put_onoff((uint8_t)(g_ka_cfg.flags & KA_FLAG_NUMLOCK_EN));
    buf_puts_rom(" | Every=");
    buf_put_u16(g_ka_cfg.numlock_interval_sec);
    buf_puts_rom("s | LED=Z");
    buf_put_u16(g_ka_cfg.numlock_led_zone);
    buf_putc(' ');
    buf_put_rgb_hex(g_ka_cfg.numlock_led_r, g_ka_cfg.numlock_led_g, g_ka_cfg.numlock_led_b);
    buf_puts_rom(" | NextIn=");
    buf_put_u16(g_ka_numlock_cd_sec);
    buf_puts_rom("s\n");

    remaps = keymap_count_custom_slots();
    buf_puts_rom("[KEYMAP] CustomSlots=");
    buf_put_u16(remaps);
    if (remaps > 0u) {
        uint8_t shown = 0u;
        buf_puts_rom(" (");
        for (s = 0u; s < CHIMERA_KEYMAP_SLOTS && shown < 6u; s++) {
            if (keymap_is_slot_custom(s)) {
                if (shown > 0u) {
                    buf_putc(' ');
                }
                buf_putc('S');
                buf_put_u16(s);
                buf_puts_rom(":0x");
                buf_put_hex8(g_keymap[s][2] ? g_keymap[s][2] : g_keymap[s][1]);
                shown++;
            }
        }
        if (remaps > shown) {
            buf_puts_rom(" ...");
        }
        buf_putc(')');
    }
    buf_putc('\n');

    buf_puts_rom("=== END CONFIG (Fn+H: Quick Guide | Fn+S: Save to EEPROM) ===\n");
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
        send_typer_key(0u, 0u);
    }
}

uint8_t typer_is_active(void)
{
    return (s_state != TYPER_IDLE) ? 1u : 0u;
}

uint8_t typer_is_streaming(void)
{
    return (s_state == TYPER_PRESS || s_state == TYPER_RELEASE) ? 1u : 0u;
}

void typer_start_config(void)
{
    if (!g_usb_configured) {
        return;
    }
    if (s_state != TYPER_IDLE) {
        typer_abort();
        return;
    }
    format_live_config();
    s_from_xdata = 1u;
    s_buf_idx    = 0u;
    s_phase_ms   = 0u;
    s_state      = TYPER_WAIT_RELEASE;
    send_typer_key(0u, 0u);
}

void typer_start_guide(void)
{
    if (!g_usb_configured) {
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
    send_typer_key(0u, 0u);
}

static uint8_t fetch_next_char(void)
{
    if (s_from_xdata) {
        if (s_buf_idx >= s_buf_len) {
            return 0u;
        }
        return s_cfg_buf[s_buf_idx++];
    } else {
        uint8_t c = s_rom_ptr[s_buf_idx];
        if (c == 0u) {
            return 0u;
        }
        s_buf_idx++;
        return c;
    }
}

void typer_tick_1ms(uint8_t any_key_down, uint8_t esc_down)
{
    if (s_state == TYPER_IDLE) {
        return;
    }
    if (esc_down) {
        typer_abort();
        return;
    }

    if (s_state == TYPER_WAIT_RELEASE) {
        if (!any_key_down) {
            s_phase_ms++;
            if (s_phase_ms >= 35u) {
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
        if (s_phase_ms >= 3u) {
            send_typer_key(0u, 0u);
            s_phase_ms = 0u;
            s_state    = TYPER_RELEASE;
        }
        return;
    }

    if (s_state == TYPER_RELEASE) {
        uint8_t wait_target = (s_cur_char == (uint8_t)'\n') ? 10u : 3u;
        s_phase_ms++;
        if (s_phase_ms >= wait_target) {
            uint8_t mod = 0u, kc = 0u;
            uint8_t ch;
            s_phase_ms = 0u;

            while (1) {
                ch = fetch_next_char();
                if (ch == 0u) {
                    s_state = TYPER_IDLE;
                    send_typer_key(0u, 0u);
                    return;
                }
                if (ascii_to_hid(ch, &mod, &kc)) {
                    s_cur_char = ch;
                    send_typer_key(mod, kc);
                    s_state = TYPER_PRESS;
                    return;
                }
            }
        }
    }
}
