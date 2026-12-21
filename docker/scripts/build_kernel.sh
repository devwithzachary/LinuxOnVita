#!/usr/bin/env bash
set -euo pipefail

echo "=== Building Linux 6.12 Kernel for PlayStation Vita ==="

BUILD_DIR="/build"
SRC_DIR="${BUILD_DIR}/sources"
OUTPUT_DIR="${BUILD_DIR}/output"
LINUX_OUT="${OUTPUT_DIR}/ux0/linux"
PORT_DIR="${SRC_DIR}/vita-linux-port"

mkdir -p "${SRC_DIR}" "${LINUX_OUT}"

# Ensure RootFS exists
ROOTFS_ZST="${OUTPUT_DIR}/rootfs.cpio.zst"
ROOTFS_XZ="${OUTPUT_DIR}/rootfs.cpio.xz"
if [ ! -f "${ROOTFS_XZ}" ] && [ -f "${PORT_DIR}/buildroot/output/images/rootfs.cpio" ]; then
    echo "Compressing single-pass rootfs.cpio.xz from buildroot/output/images/rootfs.cpio..."
    xz --check=crc32 --arm --lzma2=preset=9e,dict=8MiB -T0 -c \
        "${PORT_DIR}/buildroot/output/images/rootfs.cpio" > "${ROOTFS_XZ}"
fi
if [ ! -f "${ROOTFS_XZ}" ]; then
    echo "Notice: ${ROOTFS_XZ} not found. Running build_rootfs.sh first..."
    "${BUILD_DIR}/docker/scripts/build_rootfs.sh"
fi

# Auto-detect working cross compiler
if command -v arm-linux-gnueabihf-gcc >/dev/null 2>&1; then
    CROSS_COMPILE="arm-linux-gnueabihf-"
elif command -v arm-linux-gcc >/dev/null 2>&1; then
    CROSS_COMPILE="arm-linux-"
else
    CROSS_COMPILE="arm-linux-gnueabihf-"
fi
echo "Using cross-compiler prefix: ${CROSS_COMPILE}"

