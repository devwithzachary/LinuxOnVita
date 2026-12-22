#!/usr/bin/env bash
set -euo pipefail

# Bypass GNU tar / autotools root user check when compiling in Docker
export FORCE_UNSAFE_CONFIGURE=1

echo "=== Building RootFS for PS Vita Linux 6.12 ==="

BUILD_DIR="/build"
SRC_DIR="${BUILD_DIR}/sources"
OUTPUT_DIR="${BUILD_DIR}/output"
ROOTFS_OVERLAY="${BUILD_DIR}/rootfs-overlay"
TOOLS_DIR="${BUILD_DIR}/tools"
PORT_DIR="${SRC_DIR}/vita-linux-port"

mkdir -p "${SRC_DIR}" "${OUTPUT_DIR}/ux0/linux" "${ROOTFS_OVERLAY}/usr/bin"

# Convert any macOS APFS / SMB XSym text files to real Unix symlinks
if command -v python3 >/dev/null 2>&1; then
    python3 -c '
import os
converted = 0
for search_dir in ["/build/sources"]:
    if os.path.exists(search_dir):
        for root, dirs, files in os.walk(search_dir):
            for f in files:
                path = os.path.join(root, f)
                if not os.path.islink(path):
                    try:
                        with open(path, "rb") as fp:
                            header = fp.read(5)
                        if header == b"XSym\n":
                            with open(path, "rb") as fp:
                                data = fp.read()
                            lines = data.split(b"\n")
                            target_len = int(lines[1].strip())
                            target = lines[3][:target_len].decode("utf-8")
                            os.remove(path)
                            os.symlink(target, path)
                            converted += 1
                    except Exception:
                        pass
if converted > 0:
    print(f"Restored {converted} macOS XSym text files to Unix symlinks.")
' 2>/dev/null || true
fi

# 1. Compile native input tools (fbkeyboard & vita-input-mapper)
echo "=== Compiling native input tools for ARMv7 ==="
if [ -d "${TOOLS_DIR}" ]; then
    TARGET_CC="arm-linux-gnueabihf-gcc"
    if ! command -v "${TARGET_CC}" >/dev/null 2>&1; then
        TARGET_CC="arm-linux-gcc"
    fi
    rm -rf "${TOOLS_DIR}/fbdoom"
    make -C "${TOOLS_DIR}" clean
    make -C "${TOOLS_DIR}" CC="${TARGET_CC}"
    cp "${TOOLS_DIR}/fbkeyboard/fbkeyboard" "${ROOTFS_OVERLAY}/usr/bin/"
    cp "${TOOLS_DIR}/vita-input-mapper/vita-input-mapper" "${ROOTFS_OVERLAY}/usr/bin/"
    cp "${TOOLS_DIR}/vita-powerd/vita-powerd" "${ROOTFS_OVERLAY}/usr/bin/"
    cp "${TOOLS_DIR}/vita-installer/vita-installer" "${ROOTFS_OVERLAY}/usr/bin/"
    cp "${TOOLS_DIR}/vita-splash/vita-splash" "${ROOTFS_OVERLAY}/usr/bin/"
    rm -f "${ROOTFS_OVERLAY}/usr/bin/vita-3d-game" "${ROOTFS_OVERLAY}/usr/share/alpine/vita-3d-game"
    arm-linux-gnueabihf-strip "${ROOTFS_OVERLAY}/usr/bin/vita-installer" 2>/dev/null || true
    arm-linux-gnueabihf-strip "${ROOTFS_OVERLAY}/usr/bin/vita-splash" 2>/dev/null || true
    arm-linux-gnueabihf-strip "${ROOTFS_OVERLAY}/usr/bin/vita-powerd" 2>/dev/null || true
    if [ -x "${TOOLS_DIR}/xf86-video-vita/build_vita_drv.sh" ]; then
        "${TOOLS_DIR}/xf86-video-vita/build_vita_drv.sh" "${ROOTFS_OVERLAY}/usr/share/alpine/vita_drv.so"
    fi
    if [ -x "${TOOLS_DIR}/vita-gles/build_vita_gles.sh" ]; then
        "${TOOLS_DIR}/vita-gles/build_vita_gles.sh" "${ROOTFS_OVERLAY}/usr/share/alpine"
    fi
    if [ -x "${TOOLS_DIR}/vita-gui/build_vita_alpine_tools.sh" ]; then
        "${TOOLS_DIR}/vita-gui/build_vita_alpine_tools.sh"
    fi
    chmod +x "${ROOTFS_OVERLAY}/usr/bin/vita-gpu" 2>/dev/null || true
    chmod +x "${ROOTFS_OVERLAY}/usr/bin/vita-extras" 2>/dev/null || true
    chmod +x "${ROOTFS_OVERLAY}/usr/bin/vita-alpine-services" 2>/dev/null || true
    chmod +x "${ROOTFS_OVERLAY}/usr/bin/vita-hw-probe" 2>/dev/null || true
    chmod +x "${ROOTFS_OVERLAY}/usr/bin/vita-motion-test" 2>/dev/null || true
    chmod +x "${ROOTFS_OVERLAY}/usr/bin/vita-usb-gadget" 2>/dev/null || true
    chmod +x "${ROOTFS_OVERLAY}/usr/share/udhcpc/default.script.d/"* 2>/dev/null || true
    echo "Tools compiled and staged to ${ROOTFS_OVERLAY}/usr/bin/"
