#!/usr/bin/env bash
# Build script for dynamically linked Alpine 3.25 ARMv7 (musl hard-float)
# desktop GUIs and optional extra utilities.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
TOOLS_DIR="${REPO_DIR}/tools"
SDK_DIR="${REPO_DIR}/sources/alpine-xorg-sdk"
BIN_OUT="${REPO_DIR}/rootfs-overlay/usr/share/alpine/bin"
EXTRAS_OUT="${REPO_DIR}/rootfs-overlay/usr/share/alpine/extras"

if [ ! -f "${SDK_DIR}/usr/lib/libc.so" ] || [ "$(cat "${SDK_DIR}/.sdk-version" 2>/dev/null || true)" != "v3.25" ]; then
    "${REPO_DIR}/tools/xf86-video-vita/build_vita_drv.sh" "${REPO_DIR}/rootfs-overlay/usr/share/alpine/vita_drv.so"
fi

CC_BIN="${CROSS_COMPILE:-arm-linux-gnueabihf-}gcc"
STRIP_BIN="${CROSS_COMPILE:-arm-linux-gnueabihf-}strip"
if ! command -v "${CC_BIN}" >/dev/null 2>&1; then
    CC_BIN="arm-linux-gcc"
    STRIP_BIN="arm-linux-strip"
fi

GCC_INC="$("${CC_BIN}" -print-file-name=include)"
LIBGCC_A="$("${CC_BIN}" -print-libgcc-file-name)"

mkdir -p "${BIN_OUT}" "${EXTRAS_OUT}"

CFLAGS=(
    -march=armv7-a -mfpu=neon -mfloat-abi=hard -mno-unaligned-access
    -O2 -Wall -Wextra -Wno-unused-parameter -std=gnu99 -D_FILE_OFFSET_BITS=64
    -fPIE -pie -nostdinc -nostdlib -fno-stack-protector
    -Wl,--dynamic-linker,/lib/ld-musl-armhf.so.1
    -isystem "${SDK_DIR}/usr/include"
    -isystem "${GCC_INC}"
)

LDFLAGS=(
    -L"${SDK_DIR}/lib"
    -L"${SDK_DIR}/usr/lib"
)

CRT_PRE=(
    "${SDK_DIR}/usr/lib/Scrt1.o"
    "${SDK_DIR}/usr/lib/crti.o"
)

CRT_POST=(
    -lm -lc "${LIBGCC_A}"
    "${SDK_DIR}/usr/lib/crtn.o"
)

echo "=== Compiling dynamically linked Alpine 3.25 ARMv7 tools ==="

rm -f "${BIN_OUT}/vita-reboot-gui" "${BIN_OUT}/vita-gpu-gui"
for gui in vita-cpu-gui vita-usb-gui vita-welcome-gui vita-power-gui; do
    "${CC_BIN}" "${CFLAGS[@]}" "${LDFLAGS[@]}" \
        "${CRT_PRE[@]}" \
        "${SCRIPT_DIR}/${gui}.c" \
        "${SCRIPT_DIR}/x11_mini.c" \
        "${REPO_DIR}/app/md3_fonts.c" \
        "${REPO_DIR}/app/debugScreenFont.c" \
        "${CRT_POST[@]}" \
        -o "${BIN_OUT}/${gui}"
    "${STRIP_BIN}" "${BIN_OUT}/${gui}" 2>/dev/null || true
    chmod 0755 "${BIN_OUT}/${gui}"
done

"${CC_BIN}" "${CFLAGS[@]}" "${LDFLAGS[@]}" \
    "${CRT_PRE[@]}" \
    "${SCRIPT_DIR}/vita-gpu-gui.c" \
    "${SCRIPT_DIR}/x11_mini.c" \
    "${REPO_DIR}/app/md3_fonts.c" \
    "${REPO_DIR}/app/debugScreenFont.c" \
    "${CRT_POST[@]}" \
    -o "${EXTRAS_OUT}/vita-gpu-gui"
"${STRIP_BIN}" "${EXTRAS_OUT}/vita-gpu-gui" 2>/dev/null || true
chmod 0755 "${EXTRAS_OUT}/vita-gpu-gui"

"${CC_BIN}" "${CFLAGS[@]}" "${LDFLAGS[@]}" \
    "${CRT_PRE[@]}" \
    "${TOOLS_DIR}/vita-webui/vita-webui-server.c" \
    "${CRT_POST[@]}" \
    -o "${EXTRAS_OUT}/vita-webui-server"
"${STRIP_BIN}" "${EXTRAS_OUT}/vita-webui-server" 2>/dev/null || true
chmod 0755 "${EXTRAS_OUT}/vita-webui-server"

"${CC_BIN}" "${CFLAGS[@]}" "${LDFLAGS[@]}" \
    "${CRT_PRE[@]}" \
    "${TOOLS_DIR}/vita-drm-test/vita-drm-test.c" \
    "${CRT_POST[@]}" \
    -o "${EXTRAS_OUT}/vita-drm-test"
"${STRIP_BIN}" "${EXTRAS_OUT}/vita-drm-test" 2>/dev/null || true
chmod 0755 "${EXTRAS_OUT}/vita-drm-test"

"${CC_BIN}" "${CFLAGS[@]}" "${LDFLAGS[@]}" \
    "${CRT_PRE[@]}" \
    "${TOOLS_DIR}/vita-tun/vita-tun.c" \
    "${CRT_POST[@]}" \
    -o "${EXTRAS_OUT}/vita-tun"
"${STRIP_BIN}" "${EXTRAS_OUT}/vita-tun" 2>/dev/null || true
chmod 0755 "${EXTRAS_OUT}/vita-tun"

ls -lh "${BIN_OUT}/" "${EXTRAS_OUT}/"
