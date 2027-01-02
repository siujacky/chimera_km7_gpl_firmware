#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Clone (if needed), patch, and compile upstream OpenRGB 1.1 with native
# iBUYPOWER / HYTE Chimera KM7 (0x3402:0x0301) HID support.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PATCH_FILE="$(ls "${SCRIPT_DIR}"/0001-*.patch | head -n 1)"
OPENRGB_DIR="${1:-${SCRIPT_DIR}/../../openrgb_src}"
OPENRGB_TAG="${OPENRGB_TAG:-release_1.1}"

if [ ! -d "${OPENRGB_DIR}/.git" ]; then
    echo "==> Cloning upstream OpenRGB (${OPENRGB_TAG}) into ${OPENRGB_DIR}..."
    git clone --branch "${OPENRGB_TAG}" --depth 1 \
        https://gitlab.com/CalcProgrammer1/OpenRGB.git "${OPENRGB_DIR}"
fi

cd "${OPENRGB_DIR}"
if ! grep -q "HYTE_CHIMERA_KM7_PID" Controllers/HYTEKeyboardController/HYTEKeyboardControllerDetect.cpp; then
    echo "==> Applying ${PATCH_FILE}..."
    git apply "${PATCH_FILE}"
else
    echo "==> Chimera KM7 patch already applied in ${OPENRGB_DIR}."
fi

mkdir -p build
cd build

QMAKE_BIN="${QMAKE_BIN:-qmake6}"
if ! command -v "${QMAKE_BIN}" >/dev/null 2>&1; then
    QMAKE_BIN="qmake"
fi

EXTRA_QMAKE_ARGS=()
if ! command -v lrelease >/dev/null 2>&1 && [ ! -x /usr/lib/qt6/bin/lrelease ]; then
    EXTRA_QMAKE_ARGS=(-after "CONFIG-=lrelease" "CONFIG-=embed_translations" "TRANSLATIONS=")
fi

echo "==> Configuring with ${QMAKE_BIN}..."
"${QMAKE_BIN}" ../OpenRGB.pro "${EXTRA_QMAKE_ARGS[@]}"

echo "==> Building OpenRGB ($(nproc) threads)..."
make -j"$(nproc)"

echo "==> Done! Patched binary: ${OPENRGB_DIR}/build/openrgb"
