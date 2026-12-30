# Chimera KM7 Open-Source GPLv3 Firmware (`v2.3`), Full WebHID Studio & Flasher, CLI & Python UI

Clean-room **GNU GPLv3+** 8051 keyboard firmware (built with **SDCC**), interactive single-file **WebHID & visual configurator** ([readme.html](readme.html)), Linux HID CLI (`chimera-km7-ctl`), and zero-dependency **Windows / Linux Python GUI & CLI** (`gui/chimera_km7_ui.py`) for the **iBUYPOWER Chimera KM7** RGB keyboard (`USB VID:PID 3402:0301`, **Sino Wealth `SH68F903A` / `BYK903`** 1T 8051 MCU).

Repository: <https://github.com/siujacky/chimera_km7_gpl_firmware>

## Key Features (`v2.3`)

- **Explicit `Fn + S` EEPROM Save (Zero Unwanted Writes):** Experiment freely in RAM—settings only write to the wear-leveled 32-slot `SH68F903A` EEPROM journal (`0x6600..0x6DFF`) when you press **`Fn + S`** (flashes **Green ×2**) or explicitly invoke `save` / `--save` / **Save to EEPROM**. Press **`Fn + R`** anytime to reload your saved EEPROM profile (flashes **Cyan ×2**).
- **Hardware Text-Typer Shortcuts ("Type Out Text"):**
  - **`Fn + P` or `Fn + PrintScreen`**: Types out your complete live configuration & EEPROM save status directly as plain text into any open editor or terminal (`Esc` cancels).
  - **`Fn + H` or `Fn + G`**: Types out the complete Quick Guide cheat-sheet as plain text (`Esc` cancels).
- **100% Onboard Keyboard Configurable:** Every setting—RGB mode, brightness, speed, mute, per-zone custom colors, Mouse Keep-Awake, Boot Demo, `1..1000 px` Mouse Range, intervals, Mouse/NumLock LED zones & colors, Win-Lock, WASD-Swap, Save, Reload, and Reset—can be configured directly on the keyboard with zero host software.
- **Hardware USB HID Mouse (`Report ID 0x03`, `1..1000 px` Smooth Glide):**
  - **Startup Square Mouse Demo (`Fn + B` toggle, `Fn + D` run now):** Draws a closed-loop square (`max(40, range)` up to `1000×1000 px`) returning to the exact starting pixel while cycling the Mouse RGB zone (`Z23`) through 4 colors.
  - **Periodic Mouse Jiggler (`Fn + M`, `Fn + Up/Down` range `2..500 px`):** Smoothly glides `+range` then `-range` px while shifting the Mouse RGB zone color.
- **Auto Num Lock Keep-Awake (`Fn + N`, `Fn + T` test):** Double-taps `KC_NUM_LOCK` (`0x53`) so Num Lock always returns to its original state while flashing both the physical Num Lock LED (`P0.2`) and RGB zone (`Z0`) 3 times.
- **Full WebHID Studio & Browser Firmware Flasher ([readme.html](readme.html)):**
  - **100% Live Functions & Settings over WebHID:** Live telemetry polling (timers, EEPROM state, 24 RGB zones), RGB modes/colors/gradients, Mouse Keep-Awake (`1..1000 px`), Auto NumLock 3× flash, Win-Lock / WASD-Swap / RGB Mute toggles, Save/Reload/Reset EEPROM, Type Config/Guide triggers, and **full 126-slot Live Matrix Keymap Inspector & Remapper**.
  - **Browser Firmware Backup & Flashing:** Pure browser **WebHID ISP (`0603:1020`)** flashing & backup on Windows/macOS (works directly from GitHub Pages HTTPS using pre-built [`releases/chimera_km7_gpl_isp.bin`](releases/chimera_km7_gpl_isp.bin) or any `.bin`/`.hex`), plus automatic 1-click local `sinowisp` bridge on Linux via `make web` (`python3 gui/chimera_km7_ui.py --web`).

## Complete Onboard `Fn` Shortcut Map

