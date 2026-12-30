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
 * Strictly bounded to sectors 0x33..0x36 (0x6600..0x6DFF) so code (<0x6600),
 * the relocated boot vector (0x6FFB..0x6FFD), and the ISP bootloader (0x7000..0x7FFF)
 * can NEVER be erased or modified.
 */
void ssp_erase_sector(uint8_t sector_512b)
{
    __bit saved_ea;
    if (sector_512b < 0x33u || sector_512b > 0x36u) {
        return;
    }
    wdt_kick();
    saved_ea  = EA;
    EA        = 0;
    FLASHCON  = 0u;
    XPAGE     = (uint8_t)(sector_512b << 1);
    IB_OFFSET = 0u;
    IB_CON1   = SSP_CMD_ERASE;
    IB_CON2 = 0x05u;
    IB_CON3 = 0x0Au;
    IB_CON4 = 0x09u;
    IB_CON5 = 0x06u;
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

void ssp_write_byte(uint16_t addr, uint8_t val)
{
    __bit saved_ea;
    if (addr < 0x6600u || addr >= 0x6E00u) {
        return;
    }
    wdt_kick();
    saved_ea  = EA;
    EA        = 0;
    FLASHCON  = 0u;
    XPAGE     = (uint8_t)(addr >> 8);
    IB_OFFSET = (uint8_t)(addr & 0xFFu);
    IB_DATA   = val;
    IB_CON1   = SSP_CMD_PROGRAM;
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
    { 0x00u, 0x00u, 0x3Au, 0x00u }, /* slot  13 (c= 2 P2.0, r=1 P7.1): F1 */
    { 0x00u, 0x00u, 0x3Eu, 0x00u }, /* slot  14 (c= 2 P2.0, r=2 P7.2): F5 */
    { 0x00u, 0x10u, 0x00u, 0x00u }, /* slot  15 (c= 2 P2.0, r=3 P7.3): Right Ctrl */
    { 0x00u, 0x04u, 0x00u, 0x00u }, /* slot  16 (c= 2 P2.0, r=4 P5.3): Left Alt */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  17 (c= 2 P2.0, r=5 P5.4): --- */
    { 0x00u, 0x02u, 0x00u, 0x00u }, /* slot  18 (c= 3 P2.1, r=0 P7.0): Left Shift */
    { 0x00u, 0x00u, 0x18u, 0x00u }, /* slot  19 (c= 3 P2.1, r=1 P7.1): U */
    { 0x00u, 0x00u, 0x3Fu, 0x00u }, /* slot  20 (c= 3 P2.1, r=2 P7.2): F6 */
    { 0x00u, 0x00u, 0x3Bu, 0x00u }, /* slot  21 (c= 3 P2.1, r=3 P7.3): F2 */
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
    { 0x00u, 0x00u, 0x3Du, 0x00u }, /* slot  37 (c= 6 P2.4, r=1 P7.1): F4 */
    { 0x00u, 0x00u, 0x12u, 0x00u }, /* slot  38 (c= 6 P2.4, r=2 P7.2): O */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  39 (c= 6 P2.4, r=3 P7.3): --- */
    { 0x00u, 0x00u, 0x64u, 0x00u }, /* slot  40 (c= 6 P2.4, r=4 P5.3): Non-US \ */
    { 0x00u, 0x00u, 0x91u, 0x00u }, /* slot  41 (c= 6 P2.4, r=5 P5.4): LANG2 */
    { 0x00u, 0x00u, 0x2Bu, 0x00u }, /* slot  42 (c= 7 P2.5, r=0 P7.0): Tab */
    { 0x00u, 0x00u, 0x35u, 0x00u }, /* slot  43 (c= 7 P2.5, r=1 P7.1): ` */
    { 0x00u, 0x00u, 0x40u, 0x00u }, /* slot  44 (c= 7 P2.5, r=2 P7.2): F7 */
    { 0x00u, 0x00u, 0x1Cu, 0x00u }, /* slot  45 (c= 7 P2.5, r=3 P7.3): Y */
    { 0x00u, 0x00u, 0x4Du, 0x00u }, /* slot  46 (c= 7 P2.5, r=4 P5.3): End */
    { 0x00u, 0x00u, 0x24u, 0x00u }, /* slot  47 (c= 7 P2.5, r=5 P5.4): 7 */
    { 0x00u, 0x00u, 0x16u, 0x00u }, /* slot  48 (c= 8 P3.0, r=0 P7.0): S */
    { 0x00u, 0x00u, 0x2Du, 0x00u }, /* slot  49 (c= 8 P3.0, r=1 P7.1): - */
    { 0x00u, 0x00u, 0x41u, 0x00u }, /* slot  50 (c= 8 P3.0, r=2 P7.2): F8 */
    { 0x00u, 0x00u, 0x21u, 0x00u }, /* slot  51 (c= 8 P3.0, r=3 P7.3): 4 */
    { 0x00u, 0x00u, 0x2Fu, 0x00u }, /* slot  52 (c= 8 P3.0, r=4 P5.3): [ */
    { 0x00u, 0x00u, 0x25u, 0x00u }, /* slot  53 (c= 8 P3.0, r=5 P5.4): 8 */
    { 0x00u, 0x00u, 0x07u, 0x00u }, /* slot  54 (c= 9 P3.1, r=0 P7.0): D */
    { 0x00u, 0x00u, 0x2Eu, 0x00u }, /* slot  55 (c= 9 P3.1, r=1 P7.1): = */
    { 0x00u, 0x00u, 0x42u, 0x00u }, /* slot  56 (c= 9 P3.1, r=2 P7.2): F9 */
    { 0x00u, 0x00u, 0x00u, 0x00u }, /* slot  57 (c= 9 P3.1, r=3 P7.3): --- */
    { 0x00u, 0x00u, 0x30u, 0x00u }, /* slot  58 (c= 9 P3.1, r=4 P5.3): ] */
    { 0x00u, 0x00u, 0x26u, 0x00u }, /* slot  59 (c= 9 P3.1, r=5 P5.4): 9 */
    { 0x00u, 0x00u, 0x1Au, 0x00u }, /* slot  60 (c=10 P3.2, r=0 P7.0): W */
    { 0x00u, 0x00u, 0x2Au, 0x00u }, /* slot  61 (c=10 P3.2, r=1 P7.1): Backspace */
    { 0x00u, 0x00u, 0x44u, 0x00u }, /* slot  62 (c=10 P3.2, r=2 P7.2): F11 */
    { 0x00u, 0x00u, 0x46u, 0x00u }, /* slot  63 (c=10 P3.2, r=3 P7.3): Print Screen */
    { 0x00u, 0x00u, 0x4Au, 0x00u }, /* slot  64 (c=10 P3.2, r=4 P5.3): Home */
    { 0x00u, 0x00u, 0x4Cu, 0x00u }, /* slot  65 (c=10 P3.2, r=5 P5.4): Delete */
    { 0x00u, 0x00u, 0x08u, 0x00u }, /* slot  66 (c=11 P3.3, r=0 P7.0): E */
    { 0x00u, 0x00u, 0x0Fu, 0x00u }, /* slot  67 (c=11 P3.3, r=1 P7.1): L */
    { 0x00u, 0x00u, 0x45u, 0x00u }, /* slot  68 (c=11 P3.3, r=2 P7.2): F12 */
    { 0x00u, 0x00u, 0x47u, 0x00u }, /* slot  69 (c=11 P3.3, r=3 P7.3): Scroll Lock */
    { 0x00u, 0x00u, 0x48u, 0x00u }, /* slot  70 (c=11 P3.3, r=4 P5.3): Pause */
    { 0x00u, 0x00u, 0x4Bu, 0x00u }, /* slot  71 (c=11 P3.3, r=5 P5.4): Page Up */
    { 0x00u, 0x00u, 0x14u, 0x00u }, /* slot  72 (c=12 P3.4, r=0 P7.0): Q */
    { 0x00u, 0x00u, 0x0Du, 0x00u }, /* slot  73 (c=12 P3.4, r=1 P7.1): J */
    { 0x00u, 0x00u, 0x43u, 0x00u }, /* slot  74 (c=12 P3.4, r=2 P7.2): F10 */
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
    { 0x00u, 0x00u, 0x3Cu, 0x00u }, /* slot  97 (c=16 P1.1, r=1 P7.1): F3 */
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
    { 0xA5u, 0x5Au, 0x4Bu, 0x4Du }, /* slot 127: valid flash keymap marker */
};

void keymap_reset_defaults(void)
{
    uint8_t i, j;
    for (i = 0u; i < CHIMERA_KEYMAP_TABLE_LEN; i++) {
        for (j = 0u; j < 4u; j++) {
            g_keymap[i][j] = k_default_keymap[i][j];
        }
    }
}

void keymap_init(void)
{
    const __code uint8_t *flash_km = (const __code uint8_t *)FLASH_KEYMAP_ADDR;
    uint8_t i, j;

    /* Accept flash keymap at 0x6A00 if either our marker is set or stock layout is present */
    if ((flash_km[127u * 4u + 0u] == 0xA5u && flash_km[127u * 4u + 1u] == 0x5Au) ||
        (flash_km[0u * 4u + 2u] == 0x1Du && flash_km[8u * 4u + 2u] == 0x29u)) {
        for (i = 0u; i < CHIMERA_KEYMAP_SLOTS; i++) {
            for (j = 0u; j < 4u; j++) {
                g_keymap[i][j] = flash_km[(uint16_t)i * 4u + j];
            }
        }
        g_keymap[126][0] = 0u;
        g_keymap[126][1] = 0u;
        g_keymap[126][2] = 0u;
        g_keymap[126][3] = 0u;
        g_keymap[127][0] = 0xA5u;
        g_keymap[127][1] = 0x5Au;
        g_keymap[127][2] = 0x4Bu;
        g_keymap[127][3] = 0x4Du;
    } else {
        keymap_reset_defaults();
    }
}

void keymap_save_to_flash(void)
{
    const __code uint8_t *flash_km = (const __code uint8_t *)FLASH_KEYMAP_ADDR;
    uint8_t i, j;
    uint8_t diff = 0u;

    g_keymap[126][0] = 0u;
    g_keymap[126][1] = 0u;
    g_keymap[126][2] = 0u;
    g_keymap[126][3] = 0u;
    g_keymap[127][0] = 0xA5u;
    g_keymap[127][1] = 0x5Au;
    g_keymap[127][2] = 0x4Bu;
    g_keymap[127][3] = 0x4Du;

    for (i = 0u; i < CHIMERA_KEYMAP_TABLE_LEN; i++) {
        for (j = 0u; j < 4u; j++) {
            if (flash_km[(uint16_t)i * 4u + j] != g_keymap[i][j]) {
                diff = 1u;
                break;
            }
        }
        if (diff) {
            break;
        }
    }
    if (!diff) {
        return;
    }

    ssp_erase_sector(FLASH_KEYMAP_SECTOR);
    for (i = 0u; i < CHIMERA_KEYMAP_TABLE_LEN; i++) {
        for (j = 0u; j < 4u; j++) {
            ssp_write_byte((uint16_t)(FLASH_KEYMAP_ADDR + (uint16_t)i * 4u + j), g_keymap[i][j]);
        }
    }
}

uint8_t keymap_is_slot_custom(uint8_t slot)
{
    if (slot >= CHIMERA_KEYMAP_SLOTS || slot == CHIMERA_SLOT_FN) {
        return 0u;
    }
    if (g_keymap[slot][1] != k_default_keymap[slot][1] ||
        g_keymap[slot][2] != k_default_keymap[slot][2]) {
        return 1u;
    }
    return 0u;
}

uint8_t keymap_count_custom_slots(void)
{
    uint8_t s, cnt = 0u;
    for (s = 0u; s < CHIMERA_KEYMAP_SLOTS; s++) {
        if (keymap_is_slot_custom(s)) {
            cnt++;
        }
    }
    return cnt;
}

/* Exact Chimera KM7 Fn + F1..F12 Consumer Control (0x0C) usages */
uint16_t keymap_fn_consumer_usage(uint8_t hid_code)
{
    switch (hid_code) {
    case 0x3Au: return 0x0183u; /* Fn + F1:  Media Player */
    case 0x3Bu: return 0x00EAu; /* Fn + F2:  Volume Down */
    case 0x3Cu: return 0x00E9u; /* Fn + F3:  Volume Up */
    case 0x3Du: return 0x00E2u; /* Fn + F4:  Mute */
    case 0x3Eu: return 0x00B7u; /* Fn + F5:  Stop */
    case 0x3Fu: return 0x00B6u; /* Fn + F6:  Previous Track */
    case 0x40u: return 0x00CDu; /* Fn + F7:  Play / Pause */
    case 0x41u: return 0x00B5u; /* Fn + F8:  Next Track */
    case 0x42u: return 0x018Au; /* Fn + F9:  Mail */
    case 0x43u: return 0x0223u; /* Fn + F10: Browser Home */
    case 0x44u: return 0x0194u; /* Fn + F11: My Computer */
    case 0x45u: return 0x0192u; /* Fn + F12: Calculator */
    default:    return 0x0000u;
    }
}
