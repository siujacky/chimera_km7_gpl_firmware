#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
chimera_km7_ui.py — Cross-Platform (Windows + Linux) GUI & CLI Configurator
for iBUYPOWER Chimera KM7 (USB VID:PID 3402:0301) GPLv3 Firmware.

Zero external pip packages or custom USB drivers required:
  - Linux HID backend  : native /dev/hidraw* via stdlib fcntl.ioctl
  - Windows HID backend: native Windows hid.dll + setupapi.dll via stdlib ctypes
  - GUI frontend       : Tkinter/ttk (built into Windows Python & Linux w/ tk)
                         with automatic native GTK 4 fallback on Linux!
  - CLI mode           : `python chimera_km7_ui.py --cli ...` (works on Windows & Linux)

Copyright (C) 2026 Chimera KM7 GPL Contributors
Licensed under the GNU General Public License v3.0 or later.
"""

import argparse
import ctypes
import glob
import os
import struct
import sys
import time

CHIMERA_VID = 0x3402
CHIMERA_PID = 0x0301

REPORT_ID_ISP    = 0x05
REPORT_ID_VENDOR = 0x08
LEN_REPORT_05    = 6
LEN_REPORT_08    = 33

CMD08_STOCK_ZONE_STREAM = 0x08
CMD08_STOCK_ZONE_SUB    = 0xF8
CMD08_STOCK_SW_MODE     = 0x09
CMD08_STOCK_SW_SUB      = 0xF9

CMD08_GPL_SET_RGB       = 0xA0
CMD08_GPL_SET_ZONE      = 0xA1
CMD08_GPL_READ_ZONES    = 0xA2
CMD08_GPL_SET_LOCKS     = 0xA3
CMD08_GPL_READ_KEYMAP   = 0xB0
CMD08_GPL_WRITE_KEY     = 0xB1
CMD08_GPL_FLASH_OP      = 0xB2
CMD08_GPL_SET_KEEPAWAKE = 0xC0
CMD08_GPL_GET_KEEPAWAKE = 0xC1
CMD08_GPL_TRIGGER_KA    = 0xC2

KA_FLAG_MOUSE_EN   = 1 << 0
KA_FLAG_NUMLOCK_EN = 1 << 1
KA_FLAG_BOOT_DEMO  = 1 << 2

KA_TRIGGER_DEMO          = 1
KA_TRIGGER_MOUSE_PULSE   = 2
KA_TRIGGER_NUMLOCK_PULSE = 3
KA_TRIGGER_TYPE_CONFIG   = 4
KA_TRIGGER_TYPE_GUIDE    = 5

MOUSE_STEP_MAX_PX = 1000

RGB_MODES = ["off", "wave", "static", "breathe", "spectrum", "custom"]

KEY_TABLE = [
    ("NONE", 0x00, 0x00),
    ("A", 0, 0x04), ("B", 0, 0x05), ("C", 0, 0x06), ("D", 0, 0x07),
    ("E", 0, 0x08), ("F", 0, 0x09), ("G", 0, 0x0A), ("H", 0, 0x0B),
    ("I", 0, 0x0C), ("J", 0, 0x0D), ("K", 0, 0x0E), ("L", 0, 0x0F),
    ("M", 0, 0x10), ("N", 0, 0x11), ("O", 0, 0x12), ("P", 0, 0x13),
    ("Q", 0, 0x14), ("R", 0, 0x15), ("S", 0, 0x16), ("T", 0, 0x17),
    ("U", 0, 0x18), ("V", 0, 0x19), ("W", 0, 0x1A), ("X", 0, 0x1B),
    ("Y", 0, 0x1C), ("Z", 0, 0x1D),
    ("1", 0, 0x1E), ("2", 0, 0x1F), ("3", 0, 0x20), ("4", 0, 0x21),
    ("5", 0, 0x22), ("6", 0, 0x23), ("7", 0, 0x24), ("8", 0, 0x25),
    ("9", 0, 0x26), ("0", 0, 0x27),
    ("ENTER", 0, 0x28), ("ESC", 0, 0x29), ("BACKSPACE", 0, 0x2A), ("TAB", 0, 0x2B),
    ("SPACE", 0, 0x2C), ("MINUS", 0, 0x2D), ("EQUAL", 0, 0x2E),
    ("LBRACKET", 0, 0x2F), ("RBRACKET", 0, 0x30), ("BACKSLASH", 0, 0x31),
    ("SEMICOLON", 0, 0x33), ("QUOTE", 0, 0x34), ("GRAVE", 0, 0x35),
    ("COMMA", 0, 0x36), ("DOT", 0, 0x37), ("SLASH", 0, 0x38), ("CAPSLOCK", 0, 0x39),
    ("F1", 0, 0x3A), ("F2", 0, 0x3B), ("F3", 0, 0x3C), ("F4", 0, 0x3D),
    ("F5", 0, 0x3E), ("F6", 0, 0x3F), ("F7", 0, 0x40), ("F8", 0, 0x41),
    ("F9", 0, 0x42), ("F10", 0, 0x43), ("F11", 0, 0x44), ("F12", 0, 0x45),
    ("PRINTSCREEN", 0, 0x46), ("SCROLLLOCK", 0, 0x47), ("PAUSE", 0, 0x48),
    ("INSERT", 0, 0x49), ("HOME", 0, 0x4A), ("PAGEUP", 0, 0x4B),
    ("DELETE", 0, 0x4C), ("END", 0, 0x4D), ("PAGEDOWN", 0, 0x4E),
    ("RIGHT", 0, 0x4F), ("LEFT", 0, 0x50), ("DOWN", 0, 0x51), ("UP", 0, 0x52),
    ("NUMLOCK", 0, 0x53), ("KP_SLASH", 0, 0x54), ("KP_ASTERISK", 0, 0x55),
    ("KP_MINUS", 0, 0x56), ("KP_PLUS", 0, 0x57), ("KP_ENTER", 0, 0x58),
    ("KP_1", 0, 0x59), ("KP_2", 0, 0x5A), ("KP_3", 0, 0x5B),
    ("KP_4", 0, 0x5C), ("KP_5", 0, 0x5D), ("KP_6", 0, 0x5E),
    ("KP_7", 0, 0x5F), ("KP_8", 0, 0x60), ("KP_9", 0, 0x61),
    ("KP_0", 0, 0x62), ("KP_DOT", 0, 0x63), ("APP", 0, 0x65),
    ("LCTRL", 0x01, 0), ("LSHIFT", 0x02, 0), ("LALT", 0x04, 0), ("LWIN", 0x08, 0),
    ("RCTRL", 0x10, 0), ("RSHIFT", 0x20, 0), ("RALT", 0x40, 0), ("RWIN", 0x80, 0),
]

def parse_hex_color(s: str):
    s = s.strip().lstrip("#")
    if len(s) != 6:
        raise ValueError(f"Expected 6-digit hex color RRGGBB, got '{s}'")
    v = int(s, 16)
    return (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF

def key_label(mod: int, code: int) -> str:
    for name, m, c in KEY_TABLE:
        if m == mod and c == code:
            return name
    return f"0x{mod:02X}:0x{code:02X}"

def parse_key_name(name: str):
    u = name.strip().upper()
    for kname, m, c in KEY_TABLE:
        if kname == u:
            return m, c
    raise ValueError(f"Unknown key name '{name}'")


# ============================================================================
# Cross-Platform Zero-Dependency USB HID Transport (Linux hidraw + Windows Win32 HID)
# ============================================================================

class ChimeraDevice:
    """Talks HID Feature Reports 0x05 and 0x08 to 3402:0301 on Linux & Windows."""

    def __init__(self):
        self.path = ""
        self._fd = None
        self._win_h08 = None
        self._win_h05 = None

    def open(self):
        if sys.platform.startswith("linux"):
            self._open_linux()
        elif sys.platform == "win32":
            self._open_windows()
        else:
            raise RuntimeError(f"Unsupported OS platform: {sys.platform}")

    def close(self):
        if self._fd is not None:
            try:
                os.close(self._fd)
            except OSError:
                pass
            self._fd = None
        if sys.platform == "win32":
            k32 = ctypes.windll.kernel32
            for h in (self._win_h08, self._win_h05):
                if h:
                    k32.CloseHandle(h)
            self._win_h08 = None
            self._win_h05 = None

    def __enter__(self):
        self.open()
        return self

    def __exit__(self, *exc):
        self.close()

    # ---- Linux hidraw implementation ----
    def _open_linux(self):
        import fcntl
        HIDIOCGRDESCSIZE = 0x80044801
        HIDIOCGRDESC     = 0x90044802
        HIDIOCGRAWINFO   = 0x80084803

        for sys_node in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
            dev = "/dev/" + os.path.basename(sys_node)
            try:
                fd = os.open(dev, os.O_RDWR)
            except OSError:
                continue
            try:
                info_buf = bytearray(8)
                fcntl.ioctl(fd, HIDIOCGRAWINFO, info_buf)
                bustype, vid, pid = struct.unpack("<Ihh", info_buf)
                if (vid & 0xFFFF) != CHIMERA_VID or (pid & 0xFFFF) != CHIMERA_PID:
                    os.close(fd)
                    continue
                sz_buf = bytearray(4)
                fcntl.ioctl(fd, HIDIOCGRDESCSIZE, sz_buf)
                sz = struct.unpack("<I", sz_buf)[0]
                desc_buf = bytearray(4 + 4096)
                struct.pack_into("<I", desc_buf, 0, sz)
                fcntl.ioctl(fd, HIDIOCGRDESC, desc_buf)
                raw_desc = bytes(desc_buf[4:4 + sz])
                if b"\x85\x05" in raw_desc and b"\x85\x08" in raw_desc:
                    self._fd = fd
                    self.path = dev
                    return
                os.close(fd)
            except OSError:
                os.close(fd)
        raise RuntimeError("Chimera KM7 (3402:0301) vendor HID interface not found (check connection/udev).")

    # ---- Windows hid.dll + setupapi.dll implementation ----
    def _open_windows(self):
        from ctypes import wintypes
        hid = ctypes.windll.hid
        setupapi = ctypes.windll.setupapi
        k32 = ctypes.windll.kernel32

        class GUID(ctypes.Structure):
            _fields_ = [("Data1", ctypes.c_ulong), ("Data2", ctypes.c_ushort),
                        ("Data3", ctypes.c_ushort), ("Data4", ctypes.c_ubyte * 8)]

        class SP_DEVICE_INTERFACE_DATA(ctypes.Structure):
            _fields_ = [("cbSize", wintypes.DWORD), ("InterfaceClassGuid", GUID),
                        ("Flags", wintypes.DWORD), ("Reserved", ctypes.c_void_p)]

        class HIDD_ATTRIBUTES(ctypes.Structure):
            _fields_ = [("Size", wintypes.ULONG), ("VendorID", ctypes.c_ushort),
                        ("ProductID", ctypes.c_ushort), ("VersionNumber", ctypes.c_ushort)]

        class HIDP_CAPS(ctypes.Structure):
            _fields_ = [
                ("Usage", ctypes.c_ushort), ("UsagePage", ctypes.c_ushort),
                ("InputReportByteLength", ctypes.c_ushort),
                ("OutputReportByteLength", ctypes.c_ushort),
                ("FeatureReportByteLength", ctypes.c_ushort),
                ("Reserved", ctypes.c_ushort * 17),
                ("NumberLinkCollectionNodes", ctypes.c_ushort),
                ("NumberInputButtonCaps", ctypes.c_ushort),
                ("NumberInputValueCaps", ctypes.c_ushort),
                ("NumberInputDataIndices", ctypes.c_ushort),
                ("NumberOutputButtonCaps", ctypes.c_ushort),
                ("NumberOutputValueCaps", ctypes.c_ushort),
                ("NumberOutputDataIndices", ctypes.c_ushort),
                ("NumberFeatureButtonCaps", ctypes.c_ushort),
                ("NumberFeatureValueCaps", ctypes.c_ushort),
                ("NumberFeatureDataIndices", ctypes.c_ushort),
            ]

        guid = GUID()
        hid.HidD_GetHidGuid(ctypes.byref(guid))
        DIGCF_PRESENT = 0x02
        DIGCF_DEVICEINTERFACE = 0x10
        hinfo = setupapi.SetupDiGetClassDevsW(ctypes.byref(guid), None, None,
                                              DIGCF_PRESENT | DIGCF_DEVICEINTERFACE)
        if hinfo == ctypes.c_void_p(-1).value:
            raise RuntimeError("SetupDiGetClassDevsW failed")

        try:
            idx = 0
            ifdata = SP_DEVICE_INTERFACE_DATA()
            ifdata.cbSize = ctypes.sizeof(SP_DEVICE_INTERFACE_DATA)
            while setupapi.SetupDiEnumDeviceInterfaces(hinfo, None, ctypes.byref(guid), idx, ctypes.byref(ifdata)):
                idx += 1
                req_sz = wintypes.DWORD(0)
                setupapi.SetupDiGetDeviceInterfaceDetailW(hinfo, ctypes.byref(ifdata), None, 0, ctypes.byref(req_sz), None)
                if req_sz.value == 0:
                    continue
                buf = ctypes.create_string_buffer(req_sz.value)
                cb_header = 8 if ctypes.sizeof(ctypes.c_void_p) == 8 else 6
                struct.pack_into("<I", buf, 0, cb_header)
                if not setupapi.SetupDiGetDeviceInterfaceDetailW(hinfo, ctypes.byref(ifdata), buf, req_sz, None, None):
                    continue
                dev_path = ctypes.wstring_at(ctypes.addressof(buf) + 4)
                GENERIC_RW = 0x80000000 | 0x40000000
                SHARE_RW   = 0x01 | 0x02
                h = k32.CreateFileW(dev_path, GENERIC_RW, SHARE_RW, None, 3, 0, None)
                if h == ctypes.c_void_p(-1).value:
                    continue
                attrs = HIDD_ATTRIBUTES(Size=ctypes.sizeof(HIDD_ATTRIBUTES))
                if hid.HidD_GetAttributes(h, ctypes.byref(attrs)) and attrs.VendorID == CHIMERA_VID and attrs.ProductID == CHIMERA_PID:
                    pp = ctypes.c_void_p()
                    if hid.HidD_GetPreparsedData(h, ctypes.byref(pp)):
                        caps = HIDP_CAPS()
                        hid.HidP_GetCaps(pp, ctypes.byref(caps))
                        hid.HidD_FreePreparsedData(pp)
                        if caps.UsagePage == 0xFF00 and caps.FeatureReportByteLength == LEN_REPORT_08:
                            self._win_h08 = h
                            self.path = dev_path
                            continue
                        if caps.UsagePage == 0xFF00 and caps.FeatureReportByteLength == LEN_REPORT_05:
                            self._win_h05 = h
                            continue
                k32.CloseHandle(h)
        finally:
            setupapi.SetupDiDestroyDeviceInfoList(hinfo)

        if not self._win_h08:
            raise RuntimeError("Chimera KM7 (3402:0301) vendor collection not found on Windows.")

    def set_feature(self, payload: bytes):
        buf = bytearray(payload)
        if sys.platform.startswith("linux"):
            import fcntl
            ioc = (3 << 30) | (len(buf) << 16) | (ord("H") << 8) | 0x06
            fcntl.ioctl(self._fd, ioc, buf)
        else:
            h = self._win_h05 if (buf[0] == REPORT_ID_ISP and self._win_h05) else self._win_h08
            c_buf = (ctypes.c_ubyte * len(buf)).from_buffer(buf)
            if not ctypes.windll.hid.HidD_SetFeature(h, c_buf, len(buf)):
                raise OSError("HidD_SetFeature failed")

    def get_feature(self, report_id: int, length: int) -> bytes:
        buf = bytearray(length)
        buf[0] = report_id
        if sys.platform.startswith("linux"):
            import fcntl
            ioc = (3 << 30) | (length << 16) | (ord("H") << 8) | 0x07
            fcntl.ioctl(self._fd, ioc, buf)
            return bytes(buf)
        else:
            h = self._win_h05 if (report_id == REPORT_ID_ISP and self._win_h05) else self._win_h08
            c_buf = (ctypes.c_ubyte * length).from_buffer(buf)
            if not ctypes.windll.hid.HidD_GetFeature(h, c_buf, length):
                raise OSError("HidD_GetFeature failed")
            return bytes(buf)

    # ---- High-level Protocol Helpers ----
    def get_info(self) -> dict:
        rx = self.get_feature(REPORT_ID_VENDOR, LEN_REPORT_08)
        is_gpl = bool(rx[13] & 0x80) and rx[14:19] == b"GPLv3"
        return {
            "path": self.path,
            "sig": (rx[1], rx[2]),
            "zones": rx[3],
            "is_gpl": is_gpl,
            "ver": f"{rx[4]}.{rx[5]}" if is_gpl else "Stock OEM",
            "mode": rx[6] if is_gpl and rx[6] < len(RGB_MODES) else 1,
            "brightness": rx[7] if is_gpl else 4,
            "speed": rx[8] if is_gpl else 2,
            "color_idx": rx[9] if is_gpl else 0,
            "color": (rx[10], rx[11], rx[12]) if is_gpl else (0, 255, 220),
            "flags": rx[13] if is_gpl else 0,
            "save_gen": rx[19] if is_gpl else 0,
            "dirty": rx[20] if is_gpl else 0,
            "edit_zone": rx[21] if is_gpl else 0,
        }

    def get_keepawake(self) -> dict:
        tx = bytearray(LEN_REPORT_08)
        tx[0] = REPORT_ID_VENDOR
        tx[1] = CMD08_GPL_GET_KEEPAWAKE
        self.set_feature(tx)
        rx = self.get_feature(REPORT_ID_VENDOR, LEN_REPORT_08)
        if rx[1] != CMD08_GPL_GET_KEEPAWAKE:
            return {
                "supported": False, "mouse_en": False, "numlock_en": False, "boot_demo": True,
                "mouse_interval": 30, "mouse_step": 2, "mouse_zone": 23, "mouse_color": (255, 0, 180),
                "numlock_interval": 30, "numlock_zone": 0, "numlock_color": (255, 170, 0),
                "mouse_cd": 0, "numlock_cd": 0, "anim": 0, "save_gen": 0, "dirty": 0,
            }
        flags = rx[2]
        return {
            "supported": True,
            "mouse_en": bool(flags & KA_FLAG_MOUSE_EN),
            "numlock_en": bool(flags & KA_FLAG_NUMLOCK_EN),
            "boot_demo": bool(flags & KA_FLAG_BOOT_DEMO),
            "mouse_interval": rx[3] | (rx[4] << 8),
            "mouse_step": rx[5] | (rx[21] << 8),
            "mouse_zone": rx[6],
            "mouse_color": (rx[7], rx[8], rx[9]),
            "numlock_interval": rx[10] | (rx[11] << 8),
            "numlock_zone": rx[12],
            "numlock_color": (rx[13], rx[14], rx[15]),
            "mouse_cd": rx[16] | (rx[17] << 8),
            "numlock_cd": rx[18] | (rx[19] << 8),
            "anim": rx[20],
            "save_gen": rx[22],
            "dirty": rx[23],
        }

    def set_keepawake(self, cfg: dict, save: bool = False):
        flags = 0
        if cfg.get("mouse_en"):   flags |= KA_FLAG_MOUSE_EN
        if cfg.get("numlock_en"): flags |= KA_FLAG_NUMLOCK_EN
        if cfg.get("boot_demo"):  flags |= KA_FLAG_BOOT_DEMO
        mint  = max(1, min(3600, int(cfg["mouse_interval"])))
        mstep = max(1, min(MOUSE_STEP_MAX_PX, int(cfg["mouse_step"])))
        nint  = max(1, min(3600, int(cfg["numlock_interval"])))
        mr, mg, mb = cfg["mouse_color"]
        nr, ng, nb = cfg["numlock_color"]

        tx = bytearray(LEN_REPORT_08)
        tx[0]  = REPORT_ID_VENDOR
        tx[1]  = CMD08_GPL_SET_KEEPAWAKE
        tx[2]  = flags
        tx[3]  = mint & 0xFF
        tx[4]  = (mint >> 8) & 0xFF
        tx[5]  = mstep & 0xFF
        tx[6]  = max(0, min(23, int(cfg["mouse_zone"])))
        tx[7], tx[8], tx[9] = mr, mg, mb
        tx[10] = nint & 0xFF
        tx[11] = (nint >> 8) & 0xFF
        tx[12] = max(0, min(23, int(cfg["numlock_zone"])))
        tx[13], tx[14], tx[15] = nr, ng, nb
        tx[16] = 1 if save else 0
        tx[21] = (mstep >> 8) & 0xFF
        self.set_feature(tx)

    def trigger_keepawake(self, action: int):
        tx = bytearray(LEN_REPORT_08)
        tx[0] = REPORT_ID_VENDOR
        tx[1] = CMD08_GPL_TRIGGER_KA
        tx[2] = action
        self.set_feature(tx)

    def set_rgb_mode(self, mode: int, brightness: int, speed: int, rgb: tuple, save: bool = False):
        tx = bytearray(LEN_REPORT_08)
        tx[0] = REPORT_ID_VENDOR
        tx[1] = CMD08_GPL_SET_RGB
        tx[2] = mode
        tx[3] = max(0, min(4, brightness))
        tx[4] = max(0, min(4, speed))
        tx[5], tx[6], tx[7] = rgb
        tx[8] = 0
        tx[9] = 1 if save else 0
        self.set_feature(tx)

    def set_24_zones_stream(self, zones_rgb):
        for pkt, (base, cnt) in enumerate(((0, 9), (9, 9), (18, 6)), start=1):
            tx = bytearray(LEN_REPORT_08)
            tx[0] = REPORT_ID_VENDOR
            tx[1] = CMD08_STOCK_ZONE_STREAM
            tx[2] = CMD08_STOCK_ZONE_SUB
            tx[3] = pkt
            for i in range(cnt):
                r, g, b = zones_rgb[base + i]
                tx[6 + i * 3 : 6 + i * 3 + 3] = bytes((r, g, b))
            self.set_feature(tx)
            time.sleep(0.003)

    def set_single_zone(self, zone: int, rgb: tuple):
        tx = bytearray(LEN_REPORT_08)
        tx[0] = REPORT_ID_VENDOR
        tx[1] = CMD08_GPL_SET_ZONE
        tx[2] = zone
        tx[3], tx[4], tx[5] = rgb
        tx[6] = 1
        self.set_feature(tx)

    def read_keymap(self):
        slots = []
        for start in range(0, 126, 7):
            tx = bytearray(LEN_REPORT_08)
            tx[0] = REPORT_ID_VENDOR
            tx[1] = CMD08_GPL_READ_KEYMAP
            tx[2] = start
            self.set_feature(tx)
            rx = self.get_feature(REPORT_ID_VENDOR, LEN_REPORT_08)
            if rx[1] != CMD08_GPL_READ_KEYMAP:
                return []
            for i in range(rx[3]):
                e = rx[4 + i * 4 : 8 + i * 4]
                slots.append((rx[2] + i, e[0], e[1], e[2], e[3]))
        return slots

    def write_key(self, slot: int, mod: int, code: int):
        tx = bytearray(LEN_REPORT_08)
        tx[0] = REPORT_ID_VENDOR
        tx[1] = CMD08_GPL_WRITE_KEY
        tx[2] = slot
        tx[4] = mod
        tx[5] = code
        self.set_feature(tx)

    def set_locks(self, win_lock: bool, wasd_swap: bool, muted: bool, edit_zone: int = 0, save: bool = False):
        tx = bytearray(LEN_REPORT_08)
        tx[0] = REPORT_ID_VENDOR
        tx[1] = CMD08_GPL_SET_LOCKS
        tx[2] = 1 if win_lock else 0
        tx[3] = 1 if wasd_swap else 0
        tx[4] = 1 if muted else 0
        tx[5] = max(0, min(23, int(edit_zone)))
        tx[6] = 1 if save else 0
        self.set_feature(tx)

    def save_flash(self):
        tx = bytearray(LEN_REPORT_08)
        tx[0] = REPORT_ID_VENDOR
        tx[1] = CMD08_GPL_FLASH_OP
        tx[2] = 1
        self.set_feature(tx)

    def reload_eeprom(self):
        tx = bytearray(LEN_REPORT_08)
        tx[0] = REPORT_ID_VENDOR
        tx[1] = CMD08_GPL_FLASH_OP
        tx[2] = 3
        self.set_feature(tx)

    def reset_defaults(self, save: bool = False):
        tx = bytearray(LEN_REPORT_08)
        tx[0] = REPORT_ID_VENDOR
        tx[1] = CMD08_GPL_FLASH_OP
        tx[2] = 2
        tx[3] = 1 if save else 0
        self.set_feature(tx)


# ============================================================================
# Cross-Platform CLI Mode (`python chimera_km7_ui.py --cli ...`)
# ============================================================================

def run_cli(args):
    with ChimeraDevice() as dev:
        info = dev.get_info()
        ka = dev.get_keepawake()
        if args.action == "info":
            eeprom_st = "UNSAVED CHANGES (Press Fn+S or run '--cli save')" if info["dirty"] else (
                f"SAVED (Gen #{info['save_gen']})" if info["save_gen"] else "FACTORY_DEFAULT (Press Fn+S to save)"
            )
            print(f"Device      : {info['path']} (3402:0301)")
            print(f"Firmware    : GPLv3 v{info['ver']}" if info["is_gpl"] else "Firmware    : Stock OEM")
            print(f"EEPROM      : {eeprom_st}")
            print(f"RGB Mode    : {RGB_MODES[info['mode']]} | Brightness {info['brightness']}/4 | Speed {info['speed']}/4 | Color #{info['color'][0]:02X}{info['color'][1]:02X}{info['color'][2]:02X}")
            if ka["supported"]:
                mc = ka["mouse_color"]
                nc = ka["numlock_color"]
                print(f"Mouse Move  : {'ON' if ka['mouse_en'] else 'off'} | BootDemo={'ON' if ka['boot_demo'] else 'off'} | every {ka['mouse_interval']}s, ±{ka['mouse_step']}px, LED Z{ka['mouse_zone']} #{mc[0]:02X}{mc[1]:02X}{mc[2]:02X} (next: {ka['mouse_cd']}s)")
                print(f"Auto NumLock: {'ON' if ka['numlock_en'] else 'off'} | every {ka['numlock_interval']}s, LED Z{ka['numlock_zone']} #{nc[0]:02X}{nc[1]:02X}{nc[2]:02X} (next: {ka['numlock_cd']}s)")
        elif args.action == "demo":
            dev.trigger_keepawake(KA_TRIGGER_DEMO)
            print("Triggered Mouse Move Square Demo + LED color change.")
        elif args.action == "pulse-mouse":
            dev.trigger_keepawake(KA_TRIGGER_MOUSE_PULSE)
            print("Triggered single Mouse Jiggle pulse + LED color change.")
        elif args.action == "pulse-numlock":
            dev.trigger_keepawake(KA_TRIGGER_NUMLOCK_PULSE)
            print("Triggered Auto Num Lock double-tap + LED flash.")
        elif args.action == "type-config":
            dev.trigger_keepawake(KA_TRIGGER_TYPE_CONFIG)
            print("Keyboard is typing out Live Configuration (press Esc to cancel).")
        elif args.action == "type-guide":
            dev.trigger_keepawake(KA_TRIGGER_TYPE_GUIDE)
            print("Keyboard is typing out Quick Guide (press Esc to cancel).")
        elif args.action == "set":
            if args.mouse is not None:       ka["mouse_en"] = (args.mouse == "on")
            if args.boot_demo is not None:   ka["boot_demo"] = (args.boot_demo == "on")
            if args.mouse_interval:          ka["mouse_interval"] = args.mouse_interval
            if args.mouse_step:              ka["mouse_step"] = args.mouse_step
            if args.mouse_zone is not None:  ka["mouse_zone"] = args.mouse_zone
            if args.mouse_color:             ka["mouse_color"] = parse_hex_color(args.mouse_color)
            if args.numlock is not None:     ka["numlock_en"] = (args.numlock == "on")
            if args.numlock_interval:        ka["numlock_interval"] = args.numlock_interval
            if args.numlock_zone is not None:ka["numlock_zone"] = args.numlock_zone
            if args.numlock_color:           ka["numlock_color"] = parse_hex_color(args.numlock_color)
            dev.set_keepawake(ka, save=args.save)
            if args.rgb_mode:
                c = parse_hex_color(args.rgb_color) if args.rgb_color else info["color"]
                br = args.brightness if args.brightness is not None else info["brightness"]
                sp = args.speed if args.speed is not None else info["speed"]
                dev.set_rgb_mode(RGB_MODES.index(args.rgb_mode), br, sp, c, save=args.save)
            elif args.rgb_color:
                c = parse_hex_color(args.rgb_color)
                dev.set_24_zones_stream([c] * 24)
            print("Configuration applied" + (" and saved to EEPROM." if args.save else " (live in RAM; press Fn+S or pass --save to persist)."))
        elif args.action == "save":
            dev.save_flash()
            print("Saved all settings to SH68F903A EEPROM.")
        elif args.action == "reload":
            dev.reload_eeprom()
            print("Reloaded last saved profile from SH68F903A EEPROM.")
        elif args.action == "reset":
            dev.reset_defaults(save=args.save)
            print("Reset defaults" + (" and saved to EEPROM." if args.save else " in RAM (press Fn+S or pass --save to persist)."))


# ============================================================================
# Tkinter GUI (Default on Windows, macOS, and Linux systems with python-tk)
# ============================================================================

def launch_tkinter_gui():
    import tkinter as tk
    from tkinter import ttk, messagebox

    root = tk.Tk()
    root.title("Chimera KM7 GPLv3 Configurator (RGB • Mouse Keep-Awake • NumLock • Keymap)")
    root.geometry("720x640")

    status_var = tk.StringVar(value="Connecting to Chimera KM7 (3402:0301)...")

    # Variables
    rgb_mode_var   = tk.StringVar(value="wave")
    rgb_br_var     = tk.IntVar(value=4)
    rgb_spd_var    = tk.IntVar(value=2)
    rgb_col_var    = tk.StringVar(value="00FFDC")
    grad_c2_var    = tk.StringVar(value="FF00AA")
    zone_idx_var   = tk.IntVar(value=0)

    m_en_var       = tk.BooleanVar(value=False)
    m_boot_var     = tk.BooleanVar(value=True)
    m_int_var      = tk.IntVar(value=30)
    m_step_var     = tk.IntVar(value=2)
    m_zone_var     = tk.IntVar(value=23)
    m_col_var      = tk.StringVar(value="FF00B4")

    n_en_var       = tk.BooleanVar(value=False)
    n_int_var      = tk.IntVar(value=30)
    n_zone_var     = tk.IntVar(value=0)
    n_col_var      = tk.StringVar(value="FFAA00")

    km_slot_var    = tk.StringVar(value="114: CAPSLOCK")
    km_target_var  = tk.StringVar(value="ESC")
    slot_items     = []

    def with_dev(fn):
        try:
            with ChimeraDevice() as d:
                return fn(d)
        except Exception as e:
            status_var.set(f"Error: {e}")
            messagebox.showerror("Chimera KM7 Error", str(e))
            return None

    def refresh_all():
        def _do(d):
            info = d.get_info()
            ka = d.get_keepawake()
            rgb_mode_var.set(RGB_MODES[info["mode"]])
            rgb_br_var.set(info["brightness"])
            rgb_spd_var.set(info["speed"])
            rgb_col_var.set(f"{info['color'][0]:02X}{info['color'][1]:02X}{info['color'][2]:02X}")

            m_en_var.set(ka["mouse_en"])
            m_boot_var.set(ka["boot_demo"])
            m_int_var.set(ka["mouse_interval"])
            m_step_var.set(ka["mouse_step"])
            m_zone_var.set(ka["mouse_zone"])
            mc = ka["mouse_color"]
            m_col_var.set(f"{mc[0]:02X}{mc[1]:02X}{mc[2]:02X}")

            n_en_var.set(ka["numlock_en"])
            n_int_var.set(ka["numlock_interval"])
            n_zone_var.set(ka["numlock_zone"])
            nc = ka["numlock_color"]
            n_col_var.set(f"{nc[0]:02X}{nc[1]:02X}{nc[2]:02X}")

            slots = d.read_keymap()
            slot_items.clear()
            for s, fl, mod, code, aux in slots:
                if s != 105 and (mod or code):
                    slot_items.append(f"{s}: {key_label(mod, code)}")
            if slot_items:
                slot_cb["values"] = slot_items
                km_slot_var.set(slot_items[0])

            eep = "UNSAVED (Fn+S to save)" if info["dirty"] else f"SAVED (#{info['save_gen']})"
            status_var.set(
                f"Connected: {info['path']} | FW: v{info['ver']} | EEPROM: {eep} | "
                f"Mouse KA: {'ON (' + str(ka['mouse_cd']) + 's)' if ka['mouse_en'] else 'off'} | "
                f"NumLock KA: {'ON (' + str(ka['numlock_cd']) + 's)' if ka['numlock_en'] else 'off'}"
            )
        with_dev(_do)

    pad = {"padx": 8, "pady": 4}

    # 1. RGB Frame
    f_rgb = ttk.LabelFrame(root, text="24-Zone RGB Lighting")
    f_rgb.pack(fill="x", padx=10, pady=6)
    ttk.Label(f_rgb, text="Mode:").grid(row=0, column=0, sticky="w", **pad)
    ttk.Combobox(f_rgb, textvariable=rgb_mode_var, values=RGB_MODES, state="readonly", width=12).grid(row=0, column=1, **pad)
    ttk.Label(f_rgb, text="Brightness (0-4):").grid(row=0, column=2, **pad)
    ttk.Spinbox(f_rgb, from_=0, to=4, textvariable=rgb_br_var, width=5).grid(row=0, column=3, **pad)
    ttk.Label(f_rgb, text="Speed (0-4):").grid(row=0, column=4, **pad)
    ttk.Spinbox(f_rgb, from_=0, to=4, textvariable=rgb_spd_var, width=5).grid(row=0, column=5, **pad)

    ttk.Label(f_rgb, text="Color (RRGGBB):").grid(row=1, column=0, sticky="w", **pad)
    ttk.Entry(f_rgb, textvariable=rgb_col_var, width=10).grid(row=1, column=1, **pad)
    ttk.Button(f_rgb, text="Apply RGB Mode", command=lambda: with_dev(
        lambda d: d.set_rgb_mode(RGB_MODES.index(rgb_mode_var.get()), rgb_br_var.get(), rgb_spd_var.get(), parse_hex_color(rgb_col_var.get()))
    )).grid(row=1, column=2, columnspan=2, sticky="ew", **pad)

    ttk.Label(f_rgb, text="Zone (0-23) / End RGB:").grid(row=2, column=0, sticky="w", **pad)
    ttk.Spinbox(f_rgb, from_=0, to=23, textvariable=zone_idx_var, width=5).grid(row=2, column=1, sticky="w", **pad)
    ttk.Entry(f_rgb, textvariable=grad_c2_var, width=10).grid(row=2, column=2, **pad)
    ttk.Button(f_rgb, text="Set Single Zone", command=lambda: with_dev(
        lambda d: d.set_single_zone(zone_idx_var.get(), parse_hex_color(rgb_col_var.get()))
    )).grid(row=2, column=3, **pad)
    ttk.Button(f_rgb, text="Apply 24-Zone Gradient", command=lambda: with_dev(
        lambda d: d.set_24_zones_stream([
            tuple(int(c1 + (c2 - c1) * i / 23) for c1, c2 in zip(parse_hex_color(rgb_col_var.get()), parse_hex_color(grad_c2_var.get())))
            for i in range(24)
        ])
    )).grid(row=2, column=4, columnspan=2, sticky="ew", **pad)

    # 2. Keep-Awake Frame (Mouse Move + Demo + NumLock Flash)
    f_ka = ttk.LabelFrame(root, text="Keep-Awake: Auto Mouse Move (Jiggler + Demo) & Auto Num Lock Flash")
    f_ka.pack(fill="x", padx=10, pady=6)

    ttk.Checkbutton(f_ka, text="Enable Auto Mouse Move (Fn+M)", variable=m_en_var).grid(row=0, column=0, columnspan=2, sticky="w", **pad)
    ttk.Checkbutton(f_ka, text="Run Mouse Move Demo on Startup", variable=m_boot_var).grid(row=0, column=2, columnspan=3, sticky="w", **pad)

    ttk.Label(f_ka, text="Mouse Interval (s):").grid(row=1, column=0, sticky="w", **pad)
    ttk.Spinbox(f_ka, from_=1, to=3600, textvariable=m_int_var, width=7).grid(row=1, column=1, **pad)
    ttk.Label(f_ka, text="Range (1-1000 px):").grid(row=1, column=2, **pad)
    ttk.Spinbox(f_ka, from_=1, to=1000, textvariable=m_step_var, width=6).grid(row=1, column=3, **pad)
    ttk.Label(f_ka, text="LED Zone & Color:").grid(row=1, column=4, **pad)
    zf1 = ttk.Frame(f_ka)
    zf1.grid(row=1, column=5, **pad)
    ttk.Spinbox(zf1, from_=0, to=23, textvariable=m_zone_var, width=4).pack(side="left")
    ttk.Entry(zf1, textvariable=m_col_var, width=8).pack(side="left", padx=4)

    ttk.Checkbutton(f_ka, text="Enable Auto Num Lock Double-Tap + LED Flash (Fn+N)", variable=n_en_var).grid(row=2, column=0, columnspan=4, sticky="w", **pad)
    ttk.Label(f_ka, text="NumLock Interval (s):").grid(row=3, column=0, sticky="w", **pad)
    ttk.Spinbox(f_ka, from_=1, to=3600, textvariable=n_int_var, width=7).grid(row=3, column=1, **pad)
    ttk.Label(f_ka, text="Flash Zone & Color:").grid(row=3, column=4, **pad)
    zf2 = ttk.Frame(f_ka)
    zf2.grid(row=3, column=5, **pad)
    ttk.Spinbox(zf2, from_=0, to=23, textvariable=n_zone_var, width=4).pack(side="left")
    ttk.Entry(zf2, textvariable=n_col_var, width=8).pack(side="left", padx=4)

    def apply_ka(save=False):
        def _do(d):
            d.set_keepawake({
                "mouse_en": m_en_var.get(),
                "boot_demo": m_boot_var.get(),
                "mouse_interval": m_int_var.get(),
                "mouse_step": m_step_var.get(),
                "mouse_zone": m_zone_var.get(),
                "mouse_color": parse_hex_color(m_col_var.get()),
                "numlock_en": n_en_var.get(),
                "numlock_interval": n_int_var.get(),
                "numlock_zone": n_zone_var.get(),
                "numlock_color": parse_hex_color(n_col_var.get()),
            }, save=save)
        with_dev(_do)
        refresh_all()

    bf_ka = ttk.Frame(f_ka)
    bf_ka.grid(row=4, column=0, columnspan=6, pady=6)
    ttk.Button(bf_ka, text="Apply Keep-Awake Settings", command=lambda: apply_ka(False)).pack(side="left", padx=4)
    ttk.Button(bf_ka, text="Run Mouse Demo Now (Fn+D)", command=lambda: with_dev(lambda d: d.trigger_keepawake(KA_TRIGGER_DEMO))).pack(side="left", padx=4)
    ttk.Button(bf_ka, text="Test Mouse Pulse", command=lambda: with_dev(lambda d: d.trigger_keepawake(KA_TRIGGER_MOUSE_PULSE))).pack(side="left", padx=4)
    ttk.Button(bf_ka, text="Test NumLock Flash", command=lambda: with_dev(lambda d: d.trigger_keepawake(KA_TRIGGER_NUMLOCK_PULSE))).pack(side="left", padx=4)

    # 3. Keymap Frame
    f_km = ttk.LabelFrame(root, text="Live Keymap Remapping")
    f_km.pack(fill="x", padx=10, pady=6)
    ttk.Label(f_km, text="Matrix Slot:").grid(row=0, column=0, **pad)
    slot_cb = ttk.Combobox(f_km, textvariable=km_slot_var, state="readonly", width=22)
    slot_cb.grid(row=0, column=1, **pad)
    ttk.Label(f_km, text="New Key:").grid(row=0, column=2, **pad)
    ttk.Combobox(f_km, textvariable=km_target_var, values=[k[0] for k in KEY_TABLE], state="readonly", width=16).grid(row=0, column=3, **pad)

    def do_remap():
        slot_num = int(km_slot_var.get().split(":")[0])
        mod, code = parse_key_name(km_target_var.get())
        with_dev(lambda d: d.write_key(slot_num, mod, code))
        refresh_all()

    ttk.Button(f_km, text="Remap Key", command=do_remap).grid(row=0, column=4, **pad)

    # 4. Bottom EEPROM Save / Reload / Typer Controls
    f_bot = ttk.Frame(root)
    f_bot.pack(fill="x", padx=10, pady=8)
    ttk.Button(f_bot, text="Refresh", command=refresh_all).pack(side="left", padx=3)
    ttk.Button(f_bot, text="Save to EEPROM (Fn+S)", command=lambda: (apply_ka(True), with_dev(lambda d: d.save_flash()), refresh_all())).pack(side="left", padx=3)
    ttk.Button(f_bot, text="Reload EEPROM (Fn+R)", command=lambda: (with_dev(lambda d: d.reload_eeprom()), refresh_all())).pack(side="left", padx=3)
    ttk.Button(f_bot, text="Type Config (Fn+P)", command=lambda: with_dev(lambda d: d.trigger_keepawake(KA_TRIGGER_TYPE_CONFIG))).pack(side="left", padx=3)
    ttk.Button(f_bot, text="Type Guide (Fn+H)", command=lambda: with_dev(lambda d: d.trigger_keepawake(KA_TRIGGER_TYPE_GUIDE))).pack(side="left", padx=3)
    ttk.Button(f_bot, text="Reset Defaults", command=lambda: (with_dev(lambda d: d.reset_defaults(False)), refresh_all())).pack(side="right", padx=3)

    ttk.Label(root, textvariable=status_var, relief="sunken", anchor="w").pack(fill="x", side="bottom", padx=6, pady=4)

    root.after(150, refresh_all)
    root.mainloop()


# ============================================================================
# Native GTK 4 GUI Fallback on Linux (works out-of-the-box without tk!)
# ============================================================================

def launch_gtk4_gui():
    import gi
    gi.require_version("Gtk", "4.0")
    from gi.repository import Gtk, GLib

    app = Gtk.Application(application_id="org.chimerakm7.gpl.configurator")

    def on_activate(application):
        win = Gtk.ApplicationWindow(application=application)
        win.set_title("Chimera KM7 GPLv3 Configurator (RGB • Mouse Keep-Awake • NumLock)")
        win.set_default_size(680, 580)

        vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        vbox.set_margin_top(12)
        vbox.set_margin_bottom(12)
        vbox.set_margin_start(14)
        vbox.set_margin_end(14)
        win.set_child(vbox)

        status_lbl = Gtk.Label(label="Connecting to Chimera KM7 (3402:0301)...", xalign=0)
        vbox.append(status_lbl)

        # RGB Section
        rgb_grid = Gtk.Grid(column_spacing=8, row_spacing=6)
        vbox.append(Gtk.Separator())
        vbox.append(Gtk.Label(label="24-Zone RGB Lighting", xalign=0))
        vbox.append(rgb_grid)

        mode_dd = Gtk.DropDown.new_from_strings(RGB_MODES)
        br_spin = Gtk.SpinButton.new_with_range(0, 4, 1)
        sp_spin = Gtk.SpinButton.new_with_range(0, 4, 1)
        col_ent = Gtk.Entry(text="00FFDC")

        rgb_grid.attach(Gtk.Label(label="Mode:"), 0, 0, 1, 1)
        rgb_grid.attach(mode_dd, 1, 0, 1, 1)
        rgb_grid.attach(Gtk.Label(label="Brightness:"), 2, 0, 1, 1)
        rgb_grid.attach(br_spin, 3, 0, 1, 1)
        rgb_grid.attach(Gtk.Label(label="Speed:"), 4, 0, 1, 1)
        rgb_grid.attach(sp_spin, 5, 0, 1, 1)
        rgb_grid.attach(Gtk.Label(label="Hex Color:"), 0, 1, 1, 1)
        rgb_grid.attach(col_ent, 1, 1, 2, 1)

        btn_rgb = Gtk.Button(label="Apply RGB")
        rgb_grid.attach(btn_rgb, 3, 1, 3, 1)

        # Keep-Awake Section
        vbox.append(Gtk.Separator())
        vbox.append(Gtk.Label(label="Keep-Awake: Mouse Move (Startup Demo + LED Change) & Num Lock Flash", xalign=0))
        ka_grid = Gtk.Grid(column_spacing=8, row_spacing=6)
        vbox.append(ka_grid)

        chk_mouse = Gtk.CheckButton(label="Auto Mouse Move (Fn+M)")
        chk_demo  = Gtk.CheckButton(label="Startup Mouse Demo")
        chk_num   = Gtk.CheckButton(label="Auto Num Lock Flash (Fn+N)")
        ka_grid.attach(chk_mouse, 0, 0, 2, 1)
        ka_grid.attach(chk_demo,  2, 0, 2, 1)
        ka_grid.attach(chk_num,   4, 0, 2, 1)

        m_int_sp  = Gtk.SpinButton.new_with_range(1, 3600, 1)
        m_stp_sp  = Gtk.SpinButton.new_with_range(1, 1000, 5)
        m_zon_sp  = Gtk.SpinButton.new_with_range(0, 23, 1)
        m_col_ent = Gtk.Entry(text="FF00B4")

        ka_grid.attach(Gtk.Label(label="Mouse Sec:"), 0, 1, 1, 1)
        ka_grid.attach(m_int_sp, 1, 1, 1, 1)
        ka_grid.attach(Gtk.Label(label="Range px:"), 2, 1, 1, 1)
        ka_grid.attach(m_stp_sp, 3, 1, 1, 1)
        ka_grid.attach(Gtk.Label(label="Mouse Zone/RGB:"), 4, 1, 1, 1)
        ka_grid.attach(m_zon_sp, 5, 1, 1, 1)
        ka_grid.attach(m_col_ent, 5, 2, 1, 1)

        n_int_sp  = Gtk.SpinButton.new_with_range(1, 3600, 1)
        n_zon_sp  = Gtk.SpinButton.new_with_range(0, 23, 1)
        n_col_ent = Gtk.Entry(text="FFAA00")

        ka_grid.attach(Gtk.Label(label="NumLock Sec:"), 0, 2, 1, 1)
        ka_grid.attach(n_int_sp, 1, 2, 1, 1)
        ka_grid.attach(Gtk.Label(label="NumLock Zone:"), 2, 2, 1, 1)
        ka_grid.attach(n_zon_sp, 3, 2, 1, 1)
        ka_grid.attach(Gtk.Label(label="NumLock RGB:"), 4, 2, 1, 1)
        ka_grid.attach(n_col_ent, 4, 3, 2, 1)

        btn_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        vbox.append(btn_box)
        btn_apply_ka = Gtk.Button(label="Apply Keep-Awake")
        btn_demo     = Gtk.Button(label="Run Mouse Demo Now")
        btn_mpulse   = Gtk.Button(label="Test Mouse Move")
        btn_npulse   = Gtk.Button(label="Test NumLock Flash")
        for b in (btn_apply_ka, btn_demo, btn_mpulse, btn_npulse):
            btn_box.append(b)

        vbox.append(Gtk.Separator())
        vbox.append(Gtk.Label(label="Live Keymap Remapping", xalign=0))
        km_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        vbox.append(km_box)
        km_slot_sp = Gtk.SpinButton.new_with_range(0, 125, 1)
        km_slot_sp.set_value(114)
        key_names  = [k[0] for k in KEY_TABLE]
        km_key_dd  = Gtk.DropDown.new_from_strings(key_names)
        btn_remap  = Gtk.Button(label="Remap Slot")
        km_box.append(Gtk.Label(label="Matrix Slot (0-125):"))
        km_box.append(km_slot_sp)
        km_box.append(Gtk.Label(label="New Key:"))
        km_box.append(km_key_dd)
        km_box.append(btn_remap)

        vbox.append(Gtk.Separator())
        bot_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        vbox.append(bot_box)
        btn_refresh = Gtk.Button(label="Refresh")
        btn_save    = Gtk.Button(label="Save EEPROM (Fn+S)")
        btn_reload  = Gtk.Button(label="Reload (Fn+R)")
        btn_tcfg    = Gtk.Button(label="Type Config (Fn+P)")
        btn_tgui    = Gtk.Button(label="Type Guide (Fn+H)")
        btn_reset   = Gtk.Button(label="Reset Defaults")
        for b in (btn_refresh, btn_save, btn_reload, btn_tcfg, btn_tgui, btn_reset):
            bot_box.append(b)

        def refresh(*_):
            try:
                with ChimeraDevice() as d:
                    info = d.get_info()
                    ka = d.get_keepawake()
                    mode_dd.set_selected(info["mode"])
                    br_spin.set_value(info["brightness"])
                    sp_spin.set_value(info["speed"])
                    col_ent.set_text(f"{info['color'][0]:02X}{info['color'][1]:02X}{info['color'][2]:02X}")

                    chk_mouse.set_active(ka["mouse_en"])
                    chk_demo.set_active(ka["boot_demo"])
                    chk_num.set_active(ka["numlock_en"])
                    m_int_sp.set_value(ka["mouse_interval"])
                    m_stp_sp.set_value(ka["mouse_step"])
                    m_zon_sp.set_value(ka["mouse_zone"])
                    mc = ka["mouse_color"]
                    m_col_ent.set_text(f"{mc[0]:02X}{mc[1]:02X}{mc[2]:02X}")

                    n_int_sp.set_value(ka["numlock_interval"])
                    n_zon_sp.set_value(ka["numlock_zone"])
                    nc = ka["numlock_color"]
                    n_col_ent.set_text(f"{nc[0]:02X}{nc[1]:02X}{nc[2]:02X}")

                    eep = "UNSAVED (Fn+S)" if info["dirty"] else f"SAVED (#{info['save_gen']})"
                    status_lbl.set_text(
                        f"Connected: {info['path']} | GPLv3 v{info['ver']} | EEPROM: {eep} | "
                        f"Mouse KA: {'ON (' + str(ka['mouse_cd']) + 's)' if ka['mouse_en'] else 'off'} | "
                        f"NumLock KA: {'ON (' + str(ka['numlock_cd']) + 's)' if ka['numlock_en'] else 'off'}"
                    )
            except Exception as e:
                status_lbl.set_text(f"Error: {e}")
            return True

        def on_apply_rgb(*_):
            try:
                with ChimeraDevice() as d:
                    d.set_rgb_mode(
                        int(mode_dd.get_selected()),
                        int(br_spin.get_value()),
                        int(sp_spin.get_value()),
                        parse_hex_color(col_ent.get_text()),
                    )
                refresh()
            except Exception as e:
                status_lbl.set_text(f"Error: {e}")

        def push_ka(save=False):
            try:
                with ChimeraDevice() as d:
                    d.set_keepawake({
                        "mouse_en": chk_mouse.get_active(),
                        "boot_demo": chk_demo.get_active(),
                        "mouse_interval": int(m_int_sp.get_value()),
                        "mouse_step": int(m_stp_sp.get_value()),
                        "mouse_zone": int(m_zon_sp.get_value()),
                        "mouse_color": parse_hex_color(m_col_ent.get_text()),
                        "numlock_en": chk_num.get_active(),
                        "numlock_interval": int(n_int_sp.get_value()),
                        "numlock_zone": int(n_zon_sp.get_value()),
                        "numlock_color": parse_hex_color(n_col_ent.get_text()),
                    }, save=save)
                refresh()
            except Exception as e:
                status_lbl.set_text(f"Error: {e}")

        def with_gtk_dev(fn, do_refresh=False):
            try:
                with ChimeraDevice() as d:
                    fn(d)
                if do_refresh:
                    refresh()
            except Exception as e:
                status_lbl.set_text(f"Error: {e}")

        def on_remap(*_):
            slot_num = int(km_slot_sp.get_value())
            kname = key_names[int(km_key_dd.get_selected())]
            mod, code = parse_key_name(kname)
            with_gtk_dev(lambda d: d.write_key(slot_num, mod, code), do_refresh=True)

        btn_rgb.connect("clicked", on_apply_rgb)
        btn_apply_ka.connect("clicked", lambda *_: push_ka(False))
        btn_demo.connect("clicked", lambda *_: with_gtk_dev(lambda d: d.trigger_keepawake(KA_TRIGGER_DEMO)))
        btn_mpulse.connect("clicked", lambda *_: with_gtk_dev(lambda d: d.trigger_keepawake(KA_TRIGGER_MOUSE_PULSE)))
        btn_npulse.connect("clicked", lambda *_: with_gtk_dev(lambda d: d.trigger_keepawake(KA_TRIGGER_NUMLOCK_PULSE)))
        btn_remap.connect("clicked", on_remap)
        btn_refresh.connect("clicked", refresh)
        btn_save.connect("clicked", lambda *_: (push_ka(True), with_gtk_dev(lambda d: d.save_flash(), do_refresh=True)))
        btn_reload.connect("clicked", lambda *_: with_gtk_dev(lambda d: d.reload_eeprom(), do_refresh=True))
        btn_tcfg.connect("clicked", lambda *_: with_gtk_dev(lambda d: d.trigger_keepawake(KA_TRIGGER_TYPE_CONFIG)))
        btn_tgui.connect("clicked", lambda *_: with_gtk_dev(lambda d: d.trigger_keepawake(KA_TRIGGER_TYPE_GUIDE)))
        btn_reset.connect("clicked", lambda *_: with_gtk_dev(lambda d: d.reset_defaults(False), do_refresh=True))

        refresh()
        GLib.timeout_add_seconds(2, refresh)
        win.present()

    app.connect("activate", on_activate)
    app.run(None)


def _find_sinowisp(root_dir: str):
    import shutil
    cand = os.path.join(os.path.dirname(root_dir), "bin", "sinowisp")
    if os.path.isfile(cand) and os.access(cand, os.X_OK):
        return cand
    return shutil.which("sinowisp")


def launch_web_server(port: int = 8765):
    import http.server
    import json
    import subprocess
    import tempfile
    import webbrowser
    root_dir = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    sinowisp_bin = _find_sinowisp(root_dir)

    class BridgeHandler(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *a, **kw):
            super().__init__(*a, directory=root_dir, **kw)

        def _send_json(self, status: int, obj: dict):
            raw = json.dumps(obj).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

        def do_GET(self):
            if self.path.startswith("/api/bridge"):
                rel_fw = "releases/chimera_km7_gpl_isp.bin"
                bld_fw = "build/chimera_km7_gpl_isp.bin"
                fw_rel = bld_fw if os.path.isfile(os.path.join(root_dir, bld_fw)) else (
                    rel_fw if os.path.isfile(os.path.join(root_dir, rel_fw)) else ""
                )
                self._send_json(200, {
                    "ok": True,
                    "platform": sys.platform,
                    "has_sinowisp": bool(sinowisp_bin),
                    "sinowisp": sinowisp_bin or "",
                    "default_fw": fw_rel,
                })
                return
            super().do_GET()

        def do_POST(self):
            if self.path == "/api/isp/backup":
                if not sinowisp_bin:
                    self._send_json(500, {"ok": False, "error": "sinowisp binary not found in PATH or ../bin/sinowisp"})
                    return
                with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as tf:
                    tmp_out = tf.name
                try:
                    proc = subprocess.run(
                        [sinowisp_bin, "read", "--format", "bin", "--platform", "sh68f881",
                         "--vendor_id", "0x3402", "--product_id", "0x0301",
                         "--isp_iface_num", "1", "--isp_report_id", "5", tmp_out],
                        capture_output=True, text=True, timeout=45,
                    )
                    if proc.returncode != 0 or not os.path.isfile(tmp_out):
                        self._send_json(500, {"ok": False, "error": (proc.stderr or proc.stdout).strip()})
                        return
                    data = open(tmp_out, "rb").read()
                    self.send_response(200)
                    self.send_header("Content-Type", "application/octet-stream")
                    self.send_header("Content-Length", str(len(data)))
                    self.send_header("Content-Disposition", 'attachment; filename="chimera_km7_backup_28k.bin"')
                    self.end_headers()
                    self.wfile.write(data)
                finally:
                    if os.path.exists(tmp_out):
                        os.unlink(tmp_out)
                return

            if self.path == "/api/isp/flash":
                if not sinowisp_bin:
                    self._send_json(500, {"ok": False, "error": "sinowisp binary not found in PATH or ../bin/sinowisp"})
                    return
                clen = int(self.headers.get("Content-Length", "0"))
                fw = self.rfile.read(clen)
                if len(fw) != 0x7000:
                    self._send_json(400, {"ok": False, "error": f"Firmware must be exactly 28672 bytes (got {len(fw)})"})
                    return
                if fw[0] != 0x02:
                    self._send_json(400, {"ok": False, "error": f"Byte 0x0000 must be LJMP (0x02), got 0x{fw[0]:02X}"})
                    return
                if any(b != 0 for b in fw[0x6FFB:0x6FFE]):
                    self._send_json(400, {"ok": False, "error": "Bytes 0x6FFB..0x6FFD must be 0x00 in ISP format image"})
                    return
                with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as tf:
                    tf.write(fw)
                    tmp_in = tf.name
                try:
                    proc = subprocess.run(
                        [sinowisp_bin, "write", "--force", "--platform", "sh68f881",
                         "--vendor_id", "0x3402", "--product_id", "0x0301",
                         "--isp_iface_num", "1", "--isp_report_id", "5", tmp_in],
                        capture_output=True, text=True, timeout=60,
                    )
                    log_txt = ((proc.stdout or "") + "\n" + (proc.stderr or "")).strip()
                    if proc.returncode != 0:
                        self._send_json(500, {"ok": False, "error": log_txt})
                        return
                    self._send_json(200, {"ok": True, "log": log_txt})
                finally:
                    if os.path.exists(tmp_in):
                        os.unlink(tmp_in)
                return

            self._send_json(404, {"ok": False, "error": "Unknown endpoint"})

    url = f"http://127.0.0.1:{port}/readme.html"
    with http.server.ThreadingHTTPServer(("127.0.0.1", port), BridgeHandler) as srv:
        print(f"Serving Chimera KM7 WebHID Studio & Local ISP Bridge at: {url}")
        print(f"Local ISP Flash Bridge: {'ENABLED (' + sinowisp_bin + ')' if sinowisp_bin else 'WebHID-only'}")
        print("Open this URL in Chrome / Chromium / Edge (Ctrl+C to stop).")
        try:
            webbrowser.open(url)
        except Exception:
            pass
        try:
            srv.serve_forever()
        except KeyboardInterrupt:
            print("\nStopped local WebHID server.")


def main():
    if "--web" in sys.argv:
        port = 8765
        idx = sys.argv.index("--web")
        if idx + 1 < len(sys.argv) and sys.argv[idx + 1].isdigit():
            port = int(sys.argv[idx + 1])
        launch_web_server(port)
        return

    if "--cli" in sys.argv:
        idx = sys.argv.index("--cli")
        cli_argv = sys.argv[idx + 1:]
        p = argparse.ArgumentParser(prog="chimera_km7_ui.py --cli")
        p.add_argument("action", choices=["info", "demo", "pulse-mouse", "pulse-numlock", "type-config", "type-guide", "set", "save", "reload", "reset"])
        p.add_argument("--mouse", choices=["on", "off"])
        p.add_argument("--boot-demo", choices=["on", "off"])
        p.add_argument("--mouse-interval", type=int)
        p.add_argument("--mouse-step", type=int)
        p.add_argument("--mouse-zone", type=int)
        p.add_argument("--mouse-color")
        p.add_argument("--numlock", choices=["on", "off"])
        p.add_argument("--numlock-interval", type=int)
        p.add_argument("--numlock-zone", type=int)
        p.add_argument("--numlock-color")
        p.add_argument("--rgb-mode", choices=RGB_MODES)
        p.add_argument("--rgb-color")
        p.add_argument("--brightness", type=int)
        p.add_argument("--speed", type=int)
        p.add_argument("--save", action="store_true")
        run_cli(p.parse_args(cli_argv))
        return

    has_tk = False
    try:
        import tkinter  # noqa: F401
        has_tk = True
    except ImportError:
        has_tk = False

    try:
        if has_tk:
            launch_tkinter_gui()
        else:
            launch_gtk4_gui()
    except KeyboardInterrupt:
        pass

if __name__ == "__main__":
    main()
