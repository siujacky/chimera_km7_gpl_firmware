# Chimera KM7 Open-Source GPLv3 Firmware (`v2.5.3` — True-1000 Hz, Hardware-Calibrated Serpentine PCB LED↔Key Map in ROM, Webcam Mapper, Reactive RGB & Dual-Layer `Fn`), Full WebHID Studio & Flasher, CLI & Python UI

Clean-room **GNU GPLv3+** 8051 keyboard firmware (built with **SDCC**), interactive single-file **WebHID & visual configurator** ([readme.html](readme.html)), Linux HID CLI (`chimera-km7-ctl`), and zero-dependency **Windows / Linux Python GUI & CLI** (`gui/chimera_km7_ui.py`) for the **iBUYPOWER Chimera KM7** RGB keyboard (`USB VID:PID 3402:0301`, **Sino Wealth `SH68F903A` / `BYK903`** 1T 8051 MCU).

Repository: <https://github.com/siujacky/chimera_km7_gpl_firmware>  
Engineering Handover, `SH68F903A` Silicon Reference & Lessons Learned: **[`HANDOVER.md`](HANDOVER.md)** *(and [`AGENTS.md`](AGENTS.md) for coding AI agents)*

## Zero-Install Quick Start (Deploy & Configure via WebHID — Nothing to Install!)

You do **not** need to install SDCC, Python, drivers, or any flashing software to deploy and configure this firmware in **Google Chrome** or **Microsoft Edge** (`89+`):

