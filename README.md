# LinuxOnVita - Complete Handheld Linux Distribution for PS Vita

[![PS Vita](https://img.shields.io/badge/Platform-PlayStation%20Vita-blue.svg)](https://en.wikipedia.org/wiki/PlayStation_Vita)
[![Kernel](https://img.shields.io/badge/Kernel-Linux%206.12-orange.svg)](https://kernel.org)
[![Architecture](https://img.shields.io/badge/Architecture-ARMv7--A%20(Cortex--A9)-green.svg)](https://developer.arm.com/Processors/Cortex-A9)
[![Discord](https://img.shields.io/badge/Discord-Join%20Community-5865F2.svg?logo=discord&logoColor=white)](https://discord.gg/QdT9yCrKmV)
[![License: GPL-3.0](https://img.shields.io/badge/License-GPL--3.0-blue.svg)](LICENSE)

A complete distribution, automated build environment, and handheld userland for running **Linux 6.12** on hacked PlayStation Vita consoles ([HENlo](https://vita.hacks.guide/using-henlo) / HENkaku / Ensō 3.60 & 3.65).

While original proof-of-concept projects proved that modern Linux can boot on the PS Vita SoC, they required specialized developer equipment such as soldered UART serial cables. LinuxOnVita bridges the gap into a **fully standalone, interactive handheld Linux device** with out-of-the-box touch typing, physical gamepad navigation, automated on-device Wi-Fi, memory-safe ZRAM swap, full package management (`apk`), and native framebuffer gaming.

<div align="center">
  <img src="screenshot5.png" alt="Lightweight IceWM Graphical Desktop and Handheld Welcome Guide" width="85%" /><br />
  <sub><b>Lightweight IceWM Graphical Desktop & Handheld Welcome Guide (<code>alpine-desktop</code>)</b></sub>
  <br /><br />
  <table>
    <tr>
      <td width="50%" align="center">
        <img src="screenshot.png" alt="Interactive Welcome Screen & On-Screen Touch Keyboard" /><br />
        <sub><b>Interactive Welcome Screen & Touch Keyboard</b></sub>
      </td>
      <td width="50%" align="center">
        <img src="screenshot2.png" alt="Native Framebuffer DOOM Running Full Screen (960x544)" /><br />
        <sub><b>Native Framebuffer DOOM (Full Screen 960x544)</b></sub>
      </td>
    </tr>
    <tr>
      <td width="50%" align="center">
        <img src="screenshot3.png" alt="Fastfetch Running inside Alpine Linux Chroot" /><br />
        <sub><b>Fastfetch & Package Management in Alpine Linux</b></sub>
      </td>
      <td width="50%" align="center">
        <img src="screenshot4.png" alt="Interactive On-Device Wi-Fi Setup (vita-wifi)" /><br />
        <sub><b>Interactive On-Device Wi-Fi Manager (<code>vita-wifi</code>)</b></sub>
      </td>
    </tr>
  </table>
</div>

---

## 📚 Documentation & Roadmap

> [!TIP]
> * Looking for the comprehensive user manual? Check out the **[Complete User Guide](USER_GUIDE.md)** for detailed walkthroughs on every built-in utility (`vita-wifi`, `vita-bluetooth`, `vita-webui`, `vita-brightness`, `vita-swap`, `vita-doom`, `alpine-desktop`), on-screen touch typing, physical gamepad controls, remote SSH access, and package management.
> * Want to see what is coming next? Check out the **[Project Roadmap](ROADMAP.md)** for upcoming release plans from v1.4.0 through v1.8.0 and beyond.

---

## ✨ Features

- **Hardware 2D Graphics & Video Acceleration (`vita-gpu`):** Kernel DRM/KMS display and PowerVR SGX543MP4+ 2D acceleration across PS Vita 1000, PS Vita 2000, and PlayStation TV, paired with a custom Xorg EXA 2D and XVideo driver in `alpine-desktop`, an interactive CPU-vs-GPU benchmark utility, and a bundled H.264 Big Buck Bunny test clip.
- **Web-Based Management Portal & Wireless File Transfer (`vita-webui`):** Zero-dependency native HTTP server listening on port 8080 (`http://vita.local:8080` or `http://<VITA_IP>:8080`) featuring live telemetry dashboards (CPU, RAM, storage, Wi-Fi), drag-and-drop file transfers directly to `/mnt/ux0/` with storage protection auto-elevation, an in-browser web terminal, and hardware controls.
- **Handheld Control Center TUI (`vita-config` / `config`):** Unified, interactive handheld configuration console (inspired by `raspi-config`) with live dashboard telemetry (Hardware Model, CPU Profile, Wi-Fi, Bluetooth, Storage, Display) and submenus for networking, bluetooth, model-aware display backlight, CPU profiles, storage safety, and desktop preferences.
- **Bluetooth Subsystem & Peripheral Manager (`vita-bluetooth`):** Marvell 88W8787 combo Bluetooth driver enablement (`CONFIG_BT_MRVL_SDIO=y`) with BlueZ 5 daemon, automatic discovery, one-touch peripheral pairing (keyboards, mice, gamepads, audio), and desktop GUI integration.
- **Interactive First-Boot Setup Wizard (`vita-setup`):** Automated guided onboarding wizard on first boot for Wi-Fi scanning, storage protection mode selection, ZRAM memory optimization, permanent Alpine container creation, desktop autostart, and PS Button LED configuration.
- **Display Sleep, Auto-Dimming & Power Management (`vita-powerd`):** OLED and LCD burn-in protection daemon with 3-minute dimming, 5-minute display blanking / sleep (keeping background tasks running), and Power button sleep / graceful shutdown integration.
- **Hardware Power & Dynamic CPU Frequency Scaling (`vita-cpu` / `vita-power`):** Dynamic clock frequency control across 111, 166, 222, 333, and 444 MHz operating points via native kernel driver (`vita-cpufreq`), standard cpufreq governors, CLI utility, native C + X11 GUI (`vita-cpu-gui`), and an IceWM desktop taskbar widget.
- **PlayStation Button Blue LED Control (`vita-led`):** Native hardware LED control supporting heartbeat pulse, storage/disk I/O activity, solid glow, or low-distraction disabled mode.
- **Sony Memory Card Independence:** Boot Linux directly from SD2Vita (`ux0:`) or internal eMMC storage (`ur0:`) without requiring a proprietary Sony memory card, powered by in-memory kernel pre-staging.
- **Touchscreen Graphical Bootstrapper & In-App Update Checker (`LinuxOnVita.vpk`):** Modern touch-driven handheld UI with double-buffered tear-free rendering at 60 FPS, smart partition recommendation badges (`ux0:` SD2Vita, `ur0:` internal eMMC), modal progress dialogs, a full-screen graphical boot log viewer, and built-in GitHub release update checking with one-click download directly to `ux0:data/LinuxOnVita.vpk` via `libcurl`.
- **Virtual Network Tunnels & Mesh VPNs (`CONFIG_TUN` & WireGuard):** Built-in kernel support for TUN devices and WireGuard, enabling Tailscale, ZeroTier, and secure overlay networks, plus the native `vita-tun` management tool.
- **Built-in Touch Keyboard (`fbkeyboard`):** Type directly on the console screen with an on-framebuffer virtual keyboard featuring dual ABC / ?123 layouts, Caps Lock double-tap, long-press key repeat, hardware PS button visibility toggle, and damage auto-healing.
- **Physical Gamepad Navigation (`vita-input-mapper`):** Complete console shell and desktop navigation with D-Pad, face buttons, Select mapped to Escape (`KEY_ESC`), Start mapped to Enter/Super, Volume buttons for backlight stepping, and shoulder triggers synthesized through `/dev/uinput`.
- **Fixed Controller Logic:** Corrected inverted button mask issues and initialized analog sticks via Syscon for smooth twin-stick controls in games and terminal navigation.
- **Full Display Brightness:** Patched baremetal bootloaders to initialize displays at 100% brightness on both OLED and LCD models, plus runtime backlight adjustment on PS Vita 2000 via `vita-brightness`.
- **Interactive Wi-Fi Manager, Native X11 GUI & System Tray Applet (`vita-wifi`):** Scan, connect, and switch wireless networks directly on the console with an ASCII signal table, instant-render native C + X11 GUI (`vita-wifi-gui`), and an IceWM system tray applet (`vita-wifi-widget`) with real-time signal strength indicators and an automatic background reconnection daemon (`vita-wifi-daemon`). Saves credentials permanently while respecting read-only storage safety.
- **Fast Boot & OpenSSH:** Boots straight into the Linux terminal. Wi-Fi connects automatically with OpenSSH and mDNS (`vita.local`), ready in ~12 seconds.
- **Alpine Linux Chroot (`alpine-chroot`):** Run an isolated, persistent Alpine Linux userland on storage with full `apk add` package management and automated space pre-allocation checks.
- **Turnkey Graphical Desktop & Autostart (`alpine-desktop`, `vita-autostart`):** Run an ultra-lightweight IceWM desktop environment on `/dev/fb0` with analog mouse emulation, touchscreen gestures, bundled apps, and the option to boot directly into the desktop with a 3-second failsafe countdown.
- **Compressed ZRAM & Memory Safety (`vita-swap`):** Zero-latency LZ4 compressed RAM swap expands usable memory from 512MB to ~768MB-1GB, preventing Out-Of-Memory (OOM) crashes during heavy package installs, Python scripts, or C compilation. Includes physical SD card swapfile auto-mounting.
- **Storage Auto-Mounting & Protection:** Automatically detects and mounts SD2Vita (`/mnt/ux0`), internal memory (`/mnt/ur0`), and secondary storage (`/mnt/uma0`) in read-only mode by default to prevent filesystem corruption and database rebuilds.
- **Framebuffer DOOM (`vita-doom`):** Pre-installed pure-C `fbdoom` engine with twin-stick controls, analog deadzones, and input isolation.
- **Automated Docker Build:** Build the entire stack (kernel, rootfs, loaders, and VPK) with a single command (`./build.sh all`).

---

## 📦 Quick Installation

### Prerequisites
1. **Custom Firmware:** Any PS Vita (1000 OLED, 2000 Slim, or PlayStation TV) running **3.60 or 3.65** with HENkaku / Ensō (see [vita.hacks.guide](https://vita.hacks.guide)).
2. **Enable Unsafe Homebrew (Critical):**
   - Open **Settings** -> **HENkaku Settings** -> check **Enable Unsafe Homebrew [✓]**. If unchecked, the loader plugin will fail with error `0x8002D003`.
3. **Supported Storage (SD2Vita or Internal eMMC):**
   - **No Sony memory card required!** Linux boot files and runtime storage can be installed directly to your **SD2Vita** (`ux0:`) or internal system storage (**`ur0:`**).
   - *Note on Sony Memory Cards:* The proprietary Sony memory card interface (MSIF) cannot be detected or accessed by Linux at runtime. You do not need an official Sony memory card to install or boot Linux.

> [!WARNING]
> **Kernel Plugin Compatibility - Read Before Installing**
>
> LinuxOnVita is developed and tested on a **PS Vita 1000 (OLED) running 3.65 Ensō with no additional plugins or mods installed**. Behaviour on other configurations is not guaranteed.
>
> Several users have reported **boot loops on return to VitaOS** after running Linux when USB streaming, storage remapping, or other kernel-level plugins are active. Known problematic plugins include:
> - **VitaUSBStream** (and related streaming plugins)
> - **YAMT** (Yet Another Mount Tool) and **StorageMgr**
> - Any other `*KERNEL*` section plugin that hooks USB, storage, or partition remapping
>
> These plugins re-initialise hardware at startup. Because the baremetal loader reconfigures the MSIF memory card controller and USB subsystem directly during Linux boot, some plugins can encounter unexpected hardware state on the return reboot and crash.
>
> **If you experience a boot loop after using LinuxOnVita:**
> 1. Hold the **L trigger** while powering on to temporarily bypass all taiHEN plugins and boot to the LiveArea.
> 2. Open **VitaShell** and navigate to `ur0:tai/config.txt` (or `ux0:tai/config.txt`).
> 3. Comment out or remove the offending kernel plugin lines (prefix with `#`).
> 4. Save and reboot normally.
>
> If you are running a heavily modded Vita with multiple kernel plugins, consider testing LinuxOnVita on a cleaner setup first.

> [!WARNING]
> **MicroSD Card Backup Notice for SD2Vita Users**
>
> **Always back up your SD2Vita microSD card before testing baremetal Linux or experimental homebrew.**
>
> Baremetal OS execution bypasses VitaOS storage drivers and low-level power safeguards. If an experimental kernel boot hangs and requires a 30-second hard power-off (holding the Power button), lower-end or budget microSD cards (particularly cards lacking power-loss protection capacitors) can suffer FTL (Flash Translation Layer) controller lockups where the internal controller panics and all sectors return `0xFF`.
>
> LinuxOnVita minimizes storage risk by mounting partitions **read-only by default**, executing synchronous device-level filesystem flushes (`sceIoSync` / `ksceIoSync`) and hardware settling delays prior to Syscon soft-reset, and pre-staging boot files directly in DRAM. However, hardware hangs can happen with early software. Always maintain a full backup of your microSD card image or vital data.

> [!TIP]
> **Storage & SD Card Safety Protection**
> LinuxOnVita automatically mounts your SD2Vita (`ux0:`) and internal eMMC (`ur0:`) partitions in **read-only mode by default**. This ensures VitaOS database files and exFAT/FAT volumes are never marked dirty or exposed to write interruptions during reboots or crashes. To temporarily enable write access, run `vita-storage rw ux0`, and always reboot cleanly using `vita-reboot`.

### Installation Steps
1. Download **`LinuxOnVita.vpk`** from the [GitHub Releases page](https://github.com/devwithzachary/LinuxOnVita/releases).
2. Transfer `LinuxOnVita.vpk` to your PS Vita using VitaShell (USB or FTP).
3. In VitaShell, highlight `LinuxOnVita.vpk` and press **CROSS (✕)** to install. You can install it to any partition (`ux0:`, `uma0:`, etc.) - it does not matter where the app itself lives.
4. Launch **LinuxOnVita** from the LiveArea.
5. **Select your target storage partition** in the touch GUI:
   - **SD2Vita Users (`ux0:`):** Tap `ux0:` (marked `[RECOMMENDED (SD2VITA)]`).
   - **Internal Storage Users (`ur0:`):** Tap `ur0:` (marked `[RECOMMENDED (INTERNAL)]`).
   - *Tip:* Tap `[+] SHOW ALL STORAGE DRIVES` if you wish to target secondary partitions (`uma0:`, `imc0:`, `xmc0:`).
6. Tap **[ BOOT LINUX ]** (or press **CROSS ✕**) to install the bundled boot files and boot straight into Linux!

> [!NOTE]
> **The VPK app location and the in-app partition selector are two independent things.**
> The partition you select inside the app is where the **Linux boot files** (kernel, loaders, device tree) are written (`ux0:linux/` or `ur0:linux/`). The app bubble itself can live on any partition on your LiveArea.


> [!IMPORTANT]
> **Updating from an Earlier Version:**
> If you already have an older version of LinuxOnVita installed, transfer and install the latest `LinuxOnVita.vpk` in VitaShell, launch the app, and press **TRIANGLE (△)** to reinstall and update the Linux setup (`<mount>/linux/`). Pressing CROSS (✕) immediately would otherwise boot the older kernel and loaders already on your memory card. To launch Linux with step-by-step diagnostic logging, press **SQUARE (□)** instead.

For full usage instructions, gamepad shortcuts, and Wi-Fi setup, see the **[Complete User Guide](USER_GUIDE.md)**.

---

## 🛠 Hardware Support Matrix

| Hardware Component | Status | Implementation Details |
| :--- | :--- | :--- |
| **CPU** | **Working** | Quad-core ARM Cortex-A9 MPCore (SMP active across all 4 cores) |
| **Display / Framebuffer** | **Working** | 960x544 OLED (Vita 1000) and LCD (Vita 2000) at 100% full brightness |
| **Backlight Control** | **Working (LCD)** | Dynamic PWM control via I2C bus 1 on PS Vita 2000; OLED fixed at 100% Level 15 Gamma |
| **Wi-Fi (Marvell SD8787)** | **Working** | `mwifiex_sdio` on SDIF2 with custom Ernie power sequencing and on-device `vita-wifi` |
| **Touchscreen** | **Working** | `vita-syscon-ts.c` multi-touch digitizer mapped via `evdev` for `fbkeyboard` |
| **Buttons & D-Pad** | **Working** | Patched `vita-buttons.c` driver with uniform active-low mask and `/dev/uinput` mapping |
| **Analog Sticks** | **Working** | Syscon `0x180` analog sampling enabled with deadzone filtering |
| **Storage (eMMC / ur0)** | **Working** | Auto-detected SCE partitions (`/dev/mmcblk0p1`-`p12`), `ur0` mounted at `/mnt/ur0` |
| **Storage (SD2Vita / ux0)** | **Working** | Powered via Syscon `0x888`, auto-mounted at `/mnt/ux0` (`/dev/mmcblk1p1`) |
| **Memory Expansion (ZRAM)** | **Working** | 256MB compressed LZ4 RAM swap pool with `vita-swap` management |
| **Storage (Sony Memory Card)** | **Not Supported** | Proprietary MSIF hardware not accessible in Linux; no Sony card required for boot or runtime |
| **Hardware Power & CPU Clocks** | **Working** | Dynamic frequency scaling (111-444 MHz) via `vita-cpufreq` and `vita-cpu` |
| **Power Management & Sleep** | **Working** | Automated dimming/sleep, burn-in protection, and power button shutdown (`vita-powerd`) |
| **PlayStation Blue LED** | **Working** | Dynamic triggers (heartbeat, disk I/O, activity, solid on/off) via `vita-led` |
| **Bluetooth** | **Working** | Marvell SD8787 (BT 2.1+EDR / 3.0+HS) via `btmrvl_sdio` with BlueZ 5, `vita-bluetooth` manager, and audio profiles |
| **Audio** | **Not yet supported** | Vita audio codec lacks an active Linux ALSA driver |
| **3D GPU Acceleration** | **Not supported** | PowerVR SGX543MP4+ lacks open-source Linux drivers (software rendering via simplefb) |

---

## 🔨 Building from Source (Docker)

You can build the entire distribution (RootFS, Linux 6.12 Kernel, baremetal loaders, and the VPK) using Docker:

### 1. Clone the Repository
```bash
git clone https://github.com/devwithzachary/LinuxOnVita.git
cd LinuxOnVita
```

### 2. Run the Automated Build System
```bash
# Build the Docker build environment container (one-time setup)
./build.sh image

# Build everything: RootFS, Kernel, Loaders, and LinuxOnVita.vpk
./build.sh all

# (Optional) Package a complete release archive
./build.sh release
```
All compiled outputs are saved to `output/`:
* `output/LinuxOnVita.vpk`: The all-in-one bootstrapper and installer.
* `output/ux0/linux/`: Standalone boot files (`zImage`, `vita1000.dtb`, `vita2000.dtb`, `payload.bin`, `baremetal-loader.skprx`).
* `output/LinuxOnVita-release-<version>.zip`: Distributable all-in-one release archive.

---

## ❓ Common Troubleshooting

* **Error `0x8002D003` when launching LinuxOnVita:**
  Unsafe Homebrew is disabled. On your Vita, go to **Settings** -> **HENkaku Settings** -> check **Enable Unsafe Homebrew**.
* **"Memory card not inserted" on boot:**
  This only occurs if using legacy loaders without pre-staging. Update `LinuxOnVita.vpk` to v1.4.0 or later and press **TRIANGLE (△)** to update your boot files, enabling in-memory pre-staging for direct SD2Vita (`ux0:`) or internal (`ur0:`) boot without a Sony memory card.
* **Frozen on `Uncompressing Linux... done, booting the kernel`:**
  The Device Tree blob does not match your hardware. In LinuxOnVita, reinstall boot files or ensure `vita1000.dtb` (OLED) or `vita2000.dtb` (LCD) is copied to `<mount>/linux/vita.dtb`.
* **Boot loop when returning to VitaOS after running Linux:**
  This is caused by a USB streaming or storage remapping kernel plugin (e.g. VitaUSBStream, YAMT, StorageMgr) conflicting with hardware state left by the baremetal loader. To recover: hold **L trigger** on power-on to bypass plugins, then open VitaShell, edit `ur0:tai/config.txt` (or `ux0:tai/config.txt`), and comment out or remove the offending `*KERNEL*` plugin entry. See the [compatibility warning above](#prerequisites) for the full explanation.

For additional help and step-by-step guidance, see the **[Complete User Guide](USER_GUIDE.md)**.

---

## 👏 Credits & Upstream Sources

This project builds upon the groundbreaking research and development of the PS Vita homebrew and Linux reverse-engineering community:

- **[incognitojam](https://github.com/incognitojam)**:
  - [vita-linux-port](https://github.com/incognitojam/vita-linux-port) - Modern Linux 6.12 port, Marvell Wi-Fi custom power sequencing (`pwrseq_vita_wlan.c`), High-Res timer fix, SCE eMMC partition driver, and Buildroot integration.
  - [linux_vita (6.12)](https://github.com/incognitojam/linux_vita) - Modernized Linux 6.12 kernel tree for PS Vita.
- **[xerpi (Sergi Granell)](https://github.com/xerpi)**:
  - Original Linux on PS Vita pioneer: [linux_vita](https://github.com/xerpi/linux_vita), [vita-baremetal-loader](https://github.com/xerpi/vita-baremetal-loader), [vita-libbaremetal](https://github.com/xerpi/vita-libbaremetal).
- **[DvaMishkiLapa](https://github.com/DvaMishkiLapa)**:
  - [vita_plugin_linux_loader](https://github.com/DvaMishkiLapa/vita_plugin_linux_loader) - Bootstrapper VPK with partition file verification.
- **[Team Molecule & taiHEN](https://github.com/henkaku)** - HENkaku jailbreak and taiHEN kernel framework.
- **[VitaSDK](https://vitasdk.org/)** - Open-source PlayStation Vita software development kit.
- **[Bootlin](https://toolchains.bootlin.com/)** - Precompiled ARMv7 cross-compilation toolchains.

---

## 🤝 Community, Contributing & AI Policy

Have questions, need help troubleshooting, or want to share photos and clips of Linux running on your Vita? Join our **[Discord Community](https://discord.gg/QdT9yCrKmV)**!

Contributions, bug reports, and feature requests are welcome! Feel free to join the discussion on Discord, check out the [issues page](https://github.com/devwithzachary/LinuxOnVita/issues), or submit a pull request.

Please review our **[AI Usage Policy](AI.md)** for guidelines on using AI coding assistants when contributing to this project. All code submitted must be thoroughly reviewed and personally owned by the human author; automated bot PRs are not accepted.

---

## ☕ Support the Project

If LinuxOnVita has been useful to you, consider supporting continued development:

<div align="center">
  <a href="https://www.patreon.com/DevWithZachary"><img src="https://img.shields.io/badge/Patreon-Become%20a%20Patron-F96854.svg?logo=patreon&logoColor=white&style=for-the-badge" alt="Patreon" /></a>
  &nbsp;
  <a href="https://www.buymeacoffee.com/devwithzachary"><img src="https://img.shields.io/badge/Buy%20Me%20a%20Coffee-Tip%20the%20Dev-FFDD00.svg?logo=buymeacoffee&logoColor=black&style=for-the-badge" alt="Buy Me a Coffee" /></a>
</div>

---

## 📄 License

LinuxOnVita is licensed under the [GNU General Public License v3.0](LICENSE) (GPL-3.0).
Upstream source trees (Linux kernel, Buildroot, VitaSDK) retain their respective licenses (GPLv2, MIT, BSD).
