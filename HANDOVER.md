# Chimera KM7 GPLv3 Firmware — Hardware Reference, Lessons Learned & Next-AI Handover Guide

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

This document is the complete **engineering handover, silicon hardware map, reverse-engineering reference, and hard-won lessons-learned playbook** for the **iBUYPOWER Chimera KM7** open-source GPLv3 firmware (`v2.5.3`) and host tooling (`WebHID Studio`, `webcam_map_leds.py`, `chimera-km7-ctl`, `chimera_km7_ui.py`).

It is written specifically so that **the next AI agent or human firmware engineer** can pick up this repository cold and safely modify, verify, flash, and release new firmware **without bricking the keyboard, corrupting 8051 ISR RAM, breaking clean-room GPLv3 licensing, or tripping SDCC compiler traps**.

---

## 1. Quick Orientation for the Next AI Agent

### 1.1 Critical Non-Negotiable Hardware & Licensing Invariants

> [!CAUTION]
> **Read these 7 invariants before editing any file in `firmware/` or `tools/`:**
> 1. **Never Touch `>= 0x6E00` from Firmware or Image Builders:** On `SH68F903A`, `0x7000..0x7FFF` is the factory USB HID ISP bootloader (`0603:1020`), and **`0x6FFB..0x6FFD`** (inside 512-byte Sector `0x37`, `0x6E00..0x6FFF`) is the relocated application boot `LJMP` written by the ISP bootloader during flashing. `0x6E00..0x6FFF` in `build/chimera_km7_gpl_isp.bin` **must** remain all `0x00`, and `ssp_erase_sector()` / `ssp_write_byte()` **must** stay hard-clamped to `0x6200..0x6DFF` (Sectors `0x31..0x36`).
> 2. **Keep `check_boot_escape_hatch()` First in `main()` (Before `nvm_init()` & `usb_init()`):** Holding physical **`Esc`** (`Col 1 = P1.5`, `Row 2 = P7.2`) while plugging in the USB cable jumps directly to `0x7B00` (`A=0x5A, B=0xA5`) before EEPROM/lock state loads. This is the unbrickable hardware recovery and forgotten-password wipe path.
> 3. **SH68F903A Flash Polarity is Inverted (`0x00` = Erased, `0 -> 1` = Programmed):** Erasing a 512-byte sector sets all bytes to **`0x00`** (NOT `0xFF`!), and byte programming (`SSP_CMD_PROGRAM = 0x6E`) sets bits `0 -> 1`.
> 4. **Keep `_main`, `_usb_isr`, and `_timer2_isr` Call Graphs 100% Disjoint:** Under SDCC `--model-small`, non-reentrant locals and 2nd+ parameters live at fixed `DSEG`/`OSEG` addresses (not on the hardware stack). Any function called by both `main()` and `usb_isr()` will corrupt RAM on interrupt preemption. `tools/sim_verify.py` statically parses every `.asm` file and fails the build if *any* callee overlaps.
> 5. **Strict Clean-Room GPLv3 Boundary:** Never read, copy bytes from, or commit proprietary OEM binary backups (such as `../chimera_km7_firmware.bin` or `../chimera_km7_bootloader.bin` outside the repo). Always ensure `make clean && make all STOCK_BL=- && make check STOCK_BL=-` passes with zero external binaries.
> 6. **Stay Within the `SDCC 4.2.0` (`ubuntu-latest` CI) Code Ceiling (`< 0x6200` = `25,088 B`):** Local `SDCC 4.6.0` emits ~550 B smaller code than Ubuntu 24.04's `SDCC 4.2.0`. Keep local `SDCC 4.6.0` code footprint **`<= 24,450 B`** (`0x5F82`) so `SDCC 4.2.0` stays safely below `0x6200` (`25,088 B`).
> 7. **Live Desk Keyboard Etiquette:** Never run `lock now` during automated tests (unlocking requires physical typing on the desk keyboard), grab `evdev` (`EVIOCGRAB`) when streaming test macros so stray text isn't typed into the user's active window, and always finish hardware test runs with `./build/chimera-km7-ctl reset --save`.

### 1.2 Repository Map

