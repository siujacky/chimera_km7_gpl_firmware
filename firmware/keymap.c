/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * 21x6 Matrix Keymap & SSP Flash Persistence for iBUYPOWER Chimera KM7
 *
 * Copyright (C) 2026 Chimera KM7 GPL Contributors
 */

#include "keymap.h"
#include "sh68f903a.h"

__xdata uint8_t g_keymap[CHIMERA_KEYMAP_TABLE_LEN][4];

/*
 * Safe SH68F903A SSP Flash Erase (512-byte sector).
 * Strictly bounded to sectors 0x31..0x36 (0x6200..0x6DFF) so code (<0x6200),
 * the relocated boot vector (0x6FFB..0x6FFD), and the ISP bootloader (0x7000..0x7FFF)
 * can NEVER be erased or modified.
 */
static void ssp_exec(uint8_t page, uint8_t off, uint8_t cmd)
{
    __bit saved_ea;
    wdt_kick();
    saved_ea  = EA;
    EA        = 0;
    FLASHCON  = 0u;
    XPAGE     = page;
    IB_OFFSET = off;
    IB_CON1   = cmd;
    IB_CON2   = 0x05u;
    IB_CON3   = 0x0Au;
    IB_CON4   = 0x09u;
    IB_CON5   = 0x06u;
    __asm
        nop
        nop
        nop
        nop
    __endasm;
    IB_CON1 = 0u;
    IB_CON2 = 0u;
    IB_CON3 = 0u;
    IB_CON4 = 0u;
    IB_CON5 = 0u;
    EA = saved_ea;
    wdt_kick();
}

void ssp_erase_sector(uint8_t sector_512b)
{
    if (sector_512b >= FLASH_MACRO_SECTOR_0 && sector_512b <= FLASH_RGB_SECTOR) {
        ssp_exec((uint8_t)(sector_512b << 1), 0u, SSP_CMD_ERASE);
    }
}

void ssp_write_byte(uint16_t addr, uint8_t val)
{
    if (addr >= FLASH_MACRO_ADDR_0 && addr < 0x6E00u) {
        IB_DATA = val;
        ssp_exec((uint8_t)(addr >> 8), (uint8_t)(addr & 0xFFu), SSP_CMD_PROGRAM);
    }
}

void ssp_write_xdata_nz(uint16_t addr, const __xdata uint8_t *src, uint16_t len)
{
    while (len--) {
        uint8_t v = *src++;
        if (v != 0u) {
            ssp_write_byte(addr, v);
        }
        addr++;
    }
}

