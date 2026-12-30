/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * chimera-km7-ctl: Linux RGB & Keymap Control Utility for iBUYPOWER Chimera KM7
 * Targets USB VID:PID 3402:0301 (Interface 1, HID Feature Reports 0x05 & 0x08)
 * Compatible with both Chimera KM7 GPLv3 Firmware and Stock OEM Firmware.
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "../firmware/protocol.h"

typedef struct {
    const char *name;
    uint8_t mod;
    uint8_t code;
} key_name_t;

static const key_name_t k_key_names[] = {
    { "NONE", 0x00, 0x00 },
    { "A", 0, 0x04 }, { "B", 0, 0x05 }, { "C", 0, 0x06 }, { "D", 0, 0x07 },
    { "E", 0, 0x08 }, { "F", 0, 0x09 }, { "G", 0, 0x0A }, { "H", 0, 0x0B },
    { "I", 0, 0x0C }, { "J", 0, 0x0D }, { "K", 0, 0x0E }, { "L", 0, 0x0F },
    { "M", 0, 0x10 }, { "N", 0, 0x11 }, { "O", 0, 0x12 }, { "P", 0, 0x13 },
    { "Q", 0, 0x14 }, { "R", 0, 0x15 }, { "S", 0, 0x16 }, { "T", 0, 0x17 },
    { "U", 0, 0x18 }, { "V", 0, 0x19 }, { "W", 0, 0x1A }, { "X", 0, 0x1B },
    { "Y", 0, 0x1C }, { "Z", 0, 0x1D },
    { "1", 0, 0x1E }, { "2", 0, 0x1F }, { "3", 0, 0x20 }, { "4", 0, 0x21 },
    { "5", 0, 0x22 }, { "6", 0, 0x23 }, { "7", 0, 0x24 }, { "8", 0, 0x25 },
    { "9", 0, 0x26 }, { "0", 0, 0x27 },
    { "ENTER", 0, 0x28 }, { "ESC", 0, 0x29 }, { "ESCAPE", 0, 0x29 },
    { "BACKSPACE", 0, 0x2A }, { "BSPC", 0, 0x2A }, { "TAB", 0, 0x2B },
    { "SPACE", 0, 0x2C }, { "MINUS", 0, 0x2D }, { "EQUAL", 0, 0x2E },
    { "LBRACKET", 0, 0x2F }, { "RBRACKET", 0, 0x30 }, { "BACKSLASH", 0, 0x31 },
    { "NONUS_HASH", 0, 0x32 }, { "SEMICOLON", 0, 0x33 }, { "QUOTE", 0, 0x34 },
    { "GRAVE", 0, 0x35 }, { "COMMA", 0, 0x36 }, { "DOT", 0, 0x37 },
    { "SLASH", 0, 0x38 }, { "CAPSLOCK", 0, 0x39 }, { "CAPS", 0, 0x39 },
    { "F1", 0, 0x3A }, { "F2", 0, 0x3B }, { "F3", 0, 0x3C }, { "F4", 0, 0x3D },
    { "F5", 0, 0x3E }, { "F6", 0, 0x3F }, { "F7", 0, 0x40 }, { "F8", 0, 0x41 },
    { "F9", 0, 0x42 }, { "F10", 0, 0x43 }, { "F11", 0, 0x44 }, { "F12", 0, 0x45 },
    { "PRINTSCREEN", 0, 0x46 }, { "SCROLLLOCK", 0, 0x47 }, { "PAUSE", 0, 0x48 },
    { "INSERT", 0, 0x49 }, { "HOME", 0, 0x4A }, { "PAGEUP", 0, 0x4B },
    { "DELETE", 0, 0x4C }, { "END", 0, 0x4D }, { "PAGEDOWN", 0, 0x4E },
    { "RIGHT", 0, 0x4F }, { "LEFT", 0, 0x50 }, { "DOWN", 0, 0x51 }, { "UP", 0, 0x52 },
    { "NUMLOCK", 0, 0x53 }, { "KP_SLASH", 0, 0x54 }, { "KP_ASTERISK", 0, 0x55 },
    { "KP_MINUS", 0, 0x56 }, { "KP_PLUS", 0, 0x57 }, { "KP_ENTER", 0, 0x58 },
    { "KP_1", 0, 0x59 }, { "KP_2", 0, 0x5A }, { "KP_3", 0, 0x5B },
    { "KP_4", 0, 0x5C }, { "KP_5", 0, 0x5D }, { "KP_6", 0, 0x5E },
    { "KP_7", 0, 0x5F }, { "KP_8", 0, 0x60 }, { "KP_9", 0, 0x61 },
    { "KP_0", 0, 0x62 }, { "KP_DOT", 0, 0x63 }, { "NONUS_BSLASH", 0, 0x64 },
    { "APP", 0, 0x65 }, { "MENU", 0, 0x65 },
    { "KP_COMMA", 0, 0x85 }, { "RO", 0, 0x87 }, { "YEN", 0, 0x89 },
    { "LANG1", 0, 0x90 }, { "LANG2", 0, 0x91 },
    /* Modifiers */
    { "LCTRL",  0x01, 0x00 }, { "LSHIFT", 0x02, 0x00 },
    { "LALT",   0x04, 0x00 }, { "LGUI",   0x08, 0x00 }, { "LWIN", 0x08, 0x00 },
    { "RCTRL",  0x10, 0x00 }, { "RSHIFT", 0x20, 0x00 },
    { "RALT",   0x40, 0x00 }, { "RGUI",   0x80, 0x00 }, { "RWIN", 0x80, 0x00 },
};

static const char *k_col_pins[CHIMERA_MATRIX_COLS] = {
    "P1.4", "P1.5", "P2.0", "P2.1", "P2.2", "P2.3", "P2.4",
    "P2.5", "P3.0", "P3.1", "P3.2", "P3.3", "P3.4", "P3.5",
    "P1.3", "P1.2", "P1.1", "P1.0", "P6.0", "P6.1", "P6.2"
};

static const char *k_row_pins[CHIMERA_MATRIX_ROWS] = {
    "P7.0", "P7.1", "P7.2", "P7.3", "P5.3", "P5.4"
};

static const char *k_consumer_names[FN_CONSUMER_MAX] = {
    "MEDIA_PLAYER", "MEDIA_VOL_DOWN", "MEDIA_VOL_UP", "MEDIA_MUTE",
    "MEDIA_STOP",   "MEDIA_PREV",     "MEDIA_PLAY",   "MEDIA_NEXT",
    "MEDIA_MAIL",   "MEDIA_HOME",     "MEDIA_MYPC",   "MEDIA_CALC",
    "MEDIA_BRI_DOWN", "MEDIA_BRI_UP", "MEDIA_SEARCH", "MEDIA_BACK"
};

static const char *mode_to_str(uint8_t mode)
{
    switch (mode) {
    case RGB_MODE_OFF:      return "off";
    case RGB_MODE_WAVE:     return "wave";
    case RGB_MODE_STATIC:   return "static";
    case RGB_MODE_BREATHE:  return "breathe";
    case RGB_MODE_SPECTRUM: return "spectrum";
    case RGB_MODE_CUSTOM:   return "custom";
    case RGB_MODE_RIPPLE:   return "ripple";
    case RGB_MODE_HEATMAP:  return "heatmap";
    default:                return "unknown";
    }
}

static int parse_mode(const char *s)
{
    if (!strcasecmp(s, "off"))      return RGB_MODE_OFF;
    if (!strcasecmp(s, "wave"))     return RGB_MODE_WAVE;
    if (!strcasecmp(s, "static"))   return RGB_MODE_STATIC;
    if (!strcasecmp(s, "breathe"))  return RGB_MODE_BREATHE;
    if (!strcasecmp(s, "spectrum")) return RGB_MODE_SPECTRUM;
    if (!strcasecmp(s, "custom"))   return RGB_MODE_CUSTOM;
    if (!strcasecmp(s, "ripple"))   return RGB_MODE_RIPPLE;
    if (!strcasecmp(s, "heatmap"))  return RGB_MODE_HEATMAP;
    return -1;
}

static bool parse_int_range(const char *s, int min_v, int max_v, int *out)
{
    if (!s || *s == '\0') {
        return false;
    }
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || !end || *end != '\0' || v < (long)min_v || v > (long)max_v) {
        return false;
    }
    *out = (int)v;
    return true;
}

static bool is_reserved_macro_kc(uint8_t kc)
{
    return kc == 0x29u || kc == 0x2Bu || kc == 0x16u || kc == 0x15u ||
           kc == 0x4Cu || kc == 0x2Du || kc == 0x2Eu;
}

static bool parse_hex_rgb(const char *s, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (s[0] == '#') {
        s++;
    }
    if (strlen(s) != 6) {
        return false;
    }
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 16);
    if (!end || *end != '\0') {
        return false;
    }
    *r = (uint8_t)((v >> 16) & 0xFFu);
    *g = (uint8_t)((v >> 8) & 0xFFu);
    *b = (uint8_t)(v & 0xFFu);
    return true;
}

static const char *lookup_key_label(uint8_t mod, uint8_t code, char *tmp, size_t tmpsz)
{
    for (size_t i = 0; i < sizeof(k_key_names) / sizeof(k_key_names[0]); i++) {
        if (k_key_names[i].mod == mod && k_key_names[i].code == code) {
            return k_key_names[i].name;
        }
    }
    snprintf(tmp, tmpsz, "MOD:0x%02X/KC:0x%02X", mod, code);
    return tmp;
}

static bool parse_key_spec(const char *s, uint8_t *mod_out, uint8_t *code_out)
{
    for (size_t i = 0; i < sizeof(k_key_names) / sizeof(k_key_names[0]); i++) {
        if (!strcasecmp(s, k_key_names[i].name)) {
            *mod_out  = k_key_names[i].mod;
            *code_out = k_key_names[i].code;
            return true;
        }
    }
    if (!strncasecmp(s, "0x", 2)) {
        char *end = NULL;
        unsigned long v = strtoul(s, &end, 16);
        if (end && *end == '\0' && v <= 0xFFu) {
            *mod_out  = 0u;
            *code_out = (uint8_t)v;
            return true;
        }
    }
    return false;
}