1. **Get the Single-File WebHID Studio (Choose Either):**
   - **Download 1 File from GitHub Releases (Works Offline via `file://`):** Download **[`chimera_km7_webhid_studio.html`](https://github.com/siujacky/chimera_km7_gpl_firmware/releases/latest/download/chimera_km7_webhid_studio.html)** from the **[Latest Release](https://github.com/siujacky/chimera_km7_gpl_firmware/releases/latest)** and double-click it in Chrome or Edge. The verified 28 KiB `v2.5.3` firmware binary (`SHA-256` checked via WebCrypto) is **embedded directly inside that single `.html` file**!
   - **Or Open Hosted GitHub Pages (HTTPS):** <https://siujacky.github.io/chimera_km7_gpl_firmware/> *(when GitHub Pages is enabled under Settings $\rightarrow$ Pages $\rightarrow$ GitHub Actions)*.
2. **1-Click Browser Firmware Flash (Windows & macOS — Pure WebHID):**
   - Scroll to **Card 7 (Firmware Flasher & Backup Studio)** and click **Enter ISP Mode (`0603:1020`)** *(works from both stock OEM firmware and unlocked GPLv3 firmware, or hold `Esc` while plugging in USB — which also recovers & wipes any forgotten lock password)*.
   - Click **1-Click Flash Built-In GPLv3 v2.5.3**, pick **`0603:1020`** in the browser chooser, and wait ~3 seconds as it flashes, verifies, and reboots into `v2.5.3`!
   - *(Linux note: install [`udev/62-sinowealth-isp.rules`](udev/62-sinowealth-isp.rules) for rootless WebHID configuration of `3402:0301`. Because Linux `usbhid` skips endpointless `bNumEndpoints=0` HID bootloaders like `0603:1020`, Linux browser flashing uses `python3 gui/chimera_km7_ui.py --web` + [`sinowisp`](https://github.com/karstx/sinowisp), or flash once from any Windows/macOS Chrome/Edge browser.)*
3. **Configure Every Setting Live & Save to EEPROM:**
   - Click **Connect Keyboard (WebHID)** (`3402:0301`) to control 24-zone RGB (including **Per-Key Reactive Ripple** & **Thermal Typing Heatmap**), **Card 3 & Card 6: Dual-Layer Base + Programmable `Fn` Keymap**, **Card 4: Keyboard Password Lock & Custom Lock Key**, **Card 5: 10-Slot `Fn + Key` Text Macro Studio & Adjustable `1..20 ms` Typing Speed**, `1..1000 px` Smooth Mouse Keep-Awake & Square Boot Demo, Auto NumLock 3× Flash, Win-Lock, and WASD-Swap—then press **`Fn + S`** (or click **Save EEPROM (`Fn+S`)**) to save permanently!

## Key Features (`v2.5.3`)

- **Webcam & Interactive Physical LED (`Z00..Z23`) $\leftrightarrow$ Key Mapper + Non-Destructive 1-LED Spotlight (`0xA1`/`0xA4`/`0xA5`):**
  - Open **[readme.html](readme.html)** and click **`LED <-> Key Physical Map (Z00..Z23)`**:
    - **Inspect & Calibrate Modes:** Every keycap shows its assigned LED zone (`Z00..Z23`); clicking or physically pressing any key lights **ONLY its assigned LED** via a **non-destructive hardware spotlight overlay** (`SET_ZONE_FLUSH_SPOTLIGHT`, preserving your active RGB mode, 24-zone custom palette, and EEPROM dirty state!).
    - **Zero-Install Browser & CLI Webcam Auto-Calibrator (`~9s`):** Click **`3. Webcam Auto-Calibrate (~9s)`** directly inside [readme.html](readme.html) (or run `python3 tools/webcam_map_leds.py --save` with `ffmpeg` and zero `pip` packages!) to automatically capture dark-subtracted frames across `Z00..Z23`, resolve multi-LED parallel zones through a 4-corner perspective homography, generate an annotated LED hot-spot PNG (`build/webcam_led_map.png`), and save your calibrated map to `Sector 0x36 @ 0x6CA0`!
- **Per-Key Reactive RGB Typing Effects (`Fn + 6` Ripple & `Fn + 7` Thermal Heatmap):**
  - Driven by the **hardware-calibrated 126-slot clockwise 2-row serpentine PCB lookup table (`k_slot_to_zone[126]` in `__code` ROM)** (`Z00..Z09` bottom right-to-left $\rightarrow$ `Z10..Z12` left U-turn at `CapsLk/Tab/Esc` $\rightarrow$ `Z13..Z21` top left-to-right $\rightarrow$ `Z22..Z23` right Numpad loop, with closed-loop `Z23 <-> Z00` wrap):
    - **Reactive Key Ripple (`RGB_MODE_RIPPLE = 6`, `Fn + 6`):** Up to 4 concurrent expanding color wavefronts radiate outward left & right from the exact key you strike.
    - **Thermal Typing Heatmap (`RGB_MODE_HEATMAP = 7`, `Fn + 7`):** Keys heat up dynamically (`Cold Dark Blue -> Cyan -> Green -> Yellow -> Red`) as you type and cool smoothly at `50 Hz`.
    - *Security Side-Channel Protection:* Keypress reactive telemetry is automatically suppressed while the keyboard is locked or recording passwords.
- **Secondary Programmable `Fn` Keymap Layer (`XRAM` + Flash Sector `0x35`, Zero Extra Sectors):**
  - Every physical switch (`0..125`, excluding hardware `Fn` Slot `105`) now stores **both** a Base binding and a **Programmable `Fn` Layer binding** (`kp[0]=fn_attr`, `kp[3]=fn_code`), supporting:
    - Any **8-bit Modifier Mask + HID Keycode** chord (e.g., `Fn + H/J/K/L` $\rightarrow$ Vim Arrows, `Fn + C` $\rightarrow$ `LCTRL+C`, `Fn + T` $\rightarrow$ `LCTRL+LSHIFT+ESC`),
    - **16 Consumer Multimedia Usages** (`MEDIA_PLAYER`, `MEDIA_VOL_DOWN/UP`, `MEDIA_MUTE`, `MEDIA_STOP`, `MEDIA_PREV/PLAY/NEXT`, `MEDIA_MAIL`, `MEDIA_HOME`, `MEDIA_MYPC`, `MEDIA_CALC`, `MEDIA_BRI_DOWN/UP`, `MEDIA_SEARCH`, `MEDIA_BACK` — pre-populating `F1..F12` in `k_default_keymap` so `Fn + F1..F12` are user-remappable!), and
    - **`NONE` (`0xFD`)** to explicitly disable any built-in secondary `Fn` shortcut without losing core admin safety chords (`Fn + S/R/Esc/Del/=/−/Tab/Win` & `Fn + Backspace + Esc`).
- **Adjustable Macro & Text-Streamer Inter-Key Speed (`1..20 ms`, `Fn + 8` / `Fn + 9`):**
  - Tune press/release phase timing live from **`1 ms` (`1,000 Hz` / `500 chars/s` Turbo Stream)** up to **`5..20 ms` (Remote-Desktop / RDP / VNC / KVM / Legacy BIOS compatibility mode)** via onboard **`Fn + 8` (Faster)** / **`Fn + 9` (Slower)**, WebHID Studio, Python GUI/CLI, or `chimera-km7-ctl macro speed <1..20>`, persisted in the wear-leveled EEPROM journal.

- **Compact `--model-small` Rewrite & True-1,000.0 Hz 0-Tick Eager Debounce:**
  - Full 21×6 matrix scan runs in **`~151.1 µs`** (`2,418` cycles @ 24 MHz 1T, **>16× faster** than `v2.3`) with **0-tick eager per-key debounce** (`< 1.0 ms` key-down-to-USB latency + `5 ms` per-switch chatter lockout) and zero 3-byte generic pointers (`__gptrget`/`__gptrput` eliminated).
- **Persistent Keyboard Lock + Custom Lock Key + 3 Flashing LEDs + `Esc` Wipe Recovery:**
  - Assign any key as your **Lock Key** (`Fn + -` onboard or via WebHID / Python UI / CLI, plus built-in **`Fn + Delete`**) and set a **`1..16` key Unlock Password** (`Fn + =` onboard or via WebHID / Python UI / CLI).
  - When locked, **all 3 physical LEDs (`Num`, `Caps`, `Scroll`) flash continuously**, all host typing/macros/config writes are blocked, and lock state persists across USB unplug.
  - Type your password + **`Enter`**: **All 24 RGB zones show Green** on unlock, or **Red** on a wrong password.
  - **Forgot Password Recovery:** Hold **`Esc` while plugging in USB** to enter the `0603:1020` ISP bootloader before lock loads, then re-flash firmware to wipe the password & unlock.
- **10-Slot `Fn + Key` Text Macros (Up to 96 Chars Each in Dedicated Flash EEPROM):**
  - Record directly on the keyboard (**`Fn + Tab` $\rightarrow$ press `<Key>` $\rightarrow$ type up to 96 chars $\rightarrow$ `Fn + Tab`**; 0 chars clears slot; **`Fn + S`** saves to Flash Sectors `0x31..0x32`) or edit all 10 slots in WebHID / Python UI / CLI!
  - Press **`Fn + <Assigned Key>`** anytime to stream text out with automatic Caps-Lock compensation (`Esc` cancels).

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

## Physical 24-LED Clockwise Serpentine PCB Map & Measured `24 MHz 1T` CPU Profile

Optical dark-frame webcam calibration ([`tools/webcam_map_leds.py`](tools/webcam_map_leds.py)) established that the Chimera KM7 routes its 24 WS2812B zones (`P5.2`) in a **closed clockwise 2-row serpentine loop** around the PCB (baked into `__code` ROM as the factory default in `v2.5.3`):

| PCB Loop Segment | LED Zones | Physical Keys Illuminated (Factory ROM Default) |
| :--- | :--- | :--- |
| **Bottom Row (Right $\rightarrow$ Left)** | `Z00` $\rightarrow$ `Z09` | `Z00`: `KP5, KP2` $\rightarrow$ `Z01`: `KP1, KP0, Right` $\rightarrow$ `Z02`: `Up, Down` $\rightarrow$ `Z03`: `RCtrl, Left` $\rightarrow$ `Z04`: `Enter, RShift, Fn, Menu, ;, ', /` $\rightarrow$ `Z05`: `L, M, ,, ., RAlt` $\rightarrow$ `Z06`: `Space, H, B, N` $\rightarrow$ `Z07`: `C, V` $\rightarrow$ `Z08`: `Z, X, A, S, LAlt` $\rightarrow$ `Z09`: `LShift, LCtrl, LWin` |
| **Left Edge (Bottom $\rightarrow$ Top U-Turn)** | `Z10` $\rightarrow$ `Z12` | `Z10`: `CapsLock` $\rightarrow$ `Z11`: `Tab, Q` $\rightarrow$ `Z12`: ``Esc, `, 1`` |
| **Top Row (Left $\rightarrow$ Right)** | `Z13` $\rightarrow$ `Z21` | `Z13`: `F1..F3, 2, 3, W, E, D` $\rightarrow$ `Z14`: `F4, 4..6, R, T, F, G` $\rightarrow$ `Z15`: `F5, F6, 7, 8, Y, U, J` $\rightarrow$ `Z16`: `F7, F8, 9, 0, I, O, K` $\rightarrow$ `Z17`: `F9, F10, -, =, P, [, ]` $\rightarrow$ `Z18`: `F11, F12, Bksp, \` $\rightarrow$ `Z19`: `PrtSc..PgDn` (9-key nav block) $\rightarrow$ `Z20`: `NumLk, KP/, KP7, KP8, KP4` $\rightarrow$ `Z21`: `KP*, KP-, KP9` |
| **Right Edge (Top $\rightarrow$ Bottom)** | `Z22` $\rightarrow$ `Z23` | `Z22`: `KP6, KP+` $\rightarrow$ `Z23`: `KP3, KP., KPEnt` *(wraps seamlessly back to `Z00`)* |

**Measured `ucsim_51` CPU Cycle Profile (`SH68F903A` @ `24 MHz 1T`, `24,000` cycles/`1 ms`, `480,000` cycles/`20 ms`):**
- **21×6 Matrix Scan + 0-Tick Eager Debounce (`1,000.0 Hz`):** `~2,418` cycles (**`151.1 µs`** per `1 ms` tick, leaving `~849 µs` free every millisecond).
- **Per-Keypress Reactive Hook (`rgb_notify_keypress`):** `~332` cycles (**`13.8 µs`**, rising key-down edge only — `0` cycles while idle or held).
- **Thermal Heatmap (`Fn + 7`) Idle / Cooled:** `~810` cycles (**`33.8 µs`** once every `20 ms` = **`0.17%` CPU**, automatically skipping the `818.6 µs` WS2812B refresh once cooled to `#000414`!).
- **Thermal Heatmap (`Fn + 7`) Active Typing (`ms 19` math + `ms 20` WS2812B flush):** `~5,061..7,299` math cycles (`210.9..304.1 µs` at `Br 4/4`) + `~19,646` WS2812B cycles (`818.6 µs` on the next `1 ms` tick) = **`~5.2%` CPU** (split across two `1 ms` frames so `1,000.0 Hz` scanning never drops a tick).

## Complete Onboard `Fn` Shortcut Map

| Category | Shortcut | Function |
| :--- | :--- | :--- |
| **EEPROM Save / Reload** | `Fn + S` | **Save ALL current settings, password, 10 macros, 24 custom zones & keymap to EEPROM** (Green ×2) |
| | `Fn + R` | **Reload last saved profile from EEPROM** (Cyan ×2) |
| **Keyboard Password Lock** | `Fn + Delete` / *Lock Key* | **Lock Keyboard** (persists across unplug; 3 LEDs flash; type Password + `Enter` $\rightarrow$ Green=Unlock, Red=Wrong) |
| | `Fn + =` | **Record Unlock Password onboard** (type `1..16` keys + `Enter`; Green ×2) |
| | `Fn + -` | **Assign Custom Lock Key onboard** (press single key or `Fn+Key`; `Esc` clears) |
| **10-Slot Text Macros** | `Fn + Tab` | **Record / Clear Text Macro onboard** (`Fn+Tab` $\rightarrow$ `<Key>` $\rightarrow$ type up to 96 chars $\rightarrow$ `Fn+Tab`) |
| | `Fn + <Assigned Key>` | **Send Recorded Text Macro** (`Esc` cancels mid-stream) |
| | `Fn + 8` / `Fn + 9` | **Macro & Text-Streamer Speed Faster / Slower** (`1, 2, 5, 10, 15, 20 ms/phase`: `1 ms` Turbo vs `5..20 ms` RDP/KVM) |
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
| **24-Zone RGB Lighting** | `Fn + Scroll Lock` | Cycle RGB Mode (`Wave -> Static -> Breathe -> Spectrum -> Custom -> Ripple -> Heatmap`) |
| | `Fn + 1..7` / `Fn + 0` | Direct Mode: `1=Wave, 2=Static, 3=Breathe, 4=Spectrum, 5=Custom, 6=Ripple, 7=Heatmap, 0=Off` |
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
make check          # Run static disjoint-ISR audit + 7 uCsim 8051 tests + webcam homography self-test
make flash          # Flash verified GPLv3 firmware via sinowisp
make web            # Serve & open readme.html at http://127.0.0.1:8765/readme.html for WebHID
make restore-stock  # Restore local stock OEM firmware backup if present
```

## Linux C CLI (`build/chimera-km7-ctl`)

```bash
./build/chimera-km7-ctl info
./build/chimera-km7-ctl rgb spotlight 0         # Non-destructive 1-LED spotlight on Z00 (preserves custom RGB palette)
./build/chimera-km7-ctl rgb spotlight off       # Exit spotlight overlay & restore active RGB mode
./build/chimera-km7-ctl rgb zonemap             # Show which keys map to each physical LED Z00..Z23
./build/chimera-km7-ctl rgb map-key ESC 12 --save
python3 tools/webcam_map_leds.py --device /dev/video2 --preview  # Snap framing check PNG with auto-detected 4 corners
python3 tools/webcam_map_leds.py --device /dev/video2 --save     # Run ~9s 24-LED webcam auto-calibration & save to EEPROM
./build/chimera-km7-ctl rgb mode ripple --color 00E5FF --speed 3 --save
./build/chimera-km7-ctl rgb mode heatmap --speed 2
./build/chimera-km7-ctl keymap set-fn H LEFT --save
./build/chimera-km7-ctl keymap set-fn F12 MEDIA_CALC
./build/chimera-km7-ctl keymap dump
./build/chimera-km7-ctl macro speed 10 --save   # 1ms = 1000Hz fast stream; 5..20ms = KVM/RDP compat
./build/chimera-km7-ctl lock set --key PAUSE --password secret --save
./build/chimera-km7-ctl macro set 1 --key Q --text "Hello from Chimera KM7 v2.5.3!\n" --save
./build/chimera-km7-ctl macro list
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
python3 gui/chimera_km7_ui.py --cli zonemap
python3 gui/chimera_km7_ui.py --cli spotlight --zone 12
python3 gui/chimera_km7_ui.py --cli spotlight-off
python3 gui/chimera_km7_ui.py --cli set --mouse on --mouse-step 200 --save
python3 gui/chimera_km7_ui.py --cli reload
```

## Native OpenRGB `1.1` Integration ([`openrgb/`](openrgb/README.md))

Native C++ upstream OpenRGB `1.1` controller patch (`Controllers/HYTEKeyboardController/`, `USB VID:PID 3402:0301`, `Interface 1`, `Usage 0xFF00:0x0001`, Feature Report `0x08`) supporting **both** GPLv3 (`v2.4+` / `v2.5.3`) and Stock OEM firmware—with **zero modifications** needed to `v2.5.3` firmware or WebHID Studio:

- **9 RGB Modes & `2 × 12` Physical Serpentine Matrix:** `Direct` (50 Hz software streaming with zero Flash wear), `Custom`, `Rainbow Wave`, `Static`, `Breathing`, `Spectrum Cycle`, `Reactive Ripple`, `Thermal Heatmap`, and `Off`, mapped onto the webcam-calibrated `2 × 12` physical grid so 2D OpenRGB spatial effects sweep in true physical left-to-right / top-to-bottom coordinates.
- **Software Profiles & Hardware `"Save To Device"` (`0xB2`):** Supports OpenRGB `--save-profile` / `--profile` JSON profiles as well as `DeviceSaveMode()` (`Save To Device` button $\rightarrow$ `SH68F903A` EEPROM commit with Green ×2 confirmation blink), plus non-blanking startup `0xA2` 24-zone palette readback and Linux `/dev/hidraw*` + Windows `Col04`/`Col06` multi-collection deduplication.

```bash
./openrgb/build_openrgb.sh                              # Clone OpenRGB 1.1, apply patch & build
../openrgb_src/build/openrgb --noautoconnect --list-detailed
../openrgb_src/build/openrgb                            # Launch OpenRGB Qt6 GUI
```

See **[`openrgb/README.md`](openrgb/README.md)** and **[`openrgb/0001-Add-iBUYPOWER-HYTE-Chimera-KM7-0x3402-0x0301-support.patch`](openrgb/0001-Add-iBUYPOWER-HYTE-Chimera-KM7-0x3402-0x0301-support.patch)** for full details.

## Hardware Architecture, Lessons Learned & AI / Developer Handover

Developing new features or porting another coding AI agent onto this codebase? Start with:
- **[`HANDOVER.md`](HANDOVER.md)** — Complete **Sino Wealth `SH68F903A` (`BYK903`)** silicon reference (32 KiB Flash/EEPROM sector map, inverted `0x00` erased Flash polarity, `0x7000 -> 0x6FFB` boot chain & `0x7B00` ISP entry gate, non-standard Timer 2 Vector `0` @ `0x0003` & USB Vector `7` @ `0x003B`, exact 21×6 matrix GPIO pinout, active-low LEDs, 24-zone WS2812B timing, USB endpoint XRAM buffers `0x1100..0x11BF`), **7 hard-won SDCC 8051 / concurrency / CI lessons learned**, and the step-by-step pre-release verification checklist.
- **[`AGENTS.md`](AGENTS.md)** — Root safety contract automatically read by coding AI harnesses (`Claude Code`, `Codex`, `Antigravity`, `Gemini CLI`, `OpenCode`, `Cursor`).