/* Exact 21x6 hardware matrix default keymap for iBUYPOWER Chimera KM7 */
static const __code uint8_t k_default_keymap[CHIMERA_KEYMAP_TABLE_LEN][4] = {
    { 0x00u, 0x00u, 0x1Du, 0x00u }, /* slot   0 (c= 0 P1.4, r=0 P7.0): Z */
    { 0x00u, 0x00u, 0x1Eu, 0x00u }, /* slot   1 (c= 0 P1.4, r=1 P7.1): 1 */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot   2 (c= 0 P1.4, r=2 P7.2): --- */
    { 0x00u, 0x20u, 0x00u, 0x00u }, /* slot   3 (c= 0 P1.4, r=3 P7.3): Right Shift */
    { 0x00u, 0x40u, 0x00u, 0x00u }, /* slot   4 (c= 0 P1.4, r=4 P5.3): Right Alt */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot   5 (c= 0 P1.4, r=5 P5.4): --- */
    { 0x00u, 0x00u, 0x06u, 0x00u }, /* slot   6 (c= 1 P1.5, r=0 P7.0): C */
    { 0x00u, 0x00u, 0x20u, 0x00u }, /* slot   7 (c= 1 P1.5, r=1 P7.1): 3 */
    { 0x00u, 0x00u, 0x29u, 0x00u }, /* slot   8 (c= 1 P1.5, r=2 P7.2): Escape */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot   9 (c= 1 P1.5, r=3 P7.3): --- */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  10 (c= 1 P1.5, r=4 P5.3): --- */
    { 0x00u, 0x00u, 0x0Bu, 0x00u }, /* slot  11 (c= 1 P1.5, r=5 P5.4): H */
    { 0x00u, 0x00u, 0x09u, 0x00u }, /* slot  12 (c= 2 P2.0, r=0 P7.0): F */
    { 0xFEu, 0x00u, 0x3Au, 0x01u }, /* slot  13 (c= 2 P2.0, r=1 P7.1): F1 / Fn: Media */
    { 0xFEu, 0x00u, 0x3Eu, 0x05u }, /* slot  14 (c= 2 P2.0, r=2 P7.2): F5 / Fn: Stop */
    { 0x00u, 0x10u, 0x00u, 0x00u }, /* slot  15 (c= 2 P2.0, r=3 P7.3): Right Ctrl */
    { 0x00u, 0x04u, 0x00u, 0x00u }, /* slot  16 (c= 2 P2.0, r=4 P5.3): Left Alt */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  17 (c= 2 P2.0, r=5 P5.4): --- */
    { 0x00u, 0x02u, 0x00u, 0x00u }, /* slot  18 (c= 3 P2.1, r=0 P7.0): Left Shift */
    { 0x00u, 0x00u, 0x18u, 0x00u }, /* slot  19 (c= 3 P2.1, r=1 P7.1): U */
    { 0xFEu, 0x00u, 0x3Fu, 0x06u }, /* slot  20 (c= 3 P2.1, r=2 P7.2): F6 / Fn: Prev */
    { 0xFEu, 0x00u, 0x3Bu, 0x02u }, /* slot  21 (c= 3 P2.1, r=3 P7.3): F2 / Fn: Vol- */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  22 (c= 3 P2.1, r=4 P5.3): --- */
    { 0x00u, 0x00u, 0x28u, 0x00u }, /* slot  23 (c= 3 P2.1, r=5 P5.4): Enter */
    { 0x00u, 0x01u, 0x00u, 0x00u }, /* slot  24 (c= 4 P2.2, r=0 P7.0): Left Ctrl */
    { 0x00u, 0x00u, 0x0Eu, 0x00u }, /* slot  25 (c= 4 P2.2, r=1 P7.1): K */
    { 0x00u, 0x00u, 0x13u, 0x00u }, /* slot  26 (c= 4 P2.2, r=2 P7.2): P */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  27 (c= 4 P2.2, r=3 P7.3): --- */
    { 0x00u, 0x00u, 0x90u, 0x00u }, /* slot  28 (c= 4 P2.2, r=4 P5.3): LANG1 */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  29 (c= 4 P2.2, r=5 P5.4): --- */
    { 0x00u, 0x00u, 0x2Cu, 0x00u }, /* slot  30 (c= 5 P2.3, r=0 P7.0): Space */
    { 0x00u, 0x00u, 0x0Cu, 0x00u }, /* slot  31 (c= 5 P2.3, r=1 P7.1): I */
    { 0x00u, 0x00u, 0x87u, 0x00u }, /* slot  32 (c= 5 P2.3, r=2 P7.2): Intl1 (RO) */
    { 0x00u, 0x08u, 0x00u, 0x00u }, /* slot  33 (c= 5 P2.3, r=3 P7.3): Left GUI (Win) */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  34 (c= 5 P2.3, r=4 P5.3): --- */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  35 (c= 5 P2.3, r=5 P5.4): --- */
    { 0x00u, 0x00u, 0x04u, 0x00u }, /* slot  36 (c= 6 P2.4, r=0 P7.0): A */
    { 0xFEu, 0x00u, 0x3Du, 0x04u }, /* slot  37 (c= 6 P2.4, r=1 P7.1): F4 / Fn: Mute */
    { 0x00u, 0x00u, 0x12u, 0x00u }, /* slot  38 (c= 6 P2.4, r=2 P7.2): O */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  39 (c= 6 P2.4, r=3 P7.3): --- */
    { 0x00u, 0x00u, 0x64u, 0x00u }, /* slot  40 (c= 6 P2.4, r=4 P5.3): Non-US \ */
    { 0x00u, 0x00u, 0x91u, 0x00u }, /* slot  41 (c= 6 P2.4, r=5 P5.4): LANG2 */
    { 0x00u, 0x00u, 0x2Bu, 0x00u }, /* slot  42 (c= 7 P2.5, r=0 P7.0): Tab */
    { 0x00u, 0x00u, 0x35u, 0x00u }, /* slot  43 (c= 7 P2.5, r=1 P7.1): ` */
    { 0xFEu, 0x00u, 0x40u, 0x07u }, /* slot  44 (c= 7 P2.5, r=2 P7.2): F7 / Fn: Play */
    { 0x00u, 0x00u, 0x1Cu, 0x00u }, /* slot  45 (c= 7 P2.5, r=3 P7.3): Y */
    { 0x00u, 0x00u, 0x4Du, 0x00u }, /* slot  46 (c= 7 P2.5, r=4 P5.3): End */
    { 0x00u, 0x00u, 0x24u, 0x00u }, /* slot  47 (c= 7 P2.5, r=5 P5.4): 7 */
    { 0x00u, 0x00u, 0x16u, 0x00u }, /* slot  48 (c= 8 P3.0, r=0 P7.0): S */
    { 0x00u, 0x00u, 0x2Du, 0x00u }, /* slot  49 (c= 8 P3.0, r=1 P7.1): - */
    { 0xFEu, 0x00u, 0x41u, 0x08u }, /* slot  50 (c= 8 P3.0, r=2 P7.2): F8 / Fn: Next */
    { 0x00u, 0x00u, 0x21u, 0x00u }, /* slot  51 (c= 8 P3.0, r=3 P7.3): 4 */
    { 0x00u, 0x00u, 0x2Fu, 0x00u }, /* slot  52 (c= 8 P3.0, r=4 P5.3): [ */
    { 0x00u, 0x00u, 0x25u, 0x00u }, /* slot  53 (c= 8 P3.0, r=5 P5.4): 8 */
    { 0x00u, 0x00u, 0x07u, 0x00u }, /* slot  54 (c= 9 P3.1, r=0 P7.0): D */
    { 0x00u, 0x00u, 0x2Eu, 0x00u }, /* slot  55 (c= 9 P3.1, r=1 P7.1): = */
    { 0xFEu, 0x00u, 0x42u, 0x09u }, /* slot  56 (c= 9 P3.1, r=2 P7.2): F9 / Fn: Mail */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  57 (c= 9 P3.1, r=3 P7.3): --- */
    { 0x00u, 0x00u, 0x30u, 0x00u }, /* slot  58 (c= 9 P3.1, r=4 P5.3): ] */
    { 0x00u, 0x00u, 0x26u, 0x00u }, /* slot  59 (c= 9 P3.1, r=5 P5.4): 9 */
    { 0x00u, 0x00u, 0x1Au, 0x00u }, /* slot  60 (c=10 P3.2, r=0 P7.0): W */
    { 0x00u, 0x00u, 0x2Au, 0x00u }, /* slot  61 (c=10 P3.2, r=1 P7.1): Backspace */
    { 0xFEu, 0x00u, 0x44u, 0x0Bu }, /* slot  62 (c=10 P3.2, r=2 P7.2): F11 / Fn: MyPC */
    { 0x00u, 0x00u, 0x46u, 0x00u }, /* slot  63 (c=10 P3.2, r=3 P7.3): Print Screen */
    { 0x00u, 0x00u, 0x4Au, 0x00u }, /* slot  64 (c=10 P3.2, r=4 P5.3): Home */
    { 0x00u, 0x00u, 0x4Cu, 0x00u }, /* slot  65 (c=10 P3.2, r=5 P5.4): Delete */
    { 0x00u, 0x00u, 0x08u, 0x00u }, /* slot  66 (c=11 P3.3, r=0 P7.0): E */
    { 0x00u, 0x00u, 0x0Fu, 0x00u }, /* slot  67 (c=11 P3.3, r=1 P7.1): L */
    { 0xFEu, 0x00u, 0x45u, 0x0Cu }, /* slot  68 (c=11 P3.3, r=2 P7.2): F12 / Fn: Calc */
    { 0x00u, 0x00u, 0x47u, 0x00u }, /* slot  69 (c=11 P3.3, r=3 P7.3): Scroll Lock */
    { 0x00u, 0x00u, 0x48u, 0x00u }, /* slot  70 (c=11 P3.3, r=4 P5.3): Pause */
    { 0x00u, 0x00u, 0x4Bu, 0x00u }, /* slot  71 (c=11 P3.3, r=5 P5.4): Page Up */
    { 0x00u, 0x00u, 0x14u, 0x00u }, /* slot  72 (c=12 P3.4, r=0 P7.0): Q */
    { 0x00u, 0x00u, 0x0Du, 0x00u }, /* slot  73 (c=12 P3.4, r=1 P7.1): J */
    { 0xFEu, 0x00u, 0x43u, 0x0Au }, /* slot  74 (c=12 P3.4, r=2 P7.2): F10 / Fn: Home */
    { 0x00u, 0x00u, 0x89u, 0x00u }, /* slot  75 (c=12 P3.4, r=3 P7.3): Intl3 (Yen) */
    { 0x00u, 0x00u, 0x31u, 0x00u }, /* slot  76 (c=12 P3.4, r=4 P5.3): \ */
    { 0x00u, 0x00u, 0x27u, 0x00u }, /* slot  77 (c=12 P3.4, r=5 P5.4): 0 */
    { 0x00u, 0x00u, 0x05u, 0x00u }, /* slot  78 (c=13 P3.5, r=0 P7.0): B */
    { 0x00u, 0x00u, 0x4Eu, 0x00u }, /* slot  79 (c=13 P3.5, r=1 P7.1): Page Down */
    { 0x00u, 0x00u, 0x53u, 0x00u }, /* slot  80 (c=13 P3.5, r=2 P7.2): Num Lock */
    { 0x00u, 0x00u, 0x5Fu, 0x00u }, /* slot  81 (c=13 P3.5, r=3 P7.3): KP 7 */
    { 0x00u, 0x00u, 0x5Cu, 0x00u }, /* slot  82 (c=13 P3.5, r=4 P5.3): KP 4 */
    { 0x00u, 0x00u, 0x59u, 0x00u }, /* slot  83 (c=13 P3.5, r=5 P5.4): KP 1 */
    { 0x00u, 0x00u, 0x19u, 0x00u }, /* slot  84 (c=14 P1.3, r=0 P7.0): V */
    { 0x00u, 0x00u, 0x22u, 0x00u }, /* slot  85 (c=14 P1.3, r=1 P7.1): 5 */
    { 0x00u, 0x00u, 0x54u, 0x00u }, /* slot  86 (c=14 P1.3, r=2 P7.2): KP / */
    { 0x00u, 0x00u, 0x60u, 0x00u }, /* slot  87 (c=14 P1.3, r=3 P7.3): KP 8 */
    { 0x00u, 0x00u, 0x5Du, 0x00u }, /* slot  88 (c=14 P1.3, r=4 P5.3): KP 5 */
    { 0x00u, 0x00u, 0x5Au, 0x00u }, /* slot  89 (c=14 P1.3, r=5 P5.4): KP 2 */
    { 0x00u, 0x00u, 0x15u, 0x00u }, /* slot  90 (c=15 P1.2, r=0 P7.0): R */
    { 0x00u, 0x00u, 0x23u, 0x00u }, /* slot  91 (c=15 P1.2, r=1 P7.1): 6 */
    { 0x00u, 0x00u, 0x55u, 0x00u }, /* slot  92 (c=15 P1.2, r=2 P7.2): KP * */
    { 0x00u, 0x00u, 0x61u, 0x00u }, /* slot  93 (c=15 P1.2, r=3 P7.3): KP 9 */
    { 0x00u, 0x00u, 0x5Eu, 0x00u }, /* slot  94 (c=15 P1.2, r=4 P5.3): KP 6 */
    { 0x00u, 0x00u, 0x5Bu, 0x00u }, /* slot  95 (c=15 P1.2, r=5 P5.4): KP 3 */
    { 0x00u, 0x00u, 0x17u, 0x00u }, /* slot  96 (c=16 P1.1, r=0 P7.0): T */
    { 0xFEu, 0x00u, 0x3Cu, 0x03u }, /* slot  97 (c=16 P1.1, r=1 P7.1): F3 / Fn: Vol+ */
    { 0x00u, 0x00u, 0x56u, 0x00u }, /* slot  98 (c=16 P1.1, r=2 P7.2): KP - */
    { 0x00u, 0x00u, 0x57u, 0x00u }, /* slot  99 (c=16 P1.1, r=3 P7.3): KP + */
    { 0x00u, 0x00u, 0x85u, 0x00u }, /* slot 100 (c=16 P1.1, r=4 P5.3): KP , */
    { 0x00u, 0x00u, 0x58u, 0x00u }, /* slot 101 (c=16 P1.1, r=5 P5.4): KP Enter */
    { 0x00u, 0x00u, 0x1Bu, 0x00u }, /* slot 102 (c=17 P1.0, r=0 P7.0): X */
    { 0x00u, 0x00u, 0x1Fu, 0x00u }, /* slot 103 (c=17 P1.0, r=1 P7.1): 2 */
    { 0x00u, 0x00u, 0x32u, 0x00u }, /* slot 104 (c=17 P1.0, r=2 P7.2): Non-US # */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot 105 (c=17 P1.0, r=3 P7.3): Fn */
    { 0x00u, 0x00u, 0x62u, 0x00u }, /* slot 106 (c=17 P1.0, r=4 P5.3): KP 0 */
    { 0x00u, 0x00u, 0x63u, 0x00u }, /* slot 107 (c=17 P1.0, r=5 P5.4): KP . */
    { 0x00u, 0x00u, 0x65u, 0x00u }, /* slot 108 (c=18 P6.0, r=0 P7.0): Menu/App */
    { 0x00u, 0x00u, 0x0Au, 0x00u }, /* slot 109 (c=18 P6.0, r=1 P7.1): G */
    { 0x00u, 0x00u, 0x52u, 0x00u }, /* slot 110 (c=18 P6.0, r=2 P7.2): Up */
    { 0x00u, 0x00u, 0x50u, 0x00u }, /* slot 111 (c=18 P6.0, r=3 P7.3): Left */
    { 0x00u, 0x00u, 0x51u, 0x00u }, /* slot 112 (c=18 P6.0, r=4 P5.3): Down */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot 113 (c=18 P6.0, r=5 P5.4): --- */
    { 0x00u, 0x00u, 0x39u, 0x00u }, /* slot 114 (c=19 P6.1, r=0 P7.0): Caps Lock */
    { 0x00u, 0x00u, 0x36u, 0x00u }, /* slot 115 (c=19 P6.1, r=1 P7.1): , */
    { 0x00u, 0x00u, 0x37u, 0x00u }, /* slot 116 (c=19 P6.1, r=2 P7.2): . */
    { 0x00u, 0x00u, 0x38u, 0x00u }, /* slot 117 (c=19 P6.1, r=3 P7.3): / */
    { 0x00u, 0x00u, 0x4Fu, 0x00u }, /* slot 118 (c=19 P6.1, r=4 P5.3): Right */
    { 0x00u, 0x00u, 0x10u, 0x00u }, /* slot 119 (c=19 P6.1, r=5 P5.4): M */
    { 0x00u, 0x00u, 0x11u, 0x00u }, /* slot 120 (c=20 P6.2, r=0 P7.0): N */
    { 0x00u, 0x00u, 0x33u, 0x00u }, /* slot 121 (c=20 P6.2, r=1 P7.1): ; */
    { 0x00u, 0x00u, 0x49u, 0x00u }, /* slot 122 (c=20 P6.2, r=2 P7.2): Insert */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot 123 (c=20 P6.2, r=3 P7.3): --- */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot 124 (c=20 P6.2, r=4 P5.3): --- */
    { 0x00u, 0x00u, 0x34u, 0x00u }, /* slot 125 (c=20 P6.2, r=5 P5.4): ' */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot 126: unused */
    { 0xA5u, 0x5Au, 0x4Bu, 0x32u }, /* slot 127: v2.5 dual-layer keymap marker ("K2") */
};