| Category | Shortcut | Function |
| :--- | :--- | :--- |
| **EEPROM Save / Reload** | `Fn + S` | **Save ALL current settings, 24 custom zones & keymap to EEPROM** (Green ×2) |
| | `Fn + R` | **Reload last saved profile from EEPROM** (Cyan ×2) |
| **Type-Out Reports** | `Fn + P` / `Fn + PrtSc` | **Type out full Live Configuration** into focused window (`Esc` cancels) |
| | `Fn + H` / `Fn + G` | **Type out full Quick Guide** into focused window (`Esc` cancels) |
| **Mouse Keep-Awake** | `Fn + M` | Toggle Auto Mouse Move ON / OFF |
| | `Fn + B` | Toggle Startup Mouse Demo on Boot ON (Green) / OFF (Red) |
| | `Fn + D` | Run Visible Square Mouse Demo immediately |
| | `Fn + Up` / `Fn + Down` | Mouse Move Range Up / Down (`2, 10, 25, 60, 120, 250, 500 px`) + live preview |
| | `Fn + [` / `Fn + ]` | Mouse Interval Down / Up (`5, 10, 30, 60, 120, 300 s`) |
| | `Fn + ,` / `Fn + .` | Mouse Indicator LED Zone Prev / Next (`Z00..Z23`) |
| | `Fn + /` | Cycle Mouse Indicator LED Color |
| **NumLock Keep-Awake** | `Fn + N` | Toggle Auto Num Lock Double-Tap + 3× LED Flash ON / OFF |
| | `Fn + T` | Test single Auto Num Lock Double-Tap + 3× LED Flash |
| | `Fn + ;` / `Fn + '` | Num Lock Interval Down / Up (`5, 10, 30, 60, 120, 300 s`) |
| | `Fn + K` / `Fn + L` | Num Lock Flash LED Zone Prev / Next (`Z00..Z23`) |
| | `Fn + O` | Cycle Num Lock Flash LED Color |
| **24-Zone RGB Lighting** | `Fn + Scroll Lock` | Cycle RGB Mode (`Wave -> Static -> Breathe -> Spectrum -> Custom`) |
| | `Fn + 1..5` / `Fn + 0` | Direct Mode: `1=Wave, 2=Static, 3=Breathe, 4=Spectrum, 5=Custom, 0=Off` |
| | `Fn + Insert` | Cycle Static / Breathe preset color |
| | `Fn + PgUp` / `Fn + PgDn` | RGB Brightness Up / Down (`0..4`) |
| | `Fn + Left` / `Fn + Right` | RGB Speed Down / Up (`0..4`) |
| | `Fn + Pause` | Toggle RGB Mute |
| | `Fn + Z` / `Fn + X` / `Fn + C` | Custom Per-Zone Editor: Prev Zone / Next Zone / Cycle Zone Color |
| **System & ISP** | `Fn + Left Win` | Toggle Win-Lock |
| | `Fn + W` | Toggle WASD $\leftrightarrow$ Arrow Swap |
| | `Fn + Esc` | Load Factory Defaults into RAM (Amber ×2; press `Fn + S` to overwrite EEPROM) |
| | `Fn + Backspace + Esc` | Enter USB HID ISP Bootloader (`0603:1020`; or hold `Esc` while plugging USB) |

## Build, Verify, Web UI & Flash

```bash
make all            # Build standalone 28 KiB 8051 firmware (SDCC) and chimera-km7-ctl (GCC)
make check          # Run static safety assertions + uCsim 8051 boot & Esc-recovery simulation
make flash          # Flash verified GPLv3 firmware via sinowisp
make web            # Serve & open readme.html at http://127.0.0.1:8765/readme.html for WebHID
make restore-stock  # Restore local stock OEM firmware backup if present
```

## Linux C CLI (`build/chimera-km7-ctl`)

```bash
./build/chimera-km7-ctl info
./build/chimera-km7-ctl keepawake set --mouse on --mouse-step 200 --mouse-interval 30 --boot-demo on
./build/chimera-km7-ctl keepawake demo
./build/chimera-km7-ctl keepawake pulse-numlock
./build/chimera-km7-ctl save          # Same as Fn+S: persist live RAM settings to EEPROM
./build/chimera-km7-ctl reload        # Same as Fn+R: reload last saved settings from EEPROM
./build/chimera-km7-ctl type-config   # Same as Fn+P: keyboard types out live config text
./build/chimera-km7-ctl type-guide    # Same as Fn+H: keyboard types out Quick Guide text
```

## Cross-Platform Python GUI & CLI (`gui/chimera_km7_ui.py` — Windows & Linux)

```bash
python3 gui/chimera_km7_ui.py          # Launch GUI (Windows Tkinter or Linux Tkinter/GTK4)
python3 gui/chimera_km7_ui.py --web    # Launch local WebHID server for readme.html
python3 gui/chimera_km7_ui.py --cli info
python3 gui/chimera_km7_ui.py --cli set --mouse on --mouse-step 200 --save
python3 gui/chimera_km7_ui.py --cli reload
```