if [ -d "${PORT_DIR}" ]; then
    echo "Building kernel via vita-linux-port orchestration..."
    cd "${PORT_DIR}"
    
    # Ensure rootfs.cpio.xz (and .zst if present) are in place
    cp "${ROOTFS_XZ}" "${PORT_DIR}/linux_vita/rootfs.cpio.xz"
    if [ -f "${ROOTFS_ZST}" ]; then
        cp "${ROOTFS_ZST}" "${PORT_DIR}/linux_vita/rootfs.cpio.zst"
    fi
    
    # Apply tracked kernel defconfig if present in repository
    if [ -f "${BUILD_DIR}/configs/kernel/vita_defconfig" ]; then
        echo "Using tracked configs/kernel/vita_defconfig..."
        cp "${BUILD_DIR}/configs/kernel/vita_defconfig" "${PORT_DIR}/linux_vita/arch/arm/configs/vita_defconfig"
    fi

    # Apply tracked kernel patches (DTS SD2Vita support, etc.)
    if [ -d "${BUILD_DIR}/patches/kernel" ]; then
        for p in "${BUILD_DIR}/patches/kernel/"*.patch; do
            if [ -f "$p" ] && git -C "${PORT_DIR}/linux_vita" apply --check "$p" >/dev/null 2>&1; then
                echo "Applying kernel patch: $p"
                git -C "${PORT_DIR}/linux_vita" apply "$p" || true
            fi
        done
    fi

    echo "Applying vita_defconfig..."
    make config CROSS_COMPILE="${CROSS_COMPILE}"
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_INPUT_MISC
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_INPUT_UINPUT
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_EXT4_FS
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_EXT4_FS_POSIX_ACL
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_EXT4_FS_SECURITY
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_SWAP
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_ZRAM
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_ZRAM_BACKEND_LZ4
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_ZRAM_DEF_COMP_LZ4
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --set-str CONFIG_ZRAM_DEF_COMP "lz4"
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_ZSMALLOC
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_LZ4_COMPRESS
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_LZ4_DECOMPRESS
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_TUN
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_WIREGUARD
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_IKCONFIG
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_IKCONFIG_PROC
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_IP_ADVANCED_ROUTER
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_IP_MULTIPLE_TABLES
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_NETFILTER
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_NETFILTER_ADVANCED
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_NF_CONNTRACK
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_NETFILTER_XTABLES
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_IP_NF_IPTABLES
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_IP_NF_FILTER
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_IP_NF_NAT
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_IP_NF_TARGET_MASQUERADE
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_CPU_FREQ_GOV_PERFORMANCE
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_CPU_FREQ_GOV_POWERSAVE
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_CPU_FREQ_GOV_USERSPACE
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_CPU_FREQ_GOV_ONDEMAND
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_CPU_FREQ_GOV_CONSERVATIVE
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_CPU_FREQ_GOV_SCHEDUTIL
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_ARM_VITA_CPUFREQ
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_BT
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_BT_BREDR
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_BT_RFCOMM
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_BT_RFCOMM_TTY
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_BT_BNEP
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_BT_HIDP
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_BT_LE
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_BT_MRVL
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_BT_MRVL_SDIO
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_BT_HCIVHCI
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_UHID
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_RFKILL
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_RFKILL_INPUT
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_DMA_CMA
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_DRM
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_DRM_FBDEV_EMULATION
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_DRM_VITA
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_FRAMEBUFFER_CONSOLE_DEFERRED_TAKEOVER
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_RD_XZ
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --enable CONFIG_RD_ZSTD
    "${PORT_DIR}/linux_vita/scripts/config" --file "${PORT_DIR}/linux_vita/.config" --set-val CONFIG_ARM_GT_INITIAL_PRESCALER_VAL 24
    make -C "${PORT_DIR}/linux_vita" ARCH=arm CROSS_COMPILE="${CROSS_COMPILE}" olddefconfig
    
    echo "Ensuring quiet splash bootargs in Vita DTS files..."
    for dts in "${PORT_DIR}/linux_vita/arch/arm/boot/dts/vita1000.dts" "${PORT_DIR}/linux_vita/arch/arm/boot/dts/pstv.dts"; do
        [ -f "$dts" ] && sed -i 's|bootargs = ".*";|bootargs = "quiet loglevel=1 vt.global_cursor_default=0 logo.nologo console=ttyS0,115200 console=tty0";|' "$dts"
    done
    [ -f "${PORT_DIR}/linux_vita/arch/arm/boot/dts/vita2000.dts" ] && sed -i 's|bootargs = ".*";|bootargs = "quiet loglevel=1 vt.global_cursor_default=0 logo.nologo console=tty0";|' "${PORT_DIR}/linux_vita/arch/arm/boot/dts/vita2000.dts"

    echo "Compiling zImage and DTBs..."
    make build CROSS_COMPILE="${CROSS_COMPILE}"
    
    echo "Copying compiled kernel and DTBs to ${LINUX_OUT}..."
    DTB_DIR="linux_vita/arch/arm/boot/dts"
    if [ -f "linux_vita/arch/arm/boot/dts/sony/vita1000.dtb" ]; then
        DTB_DIR="linux_vita/arch/arm/boot/dts/sony"
    fi
    cp linux_vita/arch/arm/boot/zImage "${LINUX_OUT}/zImage"
    cp "${DTB_DIR}/vita1000.dtb" "${LINUX_OUT}/vita1000.dtb"
    cp "${DTB_DIR}/vita2000.dtb" "${LINUX_OUT}/vita2000.dtb"
    cp "${DTB_DIR}/pstv.dtb" "${LINUX_OUT}/pstv.dtb"
    cp "${DTB_DIR}/vita1000.dtb" "${LINUX_OUT}/vita.dtb"
