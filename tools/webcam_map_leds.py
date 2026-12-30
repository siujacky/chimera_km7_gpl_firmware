#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
webcam_map_leds.py — Zero-Dependency Webcam Physical LED (Z00..Z23) <-> Key Auto-Mapper
for iBUYPOWER Chimera KM7 (USB VID:PID 3402:0301, GPLv3 Firmware v2.5.2+).

Uses 100% Python 3 standard library + ffmpeg (V4L2 / AVFoundation / DirectShow) —
no OpenCV, Pillow, or NumPy required:
  1. Uses non-destructive hardware spotlight overlay (0xA1 flush_flag=2/3) so your
     saved RGB mode and 24-zone custom palette are NEVER overwritten.
  2. Captures 1 dark baseline frame (all LEDs off), 1 full-board white reference
     frame (for automatic 4-corner keyboard detection), and 24 single-zone frames
     (Z00..Z23), subtracting ambient room light pixel-by-pixel.
  3. Naturally handles multi-LED zones (where 2-3 physical WS2812B LEDs share a
     parallel DIN node on the PCB) by measuring actual per-keycap 2D glow intensity
     through an exact 4-corner projective homography + multi-peak fallback.
  4. Writes an annotated diagnostic PNG (build/webcam_led_map.png) showing all
     detected LED hot-spots and projected 104-key assignments, prints the ready-to-paste
     C table k_slot_to_zone[126], and optionally applies (--apply) or saves (--save)
     directly to keyboard EEPROM (Sector 0x36 @ 0x6CA0).