static const char *format_fn_binding(uint8_t fa, uint8_t fc, char *buf, size_t bufsz)
{
    if (fa == 0u && fc == 0u) {
        return "default";
    }
    if (fa == FN_ATTR_NONE) {
        return "NONE (disabled)";
    }
    if (fa == FN_ATTR_CONSUMER) {
        if (fc >= 1u && fc <= FN_CONSUMER_MAX) {
            return k_consumer_names[fc - 1u];
        }
        snprintf(buf, bufsz, "MEDIA_%u", fc);
        return buf;
    }
    static const struct { uint8_t bit; const char *name; } k_mods[8] = {
        { 0x01u, "LCTRL" }, { 0x02u, "LSHIFT" }, { 0x04u, "LALT" }, { 0x08u, "LWIN" },
        { 0x10u, "RCTRL" }, { 0x20u, "RSHIFT" }, { 0x40u, "RALT" }, { 0x80u, "RWIN" }
    };
    buf[0] = '\0';
    for (size_t i = 0; i < 8; i++) {
        if (fa & k_mods[i].bit) {
            if (buf[0] != '\0') strncat(buf, "+", bufsz - strlen(buf) - 1);
            strncat(buf, k_mods[i].name, bufsz - strlen(buf) - 1);
        }
    }
    if (fc != 0u) {
        char ktmp[32];
        const char *kl = lookup_key_label(0u, fc, ktmp, sizeof(ktmp));
        if (buf[0] != '\0') strncat(buf, "+", bufsz - strlen(buf) - 1);
        strncat(buf, kl, bufsz - strlen(buf) - 1);
    }
    return buf;
}

static bool parse_fn_spec(const char *s, uint8_t *attr_out, uint8_t *code_out)
{
    if (!s || !*s) return false;
    if (!strcasecmp(s, "DEFAULT")) {
        *attr_out = FN_ATTR_DEFAULT;
        *code_out = 0u;
        return true;
    }
    if (!strcasecmp(s, "NONE") || !strcasecmp(s, "DISABLED") || !strcasecmp(s, "OFF")) {
        *attr_out = FN_ATTR_NONE;
        *code_out = 0u;
        return true;
    }
    for (uint8_t i = 0; i < FN_CONSUMER_MAX; i++) {
        if (!strcasecmp(s, k_consumer_names[i])) {
            *attr_out = FN_ATTR_CONSUMER;
            *code_out = (uint8_t)(i + 1u);
            return true;
        }
    }

    char copy[128];
    snprintf(copy, sizeof(copy), "%s", s);
    uint8_t mod_acc = 0u;
    uint8_t kc_acc  = 0u;
    bool saw_kc = false;
    char *saveptr = NULL;
    for (char *tok = strtok_r(copy, "+", &saveptr); tok != NULL; tok = strtok_r(NULL, "+", &saveptr)) {
        uint8_t m = 0u, c = 0u;
        if (!parse_key_spec(tok, &m, &c) || (m == 0u && c == 0u)) {
            return false;
        }
        if (m != 0u && c == 0u) {
            mod_acc |= m;
        } else {
            if (saw_kc) return false;
            kc_acc = c;
            saw_kc = true;
        }
    }
    if (mod_acc == 0u && !saw_kc) return false;
    if (mod_acc >= FN_ATTR_NONE) return false;
    *attr_out = mod_acc;
    *code_out = kc_acc;
    return true;
}

/* Check whether a hidraw descriptor contains Feature Report IDs 0x05 and 0x08 */
static bool descriptor_has_vendor_reports(int fd)
{
    int desc_size = 0;
    struct hidraw_report_descriptor rpt_desc;

    if (ioctl(fd, HIDIOCGRDESCSIZE, &desc_size) < 0 || desc_size <= 0 || desc_size > HID_MAX_DESCRIPTOR_SIZE) {
        return false;
    }
    memset(&rpt_desc, 0, sizeof(rpt_desc));
    rpt_desc.size = (uint32_t)desc_size;
    if (ioctl(fd, HIDIOCGRDESC, &rpt_desc) < 0) {
        return false;
    }

    bool has_05 = false, has_08 = false;
    for (int i = 0; i + 1 < desc_size; i++) {
        if (rpt_desc.value[i] == 0x85u) {
            if (rpt_desc.value[i + 1] == REPORT_ID_ISP)    has_05 = true;
            if (rpt_desc.value[i + 1] == REPORT_ID_VENDOR) has_08 = true;
        }
    }
    return has_05 && has_08;
}

static int open_chimera_hidraw(char *path_out, size_t path_sz)
{
    DIR *d = opendir("/sys/class/hidraw");
    if (!d) {
        perror("opendir(/sys/class/hidraw)");
        return -1;
    }

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "hidraw", 6) != 0) {
            continue;
        }
        char devpath[300];
        snprintf(devpath, sizeof(devpath), "/dev/%s", ent->d_name);
        int fd = open(devpath, O_RDWR);
        if (fd < 0) {
            continue;
        }

        struct hidraw_devinfo info;
        memset(&info, 0, sizeof(info));
        if (ioctl(fd, HIDIOCGRAWINFO, &info) == 0 &&
            info.bustype == BUS_USB &&
            (uint16_t)info.vendor == CHIMERA_VID &&
            (uint16_t)info.product == CHIMERA_PID &&
            descriptor_has_vendor_reports(fd)) {
            if (path_out) {
                snprintf(path_out, path_sz, "%s", devpath);
            }
            closedir(d);
            return fd;
        }
        close(fd);
    }

    closedir(d);
    fprintf(stderr, "Error: Chimera KM7 vendor HID interface (3402:0301) not found or permission denied.\n");
    return -1;
}

static int hid_set_feature(int fd, const uint8_t *buf, size_t len)
{
    uint8_t tmp[64];
    if (len > sizeof(tmp)) {
        return -EINVAL;
    }
    for (int attempt = 0; attempt < 3; attempt++) {
        memcpy(tmp, buf, len);
        int rc = ioctl(fd, HIDIOCSFEATURE(len), tmp);
        if (rc >= 0) {
            return rc;
        }
        if (attempt < 2 && (errno == ETIMEDOUT || errno == EPROTO || errno == EAGAIN || errno == EPIPE)) {
            usleep(4000u * (unsigned)(attempt + 1));
            continue;
        }
        return rc;
    }
    return -1;
}

static int hid_get_feature(int fd, uint8_t report_id, uint8_t *buf, size_t len)
{
    for (int attempt = 0; attempt < 3; attempt++) {
        memset(buf, 0, len);
        buf[0] = report_id;
        int rc = ioctl(fd, HIDIOCGFEATURE(len), buf);
        if (rc >= 0) {
            return rc;
        }
        if (attempt < 2 && (errno == ETIMEDOUT || errno == EPROTO || errno == EAGAIN || errno == EPIPE)) {
            usleep(4000u * (unsigned)(attempt + 1));
            continue;
        }
        return rc;
    }
    return -1;
}

/* Send 24 zones using the 3-packet 0x08 0xF8 stream (works on BOTH stock & GPLv3 firmware!) */
static int send_24_zones_stream(int fd, const uint8_t rgb[CHIMERA_RGB_ZONES][3])
{
    static const uint8_t bases[3]  = { 0, 9, 18 };
    static const uint8_t counts[3] = { 9, 9,  6 };

    for (int pkt = 0; pkt < 3; pkt++) {
        uint8_t buf[REPORT_VENDOR_TOTAL_LEN];
        memset(buf, 0, sizeof(buf));
        buf[0] = REPORT_ID_VENDOR;
        buf[1] = CMD08_STOCK_ZONE_STREAM;
        buf[2] = CMD08_STOCK_ZONE_SUB;
        buf[3] = (uint8_t)(pkt + 1);
        for (uint8_t i = 0; i < counts[pkt]; i++) {
            uint8_t z = (uint8_t)(bases[pkt] + i);
            buf[6 + i * 3 + 0] = rgb[z][0];
            buf[6 + i * 3 + 1] = rgb[z][1];
            buf[6 + i * 3 + 2] = rgb[z][2];
        }
        if (hid_set_feature(fd, buf, sizeof(buf)) < 0) {
            perror("HIDIOCSFEATURE(0x08 zone stream)");
            return -1;
        }
        usleep(2000);
    }
    return 0;
}