fi

# Ensure Marvell Wi-Fi firmware is present in overlay
FIRMWARE_BIN="${ROOTFS_OVERLAY}/lib/firmware/mrvl/sd8787_uapsta.bin"
if [ ! -f "${FIRMWARE_BIN}" ]; then
    echo "Downloading Marvell 88W8787 firmware..."
    mkdir -p "${ROOTFS_OVERLAY}/lib/firmware/mrvl"
    curl -fsSL -o "${FIRMWARE_BIN}" \
        https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/plain/mrvl/sd8787_uapsta.bin
fi

# Ensure wireless regulatory database is present
REG_DB="${ROOTFS_OVERLAY}/lib/firmware/regulatory.db"
if [ ! -f "${REG_DB}" ]; then
    echo "Downloading wireless regulatory database (wireless-regdb)..."
    mkdir -p "${ROOTFS_OVERLAY}/lib/firmware"
    curl -fsSL -o "${REG_DB}" \
        https://git.kernel.org/pub/scm/linux/kernel/git/sforshee/wireless-regdb.git/plain/regulatory.db
    curl -fsSL -o "${REG_DB}.p7s" \
        https://git.kernel.org/pub/scm/linux/kernel/git/sforshee/wireless-regdb.git/plain/regulatory.db.p7s
fi

# Ensure Alpine Linux mini-rootfs is present in overlay
ALPINE_VER="3.25.0"
ALPINE_BRANCH="v3.25"
ALPINE_TAR="${ROOTFS_OVERLAY}/usr/share/alpine/alpine-minirootfs-armv7.tar.gz"
ALPINE_STAMP="${ROOTFS_OVERLAY}/usr/share/alpine/.alpine-version"
if [ ! -f "${ALPINE_TAR}" ] || [ "$(cat "${ALPINE_STAMP}" 2>/dev/null || true)" != "${ALPINE_VER}" ]; then
    echo "Downloading Alpine Linux ${ALPINE_VER} ARMv7 mini-rootfs..."
    mkdir -p "${ROOTFS_OVERLAY}/usr/share/alpine"
    curl -fsSL -o "${ALPINE_TAR}" \
        "https://dl-cdn.alpinelinux.org/alpine/${ALPINE_BRANCH}/releases/armv7/alpine-minirootfs-${ALPINE_VER}-armv7.tar.gz"
    printf '%s\n' "${ALPINE_VER}" > "${ALPINE_STAMP}"
fi

# 2. Clone or update vita-linux-port (shallow submodules to avoid OOM memory limits)
cd "${SRC_DIR}"
if [ ! -d "vita-linux-port" ]; then
    echo "Cloning incognitojam/vita-linux-port (shallow clone with depth 1)..."
    git clone --depth 1 --shallow-submodules --recurse-submodules https://github.com/incognitojam/vita-linux-port.git
else
    echo "vita-linux-port already exists. Updating submodules..."
    cd "${PORT_DIR}"
fi

# Apply tracked repository patches to buildroot and vita-linux-port
if [ -d "${BUILD_DIR}/patches/buildroot" ]; then
    for p in "${BUILD_DIR}/patches/buildroot/"*.patch; do
        if [ -f "$p" ] && git -C "${PORT_DIR}/buildroot" apply --check "$p" >/dev/null 2>&1; then
            echo "Applying patch: $p"
            git -C "${PORT_DIR}/buildroot" apply "$p" || true
        fi
    done
fi
if [ -d "${BUILD_DIR}/patches/vita-linux-port" ]; then
    for p in "${BUILD_DIR}/patches/vita-linux-port/"*.patch; do
        if [ -f "$p" ] && git -C "${PORT_DIR}" apply --check "$p" >/dev/null 2>&1; then
            echo "Applying patch: $p"
            git -C "${PORT_DIR}" apply "$p" || true
        fi
    done
