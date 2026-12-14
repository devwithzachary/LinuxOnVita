#!/usr/bin/env bash
# Build script for vita-gles (libgbm.so.1, libGLESv2.so.2, libEGL.so.1, libGL.so.1,
# and dynamic vita-gl-test) targeting Alpine Linux 3.25 ARMv7 (musl hard-float).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
SDK_DIR="${REPO_DIR}/sources/alpine-xorg-sdk"
OUT_DIR="${1:-${REPO_DIR}/rootfs-overlay/usr/share/alpine}"

if [ ! -f "${SDK_DIR}/usr/lib/libc.so" ] || [ "$(cat "${SDK_DIR}/.sdk-version" 2>/dev/null || true)" != "v3.25" ]; then
    "${REPO_DIR}/tools/xf86-video-vita/build_vita_drv.sh" "${OUT_DIR}/vita_drv.so"
fi

CC_BIN="${CROSS_COMPILE:-arm-linux-gnueabihf-}gcc"
STRIP_BIN="${CROSS_COMPILE:-arm-linux-gnueabihf-}strip"
if ! command -v "${CC_BIN}" >/dev/null 2>&1; then
    CC_BIN="arm-linux-gcc"
    STRIP_BIN="arm-linux-strip"
fi

GCC_INC="$("${CC_BIN}" -print-file-name=include)"
LIBGCC_A="$("${CC_BIN}" -print-libgcc-file-name)"

mkdir -p "${OUT_DIR}"

COMMON_CFLAGS=(
    -march=armv7-a -mfpu=neon -mfloat-abi=hard -mno-unaligned-access
    -O2 -Wall -Wextra -Wno-unused-parameter -std=gnu99 -D_FILE_OFFSET_BITS=64
    -fPIC -fvisibility=hidden -nostdinc -nostdlib -fno-stack-protector
    -isystem "${SDK_DIR}/usr/include"
    -isystem "${GCC_INC}"
)

COMMON_LDFLAGS=(
    -L"${OUT_DIR}"
    -L"${SDK_DIR}/lib"
    -L"${SDK_DIR}/usr/lib"
)

echo "=== Compiling vita-gles (GBM + GLES2 + EGL + GL1) for Alpine 3.25 ARMv7 ==="

# 1. libgbm.so.1
"${CC_BIN}" "${COMMON_CFLAGS[@]}" -shared \
    -Wl,-Bsymbolic \
    -Wl,-soname,libgbm.so.1 \
    "${COMMON_LDFLAGS[@]}" \
    -o "${OUT_DIR}/libgbm.so.1" \
    "${SCRIPT_DIR}/vita_gbm.c" \
    -lc "${LIBGCC_A}"

# 2. libGLESv2.so.2
"${CC_BIN}" "${COMMON_CFLAGS[@]}" -shared \
    -Wl,-Bsymbolic \
    -Wl,-soname,libGLESv2.so.2 \
    "${COMMON_LDFLAGS[@]}" \
    -o "${OUT_DIR}/libGLESv2.so.2" \
    "${SCRIPT_DIR}/vita_gles2.c" \
    "${SCRIPT_DIR}/vita_glsl_usse.c" \
    -lc "${LIBGCC_A}"

# 3. libEGL.so.1 (links against libGLESv2.so.2 & libgbm.so.1)
"${CC_BIN}" "${COMMON_CFLAGS[@]}" -shared \
    -Wl,-Bsymbolic \
    -Wl,-soname,libEGL.so.1 \
    -Wl,-rpath,/usr/local/lib \
    "${COMMON_LDFLAGS[@]}" \
    -o "${OUT_DIR}/libEGL.so.1" \
    "${SCRIPT_DIR}/vita_egl.c" \
    "${OUT_DIR}/libGLESv2.so.2" \
    "${OUT_DIR}/libgbm.so.1" \
    -lc "${LIBGCC_A}"

# 4. libGL.so.1 (OpenGL 1.x/2.x + GLX-over-EGL compatibility layer)
"${CC_BIN}" "${COMMON_CFLAGS[@]}" -shared \
    -Wl,-Bsymbolic \
    -Wl,-soname,libGL.so.1 \
    -Wl,-rpath,/usr/local/lib \
    "${COMMON_LDFLAGS[@]}" \
    -o "${OUT_DIR}/libGL.so.1" \
    "${SCRIPT_DIR}/vita_gl1.c" \
    "${OUT_DIR}/libEGL.so.1" \
    "${OUT_DIR}/libGLESv2.so.2" \
    -lc "${LIBGCC_A}"

# 4b. libGLESv1_CM.so.1 (OpenGL ES 1.1 Common Profile)
"${CC_BIN}" "${COMMON_CFLAGS[@]}" -shared \
    -Wl,-Bsymbolic \
    -Wl,-soname,libGLESv1_CM.so.1 \
    -Wl,-rpath,/usr/local/lib \
    "${COMMON_LDFLAGS[@]}" \
    -o "${OUT_DIR}/libGLESv1_CM.so.1" \
    "${SCRIPT_DIR}/vita_gl1.c" \
    "${OUT_DIR}/libEGL.so.1" \
    "${OUT_DIR}/libGLESv2.so.2" \
    -lc "${LIBGCC_A}"

# 5. Dynamic Alpine vita-gl-test binary (links via ld-musl-armhf.so.1)
"${CC_BIN}" \
    -march=armv7-a -mfpu=neon -mfloat-abi=hard \
    -O2 -Wall -Wextra -std=gnu99 \
    -fPIE -pie -nostdinc -nostdlib -fno-stack-protector \
    -Wl,--dynamic-linker,/lib/ld-musl-armhf.so.1 \
    -Wl,-rpath,/usr/local/lib \
    -isystem "${SDK_DIR}/usr/include" \
    -isystem "${GCC_INC}" \
    "${COMMON_LDFLAGS[@]}" \
    "${SDK_DIR}/usr/lib/Scrt1.o" \
    "${SDK_DIR}/usr/lib/crti.o" \
    "${SCRIPT_DIR}/vita-gl-test.c" \
    "${OUT_DIR}/libEGL.so.1" \
    "${OUT_DIR}/libGLESv2.so.2" \
    "${OUT_DIR}/libgbm.so.1" \
    -lc "${LIBGCC_A}" \
    "${SDK_DIR}/usr/lib/crtn.o" \
    -o "${OUT_DIR}/vita-gl-test"

rm -f "${OUT_DIR}/vita-3d-game"

for f in libgbm.so.1 libGLESv2.so.2 libEGL.so.1 libGL.so.1 libGLESv1_CM.so.1 vita-gl-test; do
    "${STRIP_BIN}" --strip-unneeded "${OUT_DIR}/${f}" 2>/dev/null || true
    chmod 0755 "${OUT_DIR}/${f}"
done

ls -lh "${OUT_DIR}/libgbm.so.1" "${OUT_DIR}/libGLESv2.so.2" "${OUT_DIR}/libEGL.so.1" "${OUT_DIR}/libGL.so.1" "${OUT_DIR}/libGLESv1_CM.so.1" "${OUT_DIR}/vita-gl-test"
