# Agent Instructions — Chimera KM7 Open-Source GPLv3 Firmware (`SH68F903A`)

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

Before modifying any firmware, build scripts, or host tools in this repository, **read [`HANDOVER.md`](HANDOVER.md) in full**. It documents the complete **Sino Wealth `SH68F903A` (`BYK903`)** hardware register/pin map, inverted Flash polarity, boot chain, and every SDCC 8051 compiler and concurrency trap discovered through `v2.4.1`.

## Critical Invariants (Never Violate)

1. **Bootloader & Relocation Sector Safety (`>= 0x6E00`):**
   - Hardware boots at `0x7000` (4 KiB USB HID ISP bootloader, `0603:1020`) and jumps to **`0x6FFB..0x6FFD`** (relocated app `LJMP` written by the bootloader).
   - Never allow runtime SSP erase/write (`ssp_erase_sector` / `ssp_write_byte` in `firmware/keymap.c`) to touch `>= 0x6E00`, and keep `0x6E00..0x6FFF` all `0x00` in `build/chimera_km7_gpl_isp.bin`.
   - Keep `check_boot_escape_hatch()` (`Esc` = Col 1 `P1.5`, Row 2 `P7.2` -> `LJMP 0x7B00` with `A=0x5A, B=0xA5`) as the very first check in `main()` **before** `nvm_init()` and `usb_init()`.
2. **SH68F903A Flash Polarity & Co-Managed Sector `0x36`:**
   - Erased Flash bytes on `SH68F903A` read **`0x00`** (NOT `0xFF`), and byte programming sets bits `0 -> 1`.
   - Sector `0x36` (`0x6C00..0x6DFF`) co-hosts both 24-zone Custom RGB (`0x6C00`) and the Write-Only Password Vault (`0x6C80`); erasing Sector `0x36` must always rewrite both (`rgb_save_custom_zones_to_flash()`).
3. **SDCC `--model-small` Concurrency & ROM Rules:**
   - Keep `_main`, `_usb_isr` (Vector `7` @ `0x003B`), and `_timer2_isr` (Vector `0` @ `0x0003` — non-standard!) call graphs **100% disjoint** (`tools/sim_verify.py` enforces `0` shared callees and `0` `__gptr*` generic pointers).
   - Never put `static inline` functions in `.h` headers (SDCC emits dead copies into every `.rel`); use `#define` macros instead.
   - Keep `__sdcc_external_startup()` returning `1` (`P2` is matrix GPIO columns `2..7`, not an `XDATA` page latch).
   - Keep local `SDCC 4.6` code size **`<= 24,450 B`** so Ubuntu 24.04 CI (`SDCC 4.2.0`) links cleanly below `0x6200` (`25,088 B`).
4. **Clean-Room GPLv3 & Live Hardware Testing:**
   - Never commit proprietary OEM binary backups (`../chimera_km7_*.bin` outside this repo); always verify `make clean && make all STOCK_BL=- && make check STOCK_BL=-` and test inside an `ubuntu:24.04` container before tagging a release.
   - On a live connected keyboard (`3402:0301`), do not run `lock now` unattended, use `EVIOCGRAB` during automated macro-playback tests, and always finish hardware test runs with `./build/chimera-km7-ctl reset --save`.
