# Native OpenRGB `1.1` Controller — iBUYPOWER / HYTE Chimera KM7 (`0x3402:0x0301`)

This directory contains the native upstream C++ OpenRGB controller patch (`Controllers/HYTEKeyboardController/`) and reproducible build script for the **iBUYPOWER Chimera KM7** mechanical keyboard (`USB VID:PID 0x3402:0x0301`, Sino Wealth `SH68F903A`).

It works out-of-the-box with **both**:
- **Chimera KM7 GPLv3 Firmware (`v2.4+` / `v2.5.3`)** — full 9-mode support (`Direct`, `Custom`, `Rainbow Wave`, `Static`, `Breathing`, `Spectrum Cycle`, `Reactive Ripple`, `Thermal Heatmap`, `Off`), startup 24-zone palette readback (`0xA2`), hardware speed/brightness (`0..4`), OpenRGB software profiles, and **`Save To Device` EEPROM persistence (`0xB2`)** with **zero firmware or WebHID modifications**.
- **Stock OEM Firmware (`v1.0`)** — automatic fallback using the stock HYTE Nexus `0x08 0xF8` 24-zone stream and `0x09 0xF9` / `0x0D` hardware register commands.

---

## Directory Contents

| File | Description |
| :--- | :--- |
| `0001-Add-iBUYPOWER-HYTE-Chimera-KM7-0x3402-0x0301-support.patch` | Clean `git format-patch` against `CalcProgrammer1/OpenRGB` (`release_1.1` / `master`) |
| `build_openrgb.sh` | 1-command script to clone OpenRGB `release_1.1`, apply the patch, and compile `openrgb` |
| `Controllers/HYTEKeyboardController/HYTEChimeraKM7Controller.{h,cpp}` | Thread-safe `hidapi` Feature Report `0x08` driver + multi-collection path deduplication |
| `Controllers/HYTEKeyboardController/RGBController_HYTEChimeraKM7.{h,cpp}` | OpenRGB `RGBController` with webcam-calibrated `2 × 12` physical serpentine matrix map |
| `Controllers/HYTEKeyboardController/HYTEKeyboardControllerDetect.cpp` | Updated HYTE detector registering `0x3402:0x0301` (`Interface 1`, `Usage 0xFF00:0x0001`) |

---

## Building Patched OpenRGB `1.1` (Linux)

Dependencies on Arch Linux: `qt6-base`, `hidapi`, `libusb`, `mbedtls3` (no `qt6-tools` required; `build_openrgb.sh` automatically disables `lrelease` if absent).

```bash
chmod +x openrgb/build_openrgb.sh
./openrgb/build_openrgb.sh
```

By default this builds `../openrgb_src/build/openrgb` relative to the repository root (or pass a custom target directory as `./openrgb/build_openrgb.sh /path/to/OpenRGB`).

### Linux `udev` Permissions

If you already installed [`udev/62-sinowealth-isp.rules`](../udev/62-sinowealth-isp.rules), rootless `hidraw` access for `3402:0301` is already active. You can also generate OpenRGB's full udev rules file directly from the patched binary:

```bash
../openrgb_src/build/openrgb --print-udev-rules | grep -C 2 3402
```

---

## CLI & GUI Usage Examples

```bash
# List detected Chimera KM7 modes, 24 zones, and firmware version
../openrgb_src/build/openrgb --noautoconnect --list-detailed

# Stream Direct per-zone RGB color (zero Flash EEPROM wear)
../openrgb_src/build/openrgb --noautoconnect \
  -d "iBUYPOWER Chimera KM7" -m Direct -b 100 -c 00FFDC

# Switch to onboard hardware Thermal Heatmap or Reactive Ripple (GPLv3 v2.5+)
../openrgb_src/build/openrgb --noautoconnect \
  -d "iBUYPOWER Chimera KM7" -m "Thermal Heatmap" -s 75 -b 100

# Save and reload an OpenRGB software profile
../openrgb_src/build/openrgb --noautoconnect \
  -d "iBUYPOWER Chimera KM7" -m Custom -c FF0055 --save-profile chimera_desk
../openrgb_src/build/openrgb --noautoconnect \
  --profile chimera_desk

# Launch the full OpenRGB Qt6 GUI (click "Save To Device" in Custom/Hardware modes
# to commit the active lighting profile to SH68F903A Flash EEPROM — blinks Green x2)
../openrgb_src/build/openrgb
```

---

## Coexistence with WebHID Studio (`readme.html`) & `chimera-km7-ctl`

- **Zero firmware or WebHID rewrite required:** OpenRGB talks over `Interface 1` (`Usage Page 0xFF00, Usage 0x0001`, 33-byte Feature Report `0x08`) via `hidraw` / Windows `Col06` `HidUsb` without detaching the `Interface 0` Boot Keyboard, `EP2` NKRO keyboard, consumer media keys, or hardware mouse jiggler.
- **Role separation:** Use **OpenRGB** for cross-device desktop lighting sync, 2D spatial effects (`2 × 12` calibrated serpentine matrix), software profiles, and `"Save To Device"` lighting persistence; continue using **WebHID Studio ([`readme.html`](../readme.html))** or **`chimera-km7-ctl`** for 126-slot Base+Fn key remapping, 10-slot text macros, password lock, mouse/NumLock keep-awake, webcam LED calibration, and firmware updates.
- If OpenRGB is actively streaming a 30–50 FPS effect in `Direct` mode, switch OpenRGB to a hardware/static mode (or pause the effect) before editing RGB colors manually in WebHID Studio.