void keymap_reset_defaults(void)
{
    __xdata uint8_t *dst = (__xdata uint8_t *)g_keymap;
    const __code uint8_t *src = (const __code uint8_t *)k_default_keymap;
    uint16_t rem = 512u;
    while (rem--) {
        *dst++ = *src++;
    }
}

void keymap_init(void)
{
    const __code uint8_t *flash_km = (const __code uint8_t *)FLASH_KEYMAP_ADDR;
    uint8_t i, is_v25;

    keymap_reset_defaults();
    is_v25 = (flash_km[508] == 0xA5u && flash_km[509] == 0x5Au &&
              flash_km[510] == 0x4Bu && flash_km[511] == 0x32u) ? 1u : 0u;

    /* Accept v2.5 ("K2"), v2.4 ("KM"), or stock layout at 0x6A00 */
    if (is_v25 ||
        (flash_km[508] == 0xA5u && flash_km[509] == 0x5Au) ||
        (flash_km[2] == 0x1Du && flash_km[34] == 0x29u)) {
        __xdata uint8_t *kp = (__xdata uint8_t *)g_keymap;
        const __code uint8_t *fp = flash_km;
        for (i = 0u; i < CHIMERA_KEYMAP_SLOTS; i++, kp += 4, fp += 4) {
            kp[1] = fp[1];
            kp[2] = fp[2];
            if (is_v25) {
                uint8_t fa = fp[0];
                uint8_t fc = fp[3];
                if (fa == 0xFFu || (fa == FN_ATTR_CONSUMER && (fc == 0u || fc > FN_CONSUMER_MAX))) {
                    fa = 0u;
                    fc = 0u;
                }
                kp[0] = fa;
                kp[3] = fc;
            }
        }
    }
}

