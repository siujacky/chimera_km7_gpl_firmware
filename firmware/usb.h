/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * USB Composite HID Stack for iBUYPOWER Chimera KM7 (SH68F903A)
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#ifndef CHIMERA_KM7_USB_H
#define CHIMERA_KM7_USB_H

#include <stdint.h>

extern volatile uint8_t g_usb_configured;
extern volatile uint8_t g_usb_boot_protocol;
extern volatile uint8_t g_usb_leds;
extern volatile uint8_t g_usb_isp_requested;
extern volatile uint8_t g_usb_rgb_dirty;
extern volatile uint8_t g_usb_rgb_flush_now;
extern volatile uint8_t g_usb_ka_cfg_updated;
extern volatile uint8_t g_usb_flash_op;      /* 0=none, 1=save_all, 2=reset_mem, 3=reset_and_save */
extern volatile uint8_t g_status_flags;      /* STATUS_FLAG_* */

extern __xdata uint8_t g_last_boot_report[8];

void usb_init(void);
void usb_isr(void) __interrupt(7);

void usb_send_boot_kbd(const __xdata uint8_t *report8);
void usb_send_ep2_report(const __xdata uint8_t *buf, uint8_t len);

#endif /* CHIMERA_KM7_USB_H */