| Path | Role |
| :--- | :--- |
| `firmware/sh68f903a.h` | Clean-room SFR, GPIO bit, Timer2, SSP Flash, and USB SIE XRAM (`0x1100..0x11BF`) definitions for **Sino Wealth `SH68F903A` (`BYK903`)** |
| `firmware/protocol.h` | Shared C header (`SDCC` + `GCC`) defining USB VID:PID (`3402:0301`), HID Report IDs (`0x01..0x08`), and Vendor Report `0x08` opcodes (`0xA0..0xD5`) |
| `firmware/main.c` | Custom `__sdcc_external_startup()`, 24 MHz PLL init, `check_boot_escape_hatch()`, `1,000.0 Hz` Timer2 tick, `151 µs` 21-col scan, 0-tick eager 5 ms debounce, 4-tier programmable `Fn`-layer dispatch (`s_col_fn_active`), and NKRO/6KRO report builder |
| `firmware/usb.c` / `usb.h` | Interrupt-driven EP0/EP1/EP2 USB HID stack, composite descriptors, locked-state `[0x05, 0x75]` ISP firewall, and zero-`DSEG` `handle_vendor08_rx_isr()` / `build_vendor08_tx()` |
| `firmware/rgb.c` / `rgb.h` | Split-phase `50 Hz` (`ms 19` math / `ms 20` cycle-accurate 24 MHz 1T `P5.2` assembly bit-bang) 24-zone WS2812B engine + per-key reactive **Ripple** & **Thermal Heatmap** (`k_slot_to_zone[126]`) + 1-arg `rgb_banner()` overlays |
| `firmware/keymap.c` / `keymap.h` | Complete 21×6 (`126`-slot) dual-layer Base + Programmable `Fn` keymap (`"K2"` marker, 16 Consumer usages, seamless `"KM"` migration) + bounded `ssp_erase_sector()` / `ssp_write_byte()` (`0x6200..0x6DFF` only) |
| `firmware/nvm.c` / `nvm.h` | Explicit `Fn + S` persistence manager & 32-slot wear-leveled settings journal (`0x6600..0x69FF`, packing `g_typer_delay_ms` in byte `29` bits `2..7`) with atomic `EA = 0` `g_nvm_dirty` snapshot |
| `firmware/security.c` / `security.h` | Persistent Keyboard Password Lock (`1..16` keys, write-only Vault @ `0x6C80`), custom Lock Key, Numpad canonicalization, 3-LED `~4 Hz` warning blink, and constant-time unlock check |
| `firmware/macro.c` / `macro.h` | 10-slot `Fn + Key` Text Macro onboard recorder (`Fn + Tab`) and 2-sector Flash storage (`0x6200..0x65FF`, up to `96` ASCII chars per slot) |
| `firmware/typer.c` / `typer.h` | Adjustable `1..20 ms` (`1,000 Hz` fast stream to `20 ms` KVM compatibility, `Fn + 8/9`, `0xD5`) Caps-Lock-aware ASCII-to-HID text streamer (`Fn + P` live config, `Fn + H` quick guide, and `Fn + Key` macro playback) |
| `cli/chimera-km7-ctl.c` | Zero-dependency native Linux `hidraw` C11 CLI (`-Wall -Wextra -Werror`) |
| `gui/chimera_km7_ui.py` | Zero-dependency cross-platform Python GUI (`Tkinter`), CLI (`--cli`), and localhost WebHID/Linux `sinowisp` ISP bridge (`--web`, CSRF-hardened) |
| `readme.html` | Interactive Single-File WebHID Configurator, 104-Key Visual Map, Keymap Inspector, and Browser ISP Flasher (embeds Base64 `28,672 B` firmware + WebCrypto SHA-256 check) |
| `releases/chimera_km7_webhid_studio.html` | Auto-generated standalone mirror of `readme.html` published to GitHub Releases & GitHub Pages |
| `tools/make_image.py` | Builds `28,672 B` ISP `.bin`/`.hex` + `32,768 B` simulator `.bin`/`.hex` (with clean-room 15-byte open sim bootloader stub when `STOCK_BL=-`) and runs static binary safety assertions |
| `tools/embed_firmware_html.py` | Embeds `build/chimera_km7_gpl_isp.bin` (Base64 + SHA-256) into `readme.html` and syncs `releases/` |
| `tools/webcam_map_leds.py` | Zero-dependency stdlib Python + `ffmpeg` webcam 24-LED (`Z00..Z23`) <-> 104-key auto-calibrator (full-pixel inverse-homography keycap+gap integration + automatic Linux V4L2 exposure lock + dark-frame subtraction + multi-LED peak detection + diagnostic PNG + `--self-test`) |
| `tools/sim_verify.py` | Pre-flash gate: static `.map` zero-`__gptr*` check, static `.asm` disjoint ISR call-graph audit (`lcall/acall/ljmp/ajmp/sjmp`), and 7 `ucsim_51` tests (cold boot + `EP0CON`, `Esc` ISP recovery, cycle benchmark + 0-tick debounce, 3-LED lock blink, runtime ISP, locked ISP firewall + Numpad PIN unlock, and `v2.5.3` serpentine reactive Heatmap + non-destructive spotlight + solo `USBIF1_OVER` clearing + dual-layer `Fn` + macro speed) |
| `.github/workflows/ci.yml` | Automated push / PR DevOps CI on Ubuntu 24.04 (`SDCC 4.2.0`): clean-room build, static disjoint-ISR audit, `uCsim` `Tests 1..7`, webcam `--self-test`, Python compile, and Node JS + Base64 SHA-256 parity check |
| `.github/workflows/pages.yml` | Automatic deployment of single-file WebHID Studio (`readme.html` $\rightarrow$ `index.html`) to GitHub Pages HTTPS |
| `.github/workflows/release.yml` | Tag-triggered (`v*`) Ubuntu 24.04 build, `uCsim` verification, `SHA256SUMS.txt` generation, and 8-asset GitHub Release publisher |
| `udev/62-sinowealth-isp.rules` | Linux `uaccess` udev rules for rootless WebHID, Python UI, and C CLI access (`3402:0301` & `0603:1020`) |

---

## 2. Complete Hardware & Silicon Architecture (`iBUYPOWER Chimera KM7`)

### 2.1 MCU, Clocking & Boot Chain