void keymap_save_to_flash(void)
{
    const __code uint8_t *fp = (const __code uint8_t *)FLASH_KEYMAP_ADDR;
    __xdata uint8_t *kp = (__xdata uint8_t *)g_keymap;
    uint16_t rem = 512u;
    uint8_t diff = 0u;

    kp[504] = 0u;    kp[505] = 0u;    kp[506] = 0u;    kp[507] = 0u;
    kp[508] = 0xA5u; kp[509] = 0x5Au; kp[510] = 0x4Bu; kp[511] = 0x32u;

    while (rem--) {
        if (*fp++ != *kp++) {
            diff = 1u;
            break;
        }
    }
    if (!diff) {
        return;
    }

    ssp_erase_sector(FLASH_KEYMAP_SECTOR);
    ssp_write_xdata_nz(FLASH_KEYMAP_ADDR, (__xdata uint8_t *)g_keymap, 512u);
}

uint8_t keymap_count_custom_slots(void)
{
    const __xdata uint8_t *kp = (const __xdata uint8_t *)g_keymap;
    const __code  uint8_t *dp = (const __code  uint8_t *)k_default_keymap;
    uint8_t s, cnt = 0u;
    for (s = 0u; s < CHIMERA_KEYMAP_SLOTS; s++, kp += 4, dp += 4) {
        if (s != CHIMERA_SLOT_FN &&
            (kp[0] != dp[0] || kp[1] != dp[1] || kp[2] != dp[2] || kp[3] != dp[3])) {
            cnt++;
        }
    }
    return cnt;
}