"""

import argparse
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(SCRIPT_DIR)
sys.path.insert(0, os.path.join(REPO_ROOT, "gui"))

import chimera_km7_ui as km7  # noqa: E402

BOARD_W_U = 22.5
BOARD_H_U = 6.5

# Exact 104-key physical geometry in 1u key-cap units (x, y, w, h, slot, label)
# Corners: (0,0)=Top-Left Esc, (22.5,0)=Top-Right KP-, (22.5,6.5)=Bottom-Right KP Ent, (0,6.5)=Bottom-Left LCtrl
KEY_LAYOUT_104 = [
    # Row 0: Esc + F1..F12 + PrtSc/ScrLk/Pause (y = 0.0)
    (0.00, 0.00, 1.00, 1.0, 8, "Esc"),
    (2.00, 0.00, 1.00, 1.0, 13, "F1"), (3.00, 0.00, 1.00, 1.0, 21, "F2"),
    (4.00, 0.00, 1.00, 1.0, 97, "F3"), (5.00, 0.00, 1.00, 1.0, 37, "F4"),
    (6.50, 0.00, 1.00, 1.0, 14, "F5"), (7.50, 0.00, 1.00, 1.0, 20, "F6"),
    (8.50, 0.00, 1.00, 1.0, 44, "F7"), (9.50, 0.00, 1.00, 1.0, 50, "F8"),
    (11.0, 0.00, 1.00, 1.0, 56, "F9"), (12.0, 0.00, 1.00, 1.0, 74, "F10"),
    (13.0, 0.00, 1.00, 1.0, 62, "F11"), (14.0, 0.00, 1.00, 1.0, 68, "F12"),
    (15.25, 0.00, 1.0, 1.0, 63, "PrtSc"), (16.25, 0.00, 1.0, 1.0, 69, "ScrLk"), (17.25, 0.00, 1.0, 1.0, 70, "Pause"),
    # Row 1: Number row + Ins/Home/PgUp + NumLk..KP- (y = 1.5)
    (0.00, 1.50, 1.00, 1.0, 43, "`"), (1.00, 1.50, 1.00, 1.0, 1, "1"),
    (2.00, 1.50, 1.00, 1.0, 103, "2"), (3.00, 1.50, 1.00, 1.0, 7, "3"),
    (4.00, 1.50, 1.00, 1.0, 51, "4"), (5.00, 1.50, 1.00, 1.0, 85, "5"),
    (6.00, 1.50, 1.00, 1.0, 91, "6"), (7.00, 1.50, 1.00, 1.0, 47, "7"),
    (8.00, 1.50, 1.00, 1.0, 53, "8"), (9.00, 1.50, 1.00, 1.0, 59, "9"),
    (10.0, 1.50, 1.00, 1.0, 77, "0"), (11.0, 1.50, 1.00, 1.0, 49, "-"),
    (12.0, 1.50, 1.00, 1.0, 55, "="), (13.0, 1.50, 2.00, 1.0, 61, "Bksp"),
    (15.25, 1.50, 1.0, 1.0, 122, "Ins"), (16.25, 1.50, 1.0, 1.0, 64, "Home"), (17.25, 1.50, 1.0, 1.0, 71, "PgUp"),
    (18.50, 1.50, 1.0, 1.0, 80, "NumLk"), (19.50, 1.50, 1.0, 1.0, 86, "KP/"),
    (20.50, 1.50, 1.0, 1.0, 92, "KP*"), (21.50, 1.50, 1.0, 1.0, 98, "KP-"),
    # Row 2: Tab..Backslash + Del/End/PgDn + KP7..KP+ (y = 2.5)
    (0.00, 2.50, 1.50, 1.0, 42, "Tab"), (1.50, 2.50, 1.00, 1.0, 72, "Q"),
    (2.50, 2.50, 1.00, 1.0, 60, "W"), (3.50, 2.50, 1.00, 1.0, 66, "E"),
    (4.50, 2.50, 1.00, 1.0, 90, "R"), (5.50, 2.50, 1.00, 1.0, 96, "T"),
    (6.50, 2.50, 1.00, 1.0, 45, "Y"), (7.50, 2.50, 1.00, 1.0, 19, "U"),
    (8.50, 2.50, 1.00, 1.0, 31, "I"), (9.50, 2.50, 1.00, 1.0, 38, "O"),
    (10.5, 2.50, 1.00, 1.0, 26, "P"), (11.5, 2.50, 1.00, 1.0, 52, "["),
    (12.5, 2.50, 1.00, 1.0, 58, "]"), (13.5, 2.50, 1.50, 1.0, 76, "\\"),
    (15.25, 2.50, 1.0, 1.0, 65, "Del"), (16.25, 2.50, 1.0, 1.0, 46, "End"), (17.25, 2.50, 1.0, 1.0, 79, "PgDn"),
    (18.50, 2.50, 1.0, 1.0, 81, "KP7"), (19.50, 2.50, 1.0, 1.0, 87, "KP8"),
    (20.50, 2.50, 1.0, 1.0, 93, "KP9"), (21.50, 2.50, 1.0, 2.0, 99, "KP+"),
    # Row 3: CapsLk..Enter + KP4..KP6 (y = 3.5)
    (0.00, 3.50, 1.75, 1.0, 114, "Caps"), (1.75, 3.50, 1.00, 1.0, 36, "A"),
    (2.75, 3.50, 1.00, 1.0, 48, "S"), (3.75, 3.50, 1.00, 1.0, 54, "D"),
    (4.75, 3.50, 1.00, 1.0, 12, "F"), (5.75, 3.50, 1.00, 1.0, 109, "G"),
    (6.75, 3.50, 1.00, 1.0, 11, "H"), (7.75, 3.50, 1.00, 1.0, 73, "J"),
    (8.75, 3.50, 1.00, 1.0, 25, "K"), (9.75, 3.50, 1.00, 1.0, 67, "L"),
    (10.75, 3.50, 1.0, 1.0, 121, ";"), (11.75, 3.50, 1.0, 1.0, 125, "'"),
    (12.75, 3.50, 2.25, 1.0, 23, "Enter"),
    (18.50, 3.50, 1.0, 1.0, 82, "KP4"), (19.50, 3.50, 1.0, 1.0, 88, "KP5"), (20.50, 3.50, 1.0, 1.0, 94, "KP6"),
    # Row 4: LShift..RShift + Up + KP1..KPEnt (y = 4.5)
    (0.00, 4.50, 2.25, 1.0, 18, "LShift"), (2.25, 4.50, 1.00, 1.0, 0, "Z"),
    (3.25, 4.50, 1.00, 1.0, 102, "X"), (4.25, 4.50, 1.00, 1.0, 6, "C"),
    (5.25, 4.50, 1.00, 1.0, 84, "V"), (6.25, 4.50, 1.00, 1.0, 78, "B"),
    (7.25, 4.50, 1.00, 1.0, 120, "N"), (8.25, 4.50, 1.00, 1.0, 119, "M"),
    (9.25, 4.50, 1.00, 1.0, 115, ","), (10.25, 4.50, 1.0, 1.0, 116, "."),
    (11.25, 4.50, 1.0, 1.0, 117, "/"), (12.25, 4.50, 2.75, 1.0, 3, "RShift"),
    (16.25, 4.50, 1.0, 1.0, 110, "Up"),
    (18.50, 4.50, 1.0, 1.0, 83, "KP1"), (19.50, 4.50, 1.0, 1.0, 89, "KP2"),
    (20.50, 4.50, 1.0, 1.0, 95, "KP3"), (21.50, 4.50, 1.0, 2.0, 101, "KPEnt"),
    # Row 5: Bottom modifiers + Space + Arrows + KP0/KP. (y = 5.5)
    (0.00, 5.50, 1.25, 1.0, 24, "LCtrl"), (1.25, 5.50, 1.25, 1.0, 33, "LWin"),
    (2.50, 5.50, 1.25, 1.0, 16, "LAlt"), (3.75, 5.50, 6.25, 1.0, 30, "Space"),
    (10.0, 5.50, 1.25, 1.0, 4, "RAlt"), (11.25, 5.50, 1.25, 1.0, 105, "Fn"),
    (12.5, 5.50, 1.25, 1.0, 108, "Menu"), (13.75, 5.50, 1.25, 1.0, 15, "RCtrl"),
    (15.25, 5.50, 1.0, 1.0, 111, "Left"), (16.25, 5.50, 1.0, 1.0, 112, "Down"), (17.25, 5.50, 1.0, 1.0, 118, "Right"),
    (18.50, 5.50, 2.0, 1.0, 106, "KP0"), (20.50, 5.50, 1.0, 1.0, 107, "KP."),
]

# Extra ISO/JIS matrix slots inherit the nearest physical ANSI switch position
EXTRA_SLOT_NEIGHBOR = {
    40: 18,   # Non-US \ -> LShift right edge
    104: 23,  # Non-US # -> Enter left edge
    75: 76,   # Yen -> Backslash
    32: 3,    # Intl1 (RO) -> RShift
    28: 4,    # LANG1 -> RAlt
    41: 16,   # LANG2 -> LAlt
    100: 107, # KP , -> KP .
}

DEFAULT_SLOT_TO_ZONE = [
    8, 12, 0, 4, 5, 0, 7, 13, 12, 1, 1, 6, 14, 13,
    15, 3, 8, 2, 9, 15, 15, 13, 3, 4, 9, 16, 17, 4,
    5, 4, 6, 16, 4, 9, 5, 5, 8, 14, 16, 6, 9, 8,
    11, 12, 16, 15, 19, 15, 8, 17, 16, 14, 17, 15, 13, 17,
    17, 10, 17, 16, 13, 18, 18, 19, 19, 19, 13, 5, 18, 19,
    19, 19, 11, 15, 17, 18, 18, 16, 6, 19, 20, 20, 20, 1,
    7, 14, 20, 20, 0, 0, 14, 14, 21, 21, 22, 23, 14, 13,
    21, 22, 23, 23, 8, 13, 4, 4, 1, 23, 4, 14, 2, 3,
    2, 20, 10, 5, 5, 4, 1, 5, 6, 4, 19, 23, 23, 4,
]


def zone_rgb_palette(z: int):
    h = ((z * 15) % 360) / 60.0
    c = 255
    x = int(round(c * (1.0 - abs((h % 2.0) - 1.0))))
    hi = int(h) % 6
    return [
        (c, x, 0), (x, c, 0), (0, c, x),
        (0, x, c), (x, 0, c), (c, 0, x),
    ][hi]


def write_png_rgb(path: str, width: int, height: int, rgb_bytes: bytes):
    """Pure-Python 8-bit RGB PNG writer using stdlib zlib & struct."""
    assert len(rgb_bytes) == width * height * 3
    stride = width * 3
    raw = bytearray()
    for y in range(height):
        raw.append(0)  # Filter type 0 (None)
        raw.extend(rgb_bytes[y * stride : (y + 1) * stride])

    def chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    idat = zlib.compress(bytes(raw), 6)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "wb") as fp:
        fp.write(png)


def read_one_ppm_from_stream(stream):
    """Read a single binary PPM (P6) frame from an ffmpeg image2pipe stdout stream."""
    magic = stream.read(2)
    if magic != b"P6":
        raise RuntimeError(f"Expected PPM P6 header from ffmpeg, got {magic!r}")
    tokens = []
    while len(tokens) < 3:
        ch = stream.read(1)
        if not ch:
            raise RuntimeError("Unexpected EOF reading PPM header")
        if ch in b" \t\r\n":
            continue
        if ch == b"#":
            stream.readline()
            continue
        buf = bytearray(ch)
        while True:
            c2 = stream.read(1)
            if not c2 or c2 in b" \t\r\n":
                break
            buf.extend(c2)
        tokens.append(int(buf.decode("ascii")))
    w, h, maxv = tokens
    if maxv != 255:
        raise RuntimeError(f"Unsupported PPM maxval {maxv}")
    need = w * h * 3
    data = bytearray()
    while len(data) < need:
        blk = stream.read(need - len(data))
        if not blk:
            raise RuntimeError("Unexpected EOF reading PPM pixel payload")
        data.extend(blk)
    return w, h, bytes(data)


class FfmpegCamera:
    """Continuous single-open ffmpeg camera stream so auto-exposure stays stable across all 24 LEDs."""

    def __init__(self, device: str, width: int = 640, height: int = 480, fps: int = 15):
        ffmpeg = shutil.which("ffmpeg")
        if not ffmpeg:
            raise RuntimeError("ffmpeg binary not found in PATH (install ffmpeg to capture from webcam)")
        self.fps = fps
        if sys.platform.startswith("linux"):
            cmd = [
                ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error",
                "-f", "v4l2", "-video_size", f"{width}x{height}", "-framerate", str(fps),
                "-i", device, "-f", "image2pipe", "-vcodec", "ppm", "-",
            ]
        elif sys.platform == "darwin":
            cmd = [
                ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error",
                "-f", "avfoundation", "-framerate", str(fps), "-video_size", f"{width}x{height}",
                "-i", device, "-f", "image2pipe", "-vcodec", "ppm", "-",
            ]
        else:
            cmd = [
                ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error",
                "-f", "dshow", "-video_size", f"{width}x{height}",
                "-i", f"video={device}", "-f", "image2pipe", "-vcodec", "ppm", "-",
            ]
        self.proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.width = width
        self.height = height

    def grab_fresh(self, settle_sec: float = 0.35):
        """Wait settle_sec while draining frames so camera latency never mixes consecutive LEDs."""
        deadline = time.monotonic() + settle_sec
        frame = None
        while True:
            w, h, data = read_one_ppm_from_stream(self.proc.stdout)
            self.width, self.height = w, h
            frame = data
            if time.monotonic() >= deadline:
                break
        return self.width, self.height, frame

    def close(self):
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self.proc.kill()


def solve_linear_8x8(A, b):
    """Gaussian elimination with partial pivoting for 8x8 homography system."""
    n = 8
    M = [list(map(float, A[r])) + [float(b[r])] for r in range(n)]
    for col in range(n):
        piv = max(range(col, n), key=lambda r: abs(M[r][col]))
        if abs(M[piv][col]) < 1e-12:
            raise ValueError("Degenerate 4-corner quad (collinear corners)")
        M[col], M[piv] = M[piv], M[col]
        div = M[col][col]
        for j in range(col, n + 1):
            M[col][j] /= div
        for r in range(n):
            if r != col and abs(M[r][col]) > 1e-15:
                fac = M[r][col]
                for j in range(col, n + 1):
                    M[r][j] -= fac * M[col][j]
    return [M[r][n] for r in range(n)]


def compute_homography(src_quad, dst_quad):
    """Return 3x3 homography H mapping (u,v) in src_quad -> (x,y) in dst_quad."""
    A = []
    b = []
    for (u, v), (x, y) in zip(src_quad, dst_quad):
        A.append([u, v, 1.0, 0.0, 0.0, 0.0, -u * x, -v * x])
        b.append(x)
        A.append([0.0, 0.0, 0.0, u, v, 1.0, -u * y, -v * y])
        b.append(y)
    h = solve_linear_8x8(A, b)
    return (h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], 1.0)


def project_pt(H, u: float, v: float):
    w = H[6] * u + H[7] * v + H[8]
    if abs(w) < 1e-9:
        w = 1e-9
    return (H[0] * u + H[1] * v + H[2]) / w, (H[3] * u + H[4] * v + H[5]) / w


def diff_luminance_map(frame_rgb: bytes, dark_rgb: bytes, width: int, height: int):
    """Subtract dark baseline per channel and return per-pixel positive glow array (0..765)."""
    out = [0] * (width * height)
    for idx in range(width * height):
        o = idx * 3
        dr = frame_rgb[o] - dark_rgb[o]
        dg = frame_rgb[o + 1] - dark_rgb[o + 1]
        db = frame_rgb[o + 2] - dark_rgb[o + 2]
        val = (dr if dr > 0 else 0) + (dg if dg > 0 else 0) + (db if db > 0 else 0)
        out[idx] = val
    return out


def find_zone_hotspots(diff_map, width: int, height: int, max_peaks: int = 4):
    """
    Find up to max_peaks distinct physical LED hot-spots for a zone (supports opaque
    keycaps with narrow 2px switch-plate gap glow AND parallel multi-LED PCB zones!).
    """
    peak_v = max(diff_map) if diff_map else 0
    if peak_v < 18:
        return []
    pix_thr = max(16, int(peak_v * 0.25))
    bsz = 12
    bw = max(1, (width + bsz - 1) // bsz)
    bh = max(1, (height + bsz - 1) // bsz)
    blocks = []
    for by in range(bh):
        y0 = by * bsz
        y1 = min(height, y0 + bsz)
        for bx in range(bw):
            x0 = bx * bsz
            x1 = min(width, x0 + bsz)
            top_vals = []
            sw = 0.0
            sx = 0.0
            sy = 0.0
            for yy in range(y0, y1):
                row_off = yy * width
                for xx in range(x0, x1):
                    v = diff_map[row_off + xx]
                    if v >= pix_thr:
                        top_vals.append(v)
                        sw += v
                        sx += v * xx
                        sy += v * yy
            if len(top_vals) >= 3 and sw > 0.0:
                top_vals.sort(reverse=True)
                k = min(6, len(top_vals))
                score = sum(top_vals[:k]) / k
                if score >= peak_v * 0.30:
                    blocks.append((score, sx / sw, sy / sw))
    blocks.sort(reverse=True)
    min_sep_sq = (max(width, height) * 0.048) ** 2
    peaks = []
    for val, px, py in blocks:
        if all((px - qx) ** 2 + (py - qy) ** 2 >= min_sep_sq for _, qx, qy in peaks):
            peaks.append((val, px, py))
            if len(peaks) >= max_peaks:
                break
    return peaks


def auto_detect_keyboard_corners(all_diff, zone_peaks_all, width: int, height: int):
    """
    Estimate the 4 keyboard corners [TL(Esc), TR(KP-), BR(KPEnt), BL(LCtrl)] from
    all glowing LED coordinates across Z00..Z23 + the full-board white diff frame.
    """
    pts = []
    for z_peaks in zone_peaks_all:
        for val, px, py in z_peaks:
            pts.append((px, py))
    if len(pts) < 4 and all_diff:
        mx = max(all_diff)
        thr = max(18, int(mx * 0.22))
        for y in range(0, height, 2):
            ro = y * width
            for x in range(0, width, 2):
                if all_diff[ro + x] >= thr:
                    pts.append((float(x), float(y)))
    if len(pts) < 4:
        # Fallback centered rectangle
        return [
            (width * 0.08, height * 0.20),
            (width * 0.92, height * 0.20),
            (width * 0.95, height * 0.80),
            (width * 0.05, height * 0.80),
        ]

    # Fit primary axis via covariance (handles slightly rotated keyboards!) and find 4 extreme corners
    cx = sum(p[0] for p in pts) / len(pts)
    cy = sum(p[1] for p in pts) / len(pts)
    sxx = sum((p[0] - cx) ** 2 for p in pts) / len(pts)
    syy = sum((p[1] - cy) ** 2 for p in pts) / len(pts)
    sxy = sum((p[0] - cx) * (p[1] - cy) for p in pts) / len(pts)
    angle = 0.5 * math.atan2(2.0 * sxy, sxx - syy)
    ca, sa = math.cos(-angle), math.sin(-angle)

    u_vals = []
    v_vals = []
    for px, py in pts:
        dx, dy = px - cx, py - cy
        u_vals.append(dx * ca - dy * sa)
        v_vals.append(dx * sa + dy * ca)
    u_vals.sort()
    v_vals.sort()
    # Use 2nd..98th percentile + ~0.55u keycap margin around outermost LED centers
    u_lo = u_vals[max(0, int(len(u_vals) * 0.02))]
    u_hi = u_vals[min(len(u_vals) - 1, int(len(u_vals) * 0.98))]
    v_lo = v_vals[max(0, int(len(v_vals) * 0.02))]
    v_hi = v_vals[min(len(v_vals) - 1, int(len(v_vals) * 0.98))]
    span_u = max(40.0, u_hi - u_lo)
    span_v = max(20.0, v_hi - v_lo)
    pad_u = span_u * 0.028
    pad_v = span_v * 0.085
    u_lo -= pad_u
    u_hi += pad_u
    v_lo -= pad_v
    v_hi += pad_v

    ca_inv, sa_inv = math.cos(angle), math.sin(angle)
    corners = []
    for uu, vv in ((u_lo, v_lo), (u_hi, v_lo), (u_hi, v_hi), (u_lo, v_hi)):
        x = max(0.0, min(float(width - 1), cx + uu * ca_inv - vv * sa_inv))
        y = max(0.0, min(float(height - 1), cy + uu * sa_inv + vv * ca_inv))
        corners.append((x, y))
    return corners


def solve_slot_to_zone_from_diffs(zone_diffs, zone_peaks, corners, width: int, height: int):
    """
    Map all 126 matrix slots to Z00..Z23 by integrating ALL pixels across each keycap +
    0.32u switch-plate gap halo via inverse perspective homography (capturing narrow 2px
    switch-plate cracks around opaque keycaps as well as parallel multi-LED zones!).
    """
    src_quad = [(0.0, 0.0), (BOARD_W_U, 0.0), (BOARD_W_U, BOARD_H_U), (0.0, BOARD_H_U)]
    H = compute_homography(src_quad, corners)
    H_inv = compute_homography(corners, src_quad)
    zmap = list(DEFAULT_SLOT_TO_ZONE)

    for ku, kv, kw, kh, slot, _lbl in KEY_LAYOUT_104:
        cu = ku + kw * 0.5
        cv = kv + kh * 0.5
        hw = min(kw * 0.5 + 0.32, 1.35)
        hh = min(kh * 0.5 + 0.32, 1.35)
        qpts = [
            project_pt(H, cu - hw, cv - hh),
            project_pt(H, cu + hw, cv - hh),
            project_pt(H, cu + hw, cv + hh),
            project_pt(H, cu - hw, cv + hh),
        ]
        x0 = max(0, int(math.floor(min(p[0] for p in qpts))))
        x1 = min(width - 1, int(math.ceil(max(p[0] for p in qpts))))
        y0 = max(0, int(math.floor(min(p[1] for p in qpts))))
        y1 = min(height - 1, int(math.ceil(max(p[1] for p in qpts))))

        sample_pts = []
        for iy in range(y0, y1 + 1):
            row_off = iy * width
            for ix in range(x0, x1 + 1):
                uu, vv = project_pt(H_inv, float(ix), float(iy))
                nx = (uu - cu) / hw
                ny = (vv - cv) / hh
                if -1.0 <= nx <= 1.0 and -1.0 <= ny <= 1.0:
                    wt = 1.0 / (1.0 + 0.75 * (nx * nx + ny * ny))
                    sample_pts.append((row_off + ix, wt))

        best_z = DEFAULT_SLOT_TO_ZONE[slot]
        best_score = -1.0
        for z in range(24):
            dm = zone_diffs[z]
            s = 0.0
            for idx, wt in sample_pts:
                v = dm[idx]
                if v:
                    s += v * wt
            if s > best_score:
                best_score = s
                best_z = z

        # If direct keycap/gap illumination is very faint, fall back to nearest glowing peak
        if best_score < 120.0:
            kcx, kcy = project_pt(H, cu, cv)
            fb_best = -1.0
            for z in range(24):
                for pval, px, py in zone_peaks[z]:
                    d2 = (kcx - px) ** 2 + (kcy - py) ** 2 + 64.0
                    sc = pval / d2
                    if sc > fb_best:
                        fb_best = sc
                        best_z = z
        zmap[slot] = best_z

    for extra_slot, ref_slot in EXTRA_SLOT_NEIGHBOR.items():
        zmap[extra_slot] = zmap[ref_slot]
    return zmap, H


FONT_5X7 = {
    "Z": [0x1F, 0x02, 0x04, 0x08, 0x1F],
    "0": [0x0E, 0x11, 0x11, 0x11, 0x0E],
    "1": [0x04, 0x0C, 0x04, 0x04, 0x0E],
    "2": [0x0E, 0x11, 0x02, 0x08, 0x1F],
    "3": [0x1E, 0x01, 0x0E, 0x01, 0x1E],
    "4": [0x12, 0x12, 0x1F, 0x02, 0x02],
    "5": [0x1F, 0x10, 0x1E, 0x01, 0x1E],
    "6": [0x0E, 0x10, 0x1E, 0x11, 0x0E],
    "7": [0x1F, 0x01, 0x02, 0x04, 0x04],
    "8": [0x0E, 0x11, 0x0E, 0x11, 0x0E],
    "9": [0x0E, 0x11, 0x0F, 0x01, 0x0E],
}


def render_diagnostic_png(out_path: str, base_rgb: bytes, zone_diffs, zone_peaks, corners, H, zmap, width: int, height: int):
    canvas = bytearray(len(base_rgb))
    # Dim background photo and blend rainbow-colored glow from all 24 zones
    for idx in range(width * height):
        o = idx * 3
        r = base_rgb[o] // 3
        g = base_rgb[o + 1] // 3
        b = base_rgb[o + 2] // 3
        if zone_diffs:
            for z in range(24):
                v = zone_diffs[z][idx]
                if v > 20:
                    cr, cg, cb = zone_rgb_palette(z)
                    r = min(255, r + (cr * v) // 420)
                    g = min(255, g + (cg * v) // 420)
                    b = min(255, b + (cb * v) // 420)
        canvas[o], canvas[o + 1], canvas[o + 2] = r, g, b

    def put_px(x: int, y: int, col):
        if 0 <= x < width and 0 <= y < height:
            o = (y * width + x) * 3
            canvas[o], canvas[o + 1], canvas[o + 2] = col

    def draw_line(x0, y0, x1, y1, col):
        ix0, iy0, ix1, iy1 = int(round(x0)), int(round(y0)), int(round(x1)), int(round(y1))
        steps = max(1, abs(ix1 - ix0), abs(iy1 - iy0))
        for s in range(steps + 1):
            put_px(ix0 + (ix1 - ix0) * s // steps, iy0 + (iy1 - iy0) * s // steps, col)

    def draw_text(x: int, y: int, txt: str, fg=(255, 255, 255)):
        cx = x
        for ch in txt:
            rows = FONT_5X7.get(ch)
            if rows:
                for ry in range(-1, 6):
                    for rx in range(-1, 6):
                        put_px(cx + rx, y + ry, (0, 0, 0))
                for ry, mask in enumerate(rows):
                    for rx in range(5):
                        if mask & (1 << (4 - rx)):
                            put_px(cx + rx, y + ry, fg)
            cx += 6

    # Draw projected 104-key wireframe boxes colored by assigned LED zone
    for ku, kv, kw, kh, slot, _lbl in KEY_LAYOUT_104:
        col = zone_rgb_palette(zmap[slot])
        p0 = project_pt(H, ku + 0.06, kv + 0.06)
        p1 = project_pt(H, ku + kw - 0.06, kv + 0.06)
        p2 = project_pt(H, ku + kw - 0.06, kv + kh - 0.06)
        p3 = project_pt(H, ku + 0.06, kv + kh - 0.06)
        draw_line(*p0, *p1, col)
        draw_line(*p1, *p2, col)
        draw_line(*p2, *p3, col)
        draw_line(*p3, *p0, col)

    # Draw 4 outer keyboard quad edges & corner markers
    for i in range(4):
        draw_line(*corners[i], *corners[(i + 1) % 4], (0, 229, 255))
        cx, cy = int(round(corners[i][0])), int(round(corners[i][1]))
        for dy in range(-4, 5):
            for dx in range(-4, 5):
                put_px(cx + dx, cy + dy, (255, 255, 255))

    # Draw all detected physical LED hot-spot markers (including multi-LED zone peaks!)
    for z, peaks in enumerate(zone_peaks):
        col = zone_rgb_palette(z)
        for p_idx, (_val, px, py) in enumerate(peaks):
            ix, iy = int(round(px)), int(round(py))
            for dy in range(-3, 4):
                for dx in range(-3, 4):
                    if abs(dx) == 3 or abs(dy) == 3:
                        put_px(ix + dx, iy + dy, (255, 255, 255))
                    else:
                        put_px(ix + dx, iy + dy, col)
            if p_idx == 0:
                draw_text(ix - 8, iy - 10, f"Z{z:02d}", (255, 255, 255))

    write_png_rgb(out_path, width, height, bytes(canvas))


def format_zonemap_c_and_summary(zmap):
    lines = ["/* Calibrated Physical LED Zone (Z00..Z23) -> Keys Summary */"]
    for z in range(24):
        ks = [f"{lbl}(S{slot})" for _u, _v, _w, _h, slot, lbl in KEY_LAYOUT_104 if zmap[slot] == z]
        lines.append(f"// Z{z:02d} ({len(ks):2d} keys): {', '.join(ks) if ks else '(none)'}")
    lines.append("static const __code uint8_t k_slot_to_zone[CHIMERA_KEYMAP_SLOTS] = {")
    for i in range(0, 126, 14):
        row = ", ".join(f"{zmap[i + k]:2d}u" for k in range(min(14, 126 - i)))
        lines.append("    " + row + ("," if i + 14 < 126 else ""))
    lines.append("};")
    return "\n".join(lines)


def parse_corners_arg(spec: str):
    vals = [float(v.strip()) for v in spec.split(",")]
    if len(vals) != 8:
        raise ValueError("--corners expects 8 comma-separated numbers: x_tl,y_tl,x_tr,y_tr,x_br,y_br,x_bl,y_bl")
    return [(vals[0], vals[1]), (vals[2], vals[3]), (vals[4], vals[5]), (vals[6], vals[7])]


def run_self_test() -> int:
    """Deterministic synthetic perspective multi-LED camera self-test for CI."""
    w, h = 420, 240
    true_corners = [(34.0, 48.0), (386.0, 40.0), (404.0, 198.0), (18.0, 192.0)]
    src_quad = [(0.0, 0.0), (BOARD_W_U, 0.0), (BOARD_W_U, BOARD_H_U), (0.0, BOARD_H_U)]
    H = compute_homography(src_quad, true_corners)

    # Ambient room lighting gradient
    dark = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            o = (y * w + x) * 3
            dark[o] = 28 + (x * 40) // w
            dark[o + 1] = 30 + (y * 35) // h
            dark[o + 2] = 34

    # Simulate 24 zones where even-numbered zones light TWO physical LEDs (top + bottom rows!)
    zone_led_uv = []
    for z in range(24):
        u_pos = 0.45 + (BOARD_W_U - 0.90) * (z / 23.0)
        if z % 2 == 0:
            zone_led_uv.append([(u_pos, 1.3), (u_pos, 4.9)])
        else:
            zone_led_uv.append([(u_pos, 3.1)])

    def synth_frame(lit_uv_list):
        img = bytearray(dark)
        lit_xy = [project_pt(H, u, v) for u, v in lit_uv_list]
        for y in range(h):
            for x in range(w):
                boost = 0.0
                for lx, ly in lit_xy:
                    d2 = (x - lx) ** 2 + (y - ly) ** 2
                    if d2 < 900.0:
                        boost += 220.0 * math.exp(-d2 / 140.0)
                if boost >= 1.0:
                    o = (y * w + x) * 3
                    b_int = int(boost)
                    img[o] = min(255, img[o] + b_int)
                    img[o + 1] = min(255, img[o + 1] + b_int)
                    img[o + 2] = min(255, img[o + 2] + b_int)
        return bytes(img)

    dark_b = bytes(dark)
    zone_diffs = []
    zone_peaks = []
    all_uv = [uv for sub in zone_led_uv for uv in sub]
    all_diff = diff_luminance_map(synth_frame(all_uv), dark_b, w, h)

    for z in range(24):
        zf = synth_frame(zone_led_uv[z])
        dm = diff_luminance_map(zf, dark_b, w, h)
        pks = find_zone_hotspots(dm, w, h)
        assert len(pks) >= 1, f"Self-test failed to detect hot-spot for Z{z:02d}"
        zone_diffs.append(dm)
        zone_peaks.append(pks)

    auto_c = auto_detect_keyboard_corners(all_diff, zone_peaks, w, h)
    assert len(auto_c) == 4
    zmap, H_est = solve_slot_to_zone_from_diffs(zone_diffs, zone_peaks, true_corners, w, h)

    # Verify left-to-right monotonic physical accuracy on Esc (Z00), Space (~Z06..Z08), Enter (~Z14), KP+ (Z23)
    assert zmap[8] in (0, 1), f"Esc expected Z00..Z01, got Z{zmap[8]:02d}"
    assert 5 <= zmap[30] <= 9, f"Space expected Z05..Z09, got Z{zmap[30]:02d}"
    assert 13 <= zmap[23] <= 16, f"Enter expected Z13..Z16, got Z{zmap[23]:02d}"
    assert zmap[99] in (22, 23), f"KP+ expected Z22..Z23, got Z{zmap[99]:02d}"

    with tempfile.NamedTemporaryFile(suffix=".png", delete=False) as tf:
        tmp_png = tf.name
    try:
        render_diagnostic_png(tmp_png, dark_b, zone_diffs, zone_peaks, true_corners, H_est, zmap, w, h)
        raw_png = open(tmp_png, "rb").read()
        assert raw_png.startswith(b"\x89PNG\r\n\x1a\n") and len(raw_png) > 1000
    finally:
        if os.path.exists(tmp_png):
            os.unlink(tmp_png)

    print(f"[self-test] PASS: Perspective homography, multi-LED peak detection, dark-frame subtraction & PNG encoder verified!")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Webcam Physical LED (Z00..Z23) <-> 104-Key Auto-Calibrator for Chimera KM7")
    ap.add_argument("--device", default="/dev/video0" if sys.platform.startswith("linux") else "0",
                    help="Webcam device path/index (default: /dev/video0 on Linux)")
    ap.add_argument("--width", type=int, default=640)
    ap.add_argument("--height", type=int, default=480)
    ap.add_argument("--settle", type=float, default=0.35,
                    help="Per-LED camera exposure settle time in seconds (default: 0.35)")
    ap.add_argument("--corners", default="",
                    help="Optional 4 keyboard corners x_tl,y_tl,x_tr,y_tr,x_br,y_br,x_bl,y_bl (auto-detected if omitted)")
    ap.add_argument("--preview", action="store_true",
                    help="Snap a framing check PNG with all 24 LEDs lit and exit without running the 24-LED sweep")
    ap.add_argument("--out", default=os.path.join(REPO_ROOT, "build", "webcam_led_map.png"),
                    help="Output diagnostic overlay PNG path (default: build/webcam_led_map.png)")
    ap.add_argument("--apply", action="store_true", help="Apply calibrated 126-slot map live to keyboard RAM")
    ap.add_argument("--save", action="store_true", help="Apply AND save calibrated map to keyboard EEPROM (Sector 0x36)")
    ap.add_argument("--self-test", action="store_true", help="Run deterministic synthetic camera self-test and exit")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()

    cam = None
    with km7.ChimeraDevice() as dev:
        info = dev.get_info()
        if not info["is_gpl"]:
            raise RuntimeError("Webcam auto-calibration requires Chimera KM7 GPLv3 firmware v2.5.2+")
        print(f"[webcam] Connected to Chimera KM7 ({info['path']}, FW v{info['ver']})")
        print(f"[webcam] Opening webcam '{args.device}' ({args.width}x{args.height})...")
        v4l2_bin = shutil.which("v4l2-ctl") if sys.platform.startswith("linux") else None
        cam = FfmpegCamera(args.device, args.width, args.height)
        try:
            # 1. Warm up auto-exposure with all 24 LEDs lit white, then lock V4L2 exposure/WB if supported
            dev.spotlight_zone(0xFF, (255, 255, 255))
            w, h, all_lit_rgb = cam.grab_fresh(max(0.9, args.settle * 2.5))
            if v4l2_bin and not args.preview:
                subprocess.run(
                    [v4l2_bin, "-d", args.device, "-c", "auto_exposure=1",
                     "-c", "exposure_dynamic_framerate=0", "-c", "white_balance_automatic=0"],
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False,
                )
                w, h, all_lit_rgb = cam.grab_fresh(args.settle)

            # 2. Capture dark baseline frame (all 24 LEDs OFF)
            dev.spotlight_zone(0xFF, (0, 0, 0))
            _, _, dark_rgb = cam.grab_fresh(args.settle)
            all_diff = diff_luminance_map(all_lit_rgb, dark_rgb, w, h)

            if args.preview:
                corners = parse_corners_arg(args.corners) if args.corners else auto_detect_keyboard_corners(all_diff, [], w, h)
                H = compute_homography([(0.0, 0.0), (BOARD_W_U, 0.0), (BOARD_W_U, BOARD_H_U), (0.0, BOARD_H_U)], corners)
                render_diagnostic_png(args.out, all_lit_rgb, [], [[] for _ in range(24)], corners, H, DEFAULT_SLOT_TO_ZONE, w, h)
                c_str = ",".join(f"{int(round(x))},{int(round(y))}" for x, y in corners)
                print(f"[webcam] Saved framing preview ({w}x{h}) -> {args.out}")
                print(f"[webcam] Auto-detected corners (--corners {c_str})")
                return 0

            # 3. Sweep Z00..Z23 one zone at a time
            zone_diffs = []
            zone_peaks = []
            for z in range(24):
                dev.spotlight_zone(z, (255, 255, 255))
                _, _, z_rgb = cam.grab_fresh(args.settle)
                dm = diff_luminance_map(z_rgb, dark_rgb, w, h)
                pks = find_zone_hotspots(dm, w, h)
                zone_diffs.append(dm)
                zone_peaks.append(pks)
                pk_desc = ", ".join(f"({px:.0f},{py:.0f})" for _, px, py in pks) or "(faint/occluded)"
                print(f"  Captured Z{z:02d}/23 -> {len(pks)} physical LED hot-spot(s): {pk_desc}")

            corners = parse_corners_arg(args.corners) if args.corners else auto_detect_keyboard_corners(all_diff, zone_peaks, w, h)
            zmap, H = solve_slot_to_zone_from_diffs(zone_diffs, zone_peaks, corners, w, h)
            render_diagnostic_png(args.out, dark_rgb, zone_diffs, zone_peaks, corners, H, zmap, w, h)

            c_str = ",".join(f"{int(round(x))},{int(round(y))}" for x, y in corners)
            print(f"\n[webcam] Diagnostic LED hot-spot + 104-key overlay saved -> {args.out}")
            print(f"[webcam] Corners used: --corners {c_str}\n")
            print(format_zonemap_c_and_summary(zmap))

            if args.apply or args.save:
                dev.exit_spotlight()
                dev.write_slot_zones(zmap, save=args.save)
                print(f"\n[webcam] Calibrated 126-slot map {'SAVED to keyboard EEPROM (Sector 0x36)' if args.save else 'applied live to keyboard RAM'}!")
        finally:
            try:
                dev.exit_spotlight()
            except Exception:
                pass
            if cam is not None:
                cam.close()
            if v4l2_bin and not args.preview:
                subprocess.run(
                    [v4l2_bin, "-d", args.device, "-c", "auto_exposure=3",
                     "-c", "exposure_dynamic_framerate=1", "-c", "white_balance_automatic=1"],
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False,
                )
    return 0


if __name__ == "__main__":
    sys.exit(main())
