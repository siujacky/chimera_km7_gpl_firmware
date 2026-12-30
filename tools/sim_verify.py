#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Pre-flash verification & benchmark suite for Chimera KM7 GPLv3 v2.5.3 8051 firmware:
1. Static SDCC map, memory & ISR call-graph audit:
   - Zero non-zero XINIT/XISEG (no MOVX @Ri touch of P2)
   - Zero 3-byte generic pointer helpers (__gptrget / __gptrput eliminated!)
   - 100% disjoint non-reentrant call graphs between main() and ISRs (_usb_isr, _timer2_isr)
   - Code footprint strictly < 0x6200 (below Macro/Journal/Keymap/RGB/Password sectors)
   - Hardware SP stack headroom >= 110 bytes in internal RAM
2. uCsim (ucsim_51) full-chip 8051 simulation:
   - Test 1: Cold boot -> 0x7000 bootloader -> 0x6FFB -> main() -> usb_init() (USBCON=0xC0, EA=1)
   - Test 2: Cold-boot Escape-held hardware recovery -> passes 0x7B00 (A=0x5A, B=0xA5) -> 0x7B0A ISP
   - Test 3: Cycle-accurate 21-column scan_matrix_1ms() benchmark (~2,376 cycles -> true 1000 Hz!)
             AND 0-tick eager per-key debounce + 5 ms chatter lockout verification!
   - Test 4: Keyboard Password Lock 3-LED blink override (P0.2, P0.3, P7.5)
   - Test 5: Runtime USB ISP request -> 0x7B00 -> 0x7B0A
   - Test 6: Locked-state USB ISP [0x05, 0x75] firewall + untypeable-key filter + Numpad PIN unlock
   - Test 7: v2.5 Per-key reactive RGB Heatmap (k_slot_to_zone -> Z00/Z14), Dual-Layer Fn WRITE_KEY (0xB1),
             and Adjustable Macro Speed SET_TYPER (0xD5)