static int cmd_info(int fd, const char *devpath)
{
    char raw_name[128] = {0};
    ioctl(fd, HIDIOCGRAWNAME(sizeof(raw_name) - 1), raw_name);

    uint8_t rx[REPORT_VENDOR_TOTAL_LEN];
    if (hid_get_feature(fd, REPORT_ID_VENDOR, rx, sizeof(rx)) < 0) {
        perror("HIDIOCGFEATURE(0x08)");
        return 1;
    }

    bool is_gpl = (rx[13] & STATUS_FLAG_GPL_FIRMWARE) != 0 &&
                  memcmp(&rx[14], "GPLv3", 5) == 0;

    printf("Device Path : %s\n", devpath);
    printf("USB Name    : %s (VID:PID %04x:%04x)\n", raw_name, CHIMERA_VID, CHIMERA_PID);
    printf("Signature   : %02X %02X | RGB Zones: %u\n", rx[1], rx[2], rx[3]);
    if (is_gpl) {
        printf("Firmware    : Chimera KM7 Open-Source GPLv3 v%u.%u.%u (True-1000 Hz Eager Debounce)\n", rx[4], rx[5], rx[27]);
        printf("RGB Mode    : %s (%u) | Brightness: %u/4 | Speed: %u/4\n",
               mode_to_str(rx[6]), rx[6], rx[7], rx[8]);
        printf("Static RGB  : #%02X%02X%02X (preset %u)%s\n",
               rx[10], rx[11], rx[12], rx[9],
               (rx[13] & STATUS_FLAG_LED_MUTED) ? " [MUTED]" : "");
        printf("Toggles     : Win-Lock=%s, WASD-Swap=%s, Mouse-KA=%s, NumLock-KA=%s\n",
               (rx[13] & STATUS_FLAG_WIN_LOCK) ? "ON" : "off",
               (rx[13] & STATUS_FLAG_WASD_SWAP) ? "ON" : "off",
               (rx[13] & STATUS_FLAG_MOUSE_KA) ? "ON" : "off",
               (rx[13] & STATUS_FLAG_NUMLOCK_KA) ? "ON" : "off");
        printf("EEPROM      : %s (SaveCount=%u, DirtyMask=0x%02X, EditZone=Z%u)\n",
               rx[20] ? "UNSAVED CHANGES (Press Fn+S or run 'save')"
                      : (rx[19] ? "SAVED" : "FACTORY_DEFAULT (Press Fn+S or run 'save')"),
               rx[19], rx[20], rx[21]);
        if (rx[4] > 2 || (rx[4] == 2 && rx[5] >= 4)) {
            uint8_t locked = (rx[13] & STATUS_FLAG_KBD_LOCKED) ? 1u : 0u;
            printf("Kbd Lock    : %s | Password=%s",
                   locked ? "LOCKED (3 LEDs Flashing — Type Password + Enter on Keyboard!)" : "UNLOCKED",
                   rx[23] ? "SET" : "NONE");
            if (rx[23]) printf(" (%u keys)", rx[23]);
            if (rx[22] == SECURITY_SLOT_NONE) printf(" | Trigger=Fn+Delete\n");
            else printf(" | Trigger=%sSlot %u\n", rx[25] ? "Fn+" : "", rx[22]);
            uint8_t tdelay = (rx[4] > 2 || (rx[4] == 2 && rx[5] >= 5)) && rx[26] ? rx[26] : TYPER_DELAY_DEFAULT_MS;
            printf("Text Macros : %u/%u active | Speed=%u ms/phase (%s)\n",
                   rx[24], MACRO_SLOTS, tdelay,
                   tdelay <= 2u ? "Fast 1000Hz Stream" : "KVM/Remote-Desktop Compat");
        }

        uint8_t kq[REPORT_VENDOR_TOTAL_LEN] = {0};
        uint8_t krx[REPORT_VENDOR_TOTAL_LEN] = {0};
        kq[0] = REPORT_ID_VENDOR;
        kq[1] = CMD08_GPL_GET_KEEPAWAKE;
        if (hid_set_feature(fd, kq, sizeof(kq)) >= 0 &&
            hid_get_feature(fd, REPORT_ID_VENDOR, krx, sizeof(krx)) >= 0 &&
            krx[1] == CMD08_GPL_GET_KEEPAWAKE) {
            uint16_t mint  = (uint16_t)krx[3] | ((uint16_t)krx[4] << 8);
            uint16_t mstep = (uint16_t)krx[5] | ((uint16_t)krx[21] << 8);
            uint16_t nint  = (uint16_t)krx[10] | ((uint16_t)krx[11] << 8);
            uint16_t mcd   = (uint16_t)krx[16] | ((uint16_t)krx[17] << 8);
            uint16_t ncd   = (uint16_t)krx[18] | ((uint16_t)krx[19] << 8);
            printf("Keep-Awake  : BootDemo=%s | Mouse=%s (%us, step=%upx, Z%u #%02X%02X%02X, next=%us) | NumLock=%s (%us, Z%u #%02X%02X%02X, next=%us)\n",
                   (krx[2] & KA_FLAG_BOOT_DEMO) ? "ON" : "off",
                   (krx[2] & KA_FLAG_MOUSE_EN) ? "ON" : "off",
                   mint, mstep, krx[6], krx[7], krx[8], krx[9], mcd,
                   (krx[2] & KA_FLAG_NUMLOCK_EN) ? "ON" : "off",
                   nint, krx[12], krx[13], krx[14], krx[15], ncd);
        }

        printf("Live Zones  :");
        for (uint8_t start = 0; start < CHIMERA_RGB_ZONES; start = (uint8_t)(start + 9u)) {
            uint8_t q[REPORT_VENDOR_TOTAL_LEN] = {0};
            q[0] = REPORT_ID_VENDOR;
            q[1] = CMD08_GPL_READ_ZONES;
            q[2] = start;
            if (hid_set_feature(fd, q, sizeof(q)) >= 0 &&
                hid_get_feature(fd, REPORT_ID_VENDOR, rx, sizeof(rx)) >= 0 &&
                rx[1] == CMD08_GPL_READ_ZONES) {
                uint8_t cnt = (rx[3] <= 9u) ? rx[3] : 9u;
                for (uint8_t i = 0; i < cnt; i++) {
                    uint8_t z = (uint8_t)(rx[2] + i);
                    if (z >= CHIMERA_RGB_ZONES) break;
                    if (z % 6 == 0) printf("\n  ");
                    printf("Z%02u:#%02X%02X%02X  ",
                           z, rx[4 + i * 3], rx[5 + i * 3], rx[6 + i * 3]);
                }
            }
        }
        printf("\n");
    } else {
        printf("Firmware    : Stock Sino Wealth / BY Tech OEM\n");
    }
    return 0;
}

static int cmd_keymap_dump(int fd)
{
    printf("Slot  Col(Pin)  Row(Pin)   Raw Bytes       Base Layer          Fn Layer\n");
    printf("----  --------  --------   -----------     ------------------  ------------------------\n");

    for (uint8_t start = 0; start < CHIMERA_KEYMAP_SLOTS; start = (uint8_t)(start + 7u)) {
        uint8_t q[REPORT_VENDOR_TOTAL_LEN] = {0};
        uint8_t rx[REPORT_VENDOR_TOTAL_LEN] = {0};
        q[0] = REPORT_ID_VENDOR;
        q[1] = CMD08_GPL_READ_KEYMAP;
        q[2] = start;
        if (hid_set_feature(fd, q, sizeof(q)) < 0 ||
            hid_get_feature(fd, REPORT_ID_VENDOR, rx, sizeof(rx)) < 0) {
            perror("Keymap HID query failed");
            return 1;
        }
        if (rx[1] != CMD08_GPL_READ_KEYMAP) {
            fprintf(stderr, "Error: Keymap read not supported (stock firmware currently active).\n");
            return 1;
        }
        uint8_t cnt = (rx[3] <= 7u) ? rx[3] : 7u;
        for (uint8_t i = 0; i < cnt; i++) {
            uint8_t slot = (uint8_t)(rx[2] + i);
            if (slot >= CHIMERA_KEYMAP_SLOTS) break;
            uint8_t col  = (uint8_t)(slot / 6u);
            uint8_t row  = (uint8_t)(slot % 6u);
            const uint8_t *e = &rx[4 + i * 4];
            char tmp[32], fntmp[64];
            const char *label = (slot == CHIMERA_SLOT_FN)
                                ? "FN (Hardware Layer)"
                                : lookup_key_label(e[1], e[2], tmp, sizeof(tmp));
            const char *fn_lbl = (slot == CHIMERA_SLOT_FN)
                                 ? "-"
                                 : format_fn_binding(e[0], e[3], fntmp, sizeof(fntmp));
            if (slot == CHIMERA_SLOT_FN || e[0] || e[1] || e[2] || e[3]) {
                printf("%3u   %2u (%s)  %u (%s)   %02X %02X %02X %02X     %-18s  %s\n",
                       slot, col, k_col_pins[col], row, k_row_pins[row],
                       e[0], e[1], e[2], e[3], label, fn_lbl);
            }
        }
    }
    return 0;
}

static int find_slot_by_key(int fd, uint8_t mod, uint8_t code)
{
    for (uint8_t start = 0; start < CHIMERA_KEYMAP_SLOTS; start = (uint8_t)(start + 7u)) {
        uint8_t q[REPORT_VENDOR_TOTAL_LEN] = {0};
        uint8_t rx[REPORT_VENDOR_TOTAL_LEN] = {0};
        q[0] = REPORT_ID_VENDOR;
        q[1] = CMD08_GPL_READ_KEYMAP;
        q[2] = start;
        if (hid_set_feature(fd, q, sizeof(q)) < 0 ||
            hid_get_feature(fd, REPORT_ID_VENDOR, rx, sizeof(rx)) < 0 ||
            rx[1] != CMD08_GPL_READ_KEYMAP) {
            return -1;
        }
        uint8_t cnt = (rx[3] <= 7u) ? rx[3] : 7u;
        for (uint8_t i = 0; i < cnt; i++) {
            uint8_t slot = (uint8_t)(rx[2] + i);
            if (slot >= CHIMERA_KEYMAP_SLOTS) break;
            const uint8_t *e = &rx[4 + i * 4];
            if (slot != CHIMERA_SLOT_FN && e[1] == mod && e[2] == code) {
                return (int)slot;
            }
        }
    }
    return -1;
}

/* Convert ASCII password character to base US-QWERTY HID keycode (0x04..0x38) */
static uint8_t ascii_char_to_base_kc(char ch)
{
    if (ch >= 'a' && ch <= 'z') return (uint8_t)(0x04u + (uint8_t)(ch - 'a'));
    if (ch >= 'A' && ch <= 'Z') return (uint8_t)(0x04u + (uint8_t)(ch - 'A'));
    if (ch >= '1' && ch <= '9') return (uint8_t)(0x1Eu + (uint8_t)(ch - '1'));
    if (ch == '0') return 0x27u;
    switch (ch) {
    case ' ': return 0x2Cu;
    case '-': case '_': return 0x2Du;
    case '=': case '+': return 0x2Eu;
    case '[': case '{': return 0x2Fu;
    case ']': case '}': return 0x30u;
    case '\\': case '|': return 0x31u;
    case ';': case ':': return 0x33u;
    case '\'': case '"': return 0x34u;
    case '`': case '~': return 0x35u;
    case ',': case '<': return 0x36u;
    case '.': case '>': return 0x37u;
    case '/': case '?': return 0x38u;
    case '!': return 0x1Eu; case '@': return 0x1Fu; case '#': return 0x20u;
    case '$': return 0x21u; case '%': return 0x22u; case '^': return 0x23u;
    case '&': return 0x24u; case '*': return 0x25u; case '(': return 0x26u;
    case ')': return 0x27u;
    default:  return 0u;
    }
}

static size_t unescape_macro_text(const char *src, uint8_t *dst, size_t max_len)
{
    size_t out = 0;
    for (size_t i = 0; src[i] != '\0' && out < max_len; i++) {
        if (src[i] == '\\' && src[i + 1] != '\0') {
            char nx = src[++i];
            if (nx == 'n') dst[out++] = (uint8_t)'\n';
            else if (nx == 't') dst[out++] = (uint8_t)'\t';
            else if (nx == '\\') dst[out++] = (uint8_t)'\\';
            else dst[out++] = (uint8_t)nx;
        } else {
            dst[out++] = (uint8_t)src[i];
        }
    }
    return out;
}

