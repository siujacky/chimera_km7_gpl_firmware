#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Embeds the verified 28,672-byte SH68F903A ISP firmware image (base64 + SHA-256)
directly into readme.html and writes releases/chimera_km7_webhid_studio.html so
users can download ONE single HTML file from GitHub Releases (or open GitHub Pages)
and flash/configure via WebHID in Chrome/Edge with zero installation.
"""
import base64
import hashlib
import os
import re
import shutil
import sys

BEGIN_MARK = "/* __BEGIN_EMBEDDED_FW__ */"
END_MARK   = "/* __END_EMBEDDED_FW__ */"

def main():
    if len(sys.argv) < 4:
        print("Usage: embed_firmware_html.py <isp.bin> <isp.hex> <readme.html>", file=sys.stderr)
        sys.exit(1)

    bin_path, hex_path, html_path = sys.argv[1:4]
    fw = open(bin_path, "rb").read()
    if len(fw) != 0x7000 or fw[0] != 0x02:
        raise RuntimeError(f"Invalid ISP firmware image {bin_path} ({len(fw)} B)")

    sha256 = hashlib.sha256(fw).hexdigest()
    b64 = base64.b64encode(fw).decode("ascii")
    # Wrap base64 neatly at 100 chars per line (comma-separated JS array literal!)
    wrapped = ",\n".join(f'  "{b64[i:i+100]}"' for i in range(0, len(b64), 100))

    root_dir = os.path.dirname(os.path.abspath(html_path))
    proto_txt = open(os.path.join(root_dir, "firmware", "protocol.h"), "r", encoding="utf-8").read()
    vmaj = re.search(r"#define\s+CHIMERA_FW_VER_MAJOR\s+(\d+)u?", proto_txt).group(1)
    vmin = re.search(r"#define\s+CHIMERA_FW_VER_MINOR\s+(\d+)u?", proto_txt).group(1)
    vpat = re.search(r"#define\s+CHIMERA_FW_VER_PATCH\s+(\d+)u?", proto_txt).group(1)
    fw_ver = f"{vmaj}.{vmin}.{vpat}"

    replacement = (
        f"{BEGIN_MARK}\n"
        f'const EMBEDDED_FW_VER = "{fw_ver}";\n'
        f'const EMBEDDED_FW_SHA256 = "{sha256}";\n'
        f"const EMBEDDED_FW_B64 = [\n{wrapped}\n].join(\"\");\n"
        f"{END_MARK}"
    )

    html = open(html_path, "r", encoding="utf-8").read()
    pattern = re.compile(re.escape(BEGIN_MARK) + r".*?" + re.escape(END_MARK), re.S)
    if not pattern.search(html):
        raise RuntimeError(f"Markers {BEGIN_MARK} .. {END_MARK} not found in {html_path}")

    new_html = pattern.sub(lambda _: replacement, html, count=1)
    open(html_path, "w", encoding="utf-8").write(new_html)

    rel_dir = os.path.join(root_dir, "releases")
    os.makedirs(rel_dir, exist_ok=True)
    shutil.copyfile(bin_path, os.path.join(rel_dir, "chimera_km7_gpl_isp.bin"))
    shutil.copyfile(hex_path, os.path.join(rel_dir, "chimera_km7_gpl_isp.hex"))
    shutil.copyfile(html_path, os.path.join(rel_dir, "chimera_km7_webhid_studio.html"))
    print(f"[embed] Embedded {len(fw)} B firmware (SHA256 {sha256[:16]}...) into {html_path} and releases/chimera_km7_webhid_studio.html")

if __name__ == "__main__":
    main()
