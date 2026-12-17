#!/usr/bin/env bash
set -euo pipefail

# build_release.sh: Builds the full LinuxOnVita system and packages it into a
# distributable zip file suitable for uploading to GitHub Releases.
#
# Wi-Fi credentials are intentionally NEVER included in the release zip.
# Users must add their own wpa_supplicant.conf to ux0:linux/ after flashing.

export FORCE_UNSAFE_CONFIGURE=1
export IS_RELEASE_BUILD=1

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="/build"
OUTPUT_DIR="${BUILD_DIR}/output"
RELEASE_DIR="${OUTPUT_DIR}/release"

git config --global --add safe.directory "${BUILD_DIR}" 2>/dev/null || true

# Determine version: check VERSION env var, exact git tag, git branch, or date
VERSION="${VERSION:-$(git -C "${BUILD_DIR}" describe --tags --exact-match 2>/dev/null \
    || git -C "${BUILD_DIR}" branch --show-current 2>/dev/null \
    || git -C "${BUILD_DIR}" describe --tags --abbrev=4 2>/dev/null \
    || date +"%Y%m%d")}"

RELEASE_NAME="LinuxOnVita-release-${VERSION}"
RELEASE_ZIP="${OUTPUT_DIR}/${RELEASE_NAME}.zip"
RELEASE_VPK="${OUTPUT_DIR}/LinuxOnVita.vpk"

echo "========================================================="
echo " LinuxOnVita Public Release Build"
echo " Version: ${VERSION}"
echo " Assets:  ${RELEASE_ZIP}"
echo "          ${RELEASE_VPK}"
echo "========================================================="
echo ""

# Step 1: Full build
echo "[1/3] Building all components..."
"${SCRIPT_DIR}/build_all.sh"

# Step 2: Assemble clean release directory
echo ""
echo "[2/3] Assembling release package..."
rm -rf "${RELEASE_DIR}"
mkdir -p "${RELEASE_DIR}/ux0/linux" "${RELEASE_DIR}/ux0/app"

# Copy kernel, DTBs, and loaders (rootfs is embedded directly inside zImage)
cp "${OUTPUT_DIR}/ux0/linux/"*.skprx   "${RELEASE_DIR}/ux0/linux/" 2>/dev/null || true
cp "${OUTPUT_DIR}/ux0/linux/"*.bin     "${RELEASE_DIR}/ux0/linux/" 2>/dev/null || true
cp "${OUTPUT_DIR}/ux0/linux/"zImage    "${RELEASE_DIR}/ux0/linux/" 2>/dev/null || true
cp "${OUTPUT_DIR}/ux0/linux/"*.dtb     "${RELEASE_DIR}/ux0/linux/" 2>/dev/null || true

# Copy LiveArea launcher app folder (unpacked)
cp -r "${OUTPUT_DIR}/ux0/app/LNXONVITA" "${RELEASE_DIR}/ux0/app/" 2>/dev/null || true

# Copy standalone LinuxOnVita.vpk into the release package and to output/
if [ -f "${OUTPUT_DIR}/vpk/LinuxOnVita.vpk" ]; then
    cp "${OUTPUT_DIR}/vpk/LinuxOnVita.vpk" "${RELEASE_DIR}/LinuxOnVita.vpk"
    cp "${OUTPUT_DIR}/vpk/LinuxOnVita.vpk" "${RELEASE_VPK}"
fi

# Include the clean wpa_supplicant template so users know what to edit
cat > "${RELEASE_DIR}/ux0/linux/wpa_supplicant.conf" << 'EOF'
# LinuxOnVita Wi-Fi Configuration
# ================================
# Edit this file with your Wi-Fi credentials before booting Linux,
# or connect during the first-launch setup wizard or NetworkManager.

ctrl_interface=/var/run/wpa_supplicant
update_config=1

network={
    ssid="YourWiFiNetworkName"
    psk="YourWiFiPassword"
    key_mgmt=WPA-PSK
}
EOF