static int cmd_macro_list(int fd)
{
    uint8_t q[REPORT_VENDOR_TOTAL_LEN] = {0};
    uint8_t sec[REPORT_VENDOR_TOTAL_LEN] = {0};
    q[0] = REPORT_ID_VENDOR;
    q[1] = CMD08_GPL_GET_SECURITY;
    if (hid_set_feature(fd, q, sizeof(q)) < 0 ||
        hid_get_feature(fd, REPORT_ID_VENDOR, sec, sizeof(sec)) < 0 ||
        sec[1] != CMD08_GPL_GET_SECURITY) {
        fprintf(stderr, "Error: Macro query requires GPLv3 firmware v2.4+.\n");
        return 1;
    }
    if (sec[2]) {
        printf("Keyboard is currently LOCKED — unlock on keyboard before reading macro text.\n");
        return 0;
    }
    printf("Inter-Key Macro Speed: %u ms/phase (Fn+8 Faster / Fn+9 Slower / 'macro speed 1..20')\n\n",
           sec[28] ? sec[28] : TYPER_DELAY_DEFAULT_MS);
    printf("Macro  Trigger (Fn+Key)   Len   Text\n");
    printf("-----  ----------------   ---   ------------------------------------------------\n");
    for (uint8_t idx = 0; idx < MACRO_SLOTS; idx++) {
        uint8_t tk  = sec[8u + idx];
        uint8_t len = sec[18u + idx];
        char tmp[32];
        if (!tk || !len) {
            printf(" #%2u   (empty)              0   -\n", (unsigned)(idx + 1u));
            continue;
        }
        uint8_t text[MACRO_TEXT_MAX + 1] = {0};
        for (uint8_t off = 0; off < len; off = (uint8_t)(off + MACRO_CHUNK_MAX)) {
            uint8_t mq[REPORT_VENDOR_TOTAL_LEN] = {0};
            uint8_t mr[REPORT_VENDOR_TOTAL_LEN] = {0};
            mq[0] = REPORT_ID_VENDOR;
            mq[1] = CMD08_GPL_READ_MACRO;
            mq[2] = idx;
            mq[3] = off;
            if (hid_set_feature(fd, mq, sizeof(mq)) < 0 ||
                hid_get_feature(fd, REPORT_ID_VENDOR, mr, sizeof(mr)) < 0 ||
                mr[1] != CMD08_GPL_READ_MACRO) {
                break;
            }
            uint8_t cnt = mr[6];
            for (uint8_t k = 0; k < cnt && (size_t)(off + k) < MACRO_TEXT_MAX; k++) {
                text[off + k] = mr[7u + k];
            }
        }
        printf(" #%2u   Fn + %-12s  %3u   \"", (unsigned)(idx + 1u),
               lookup_key_label(0u, tk, tmp, sizeof(tmp)), len);
        for (uint8_t k = 0; k < len; k++) {
            if (text[k] == '\n') fputs("\\n", stdout);
            else if (text[k] == '\t') fputs("\\t", stdout);
            else fputc(text[k], stdout);
        }
        fputs("\"\n", stdout);
    }
    return 0;
}

static int resolve_any_slot(int fd, const char *arg)
{
    if (!arg || !*arg) return -1;
    if (!strcasecmp(arg, "FN")) {
        return (int)CHIMERA_SLOT_FN;
    }
    char *end = NULL;
    long sv = strtol(arg, &end, 10);
    if (end && *end == '\0' && sv >= 0 && sv < (long)CHIMERA_KEYMAP_SLOTS) {
        return (int)sv;
    }
    uint8_t fmod = 0, fcode = 0;
    if (parse_key_spec(arg, &fmod, &fcode)) {
        return find_slot_by_key(fd, fmod, fcode);
    }
    return -1;
}

static int resolve_mutable_slot(int fd, const char *arg)
{
    int slot = resolve_any_slot(fd, arg);
    return (slot >= 0 && slot != (int)CHIMERA_SLOT_FN) ? slot : -1;
}

static int read_slot_zones(int fd, uint8_t zmap[CHIMERA_KEYMAP_SLOTS])
{
    memset(zmap, 0, CHIMERA_KEYMAP_SLOTS);
    for (uint8_t start = 0; start < CHIMERA_KEYMAP_SLOTS; start = (uint8_t)(start + 28u)) {
        uint8_t q[REPORT_VENDOR_TOTAL_LEN] = { REPORT_ID_VENDOR, CMD08_GPL_READ_ZMAP, start };
        uint8_t rx[REPORT_VENDOR_TOTAL_LEN] = {0};
        if (hid_set_feature(fd, q, sizeof(q)) < 0 ||
            hid_get_feature(fd, REPORT_ID_VENDOR, rx, sizeof(rx)) < 0 ||
            rx[1] != CMD08_GPL_READ_ZMAP) {
            return -1;
        }
        uint8_t cnt = (rx[3] <= 28u) ? rx[3] : 28u;
        for (uint8_t i = 0; i < cnt && (uint8_t)(rx[2] + i) < CHIMERA_KEYMAP_SLOTS; i++) {
            zmap[rx[2] + i] = rx[4 + i];
        }
    }
    return 0;
}

static int cmd_rgb_zonemap(int fd)
{
    uint8_t zmap[CHIMERA_KEYMAP_SLOTS];
    if (read_slot_zones(fd, zmap) < 0) {
        fprintf(stderr, "Error: Zone-map read requires GPLv3 firmware v2.5.1+.\n");
        return 1;
    }
    uint8_t km[CHIMERA_KEYMAP_SLOTS][4] = {{0}};
    for (uint8_t start = 0; start < CHIMERA_KEYMAP_SLOTS; start = (uint8_t)(start + 7u)) {
        uint8_t q[REPORT_VENDOR_TOTAL_LEN] = { REPORT_ID_VENDOR, CMD08_GPL_READ_KEYMAP, start };
        uint8_t rx[REPORT_VENDOR_TOTAL_LEN] = {0};
        if (hid_set_feature(fd, q, sizeof(q)) >= 0 &&
            hid_get_feature(fd, REPORT_ID_VENDOR, rx, sizeof(rx)) >= 0 &&
            rx[1] == CMD08_GPL_READ_KEYMAP) {
            uint8_t cnt = (rx[3] <= 7u) ? rx[3] : 7u;
            for (uint8_t i = 0; i < cnt && (uint8_t)(rx[2] + i) < CHIMERA_KEYMAP_SLOTS; i++) {
                memcpy(km[rx[2] + i], &rx[4 + i * 4], 4);
            }
        }
    }
    printf("LED Zone  Keys Mapped to This Physical LED (Tip: run 'rgb spotlight <0..23>' to light 1 LED!)\n");
    printf("--------  ----------------------------------------------------------------------------------\n");
    for (uint8_t z = 0; z < CHIMERA_RGB_ZONES; z++) {
        printf("  Z%02u     ", z);
        bool any = false;
        for (uint8_t s = 0; s < CHIMERA_KEYMAP_SLOTS; s++) {
            if (zmap[s] != z) continue;
            if (s != CHIMERA_SLOT_FN && !km[s][1] && !km[s][2]) continue;
            char tmp[32];
            const char *lbl = (s == CHIMERA_SLOT_FN) ? "FN" : lookup_key_label(km[s][1], km[s][2], tmp, sizeof(tmp));
            printf("%s%s(S%u)", any ? ", " : "", lbl, s);
            any = true;
        }
        if (!any) printf("(no active keys mapped)");
        printf("\n");
    }
    return 0;
}

static void print_usage(const char *prog)
{
    printf(
        "chimera-km7-ctl v2.5.3 (GPLv3) — Linux Control CLI for iBUYPOWER Chimera KM7 (3402:0301)\n\n"
        "Usage:\n"
        "  %s info\n"
        "  %s rgb mode <off|wave|static|breathe|spectrum|custom|ripple|heatmap> [--brightness 0..4] [--speed 0..4] [--color RRGGBB] [--save]\n"
        "  %s rgb color <RRGGBB>\n"
        "  %s rgb zone <0..23|all> <RRGGBB>\n"
        "  %s rgb spotlight <0..23|all|off> [RRGGBB] (Non-destructive 1-LED spotlight overlay; 'off' restores active RGB mode)\n"
        "  %s rgb zonemap                      (Show which keys are mapped to each physical LED zone Z00..Z23)\n"
        "  %s rgb map-key <SLOT|KEY> <0..23> [--save]\n"
        "  %s rgb gradient <RRGGBB_start> <RRGGBB_end>\n"
        "  %s rgb hw\n"
        "  %s keepawake status\n"
        "  %s keepawake set [--mouse on|off] [--boot-demo on|off] [--mouse-interval SEC] [--mouse-step 1..1000]\n"
        "                   [--mouse-zone 0..23] [--mouse-color RRGGBB] [--numlock on|off]\n"
        "                   [--numlock-interval SEC] [--numlock-zone 0..23] [--numlock-color RRGGBB] [--save]\n"
        "  %s keepawake <demo|pulse-mouse|pulse-numlock|type-config|type-guide>\n"
        "  %s locks [--winlock on|off] [--wasd on|off] [--mute on|off] [--save]\n"
        "  %s lock status\n"
        "  %s lock set [--key <SLOT|KEY|NONE>] [--fn on|off] [--password <STR>] [--save]\n"
        "  %s lock now\n"
        "  %s macro list\n"
        "  %s macro speed <1..20> [--save]\n"
        "  %s macro set <1..10> --key <KEY> --text \"<TEXT>\" [--save]\n"
        "  %s macro clear <1..10> [--save]\n"
        "  %s macro play <1..10>\n"
        "  %s keymap dump\n"
        "  %s keymap set <slot_0..125|FROM_KEY> <TO_KEY> [--save]\n"
        "  %s keymap set-fn <slot_0..125|FROM_KEY> <DEFAULT|NONE|MEDIA_*|[MOD+]KEY> [--save]\n"
        "  %s save               (Explicitly save all live settings, macros, password & dual-layer keymap, same as Fn+S)\n"
        "  %s reload             (Reload last saved profile from EEPROM, same as Fn+R)\n"
        "  %s reset [--save]     (Reset defaults in RAM; add --save to write defaults to EEPROM)\n"
        "  %s type-config        (Have keyboard type out live config as text, same as Fn+P)\n"
        "  %s type-guide         (Have keyboard type out Quick Guide as text, same as Fn+H)\n"
        "  %s bootloader\n",
        prog, prog, prog, prog, prog, prog, prog, prog, prog, prog,
        prog, prog, prog, prog, prog, prog, prog, prog, prog, prog,
        prog, prog, prog, prog, prog, prog, prog, prog, prog, prog);
}

