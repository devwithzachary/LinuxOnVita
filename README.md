# LinuxOnVita - Complete Handheld Linux Distribution for PS Vita

[![PS Vita](https://img.shields.io/badge/Platform-PlayStation%20Vita-blue.svg)](https://en.wikipedia.org/wiki/PlayStation_Vita)
[![Kernel](https://img.shields.io/badge/Kernel-Linux%206.12-orange.svg)](https://kernel.org)
[![Architecture](https://img.shields.io/badge/Architecture-ARMv7--A%20(Cortex--A9)-green.svg)](https://developer.arm.com/Processors/Cortex-A9)
[![Discord](https://img.shields.io/badge/Discord-Join%20Community-5865F2.svg?logo=discord&logoColor=white)](https://discord.gg/QdT9yCrKmV)
[![License: GPL-3.0](https://img.shields.io/badge/License-GPL--3.0-blue.svg)](LICENSE)

A complete distribution, automated build environment, and userland for running **Linux 6.12** and **Alpine Linux 3.25** on hacked PlayStation Vita consoles (PS Vita 1000 OLED, PS Vita 2000 Slim LCD, and PlayStation TV VTE-1000) running [HENlo](https://vita.hacks.guide/using-henlo) / HENkaku / Enso 3.60 or 3.65.

LinuxOnVita turns your console into a **standalone, interactive handheld or TV Linux system** with a Material Design 3 launcher and first-launch setup wizard, hardware 2D/3D PowerVR SGX543MP4+ GPU acceleration, native stereo audio, live battery fuel gauge and thermal telemetry, OLED/LCD hardware sleep, standard Linux networking and Bluetooth tools, and full `apk` package management.

---

## Documentation & Roadmap

> [!TIP]
> * Looking for the complete manual? Read the **[Complete User Guide](USER_GUIDE.md)** for walkthroughs on installation, the guided first-launch setup wizard, XFCE4 Desktop and Alpine CLI modes, gamepad and USB controls, audio, battery and sleep, `vita-extras`, and troubleshooting.
> * Want to see upcoming milestones? Check out the **[Project Roadmap](ROADMAP.md)** for `v2.1.0` through `v2.4.0`.

---

## Features

- **Direct Alpine Linux 3.25 Boot (`XFCE4 Desktop` or `Alpine CLI`):** Boots straight into your persistent Alpine Linux environment with an animated Material Design 3 boot splash (`vita-splash`), pressing `SELECT` at boot to reveal live kernel and init logs.
- **Guided 8-Step First-Launch Installer (`vita-installer`):** Touch, gamepad, mouse, and USB-keyboard driven setup wizard for Wi-Fi / Ethernet onboarding, Desktop vs CLI selection, storage image creation or in-place upgrade, ZRAM + swap sizing, user account creation, and optional software bundles.
- **PowerVR SGX543MP4+ 2D & 3D GPU (`vita-drm` + `vita-gles`):** Kernel DRM/KMS display across OLED, LCD, and PSTV 720p HDMI, PTLA 2D Xorg EXA/Xv acceleration (`xf86-video-vita`), 56 MB CDRAM + 256 MB BIF MMU DRAM GPU heaps, GPU DVFS (111-222 MHz), hardware 8-bit stencil, and drop-in `libEGL`, `libGLESv2`, `libGLESv1_CM`, and desktop `libGL`.
- **Native Audio (`vita-audio` + PipeWire):**
  - **PS Vita 1000 / 2000:** Wolfson `WM1803E` stereo speakers, 3.5mm headphones with automatic jack switching, built-in microphone, physical volume buttons, and PipeWire mixer integration.
  - **PlayStation TV:** Native HDMI digital audio (`ADV7533` + Kermit `SPDIF`) over your TV or monitor speakers.
- **Low-Latency Kernel, 222 MHz BUS & Opt-In 500 MHz CPU (`vita-cpu`):** Preemptible Linux 6.12 kernel (`PREEMPT`, `HIGH_RES_TIMERS`, `NO_HZ_IDLE`, `HZ_300`, MGLRU, LZ4/ZSTD zRAM, `schedutil`), 222 MHz System BUS, and an opt-in 500 MHz CPU boost mode exposed in `vita-cpu`, `vita-cpu-gui`, and `vita-config`.
- **9-Axis Motion Sensors (`vita-motion`):** Internal 3-axis accelerometer, 3-axis gyroscope, and 3-axis compass exposed via Linux `IIO` and `evdev` (with auto-standby) on PS Vita 1000 (`Barkley` SPI1) and PS Vita 2000 (`MPU-6500` + `AK09911`).
- **PS Vita 1000/2000 USB 2.0 Gadget (`vita-udc`):** High-Speed ConfigFS USB gadget modes managed via `vita-usb-gadget`, `vita-usb-gui`, or `vita-config` (CDC NCM and RNDIS Ethernet, ACM serial console, composite NCM+ACM, mass storage, and FunctionFS).
- **PlayStation TV USB Host & Wired Ethernet:** Rear USB-A Host port (`EHCI`/`OHCI` + `phy-vita-usb`) supporting USB keyboards, mice, touchscreens, gamepads (DualShock 3/4/DualSense, Nintendo Switch, Xbox), USB audio DACs (`SND_USB_AUDIO`), and USB drives, plus built-in Realtek `RTL8152` wired Ethernet (`eth0`).
- **Syscon Battery Fuel Gauge, Thermals & Hardware Sleep (`vita-battery`, `vita-powerd`):** Live battery percentage, remaining runtime, voltage, current draw, cycle count, charging status, and battery/PMIC temperature sensors (`lm-sensors`), plus short-press Power button hardware display sleep (MIPI DCS Sleep In, 111 MHz CPU, 41 MHz GPU, audio standby).
- **Standard Linux Desktop & System Tray:** XFCE4 desktop with the Material Design 3 `Vita-Cobalt-MD3` theme, NetworkManager (`nm-applet` / `nmtui`), BlueZ (`blueman-manager` / `bluetoothctl`), PipeWire (`pavucontrol`), and native C MD3 utilities (`vita-welcome-gui`, `vita-cpu-gui`, `vita-usb-gui`, `vita-power-gui`).
- **On-Demand Optional Extras (`vita-extras`):** Keep the base image lean and install optional bundles only when needed (`webui` Web Management Portal on port 8080, `gputools`, `vpn` WireGuard/TUN tools, and `games`).
- **Sony Memory Card Independence & Storage Safety:** Boot directly from SD2Vita (`ux0:`) or internal eMMC (`ur0:`) via in-memory kernel pre-staging, with Vita partitions mounted read-only by default.
- **Automated Docker Build:** Build the entire distribution (RootFS, Linux 6.12 kernel, loaders, and `LinuxOnVita.vpk`) with `./build.sh all`.

---

## Quick Installation

### Prerequisites
1. **Custom Firmware:** PS Vita 1000 (OLED), PS Vita 2000 (Slim LCD), or PlayStation TV (VTE-1000) running **3.60 or 3.65** with HENkaku / Enso (see [vita.hacks.guide](https://vita.hacks.guide)).
2. **Enable Unsafe Homebrew (Critical):**
   - Open **Settings** -> **HENkaku Settings** -> check **Enable Unsafe Homebrew**. If unchecked, the loader plugin will fail with error `0x8002D003`.
3. **Supported Storage (SD2Vita or Internal eMMC):**
   - **No Sony memory card required!** Linux boot files and your persistent Alpine image can live on **SD2Vita (`ux0:`)** or **internal system storage (`ur0:`)**.

> [!WARNING]
> **Kernel Plugin Compatibility - Read Before Installing**
>
> LinuxOnVita is developed and tested primarily on **PS Vita 1000 (OLED), PS Vita 2000 (Slim), and PlayStation TV (3.65 Enso)** without conflicting kernel hooks.
>
> Several users have reported **boot loops on return to VitaOS** after running Linux when USB streaming, storage remapping, or other kernel-level plugins are active. Known problematic plugins include:
> - **VitaUSBStream** (and related streaming plugins)
> - **YAMT** (Yet Another Mount Tool) and **StorageMgr**
> - Any other `*KERNEL*` section plugin that hooks USB, storage, or partition remapping
>
> **If you experience a boot loop after using LinuxOnVita:**
> 1. Hold the **L trigger** while powering on to temporarily bypass all taiHEN plugins and boot to the LiveArea.
> 2. Open **VitaShell** and navigate to `ur0:tai/config.txt` (or `ux0:tai/config.txt`).
> 3. Comment out or remove the offending kernel plugin lines (prefix with `#`).
> 4. Save and reboot normally.

> [!WARNING]
> **MicroSD Card Backup Notice for SD2Vita Users**
>
> **Always back up your SD2Vita microSD card before testing baremetal Linux or experimental homebrew.**
>
> Baremetal OS execution bypasses VitaOS storage drivers. LinuxOnVita minimizes storage risk by mounting partitions **read-only by default**, flushing filesystems before reset, and pre-staging boot files in DRAM, but hardware hangs can happen. Always keep a backup of important data.

### Installation Steps
1. Download **`LinuxOnVita.vpk`** from the [GitHub Releases page](https://github.com/devwithzachary/LinuxOnVita/releases).
2. Transfer `LinuxOnVita.vpk` to your console using VitaShell (USB or FTP) and press **CROSS (X)** to install it.
3. Launch **LinuxOnVita** from the LiveArea.
4. Select your target storage partition (`ux0:` for SD2Vita or `ur0:` for internal storage) and press **CROSS (X)** on **Launch Linux** (or **TRIANGLE** to reinstall/update boot files after upgrading the VPK).
5. On first boot, follow the 8-step **LinuxOnVita Setup** wizard to connect to Wi-Fi/Ethernet, choose **Alpine Desktop** or **Alpine CLI**, pick your image size, create your account, and boot straight into Alpine Linux.

For full usage instructions, gamepad shortcuts, and troubleshooting, see the **[Complete User Guide](USER_GUIDE.md)**.

---

## Hardware Support Matrix

| Hardware Subsystem | Status | Implementation Details |
| :--- | :--- | :--- |
| **CPU & DVFS** | **Working** | Quad-core ARM Cortex-A9 SMP + `vita-cpufreq` (111-444 MHz + opt-in 500 MHz boost, 222 MHz BUS, `schedutil`) |
| **Display & Video Overlay** | **Working** | `vita-drm` atomic KMS, IFTU Plane A/B (YUV420/NV12 scaling), 960x544 OLED/LCD & 1280x720 PSTV HDMI |
| **Backlight Control** | **Working (2000 LCD)** | Dynamic I2C PWM backlight on PS Vita 2000 (`vita-brightness`); OLED fixed at Level 15 Gamma |
| **2D & 3D GPU (SGX543MP4+)** | **Working** | PTLA 2D EXA/Xv, 56 MB CDRAM + 256 MB DRAM MMU heaps, EGL 1.5, GLES 2.0/1.1, Desktop OpenGL 1.x, 8-bit stencil |
| **On-Board Audio (Vita)** | **Working** | `WM1803E` (`I2C0`) + Kermit `I2S7`/`I2S1` + `DMAC4` + PipeWire (speakers, 3.5mm auto-jack, mic) |
| **HDMI Audio (PSTV)** | **Working** | `ADV7533` (`I2C1`) + Kermit `SPDIF` + `DMAC4` + PipeWire (`PS TV HDMI Audio`) |
| **PSTV USB Host & Ethernet** | **Working** | Rear USB-A Host (`EHCI`/`OHCI` + `phy-vita-usb` for HID, PS/Nintendo/Xbox gamepads, USB audio DACs, storage) + `RTL8152` Ethernet (`eth0`) |
| **Controls, Touch & RTC** | **Working** | `vita-buttons` (buttons + dual sticks), `vita-syscon-ts` (front/rear touch), `rtc-vita` |
| **Storage (eMMC / SD2Vita)** | **Working** | `sdhci-vita` on `SDIF0` (internal eMMC) and `SDIF1` (SD2Vita microSD), read-only by default |
| **Wi-Fi & Bluetooth** | **Working** | Marvell 88W8787 (`mwifiex_sdio` + NetworkManager, `btmrvl_sdio` + BlueZ/Blueman) |
| **Battery, Thermals & Sleep** | **Working** | Syscon fuel gauge (`power_supply`), `vita_thermal` `hwmon`, `softdog`, and SPI2 OLED/LCD display sleep |
| **6-Axis IMU & Compass (`vita-motion`)** | **Working (`v2.1.0`)** | Barkley SPI1 (1000) & MPU-6500/AK09911 (2000), IIO & evdev with auto-standby |
| **Vita USB 2.0 Gadget (`vita-udc`)** | **Working (`v2.1.0`)** | Kermit High-Speed UDC + ConfigFS (`ncm`, `rndis`, `serial`, `composite`, `mass-storage`, `FunctionFS`) |
| **Venezia H.264 Codec DSP** | **Planned (`v2.2.0`)** | `v4l2_m2m` hardware H.264 decode |
| **Sony Memory Card (MSIF) & Cameras** | **Planned (`v2.3.0`)** | Official Sony Memory Card (`MSIF`) and V4L2 cameras |

---

## Building from Source (Docker)

You can build the entire distribution (RootFS, Linux 6.12 kernel, baremetal loaders, and VPK) using Docker:

```bash
git clone https://github.com/devwithzachary/LinuxOnVita.git
cd LinuxOnVita

# One-time Docker image setup
./build.sh image

# Build RootFS, Kernel, Loaders, and output/LinuxOnVita.vpk
./build.sh all

# Package release archives (output/LinuxOnVita-release-<version>.zip)
./build.sh release
```

---

## Troubleshooting

* **Error `0x8002D003` when launching LinuxOnVita:**
  Unsafe Homebrew is disabled. Enable **Settings -> HENkaku Settings -> Enable Unsafe Homebrew**.
* **Viewing live boot logs:**
  Press **SELECT** during the boot splash screen to reveal live kernel and init logs on screen, or inspect `/mnt/ux0/linux/boot-debug.log` (or `/tmp/boot-init.log`) after booting.
* **Frozen on `Uncompressing Linux... done, booting the kernel`:**
  Reinstall/update boot files by pressing **TRIANGLE** in the `LinuxOnVita` app so `vita.dtb` matches your console model (1000, 2000, or PSTV).
* **Boot loop when returning to VitaOS:**
  Hold **L trigger** on power-on to bypass plugins, then comment out conflicting `*KERNEL*` plugins (such as `VitaUSBStream`, `YAMT`, or `StorageMgr`) in `ur0:tai/config.txt` or `ux0:tai/config.txt`.

---

## Credits & Upstream Sources

- **[incognitojam](https://github.com/incognitojam)** - [vita-linux-port](https://github.com/incognitojam/vita-linux-port) and [linux_vita (6.12)](https://github.com/incognitojam/linux_vita).
- **[xerpi (Sergi Granell)](https://github.com/xerpi)** - Original PS Vita baremetal Linux loader and `libbaremetal`.
- **[DvaMishkiLapa](https://github.com/DvaMishkiLapa)** - [vita_plugin_linux_loader](https://github.com/DvaMishkiLapa/vita_plugin_linux_loader).
- **[Team Molecule & taiHEN](https://github.com/henkaku)**, **[VitaSDK](https://vitasdk.org/)**, and **[Bootlin](https://toolchains.bootlin.com/)**.

---

## Community, Contributing & AI Policy

Join our **[Discord Community](https://discord.gg/QdT9yCrKmV)** or open an issue on the **[GitHub Issue Tracker](https://github.com/devwithzachary/LinuxOnVita/issues)**.
Please review our **[AI Usage Policy](AI.md)** before submitting pull requests.

---

## Support the Project

<div align="center">
  <a href="https://www.patreon.com/DevWithZachary"><img src="https://img.shields.io/badge/Patreon-Become%20a%20Patron-F96854.svg?logo=patreon&logoColor=white&style=for-the-badge" alt="Patreon" /></a>
  &nbsp;
  <a href="https://www.buymeacoffee.com/devwithzachary"><img src="https://img.shields.io/badge/Buy%20Me%20a%20Coffee-Tip%20the%20Dev-FFDD00.svg?logo=buymeacoffee&logoColor=black&style=for-the-badge" alt="Buy Me a Coffee" /></a>
</div>

---

## License

LinuxOnVita is licensed under the [GNU General Public License v3.0](LICENSE) (GPL-3.0). Upstream source trees retain their respective licenses.
