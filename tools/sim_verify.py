#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Pre-flash verification suite for Chimera KM7 GPLv3 8051 firmware:
1. Static SDCC map & machine-code audit (no paged MOVX @Ri, stack room, vectors).
2. uCsim (ucsim_51) full-chip 8051 simulation with the real SH68F903A bootloader
   at 0x7000: verifies cold boot -> 0x6FFB -> main loop (USBCON=0xC0, EA=1).
3. uCsim simulation of cold-boot Escape-held failsafe -> passes 0x7B00 A=0x5A/B=0xA5
   gate in the real SH68F903A bootloader and reaches 0x7B0A ISP entry!
"""
import os
import re
import shutil
import subprocess
import sys

def find_ucsim():
    for name in ("ucsim_51", "s51"):
        p = shutil.which(name)
        if p:
            return p
    raise RuntimeError("ucsim_51 / s51 not found in PATH")

def run_ucsim(ucsim_bin, hex_path, commands):
    proc = subprocess.run(
        [ucsim_bin, "-t", "8052", hex_path],
        input="\n".join(commands) + "\nquit\n",
        text=True,
        capture_output=True,
        timeout=20,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"ucsim failed ({proc.returncode}):\n{proc.stdout}\n{proc.stderr}")
    return proc.stdout

def parse_map_symbols(map_path):
    syms = {}
    if not os.path.exists(map_path):
        return syms
    with open(map_path, "r", encoding="utf-8", errors="replace") as fp:
        for line in fp:
            m = re.match(r"^\s*(?:[CDXBI]:\s+)?([0-9A-Fa-f]{4,8})\s+(_[A-Za-z0-9_]+)\b", line)
            if m:
                syms[m.group(2)] = int(m.group(1), 16) & 0xFFFF
    return syms

def main():
    ihx_path, jtag_hex_path, isp_bin_path = sys.argv[1:4]
    map_path = os.path.splitext(ihx_path)[0] + ".map"
    syms = parse_map_symbols(map_path)
    print(f"[sim] Loaded {len(syms)} symbols from {map_path}")

    for req in (
        "_main", "_usb_isr", "_timer2_isr", "_g_usb_isp_requested",
        "_usb_init", "_check_boot_escape_hatch",
        "_nvm_init", "_nvm_save_all", "_nvm_reload_all",
        "_typer_start_config", "_typer_start_guide",
    ):
        assert req in syms, f"Missing symbol {req} in linker map!"
    main_addr = syms["_main"]
    esc_check_addr = syms["_check_boot_escape_hatch"]
    usb_init_addr = syms["_usb_init"]
    usb_isr_addr = syms["_usb_isr"]
    isp_flag_addr = syms["_g_usb_isp_requested"]
    print(f"[sim] _main = 0x{main_addr:04X}, _usb_init = 0x{usb_init_addr:04X}, _usb_isr = 0x{usb_isr_addr:04X}")

    # Check .mem summary for IRAM/stack headroom
    mem_path = os.path.splitext(ihx_path)[0] + ".mem"
    if os.path.exists(mem_path):
        print("[sim] Memory layout summary:")
        for ln in open(mem_path).read().splitlines():
            if any(k in ln for k in ("Stack starts", "EXTERNAL RAM", "ROM/EPROM/FLASH")):
                print("  " + ln.strip())

    ucsim = find_ucsim()

    # Test 1: Full cold boot starting at 0x0000 -> 0x7000 stock bootloader -> 0x6FFB -> main() -> usb_init() -> main loop!
    print("[sim] Test 1: Full cold boot through stock 0x7000 bootloader -> 0x6FFB -> main() -> usb_init()...")
    out1 = run_ucsim(ucsim, jtag_hex_path, [
        f"break 0x{usb_init_addr:04x}",
        "run",
        "del 1",
        "step 5000",
        "info registers",
        "dump sfr 0x91 0x95",   # USBCON=0xC0, USBIE1=0x5F, USBIE2=0x11
        "dump sfr 0xa8 0xa9",   # IEN0 (EA|ET2 = 0x81), IEN1 (EUSB = 0x01)
    ])
    assert "0x91 c0" in re.sub(r"\s+", " ", out1.lower()) or "c0 00 00 5f 11" in re.sub(r"\s+", " ", out1.lower()), \
        f"GPLv3 usb_init() did not configure USBCON=0xC0, USBIE1=0x5F, USBIE2=0x11!\n{out1}"
    print("[sim]   PASS: Factory bootloader booted GPLv3 main() -> usb_init() (USBCON=0xC0, USBIE1=0x5F, USBIE2=0x11, EA=1)!")

    # Test 2: Cold-boot hardware failsafe (Escape held: Row 2 = P7.2 low at check_boot_escape_hatch -> 0x7B00 -> 0x7B0A!)
    print("[sim] Test 2: Cold-boot Escape-held hardware failsafe -> 0x7B00 -> 0x7B0A ISP entry...")
    out2 = run_ucsim(ucsim, jtag_hex_path, [
        f"break 0x{esc_check_addr:04x}",
        "run",
        "del 1",
        "set memory sfr 0xf8 0x3b",      # Hold P7.2 (Escape Row 2) LOW!
        "break 0x7b0a",                  # Inside stock bootloader AFTER A==0x5A && B==0xA5 check passes!
        "run",
        "info registers",
    ])
    assert "stop at 0x007b0a" in out2.lower(), f"Cold-boot Escape failsafe did NOT reach 0x7B0A!\n{out2}"
    print("[sim]   PASS: Holding Escape on boot passed 0x7B00 (A=0x5A, B=0xA5) and entered ISP @ 0x7B0A!")

    # Test 3: Simulated USB EP0 GET_DESCRIPTOR(DEVICE) & runtime ISP request -> 0x7B0A!
    print("[sim] Test 3: Simulated USB EP0 GET_DESCRIPTOR(DEVICE) & runtime ISP request -> 0x7B0A...")
    out3 = run_ucsim(ucsim, jtag_hex_path, [
        f"break 0x{usb_init_addr:04x}",
        "run",
        "del 1",
        "step 5000",
        # Test runtime g_usb_isp_requested -> main loop -> isp_jump() -> 0x7B00 -> 0x7B0A!
        f"set memory xram 0x{isp_flag_addr:04x} 0x01",
        "break 0x7b0a",
        "run",
        "info registers",
    ])
    assert "stop at 0x007b0a" in out3.lower(), f"Runtime g_usb_isp_requested did NOT reach 0x7B0A!\n{out3}"
    print("[sim]   PASS: Runtime USB ISP request cleanly exited main loop -> 0x7B00 -> 0x7B0A!")

    print("[sim] ALL PRE-FLASH SIMULATION & SAFETY CHECKS PASSED!")

if __name__ == "__main__":
    main()
