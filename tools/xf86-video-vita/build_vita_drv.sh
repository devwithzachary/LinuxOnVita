#!/usr/bin/env bash
# Build script for xf86-video-vita (vita_drv.so) targeting Alpine Linux 3.25 ARMv7
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
SDK_DIR="${REPO_DIR}/sources/alpine-xorg-sdk"
OUT_SO="${1:-${REPO_DIR}/rootfs-overlay/usr/share/alpine/vita_drv.so}"

ALPINE_MIRROR="https://dl-cdn.alpinelinux.org/alpine/v3.25"
ALPINE_SDK_VER="v3.25"

# Ensure Alpine 3.25 ARMv7 Xorg + musl headers/libs are present in SDK_DIR
if [ "$(cat "${SDK_DIR}/.sdk-version" 2>/dev/null || true)" != "${ALPINE_SDK_VER}" ]; then
    rm -rf "${SDK_DIR}"
fi
if [ ! -f "${SDK_DIR}/usr/include/xorg/xorg-server.h" ] || \
   [ ! -f "${SDK_DIR}/usr/include/xorg/exa.h" ] || \
   [ ! -f "${SDK_DIR}/usr/lib/libc.so" ]; then
    echo "=== Fetching Alpine 3.25 ARMv7 Xorg SDK headers into ${SDK_DIR} ==="
    mkdir -p "${SDK_DIR}"
    TMP_APK="$(mktemp -d)"
    trap 'rm -rf "${TMP_APK}"' EXIT

    python3 - "${ALPINE_MIRROR}" "${TMP_APK}" << 'PYEOF'
import sys, subprocess, tarfile, re, os

mirror, outdir = sys.argv[1], sys.argv[2]
want = {
    "musl", "musl-dev", "linux-headers", "xorgproto",
    "pixman", "pixman-dev", "libdrm", "libdrm-dev",
    "libpciaccess", "libpciaccess-dev", "libxfont2-dev",
    "xorg-server-dev",
}

for repo in ("main", "community"):
    idx_tgz = os.path.join(outdir, f"APKINDEX-{repo}.tar.gz")
    subprocess.run(["curl", "-fsSL", "-o", idx_tgz, f"{mirror}/{repo}/armv7/APKINDEX.tar.gz"], check=True)
    with tarfile.open(idx_tgz, "r:gz") as tf:
        idx = tf.extractfile("APKINDEX").read().decode("utf-8", "ignore")
    for block in idx.split("\n\n"):
        pm = re.search(r"^P:(.+)$", block, re.M)
        if pm and pm.group(1) in want:
            pkg = pm.group(1)
            ver = re.search(r"^V:(.+)$", block, re.M).group(1)
            apk_name = f"{pkg}-{ver}.apk"
            apk_path = os.path.join(outdir, apk_name)
            subprocess.run(["curl", "-fsSL", "-o", apk_path, f"{mirror}/{repo}/armv7/{apk_name}"], check=True)
PYEOF

    for apk in "${TMP_APK}"/*.apk; do
        tar -xzf "${apk}" -C "${SDK_DIR}" 2>/dev/null || true
    done
    printf '%s\n' "${ALPINE_SDK_VER}" > "${SDK_DIR}/.sdk-version"
    rm -rf "${TMP_APK}"
    trap - EXIT
fi

CC_BIN="${CROSS_COMPILE:-arm-linux-gnueabihf-}gcc"
STRIP_BIN="${CROSS_COMPILE:-arm-linux-gnueabihf-}strip"
if ! command -v "${CC_BIN}" >/dev/null 2>&1; then
    CC_BIN="arm-linux-gcc"
    STRIP_BIN="arm-linux-strip"
fi

GCC_INC="$("${CC_BIN}" -print-file-name=include)"
LIBGCC_A="$("${CC_BIN}" -print-libgcc-file-name)"

mkdir -p "$(dirname "${OUT_SO}")"

echo "=== Compiling xf86-video-vita (vita_drv.so) for Alpine 3.25 ARMv7 ==="
"${CC_BIN}" \
    -march=armv7-a -mfpu=neon -mfloat-abi=hard \
    -O2 -Wall -Wextra -Wno-unused-parameter \
    -fPIC -shared -nostdinc -nostdlib \
    -fno-stack-protector \
    -isystem "${SDK_DIR}/usr/include" \
    -isystem "${GCC_INC}" \
    -I"${SDK_DIR}/usr/include/xorg" \
    -I"${SDK_DIR}/usr/include/pixman-1" \
    -I"${SDK_DIR}/usr/include/X11/dri" \
    -I"${SDK_DIR}/usr/include/libdrm" \
    -Wl,-soname,vita_drv.so \
    -L"${SDK_DIR}/lib" \
    -L"${SDK_DIR}/usr/lib" \
    -o "${OUT_SO}" \
    "${SCRIPT_DIR}/vita_drv.c" \
    -lc "${LIBGCC_A}"

"${STRIP_BIN}" --strip-unneeded "${OUT_SO}" 2>/dev/null || true
chmod 0755 "${OUT_SO}"
echo "Built ${OUT_SO} ($(wc -c < "${OUT_SO}") bytes)"