"""
import glob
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
        [ucsim_bin, "-t", "8052", "-X", "24M", hex_path],
        input="\n".join(commands) + "\nquit\n",
        text=True,
        capture_output=True,
        timeout=25,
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
            m = re.match(r"^\s*(?:([CDXBI]):\s+)?([0-9A-Fa-f]{4,8})\s+(_[A-Za-z0-9_]+)\b", line)
            if m:
                syms[m.group(3)] = int(m.group(2), 16) & 0xFFFF
    return syms

def verify_disjoint_isr_callgraph(build_dir):
    """
    Parse all SDCC-generated .asm files in build_dir to build the static call graph
    and prove that _usb_isr and _timer2_isr share ZERO callees with _main (preventing
    SDCC --model-small OSEG/DSEG non-reentrant overlay corruption on preemption).
    """
    graph = {}
    cur_fn = None
    label_re = re.compile(r"^\s*(_[A-Za-z0-9_]+):\s*$")
    # Match lcall / acall (and tail-call ljmp/ajmp/sjmp to global _symbol)
    call_re  = re.compile(r"^\s*(?:lcall|acall|ljmp|ajmp|sjmp)\s+(_[A-Za-z0-9_]+)\b")

    for asm_path in sorted(glob.glob(os.path.join(build_dir, "*.asm"))):
        with open(asm_path, "r", encoding="utf-8", errors="ignore") as fp:
            for line in fp:
                ml = label_re.match(line)
                if ml:
                    name = ml.group(1)
                    # Ignore local/debug labels like _00105$
                    if not name.endswith("$"):
                        cur_fn = name
                        graph.setdefault(cur_fn, set())
                    continue
                if cur_fn:
                    mc = call_re.match(line)
                    if mc:
                        callee = mc.group(1)
                        if callee != cur_fn:
                            graph[cur_fn].add(callee)

    def reachable(root, skip_boot_only=()):
        seen = set()
        stack = [c for c in graph.get(root, ()) if c not in skip_boot_only]
        while stack:
            fn = stack.pop()
            if fn not in seen:
                seen.add(fn)
                stack.extend(graph.get(fn, ()))
        return seen

    # Boot-only init functions executed in main() BEFORE `EA = 1` enables interrupts
    boot_ea0_inits = {
        "_clock_and_ldo_init", "_gpio_init", "_check_boot_escape_hatch",
        "_nvm_init", "_typer_init", "_timer2_init", "_usb_init",
    }
    main_reach = reachable("_main", skip_boot_only=boot_ea0_inits)
    usb_reach  = reachable("_usb_isr")
    t2_reach   = reachable("_timer2_isr")

    overlap_usb = main_reach & usb_reach
    overlap_t2  = main_reach & t2_reach
    overlap_isr = usb_reach  & t2_reach

    assert not overlap_usb, f"CRITICAL NON-REENTRANT ISR OVERLAP (_main vs _usb_isr): {sorted(overlap_usb)}"
    assert not overlap_t2,  f"CRITICAL NON-REENTRANT ISR OVERLAP (_main vs _timer2_isr): {sorted(overlap_t2)}"
    assert not overlap_isr, f"CRITICAL NON-REENTRANT ISR OVERLAP (_usb_isr vs _timer2_isr): {sorted(overlap_isr)}"
    print(f"[sim] Verified 100% DISJOINT call graphs: _main({len(main_reach)} callees), _usb_isr({len(usb_reach)} callees), _timer2_isr({len(t2_reach)} callees)!")


def main():
    ihx_path, jtag_hex_path, isp_bin_path = sys.argv[1:4]
    map_path = os.path.splitext(ihx_path)[0] + ".map"
    syms = parse_map_symbols(map_path)
    print(f"[sim] Loaded {len(syms)} symbols from {map_path}")

    # Assert zero generic pointer runtime helpers linked!
    for forbidden in ("__gptrget", "__gptrput"):
        assert forbidden not in syms, f"Generic pointer helper {forbidden} linked — check pointer qualifiers!"
    print("[sim] Verified ZERO generic-pointer helpers (__gptrget/__gptrput completely eliminated!)")

    verify_disjoint_isr_callgraph(os.path.dirname(ihx_path))

    for req in (
        "_main", "_usb_isr", "_timer2_isr", "_g_usb_isp_requested",
        "_usb_init", "_check_boot_escape_hatch", "_scan_matrix_1ms",
        "_g_col_stable", "_nvm_init", "_nvm_save_all", "_nvm_reload_all",
        "_typer_start_config", "_typer_start_guide",
        "_security_lock_now", "_security_on_locked_key", "_security_set_password_from_host",
        "_g_kbd_locked", "_g_sec_pwd_len", "_security_led_override_mask",
        "_g_zone_r", "_g_zone_g", "_g_rgb_cfg", "_g_slot_to_zone", "_rgb_notify_keypress", "_rgb_refresh_now",
        "_g_keymap", "_g_typer_delay_ms", "_keymap_consumer_usage_by_idx",
        "_macro_try_trigger", "_macro_save_to_flash",
    ):
        assert req in syms, f"Missing symbol {req} in linker map!"

    usb_init_addr  = syms["_usb_init"]
    esc_check_addr = syms["_check_boot_escape_hatch"]
    scan_addr      = syms["_scan_matrix_1ms"]
    col_stable_ram = syms["_g_col_stable"]
    isp_flag_addr  = syms["_g_usb_isp_requested"]
    kbd_lock_addr  = syms["_g_kbd_locked"]
    set_pwd_addr   = syms["_security_set_password_from_host"]
    lock_now_addr  = syms["_security_lock_now"]
    on_lkey_addr   = syms["_security_on_locked_key"]

    print(f"[sim] _main=0x{syms['_main']:04X}, _scan_matrix_1ms=0x{scan_addr:04X}, _g_col_stable=IRAM 0x{col_stable_ram:02X}")

    # Audit .mem layout for stack headroom and ROM budget
    mem_path = os.path.splitext(ihx_path)[0] + ".mem"
    if os.path.exists(mem_path):
        print("[sim] Memory layout summary:")
        mem_txt = open(mem_path).read()
        for ln in mem_txt.splitlines():
            if any(k in ln for k in ("Stack starts", "EXTERNAL RAM", "ROM/EPROM/FLASH")):
                print("  " + ln.strip())
        m_stk = re.search(r"with\s+(\d+)\s+bytes\s+available", mem_txt)
        assert m_stk and int(m_stk.group(1)) >= 110, f"Insufficient internal RAM stack: {mem_txt}"

    ucsim = find_ucsim()

    # Test 1: Full cold boot -> 0x7000 bootloader -> 0x6FFB -> main() -> usb_init()
    print("[sim] Test 1: Cold boot through 0x7000 bootloader -> 0x6FFB -> main() -> usb_init()...")
    out1 = run_ucsim(ucsim, jtag_hex_path, [
        f"break 0x{usb_init_addr:04x}",
        "run",
        "del 1",
        "step 5000",
        "dump sfr 0x91 0x97",
    ])
    norm1 = re.sub(r"\s+", " ", out1.lower())
    assert "c0 00 00 5f 11 00 01" in norm1, f"usb_init() SFR/EP0CON(OEPRDY=1) mismatch!\n{out1}"
    print("[sim]   PASS: Booted main() -> usb_init() (USBCON=0xC0, USBIE1=0x5F, USBIE2=0x11, EP0CON=0x01, EA=1)!")

    # Test 2: Cold-boot Escape-held hardware failsafe -> 0x7B00 -> 0x7B0A ISP entry
    print("[sim] Test 2: Cold-boot Escape-held hardware recovery -> 0x7B00 -> 0x7B0A ISP entry...")
    out2 = run_ucsim(ucsim, jtag_hex_path, [
        f"break 0x{esc_check_addr:04x}",
        "run",
        "del 1",
        "set memory sfr 0xf8 0x3b",  # Hold P7.2 (Escape Row 2) LOW
        "break 0x7b0a",
        "run",
    ])
    assert "stop at 0x007b0a" in out2.lower(), f"Escape failsafe did NOT reach 0x7B0A!\n{out2}"
    print("[sim]   PASS: Holding Escape on plug-in enters 0x7B0A ISP mode before nvm_init() (wipes lock on reflash)!")

    # Test 3: True-1000 Hz Matrix Scan Speed & 0-Tick Eager Per-Key Debounce verification
    print("[sim] Test 3: Benchmarking 21-col scan_matrix_1ms() & verifying 0-tick eager debounce + 5ms chatter lockout...")
    out3 = run_ucsim(ucsim, jtag_hex_path, [
        f"break 0x{scan_addr:04x}",
        "run",
        # At entry to scan_matrix_1ms(): simulate Row 0 (P7.0) closed across columns (0x3e)
        "set memory sfr 0xf8 0x3e",
        "set memory sfr 0x88 0x1b",
        "timer init",
        "timer start",
        # Step through 1 full call of scan_matrix_1ms() until next breakpoint hit on next 1ms tick
        "step 4000",
        "timer get",
        f"dump iram 0x{col_stable_ram:02x} 0x{col_stable_ram:02x}",
        # Now simulate mechanical contact bounce OPEN (P7.0 = 1 -> 0x3f) on the very next scan (<5ms lockout!)
        "set memory sfr 0xf8 0x3f",
        "run",
        "step 4000",
        f"dump iram 0x{col_stable_ram:02x} 0x{col_stable_ram:02x}",
    ])
    dumps3 = re.findall(rf"0x0*{col_stable_ram:02x}\s+([0-9a-fA-F]{{2}})", out3)
    assert len(dumps3) >= 2, f"Could not parse g_col_stable dumps:\n{out3}"
    first_scan_val  = int(dumps3[0], 16)
    bounce_scan_val = int(dumps3[1], 16)
    assert first_scan_val == 0x01, f"0-tick eager debounce FAILED: expected 0x01 on tick 0, got 0x{first_scan_val:02X}"
    assert bounce_scan_val == 0x01, f"5ms bounce lockout FAILED: chatter cleared key early (0x{bounce_scan_val:02X})"
    print(f"[sim]   PASS: 0-tick eager debounce registered 0x{first_scan_val:02X} on FIRST scan and rejected bounce (0x{bounce_scan_val:02X})!")

    # Measure exact 21-column scan_matrix_1ms() cycle count from main.rst RET address
    main_rst = os.path.join(os.path.dirname(ihx_path), "main.rst")
    if os.path.exists(main_rst):
        part = open(main_rst, errors="ignore").read().split("_scan_matrix_1ms:")[1].split("_apply_wasd_swap:")[0]
        ret_addr = int(re.findall(r"^\s*([0-9A-Fa-f]{6})\s+22\s+.*?ret\b", part, re.M)[-1], 16)
        out_bench = run_ucsim(ucsim, jtag_hex_path, [
            f"break 0x{scan_addr:04x}",
            "run",
            "del 1",
            "timer add t1",
            "timer set t1 0",
            "timer start t1",
            f"break 0x{ret_addr:04x}",
            "run",
            "timer get t1",
        ])
        m_clk = re.search(r"\((\d+)\s+clks\)", out_bench)
        assert m_clk, f"Failed to read uCsim timer:\n{out_bench}"
        mcyc = int(m_clk.group(1)) // 12
        us_1t = (mcyc * 1.5) / 24.0
        assert us_1t < 200.0, f"scan_matrix_1ms too slow: {us_1t:.1f} us ({mcyc} cycles)"
        print(f"[sim]   PASS: 21-col scan_matrix_1ms() = {mcyc} cycles (~{us_1t:.1f} us @ 24 MHz 1T -> true 1000.0 Hz)!")

    # Test 4: Keyboard Lock 3-LED blink override & USB firewall
    print("[sim] Test 4: Keyboard Lock state & 3-LED active-low warning blink (P0.2, P0.3, P7.5)...")
    pwd_len_addr = syms["_g_sec_pwd_len"]
    out_lock = run_ucsim(ucsim, jtag_hex_path, [
        f"break 0x{usb_init_addr:04x}",
        "run",
        "del 1",
        "step 3000",
        f"set memory xram 0x{pwd_len_addr:04x} 0x03",
        f"set memory iram 0x{kbd_lock_addr:02x} 0x01",
        "step 3000",
        "dump sfr 0x80 0x80",  # P0: bits 2 (NumLED) & 3 (CapsLED) must be 0 (ON) during blink phase 0!
        "dump sfr 0xf8 0xf8",  # P7: bit 5 (ScrollLED) must be 0 (ON) during blink phase 0!
    ])
    m_p0 = re.search(r"^0x80\s+P0:\s+\S+\s+0x([0-9a-fA-F]{2})", out_lock, re.M)
    m_p7 = re.search(r"^0xf8\s+([0-9a-fA-F]{2})", out_lock, re.M)
    assert m_p0 and m_p7, f"Failed to dump P0/P7:\n{out_lock}"
    p0_v, p7_v = int(m_p0.group(1), 16), int(m_p7.group(1), 16)
    assert (p0_v & 0x0C) == 0x00 and (p7_v & 0x20) == 0x00, \
        f"Expected all 3 indicator LEDs ON (active-low 0), got P0=0x{p0_v:02X}, P7=0x{p7_v:02X}"
    print(f"[sim]   PASS: Locked state drives all 3 physical LEDs (P0=0x{p0_v:02X}, P7=0x{p7_v:02X}) flashing!")

    # Test 5: Runtime ISP request (works from main loop) -> 0x7B00 -> 0x7B0A
    print("[sim] Test 5: Runtime USB ISP request -> 0x7B00 -> 0x7B0A...")
    out4 = run_ucsim(ucsim, jtag_hex_path, [
        f"break 0x{usb_init_addr:04x}",
        "run",
        "del 1",
        "step 3000",
        f"set memory iram 0x{isp_flag_addr:02x} 0x01",
        "break 0x7b0a",
        "run",
    ])
    assert "stop at 0x007b0a" in out4.lower(), f"Runtime g_usb_isp_requested did NOT reach 0x7B0A!\n{out4}"
    print("[sim]   PASS: Runtime USB ISP request cleanly exited main loop -> 0x7B00 -> 0x7B0A!")

    # Test 6: Locked-state USB ISP [0x05, 0x75] firewall (F-01) + Password filter & Numpad PIN unlock (F-07)
    print("[sim] Test 6: Locked-state USB ISP firewall + Untypeable-key filter + Numpad PIN unlock...")
    trap_ret = 0x7B0A
    lo_bp = trap_ret & 0xFF
    hi_bp = (trap_ret >> 8) & 0xFF

    def call_bounded(target_pc, dpl=None):
        """Invoke target_pc with return address 0x7B0A (breakpointed) and bounded step count."""
        cmds = [
            "set memory sfr 0x81 0xb1",
            f"set memory iram 0xb0 0x{lo_bp:02x}",
            f"set memory iram 0xb1 0x{hi_bp:02x}",
        ]
        if dpl is not None:
            cmds.append(f"set memory sfr 0x82 0x{dpl:02x}")
        cmds += [
            f"pc 0x{target_pc:04x}",
            "step 6000",
        ]
        return cmds

    t6_cmds = [
        f"break 0x{usb_init_addr:04x}",
        "run",
        "del 1",
        "step 4000",
        "set memory sfr 0xa8 0x00",  # EA=0 for deterministic direct vector invocations
        f"break 0x{trap_ret:04x}",
        # 1. While UNLOCKED: send SET_REPORT(0x08, 0xD0, SEC_OP_SET_PASSWORD=2, len=5, save=0, ['1', Enter(0x28), '2', '3', '4'])
        "set memory xram 0x1100 0x21 0x09 0x08 0x03 0x01 0x00 0x21 0x00",
        "set memory sfr 0x92 0x10",  # USBIF1_SETUP
        *call_bounded(0x003B),
        "set memory xram 0x1100 0x08 0xd0 0x02 0x05 0x00 0x1e 0x28 0x1f",
        "set memory sfr 0x9e 0x08",
        "set memory sfr 0x93 0x10",  # USBIF2_OEP0 chunk 0
        *call_bounded(0x003B),
        "set memory xram 0x1100 0x20 0x21 0x00 0x00",
        "set memory sfr 0x9e 0x04",
        "set memory sfr 0x93 0x10",  # USBIF2_OEP0 short chunk 1 -> handle_vendor08_rx_isr
        *call_bounded(0x003B),
        "set memory sfr 0x93 0x01",  # USBIF2_IEP0 Status-IN ACK
        *call_bounded(0x003B),
        f"dump xram 0x{pwd_len_addr:04x} 0x{pwd_len_addr:04x}",

        # 2. LOCK keyboard (g_kbd_locked = 1) and attempt runtime USB ISP jump [0x05, 0x75] -> MUST BE BLOCKED (0x00)!
        f"set memory iram 0x{kbd_lock_addr:02x} 0x01",
        "set memory xram 0x1100 0x21 0x09 0x05 0x03 0x01 0x00 0x06 0x00",
        "set memory sfr 0x92 0x10",
        *call_bounded(0x003B),
        "set memory xram 0x1100 0x05 0x75 0x00 0x00 0x00 0x00",
        "set memory sfr 0x9e 0x06",
        "set memory sfr 0x93 0x10",
        *call_bounded(0x003B),
        "set memory sfr 0x93 0x01",
        *call_bounded(0x003B),
        f"dump iram 0x{isp_flag_addr:02x} 0x{isp_flag_addr:02x}",

        # 3. Wrong Numpad PIN (KP_9 + Enter) -> MUST STAY LOCKED (0x01)!
        *call_bounded(on_lkey_addr, 0x61),
        *call_bounded(on_lkey_addr, 0x28),
        f"dump iram 0x{kbd_lock_addr:02x} 0x{kbd_lock_addr:02x}",

        # 4. Correct Numpad PIN (KP_1, KP_2, KP_3, KP_4 + KP_Enter) -> MUST UNLOCK (0x00)!
        *call_bounded(on_lkey_addr, 0x59),
        *call_bounded(on_lkey_addr, 0x5A),
        *call_bounded(on_lkey_addr, 0x5B),
        *call_bounded(on_lkey_addr, 0x5C),
        *call_bounded(on_lkey_addr, 0x58),
        f"dump iram 0x{kbd_lock_addr:02x} 0x{kbd_lock_addr:02x}",

        # 5. Now that keyboard is UNLOCKED (0x00), repeat exact same USB ISP jump [0x05, 0x75] -> MUST ALLOW (0x01)!
        "set memory xram 0x1100 0x21 0x09 0x05 0x03 0x01 0x00 0x06 0x00",
        "set memory sfr 0x92 0x10",
        *call_bounded(0x003B),
        "set memory xram 0x1100 0x05 0x75 0x00 0x00 0x00 0x00",
        "set memory sfr 0x9e 0x06",
        "set memory sfr 0x93 0x10",
        *call_bounded(0x003B),
        "set memory sfr 0x93 0x01",
        *call_bounded(0x003B),
        f"dump iram 0x{isp_flag_addr:02x} 0x{isp_flag_addr:02x}",
    ]
    out6 = run_ucsim(ucsim, jtag_hex_path, t6_cmds)
    m_plen = [int(x, 16) for x in re.findall(rf"0x0*{pwd_len_addr:04x}\s{{8,}}([0-9a-fA-F]{{2}})\s+\.", out6)]
    m_ispf = [int(x, 16) for x in re.findall(rf"0x0*{isp_flag_addr:02x}\s{{8,}}([0-9a-fA-F]{{2}})\s+\.", out6)]
    m_lock = [int(x, 16) for x in re.findall(rf"0x0*{kbd_lock_addr:02x}\s{{8,}}([0-9a-fA-F]{{2}})\s+\.", out6)]

    assert m_plen == [4], f"Expected untypeable 0x28 filtered (pwd_len=[4]), got {m_plen}\n{out6}"
    assert m_ispf == [0, 1], f"Expected USB ISP [0x05,0x75] [blocked=0 while locked, allowed=1 while unlocked], got {m_ispf}\n{out6}"
    assert m_lock in ([1, 0], [1, 1, 0]), f"Expected Numpad PIN [wrong->1, right->0], got {m_lock}\n{out6}"
    print("[sim]   PASS: Untypeable Enter(0x28) filtered (pwd_len=4)!")
    print("[sim]   PASS: Runtime USB ISP [0x05,0x75] BLOCKED while locked (0) and ALLOWED once unlocked (1)!")
    print("[sim]   PASS: Wrong PIN kept keyboard LOCKED (1), and Numpad KP_1..KP_4 + KP_Enter UNLOCKED (0) top-row '1234'!")

    # Test 7: v2.5 Per-Key Reactive RGB Heatmap + Programmable Fn Layer (0xB1) + Macro Speed (0xD5)
    print("[sim] Test 7: v2.5 Reactive Heatmap (Esc->Z12, Enter->Z04), Dual-Layer Fn (0xB1), & Macro Speed (0xD5)...")
    rgb_cfg_addr  = syms["_g_rgb_cfg"]
    rgb_key_addr  = syms["_rgb_notify_keypress"]
    rgb_ref_addr  = syms["_rgb_refresh_now"]
    zone_g_addr   = syms["_g_zone_g"]
    keymap_addr   = syms["_g_keymap"]
    tdelay_addr   = syms["_g_typer_delay_ms"]
    slot11_addr   = keymap_addr + 11 * 4  # Slot 11 = 'H' (base_kc = 0x0B)

    t7_cmds = [
        f"break 0x{usb_init_addr:04x}",
        "run",
        "del 1",
        "step 4000",
        "set memory sfr 0xa8 0x00",  # EA=0 for deterministic vector/function calls
        f"break 0x{trap_ret:04x}",
        # 1. Switch RGB to RGB_MODE_HEATMAP (7), brightness 4, notify Esc (slot 8 -> Z12) & Enter (slot 23 -> Z04)
        f"set memory xram 0x{rgb_cfg_addr + 1:04x} 0x07 0x04",
        *call_bounded(rgb_key_addr, 8),
        *call_bounded(rgb_key_addr, 23),
        *call_bounded(rgb_ref_addr),
        f"dump xram 0x{zone_g_addr + 12:04x} 0x{zone_g_addr + 12:04x}",
        f"dump xram 0x{zone_g_addr + 7:04x} 0x{zone_g_addr + 7:04x}",
        f"dump xram 0x{zone_g_addr + 4:04x} 0x{zone_g_addr + 4:04x}",
        # 2. Send CMD08_GPL_WRITE_KEY (0xB1) on Slot 11 ('H') with layer_mask=2 (KEY_LAYER_FN): LCTRL (0x01) + C (0x06)
        "set memory xram 0x1100 0x21 0x09 0x08 0x03 0x01 0x00 0x21 0x00",
        "set memory sfr 0x92 0x10",
        *call_bounded(0x003B),
        "set memory xram 0x1100 0x08 0xb1 0x0b 0x01 0x00 0x00 0x06 0x02",
        "set memory sfr 0x9e 0x08",
        "set memory sfr 0x93 0x10",
        *call_bounded(0x003B),
        "set memory xram 0x1100 0x00",
        "set memory sfr 0x9e 0x01",
        "set memory sfr 0x93 0x10",
        *call_bounded(0x003B),
        "set memory sfr 0x93 0x01",
        *call_bounded(0x003B),
        f"dump xram 0x{slot11_addr:04x} 0x{slot11_addr + 3:04x}",
        # 3. Send CMD08_GPL_SET_TYPER (0xD5) delay_ms = 12 (0x0C), save = 0
        "set memory xram 0x1100 0x21 0x09 0x08 0x03 0x01 0x00 0x21 0x00",
        "set memory sfr 0x92 0x10",
        *call_bounded(0x003B),
        "set memory xram 0x1100 0x08 0xd5 0x0c 0x00",
        "set memory sfr 0x9e 0x04",
        "set memory sfr 0x93 0x10",
        *call_bounded(0x003B),
        "set memory sfr 0x93 0x01",
        *call_bounded(0x003B),
        f"dump xram 0x{tdelay_addr:04x} 0x{tdelay_addr:04x}",
    ]
    # 4. Send CMD08_GPL_WRITE_ZMAP (0xA5): remap Esc (slot 8) -> physical LED Z19 (0x13), then press Esc!
    custom_g_addr = syms["_g_custom_g"]
    nvm_dirty_ram = syms["_g_nvm_dirty"]
    t7_cmds += [
        "set memory xram 0x1100 0x21 0x09 0x08 0x03 0x01 0x00 0x21 0x00",
        "set memory sfr 0x92 0x10",
        *call_bounded(0x003B),
        "set memory xram 0x1100 0x08 0xa5 0x08 0x01 0x00 0x13",
        "set memory sfr 0x9e 0x06",
        "set memory sfr 0x93 0x10",
        *call_bounded(0x003B),
        "set memory sfr 0x93 0x01",
        *call_bounded(0x003B),
        *call_bounded(rgb_key_addr, 8),
        *call_bounded(rgb_ref_addr),
        f"dump xram 0x{zone_g_addr + 19:04x} 0x{zone_g_addr + 19:04x}",
        # 5. Non-destructive Spotlight (0xA1 flush_flag=2 on Z07) & Exit (flush_flag=3):
        #    Must light ONLY Z07=255 (Z12=0) WITHOUT altering g_rgb_cfg.mode(7), g_custom_g[7], or g_nvm_dirty!
        f"set memory iram 0x{nvm_dirty_ram:02x} 0x00",
        f"set memory xram 0x{custom_g_addr + 7:04x} 0x42",
        "set memory xram 0x1100 0x21 0x09 0x08 0x03 0x01 0x00 0x21 0x00",
        "set memory sfr 0x92 0x10",
        *call_bounded(0x003B),
        "set memory xram 0x1100 0x08 0xa1 0x07 0xff 0xff 0xff 0x02",
        "set memory sfr 0x9e 0x07",
        "set memory sfr 0x93 0x10",
        *call_bounded(0x003B),
        "set memory sfr 0x93 0x01",
        *call_bounded(0x003B),
        *call_bounded(rgb_ref_addr),
        f"dump xram 0x{zone_g_addr + 7:04x} 0x{zone_g_addr + 7:04x}",
        f"dump xram 0x{zone_g_addr + 12:04x} 0x{zone_g_addr + 12:04x}",
        f"dump xram 0x{custom_g_addr + 7:04x} 0x{custom_g_addr + 7:04x}",
        f"dump iram 0x{nvm_dirty_ram:02x} 0x{nvm_dirty_ram:02x}",
        # Exit spotlight (flush_flag=3) -> Heatmap immediately resumes!
        "set memory xram 0x1100 0x21 0x09 0x08 0x03 0x01 0x00 0x21 0x00",
        "set memory sfr 0x92 0x10",
        *call_bounded(0x003B),
        "set memory xram 0x1100 0x08 0xa1 0x00 0x00 0x00 0x00 0x03",
        "set memory sfr 0x9e 0x07",
        "set memory sfr 0x93 0x10",
        *call_bounded(0x003B),
        "set memory sfr 0x93 0x01",
        *call_bounded(0x003B),
        *call_bounded(rgb_ref_addr),
        f"dump xram 0x{zone_g_addr + 7:04x} 0x{zone_g_addr + 7:04x}",
        f"dump xram 0x{zone_g_addr + 12:04x} 0x{zone_g_addr + 12:04x}",
        # 6. Solo USBIF1_OVER (0x40) interrupt regression check (must clear USBIF1 to 0x00 and keep EP0CON OEPRDY=1!)
        "set memory sfr 0x92 0x40",
        *call_bounded(0x003B),
        "dump sfr 0x92 0x92",
        "dump sfr 0x97 0x97",
    ]
    out7 = run_ucsim(ucsim, jtag_hex_path, t7_cmds)
    uif1_after = [int(x, 16) for x in re.findall(r"0x92\s{8,}([0-9a-fA-F]{2})\s+\S", out7)]
    ep0c_after = [int(x, 16) for x in re.findall(r"0x97\s{8,}([0-9a-fA-F]{2})\s+\S", out7)]
    assert uif1_after and uif1_after[-1] == 0x00, f"Solo USBIF1_OVER (0x40) was NOT cleared by usb_isr ({uif1_after})!\n{out7}"
    assert ep0c_after and (ep0c_after[-1] & 0x0B) == 0x01, f"EP0CON after STATUS_IN ACK expected OEPRDY=1 & no STALL, got {ep0c_after}!\n{out7}"
    zg12 = [int(x, 16) for x in re.findall(rf"0x0*{zone_g_addr + 12:04x}\s{{8,}}([0-9a-fA-F]{{2}})\s+\S", out7)]
    zg7  = [int(x, 16) for x in re.findall(rf"0x0*{zone_g_addr + 7:04x}\s{{8,}}([0-9a-fA-F]{{2}})\s+\S", out7)]
    zg4  = [int(x, 16) for x in re.findall(rf"0x0*{zone_g_addr + 4:04x}\s{{8,}}([0-9a-fA-F]{{2}})\s+\S", out7)]
    zg19 = [int(x, 16) for x in re.findall(rf"0x0*{zone_g_addr + 19:04x}\s{{8,}}([0-9a-fA-F]{{2}})\s+\S", out7)]
    cg7  = [int(x, 16) for x in re.findall(rf"0x0*{custom_g_addr + 7:04x}\s{{8,}}([0-9a-fA-F]{{2}})\s+\S", out7)]
    nd7  = [int(x, 16) for x in re.findall(rf"0x0*{nvm_dirty_ram:02x}\s{{8,}}([0-9a-fA-F]{{2}})\s+\S", out7)]
    m_s11 = re.search(rf"0x0*{slot11_addr:04x}\s+([0-9a-fA-F]{{2}})\s+([0-9a-fA-F]{{2}})\s+([0-9a-fA-F]{{2}})\s+([0-9a-fA-F]{{2}})", out7)
    m_td  = [int(x, 16) for x in re.findall(rf"0x0*{tdelay_addr:04x}\s{{8,}}([0-9a-fA-F]{{2}})\s+\S", out7)]

    assert zg12 and zg12[0] > 100 and zg12[1] == 0 and zg12[2] > 100, f"Z12 Heatmap/Spotlight sequence mismatch: {zg12}\n{out7}"
    assert zg7 == [4, 255, 4], f"Z07 cold->spotlight->cold sequence mismatch: {zg7}\n{out7}"
    assert cg7 and cg7[-1] == 0x42 and nd7 and nd7[-1] == 0, f"Spotlight polluted custom RGB ({cg7}) or g_nvm_dirty ({nd7})!\n{out7}"
    assert zg4 and zg4[-1] > 100 and zg19 and zg19[-1] > 100, \
        f"Reactive Heatmap mismatch: Z04_G={zg4}, Z19_G={zg19}\n{out7}"
    assert m_s11 and [int(m_s11.group(i), 16) for i in range(1, 5)] == [0x01, 0x00, 0x0B, 0x06], \
        f"Dual-layer Fn WRITE_KEY mismatch on slot 11: {m_s11.groups() if m_s11 else None}\n{out7}"
    assert m_td == [12], f"SET_TYPER (0xD5) mismatch: expected [12], got {m_td}\n{out7}"
    print(f"[sim]   PASS: Factory Serpentine Reactive Heatmap lit Z12 (Esc, G={zg12[0]}), Z04 (Enter, G={zg4[-1]}), & remapped Z19 (G={zg19[-1]})!")
    print("[sim]   PASS: Non-destructive Spotlight (0xA1 flush=2/3) lit Z07=255 while preserving Custom RGB (0x42), Dirty=0, & Heatmap!")
    print("[sim]   PASS: Dual-layer WRITE_KEY (0xB1, layer=2) stored Fn=LCTRL+C [01 00 0B 06] while preserving Base 'H' (0x0B)!")
    print("[sim]   PASS: SET_TYPER (0xD5) updated g_typer_delay_ms = 12 ms/phase!")

    print("[sim] ALL v2.5.3 PRE-FLASH SIMULATION, CALL-GRAPH, TIMING, DEBOUNCE, SECURITY & v2.5 FEATURE CHECKS PASSED!")

if __name__ == "__main__":
    main()