int main(int argc, char **argv)
{
    if (argc < 2 || !strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")) {
        print_usage(argv[0]);
        return 0;
    }
    if (!strcmp(argv[1], "-V") || !strcmp(argv[1], "--version")) {
        printf("chimera-km7-ctl 2.5.3 (GNU GPLv3+)\n");
        return 0;
    }

    char devpath[300] = {0};
    int fd = open_chimera_hidraw(devpath, sizeof(devpath));
    if (fd < 0) {
        return 1;
    }

    int rc = 0;

    if (!strcmp(argv[1], "info")) {
        rc = cmd_info(fd, devpath);
    } else if (!strcmp(argv[1], "rgb") && argc >= 3) {
        if (!strcmp(argv[2], "hw")) {
            uint8_t buf[REPORT_VENDOR_TOTAL_LEN] = {0};
            buf[0] = REPORT_ID_VENDOR;
            buf[1] = CMD08_STOCK_SW_MODE;
            buf[2] = CMD08_STOCK_SW_SUB;
            buf[3] = 1u;
            if (hid_set_feature(fd, buf, sizeof(buf)) < 0) {
                perror("HIDIOCSFEATURE");
                rc = 1;
            } else {
                printf("Switched RGB back to onboard hardware animation mode.\n");
            }
        } else if (!strcmp(argv[2], "color") && argc >= 4) {
            uint8_t r, g, b;
            if (!parse_hex_rgb(argv[3], &r, &g, &b)) {
                fprintf(stderr, "Invalid hex color '%s' (expected RRGGBB).\n", argv[3]);
                rc = 1;
            } else {
                uint8_t zones[CHIMERA_RGB_ZONES][3];
                for (size_t i = 0; i < CHIMERA_RGB_ZONES; i++) {
                    zones[i][0] = r;
                    zones[i][1] = g;
                    zones[i][2] = b;
                }
                rc = send_24_zones_stream(fd, zones) < 0 ? 1 : 0;
                if (!rc) printf("Set all 24 RGB zones to #%02X%02X%02X.\n", r, g, b);
            }
        } else if (!strcmp(argv[2], "gradient") && argc >= 5) {
            uint8_t r1, g1, b1, r2, g2, b2;
            if (!parse_hex_rgb(argv[3], &r1, &g1, &b1) || !parse_hex_rgb(argv[4], &r2, &g2, &b2)) {
                fprintf(stderr, "Invalid gradient colors (expected RRGGBB RRGGBB).\n");
                rc = 1;
            } else {
                uint8_t zones[CHIMERA_RGB_ZONES][3];
                for (int i = 0; i < (int)CHIMERA_RGB_ZONES; i++) {
                    zones[i][0] = (uint8_t)(r1 + ((int)r2 - (int)r1) * i / ((int)CHIMERA_RGB_ZONES - 1));
                    zones[i][1] = (uint8_t)(g1 + ((int)g2 - (int)g1) * i / ((int)CHIMERA_RGB_ZONES - 1));
                    zones[i][2] = (uint8_t)(b1 + ((int)b2 - (int)b1) * i / ((int)CHIMERA_RGB_ZONES - 1));
                }
                rc = send_24_zones_stream(fd, zones) < 0 ? 1 : 0;
                if (!rc) printf("Applied 24-zone gradient #%02X%02X%02X -> #%02X%02X%02X.\n", r1, g1, b1, r2, g2, b2);
            }
        } else if (!strcmp(argv[2], "zonemap")) {
            rc = cmd_rgb_zonemap(fd);
        } else if (!strcmp(argv[2], "spotlight") && argc >= 4) {
            if (!strcasecmp(argv[3], "off") || !strcasecmp(argv[3], "exit")) {
                uint8_t ex[REPORT_VENDOR_TOTAL_LEN] = {
                    REPORT_ID_VENDOR, CMD08_GPL_SET_ZONE, 0u, 0u, 0u, 0u, SET_ZONE_FLUSH_SPOT_EXIT
                };
                if (hid_set_feature(fd, ex, sizeof(ex)) < 0) {
                    perror("HIDIOCSFEATURE");
                    rc = 1;
                } else {
                    printf("Exited spotlight overlay and restored active RGB mode & custom palette.\n");
                }
            } else {
                int zv = -1;
                if (!strcasecmp(argv[3], "all")) {
                    zv = 0xFF;
                } else if (!parse_int_range(argv[3], 0, (int)CHIMERA_RGB_ZONES - 1, &zv)) {
                    fprintf(stderr, "Spotlight target must be 0..23, 'all', or 'off'.\n");
                    close(fd);
                    return 1;
                }
                uint8_t r = 255u, g = 255u, b = 255u;
                if (argc >= 5 && !parse_hex_rgb(argv[4], &r, &g, &b)) {
                    fprintf(stderr, "Invalid hex color '%s' (expected RRGGBB).\n", argv[4]);
                    close(fd);
                    return 1;
                }
                uint8_t lit[REPORT_VENDOR_TOTAL_LEN] = {
                    REPORT_ID_VENDOR, CMD08_GPL_SET_ZONE, (uint8_t)zv, r, g, b, SET_ZONE_FLUSH_SPOTLIGHT
                };
                if (hid_set_feature(fd, lit, sizeof(lit)) < 0) {
                    perror("HIDIOCSFEATURE");
                    rc = 1;
                } else if (zv == 0xFF) {
                    printf("Spotlit ALL 24 LEDs (#%02X%02X%02X; non-destructive overlay — run 'rgb spotlight off' to exit).\n", r, g, b);
                } else {
                    printf("Spotlit ONLY physical LED Z%02d (#%02X%02X%02X; other 23 LEDs OFF, custom palette preserved — run 'rgb spotlight off' to exit).\n",
                           zv, r, g, b);
                }
            }
        } else if (!strcmp(argv[2], "map-key") && argc >= 5) {
            int slot = resolve_any_slot(fd, argv[3]);
            int zv   = -1;
            if (slot < 0) {
                fprintf(stderr, "Error: Could not resolve matrix slot/key '%s'.\n", argv[3]);
                close(fd);
                return 1;
            }
            if (!parse_int_range(argv[4], 0, (int)CHIMERA_RGB_ZONES - 1, &zv)) {
                fprintf(stderr, "Error: LED zone must be 0..23.\n");
                close(fd);
                return 1;
            }
            uint8_t save = (argc >= 6 && !strcmp(argv[5], "--save")) ? 1u : 0u;
            uint8_t tx[REPORT_VENDOR_TOTAL_LEN] = {
                REPORT_ID_VENDOR, CMD08_GPL_WRITE_ZMAP, (uint8_t)slot, 1u, save, (uint8_t)zv
            };
            if (hid_set_feature(fd, tx, sizeof(tx)) < 0) {
                perror("HIDIOCSFEATURE(WRITE_ZMAP)");
                rc = 1;
            } else {
                if (save) usleep(45000);
                printf("Mapped matrix slot %d (%s) -> LED Zone Z%02d%s.\n",
                       slot, argv[3], zv, save ? " (saved to EEPROM)" : " (live in RAM; press Fn+S or pass --save to persist)");
            }
        } else if (!strcmp(argv[2], "zone") && argc >= 5) {
            uint8_t r, g, b;
            uint8_t z = 0xFFu;
            if (strcasecmp(argv[3], "all") != 0) {
                int zv = -1;
                if (!parse_int_range(argv[3], 0, (int)CHIMERA_RGB_ZONES - 1, &zv)) {
                    fprintf(stderr, "Zone index must be 0..23 or 'all'.\n");
                    close(fd);
                    return 1;
                }
                z = (uint8_t)zv;
            }
            if (!parse_hex_rgb(argv[4], &r, &g, &b)) {
                fprintf(stderr, "Invalid hex color '%s' (expected RRGGBB).\n", argv[4]);
                rc = 1;
            } else {
                uint8_t buf[REPORT_VENDOR_TOTAL_LEN] = {0};
                buf[0] = REPORT_ID_VENDOR;
                buf[1] = CMD08_GPL_SET_ZONE;
                buf[2] = z;
                buf[3] = r;
                buf[4] = g;
                buf[5] = b;
                buf[6] = 1u;
                if (hid_set_feature(fd, buf, sizeof(buf)) < 0) {
                    perror("HIDIOCSFEATURE");
                    rc = 1;
                } else {
                    printf("Set zone %s to #%02X%02X%02X.\n", argv[3], r, g, b);
                }
            }
        } else if (!strcmp(argv[2], "mode") && argc >= 4) {
            int mode = parse_mode(argv[3]);
            if (mode < 0) {
                fprintf(stderr, "Unknown mode '%s'.\n", argv[3]);
                close(fd);
                return 1;
            }
            /* Read current defaults first so unspecified fields are preserved */
            uint8_t cur[REPORT_VENDOR_TOTAL_LEN] = {0};
            uint8_t br = 4u, spd = 2u, r = 0u, g = 255u, b = 220u, cidx = 4u, save = 0u;
            if (hid_get_feature(fd, REPORT_ID_VENDOR, cur, sizeof(cur)) >= 0 &&
                (cur[13] & STATUS_FLAG_GPL_FIRMWARE)) {
                br   = cur[7];
                spd  = cur[8];
                cidx = cur[9];
                r    = cur[10];
                g    = cur[11];
                b    = cur[12];
            }
            for (int i = 4; i < argc; i++) {
                if (!strcmp(argv[i], "--brightness") && i + 1 < argc) {
                    int v = 0;
                    if (!parse_int_range(argv[++i], 0, (int)RGB_MAX_BRIGHTNESS, &v)) {
                        fprintf(stderr, "Error: --brightness must be 0..4.\n");
                        close(fd);
                        return 1;
                    }
                    br = (uint8_t)v;
                } else if (!strcmp(argv[i], "--speed") && i + 1 < argc) {
                    int v = 0;
                    if (!parse_int_range(argv[++i], 0, (int)RGB_MAX_SPEED, &v)) {
                        fprintf(stderr, "Error: --speed must be 0..4.\n");
                        close(fd);
                        return 1;
                    }
                    spd = (uint8_t)v;
                } else if (!strcmp(argv[i], "--color") && i + 1 < argc) {
                    if (!parse_hex_rgb(argv[++i], &r, &g, &b)) {
                        fprintf(stderr, "Invalid --color RRGGBB.\n");
                        close(fd);
                        return 1;
                    }
                } else if (!strcmp(argv[i], "--save")) {
                    save = 1u;
                } else {
                    fprintf(stderr, "Unknown option '%s'.\n", argv[i]);
                    close(fd);
                    return 1;
                }
            }
            uint8_t buf[REPORT_VENDOR_TOTAL_LEN] = {0};
            buf[0] = REPORT_ID_VENDOR;
            buf[1] = CMD08_GPL_SET_RGB;
            buf[2] = (uint8_t)mode;
            buf[3] = br;
            buf[4] = spd;
            buf[5] = r;
            buf[6] = g;
            buf[7] = b;
            buf[8] = cidx;
            buf[9] = save;
            if (hid_set_feature(fd, buf, sizeof(buf)) < 0) {
                perror("HIDIOCSFEATURE");
                rc = 1;
            } else {
                if (save) usleep(45000);
                printf("RGB mode='%s' brightness=%u/4 speed=%u/4 color=#%02X%02X%02X%s\n",
                       mode_to_str((uint8_t)mode), br, spd, r, g, b,
                       save ? " (saved to flash)" : "");
            }
        } else {
            print_usage(argv[0]);
            rc = 1;
        }
    } else if (!strcmp(argv[1], "keepawake") && argc >= 3) {
        if (!strcmp(argv[2], "status")) {
            rc = cmd_info(fd, devpath);
        } else if (!strcmp(argv[2], "demo") || !strcmp(argv[2], "pulse-mouse") ||
                   !strcmp(argv[2], "pulse-numlock") || !strcmp(argv[2], "type-config") ||
                   !strcmp(argv[2], "type-guide")) {
            uint8_t act = !strcmp(argv[2], "demo") ? KA_TRIGGER_DEMO
                        : !strcmp(argv[2], "pulse-mouse") ? KA_TRIGGER_MOUSE_PULSE
                        : !strcmp(argv[2], "pulse-numlock") ? KA_TRIGGER_NUMLOCK_PULSE
                        : !strcmp(argv[2], "type-config") ? KA_TRIGGER_TYPE_CONFIG
                        : KA_TRIGGER_TYPE_GUIDE;
            uint8_t buf[REPORT_VENDOR_TOTAL_LEN] = {0};
            buf[0] = REPORT_ID_VENDOR;
            buf[1] = CMD08_GPL_TRIGGER_KA;
            buf[2] = act;
            if (hid_set_feature(fd, buf, sizeof(buf)) < 0) {
                perror("HIDIOCSFEATURE");
                rc = 1;
            } else {
                printf("Triggered action: %s\n", argv[2]);
            }
        } else if (!strcmp(argv[2], "set")) {
            uint8_t q[REPORT_VENDOR_TOTAL_LEN] = {0};
            uint8_t cur[REPORT_VENDOR_TOTAL_LEN] = {0};
            q[0] = REPORT_ID_VENDOR;
            q[1] = CMD08_GPL_GET_KEEPAWAKE;
            if (hid_set_feature(fd, q, sizeof(q)) < 0 ||
                hid_get_feature(fd, REPORT_ID_VENDOR, cur, sizeof(cur)) < 0 ||
                cur[1] != CMD08_GPL_GET_KEEPAWAKE) {
                fprintf(stderr, "Error: Keep-awake query unsupported (flash GPLv3 firmware first).\n");
                close(fd);
                return 1;
            }
            uint8_t flags  = cur[2];
            uint16_t mint  = (uint16_t)cur[3] | ((uint16_t)cur[4] << 8);
            uint16_t mstep = (uint16_t)cur[5] | ((uint16_t)cur[21] << 8);
            uint8_t mzone  = cur[6], mr = cur[7], mg = cur[8], mb = cur[9];
            uint16_t nint  = (uint16_t)cur[10] | ((uint16_t)cur[11] << 8);
            uint8_t nzone  = cur[12], nr = cur[13], ng = cur[14], nb = cur[15];
            uint8_t save   = 0u;

            for (int i = 3; i < argc; i++) {
                if (!strcmp(argv[i], "--mouse") && i + 1 < argc) {
                    const char *v = argv[++i];
                    if (!strcasecmp(v, "on") || !strcmp(v, "1")) flags |= KA_FLAG_MOUSE_EN;
                    else flags &= (uint8_t)~KA_FLAG_MOUSE_EN;
                } else if (!strcmp(argv[i], "--boot-demo") && i + 1 < argc) {
                    const char *v = argv[++i];
                    if (!strcasecmp(v, "on") || !strcmp(v, "1")) flags |= KA_FLAG_BOOT_DEMO;
                    else flags &= (uint8_t)~KA_FLAG_BOOT_DEMO;
                } else if (!strcmp(argv[i], "--mouse-interval") && i + 1 < argc) {
                    int v = 0;
                    if (!parse_int_range(argv[++i], 1, 3600, &v)) {
                        fprintf(stderr, "Error: --mouse-interval must be 1..3600 seconds.\n");
                        close(fd);
                        return 1;
                    }
                    mint = (uint16_t)v;
                } else if (!strcmp(argv[i], "--mouse-step") && i + 1 < argc) {
                    int v = 0;
                    if (!parse_int_range(argv[++i], 1, (int)MOUSE_STEP_MAX_PX, &v)) {
                        fprintf(stderr, "Error: --mouse-step must be 1..1000 px.\n");
                        close(fd);
                        return 1;
                    }
                    mstep = (uint16_t)v;
                } else if (!strcmp(argv[i], "--mouse-zone") && i + 1 < argc) {
                    int v = 0;
                    if (!parse_int_range(argv[++i], 0, (int)CHIMERA_RGB_ZONES - 1, &v)) {
                        fprintf(stderr, "Error: --mouse-zone must be 0..23.\n");
                        close(fd);
                        return 1;
                    }
                    mzone = (uint8_t)v;
                } else if (!strcmp(argv[i], "--mouse-color") && i + 1 < argc) {
                    if (!parse_hex_rgb(argv[++i], &mr, &mg, &mb)) {
                        fprintf(stderr, "Invalid --mouse-color RRGGBB.\n");
                        close(fd);
                        return 1;
                    }
                } else if (!strcmp(argv[i], "--numlock") && i + 1 < argc) {
                    const char *v = argv[++i];
                    if (!strcasecmp(v, "on") || !strcmp(v, "1")) flags |= KA_FLAG_NUMLOCK_EN;
                    else flags &= (uint8_t)~KA_FLAG_NUMLOCK_EN;
                } else if (!strcmp(argv[i], "--numlock-interval") && i + 1 < argc) {
                    int v = 0;
                    if (!parse_int_range(argv[++i], 1, 3600, &v)) {
                        fprintf(stderr, "Error: --numlock-interval must be 1..3600 seconds.\n");
                        close(fd);
                        return 1;
                    }
                    nint = (uint16_t)v;
                } else if (!strcmp(argv[i], "--numlock-zone") && i + 1 < argc) {
                    int v = 0;
                    if (!parse_int_range(argv[++i], 0, (int)CHIMERA_RGB_ZONES - 1, &v)) {
                        fprintf(stderr, "Error: --numlock-zone must be 0..23.\n");
                        close(fd);
                        return 1;
                    }
                    nzone = (uint8_t)v;
                } else if (!strcmp(argv[i], "--numlock-color") && i + 1 < argc) {
                    if (!parse_hex_rgb(argv[++i], &nr, &ng, &nb)) {
                        fprintf(stderr, "Invalid --numlock-color RRGGBB.\n");
                        close(fd);
                        return 1;
                    }
                } else if (!strcmp(argv[i], "--save")) {
                    save = 1u;
                } else {
                    fprintf(stderr, "Unknown option '%s'.\n", argv[i]);
                    close(fd);
                    return 1;
                }
            }

            uint8_t tx[REPORT_VENDOR_TOTAL_LEN] = {0};
            tx[0]  = REPORT_ID_VENDOR;
            tx[1]  = CMD08_GPL_SET_KEEPAWAKE;
            tx[2]  = flags;
            tx[3]  = (uint8_t)(mint & 0xFFu);
            tx[4]  = (uint8_t)(mint >> 8);
            tx[5]  = (uint8_t)(mstep & 0xFFu);
            tx[6]  = mzone;
            tx[7]  = mr;
            tx[8]  = mg;
            tx[9]  = mb;
            tx[10] = (uint8_t)(nint & 0xFFu);
            tx[11] = (uint8_t)(nint >> 8);
            tx[12] = nzone;
            tx[13] = nr;
            tx[14] = ng;
            tx[15] = nb;
            tx[16] = save;
            tx[21] = (uint8_t)(mstep >> 8);

            if (hid_set_feature(fd, tx, sizeof(tx)) < 0) {
                perror("HIDIOCSFEATURE");
                rc = 1;
            } else {
                if (save) usleep(45000);
                printf("Updated keep-awake: Mouse=%s (%us, %upx, Z%u #%02X%02X%02X) | BootDemo=%s | NumLock=%s (%us, Z%u #%02X%02X%02X)%s\n",
                       (flags & KA_FLAG_MOUSE_EN) ? "ON" : "off", mint, mstep, mzone, mr, mg, mb,
                       (flags & KA_FLAG_BOOT_DEMO) ? "ON" : "off",
                       (flags & KA_FLAG_NUMLOCK_EN) ? "ON" : "off", nint, nzone, nr, ng, nb,
                       save ? " (saved to EEPROM)" : " (live in RAM; run 'save' or press Fn+S to persist)");
            }
        } else {
            print_usage(argv[0]);
            rc = 1;
        }
    } else if (!strcmp(argv[1], "locks")) {
        uint8_t cur[REPORT_VENDOR_TOTAL_LEN] = {0};
        if (hid_get_feature(fd, REPORT_ID_VENDOR, cur, sizeof(cur)) < 0) {
            perror("HIDIOCGFEATURE");
            close(fd);
            return 1;
        }
        uint8_t winlock = (cur[13] & STATUS_FLAG_WIN_LOCK) ? 1u : 0u;
        uint8_t wasd    = (cur[13] & STATUS_FLAG_WASD_SWAP) ? 1u : 0u;
        uint8_t muted   = (cur[13] & STATUS_FLAG_LED_MUTED) ? 1u : 0u;
        uint8_t ezone   = cur[21];
        uint8_t save    = 0u;
        for (int i = 2; i < argc; i++) {
            if (!strcmp(argv[i], "--winlock") && i + 1 < argc) {
                const char *v = argv[++i];
                winlock = (!strcasecmp(v, "on") || !strcmp(v, "1")) ? 1u : 0u;
            } else if (!strcmp(argv[i], "--wasd") && i + 1 < argc) {
                const char *v = argv[++i];
                wasd = (!strcasecmp(v, "on") || !strcmp(v, "1")) ? 1u : 0u;
            } else if (!strcmp(argv[i], "--mute") && i + 1 < argc) {
                const char *v = argv[++i];
                muted = (!strcasecmp(v, "on") || !strcmp(v, "1")) ? 1u : 0u;
            } else if (!strcmp(argv[i], "--save")) {
                save = 1u;
            } else {
                fprintf(stderr, "Unknown option '%s'.\n", argv[i]);
                close(fd);
                return 1;
            }
        }
        uint8_t tx[REPORT_VENDOR_TOTAL_LEN] = {0};
        tx[0] = REPORT_ID_VENDOR;
        tx[1] = CMD08_GPL_SET_LOCKS;
        tx[2] = winlock;
        tx[3] = wasd;
        tx[4] = muted;
        tx[5] = ezone;
        tx[6] = save;
        if (hid_set_feature(fd, tx, sizeof(tx)) < 0) {
            perror("HIDIOCSFEATURE");
            rc = 1;
        } else {
            if (save) usleep(45000);
            printf("Updated locks: Win-Lock=%s, WASD-Swap=%s, RGB-Mute=%s%s\n",
                   winlock ? "ON" : "off", wasd ? "ON" : "off", muted ? "ON" : "off",
                   save ? " (saved to EEPROM)" : " (live in RAM; run 'save' or press Fn+S to persist)");
        }
    } else if (!strcmp(argv[1], "lock") && argc >= 3) {
        if (!strcmp(argv[2], "status")) {
            rc = cmd_info(fd, devpath);
        } else if (!strcmp(argv[2], "now")) {
            uint8_t tx[REPORT_VENDOR_TOTAL_LEN] = {0};
            tx[0] = REPORT_ID_VENDOR;
            tx[1] = CMD08_GPL_SET_SECURITY;
            tx[2] = SEC_OP_LOCK_NOW;
            if (hid_set_feature(fd, tx, sizeof(tx)) < 0) {
                perror("HIDIOCSFEATURE");
                rc = 1;
            } else {
                usleep(45000);
                printf("Sent Keyboard Lock command (if password is set, 3 LEDs are now flashing; type password + Enter to unlock).\n");
            }
        } else if (!strcmp(argv[2], "set")) {
            uint8_t q[REPORT_VENDOR_TOTAL_LEN] = { REPORT_ID_VENDOR, CMD08_GPL_GET_SECURITY };
            uint8_t sec[REPORT_VENDOR_TOTAL_LEN] = {0};
            if (hid_set_feature(fd, q, sizeof(q)) < 0 ||
                hid_get_feature(fd, REPORT_ID_VENDOR, sec, sizeof(sec)) < 0 ||
                sec[1] != CMD08_GPL_GET_SECURITY) {
                fprintf(stderr, "Error: Keyboard Lock requires GPLv3 firmware v2.4+.\n");
                close(fd);
                return 1;
            }
            if (sec[2]) {
                fprintf(stderr, "Error: Keyboard is currently LOCKED. Unlock on the keyboard first!\n");
                close(fd);
                return 1;
            }
            uint8_t lslot   = sec[4];
            uint8_t use_fn  = sec[5];
            bool set_trig   = false;
            bool set_pwd    = false;
            const char *pwd = NULL;
            uint8_t save    = 0u;

            for (int i = 3; i < argc; i++) {
                if (!strcmp(argv[i], "--key") && i + 1 < argc) {
                    const char *ks = argv[++i];
                    set_trig = true;
                    if (!strcasecmp(ks, "none") || !strcasecmp(ks, "off")) {
                        lslot = SECURITY_SLOT_NONE;
                    } else {
                        char *end = NULL;
                        long sv = strtol(ks, &end, 10);
                        if (end && *end == '\0' && sv >= 0 && sv < (long)CHIMERA_KEYMAP_SLOTS) {
                            lslot = (uint8_t)sv;
                        } else {
                            uint8_t km = 0, kc = 0;
                            int found = parse_key_spec(ks, &km, &kc) ? find_slot_by_key(fd, km, kc) : -1;
                            if (found < 0 || found == (int)CHIMERA_SLOT_FN) {
                                fprintf(stderr, "Error: Unknown lock key '%s'.\n", ks);
                                close(fd);
                                return 1;
                            }
                            lslot = (uint8_t)found;
                        }
                    }
                } else if (!strcmp(argv[i], "--fn") && i + 1 < argc) {
                    const char *v = argv[++i];
                    set_trig = true;
                    use_fn = (!strcasecmp(v, "on") || !strcmp(v, "1")) ? 1u : 0u;
                } else if (!strcmp(argv[i], "--password") && i + 1 < argc) {
                    pwd = argv[++i];
                    set_pwd = true;
                } else if (!strcmp(argv[i], "--save")) {
                    save = 1u;
                } else {
                    fprintf(stderr, "Unknown option '%s'.\n", argv[i]);
                    close(fd);
                    return 1;
                }
            }
            if (!set_pwd && !set_trig) {
                fprintf(stderr, "Usage: %s lock set [--key <SLOT|KEY|NONE>] [--fn on|off] [--password <STR>] [--save]\n", argv[0]);
                close(fd);
                return 1;
            }

            if (set_pwd) {
                uint8_t tx[REPORT_VENDOR_TOTAL_LEN] = {0};
                uint8_t plen = 0u;
                tx[0] = REPORT_ID_VENDOR;
                tx[1] = CMD08_GPL_SET_SECURITY;
                tx[2] = SEC_OP_SET_PASSWORD;
                for (size_t k = 0; pwd[k] != '\0'; k++) {
                    uint8_t kc = ascii_char_to_base_kc(pwd[k]);
                    if (!kc || plen >= SECURITY_PWD_MAX) {
                        fprintf(stderr, "Error: Password must be 0..16 standard keyboard characters.\n");
                        close(fd);
                        return 1;
                    }
                    tx[5u + plen++] = kc;
                }
                tx[3] = plen;
                tx[4] = (!set_trig && save) ? 1u : 0u;
                if (hid_set_feature(fd, tx, sizeof(tx)) < 0) {
                    perror("HIDIOCSFEATURE(SET_PASSWORD)");
                    close(fd);
                    return 1;
                }
                if (!set_trig && save) usleep(45000);
                printf("Updated unlock password (%u keys)%s.\n", plen,
                       (!set_trig && save) ? " and saved to EEPROM" : "");
            }
            if (set_trig) {
                uint8_t tx[REPORT_VENDOR_TOTAL_LEN] = {0};
                tx[0] = REPORT_ID_VENDOR;
                tx[1] = CMD08_GPL_SET_SECURITY;
                tx[2] = SEC_OP_SET_TRIGGER;
                tx[3] = lslot;
                tx[4] = use_fn;
                tx[5] = save;
                if (hid_set_feature(fd, tx, sizeof(tx)) < 0) {
                    perror("HIDIOCSFEATURE(SET_TRIGGER)");
                    rc = 1;
                } else {
                    if (save) usleep(45000);
                    if (lslot == SECURITY_SLOT_NONE) {
                        printf("Lock trigger set to built-in Fn+Delete only%s.\n", save ? " (saved to EEPROM)" : "");
                    } else {
                        printf("Lock trigger set to %sSlot %u%s.\n", use_fn ? "Fn+" : "", lslot,
                               save ? " (saved to EEPROM)" : "");
                    }
                }
            }
        } else {
            print_usage(argv[0]);
            rc = 1;
        }
    } else if (!strcmp(argv[1], "macro") && argc >= 3) {
        if (!strcmp(argv[2], "list")) {
            rc = cmd_macro_list(fd);
        } else if (!strcmp(argv[2], "speed") && argc >= 4) {
            int dms = 0;
            if (!parse_int_range(argv[3], (int)TYPER_DELAY_MIN_MS, (int)TYPER_DELAY_MAX_MS, &dms)) {
                fprintf(stderr, "Error: Macro speed delay must be %u..%u ms.\n",
                        TYPER_DELAY_MIN_MS, TYPER_DELAY_MAX_MS);
                close(fd);
                return 1;
            }
            uint8_t save = 0u;
            if (argc >= 5) {
                if (!strcmp(argv[4], "--save")) save = 1u;
                else {
                    fprintf(stderr, "Unknown option '%s'.\n", argv[4]);
                    close(fd);
                    return 1;
                }
            }
            uint8_t tx[REPORT_VENDOR_TOTAL_LEN] = {
                REPORT_ID_VENDOR, CMD08_GPL_SET_TYPER, (uint8_t)dms, save
            };
            if (hid_set_feature(fd, tx, sizeof(tx)) < 0) {
                perror("HIDIOCSFEATURE(SET_TYPER)");
                rc = 1;
            } else {
                if (save) usleep(45000);
                printf("Set macro & text-streamer speed to %d ms/phase (~%d chars/s)%s.\n",
                       dms, 500 / dms,
                       save ? " (saved to EEPROM)" : " (live in RAM; run 'save' or press Fn+S to persist)");
            }
        } else if ((!strcmp(argv[2], "play") || !strcmp(argv[2], "clear")) && argc >= 4) {
            int mnum = 0;
            if (!parse_int_range(argv[3], 1, (int)MACRO_SLOTS, &mnum)) {
                fprintf(stderr, "Macro index must be 1..10.\n");
                close(fd);
                return 1;
            }
            uint8_t idx = (uint8_t)(mnum - 1);
            if (!strcmp(argv[2], "play")) {
                uint8_t tx[REPORT_VENDOR_TOTAL_LEN] = { REPORT_ID_VENDOR, CMD08_GPL_PLAY_MACRO, idx };
                if (hid_set_feature(fd, tx, sizeof(tx)) < 0) { perror("HIDIOCSFEATURE"); rc = 1; }
                else printf("Playing Macro #%d...\n", mnum);
            } else {
                uint8_t save = 0u;
                if (argc >= 5) {
                    if (!strcmp(argv[4], "--save")) save = 1u;
                    else {
                        fprintf(stderr, "Unknown option '%s'.\n", argv[4]);
                        close(fd);
                        return 1;
                    }
                }
                uint8_t tx[REPORT_VENDOR_TOTAL_LEN] = {0};
                tx[0] = REPORT_ID_VENDOR;
                tx[1] = CMD08_GPL_WRITE_MACRO;
                tx[2] = idx;
                tx[31] = save;
                if (hid_set_feature(fd, tx, sizeof(tx)) < 0) { perror("HIDIOCSFEATURE"); rc = 1; }
                else {
                    if (save) usleep(45000);
                    printf("Cleared Macro #%d%s.\n", mnum, save ? " (saved to EEPROM)" : "");
                }
            }
        } else if (!strcmp(argv[2], "set") && argc >= 4) {
            int mnum = 0;
            if (!parse_int_range(argv[3], 1, (int)MACRO_SLOTS, &mnum)) {
                fprintf(stderr, "Macro index must be 1..10.\n");
                close(fd);
                return 1;
            }
            uint8_t idx = (uint8_t)(mnum - 1);
            const char *key_str = NULL;
            const char *txt_str = NULL;
            uint8_t save = 0u;
            for (int i = 4; i < argc; i++) {
                if (!strcmp(argv[i], "--key") && i + 1 < argc) key_str = argv[++i];
                else if (!strcmp(argv[i], "--text") && i + 1 < argc) txt_str = argv[++i];
                else if (!strcmp(argv[i], "--save")) save = 1u;
                else {
                    fprintf(stderr, "Unknown option '%s'.\n", argv[i]);
                    close(fd);
                    return 1;
                }
            }
            if (!key_str || !txt_str) {
                fprintf(stderr, "Usage: %s macro set <1..10> --key <KEY> --text \"<TEXT>\" [--save]\n", argv[0]);
                close(fd);
                return 1;
            }
            uint8_t km = 0, tk = 0;
            if (!parse_key_spec(key_str, &km, &tk) || tk == 0u) {
                fprintf(stderr, "Error: Trigger '%s' must be a non-modifier key (e.g., Q, KP_1, F1).\n", key_str);
                close(fd);
                return 1;
            }
            if (is_reserved_macro_kc(tk)) {
                fprintf(stderr, "Error: Fn + %s is a reserved system shortcut (ESC, TAB, S, R, DELETE, MINUS, EQUAL).\n", key_str);
                close(fd);
                return 1;
            }
            uint8_t raw_txt[MACRO_TEXT_MAX] = {0};
            size_t tlen = unescape_macro_text(txt_str, raw_txt, MACRO_TEXT_MAX);
            if (tlen == 0) {
                fprintf(stderr, "Error: Macro text must be 1..96 characters (use 'macro clear' to empty).\n");
                close(fd);
                return 1;
            }
            for (size_t off = 0; off < tlen; off += MACRO_CHUNK_MAX) {
                uint8_t chunk = (uint8_t)((tlen - off > MACRO_CHUNK_MAX) ? MACRO_CHUNK_MAX : (tlen - off));
                bool is_last  = (off + chunk >= tlen);
                uint8_t tx[REPORT_VENDOR_TOTAL_LEN] = {0};
                tx[0] = REPORT_ID_VENDOR;
                tx[1] = CMD08_GPL_WRITE_MACRO;
                tx[2] = idx;
                tx[3] = (uint8_t)off;
                tx[4] = tk;
                tx[5] = (uint8_t)tlen;
                tx[6] = chunk;
                memcpy(&tx[7], &raw_txt[off], chunk);
                tx[31] = (is_last && save) ? 1u : 0u;
                if (hid_set_feature(fd, tx, sizeof(tx)) < 0) {
                    perror("HIDIOCSFEATURE(WRITE_MACRO)");
                    rc = 1;
                    break;
                }
            }
            if (!rc) {
                if (save) usleep(45000);
                char tmp[32];
                printf("Stored Macro #%d -> Fn + %s (%zu chars)%s.\n", mnum,
                       lookup_key_label(0u, tk, tmp, sizeof(tmp)), tlen,
                       save ? " (saved to EEPROM)" : " (live in RAM; run 'save' or press Fn+S to persist)");
            }
        } else {
            print_usage(argv[0]);
            rc = 1;
        }
    } else if (!strcmp(argv[1], "keymap") && argc >= 3) {
        if (!strcmp(argv[2], "dump")) {
            rc = cmd_keymap_dump(fd);
        } else if ((!strcmp(argv[2], "set") || !strcmp(argv[2], "set-fn")) && argc >= 5) {
            bool is_fn = !strcmp(argv[2], "set-fn");
            int slot = resolve_mutable_slot(fd, argv[3]);
            if (slot < 0) {
                fprintf(stderr, "Error: Could not resolve mutable matrix slot '%s'.\n", argv[3]);
                close(fd);
                return 1;
            }
            uint8_t save = 0u;
            if (argc >= 6) {
                if (!strcmp(argv[5], "--save")) save = 1u;
                else {
                    fprintf(stderr, "Unknown option '%s'.\n", argv[5]);
                    close(fd);
                    return 1;
                }
            }
            uint8_t buf[REPORT_VENDOR_TOTAL_LEN] = {0};
            buf[0] = REPORT_ID_VENDOR;
            buf[1] = CMD08_GPL_WRITE_KEY;
            buf[2] = (uint8_t)slot;

            if (!is_fn) {
                uint8_t tmod = 0, tcode = 0;
                if (!parse_key_spec(argv[4], &tmod, &tcode)) {
                    fprintf(stderr, "Error: Unknown target key '%s'.\n", argv[4]);
                    close(fd);
                    return 1;
                }
                buf[4] = tmod;
                buf[5] = tcode;
                buf[7] = KEY_LAYER_BASE;
                if (hid_set_feature(fd, buf, sizeof(buf)) < 0) {
                    perror("HIDIOCSFEATURE");
                    rc = 1;
                } else {
                    if (save) {
                        uint8_t sbuf[REPORT_VENDOR_TOTAL_LEN] = { REPORT_ID_VENDOR, CMD08_GPL_FLASH_OP, FLASH_OP_SAVE_ALL };
                        hid_set_feature(fd, sbuf, sizeof(sbuf));
                        usleep(45000);
                    }
                    char tmp[32];
                    printf("Remapped Base slot %d (col %d %s, row %d %s) -> %s (mod=0x%02X, code=0x%02X)%s.\n",
                           slot, slot / 6, k_col_pins[slot / 6], slot % 6, k_row_pins[slot % 6],
                           lookup_key_label(tmod, tcode, tmp, sizeof(tmp)), tmod, tcode,
                           save ? " (saved to EEPROM)" : "");
                }
            } else {
                uint8_t fattr = 0, fcode = 0;
                if (!parse_fn_spec(argv[4], &fattr, &fcode)) {
                    fprintf(stderr, "Error: Invalid Fn binding '%s' (expected DEFAULT, NONE, MEDIA_*, or [MOD+]KEY e.g. LCTRL+C).\n", argv[4]);
                    close(fd);
                    return 1;
                }
                buf[3] = fattr;
                buf[6] = fcode;
                buf[7] = KEY_LAYER_FN;
                if (hid_set_feature(fd, buf, sizeof(buf)) < 0) {
                    perror("HIDIOCSFEATURE");
                    rc = 1;
                } else {
                    if (save) {
                        uint8_t sbuf[REPORT_VENDOR_TOTAL_LEN] = { REPORT_ID_VENDOR, CMD08_GPL_FLASH_OP, FLASH_OP_SAVE_ALL };
                        hid_set_feature(fd, sbuf, sizeof(sbuf));
                        usleep(45000);
                    }
                    char fntmp[64];
                    printf("Remapped Fn-layer slot %d (col %d %s, row %d %s) -> %s (attr=0x%02X, code=0x%02X)%s.\n",
                           slot, slot / 6, k_col_pins[slot / 6], slot % 6, k_row_pins[slot % 6],
                           format_fn_binding(fattr, fcode, fntmp, sizeof(fntmp)), fattr, fcode,
                           save ? " (saved to EEPROM)" : "");
                }
            }
        } else {
            print_usage(argv[0]);
            rc = 1;
        }
    } else if (!strcmp(argv[1], "save")) {
        uint8_t buf[REPORT_VENDOR_TOTAL_LEN] = {0};
        buf[0] = REPORT_ID_VENDOR;
        buf[1] = CMD08_GPL_FLASH_OP;
        buf[2] = FLASH_OP_SAVE_ALL;
        if (hid_set_feature(fd, buf, sizeof(buf)) < 0) {
            perror("HIDIOCSFEATURE");
            rc = 1;
        } else {
            usleep(45000); /* Allow SH68F903A SSP sector erase/program (~20 ms) to finish cleanly */
            printf("Saved all live settings, macros, password, 24-zone RGB, and keymap to SH68F903A EEPROM.\n");
        }
    } else if (!strcmp(argv[1], "reload")) {
        uint8_t buf[REPORT_VENDOR_TOTAL_LEN] = {0};
        buf[0] = REPORT_ID_VENDOR;
        buf[1] = CMD08_GPL_FLASH_OP;
        buf[2] = FLASH_OP_RELOAD_EEPROM;
        if (hid_set_feature(fd, buf, sizeof(buf)) < 0) {
            perror("HIDIOCSFEATURE");
            rc = 1;
        } else {
            usleep(20000);
            printf("Reloaded saved profile from SH68F903A EEPROM.\n");
        }
    } else if (!strcmp(argv[1], "reset")) {
        uint8_t save = (argc >= 3 && !strcmp(argv[2], "--save")) ? 1u : 0u;
        uint8_t buf[REPORT_VENDOR_TOTAL_LEN] = {0};
        buf[0] = REPORT_ID_VENDOR;
        buf[1] = CMD08_GPL_FLASH_OP;
        buf[2] = FLASH_OP_RESET_DEFAULTS;
        buf[3] = save;
        if (hid_set_feature(fd, buf, sizeof(buf)) < 0) {
            perror("HIDIOCSFEATURE");
            rc = 1;
        } else {
            usleep(save ? 45000 : 15000);
            printf("Restored factory default keymap and settings%s.\n",
                   save ? " (and saved to EEPROM)" : " (live in RAM; run 'save' or press Fn+S to persist)");
        }
    } else if (!strcmp(argv[1], "type-config") || !strcmp(argv[1], "type-guide")) {
        uint8_t buf[REPORT_VENDOR_TOTAL_LEN] = {0};
        buf[0] = REPORT_ID_VENDOR;
        buf[1] = CMD08_GPL_TRIGGER_KA;
        buf[2] = !strcmp(argv[1], "type-config") ? KA_TRIGGER_TYPE_CONFIG : KA_TRIGGER_TYPE_GUIDE;
        if (hid_set_feature(fd, buf, sizeof(buf)) < 0) {
            perror("HIDIOCSFEATURE");
            rc = 1;
        } else {
            printf("Keyboard is now typing out %s into the focused window (press Esc to cancel).\n",
                   !strcmp(argv[1], "type-config") ? "Live Configuration" : "Quick Guide");
        }
    } else if (!strcmp(argv[1], "bootloader")) {
        uint8_t buf[REPORT_ISP_TOTAL_LEN] = { REPORT_ID_ISP, ISP_CMD_ENTER_BOOTLOADER, 0, 0, 0, 0 };
        printf("Sending ISP bootloader jump command [0x05, 0x75]...\n");
        if (hid_set_feature(fd, buf, sizeof(buf)) < 0 && errno != EPIPE && errno != ENODEV && errno != ESHUTDOWN) {
            perror("HIDIOCSFEATURE(0x05)");
            rc = 1;
        }
    } else {
        print_usage(argv[0]);
        rc = 1;
    }

    close(fd);
    return rc;
}
