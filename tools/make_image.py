#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Build & strictly verify the 28 KiB (28,672-byte) SH68F903A ISP firmware image
from SDCC Intel HEX output + GPLv3 keymap.c (100% standalone, zero proprietary
binary dependencies), plus a 32 KiB JTAG/uCsim simulator image.
"""
import os
import re
import sys

FIRMWARE_SIZE = 0x7000   # 28,672 bytes
CODE_LIMIT    = 0x6200   # Strictly below persistent Macro/EEPROM sectors 0x6200..0x6DFF
MACRO_ADDR    = 0x6200   # 0x6200..0x65FF: 2 x 512B sectors for 10 x 96-char Text Macros
JOURNAL_ADDR  = 0x6600   # 0x6600..0x69FF: 32 x 32B wear-leveled EEPROM journal
KEYMAP_ADDR   = 0x6A00   # 0x6A00..0x6BFF: 128 x 4B default keymap sector
RGB_NVM_ADDR  = 0x6C00   # 0x6C00..0x6DFF: 512B custom 24-zone RGB + Password Vault
RELOC_VEC     = 0x6FFB   # Relocated reset LJMP managed by ISP bootloader

def parse_ihx(path):
    mem = {}
    upper = 0
    with open(path, "r", encoding="utf-8") as fp:
        for raw in fp:
            line = raw.strip()
            if not line or not line.startswith(":"):
                continue
            b = bytes.fromhex(line[1:])
            cnt, addr, rectype = b[0], (b[1] << 8) | b[2], b[3]
            payload = b[4:4 + cnt]
            if rectype == 0x00:
                for i, val in enumerate(payload):
                    mem[upper + addr + i] = val
            elif rectype == 0x01:
                break
            elif rectype == 0x04:
                upper = ((payload[0] << 8) | payload[1]) << 16
    return mem

def parse_keymap_from_c(keymap_c_path):
    text = open(keymap_c_path, "r", encoding="utf-8").read()
    m = re.search(r"k_default_keymap\s*\[[^\]]+\]\s*\[4\]\s*=\s*\{(.*?)\};", text, re.S)
    if not m:
        raise RuntimeError(f"Could not find k_default_keymap in {keymap_c_path}")
    entries = re.findall(
        r"\{\s*0x([0-9A-Fa-f]{2})u?\s*,\s*0x([0-9A-Fa-f]{2})u?\s*,\s*0x([0-9A-Fa-f]{2})u?\s*,\s*0x([0-9A-Fa-f]{2})u?\s*\}",
        m.group(1),
    )
    if len(entries) != 128:
        raise RuntimeError(f"Expected 128 keymap entries in {keymap_c_path}, got {len(entries)}")
    out = bytearray()
    for a, b, c, d in entries:
        out.extend([int(a, 16), int(b, 16), int(c, 16), int(d, 16)])
    return bytes(out)

def build_open_sim_bootloader():
    """
    Clean-room 4 KiB simulator bootloader stub used when a local hardware
    bootloader dump is absent (e.g. in standalone git clones / CI):
      - 0x7000 (offset 0x0000): LJMP 0x6FFB (boots relocated app reset vector)
      - 0x7B00 (offset 0x0B00): CJNE A,#0x5A,0x7000; MOV A,B(0xF0); CJNE A,#0xA5,0x7000;
                                0x7B0A: SJMP 0x7B0A (exact 10-byte gate offset matching silicon!)
    """
    bl = bytearray([0xFF] * 0x1000)
    bl[0x0000:0x0003] = bytes([0x02, 0x6F, 0xFB])
    # 0x7B00: B4 5A 05 (CJNE A,#0x5A,+5 -> 0x7B08)
    # 0x7B03: E5 F0    (MOV A,B)
    # 0x7B05: B4 A5 00 (CJNE A,#0xA5,+0 -> 0x7B08? Wait: if equal, fall through -> need 0x7B0A!)
    # Exact 10-byte gate ending at 0x7B0A:
    # 0x7B00: B4 5A 07 (3B: CJNE A,#0x5A, 0x7B0A_fail -> wait: 0x7B03+7=0x7B0A, so jump to 0x7B0C!)
    bl[0x0B00:0x0B0F] = bytes([
        0xB4, 0x5A, 0x09,       # 7B00: CJNE A, #0x5A, 0x7B0C (fail)
        0xE5, 0xF0,             # 7B03: MOV  A, B(0xF0)
        0xB4, 0xA5, 0x04,       # 7B05: CJNE A, #0xA5, 0x7B0C (fail)
        0x00, 0x00,             # 7B08..7B09: NOP, NOP -> lands cleanly at 0x7B0A on pass!
        0x80, 0xFE,             # 7B0A: SJMP 0x7B0A (ISP mode reached!)
        0x02, 0x70, 0x00,       # 7B0C: LJMP 0x7000 (wrong key -> plain reboot)
    ])
    return bytes(bl)

def write_ihx(path, data):
    lines = []
    for addr in range(0, len(data), 16):
        chunk = data[addr:addr + 16]
        rec = bytearray([len(chunk), (addr >> 8) & 0xFF, addr & 0xFF, 0x00]) + chunk
        chk = (-sum(rec)) & 0xFF
        lines.append(":" + (rec + bytes([chk])).hex().upper())
    lines.append(":00000001FF")
    with open(path, "w", encoding="utf-8") as fp:
        fp.write("\n".join(lines) + "\n")

def main():
    if len(sys.argv) < 5:
        print("Usage: make_image.py <in.ihx> <keymap.c> <bootloader.bin|-> <out_prefix>", file=sys.stderr)
        sys.exit(1)

    ihx_path, keymap_c_path, bl_path, out_prefix = sys.argv[1:5]
    mem = parse_ihx(ihx_path)
    if not mem:
        raise RuntimeError("Empty Intel HEX input")

    max_code_addr = max(mem.keys())
    print(f"[verify] Compiled code footprint: {len(mem)} bytes, highest address = 0x{max_code_addr:04X} (limit < 0x{CODE_LIMIT:04X})")
    if max_code_addr >= CODE_LIMIT:
        raise RuntimeError(f"Code address 0x{max_code_addr:04X} encroaches on reserved EEPROM flash >= 0x{CODE_LIMIT:04X}")

    img = bytearray(FIRMWARE_SIZE)
    for addr, val in mem.items():
        img[addr] = val

    # On SH68F903A silicon, erased flash state is 0x00 (byte program sets bits 0 -> 1).
    # Keep 0x6200..0x69FF (Macros + Journal) and 0x6C00..0x6DFF (RGB + Password) erased 0x00.
    img[MACRO_ADDR:KEYMAP_ADDR] = bytes([0x00] * (KEYMAP_ADDR - MACRO_ADDR))
    img[RGB_NVM_ADDR:0x6E00]    = bytes([0x00] * (0x6E00 - RGB_NVM_ADDR))

    # Populate 0x6A00..0x6BFF directly from GPLv3 firmware/keymap.c
    km_bytes = parse_keymap_from_c(keymap_c_path)
    assert len(km_bytes) == 512
    img[KEYMAP_ADDR:KEYMAP_ADDR + 512] = km_bytes

    # Pre-flight safety assertions
    assert img[0] == 0x02, f"0x0000 must be LJMP (0x02), got 0x{img[0]:02X}"
    reset_target = (img[1] << 8) | img[2]
    assert 0x0040 <= reset_target < CODE_LIMIT, f"Invalid reset target 0x{reset_target:04X}"

    assert img[0x0003] == 0x02, "Timer2 vector @ 0x0003 missing LJMP"
    assert img[0x003B] == 0x02, "USB vector @ 0x003B missing LJMP"

    # Verify ISP bootloader jump sequence (MOV B,#0xA5; MOV A,#0x5A; LJMP 0x7B00) exists in code
    isp_seq = bytes([0x75, 0xF0, 0xA5, 0x74, 0x5A, 0x02, 0x7B, 0x00])
    isp_pos = img.find(isp_seq, 0, CODE_LIMIT)
    assert isp_pos != -1, "CRITICAL: Exact SH68F903A ISP jump sequence (0x7B00, A=0x5A, B=0xA5) not found!"
    print(f"[verify] Exact ISP entry sequence verified @ 0x{isp_pos:04X} -> LJMP 0x7B00 (A=0x5A, B=0xA5)")

    # Verify HID Mouse 0x03 and Feature Report 0x05 & 0x08 descriptors are embedded
    mouse_sig = bytes.fromhex("05010902A1018503")
    rep05_sig = bytes.fromhex("0600FF0901A1018505")
    rep08_sig = bytes.fromhex("0600FF0901A1018508")
    assert img.find(mouse_sig, 0, CODE_LIMIT) != -1, "CRITICAL: HID Mouse Report 0x03 missing!"
    assert img.find(rep05_sig, 0, CODE_LIMIT) != -1, "CRITICAL: HID Feature Report 0x05 missing!"
    assert img.find(rep08_sig, 0, CODE_LIMIT) != -1, "CRITICAL: HID Feature Report 0x08 missing!"
    print("[verify] USB HID Mouse (0x03) and Feature Reports 0x05 (ISP) & 0x08 (RGB/Keymap/KeepAwake/EEPROM) verified")

    # Verify SH68F903A Macro, EEPROM journal, RGB/Password, and relocated vector sectors are erased 0x00
    assert all(b == 0x00 for b in img[MACRO_ADDR:KEYMAP_ADDR]), "CRITICAL: 0x6200..0x69FF must be erased 0x00!"
    assert all(b == 0x00 for b in img[RGB_NVM_ADDR:0x6E00]), "CRITICAL: 0x6C00..0x6DFF must be erased 0x00!"
    assert all(b == 0x00 for b in img[0x6E00:0x7000]), "CRITICAL: 0x6E00..0x6FFF must be all zeros!"
    print(f"[verify] Reset entry 0x{reset_target:04X}, Timer2 ISR 0x{(img[4]<<8)|img[5]:04X}, USB ISR 0x{(img[0x3C]<<8)|img[0x3D]:04X}")

    isp_bin = f"{out_prefix}_isp.bin"
    isp_hex = f"{out_prefix}_isp.hex"
    open(isp_bin, "wb").write(img)
    write_ihx(isp_hex, img)

    # Build full 32 KiB JTAG / simulator image (uses local bootloader dump if present, else open sim stub)
    if bl_path and bl_path != "-" and os.path.exists(bl_path):
        bl = open(bl_path, "rb").read()
        bl_src = bl_path
    else:
        bl = build_open_sim_bootloader()
        bl_src = "open-sim-stub"
    assert len(bl) == 0x1000
    jtag = bytearray(img) + bytearray(bl)
    jtag[0:3] = bytes([0x02, 0x70, 0x00])
    jtag[RELOC_VEC:RELOC_VEC + 3] = bytes([0x02, img[1], img[2]])
    jtag_bin = f"{out_prefix}_jtag_32k.bin"
    jtag_hex = f"{out_prefix}_jtag_32k.hex"
    open(jtag_bin, "wb").write(jtag)
    write_ihx(jtag_hex, jtag)

    print(f"[ok] Wrote {isp_bin} ({len(img)} B), {isp_hex}, {jtag_bin} ({len(jtag)} B, bl={bl_src})")

if __name__ == "__main__":
    main()