# Include an install instructions text file
cat > "${RELEASE_DIR}/INSTALL.txt" << EOF
LinuxOnVita ${VERSION} - Installation Instructions
==========================================================

1. Copy 'LinuxOnVita.vpk' to your PS Vita (e.g. 'ux0:LinuxOnVita.vpk')
   using VitaShell (via USB or FTP mode).

2. In VitaShell, navigate to 'LinuxOnVita.vpk', press CROSS (X) to install,
   and confirm all prompts (including extended permissions).

3. Return to the LiveArea home screen and open the 'LinuxOnVita' bubble.

4. Follow the 4-step guided installer in the LinuxOnVita app:
   - Hardware Check: verifies your PS Vita or PSTV model.
   - Storage Selection: choose ux0: (SD2Vita) or ur0: (internal storage).
   - Install: copies the Linux 6.12 kernel, Device Tree blobs, and loaders.
   - Finish: tap 'Boot Linux Now' (or press CROSS X) to launch Linux.

5. On your first boot into Linux, the graphical setup wizard will guide you
   through configuring Alpine Linux (Desktop or CLI mode), Wi-Fi, your user
   account, and swap/zRAM memory settings.

UPDATING FROM AN EARLIER VERSION:
After installing the new 'LinuxOnVita.vpk' and opening the app, run the
installer flow to update the Linux boot files (zImage, Device Tree blobs,
and baremetal loaders) on your storage drive before booting.

STORAGE NOTE:
An official Sony memory card is NOT required. LinuxOnVita pre-stages the Linux
kernel and Device Tree directly in physical DRAM, allowing direct baremetal boot
from SD2Vita (ux0:) or internal eMMC storage (ur0:).

Full documentation: https://github.com/devwithzachary/LinuxOnVita
EOF

# Step 3: Package release archive
# Ensure 'zip' is available (may not be in older image builds; Dockerfile now includes it)
if ! command -v zip >/dev/null 2>&1; then
    echo "[3/3] 'zip' not found - installing..."
    apt-get install -y --no-install-recommends zip >/dev/null 2>&1 || true
fi

if command -v zip >/dev/null 2>&1; then
    echo "[3/3] Creating release zip: ${RELEASE_ZIP}"
    rm -f "${RELEASE_ZIP}"
    cd "${RELEASE_DIR}"
    zip -r "${RELEASE_ZIP}" . -x "*.DS_Store"

    echo ""
    echo "========================================================="
    echo " Release assets ready!"
    echo " 1. Full Release Zip: ${RELEASE_ZIP}"
    SIZE=$(du -sh "${RELEASE_ZIP}" | cut -f1)
    echo "    Size: ${SIZE}"
    if [ -f "${RELEASE_VPK}" ]; then
        VPK_SIZE=$(du -sh "${RELEASE_VPK}" | cut -f1)
        echo " 2. Standalone VPK:  ${RELEASE_VPK}"
        echo "    Size: ${VPK_SIZE}"
    fi
    echo ""
    echo " Contents of ${RELEASE_NAME}.zip:"
    unzip -l "${RELEASE_ZIP}" | tail -n +4 | head -n -2
    echo "========================================================="
else
    # Fallback: tar.gz (always available)
    RELEASE_TAR="${OUTPUT_DIR}/${RELEASE_NAME}.tar.gz"
    echo "[3/3] 'zip' unavailable - falling back to tar.gz: ${RELEASE_TAR}"
    cd "${RELEASE_DIR}"
    tar -czf "${RELEASE_TAR}" .
    echo ""
    echo "========================================================="
    echo " Release package ready (tar.gz fallback)!"
    echo " File: ${RELEASE_TAR}"
    SIZE=$(du -sh "${RELEASE_TAR}" | cut -f1)
    echo " Size: ${SIZE}"
    echo " Note: Rebuild the Docker image ('./build.sh image') to get .zip output next time."
    echo "========================================================="
fi