fi

cd "${PORT_DIR}"

# 3. Setup local overlay with user Wi-Fi credentials
LOCAL_OVERLAY="${PORT_DIR}/buildroot-vita/board/vita/local"
mkdir -p "${LOCAL_OVERLAY}/etc" "${LOCAL_OVERLAY}/etc/ssh" "${LOCAL_OVERLAY}/root/.ssh"

WIFI_CONF="${BUILD_DIR}/configs/wifi.conf"
WPA_TARGET="${LOCAL_OVERLAY}/etc/wpa_supplicant.conf"
if [ "${IS_RELEASE_BUILD:-0}" != "1" ] && [ -f "${WIFI_CONF}" ]; then
    echo "Applying Wi-Fi credentials from configs/wifi.conf..."
    # shellcheck source=/dev/null
    source "${WIFI_CONF}"
    cat << EOF > "${WPA_TARGET}"
ctrl_interface=/var/run/wpa_supplicant
update_config=1

network={
    ssid="${SSID}"
    psk="${PSK}"
}
EOF
    echo "Wi-Fi network '${SSID}' configured."
else
    if [ "${IS_RELEASE_BUILD:-0}" = "1" ]; then
        echo "Release build active: Wi-Fi credentials omitted (zero-config template)."
    else
        echo "Notice: configs/wifi.conf not found. Using zero-config template."
    fi
    cat << 'EOF' > "${WPA_TARGET}"
ctrl_interface=/var/run/wpa_supplicant
update_config=1
EOF
fi

# 4. Inject rootfs-overlay into buildroot-vita overlay
echo "Cleaning stale binaries and copying rootfs-overlay files into buildroot-vita overlay..."
rm -rf "${PORT_DIR}/buildroot-vita/board/vita/overlay/usr/sbin"
rm -f "${PORT_DIR}/buildroot-vita/board/vita/overlay/usr/bin/wpa_cli"
rm -f "${PORT_DIR}/buildroot-vita/board/vita/overlay/usr/bin/wpa_passphrase"
rm -f "${PORT_DIR}/buildroot-vita/board/vita/overlay/usr/bin/vita-battery"
rm -f "${PORT_DIR}/buildroot-vita/board/vita/overlay/usr/bin/poweroff"
rm -f "${PORT_DIR}/buildroot-vita/board/vita/overlay/usr/bin/halt"
rm -rf "${PORT_DIR}/buildroot-vita/board/vita/overlay/sbin"
rm -f "${PORT_DIR}/buildroot-vita/board/vita/overlay/etc/init.d/S50sshd"
rm -f "${PORT_DIR}/buildroot-vita/board/vita/overlay/etc/ssh/sshd_config"
rm -f "${PORT_DIR}/buildroot-vita/board/vita/overlay/etc/profile.d/00-alpine-ssh.sh"
rm -f "${PORT_DIR}/buildroot-vita/board/vita/overlay/usr/bin/vita-alpine-shell"
rm -f "${PORT_DIR}/buildroot/output/target/etc/init.d/S50sshd"
rm -f "${PORT_DIR}/buildroot/output/target/etc/ssh/sshd_config"
rm -f "${PORT_DIR}/buildroot/output/target/etc/profile.d/00-alpine-ssh.sh"
rm -f "${PORT_DIR}/buildroot/output/target/usr/bin/vita-alpine-shell"
rm -f "${PORT_DIR}/buildroot/output/target/usr/sbin/sshd"
rm -f "${PORT_DIR}/buildroot/output/target/usr/bin/ssh" \
      "${PORT_DIR}/buildroot/output/target/usr/bin/ssh-"* \
      "${PORT_DIR}/buildroot/output/target/usr/bin/scp" \
      "${PORT_DIR}/buildroot/output/target/usr/bin/sftp" \
      "${PORT_DIR}/buildroot/output/target/usr/libexec/sftp-server"