- **Keyboard USB Identity (Application Mode):** `VID:PID = 0x3402:0x0301` (*iBUYPOWER Chimera KM7* / OEM HYTE Nexus signature `0x8D 0xF8`, 24 RGB zones).
- **ISP Bootloader USB Identity:** `VID:PID = 0x0603:0x1020` (*Sino Wealth USB HID ISP Device*, endpointless EP0 HID Feature Report protocol compatible with [`sinowisp`](https://github.com/karstx/sinowisp) `--platform sh68f881`).
- **MCU Silicon:** **Sino Wealth `SH68F903A`** (package marking **`BYK903`**), high-speed **1T 8051** core running at **24 MHz** from internal oscillator + PLL (`REGCON = 0x01` $\rightarrow$ `CLKCON = 0x08` $\rightarrow$ `PLLCON = 0x02` $\rightarrow$ `PLLCON = 0x03` $\rightarrow$ `CLKCON = 0x0C`).
  - **Code / Data Flash:** `32 KiB` total (`0x0000..0x7FFF`), organized in **512-byte SSP erase sectors**.
  - **Internal RAM (`IRAM`):** `256 B` (`0x00..0x7F` direct `DSEG`/`BSEG`, `0x80..0xFF` indirect `ISEG` + downward/upward hardware stack `SP`).
  - **External On-Chip RAM (`XRAM`):** `4,096 B` general-purpose (`0x0000..0x0FFF`) + dedicated dual-port USB SIE endpoint buffers at **`0x1100..0x11BF`**.
  - **Watchdog Timer (`WDT`):** Always active in hardware option bits; kick regularly via `RSTSTAT = 0x00` (`wdt_kick()`).

```mermaid
flowchart LR
    POR["Power-On / USB Reset"] --> BL["0x7000: Hardware ISP Bootloader (4 KiB)"]
    BL -- "Valid App Enabled" --> Reloc["0x6FFB: Relocated LJMP ResetEntry"]
    Reloc --> Startup["__sdcc_external_startup() (Clear IRAM + 4K XRAM, return 1)"]
    Startup --> Esc{"Esc Held 60 ms? (P1.5 Low -> P7.2 Low)"}
    Esc -- "Yes (Failsafe)" --> ISP["0x7B00 (A=0x5A, B=0xA5) -> 0603:1020 ISP Mode"]
    Esc -- "No" --> NVM["nvm_init() -> usb_init() -> EA=1 -> 1,000.0 Hz Main Loop"]
    NVM -- "Unlocked [0x05, 0x75] or Fn+Bksp+Esc" --> ISP
```

### 2.2 Flash & EEPROM Memory Map (`32 KiB`, `0x0000..0x7FFF`)

| Address Range | 512 B Sector(s) | Size | Erased State | Purpose & Format |
| :--- | :--- | :--- | :--- | :--- |
| `0x0000..0x61FF` | `0x00..0x30` | `25,088 B` | `0x00` | **Application Code & `__code` Constants** (`v2.5.3` uses `24,406 B` / `0x5F55` on `SDCC 4.6.0` and links `< 0x6200` on Ubuntu 24.04 `SDCC 4.2.0`). Note: ISP bootloader rewrites `0x0000..0x0002` on flash and copies original `LJMP` to `0x6FFB..0x6FFD`. |
| `0x6200..0x63FF` | `0x31` | `512 B` | `0x00` | **Text Macro Bank 0** — Header `4D 35 00 <chk>` + Slots `0..4` (`5 × 98 B = 490 B`). |
| `0x6400..0x65FF` | `0x32` | `512 B` | `0x00` | **Text Macro Bank 1** — Header `4D 35 05 <chk>` + Slots `5..9` (`5 × 98 B = 490 B`). |
| `0x6600..0x69FF` | `0x33..0x34` | `1,024 B` | `0x00` | **Wear-Leveled Settings Journal** — `32 × 32 B` append-only slots (`A5 5A <seq> ... <chk>`): RGB config, Win-Lock/WASD, Keep-Awake struct (`15 B`), `edit_zone`, `lock_slot ^ 0xFF`, `lock_use_fn | (typer_delay_ms << 2)`, and persistent `locked` bit. |
| `0x6A00..0x6BFF` | `0x35` | `512 B` | Preloaded | **126-Slot Dual-Layer Matrix Keymap** — `128 × 4 B` (`[fn_attr, base_mod, base_code, fn_code]`; slot `127` magic `A5 5A 4B 32` `"K2"` with automatic migration from `v2.4` `"KM"`). Pre-populated at build time from `k_default_keymap` in `firmware/keymap.c` (including `F1..F12` consumer media bindings). |
| `0x6C00..0x6DFF` | `0x36` | `512 B` | `0x00` | **Co-Managed Sector `0x36`:**<br>• `0x6C00..0x6C77`: 24-Zone Custom RGB Palette (`0xAA`, header `A5 5A` @ `+16`, `24 × 3 B` @ `+32`)<br>• `0x6C80..0x6C93`: **Write-Only Password Vault** (`50 57 <len> <chk> <kc0..kc15>`)<br>• `0x6CA0..0x6D1F`: **Calibrated 126-Slot $\rightarrow$ LED Zone Map** (`5A 4D` `"ZM"` + `g_slot_to_zone[126]`) |
| `0x6E00..0x6FFF` | `0x37` | `512 B` | `0x00` | **Bootloader-Managed Relocation Sector — DO NOT ERASE OR WRITE AT RUNTIME!** Contains relocated app `LJMP` at `0x6FFB..0x6FFD` written by `sinowisp` / ISP bootloader. |
| `0x7000..0x7FFF` | Hardware-Protected | `4,096 B` | Factory ROM | **Sino Wealth USB HID ISP Bootloader (`0603:1020`)**; software entry point **`0x7B00`** (`A = 0x5A`, `B = 0xA5`; lands at `0x7B0A` on valid key, warm-resets to `0x7000` on wrong key). |

### 2.3 SSP Self-Programming Unlock Sequence (`firmware/keymap.c`)

To erase a 512-byte sector or program a byte (`0 -> 1` bits) from running firmware:
1. Disable interrupts (`saved_ea = EA; EA = 0;`) and kick watchdog (`RSTSTAT = 0`).
2. Set `FLASHCON = 0`.
3. For **512-byte Sector Erase** (`sector_512b` in `0x31..0x36`):
   - `XPAGE = (uint8_t)(sector_512b << 1);` (upper byte of `sector_512b * 512`)
   - `IB_OFFSET = 0;`
   - `IB_CON1 = 0xE6;` (`SSP_CMD_ERASE`)
4. For **Byte Program** (`addr` in `0x6200..0x6DFF`):
   - `XPAGE = (uint8_t)(addr >> 8);`
   - `IB_OFFSET = (uint8_t)(addr & 0xFF);`
   - `IB_DATA = val;`
   - `IB_CON1 = 0x6E;` (`SSP_CMD_PROGRAM`)
5. Execute the exact 4-step hardware unlock key sequence followed by 4 `NOP`s (CPU stalls automatically while Flash operation completes, ~18 ms for erase, ~30 µs for byte write):
   ```c
   IB_CON2 = 0x05u;
   IB_CON3 = 0x0Au;
   IB_CON4 = 0x09u;
   IB_CON5 = 0x06u;
   __asm nop __endasm; __asm nop __endasm; __asm nop __endasm; __asm nop __endasm;
   IB_CON1 = 0u; IB_CON2 = 0u; IB_CON3 = 0u; IB_CON4 = 0u; IB_CON5 = 0u;
   ```
6. Restore `EA = saved_ea;` and kick watchdog.

### 2.4 Non-Standard Interrupt Vectors & Timer 2 (`1,000.0 Hz`)

> [!WARNING]
> **Sino Wealth `SH68F903A` Interrupt Vector Trap:** Unlike standard Intel 8052 MCUs (where Timer 2 is Vector 5 @ `0x002B` and `ET2` is `IE.5`), on **`SH68F903A`**:
> - **Timer 2 is Interrupt Vector `0` (`0x0003`)**, enabled by **`ET2` = `IEN0.0` (`0xA8` bit 0)**!
> - **USB SIE is Interrupt Vector `7` (`0x003B`)**, enabled by **`IEN1_EUSB` = `IEN1.0` (`0xA9` bit 0)**!

- **Timer 2 Reload Calculation:** `24 MHz / 12 = 2.000 MHz` Timer2 input clock; `RCAP2H:RCAP2L = 0xF82F` (`65536 - 63535 = 2001` $\rightarrow$ `2000` ticks in 16-bit auto-reload mode) = **`1.000 ms` (`1,000.0 Hz`)**.

### 2.5 Exact 21×6 Key Matrix, Indicator LEDs & 24-Zone WS2812B Pinout

- **Matrix Scanning Topology:** **21 Columns × 6 Rows = 126 slots** (`slot = col * 6 + row`).
  - Idle state: all 21 column pins configured as **inputs with internal pull-ups** (`PxCR` bit = `0`, `PxPCR` bit = `1`, `Px` latch bit = `1`) so dual-key presses without diodes or across shared traces cannot short push-pull outputs together.
  - Active strobe (`sample_col_fast()`): drive **one** column output LOW (`PxCR |= mask; Px &= ~mask`), wait `~1.0 µs` RC settle, dual-sample `P7` (`Row 0..3` = `~P7 & 0x0F`) and `P5` (`Row 4..5` = `(~P5 << 1) & 0x30`) separated by 4 `NOP`s (`r1 & r2` EMI glitch filter), then release the column back to pulled-up input (`Px |= mask; PxCR &= ~mask`). Total 21-column scan + 0-tick eager debounce takes **`2,418` cycles (`~151.1 µs`)**, leaving `~849 µs` per `1 ms` frame!

| Matrix Axis | Index | MCU GPIO Pin | Notes |
| :--- | :--- | :--- | :--- |
| **Columns `0..1`** | `0, 1` | `P1.4, P1.5` | `Col 1, Row 2` (Slot `8`) = **`Escape`** (cold-boot ISP recovery pin!) |
| **Columns `2..7`** | `2..7` | `P2.0 .. P2.5` | **Why `__sdcc_external_startup()` MUST return `1`:** `P2` is matrix columns, NOT an `XDATA` page latch! |
| **Columns `8..13`** | `8..13` | `P3.0 .. P3.5` | `Col 10, Row 1` (Slot `61`) = **`Backspace`** (`Fn + Backspace + Esc` = runtime ISP) |
| **Columns `14..17`** | `14..17` | `P1.3, P1.2, P1.1, P1.0` | `Col 17, Row 3` (Slot `105`) = **`Fn`** (hardware layer key, protected from remap) |
| **Columns `18..20`** | `18..20` | `P6.0, P6.1, P6.2` | Rightmost numpad columns |
| **Rows `0..3`** | `0..3` | `P7.0, P7.1, P7.2, P7.3` | Active-low inputs (`P7PCR = 0xFF`) |
| **Rows `4..5`** | `4..5` | `P5.3, P5.4` | Active-low inputs (`P5PCR = 0xFF`) |
| **Indicator LEDs** | Num / Caps / Scroll | `P0.2`, `P0.3`, `P7.5` | **Active-low** (`0 = LED ON`, `1 = LED OFF`) |
| **WS2812B RGB** | 24 Zones (`Z00..Z23`) | `P5.2` (`PIN_WS2812`) | **GRB** byte order (`Green, Red, Blue`); 24 MHz 1T cycle-counted assembly (`~818.6 µs` total 24-packet flush; several zones drive 2–4 physical WS2812B LEDs wired in parallel on the PCB) |

#### 2.5.1 Hardware-Calibrated 2-Row Clockwise Serpentine WS2812B PCB Map & `uCsim` Cycle Profile

Optical dark-frame webcam calibration (`tools/webcam_map_leds.py`) + OEM firmware audit (`0x3DEC: CJNE A, #0x18`) established that the Chimera KM7 shifts out **strictly 24 WS2812B data packets (`Z00..Z23`)** routed in a **closed clockwise 2-row serpentine loop** around the PCB (baked into `__code` ROM `k_slot_to_zone[126]` in `firmware/rgb.c` as of `v2.5.3`, with closed-loop `Z23 <-> Z00` wrap):

| PCB Loop Segment | Zones | Physical Keys Illuminated |
| :--- | :--- | :--- |
| **Bottom Half (Right $\rightarrow$ Left)** | `Z00..Z09` | `Z00`: `KP5, KP2` $\rightarrow$ `Z01`: `KP1, KP0, Right` $\rightarrow$ `Z02`: `Up, Down` $\rightarrow$ `Z03`: `RCtrl, Left` $\rightarrow$ `Z04`: `Enter, RShift, Fn, Menu, ;, ', /` $\rightarrow$ `Z05`: `L, M, ,, ., RAlt` $\rightarrow$ `Z06`: `Space, H, B, N` $\rightarrow$ `Z07`: `C, V` $\rightarrow$ `Z08`: `Z, X, A, S, LAlt` $\rightarrow$ `Z09`: `LShift, LCtrl, LWin` |
| **Left Edge (Bottom $\rightarrow$ Top U-Turn)** | `Z10..Z12` | `Z10`: `CapsLock` $\rightarrow$ `Z11`: `Tab, Q` $\rightarrow$ `Z12`: ``Esc, `, 1`` |
| **Top Half (Left $\rightarrow$ Right)** | `Z13..Z21` | `Z13`: `F1..F3, 2, 3, W, E, D` $\rightarrow$ `Z14`: `F4, 4..6, R, T, F, G` $\rightarrow$ `Z15`: `F5, F6, 7, 8, Y, U, J` $\rightarrow$ `Z16`: `F7, F8, 9, 0, I, O, K` $\rightarrow$ `Z17`: `F9, F10, -, =, P, [, ]` $\rightarrow$ `Z18`: `F11, F12, Bksp, \` $\rightarrow$ `Z19`: `PrtSc..PgDn` (9-key nav block) $\rightarrow$ `Z20`: `NumLk, KP/, KP7, KP8, KP4` $\rightarrow$ `Z21`: `KP*, KP-, KP9` |
| **Right Edge (Top $\rightarrow$ Bottom Loop Close)** | `Z22..Z23` | `Z22`: `KP6, KP+` $\rightarrow$ `Z23`: `KP3, KP., KPEnt` *(wraps seamlessly back to `Z00`)* |

**Cycle-Accurate `ucsim_51` Timing Profile (`v2.5.3` @ `24 MHz 1T`, `24,000` cycles/`1 ms`, `480,000` cycles/`20 ms`):**

| Firmware Execution Path | When Executed | 8051 MCs (`uCsim`) | `24 MHz` `1T` Cycles | Time (`µs`) | `20 ms` CPU Share |
| :--- | :--- | ---: | ---: | ---: | ---: |
| `scan_matrix_1ms()` (21 cols + 0-tick debounce) | Every `1.000 ms` (`1,000.0 Hz`) | `1,612` | `~2,418` | `151.1 µs` | `15.11%` |
| `rgb_notify_keypress(slot)` | Rising key-down edge only | `221` | `~332` | `13.8 µs` | `0.02%` (@ 15 keys/s) |
| `rgb_prepare_20ms()` — **Heatmap Idle / Cooled** | `ms 19` (`s_heat[0..23] == 0`) | `540` | `~810` | `33.8 µs` | **`0.17%`** *(skips WS2812B flush!)* |
| `rgb_prepare_20ms()` — **Heatmap Typing (`1–3` zones, `Br 4`)** | `ms 19` | `3,374` | `~5,061` | `210.9 µs` | `1.05%` *(math)* |
| `rgb_prepare_20ms()` — **Heatmap Heavy `12-Key` (`Br 4` / `Br 3`)** | `ms 19` | `4,866` / `6,858` | `~7,299` / `~10,287` | `304.1` / `428.6 µs` | `1.52%` / `2.14%` *(math)* |
| `rgb_prepare_20ms()` — **Rainbow Wave (`Br 4` / `Br 3`)** | `ms 19` | `3,589` / `5,581` | `~5,384` / `~8,372` | `224.3` / `348.8 µs` | `1.12%` / `1.74%` *(math)* |
| `rgb_prepare_20ms()` — **Reactive Ripple (4 waves, `Br 4`)** | `ms 19` | `2,377` | `~3,566` | `148.6 µs` | `0.74%` *(math)* |
| `ws2812_send_24()` — **24-LED `P5.2` Bit-Bang** | `ms 20` *(only when `s_need_flush == 1`)* | `13,097` | `~19,646` | `818.6 µs` | `4.09%` *(0% when Heatmap idle)* |

### 2.6 USB SIE Hardware Endpoints & Composite HID Multiplexing

| Endpoint | XRAM Buffer(s) | Max Packet | Interface & Purpose |
| :--- | :--- | :--- | :--- |
| **EP0 OUT / IN** | `0x1100` / `0x1108` | `8 B` | Control transfers, `SET_REPORT` / `GET_REPORT` for Feature Reports `0x05` (`6 B` ISP) and `0x08` (`33 B` Vendor Control/Telemetry) |
| **EP1 IN** | `0x1120` | `16 B` | **Interface 0 (`bInterval = 1 ms`):** Boot-protocol `8 B` 6KRO Keyboard |
| **EP2 IN** | `0x1180` | `64 B` | **Interface 1 (`bInterval = 1 ms`):** Composite HID multiplexing:<br>• `0x01`: System Control<br>• `0x02`: Consumer Media Keys (`3 B`)<br>• `0x03`: Relative USB Mouse (`5 B`: `[0x03, btns, dx, dy, wheel]`)<br>• `0x05`: Feature Report — Sino Wealth ISP Trigger (`[0x05, 0x75, 0, 0, 0, 0]`)<br>• `0x06`: `22 B` NKRO Keyboard (`[0x06, mods, 20-byte 160-bit usage bitmap]`)<br>• `0x08`: Feature Report — `33 B` Stock + GPLv3 Extended Control (`0xA0..0xD5`) |

### 2.7 Vendor Feature Report `0x08` (`33 B`) Opcode Summary

| Opcode | Name | Purpose |
| :--- | :--- | :--- |
| `GET_REPORT(0x08)` *(default)* | Device Info Telemetry | Signature `8D F8`, `zones=24`, `ver = [4].[5].[27]` (`2.5.3`), RGB state, status/lock flags `[13]`, `"GPLv3"` `[14..18]`, `save_gen [19]`, `dirty [20]`, `edit_zone [21]`, `lock_slot [22]`, `pwd_len [23]`, `macro_count [24]`, `lock_use_fn [25]`, `typer_delay_ms [26]` |
| `0x08` / `0x09` / `0x0D` | Stock OEM / HYTE Compat | 3-packet 24-zone RGB stream (`0x08 0xF8`), SW/HW mode switch (`0x09 0xF9`), stock register write (`0x0D`) |
| `0xA0` | `CMD08_GPL_SET_RGB` | Set RGB `mode (0..7)`, `brightness (0..4)`, `speed (0..4)`, `r, g, b`, `color_idx`, `save_flag` |
| `0xA1` | `CMD08_GPL_SET_ZONE` | Paint custom zone (`flush=0/1`) **or** non-destructive spotlight overlay (`flush=2` spotlight `0..23`/`0xFF`, `flush=3` exit spotlight) |
| `0xA2` | `CMD08_GPL_READ_ZONES` | Query 9 RGB zones starting at `start_zone` (`arg2=0` live displayed RGB, `arg2=1` saved `g_custom_*` palette) |
| `0xA3` | `CMD08_GPL_SET_LOCKS` | Set `Win-Lock`, `WASD-Swap`, `RGB Mute`, `edit_zone`, `save_flag` |
| `0xA4` / `0xA5` | `READ_ZMAP` / `WRITE_ZMAP` | Read or write 28-byte chunks of `g_slot_to_zone[126]` (`0xA5` `save_flag=1` persists `"ZM"` in Sector `0x36 @ 0x6CA0`) |
| `0xB0` / `0xB1` / `0xB2` | Keymap Read / Write / Flash | Read 7×4 B dual-layer slots (`0xB0`), write Base/Fn/Both layers (`0xB1`), or Save (`1`)/Reset (`2..3`)/Reload (`4`) NVM (`0xB2`) |
| `0xC0` / `0xC1` / `0xC2` | Keep-Awake Set / Get / Trigger | Configure Mouse (`1..1000 px`) + NumLock keep-awake (`0xC0`), read live countdowns (`0xC1`), or trigger Demo / Type-Config / Type-Guide (`0xC2`) |
| `0xD0` / `0xD1` | Security Control / Status | Lock Now (`1`), Set Password (`2`, write-only!), Clear Password (`3`), Set Lock Key (`4`), or read lock metadata (`0xD1`, never returns password bytes) |
| `0xD2` / `0xD3` / `0xD4` | Text Macro Read / Write / Play | Chunked read (`0xD2`) / write (`0xD3`, 16-bit bounds checked) / trigger (`0xD4`) for 10 × 96-char `Fn + Key` text macros |
| `0xD5` | `CMD08_GPL_SET_TYPER` | Set macro & text-streamer inter-key phase delay `1..20 ms` (`save_flag` persists in EEPROM journal byte `29` bits `2..7`) |

---

## 3. Hard-Won Lessons Learned (Do Not Repeat These Mistakes!)

### Lesson 1: SDCC `--model-small` Non-Reentrant ISR Memory Corruption (`F-02`)
- **What Happened:** Unlike ARM/x86 compilers, SDCC `--model-small` allocates local variables and 2nd+ function parameters (`_func_PARM_2`) at **static fixed addresses in internal RAM (`DSEG`/`OSEG`)** unless a function is marked `__reentrant` (which severely bloats 8051 code). Early on, `usb_isr()` called helper functions (`nvm_mark_dirty()`, `macro_count_used()`, etc.) also called by `main()`. If a USB SETUP packet arrived while `main()` was inside that helper (or sharing an overlay leaf), the ISR silently clobbered `main()`'s parameters/locals!
- **The Solution:**
  1. `usb_isr()` and its private `static` helpers (`handle_vendor08_rx_isr()`, `build_vendor08_tx()`, `security_set_password_from_host()`) have **zero shared callees** with `main()` and `timer2_isr()`.
  2. Large ISR helpers declare their scratch variables as `static __xdata uint8_t ...`, consuming **`0` bytes of `DSEG`** and **`0` bytes of hardware stack**.
  3. Cross-context communication uses 1-byte `volatile` request flags (`g_usb_flash_op`, `g_usb_ka_cfg_updated`, `g_usb_locks_req`, `g_usb_macro_changed`, `g_usb_rgb_dirty`, `g_usb_rgb_flush_now`) or `EA = 0` critical sections for 16-bit values.
  4. `verify_disjoint_isr_callgraph()` in `tools/sim_verify.py` parses all generated `build/*.asm` files on every `make check` and asserts `_main` $\cap$ `_usb_isr` $\cap$ `_timer2_isr` == $\emptyset$.

### Lesson 2: SDCC `static inline` Header Bloat (`~864 B` Wasted ROM!)
- **What Happened:** Defining `static inline void wdt_kick(void)` or small helpers in a `.h` file included by 8 `.c` files caused SDCC to emit a **standalone unreferenced machine-code function body (and any `DSEG` locals) into all 8 `.rel` object files**—SDCC's linker (`sdld`) does **not** dead-strip per-function sections inside `.rel` modules!
- **The Solution:** Never put `static inline` functions in `.h` files for SDCC `mcs51`. Use `#define` macros (e.g., `#define wdt_kick() do { RSTSTAT = 0x00u; } while (0)`) or normal single-definition functions in `.c` files.

### Lesson 3: 4-Argument Functions Cost ~14 Bytes *Per Call Site* on SDCC `mcs51`
- **What Happened:** SDCC passes only the 1st argument in registers (`DPL` / `DPTR` / `R0..R3`). Arguments 2, 3, and 4 are written to `_func_PARM_2`, `_func_PARM_3`, `_func_PARM_4` before every `LCALL`. Having 26 calls to `rgb_flash_banner(r, g, b, blinks)` and 9 calls to `rgb_preview_zone(z, r, g, b)` burned ~480 B of ROM just marshaling constant literals!
- **The Solution:** Pack small enums/counts into a single `uint8_t` register argument (`rgb_banner(RGB_BAN(RGB_BAN_GREEN, 2u))` $\rightarrow$ `MOV DPL, #0x20; LCALL _rgb_banner`, 5 bytes total!) or pass RGB triples via `__data` scratch globals `g_rgb_r`, `g_rgb_g`, `g_rgb_b`.

### Lesson 4: Generic 3-Byte Pointers (`__gptrget`/`__gptrput`) & Pointer Qualifier Placement
- **What Happened:**
  1. Writing `const uint8_t *p` (without `__code`, `__xdata`, or `__idata`) creates a **3-byte generic pointer** that calls library subroutines `__gptrget`/`__gptrput` on every byte load/store—slowing loops down 5× and bloating ROM.
  2. Writing `static __xdata uint8_t *p;` puts the *pointee* in `XRAM`, **but puts the 2-byte pointer variable `p` itself in precious `DSEG` internal RAM!**
- **The Solution:**
  1. Always qualify pointee memory spaces explicitly (`const __code uint8_t *`, `__xdata uint8_t *`). `sim_verify.py` asserts **zero** `__gptr*` symbols exist in `build/firmware.map`.
  2. Qualify both pointee and pointer (`static __xdata uint8_t * __xdata p;`) whenever a static pointer doesn't need 1-cycle `DSEG` access.

### Lesson 5: Compiler & Simulator Drift Between Rolling Distros and GitHub Actions (`ubuntu-latest`)
- **What Happened:** Developing locally on Arch Linux (`SDCC 4.6.0`, `uCsim 0.9.9`) produced a `24,942 B` binary (`97 B` below `25,088 B`). When pushed to GitHub Actions `ubuntu-latest` (Ubuntu 24.04 Noble, which packages **`SDCC 4.2.0`** and an older `uCsim`), two things broke in CI:
  1. `SDCC 4.2.0` emitted ~550 more bytes for the exact same C source, failing link with `?ASlink-Error-Insufficient ROM/EPROM/FLASH memory`.
  2. Ubuntu 24.04's `uCsim` prints modified memory cells on `set memory iram ...` and interleaves echoed stdin commands with dump output without leading newlines, breaking `^0x...`-anchored regexes.
- **The Solution:**
  1. Compacted ROM to `24,323 B` on `SDCC 4.6.0` (`24,869 B` on `SDCC 4.2.0`), leaving headroom on both compilers.
  2. Made `tools/sim_verify.py` regexes unanchored with `\s{8,}([0-9a-fA-F]{2})\s+\S` (matching both printable ASCII bytes like `0x42 'B'` and `.`) and tolerant of `set memory` echo.
  3. **Always run the Ubuntu 24.04 container pre-release check** (command in Section 4) before tagging any release!

### Lesson 6: Integer Wraparound, Untypeable Passwords, Banner-Blink Readback & Locked ISP Bypass (`v2.4.1` Audit)
- **Locked USB ISP Firewall (`F-01`):** `[0x05, 0x75]` runtime USB jump to bootloader **must** be rejected when `g_kbd_locked != 0`; otherwise anyone at the host PC can wipe the lock over USB without touching the physical keyboard. Physical cold-boot `Esc`-held recovery remains enabled because physical possession of the keyboard is required.
- **16-Bit Bounds on Chunked USB Writes (`F-04`):** In `CMD08_GPL_WRITE_MACRO`, checking `(uint8_t)(off + cnt) <= tot` wrapped around on `off = 250, cnt = 20` (`270 & 0xFF = 14 <= 96`), corrupting adjacent XRAM! Always cast to `(uint16_t)off + (uint16_t)cnt <= (uint16_t)tot`.
- **Password Keycode Hygiene & Numpad Canonicalization (`F-07`):** Host software can send raw HID keycodes like `0x28` (`Enter`), `0x29` (`Esc`), or `0x2A` (`Backspace`) in `SEC_OP_SET_PASSWORD`—which can never be typed during unlock because `Enter` submits, `Esc` clears, and `Backspace` deletes! Filter them out on both host set and Flash load, and canonicalize Numpad digits `0x59..0x62` (`KP_1..0`) $\rightarrow$ `0x1E..0x27` (`1..0`) so numeric PINs work seamlessly on both top-row and Numpad.
- **Banner-Blink Pollution of Custom RGB Readback (`F-08`):** `Save` (Green ×2) and `Reload` (Cyan ×2) temporarily overwrite live `g_zone_r/g/b[24]` for `400 ms`. Host UIs reading `0xA2` right after `Reload` saw Cyan `#00DCFF` instead of the user's saved custom palette! `CMD08_GPL_READ_ZONES` (`0xA2`) now takes `arg2 = 1` (`custom_only`) to return `g_custom_r/g/b[24]` directly.

### Lesson 7: Linux `usbhid` Endpointless `0603:1020` Quirk, Win64 `ctypes`, & Localhost Bridge CSRF
- **Linux ISP Bootloader (`bNumEndpoints = 0`):** Sino Wealth's `0603:1020` bootloader uses only EP0 (`bNumEndpoints = 0`). Windows and macOS expose it to Chrome/Edge **WebHID** natively (enabling zero-install browser flashing!), whereas Linux's `usbhid` kernel module ignores 0-endpoint HID interfaces (no `/dev/hidraw*`). On Linux, use `sinowisp` (`libusb`) via `make flash` or `python3 gui/chimera_km7_ui.py --web`.
- **Localhost Bridge CSRF Protection (`F-10`):** Any `127.0.0.1` HTTP server that triggers firmware flashing **must** require a custom non-CORS-safelisted header (`X-Chimera-Bridge: 1`), validate `Origin` is localhost, and cap `Content-Length <= 65536` so arbitrary websites visited in the user's browser cannot silently trigger a cross-origin POST reflash.
- **64-Bit Windows `ctypes` (`F-09`):** Python `ctypes` defaults `.restype` to 32-bit `c_int`, truncating 64-bit Windows `HANDLE`s above `0x7FFFFFFF`! Always declare explicit `wintypes.HANDLE` / `wintypes.BOOL` `.argtypes` and `.restype` on every `kernel32`, `hid`, and `setupapi` function.

---

## 4. Standard Verification & Release Checklist for Future Changes

Run these exact steps whenever modifying firmware or host tools:

### Step 1: Local Build, Static Disjoint-ISR Audit & `uCsim` Gate
```bash
make clean && make -j"$(nproc)" all STOCK_BL=- && make check STOCK_BL=-
make clean && make -j"$(nproc)" all && make check
```
Verify in the output:
- **0 compiler warnings** from both `sdcc` and `gcc -Wall -Wextra -Werror`.
- `Verified ZERO generic-pointer helpers (__gptrget/__gptrput completely eliminated!)`
- `Verified 100% DISJOINT call graphs: _main(...), _usb_isr(...), _timer2_isr(0 callees)!`
- `Compiled code footprint` is **`<= 24,450 bytes`** on SDCC 4.6 (`< 0x6200` / `25,088 bytes` on SDCC 4.2), and `Stack starts at ...` has **`>= 110 bytes`** available.
- All 7 `uCsim` tests (`Test 1`..`Test 7`) and `webcam_map_leds.py --self-test` print `PASS`.

### Step 2: Reproducible `ubuntu:24.04` (`SDCC 4.2.0`) CI Container Check
Before pushing a `v*` release tag, always verify inside Ubuntu 24.04 so GitHub Actions `ubuntu-latest` is guaranteed green:
```bash
podman run --rm -e DEBIAN_FRONTEND=noninteractive -v "$(pwd)":/src:ro docker.io/library/ubuntu:24.04 bash -lc '
  set -e
  apt-get update -qq && apt-get install -y -qq --no-install-recommends sdcc sdcc-ucsim gcc libc6-dev make python3 >/dev/null
  cp -a /src /tmp/gpl && cd /tmp/gpl && rm -rf build
  make -j"$(nproc)" all STOCK_BL=- && make check STOCK_BL=-
' </dev/null
```

### Step 3: Validate Embedded WebHID HTML & Host Python Syntax
```bash
python3 -m py_compile gui/chimera_km7_ui.py tools/*.py
python3 - <<'PY'
import base64, hashlib, pathlib, re, subprocess, tempfile
fw = pathlib.Path("build/chimera_km7_gpl_isp.bin").read_bytes()
assert len(fw) == 28672
for p in ("readme.html", "releases/chimera_km7_webhid_studio.html"):
    html = pathlib.Path(p).read_text(encoding="utf-8")
    scripts = re.findall(r"<script[^>]*>(.*?)</script>", html, re.S)
    with tempfile.NamedTemporaryFile("w", suffix=".js", delete=False) as tf:
        tf.write("\n;\n".join(scripts)); js = tf.name
    subprocess.run(["node", "--check", js], check=True)
    pathlib.Path(js).unlink()
    b64 = "".join(re.findall(r'"([A-Za-z0-9+/=]+)"', html.split("const EMBEDDED_FW_B64 = [")[1].split("].join")[0]))
    assert base64.b64decode(b64) == fw
print("[ok] HTML JS syntax and embedded 28 KiB firmware verified!")
PY
```

### Step 4: Flash to Live Hardware & Reset Cleanly After Testing
```bash
make flash
./build/chimera-km7-ctl info
# ... run targeted hardware tests (do NOT leave locked; use EVIOCGRAB for macro playback tests) ...
./build/chimera-km7-ctl reset --save
./build/chimera-km7-ctl info   # Confirm UNLOCKED | Password=NONE | 0/10 macros | EEPROM: SAVED
```

### Step 5: Tag & Verify GitHub Release
1. Bump `CHIMERA_FW_VER_*` in `firmware/protocol.h`, `bcdDevice` in `firmware/usb.c`, and version strings in `firmware/typer.c`, `cli/chimera-km7-ctl.c`, `gui/chimera_km7_ui.py`, `readme.html`, `README.md`, and `.github/workflows/release.yml` (`tools/embed_firmware_html.py` automatically syncs `EMBEDDED_FW_VER` from `firmware/protocol.h`).
2. Re-run `make all && make check` so `readme.html` and `releases/chimera_km7_webhid_studio.html` embed the fresh binary and SHA-256.
3. Commit to `main`, create an annotated tag `git tag -a vX.Y.Z -m "..."`, and push `origin main` + `origin vX.Y.Z`.
4. Confirm all three GitHub Actions workflows (`ci.yml`, `pages.yml`, and `release.yml`) finish with `conclusion=success` and verify `SHA256SUMS.txt` on the published GitHub Release.

---

## 5. `v2.5.x` (`v2.5.0..v2.5.3`) Architecture Notes & Future Headroom

- **Lessons Added in `v2.5.0..v2.5.3`:**
  1. **Non-Linear PCB Column Routing & Clockwise 2-Row Serpentine RGB Chain:** Electrical columns `0..20` do **not** run left-to-right across the keyboard chassis, and the 24 WS2812B zones (`Z00..Z23`) run in a clockwise 2-row serpentine loop (`Caps Lock` Slot `114` is Col 19 `P6.1` at left-edge `Z10`, while `Right Shift` Slot `3` is Col 0 `P1.4` at `Z04`). Reactive per-key lighting maps `slot -> zone` through `g_slot_to_zone[126]` (initialized from ROM `k_slot_to_zone[126]` and optionally overridden by `"ZM"` in Sector `0x36`), wraps mod-24 across `Z23 <-> Z00`, and suppresses `rgb_notify_keypress()` while locked or recording passwords to prevent visual side-channel leaks.
  2. **Avoid `%` with `1u` on SDCC `mcs51`:** Writing `(u8 + 1u) % N` promotes `u8` to 16-bit `unsigned int` (because `1u` is 16-bit), pulling SDCC's `__moduint` division library (`~240 B`) into ROM! Simple wrap comparisons (`if (++x >= N) x = 0;`) link **zero** `__div*` / `__mod*` helpers.
  3. **`tools/make_image.py` Keymap Regex Invariant:** `parse_keymap_from_c()` parses `k_default_keymap` using literal `0x([0-9A-Fa-f]{2})u?` 4-tuples (`128` entries). Always write hex literals (e.g. `{ 0xFEu, 0x00u, 0x3Au, 0x01u }`), never symbolic `#define` names, inside `k_default_keymap` in `firmware/keymap.c`.
  4. **`SH68F903A` USB SIE `USBIF1_OVER` & `EP0CON` Hardware Rules (`v2.5.2`):**
     - `USBIE1` (`0x5F`) enables `USBIF1_OVER` (`0x40`). `usb_isr()` **must** unconditionally clear `USBIF1_OVER | USBIF1_OW` on every entry (`OEM 0x2EDB: ANL USBIF1, #0x9F`); clearing `OVER` only inside `if (if1 & USBIF1_SETUP)` causes a permanent `usb_isr()` interrupt livelock if an `EP0` packet overlaps the `720 µs` `EA = 0` WS2812B bit-bang window without `SETUP`.
     - `SH68F903A` requires `EPCON_OEPRDY == 1` (`0x01`) in `EP0_IDLE` to receive `SETUP` packets, and does **not** auto-clear `EPCON_IEPSTL | EPCON_OEPSTL` on `SETUP` — always clear STALL bits on `USBIF1_SETUP` and re-arm `ep0_arm_rx()` (`USBIF1 &= ~USBIF1_OVER; EP0CON |= EPCON_OEPRDY`) upon `EP0_STATUS_IN` / `EP0_STATUS_OUT` completion (`OEM 0x3C87` / `0x2F5A`).
  5. **Non-Destructive Hardware Spotlight (`CMD08_GPL_SET_ZONE = 0xA1`, `flush_flag = 2 / 3`) & Factory Serpentine PCB Map (`v2.5.3`):** Calibration & webcam sweeps must use `SET_ZONE_FLUSH_SPOTLIGHT` (`2`) and `SET_ZONE_FLUSH_SPOT_EXIT` (`3`) so `g_spot_frames` overlays the live WS2812B frame without mutating `g_rgb_cfg.mode`, `g_custom_r/g/b[24]`, or `g_nvm_dirty`. The ROM default `k_slot_to_zone[126]` in `firmware/rgb.c` now encodes the real webcam-calibrated clockwise 2-row serpentine PCB WS2812B chain (`Z00..Z09` bottom right-to-left $\rightarrow$ `Z10..Z12` left edge `CapsLk/Tab/Esc` $\rightarrow$ `Z13..Z21` top left-to-right $\rightarrow$ `Z22..Z23` right Numpad, with closed-loop `Z23 <-> Z00` wrap).
- **Current Resource Headroom (`v2.5.3`):**
  - **Code Flash (`0x0000..0x61FF`):** `24,406 / 25,088 B` (`0x5F55 < 0x6200` on `SDCC 4.6.0`, verified `< 0x6200` on Ubuntu 24.04 `SDCC 4.2.0` CI; `0` `__gptr*`, `0` `__div*`/`__mod*`). If adding major features in `v2.6+`, either install upstream SDCC `4.4+` in `.github/workflows/*.yml` (`+550 B` headroom) or dictionary-compress `k_quick_guide[]` (`+250 B`).
  - **Internal Stack (`IRAM`):** `113 B` dedicated hardware stack.
  - **External RAM (`XRAM`):** `1,074 B` free (`3,022 / 4,096 B` used, including live-editable `g_slot_to_zone[126]`).
