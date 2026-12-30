/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * USB Composite HID Stack for iBUYPOWER Chimera KM7 (SH68F903A) — v2.4
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_USB_H
#define CHIMERA_KM7_USB_H

#include <stdint.h>

extern volatile __data  uint8_t g_usb_configured;
extern volatile __data  uint8_t g_usb_boot_protocol;
extern volatile __data  uint8_t g_usb_leds;
extern volatile __data  uint8_t g_usb_isp_requested;
extern volatile __xdata uint8_t g_usb_rgb_dirty;
extern volatile __xdata uint8_t g_usb_rgb_flush_now;
extern volatile __xdata uint8_t g_usb_ka_cfg_updated;
extern volatile __xdata uint8_t g_usb_flash_op;
extern volatile __xdata uint8_t g_usb_reset_seen;
extern volatile __xdata uint8_t g_usb_macro_changed;
extern volatile __xdata uint8_t g_usb_locks_req;
extern volatile __data  uint8_t g_status_flags;

extern __xdata uint8_t g_last_boot_report[8];

void    usb_init(void);
void    usb_isr(void) __interrupt(7);

/* Non-blocking fast 1000 Hz report senders (return 1 if queued, 0 if endpoint still busy) */
uint8_t usb_try_send_boot_kbd(const __xdata uint8_t *report8);
uint8_t usb_try_send_ep2_report(const __xdata uint8_t *buf, uint8_t len);

/* Bounded-wait helpers for low-rate events & clean key-release transitions */
void    usb_send_ep2_report(const __xdata uint8_t *buf, uint8_t len);
void    usb_release_all_hid(void);

#endif /* CHIMERA_KM7_USB_H */