for ovdir in "${PORT_DIR}/buildroot-vita/board/vita/overlay" "${PORT_DIR}/buildroot/output/target"; do
    rm -f "${ovdir}/etc/init.d/S60vita-webui" \
          "${ovdir}/usr/share/alpine/vita-gpu-demo.mp4" \
          "${ovdir}/usr/bin/fbdoom" \
          "${ovdir}/usr/bin/vita-doom" \
          "${ovdir}/usr/bin/vita-setup" \
          "${ovdir}/usr/bin/vita-wifi-gui" \
          "${ovdir}/usr/bin/vita-wifi-widget" \
          "${ovdir}/usr/bin/vita-cpu-gui" \
          "${ovdir}/usr/bin/vita-reboot-gui" \
          "${ovdir}/usr/bin/vita-welcome-gui" \
          "${ovdir}/usr/bin/vita-gpu-gui" \
          "${ovdir}/usr/bin/vita-webui-server" \
          "${ovdir}/usr/bin/vita-webui" \
          "${ovdir}/usr/bin/vita-drm-test" \
          "${ovdir}/usr/bin/vita-gl-test" \
          "${ovdir}/usr/bin/vita-tun"
done
rm -rf "${PORT_DIR}/buildroot/output/target/lib/udev/hwdb.bin" \
       "${PORT_DIR}/buildroot/output/target/etc/udev/hwdb.d" \
       "${PORT_DIR}/buildroot/output/target/etc/ssh" \
       "${PORT_DIR}/buildroot/output/target/usr/lib/pipewire-0.3" \
       "${PORT_DIR}/buildroot/output/target/usr/lib/spa-0.2"
rm -f "${PORT_DIR}/buildroot/output/target/usr/lib/libpipewire"* \
      "${PORT_DIR}/buildroot/output/target/usr/lib/libfdk-aac"* \
      "${PORT_DIR}/buildroot/output/target/usr/lib/libasound"* \
      "${PORT_DIR}/buildroot/output/target/usr/lib/libsbc"* \
      "${PORT_DIR}/buildroot/output/target/usr/lib/libopenaptx"* \
      "${PORT_DIR}/buildroot/output/target/usr/lib/libgfortran"* \
      "${PORT_DIR}/buildroot/output/target/usr/lib/libgomp"* \
      "${PORT_DIR}/buildroot/output/target/usr/bin/pw-"* \
      "${PORT_DIR}/buildroot/output/target/usr/bin/spa-"* \
      "${PORT_DIR}/buildroot/output/target/usr/bin/pipewire"* \
      "${PORT_DIR}/buildroot/output/target/usr/bin/amixer" \
      "${PORT_DIR}/buildroot/output/target/usr/bin/aplay" \
      "${PORT_DIR}/buildroot/output/target/usr/bin/speaker-test" \
      "${PORT_DIR}/buildroot/output/target/usr/bin/strace" \
      "${PORT_DIR}/buildroot/output/target/usr/bin/lsof" \
      "${PORT_DIR}/buildroot/output/target/usr/bin/htop" \
      "${PORT_DIR}/buildroot/output/target/usr/bin/evtest" \
      "${PORT_DIR}/buildroot/output/target/bin/bash"
cp -r "${ROOTFS_OVERLAY}/." "${PORT_DIR}/buildroot-vita/board/vita/overlay/"

# 5. Build rootfs via Buildroot
echo "Syncing buildroot configuration with vita_defconfig..."
make rootfs-config

echo "Building rootfs via Buildroot (this may take several minutes on first build)..."
make rootfs

# 6. Copy output rootfs.cpio.zst and generate single-pass rootfs.cpio.xz
if [ -f "${PORT_DIR}/linux_vita/rootfs.cpio.zst" ]; then
    cp "${PORT_DIR}/linux_vita/rootfs.cpio.zst" "${OUTPUT_DIR}/rootfs.cpio.zst"
elif [ -f "${PORT_DIR}/buildroot/output/images/rootfs.cpio.zst" ]; then
    cp "${PORT_DIR}/buildroot/output/images/rootfs.cpio.zst" "${OUTPUT_DIR}/rootfs.cpio.zst"
else
    echo "Error: rootfs.cpio.zst was not generated!"
    exit 1
fi

if [ -f "${PORT_DIR}/buildroot/output/images/rootfs.cpio" ]; then
    echo "Compressing single-pass rootfs.cpio.xz (CRC32 + ARM BCJ)..."
    xz --check=crc32 --arm --lzma2=preset=9e,dict=8MiB -T0 -c \
        "${PORT_DIR}/buildroot/output/images/rootfs.cpio" > "${OUTPUT_DIR}/rootfs.cpio.xz"
    cp "${OUTPUT_DIR}/rootfs.cpio.xz" "${PORT_DIR}/linux_vita/rootfs.cpio.xz"
    echo "=== RootFS build completed successfully: ${OUTPUT_DIR}/rootfs.cpio.xz ($(du -h "${OUTPUT_DIR}/rootfs.cpio.xz" | cut -f1)) ==="
else
    echo "Error: uncompressed rootfs.cpio not found!"
    exit 1
fi