else
    echo "Building standalone kernel from linux_vita..."
    cd "${SRC_DIR}"
    if [ ! -d "linux_vita" ]; then
        git clone --branch vita-port-6.12.0 --depth 1 https://github.com/incognitojam/linux_vita.git
    fi
    cd linux_vita
    cp "${ROOTFS_ZST}" ./rootfs.cpio.zst

    # Apply tracked kernel defconfig if present in repository
    if [ -f "${BUILD_DIR}/configs/kernel/vita_defconfig" ]; then
        echo "Using tracked configs/kernel/vita_defconfig..."
        cp "${BUILD_DIR}/configs/kernel/vita_defconfig" "arch/arm/configs/vita_defconfig"
    fi

    # Apply tracked kernel patches (DTS SD2Vita support, button mask, etc.)
    if [ -d "${BUILD_DIR}/patches/kernel" ]; then
        for p in "${BUILD_DIR}/patches/kernel/"*.patch; do
            if [ -f "$p" ] && git apply --check "$p" >/dev/null 2>&1; then
                echo "Applying kernel patch: $p"
                git apply "$p" || true
            fi
        done
    fi

    make ARCH=arm vita_defconfig
    ./scripts/config --file .config --enable CONFIG_INPUT_MISC
    ./scripts/config --file .config --enable CONFIG_INPUT_UINPUT
    ./scripts/config --file .config --enable CONFIG_EXT4_FS
    ./scripts/config --file .config --enable CONFIG_EXT4_FS_POSIX_ACL
    ./scripts/config --file .config --enable CONFIG_EXT4_FS_SECURITY
    ./scripts/config --file .config --enable CONFIG_SWAP
    ./scripts/config --file .config --enable CONFIG_ZRAM
    ./scripts/config --file .config --enable CONFIG_ZRAM_BACKEND_LZ4
    ./scripts/config --file .config --enable CONFIG_ZRAM_DEF_COMP_LZ4
    ./scripts/config --file .config --set-str CONFIG_ZRAM_DEF_COMP "lz4"
    ./scripts/config --file .config --enable CONFIG_ZSMALLOC
    ./scripts/config --file .config --enable CONFIG_LZ4_COMPRESS
    ./scripts/config --file .config --enable CONFIG_LZ4_DECOMPRESS
    ./scripts/config --file .config --enable CONFIG_TUN
    ./scripts/config --file .config --enable CONFIG_WIREGUARD
    ./scripts/config --file .config --enable CONFIG_IKCONFIG
    ./scripts/config --file .config --enable CONFIG_IKCONFIG_PROC
    ./scripts/config --file .config --enable CONFIG_IP_ADVANCED_ROUTER
    ./scripts/config --file .config --enable CONFIG_IP_MULTIPLE_TABLES
    ./scripts/config --file .config --enable CONFIG_NETFILTER
    ./scripts/config --file .config --enable CONFIG_NETFILTER_ADVANCED
    ./scripts/config --file .config --enable CONFIG_NF_CONNTRACK
    ./scripts/config --file .config --enable CONFIG_NETFILTER_XTABLES
    ./scripts/config --file .config --enable CONFIG_IP_NF_IPTABLES
    ./scripts/config --file .config --enable CONFIG_IP_NF_FILTER
    ./scripts/config --file .config --enable CONFIG_IP_NF_NAT
    ./scripts/config --file .config --enable CONFIG_IP_NF_TARGET_MASQUERADE
    ./scripts/config --file .config --enable CONFIG_CPU_FREQ_GOV_PERFORMANCE
    ./scripts/config --file .config --enable CONFIG_CPU_FREQ_GOV_POWERSAVE
    ./scripts/config --file .config --enable CONFIG_CPU_FREQ_GOV_USERSPACE
    ./scripts/config --file .config --enable CONFIG_CPU_FREQ_GOV_ONDEMAND
    ./scripts/config --file .config --enable CONFIG_CPU_FREQ_GOV_CONSERVATIVE
    ./scripts/config --file .config --enable CONFIG_CPU_FREQ_GOV_SCHEDUTIL
    ./scripts/config --file .config --enable CONFIG_ARM_VITA_CPUFREQ
    ./scripts/config --file .config --enable CONFIG_DMA_CMA
    ./scripts/config --file .config --enable CONFIG_DRM
    ./scripts/config --file .config --enable CONFIG_DRM_FBDEV_EMULATION
    ./scripts/config --file .config --enable CONFIG_DRM_VITA
    ./scripts/config --file .config --enable CONFIG_FRAMEBUFFER_CONSOLE_DEFERRED_TAKEOVER
    ./scripts/config --file .config --enable CONFIG_RD_ZSTD
    ./scripts/config --file .config --set-val CONFIG_ARM_GT_INITIAL_PRESCALER_VAL 24
    make ARCH=arm CROSS_COMPILE="${CROSS_COMPILE}" olddefconfig
    make ARCH=arm CROSS_COMPILE="${CROSS_COMPILE}" -j"$(nproc)" zImage
    make ARCH=arm CROSS_COMPILE="${CROSS_COMPILE}" sony/vita1000.dtb sony/vita2000.dtb sony/pstv.dtb
    
    cp arch/arm/boot/zImage "${LINUX_OUT}/zImage"
    cp arch/arm/boot/dts/sony/vita1000.dtb "${LINUX_OUT}/vita1000.dtb"
    cp arch/arm/boot/dts/sony/vita2000.dtb "${LINUX_OUT}/vita2000.dtb"
    cp arch/arm/boot/dts/sony/pstv.dtb "${LINUX_OUT}/pstv.dtb"
    cp arch/arm/boot/dts/sony/vita1000.dtb "${LINUX_OUT}/vita.dtb"
fi

echo "=== Linux 6.12 Kernel Build Completed Successfully! ==="
ls -lh "${LINUX_OUT}/zImage" "${LINUX_OUT}"/*.dtb