/* 16 Programmable Consumer Control (0x0C) usages (1..12 = stock F1..F12, 13..16 = Bri-/+/Search/Back) */
static const __code uint16_t k_fn_consumer[FN_CONSUMER_MAX] = {
    0x0183u, /*  1 (F1):  Media Player */
    0x00EAu, /*  2 (F2):  Volume Down */
    0x00E9u, /*  3 (F3):  Volume Up */
    0x00E2u, /*  4 (F4):  Mute */
    0x00B7u, /*  5 (F5):  Stop */
    0x00B6u, /*  6 (F6):  Previous Track */
    0x00CDu, /*  7 (F7):  Play / Pause */
    0x00B5u, /*  8 (F8):  Next Track */
    0x018Au, /*  9 (F9):  Mail */
    0x0223u, /* 10 (F10): Browser Home */
    0x0194u, /* 11 (F11): My Computer */
    0x0192u, /* 12 (F12): Calculator */
    0x0070u, /* 13:       Display Brightness Down */
    0x006Fu, /* 14:       Display Brightness Up */
    0x0221u, /* 15:       AC Search */
    0x0224u, /* 16:       AC Back */
};

uint16_t keymap_consumer_usage_by_idx(uint8_t idx)
{
    if (idx >= 1u && idx <= FN_CONSUMER_MAX) {
        return k_fn_consumer[idx - 1u];
    }
    return 0x0000u;
}
