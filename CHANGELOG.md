# Changelog

All notable changes to LinuxOnVita are documented here.
This project follows [Keep a Changelog](https://keepachangelog.com/en/1.0.0/) conventions.

## [v2.1.0] - 2026-12-22

### What's New
- Added an opt-in 500 MHz CPU overclock mode available from the CPU Power Profiles app, the console control center, and the command line.
- Added dynamic CPU frequency scaling as an optional power profile that adjusts clock speed automatically under load.
- Added full motion sensor support on PS Vita handhelds, exposing the built-in gyroscope, accelerometer, and compass for motion controls in games and streaming apps.
- Added USB Gadget mode on PS Vita handhelds so you can connect to a computer over the Vita USB cable as a wired USB network adapter, USB serial console, or USB mass storage device.
- Added a USB Gadget desktop app and console control center menu for switching USB modes on handheld consoles.
- Added expanded wired USB controller and USB audio interface support on PlayStation TV, including Nintendo, PlayStation, and Xbox controllers.
- Added NetSurf as an additional lightweight browser in the optional Browsers software bundle.

### What's Changed
- Tuned the Linux kernel for lower latency, smoother desktop responsiveness, better audio and frame pacing, and faster boot times.
- Raised the system memory bus clock to 222 MHz and improved low-memory handling for smoother multitasking and desktop performance.
- Expanded built-in kernel capabilities with IPv6 networking, container resource controls, crash log persistence, and overlay and compressed filesystem support.
- Refreshed the documentation, user guide, and roadmap for v2.1.0.
- Updated the Vita launcher app and package metadata to v2.1.0.

### What's Fixed
- Fixed administrator permissions and password handling when creating a user account during first-launch Alpine Linux setup.
- Fixed desktop joystick cursor movement and right-stick scrolling failing to stay active reliably.
- Fixed the BadWolf web browser failing to start cleanly on PS Vita.

## [v2.0.0] - 2026-12-17

### What's New
- Added a guided 4-step installer inside the Vita launcher app for checking hardware, choosing storage, installing boot files, and launching Linux.
- Added a guided 8-step first-launch setup wizard supporting touch, gamepad, mouse, and USB keyboard input to configure Wi-Fi or wired Ethernet, desktop or command-line mode, storage sizing, swap memory, user accounts, and optional extras.
- Added direct Alpine Linux 3.25 boot with an animated boot splash screen so your console starts straight into your persistent desktop or command-line environment.
- Added native stereo audio playback and recording on PS Vita handhelds with built-in speakers, automatic 3.5mm headphone switching, built-in microphone support, desktop volume controls, and physical volume button support.
- Added PlayStation TV HDMI digital audio output, rear USB Host support for keyboards, mice, touchscreens, gamepads, and storage devices, and built-in wired Ethernet support.
- Added live battery fuel gauge monitoring on handheld consoles with charge percentage, remaining runtime, voltage, current draw, charging state, and battery and power-controller temperature sensors.
- Added hardware display sleep on a short Power button press that turns off the OLED or LCD panel and lowers power draw until woken by the Power or PS button, along with automatic low-battery and overheating shutdown protection.
- Added hardware 8-bit stencil buffer support and expanded desktop OpenGL compatibility including texture readback, automatic mipmaps, display lists, alpha-test discard, and expanded framebuffer support.
- Added an optional extras manager so you can install or remove the Web Management Portal, GPU utilities, VPN tools, and Quake on demand.
- Added native SSH access directly inside Alpine Linux using your configured user account.

### What's Changed
- Upgraded the system environment to Alpine Linux 3.25 and replaced the previous window manager with a lightweight XFCE4 desktop styled in a unified Material Design 3 theme across the launcher, setup wizard, Welcome Guide, CPU Power Profiles, and session power dialog.
- Replaced custom Wi-Fi and Bluetooth wrappers with standard Linux desktop and terminal tools for managing wireless networks and paired Bluetooth devices directly from the system tray.
- Configured the system to log directly into your configured user account on boot instead of root.
- Reassigned the physical Volume buttons to control system audio volume, moving PS Vita 2000 LCD brightness control to holding the PS button while pressing Volume Up or Volume Down.
- Reduced the boot image and installer package size by removing legacy bundled utilities and moving optional tools into selectable packages.
- Updated the Vita launcher app and package metadata to v2.0.0.

### What's Fixed
- Fixed the system clock running too fast at higher CPU speeds so timers, logs, and clocks stay accurate across all CPU frequency profiles.
- Fixed window titlebars turning into striped bars after exiting 3D applications or waking from sleep.
- Fixed PlayStation TV 1280x720 HDMI video output alignment so the display renders cleanly without horizontal shearing or offset.
- Fixed safe rebooting back to VitaOS freezing over SSH or failing to trigger from the desktop power controls.
- Fixed DNS resolution sometimes starting empty inside Alpine Linux when Wi-Fi connects after boot.
- Fixed joystick mouse control occasionally failing to activate right after boot or after exiting 3D games.
- Fixed Bluetooth device scanning crashes and missing OpenGL ES 2.0 symbols that prevented some 3D and Qt6 applications from starting.

## [v2.0.0-BETA-6] - 2026-12-16

### What's New
- Added PlayStation TV HDMI digital audio output so sound plays cleanly through your television or monitor speakers.
- Added PlayStation TV USB Host support for wired keyboards, mice, touchscreens, gamepads, and USB storage devices.
- Added PlayStation TV wired Ethernet support with automatic network startup and status reporting in the first-launch installer.
- Added physical USB keyboard typing, USB mouse cursor control, and USB touchscreen support inside the first-launch setup wizard.
- Added a dedicated Power and Session dialog for the bottom-right taskbar power icon with Log Out, Restart to VitaOS, and Power Off buttons.

### What's Changed
- Expanded the boot splash screen to fill 1280x720 HDMI displays edge-to-edge on PlayStation TV consoles.
- Updated the Wi-Fi setup step in the first-launch installer to highlight active wired Ethernet connections and allow continuing directly with Cross or Enter.
- Updated repository documentation, hardware compatibility tables, and contributor guidelines for v2.0.0.
- Updated the Vita launcher app and package metadata to v2.0.0-BETA-6.

### What's Fixed
- Fixed PlayStation TV 1280x720 HDMI video output alignment so the screen renders cleanly without horizontal shearing or offset.
- Fixed console boot messages bleeding over the first-launch installer screen on startup.
- Fixed the bottom-right desktop taskbar power button failing to respond to clicks on its session action buttons.

### Not Yet Done
- Final cross-hardware verification across PS Vita 1000, PS Vita 2000, and PlayStation TV before cutting the stable v2.0.0 release.

## [v2.0.0-BETA-5] - 2026-12-16

### What's New
- Added hardware 8-bit stencil buffer support for 3D games and graphics applications.
- Added additional 3D and desktop OpenGL compatibility features, including texture readback, automatic mipmap generation, display lists, alpha-test discard, and expanded framebuffer support.
- Added an optional extras manager so you can install or remove the Web Management Portal, GPU diagnostic utilities, VPN tools, and Quake on demand instead of keeping them in the base boot image.
- Added automatic in-place upgrade support so existing Beta 4 installations receive the updated desktop apps, power buttons, and bug fixes on first boot.

### What's Changed
- Reduced the boot image and installer package size by removing legacy bundled utilities and moving optional tools out of the base image.
- Rebuilt the Welcome Guide and CPU Power Profiles apps to match the Material Design 3 visual style used across the launcher and setup wizard.
- Wired the desktop application menu Log Out, Restart, and Shut Down buttons directly to session logout, reboot to VitaOS, and full console power-off.
- Simplified the default desktop layout to Home, Terminal, Files, and On-Screen Keyboard icons, moving Quake into the optional Games bundle and dropping unused legacy media and dialog wrappers.
- Expanded the boot log saved on the memory card to include networking, Bluetooth, and desktop startup logs for easier troubleshooting.
- Updated the Vita launcher app and package metadata to v2.0.0-BETA-5.

### What's Fixed
- Fixed window titlebars turning into striped bars on boot, after waking from sleep, or after exiting 3D games.
- Fixed physical Volume buttons and desktop volume slider changes not adjusting actual speaker and headphone output volume.
- Fixed the desktop Bluetooth panel icon failing to appear and the Bluetooth device manager crashing on launch.
- Fixed Wi-Fi failing to reconnect after logging out of the desktop and starting it again.
- Fixed the desktop battery indicator occasionally showing 0% with a warning icon or an invalid remaining-time estimate.

### Not Yet Done
- Dedicated PlayStation TV hardware bring-up, HDMI digital audio, and TV display scaling polish.
- Preserving stencil buffer contents across mid-frame flushes for complex scenes that exceed a single scene submission.
- Full cross-hardware testing across PS Vita 1000, PS Vita 2000, and PlayStation TV and updated documentation for the stable v2.0.0 release.

## [v2.0.0-BETA-4] - 2026-12-15

### What's New
- Added hardware battery fuel gauge monitoring with real percentage, remaining runtime, voltage, current draw, cycle count, and charging state.
- Added a desktop taskbar battery indicator with live percentage, remaining time tooltip, and charging icon updates on handheld models.
- Added hardware temperature sensors for the battery pack and power management controller, accessible from standard Linux sensor tools.
- Added hardware OLED and LCD panel sleep on a short Power button press, turning off the display and PS button LED while lowering CPU, GPU, and audio power draw until woken by the Power or PS button.
- Added system watchdog support and automatic emergency shutdown protection for critically low battery levels or excessive battery temperatures.
- Added automatic in-place upgrade support so existing Beta 3 installations receive the battery panel indicator and sensor tools on first boot.

### What's Changed
- Updated the power daemon to ignore accidental touchscreen and analog stick bumps while asleep and wake cleanly on a short Power or PS button press.
- Updated the Vita launcher app and package metadata to v2.0.0-BETA-4.

### Not Yet Done
- Remaining 3D graphics compatibility items including hardware stencil support, alpha-test discard, uncommon desktop OpenGL 1.x features, and the window titlebar striping glitch after exiting 3D apps or waking from sleep.
- Removing legacy bundled test apps from the boot image and moving optional extras like the Web Management Portal into selectable Alpine packages.
- Dedicated PlayStation TV hardware bring-up, HDMI audio, and TV display scaling polish.

## [v2.0.0-BETA-3] - 2026-12-15

### What's New
- Added native on-board audio playback through the PlayStation Vita built-in stereo speakers and 3.5mm headphone jack.
- Added automatic speaker and headphone switching when plugging or unplugging 3.5mm headphones.
- Added built-in microphone recording support alongside audio playback.
- Added desktop audio controls with a taskbar speaker icon, volume slider, mute toggle, mixer window, and on-screen volume popups.
- Added automatic in-place upgrade support so existing Beta 2 installations receive the audio services and volume controls on first boot.

### What's Changed
- Reassigned the physical volume buttons to control system audio volume, with on-screen volume indicators on the desktop and direct mixer control in command-line mode.
- Moved PlayStation Vita 2000 LCD brightness control to holding the PS button while pressing Volume Up or Volume Down, while tapping the PS button continues to toggle the on-screen keyboard.
- Updated the Vita launcher app and package metadata to v2.0.0-BETA-3.

### What's Fixed
- Fixed device permission conflicts at boot that could prevent non-root accounts from accessing audio and gamepad hardware cleanly.

### Not Yet Done
- Hardware battery level telemetry, charging status reporting, and thermal sensors.
- True deep sleep (suspend-to-RAM) on short Power button press.
- Remaining 3D graphics compatibility items including hardware stencil support, alpha-test discard, uncommon desktop OpenGL 1.x features, and a post-3D window titlebar visual glitch after exiting Quake.
- Removing legacy bundled test apps from the boot image and moving optional extras like the Web Management Portal into selectable Alpine packages.
- Dedicated PlayStation TV hardware bring-up, HDMI audio, and TV display scaling polish.

## [v2.0.0-BETA-2] - 2026-12-14

### What's New
- Added native system tray controls for Wi-Fi and Bluetooth in the desktop panel so you can scan, connect, and manage networks and paired devices directly from the desktop.
- Added automatic image space validation during first-time setup to warn you when your selected optional extras will not fit inside the chosen storage image size.
- Added automatic in-place upgrade support so existing Beta 1 installations update to Alpine Linux 3.25 and the new networking and Bluetooth tools on first boot.

### What's Changed
- Upgraded the Alpine Linux base system from 3.24 to 3.25.
- Replaced the custom Wi-Fi and Bluetooth desktop utilities with standard Linux network and Bluetooth managers, while automatically importing saved Wi-Fi networks on boot.
- Updated the Vita launcher app and package metadata to v2.0.0-BETA-2.

### What's Fixed
- Fixed the On-Screen Keyboard desktop shortcut failing to open.
- Fixed the touch keyboard not appearing when using Alpine command-line mode.
- Fixed window titlebars showing striped bars instead of minimize, maximize, and close buttons.
- Fixed the application menu scrollbar overlapping category names.
- Fixed the Desktop Welcome Guide still referencing the previous desktop environment.

### Not Yet Done
- Native on-board audio for Vita speakers, headphones, microphone, and PlayStation TV HDMI.
- Hardware battery level telemetry, charging status reporting, and thermal sensors.
- True deep sleep (suspend-to-RAM) on short Power button press.
- Remaining 3D graphics compatibility items such as hardware stencil support, alpha-test discard, and uncommon desktop OpenGL 1.x features.
- Removing legacy bundled test apps from the boot image and moving optional extras like the Web Management Portal into selectable Alpine packages.
- Dedicated PlayStation TV hardware bring-up, HDMI audio, and TV display scaling polish.

## [v2.0.0-BETA-1] - 2026-12-13

### What's New
- Added a 4-step Material Design 3 guided installer inside the Vita launcher app for checking hardware, choosing storage, installing boot files, and launching Linux.
- Added a first-launch graphical setup wizard in Linux that walks through storage setup, desktop or command-line boot mode, Wi-Fi connection, user account creation, and swap configuration.
- Added direct Alpine Linux boot so the console starts straight into your persistent Alpine desktop or command line instead of landing in the temporary recovery shell.
- Added a Material Design 3 boot splash screen with live startup status.
- Added configurable compressed RAM (zRAM) and swapfile setup during installation with recommended defaults and custom sizing options.
- Moved SSH natively into the Alpine Linux system so remote connections log directly into your configured user account with full package manager and sudo access.

### What's Changed
- Replaced the IceWM desktop with a lightweight XFCE4 desktop using a custom Material Design 3 theme and improved touch and gamepad navigation.
- Sped up first-time Alpine setup with single-pass package installation, faster boot image compression, and tuned disk and memory settings for everyday responsiveness.
- Configured the system to log directly into your regular user account on boot instead of root.
- Updated the Vita launcher app and package metadata to v2.0.0-BETA-1.

### What's Fixed
- Fixed the system clock running too fast at higher CPU speeds so timers, logs, and clocks stay accurate across all CPU frequency profiles.
- Fixed an issue where exiting Quake could leave joystick mouse control unresponsive, and restored twin-stick controls when running as a regular user.
- Fixed joystick mouse control occasionally failing to activate right after boot.
- Fixed safe rebooting back to VitaOS freezing over SSH or failing to launch from the desktop shortcut.
- Fixed DNS resolution sometimes starting empty inside Alpine Linux when Wi-Fi connects after boot.
- Fixed a crash in the Bluetooth manager when scanning for nearby devices.
- Fixed missing OpenGL ES 2.0 symbols and library loading order that prevented some Qt6 and 3D applications from starting.
- Fixed desktop icon rendering, application menu sizing, and window titlebar buttons under non-root accounts.

### Not Yet Done
- Native on-board audio for Vita speakers, headphones, microphone, and PlayStation TV HDMI.
- Hardware battery level telemetry, charging status reporting, and thermal sensors.
- True deep sleep (suspend-to-RAM) on short Power button press.
- Replacing remaining custom Wi-Fi and Bluetooth utilities with standard upstream Linux desktop tools.
- Remaining 3D GPU compatibility items such as hardware stencil support, alpha-test discard, and uncommon desktop OpenGL 1.x features.
- Removing legacy bundled test apps from the boot image and moving optional extras like the Web Management Portal into selectable Alpine packages.

## [v1.8.0] - 2026-12-07

### What's New
- Added full 4-core hardware 3D graphics acceleration for the PlayStation Vita 1000, PlayStation Vita 2000, and PlayStation TV.
- Added OpenGL ES 2.0, OpenGL ES 1.1, desktop OpenGL 1.5, and EGL support so Alpine Linux applications, emulators, and games can render on the GPU out of the box.
- Added runtime GPU frequency scaling from 41 MHz up to 222 MHz when 3D rendering contexts are active.
- Added virtualized system-memory texture paging alongside dedicated video memory, expanding usable GPU memory to 312 MB.
- Added hardware-accelerated video frame upload and color conversion for game streaming and media playback.
- Added a hardware display cursor layer so moving the mouse pointer on the desktop stays responsive without interrupting 3D rendering.
- Expanded the GPU verification tool with an automated 3D hardware test suite and OpenGL benchmarks.

### What's Changed
- Updated the desktop launcher to automatically refresh GPU drivers and install graphics environment defaults for applications and games.
- Tuned gamepad and mouse input pacing to a steady 60 Hz cadence and automatically paused mouse emulation when applications read the raw gamepad directly.
- Updated the Vita launcher app and firmware updater package metadata to v1.8.0.

### What's Fixed
- Fixed windowed 3D presentation so applications render directly into display buffers without slow CPU readback.
- Fixed depth buffer store and load behavior, backface winding, and non-power-of-two repeating textures in 3D scenes.

## [v1.7.0] - 2026-11-30

### What's New
- Added hardware 2D graphics acceleration across the PlayStation Vita 1000, PlayStation Vita 2000, and PlayStation TV for faster window fills, scrolling, and dragging.
- Added a custom X11 desktop display driver with dedicated video memory allocation and hardware-scaled video playback.
- Bundled a 10-second Big Buck Bunny demo clip with desktop and menu shortcuts so you can test hardware video playback right away.
- Added a desktop GPU benchmark window and command-line `vita-gpu` utility to compare CPU rendering against hardware 2D and video acceleration.

### What's Changed
- Switched the Alpine Linux graphical desktop (`alpine-desktop`) from software framebuffer rendering to hardware-accelerated display modesetting with automatic fallback.
- Added window icons to the built-in Wi-Fi, CPU, Welcome, GPU Benchmark, and Reboot desktop apps so they appear clearly in titlebars and the taskbar.
- Updated the desktop welcome guide and built-in `vita-help` reference with GPU status, benchmark, and video demo commands.

### What's Fixed
- Persisted SSH host keys on Vita storage so rebooting Linux no longer triggers remote host identification warnings when connecting over SSH.
- Fixed boot-time Wi-Fi connection timing so saved wireless networks finish associating and obtain an IP address reliably during startup.
- Fixed dynamic SD2Vita card slot detection so storage partitions mount reliably regardless of controller enumeration order at boot.
- Prevented accidental console reboots when running `vita-reboot` from a shell without confirmation arguments.

## [v1.6.0] - 2026-11-13

### 📡 Wireless Freedom, Bluetooth & Peripherals
- **Hardware Bluetooth Subsystem Enablement (`btmrvl_sdio` & `bluez`):**
  - Activated the Marvell 88W8787 SDIO combo Bluetooth driver (`CONFIG_BT_MRVL=y` and `CONFIG_BT_MRVL_SDIO=y`) in the Linux 6.12 kernel configuration (`vita_defconfig`), operating concurrently alongside the `mwifiex` Wi-Fi driver on SDIF2.
  - Enabled kernel Userspace HID (`CONFIG_UHID=y`), Bluetooth Low Energy (`CONFIG_BT_LE=y`), Bluetooth Virtual HCI (`CONFIG_BT_HCIVHCI=y`), and RF switch support (`CONFIG_RFKILL=y` and `CONFIG_RFKILL_INPUT=y`) to support modern BLE and classic Bluetooth peripherals.
  - Deployed optimized BlueZ 5 daemon configuration (`/etc/bluetooth/main.conf` and `/etc/bluetooth/input.conf`) with userspace HID input handling, automatic adapter bringup (`AutoEnable=true`), fast connectability, and battery status reporting.
  - Implemented `/etc/init.d/S40bluetoothd` sysvinit service to start `bluetoothd` safely after D-Bus, unblock RFKILL, bring up the `hci0` interface, and configure default security agents.
- **Handheld Bluetooth Peripheral & Audio Manager (`vita-bluetooth`):**
  - Created a turnkey console management utility `/usr/bin/vita-bluetooth` featuring both an interactive handheld TUI menu and direct scriptable subcommands (`status`, `on`, `off`, `scan`, `pair`, `connect`, `disconnect`, `remove`, `audio`, `gui`).
  - Added intelligent device categorization with custom badges for wireless keyboards, mice, gamepads (DualShock 4, DualSense, Xbox, 8BitDo), audio headsets, and host PCs.
  - Streamlined one-touch peripheral pairing: scans nearby devices, displays a numbered table with MAC and signal strength, and pairs, trusts, and connects in a single step.
  - Added Bluetooth audio profile routing (`vita-bluetooth audio`), integrating with PipeWire / ALSA for wireless headphones, earbuds, and portable speakers.
  - Integrated with the graphical desktop (`alpine-desktop` IceWM menu and desktop settings) with touch dialog support (`vita-bluetooth gui`).
  - Added comprehensive Bluetooth controller, daemon, and kernel log diagnostics into `/usr/bin/vita-diagnostics` and first-boot baseline checks into `/usr/bin/vita-setup`.

### 🧭 Shell UX & Dedicated Command Reference (`vita-help`)
- **Streamlined Login Banner & Dedicated Help Utility:**
  - Condensed the interactive login welcome banner (`/etc/profile.d/welcome.sh`) to a minimal 11-line card, preserving terminal viewport space on the 544p display above virtual keyboards (`fbkeyboard`).
  - Introduced the dedicated `/usr/bin/vita-help` reference utility (symlinked to `/usr/bin/help` with shell builtin fallback) formatted in a compact 17-line two-column layout so all commands fit on screen above `fbkeyboard`, with topic queries (e.g. `help wifi`, `help bluetooth`, `help desktop`).
  - Added clear hardware documentation and live scan warnings explaining the Marvell 88W8787 Bluetooth 2.1/3.0 Classic architecture to clarify modern BLE-only peripheral limitations.

### 🎮 Handheld Control Center TUI (`vita-config`)
- **Unified Handheld Configuration Suite (`vita-config` & `config`):**
  - Implemented an interactive console management utility `/usr/bin/vita-config` (symlinked as `/usr/bin/config`) inspired by Raspberry Pi's `raspi-config`, optimized for the PS Vita's 544p display and terminal geometry.
  - Features a live system status dashboard banner on every view displaying real-time hardware model detection, CPU frequency/governor, Wi-Fi SSID/IP, Bluetooth radio status, storage mount mode/space, and display mode.
  - Hardware model-aware display management: presents PWM backlight brightness controls (25%, 50%, 75%, 100%, custom) exclusively on PS Vita 2000 Slim LCD models, while providing panel sleep and burn-in protection blanking controls on PS Vita 1000 OLED consoles.
  - Removed unsupported battery percentage displays across menus to prevent fictitious telemetry (reflecting lack of a kernel PMIC/fuel gauge driver).
  - Provides categorized submenus for Wireless & Networking, Bluetooth & Peripherals, Display & Screen Sleep, CPU & Performance Profiles (444 MHz max, 333 MHz balanced, 111 MHz powersave), PS Button LED Modes, Storage Protection (`ro` / `rw`), Memory & ZRAM, Gamepad & Virtual Keyboard, Desktop & Boot Preferences, and System Power.
  - Supports non-interactive scriptable subcommands (`status`, `wifi`, `bluetooth`, `display`, `cpu`, `storage`, `led`, `swap`, `autostart`, `reboot`, `poweroff`).
  - Integrated into the IceWM graphical desktop (`alpine-desktop`) application menu and settings, and registered in `welcome.sh` and `vita-help`.

### 🌐 Web Management Portal & Wireless File Transfer (`vita-webui`)
- **Zero-Dependency Native HTTP Server (`vita-webui-server`):**
  - Engineered a high-performance, lightweight embedded C web server compiled statically with zero external dependencies, running with a memory footprint under 1 MB.
  - Listens on port 8080 (`http://vita.local:8080` or `http://<VITA_IP>:8080`) and serves a responsive single-page web application featuring PlayStation slate styling (`#0b0e14`, `#00d2ff`, and `#0070d1`).
  - Implemented `/api/status` endpoint delivering live system telemetry: CPU clock, cpufreq governor, load averages, RAM and ZRAM usage, storage partition capacity, mount mode (`ro` / `rw`), Wi-Fi IP and SSID, Bluetooth radio state, hardware model, and system uptime.
- **Drag-and-Drop Web File Manager with Storage Safety Elevation:**
  - Full browser-based file management for `/mnt/ux0/` (or any subfolder) with direct chunked file streaming downloads (`/download`) and interactive directory creation/deletion.
  - Streaming multipart/form-data upload pipeline (`/api/upload`) that writes directly to disk in 16 KB chunks without buffering entire payloads into RAM, preventing Out-Of-Memory (OOM) issues during large ROM or zip transfers.
  - Intelligent storage elevation: automatically detects read-only protected storage partitions (`/mnt/ux0`), temporarily remounts `rw` for uploads, flushes data to flash media via `sync()`, and safely restores read-only protection.
- **In-Browser Web Terminal & Hardware Quick Actions:**
  - Interactive command execution terminal (`/api/terminal`) allowing users to run shell commands and inspect output directly from a phone, tablet, or PC without SSH keys or telnet.
  - Web-based system controls: one-click CPU clock switching (444 MHz max, 333 MHz balanced, 111 MHz powersave), PS Button LED triggers, display sleep/wake, and clean reboot to VitaOS.
- **CLI Management Utility & Boot Service (`vita-webui` & `S60vita-webui`):**
  - Created `/usr/bin/vita-webui` management tool supporting interactive handheld TUI menus and subcommands (`status`, `start [port]`, `stop`, `restart [port]`, `enable`, `disable`, `url`).
  - Added sysvinit service `/etc/init.d/S60vita-webui` providing automatic background daemon initialization at boot, configurable via `/etc/vita-webui.conf` or `/mnt/ux0/linux/webui.conf`.
  - Fully integrated into `vita-config` under Wireless & Networking and registered in `vita-help` and `welcome.sh`.

### 📶 Native C + X11 Desktop GUIs & Wi-Fi Stack
- **Zero-Dependency Native C + X11 Applications (`vita-wifi-gui`, `vita-cpu-gui`, `vita-reboot-gui`, `vita-welcome-gui`):**
  - Replaced slow GTK/`yad` dialogs with four lightweight, static ARMv7 C + X11 binaries (`x11_mini`) that open and render instantaneously on both the Buildroot host and inside the Alpine `musl` chroot.
  - **`vita-wifi-gui` (`vita-wifi gui`):** Instant-open graphical Wi-Fi manager displaying live SSID, IPv4 address, RSSI signal bars, 2.4 GHz scan polling, masked password entry modal, Connect/Disconnect, and Radio ON/OFF toggle.
  - **`vita-cpu-gui` (`vita-cpu gui`):** Native CPU Power Profiles selector reading `cpufreq` sysfs directly with one-tap cards for 444 MHz Max, 333 MHz Balanced, On-Demand, and 111 MHz Powersave.
  - **`vita-reboot-gui` (`vita-reboot`):** Instant confirmation dialog for returning to PlayStation Vita LiveArea.
  - **`vita-welcome-gui` (`vita-desktop-welcome`):** Fast desktop quick-start guide with persisted startup toggle and one-click terminal launcher.
- **Chroot Wi-Fi IPC & IceWM System Tray Applet (`vita-wifi-widget`):**
  - Bind-mounted `/tmp` and `/var/run/wpa_supplicant` into the Alpine chroot in `alpine-desktop` so `wpa_cli` reply sockets (`wpa_ctrl_*`) communicate instantaneously with the host `wpa_supplicant` daemon.
  - Integrated a live system tray applet into the IceWM taskbar (`/usr/bin/vita-wifi-widget`) alongside `vita-cpu-widget`.
  - Automatically updates icon states every 3 seconds according to wireless link conditions: excellent (>=75%), good (>=50%), ok (>=25%), weak (<25%), disconnected, or radio disabled.
  - Real-time hover tooltip displaying active network SSID, exact dBm, signal percentage, and assigned IPv4 address.
  - 1-tap launcher to open the full Graphical Wi-Fi Manager, plus a right-click context menu for quick disconnection, signal telemetry, radio toggling, and Control Center navigation.
- **Automatic Background Reconnection & Roaming Daemon (`vita-wifi-daemon`):**
  - Implemented `/usr/bin/vita-wifi-daemon` running in the background to guard wireless connectivity across network dropouts, screen blanking/sleep, and AP roaming.
  - Detects dropped connections (`DISCONNECTED` / `INACTIVE` states) and automatically triggers reassociation and reconnection to known networks in `wpa_supplicant.conf`.
  - Monitors DHCP lease health and automatically re-requests or renews IP addresses if the interface loses its lease or default gateway ping fails.
  - Respects battery-saving power states (`/tmp/wifi_disabled`) when the user explicitly turns off Wi-Fi.
  - Automatically launched at system boot via `/etc/init.d/S45wifi`.
- **Desktop Environment Integration (`alpine-desktop`):**
  - Integrated `vita-wifi.desktop` application launcher into the IceWM application menu, `Internet` submenu, `Settings` submenu, and `/root/Desktop` desktop shortcuts.
  - Configured `~/.icewm/startup` to launch `vita-wifi-widget` automatically on desktop startup.
  - Updated `deploy_desktop_helpers()` to automatically mirror all `vita-*` tools into the container filesystem.

### 🔄 In-App Bootstrapper GitHub Release Update Checker (`LinuxOnVita.vpk`)
- **Direct GitHub Releases Integration & One-Click Download:**
  - Integrated built-in network update checking directly into the handheld VitaOS bootstrapper application (`LinuxOnVita.vpk`).
  - Added dedicated header touch button `[UPDATES: Check GitHub]` and gamepad shortcut (`L-TRIGGER` / `L1`) in the main bootstrapper screen.
  - Implemented high-performance HTTP client utilizing `libcurl` (v8.17.0) and OpenSSL (v1.1.1t) via VitaSDK with POSIX threading support.
  - Resolved legacy PlayStation Vita firmware (3.60/3.65) expired SSL certificate limitations and modern TLS handshake constraints (`TLSv1.2` / `TLSv1.3`) via custom SSL peer configuration.
  - Automatically queries the GitHub Releases API (`https://api.github.com/repos/devwithzachary/LinuxOnVita/releases/latest`) with resilient fallback to direct asset download if API rate limits are encountered.
  - Displays real-time download progress modal dialogs with transfer speed, megabytes downloaded, percentage, and user cancellation handling (`CIRCLE` or touch).
  - Streams downloaded release assets directly to `ux0:data/LinuxOnVita.vpk` in chunks, ready for instant installation in VitaShell without requiring PC or USB cable transfers.



## [v1.5.0] - 2026-10-23

### Hardware & Kernel Architecture
- **PS Vita 2000 (Slim) Hardware Model Detection & LCD Display Initialization:**
  - Resolved boot failure on retail PS Vita 2000 Slim consoles (specifically USS-1002 motherboard revisions such as PCH-2016, with `hardware_info = 0x00822238` / `hw_mask = 0x820000`).
  - Fixed DTB model selection in `baremetal-loader.skprx` and `sysroot_model_is_vita2k()` in `libbaremetal`: previously only checked for `hw_mask == 0x800000` (USS-1001 launch models), causing USS-1002 models to fall back to `vita1000.dtb` and call `display_init(DISPLAY_TYPE_OLED)`.
  - Resolved unlit LCD panel on reboot: `oled_init()` executed SPI commands on nonexistent OLED hardware and never activated LCD backlight power (GPIO 1, pin 7 and I2C backlight controller `0xC8`), leaving the screen dark and controls unresponsive.
  - Updated `baremetal-loader.skprx` DTB selection and `sysroot_model_is_vita2k()` to detect `0x800000`, `0x820000`, microUSB hardware flag (`sysroot->hw_info & 0x08`), and internal memory emulation flag (`sysroot->hw_info & 0x10`).
  - Added loop timeout safety guards to `lcd_spi_read()` in `libbaremetal` to prevent infinite loops during LCD DDB panel identification queries.
  - Ensured PS Vita 2000 Slim consoles correctly select `vita2000.dtb`, initialize the LCD panel and backlight at full brightness, and boot cleanly into Linux.
- **PS Vita 2000 Slim LCD DSI Timings & Screen Glitch Elimination:**
  - Resolved the combed line artifact along the right bezel and persistent top-edge scanline duplication / ghosting on PS Vita 2000 Slim LCD panels.
  - Corrected Video Identification Code (VIC) in `libbaremetal`: `display_init_lcd()` previously called `dsi_start_master()` and `dsi_start_display()` with `vic = 0` (Samsung OLED panel timings: `htotal = 1050`, `HSW = 66`, `vtotal = 594`, `VBP = 42`).
  - Corrected `vic` to `0x20` (Sony / JDI LCD panel timings: `htotal = 1375`, `HSW = 391`, `vtotal = 567`, `VBP = 15`) in `display_init_lcd()`, matching the exact horizontal sync pulse width and line blanking periods required by the PS Vita 2000 Slim LCD timing controller.
  - Restored correct Vertical Sync Width (`packet[6] = VSW - 2`) and Vertical Back Porch (`packet[15] = VBP - 3`) packet ordering in `dsi_start_master()`, ensuring the full 15 lines of vertical blanking and eliminating top-edge scanline duplication.
  - Initialized the entire 1280x720 CDRAM display buffer (`0x20000000`) to solid black (`0xFF000000`) immediately after enabling CDRAM in `vita-baremetal-linux-loader` to erase leftover graphical data and frame buffer remnants from the LiveArea installer application.
  - Updated virtual console initialization in `S40input` to execute a full screen clear before establishing VT100 top and bottom scrolling margins (`\033[2J\033[1;24r\033[1;1H`), preventing character cell artifacts and stale frame buffer scanlines outside the active scrolling region.
- **SD2Vita Storage Mounting & Power Sequencing Reliability:**
  - Resolved SD2Vita microSD cards failing to mount (`mmc2: error -110 whilst initialising SD card`, `Card stuck being busy!`, and ADMA timeout errors during boot).
  - Powered on the physical Game Card slot (`syscon_short_command_write(0x888, 1, 2)`) early during baremetal loader execution (`vita-baremetal-linux-loader/src/main.c`), ensuring 3.3V VCC is fully stabilized and microSD card internal microcontrollers are ready before the Linux kernel starts.
  - Added a 20ms hardware settling delay and full controller re-initialization (`sdhci_vita_reinit_host(1)`) in `vita-syscon.c` before triggering card detection rescan on SDIF1.
  - Updated `sdhci_vita_reinit_host()` in `sdhci-vita.c` to properly configure Pervasive I/O pad voltage register (`0xE3100124`) to 3.3V for bus 1 (Game Card / SD2Vita) and bus 3 (microSD).
- **Hardware Power & Dynamic CPU Frequency Scaling (`vita-cpufreq`):**
  - Implemented a dedicated native Linux kernel CPU frequency driver (`drivers/cpufreq/vita-cpufreq.c`) for the PlayStation Vita SoC (CXD5441GG).
  - Enabled dynamic frequency scaling across 5 hardware operating points: 111 MHz, 166 MHz, 222 MHz, 333 MHz, and 444 MHz via Pervasive BaseClk registers (`0xE3103000`).
  - Updated Device Tree OPP tables (`arch/arm/boot/dts/vita.dtsi`) with complete 111-444 MHz operating points and 444 MHz baseline frequency.
  - Added blocklist entry to `cpufreq-dt-platdev.c` allowing `vita-cpufreq` to seamlessly drive `/sys/devices/system/cpu/cpu0/cpufreq/` across all 4 Cortex-A9 cores without conflicts.
  - Enabled all standard kernel cpufreq governors: `performance`, `powersave`, `userspace`, `ondemand`, and `conservative` in `vita_defconfig`.
    - Configured Linux `vita-cpufreq` driver to initialize hardware BaseClk registers directly to 444 MHz on baremetal boot, safely bypassing VitaOS power hooks.

- **Display Sleep, Auto-Dimming & Power Management Daemon (`vita-powerd`):**
  - Implemented a dedicated native background power daemon (`tools/vita-powerd/vita-powerd.c` -> `/usr/bin/vita-powerd`) started on boot via `/etc/init.d/S42powerd`.
  - **OLED & LCD Burn-In Prevention:** Monitors `/dev/input/event*` devices (touchscreen digitizers, physical buttons, analog sticks, and virtual uinput controllers) with intelligent deadzone filtering to detect genuine user activity without keeping the system awake due to analog potentiometer drift.
  - **Automated Inactivity Timeouts:**
    - Inactivity for 3 minutes (180s): Automatically dims display brightness to 20% PWM.
    - Inactivity for 5 minutes (300s): Blanks display completely into sleep mode (`vita-brightness set 0`, `/sys/class/graphics/fb0/blank`, and X11 DPMS standby) while keeping all background tasks, SSH terminals, downloads, and audio playback running.
    - Touching the screen or pressing any button immediately wakes the display and restores the previous active brightness level.
  - **Power Button Integration (`KEY_POWER`):**
    - Short press (< 3s): Instantly toggles display sleep / wake on demand.
    - Long press (>= 3s): Initiates a clean, graceful system shutdown (`poweroff`), flashing the blue PS button LED, flushing storage caches, and safely halting hardware via Syscon.
  - **Unified CLI & State Management:** Supports `vita-powerd [status | sleep | wake | dim | reload]`, with companion integration in `vita-power` (`vita-power sleep`, `vita-power wake`, `vita-power dim`, `vita-power daemon`) and configurable settings in `/etc/vita-powerd.conf`.
  - **OLED Display Blanking in `vita-brightness`:** Enhanced `/usr/bin/vita-brightness` to support `set 0` on PS Vita 1000 OLED consoles by blanking virtual console and X11 framebuffers (pure black mode with emissive OLED diodes completely off).
- **CPU Power & Frequency Control CLI (`vita-cpu` / `vita-power`):**
  - Created a turnkey command-line utility `/usr/bin/vita-cpu` (with symlink `/usr/bin/vita-power`) supporting subcommands `status`, `max`, `balanced`, `powersave`, `ondemand`, `set <mhz>`, and `gui`.
  - Supported 1-touch profile switching: `max` locks to 444 MHz performance mode, `balanced` sets 333 MHz standard baseline, `powersave` sets 111 MHz energy saving, and `ondemand` enables dynamic load-based scaling.
  - Built an interactive touch GUI profile selector powered by `yad` under X11 and interactive TUI fallback for the console.
  - Created an IceWM desktop taskbar widget applet (`/usr/bin/vita-cpu-widget`) docking into the system tray with live tooltip frequency telemetry and 1-click profile switching.
  - Integrated CPU frequency controls directly into IceWM Start Menu (`CPU Power & Frequency`) and added desktop launcher shortcuts to `/root/Desktop` and `/usr/share/applications`.
  - Added CPU frequency and active governor reporting to `vita-diagnostics` system telemetry reports.
- **Touchscreen Keyboard (`fbkeyboard`) Margin Alignment:**
  - Corrected key width calculation in `init_key_layout()` for the rightmost keys across all rows (`Bksp`, `Enter`, `/`, `Hide`, etc.) so they stretch precisely to the right screen boundary (`screen_w - 4`), eliminating the 1-2 pixel truncation gap on the right margin.
  - Switched keyboard hide clear buffer color to solid black (`0xFF000000`) for seamless console presentation.
- **Clean Boot Diagnostics & Read-Only Storage Safety (`S99bootlog`):**
  - Fixed spurious "Read-only file system" error spam across the console during boot: replaced POSIX `[ -w /mnt/ux0 ]` inode mode checks with mount status inspection (`/proc/mounts`) to accurately detect read-only mounted filesystems.
  - Protected persistent storage by writing diagnostic logs to SD2Vita (`ux0:linux/boot.log`) or internal memory (`ur0:boot.log`) only when partitions are explicitly mounted read-write.
  - Redirected the 35-second asynchronous boot logging daemon to `/tmp/bootlog-daemon.log` to prevent background messages and shell redirection errors from leaking onto `/dev/tty1` and corrupting the interactive terminal prompt.
- **Interactive First-Boot Setup Wizard (`vita-setup`):**
  - Implemented an interactive 6-step onboarding wizard (`/usr/bin/vita-setup`) that launches automatically on first boot on `/dev/tty1` and can be re-run at any time from the command line.
  - **Hardware Diagnostics & Health Baseline:** Verifies 4 active ARMv7 CPU cores, frequency operating points, detected display panel (OLED PCH-1000 vs LCD PCH-2000 vs PSTV), storage partition mounts (`ux0:` / `ur0:`), total RAM, active ZRAM compression pool, and Wi-Fi radio status.
  - **Wi-Fi Wireless Networking:** Integrates on-device network scanning and connection prompts, testing DHCP lease acquisition and verifying SSH remote login connectivity (`ssh root@<IP>`).
  - **Storage Protection Modes:** Allows users to configure default boot protection between Safe Read-Only (recommended: protects VitaOS database from power interruptions) and Read-Write (direct access), persisting preferences cleanly via `vita-storage set-default <ro|rw>` to `/mnt/ux0/linux/storage.conf` (or `ur0:`).
  - **Memory Optimization:** Guides selection between 256 MB and 512 MB compressed ZRAM pools in RAM, and optionally formats and mounts a persistent 512 MB or 1 GB SD card swapfile (`/mnt/ux0/swapfile`) tailored to available storage.
  - **Permanent Alpine Storage Container:** Guided creation of persistent ext4 `alpine.img` containers on SD2Vita (`/mnt/ux0`) or internal memory (`/mnt/ur0`) with automatic free storage validation, ext4 formatting, and mini-rootfs extraction.
  - **IceWM Graphical Desktop & Boot Autostart:** Automatically checks for desktop package installation, prompts to download packages over Wi-Fi via `alpine-desktop --setup`, and configures whether the system boots directly into the IceWM graphical desktop or into the fast text console shell.
  - **Completion State & Status Reporting:** Sets persistent `.setup_done` flags on storage, provides a summary card of all configured subsystems, and supports focused subcommands (`vita-setup --wifi`, `--storage`, `--memory`, `--alpine`, `--desktop`, `--status`, `--reset`).
- **Gamepad Input Mapping & Keyboard Polish:**
  - **Key Repeat on Long-Press:** Holding down Backspace, Spacebar, or Arrow keys in `fbkeyboard` repeats after a 400ms delay at fast 80ms intervals, with single-tap protection to prevent accidental duplicate keystrokes.
  - **Caps Lock Toggle:** Double-tapping Shift in `fbkeyboard` (within 350ms) locks uppercase mode with an illuminated amber `[CAPS]` indicator on the key, automatically unlocked by tapping Shift once again.
  - **Select Button Escape Mapping (`BTN_SELECT` -> `KEY_ESC`):** Mapped physical Select button to `KEY_ESC` in `vita-input-mapper` across both terminal and desktop modes, providing instant exit and mode switching in `vi`, `nano`, command shells, and ncurses menus.
  - **Hardware Volume Buttons Display Brightness Stepping:** Mapped physical Volume Up and Volume Down buttons in `vita-input-mapper` to step screen backlight brightness up or down by 10% on the fly via `vita-brightness up` and `vita-brightness down`.
  - **PlayStation Button Keyboard Visibility Toggle (`BTN_MODE`):** Configured physical PS button in `vita-input-mapper` to toggle `fbkeyboard` visibility on demand via `SIGUSR1`, automatically restoring full-screen terminal scrolling geometry when hidden.
  - **PlayStation Blue LED Control Utility (`vita-led`):** Created turnkey `/usr/bin/vita-led` utility to control the front blue PS Button LED (`gpio-led-ps-button-blue`), supporting `heartbeat` pulse, `disk` (MMC storage I/O activity), `activity` (instant CPU load modulation), solid `on`, and `off`.
  - **LED Persistence & Onboarding Integration:** Persisted LED preferences across boots in `/mnt/ux0/linux/led.conf` and `/etc/vita-led.conf` via `/etc/init.d/S40input`, added LED telemetry to `vita-diagnostics`, and integrated LED mode selection directly into Step 6 of `vita-setup`.
- **Virtual Terminal Boundaries & Keyboard Damage Auto-Healing (`fbkeyboard`):**
  - Integrated kernel-level virtual terminal size clamping (`ioctl(VT_RESIZE)`) in `fbkeyboard` to restrict console scrolling to rows 1-24 (pixel range y=0 to y=384), reserving a guaranteed 10-pixel buffer above the 150px touch keyboard (y=394 to y=544) so terminal output never collides with on-screen keys.
  - Integrated real-time damage detection into the `fbkeyboard` event loop, sampling probe pixels along the top border line at 100ms intervals to automatically heal and redraw the keyboard if rogue output overwrites the lower display.

### Bootstrapper & Installer App (VPK)
- **Application Version Bump:**
  - Bumped application version to `v1.5.0` (`01.50`).
- **Storage Synchronization & MicroSD FTL Quiescence Protection:**
  - Hardened file I/O operations in `LinuxOnVita.vpk` and `baremetal-loader.skprx` to prevent sudden power loss and reset corruption on SD2Vita microSD cards.
  - Implemented device-level filesystem synchronization (`sceIoSync("ux0:", 0)` and `sceIoSync("ur0:", 0)`) in `app/main.c` immediately after copying boot assets and before handing off to the kernel loader.
  - Added synchronous device flush (`ksceIoSync`) across all mounted storage partitions (`ux0:`, `ur0:`, `uma0:`, `imc0:`, `xmc0:`) in `baremetal-loader.skprx` before requesting Syscon standby.
  - Disabled kernel-level disk logging to `boot_debug.log` prior to standby and Syscon reset, ensuring no pending writes exist on the Game Card or SD2Vita bus during soft reset.
  - Introduced a mandatory 500ms hardware settling delay (`ksceKernelDelayThread`) before Syscon standby/reset to allow the microSD card's internal Flash Translation Layer (FTL) to finish write/erase cycles and transition into a safe idle state.
  - Added prominent warnings in `README.md` and `USER_GUIDE.md` urging users to back up their SD2Vita microSD cards prior to testing baremetal Linux.

## [v1.4.0] - 2026-10-21

### Hardware & Kernel Architecture
- **Full Quad-Core SMP Enablement (4 Cores Active):**
  - Resolved secondary CPU boot failure where CPU 1 and CPU 3 failed to come online during Linux SMP initialization (leaving only CPU 0 and CPU 2 active).
  - Fixed stack pointer collision in `vita-baremetal-linux-loader` `start.s`: stack pointer was initialized to low physical memory (`0x00008000`) instead of the ARM scratchpad (`0x1F007E00`), corrupting CPU registers and colliding with the secondary core mailbox table.
  - Initialized secondary CPU mailbox jump addresses (`0x1F007F00`) to zero in `cpu123_wait()` and `main()` with memory barriers (`dsb` / `isb`), preventing secondary cores from executing stale SRAM pointers on spurious `wfe` wakeups.
  - Eliminated the 2-second kernel boot timeout penalty previously caused by CPU 1 and CPU 3 failing to respond to `smp_boot_secondary()`. All 4 Cortex-A9 cores now boot cleanly into SMP mode with 1152 BogoMIPS total compute power.
- **Sony Memory Card Independence (In-Memory Kernel Pre-Staging):**
  - Eliminated the mandatory requirement for an official, proprietary Sony PlayStation Vita memory card (MSIF) to boot Linux.
  - Implemented in-memory DRAM pre-staging in `baremetal-loader.skprx`: while running under VitaOS, the loader reads `zImage` (23MB) and the hardware-specific Device Tree blob into physically contiguous RAM before initiating the Syscon soft reset.
  - Enabled multi-pool contiguous memory allocation supporting User Main (`0x0C80D060`), CDRAM (`0x40408006`), and Kernel Root partitions with 1MB chunked reading for reliability.
  - Added scratchpad handover structure at `0x1F007E80` (`magic: 0x564C4E58` / "VNLX") allowing `vita-baremetal-linux-loader` to detect pre-staged assets and bypass the MSIF hardware authentication loop.
  - Enabled pure SD2Vita (Game Card slot) boot configurations for consoles without official Sony memory cards.
  - Added support for internal system storage (`ur0:`) for slim (PCH-2000) and PlayStation TV (VTE-1000) consoles.
- **Virtual Network Tunnel & Mesh Networking Support (`CONFIG_TUN` & WireGuard):**
  - Enabled built-in Universal TUN/TAP driver (`CONFIG_TUN=y`) in the official kernel configuration for virtual network interfaces.
  - Enabled native WireGuard VPN protocol support (`CONFIG_WIREGUARD=y`) in the kernel.
  - Enabled policy routing and firewalling prerequisites (`CONFIG_IP_ADVANCED_ROUTER=y`, `CONFIG_IP_MULTIPLE_TABLES=y`, `CONFIG_NETFILTER=y`, `CONFIG_IP_NF_IPTABLES=y`, `CONFIG_IP_NF_NAT=y`, and `CONFIG_IP_NF_TARGET_MASQUERADE=y`) allowing Tailscale, ZeroTier, and WireGuard to establish overlay networks.
  - Enabled kernel configuration symbols in `/proc/config.gz` (`CONFIG_IKCONFIG=y`, `CONFIG_IKCONFIG_PROC=y`) for live runtime inspection.
  - Added automatic `/dev/net/tun` character device node creation (`c 10 200`) in `S05vita` with accessible permissions (`0666`).
  - Added native `vita-tun` command-line utility in `/usr/bin/vita-tun` for rapid creation, status querying, and deletion of persistent TUN interfaces under BusyBox.
- **Baremetal Bootloader Optimization:**
  - Bypassed MSIF card insertion polling, hardware authentication, and FAT mounting during pre-staged boot, reducing baremetal boot time by 2 to 3 seconds.
  - Added safe, word-aligned in-memory relocation (`safe_memmove`) for `zImage` (`0x44000000`) and DTB (`0x4A000000`) with cache flushing and memory barriers.
  - Maintained complete backward compatibility: automatically falls back to legacy MSIF memory card loading if pre-staging is unavailable.

### Bootstrapper & Installer App (VPK)
- **Touchscreen Graphical User Interface (GUI) Overhaul:**
  - Replaced the legacy terminal/CLI debug screen with a modern, touch-driven handheld graphical user interface.
  - Implemented 2D hardware-accelerated canvas rendering on `/dev/fb0` (CDRAM) with double-buffered page flipping and display VSync synchronization for tear-free 60 FPS presentation.
  - Added full touchscreen interaction: tap any partition card to select target storage, and tap large, finger-friendly action buttons to boot, mount, reinstall, or inspect logs.
  - Preserved complete physical gamepad button shortcut interoperability: Cross (✕) triggers primary action, Square (□) launches debug boot, Triangle (△) copies boot files, Select views logs, and D-Pad cycles partitions.
  - Added graphical modal progress dialogs for file installation and partition mounting with real-time percentage progress bars and tap-to-dismiss feedback.
  - Redesigned boot debug log viewer with full-screen presentation, touch scrolling controls, and color-coded status syntax highlighting.
- **Streamlined Storage Hierarchy & Drive Recommendations:**
  - Designed an uncluttered storage partition browser that displays only active, mounted drives (`ux0:`, `ur0:`) by default in spacious, easy-to-read cards.
  - Added an interactive `[+] SHOW ALL STORAGE DRIVES` toggle card to expand unmounted and system partitions on demand.
  - Added explicit visual recommendation badges: marks `ux0:` with `[RECOMMENDED (SD2VITA)]` (primary recommendation) and `ur0:` with `[RECOMMENDED (INTERNAL)]` (secondary recommendation).
  - Multi-tier action button cards cleanly presenting controller shortcut badges (`CROSS`, `SQUARE`, `TRIANGLE`, `SELECT`), primary action labels, and descriptive subtext without text overlap.
- **Multi-Mount Selection & Internal Storage Support:**
  - Added `ur0:` (internal NAND / eMMC) to partition selection list alongside `ux0:`, `uma0:`, `imc0:`, and `xmc0:`.
  - Re-ordered partition defaults so `ux0:` (primary SD2Vita / storage) and `ur0:` (internal storage) are prioritized.
  - Passed target mount parameter directly to `baremetal-loader.skprx` via `tai_module_args_t`.
  - Updated pre-flight validation checks and LiveArea status notices to confirm Memory Card Independence is active.
  - Bumped application version to `v1.4.0` (`01.40`).

### Rootfs & System Utilities
- **Direct-to-Desktop Boot Preference (`vita-autostart` & `alpine-desktop`):**
  - Added support for booting directly into the IceWM graphical desktop on console startup.
  - Implemented `/usr/bin/vita-autostart` CLI tool and `alpine-desktop --autostart [on|off|status]` commands to manage persistent autostart configuration (`<mount>/linux/desktop_autostart`).
  - Added an interactive prompt during initial `alpine-desktop` package installation asking if the user wishes to boot straight into desktop.
  - Added "Toggle Boot to Desktop" shortcut in the IceWM Settings menu and application launcher.
  - Hardened `vita-login` on `tty1` with a 3-second bypass countdown (press any key to stay in console shell) and a session-level guard preventing desktop respawn loops when logging out.
- **Read-Only Storage Safe Wi-Fi Credential Saving (`vita-wifi`):**
  - Integrated `vita-storage` elevation into `vita-wifi connect` so configuring Wi-Fi persists to storage even when `/mnt/ux0` and `/mnt/ur0` are mounted read-only by default.
  - Temporarily elevates the target storage partition to read-write mode, writes `wpa_supplicant.conf`, flushes file buffers, and safely locks storage back to read-only protection.
  - Added persistent Wi-Fi search and save support for internal system storage (`/mnt/ur0/linux/wpa_supplicant.conf`) across `vita-wifi`, `S45wifi`, and `vita-diagnostics`.
- **Console Touch Keyboard Reshow Button (`fbkeyboard`):**
  - Added a visible, high-contrast `[KEYBOARD]` button at the bottom-right corner of the screen when the touch keyboard is hidden.
  - Adjusted virtual console geometry when hidden to 32 rows (`120x32`), preserving the bottom 32 pixels (`y = 512..544`) from terminal scrolling and cursor output.
  - Added instant visual press feedback with a 40ms button highlight and immediate keyboard restoration upon touch down.
  - Enhanced poll event loop with a 250ms periodic refresh and `SIGCONT` resume handler ensuring the reshow button remains persistently visible and responsive across console text updates.
- **Storage Free Space Validation (`alpine-chroot` & `alpine-desktop`):**
  - Added pre-allocation disk space inspection using POSIX `df` before creating persistent `alpine.img` ext4 containers.
  - Verifies target storage (`ux0:` or `ur0:`) has sufficient free space for the requested container size plus a 32 MB safety buffer, preventing filesystem exhaustion and broken partial image allocations.
  - Added automatic cleanup of partially-allocated images if creation is interrupted or fails.
  - Added flexible unit parsing supporting `G`, `GB`, `M`, and `MB` container size arguments (e.g. `2G`, `2GB`, `512M`, `512MB`) with minimum size validation.

---

## [v1.3.1] - 2026-09-30

### Security & Storage Protection
- **Read-Only Default Storage Mounting (`/mnt/ux0`, `/mnt/ur0`):**
  - Configured `S00mount`, `S05vita`, and diagnostic scripts to mount runtime storage partitions (`ux0:` SD2Vita and `ur0:` internal eMMC) in **read-only (`ro`) mode by default**.
  - Prevents the exFAT/FAT `VolumeDirty` bit from being set on disk during Linux execution, eliminating forced VitaOS database rebuilds and filesystem corruption caused by unexpected crashes or reboots.
- **Graceful SDHCI Quiescing & Power-Down Sequencing:**
  - Implemented `sdhci_vita_quiesce_all()` and `.shutdown = sdhci_vita_shutdown` in `sdhci-vita.c` to disable interrupts, stop card clocks, and quiesce SDIF controllers prior to reboot or poweroff.
  - Added hardware settling delays in `vita-syscon.c` before cutting Game Card peripheral power (`cmd 0x888`). Protects high-capacity microSD cards (including 512GB and 1TB cards) from Flash Translation Layer (FTL) controller lockups caused by sudden power cuts during in-flight MMC bus operations.
  - Set `syscon->reboot_nb.priority = 0`, ensuring block layers and subsystem notifiers flush data cleanly before hardware reset is executed.
- **Storage Management Utility (`vita-storage`):**
  - Created `/usr/bin/vita-storage` CLI tool to inspect mount protection states (`vita-storage status`), temporarily grant read-write access (`vita-storage rw ux0`), and safely sync and lock storage back to read-only (`vita-storage ro ux0`).
- **Safe Reboot & Shutdown Hardening (`vita-reboot`, `reboot`, `inittab`):**
  - Updated `vita-reboot` to flush block caches, deactivate swap, cleanly unmount container and host filesystems, and settle before calling the reboot syscall. Supports execution from both the host environment and within the Alpine chroot container.
  - Mapped standard `reboot`, `poweroff`, and `halt` commands directly to `vita-reboot` via system binaries (`/usr/bin/reboot`, `/sbin/reboot`), shell profile aliases (`/etc/profile.d/reboot.sh`), and container-level wrappers, ensuring legacy commands safely trigger clean shutdown sequencing.
  - Ensured the graphical desktop GUI reboot icon (`reboot.desktop`) and IceWM application menu entries execute `vita-reboot` with an interactive touch confirmation dialog and graceful container unmounting.
  - Automated container loopback teardown in `alpine-chroot` and `alpine-desktop` upon session exit, releasing backing storage files and locking `/mnt/ux0` and `/mnt/ur0` back to read-only (`ro`) without `EBUSY` conflicts.
  - Added a post-unmount settling delay in `/etc/inittab` `::shutdown` actions to allow flash controller write buffers to commit before hardware restart.

### Usability & CLI Improvements
- **Resolved Duplicate Welcome Banner on SSH Login:**
  - Removed redundant `/etc/profile` sourcing from `/root/.profile` and added a session-level guard (`_VITA_WELCOME_SHOWN`) in `/etc/profile.d/welcome.sh`, preventing duplicate banners when opening remote SSH terminal sessions.
- **Added `vita-storage` to Welcome Banner Commands:**
  - Added `- vita-storage : Manage storage write protection (ro / rw)` to the console welcome banner list of useful handheld commands.
- **Clean SSH Disconnection on Reboot:**
  - Updated `vita-reboot` and `/etc/init.d/S50sshd` to gracefully terminate all active OpenSSH client sessions (`killall -15 sshd`) and close TCP sockets before console reboot, preventing remote SSH terminals from hanging indefinitely.
- **Centralized Storage Operations & Script Deduplication:**
  - Consolidated duplicate storage mount discovery and remount routines across `alpine-chroot`, `alpine-desktop`, `vita-diagnostics`, `S05vita`, and `S99bootlog` to use centralized `vita-storage` commands (`mount all`, `ro`, `rw`, `is-ro`).
  - Deduplicated `poweroff`, `halt`, and `reboot` across `/usr/bin` and `/sbin` into a single canonical wrapper (`/usr/bin/reboot`) with relative symlinks (`poweroff -> reboot`, `halt -> reboot`, `/sbin/* -> ../usr/bin/reboot`), eliminating 6 identical redundant files.
  - Hardened `S99bootlog` to respect read-only storage protection, logging persistently only if storage partitions are explicitly mounted read-write.
  - Added storage write elevation to `vita-swap` to prevent write errors on read-only mounts when allocating or removing swapfiles.

---

## [v1.3.0] - 2026-09-28

### Documentation
- **Kernel Plugin Boot Loop Warning (issues #8, #14):**
  - Investigated and documented a known compatibility issue where USB streaming and storage remapping kernel plugins (VitaUSBStream, YAMT, StorageMgr) can cause a boot loop on return to VitaOS after running Linux. Root cause: the baremetal loader reconfigures the MSIF memory card controller and USB subsystem at a hardware level; on the cold reboot back, these kernel plugins encounter unexpected hardware state and crash.
  - Added a prominent `[!WARNING]` callout block to `README.md` Prerequisites listing known problematic plugin categories and a step-by-step boot loop recovery procedure (hold L trigger to bypass plugins, edit `tai/config.txt` via VitaShell).
  - Added a matching `[!IMPORTANT]` disclaimer to `USER_GUIDE.md` Prerequisites with full root cause explanation, known plugin list, and a link to the dedicated recovery section.
  - Added a new "Boot Loop Recovery After Returning to VitaOS" section to `USER_GUIDE.md` FAQ with numbered recovery steps, Safe Mode fallback notes, and long-term workaround guidance.
  - Added the boot loop as a new bullet in the README "Common Troubleshooting" section.
  - Embedded the reference device disclaimer (PS Vita 1000 OLED, 3.65 Enso, no plugins) in both README and USER_GUIDE.
- **Two-Storage Architecture Explanation (issue #16):**
  - Documented the "Sony Memory Card is boot-only, not accessible in Linux" architecture throughout the USER_GUIDE to address repeated user confusion about storage capacity and the 1GB alpine.img default size.
  - Added an `[!IMPORTANT]` callout table at the start of the `alpine-chroot` section in `USER_GUIDE.md` explaining that alpine.img lives on the SD2Vita (not the Sony Memory Card), why the Sony card is not accessible at runtime (no MSIF driver in Linux), and the fallback to internal eMMC.
  - Added a "Customising the alpine.img Size" subsection showing `alpine-chroot --size 4G` and `--recreate` commands for users with large SD2Vita cards.
  - Expanded `USER_GUIDE.md` Section 7 "Managing Files & Storage" with a full "Two-Storage Architecture" reference table and prose explanation.
  - Added a dedicated FAQ entry "Why does Linux only show 1GB of storage when I have an 8GB memory card?" with a complete explanation and resize commands.

### Added
- **Bootstrapper Debug Mode & Diagnostic Logger (`LinuxOnVita.vpk`):**
  - Added a dedicated "Debug Mode" boot option (`[SQUARE]`) in the bootstrapper VPK based on GitHub Issue #12 to trace, display, and record every step of the Linux bootloader handover.
  - **Granular Step-by-Step Reporting:** Inspects system firmware version, hardware model identification (`PCH-1000`, `PCH-2000` Slim, or `Dolce` PSTV), physical Sony memory card MSIF presence, storage mount statuses (`ux0:`, `uma0:`, `xmc0:`, `imc0:`), file integrity and exact byte sizes for `zImage`, `vita.dtb`, `vita2000.dtb`, `vita1000.dtb`, `pstv.dtb`, `payload.bin`, and `baremetal-loader.skprx`.
  - **Dual Persistent Log File Output (`boot_debug.log`):** Writes all boot events with synchronous disk flushing (`sceIoSyncByFd`) to `ux0:data/LinuxOnVita/boot_debug.log` (with fallback to `ur0:data/LinuxOnVita/boot_debug.log`). Ensures logs survive crashes, freezes, and hard hangs so users can inspect them via VitaShell or copy them for bug reports.
  - **Pre-Flight Safety Assessment:** Prevents console blackscreens and freezes by evaluating prerequisites prior to kernel handover, aborting safely if critical boot files or physical memory card requirements are not met.
  - **Integrated On-Screen Log Viewer (`[SELECT]`):** Built-in scrollable log viewer in the VPK main menu allowing users to inspect previous boot logs directly on the console screen without needing a PC or external file manager.
- **Hardware & System Diagnostic Tool (`vita-diagnostics` / `vita-diag`):**
  - Created an on-device diagnostic program (`vita-diagnostics`, with `vita-diag` alias) to help users troubleshoot and collect system logs when experiencing Wi-Fi connection issues or SD card mounting failures.
  - **Storage & SD Card Diagnosis:** Inspects MMC controllers (`/dev/mmcblk*`), partition tables, and mount statuses. If `/mnt/ux0` fails to mount, automatically executes safe read-only test-probes against candidate devices across `exfat`, `vfat`, and `ext4`, reporting the exact failure cause and recommended mount commands.
  - **Wi-Fi & Network Diagnosis:** Verifies Marvell 88W8787 wireless hardware and firmware, inspects `wpa_supplicant` status, analyzes authentication states (`4WAY_HANDSHAKE` password issues, `SCANNING` 2.4GHz vs 5GHz reminders), runs live 2.4GHz RF scans, and tests gateway and DNS ping connectivity.
  - **Privacy Protection:** Automatically redacts Wi-Fi passwords (`psk="[REDACTED_FOR_PRIVACY]"`) across all dumped configurations and logs so users can safely share reports on GitHub or Discord without exposing sensitive credentials.
  - **Multi-Target Storage Guarantee:** Saves formatted reports (`vita-diagnostics.txt`) and complete raw log tarballs (`vita-diagnostics.tar.gz`) to `/mnt/ux0/`, `/mnt/ur0/`, and `/tmp/`. By saving to internal eMMC (`ur0:`), diagnostic reports remain accessible via VitaShell even if the SD card fails to mount entirely.
- **Upgraded Base Alpine Linux Container to v3.24:**
  - Upgraded the bundled mini-rootfs tarball from Alpine 3.20 to the latest stable **Alpine Linux v3.24** (`alpine-minirootfs-3.24.2-armv7.tar.gz`).
  - Configured `alpine-chroot` and `alpine-desktop` to default to Alpine 3.24 package mirrors (`main` and `community`).
  - Added automatic repository migration so existing containers seamlessly transition to v3.24 package repositories on next launch.
- **Enabled System V IPC & Security Namespaces (`CONFIG_SYSVIPC=y`, `CONFIG_USER_NS=y`, `CONFIG_SECCOMP=y`):**
  - Enabled `CONFIG_SYSVIPC=y`, `CONFIG_SYSVIPC_SYSCTL=y`, `CONFIG_USER_NS=y`, `CONFIG_SECCOMP=y`, and `CONFIG_SECCOMP_FILTER=y` in `configs/kernel/vita_defconfig`.
  - Provides full System V IPC support (`shmget`, `shmat`, `shmdt`, `shmctl`, `semget`, `msgget`) across userland processes, eliminating "function not implemented" errors, enabling MIT-SHM shared memory performance in X11 applications, and ensuring modern container sandbox compatibility.
- **Turnkey Graphical Desktop for Alpine Linux (`alpine-desktop`):**
  - Implemented an automated launcher (`alpine-desktop`) that runs a lightweight, memory-optimized **IceWM** desktop environment directly on the PlayStation Vita framebuffer (`/dev/fb0`) via X11 (`Xfbdev` / `Xorg` fbdev), requiring zero 3D GPU acceleration.
  - **Ultra-Low Memory Footprint (~25 MB RAM):** Built on IceWM and PCManFM to consume only ~25 MB RAM, reserving maximal system memory for applications and multitasking.
  - **Shared Storage Container:** Utilizes the same persistent `alpine.img` ext4 container as `alpine-chroot`, sharing installed tools and user files seamlessly.
  - **On-Demand First-Launch Setup:** Keeps the base system download small by downloading and configuring IceWM, X11, and graphical apps only when the user invokes `alpine-desktop`.
  - **Touchscreen & Display Integration:** Native touchscreen support with automatic coordinate calibration (`0 1920 0 1080`), direct touch pointer events, and long-press right-click emulation (`EmulateThirdButton`). Automatically suspends the console `fbkeyboard` during desktop sessions to prevent background typing.
  - **Calibrated Proportional Typography (96 DPI):** Configured X11 framebuffer monitor definitions and Xorg server flags for standard 96 DPI display scaling. Tuned IceWM theme overrides (`prefoverride`) and GTK settings (`Sans 9`) so window titles, start menus, tooltips, and dialog text render at clean, readable, and proportional sizes on the 960x544 screen.
  - **Bundled Graphical Applications Suite:**
    - **Welcome & Control Guide (`vita-desktop-welcome`):** Graphical handheld guide featuring tabbed documentation for system specs, controller inputs, bundled applications, native APK package management, and startup launch preferences.
    - **Web Browser (`badwolf`):** Privacy-oriented, WebKitGTK-based graphical web browser supporting modern HTML5, CSS3, and JavaScript within a handheld memory footprint.
    - **Activity & Resource Monitor (`xfce4-taskmanager` / `taskmanager`):** Full-featured GTK task manager displaying live CPU and memory utilization graphs, running process trees, and task controls powered by `dbus-x11`.
    - **On-Screen Keyboard (`matchbox-keyboard`):** Touch virtual keyboard with a dedicated show/hide toggle script (`toggle-keyboard`), accessible via desktop shortcut and application menu. Configured in floating mode (`layer: OnTop`) so it hovers cleanly above application windows without carving or shrinking the 960x544 desktop workspace.
    - **File Manager (`pcmanfm`):** Fast tabbed file manager managing files, removable storage, and desktop icons.
    - **Text Editor (`mousepad` / `leafpad`):** Modern text editor with syntax highlighting, search/replace, and line numbering.
    - **Terminal Emulator (`sakura`):** Multi-tabbed GTK terminal with customizable fonts, pre-configured shell environment, clean Monospace 9 typography, and direct native CLI access for `apk` package management.
    - **Image Viewer (`feh`):** Lightweight image viewer for photos and screenshots.
    - **Reboot to VitaOS (`vita-reboot`):** Dedicated desktop shortcut and application menu entry to safely sync all storage filesystems and reboot the console directly back to Sony VitaOS (LiveArea), featuring a clean confirmation dialog to prevent accidental triggers.
  - **Analog Stick Mouse Emulation (`vita-input-mapper --desktop`):**
    - Continuous analog stick mouse cursor emulation: Left stick controls 360-degree pointer movement with dynamic non-linear acceleration and a sub-pixel fractional accumulator for pixel-perfect precision on checkboxes, icons, and menus while retaining brisk screen traversal.
    - Proportional right analog stick controls vertical and horizontal scroll wheel navigation (`REL_WHEEL` and `REL_HWHEEL`), scaling naturally with stick deflection.
    - Physical button triggers mapped ergonomically: Cross (✕) and R-Trigger for Left Click, Circle (○) and L-Trigger for Right Click, Square (□) for Middle Click, Start for IceWM Application Menu, and Select for Escape.
    - Seamlessly transitions between Desktop Mouse Mode and Terminal Keystroke Mode upon starting and exiting `alpine-desktop`.
  - **Streamlined Handheld Architecture & Instant Startup:** Desktop helper utilities (`vita-desktop-welcome`, `toggle-keyboard`, `taskmanager`) are deployed directly from the bundled rootfs, allowing `alpine-desktop` to initialize and launch X11 instantly without repetitive runtime connectivity checks.

### Fixed
- **Baremetal Loader Standby Handover & Suspend Interception (`baremetal-loader.skprx`):**
  - Resolved an issue reported in GitHub Issue #12 where launching Linux on PS Vita Slim (PCH-2000) or certain firmware versions caused an immediate black screen with the power LED remaining green.
  - Expanded `ksceSysconResetDevice_hook_func` to intercept both `SCE_SYSCON_RESET_TYPE_POWEROFF` (0x00) and `SCE_SYSCON_RESET_TYPE_SUSPEND` (0x01), ensuring standby transitions always configure the payload and trigger `SCE_SYSCON_RESET_TYPE_SOFT_RESET` rather than placing the console into a sleep state.
  - Added kernel-space persistent logging so `baremetal-loader.skprx` appends payload allocation details, memory addresses, and Syscon reset hook events directly to `boot_debug.log`.
- **Syscon Analog Stick Sampling Initialization (`vita-buttons` & baremetal loader):**
  - Resolved an issue where thumb sticks did not report movement in Linux.
  - Fixed a command payload length calculation bug in `vita-buttons.c`: Syscon command `0x180` (enable analog sampling) was called with `cmd_len = 1` instead of `cmd_len = 2`. Because `1` represents zero data payload bytes, the checksum byte overwrote the sampling mode parameter, causing Syscon to ignore the enable request.
  - Added `vita_syscon_buttons_open` callback to re-assert Syscon command `0x180` whenever the input device node is opened.
  - Added early analog stick initialization (`ctrl_set_analog_sampling(1)`) during the baremetal bootloader handover.
- **Prevented Blockdev Re-Mount Errors (`Can't open blockdev`):**
  - Resolved kernel block device errors (`/dev/vita/ur0: Can't open blockdev` and `/dev/mmcblk1: Can't open blockdev`) occurring during boot and diagnostic collection.
  - Replaced legacy `mountpoint` commands with robust `/proc/mounts` checks across `S99bootlog`, `S05vita`, `S00mount`, `vita-diagnostics`, and `alpine-chroot`, guaranteeing partitions are never mounted repeatedly.
- **Fixed OpenSSH Daemon Restart Failures on DHCP Connection:**
  - Resolved OpenSSH restart failures (`FAIL`) and host key generation errors reported in `/tmp/wifi.log` when associating to Wi-Fi.
  - Replaced intrusive daemon restarts in `S45wifi` and `vita-wifi` with non-destructive status checks (`pidof sshd`), allowing OpenSSH to seamlessly accept connections on new IP leases without dropping existing SSH sessions.
  - Added running and stopped state safeguards to `S50sshd` with `--oknodo` to prevent spurious error logging.
- **Eliminated Duplicate `tmpfs` and Virtual Filesystem Mounts:**
  - Fixed duplicate `tmpfs` mounts on `/dev/shm`, `/run`, and `/tmp` in `df -h` caused by conflicting initialization in `inittab` and `S00mount`.
  - Added `/proc/mounts` verification to `S00mount` before mounting pseudo-filesystems.
- **Ensured Clean exFAT Unmounting & Storage Buffer Flushing on Shutdown:**
  - Resolved `exFAT-fs: Volume was not properly unmounted` warnings on reboot.
  - Added filesystem synchronization (`sync`) steps to `/etc/inittab` before and after service termination, swap deactivation, and filesystem unmounting.
  - Added background logger process tracking and cleanup to `S99bootlog` to release file handles before unmount.

---

## [v1.2.0] - 2026-09-25

### Added
- **SD2Vita (Game Card Slot) Power & High-Speed Support:** Enabled hardware power and high-speed bus negotiation for SD2Vita adapters in the Game Card slot (`SDIF1`):
  - Added Syscon command `0x888` power-on invocation during boot so the physical Game Card slot receives 3.3V VCC.
  - Configured pervasive pad voltage register (`0xE3100124`) for 3.3V signalling on SDIF1.
  - Added `broken-cd` and `cap-sd-highspeed` to the `sdif1` Device Tree node in `vita.dtsi`.
  - Added automatic MMC rescan trigger upon Syscon power stabilization so the microSD card is immediately recognized as `mmcblk1`.
- **Automatic SD2Vita Auto-Mounting & Symlinks:** Updated `S05vita` and `S00mount` to automatically detect `/dev/mmcblk1p1` or `/dev/mmcblk1`, create the `/dev/vita/ux0` device symlink, and mount the card to `/mnt/ux0`.
- **Framebuffer DOOM Controller Exit Confirmation & Quick Exit:**
  - Resolved an issue in `fbdoom` where selecting "Quit Game" from the in-game menu prompted for 'Y' without accepting any PS Vita gamepad buttons.
  - Mapped **Cross (✕)** (`KEY_ENTER`) and **Triangle (△)** (`KEY_TAB`) to confirm menu prompts (`key_menu_confirm`), allowing natural exit confirmation on PS Vita hardware.
  - Mapped **Circle (○)** (`KEY_BACKSPACE`) to abort/cancel menu prompts (`key_menu_abort`).
  - Added universal instant exit controller shortcut: pressing **`START + SELECT`** simultaneously now cleanly exits DOOM from any gameplay screen back to the Linux shell.
  - Ensured `I_Quit()` and `I_Error()` restore terminal modes via `kbd_shutdown()` and cleanly exit the process.
  - Updated in-game exit and confirmation prompts to explicitly reference Cross and Circle buttons.
- **Fixed DOOM Exit Loop & Keystroke Replay (`vita-input-mapper` & `fbdoom`):**
  - Resolved an issue where exiting `vita-doom` (via `START + SELECT` or the in-game menu) caused DOOM to immediately reload upon returning to the shell before exiting on the second attempt.
  - Root cause: while `vita-input-mapper` was suspended (`SIGSTOP`) during gameplay, the kernel evdev queue accumulated physical button events (such as D-Pad Up for walking forward and Cross/Start for menu selection). When resumed (`SIGCONT`), `vita-input-mapper` replayed these queued events into `/dev/uinput`, recalling and executing `vita-doom` from the shell's command history.
  - Added `SIGCONT` signal handling and an automatic evdev queue draining mechanism to `vita-input-mapper` and `fbkeyboard` to discard all stale events buffered during suspension before processing new inputs.
  - Updated `kbd_shutdown()` in `fbdoom` to use `TCSAFLUSH`, flush terminal input with `tcflush()`, and close gamepad handles.
  - Added a settling pause in `vita-doom`'s cleanup trap to allow physical button releases to settle before unpausing background input daemons.
- **Fullscreen 960x544 Scaling & High-Speed Blitter (`fbdoom`):**
  - Overhauled `i_video_fbdev.c` in `fbdoom` to scale DOOM to full screen (960x544) edge-to-edge on the PlayStation Vita display by default, eliminating the black side and vertical borders of the previous 640x400 window.
  - Implemented direct zero-copy memory mapping (`mmap`) of `/dev/fb0` to eliminate per-frame `lseek()` and `write()` kernel syscall overhead.
  - Engineered an optimized horizontal 3x pixel unrolling and precomputed palette conversion lookup table (`palette32`), coupled with row repetition caching (`memcpy`) to blit frames in under 0.6ms.
  - Added support for alternative aspect modes: `vita-doom -aspect` for 4:3 pillarbox (725x544) and `vita-doom -integer` for 2x centered windowing (640x400).
- **Display Brightness & Model-Aware Backlight Control:**
  - Resolved a critical bug in `vita-baremetal-linux-loader` where `sysroot_model_is_vita()` was evaluated before `sysroot_model_is_vita2k()`, causing all consoles (including PS Vita 2000 Slim) to load `vita1000.dtb` which had I2C bus 1 disabled.
  - Corrected DTB loading order so PS TV loads `pstv.dtb`, PS Vita 2000 loads `vita2000.dtb`, and PS Vita 1000 loads `vita1000.dtb`.
  - Enabled I2C bus 1 in `vita1000.dts` and fallback `vita.dtb` so `/dev/i2c-1` is universally available.
  - Overhauled `vita-brightness` to perform automatic hardware model detection:
    - On **PS Vita 1000 (OLED)**: Displays clear hardware notices explaining that the emissive OLED display is locked to 100% full brightness (Level 15 Gamma) at boot and does not have an adjustable LCD backlight, preventing misleading success messages.
    - On **PS Vita 2000 (Slim / LCD)**: Dynamically controls the hardware PWM backlight via `/dev/i2c-1` at address `0x64`, scaling across the hardware duty cycle range (`0x1F` to `0xFF`), and verifies command success.
- **Alpine Linux Chroot Isolation & Command Execution:**
  - Clarified environment isolation in documentation and interactive banners, explaining that packages installed via `apk` are confined to the chroot container (`/mnt/alpine`) and are not accessible from the base BusyBox shell.
  - Added visual environment prompt (`alpine@vita:~#` in cyan) inside the chroot to clearly distinguish between host and chroot sessions.
  - Added support for running one-shot commands inside Alpine directly from the base shell via `alpine-chroot run <command>`, `alpine-chroot -- <command>`, or `alpine-chroot -c "<command>"`.
- **Compressed ZRAM & Memory Safety Management (`vita-swap`):**
  - Enabled kernel `CONFIG_ZRAM=y`, `CONFIG_ZSMALLOC=y`, `CONFIG_SWAP=y`, and `CONFIG_ZRAM_BACKEND_LZ4=y` with default LZ4 compression in `configs/kernel/vita_defconfig` and build orchestration.
  - Automatically initializes a high-priority (100) 256MB compressed ZRAM swap pool on boot in `S00mount`, expanding usable RAM to ~768MB - 1GB with near-zero latency to eliminate Out-Of-Memory (OOM) crashes during heavy package installations or compilation.
  - Added support for physical swapfiles on SD card or internal storage (`/mnt/ux0/swapfile`), automatically mounted at boot-time with secondary priority (10).
  - Created `vita-swap` CLI utility for inspecting memory telemetry, creating formatted swapfiles with contiguous blocks, resizing ZRAM on the fly, and persisting auto-mount configurations in `/etc/vita-swap.conf` and `/etc/vita-zram.conf`.
- **Comprehensive User Guide (`USER_GUIDE.md`):**
  - Authored an in-depth end-user manual covering console navigation, touchscreen keyboard usage, physical gamepad shortcuts, built-in system tools (`vita-wifi`, `vita-brightness`, `vita-swap`, `vita-doom`), remote SSH workflows, and real-world software installations in Alpine Linux (from micro web servers and network utilities to native C compilation).
  - Streamlined `README.md` to focus on distribution overview, hardware support matrix, quick installation, and source build instructions.

---

## [v1.1.0] - 2026-09-24

### Added
- **All-in-One Application (`app/LinuxOnVita`):** Rebuilt the bootstrapper into a native, tracked project under `app/` (Title ID `LNXONVITA`, named `LinuxOnVita.vpk`).
- **Dynamic Storage Partition Detection & Sizing:** Integrated `sceIoDevctl` to query and display all active storage partitions (`xmc0:`, `ux0:`, `uma0:`, `imc0:`) with total capacity and free space in real-time.
- **Custom Memory Card Mount Selection:** Users can select their official Sony Memory Card partition (`xmc0:`, `ux0:`, `uma0:`, `imc0:`) using D-Pad Up/Down or L/R shoulder buttons. This resolves issues on consoles where SD2Vita is `ux0:` and the Sony card is mapped to `xmc0:` or `uma0:`.
- **Persistent Mount Preference:** Automatically saves and restores the user's selected mount across reboots in `ur0:data/LinuxOnVita/mount.cfg` (with `ux0:` fallback).
- **Multi-Path Baremetal Loader (`xmc0:` & `ur0:`):** Updated `baremetal-loader.skprx` and `0001-loader-features.patch` to search `xmc0:linux/payload.bin` and `ur0:linux/payload.bin` so the kernel plugin reliably locates the payload on secondary mounts.
- **On-Device Partition Mounting (`_vshIoMount`):** Added native VSH bridge mounting support inside `LinuxOnVita`. Automatically mounts `xmc0:` on launch if unmounted, and allows users to manually mount unmounted storage partitions (`xmc0:`, `uma0:`, `imc0:`) directly with [X] without needing to launch VitaShell first.
- **UI Screen Buffering & Formatting:** Refined all text strings to fit within 56 characters per line to eliminate line wraps on the Vita's 60-column debug display, and introduced clean screen wipes during boot and installation routines.
- **Bundled Linux Payload & 1-Click Installer:** The single `LinuxOnVita.vpk` bundles all built Linux files (`zImage`, `vita.dtb`, `payload.bin`, `baremetal-loader.skprx`, and configuration templates) directly inside `app0:data/`. Users can install or update all files directly to their chosen memory card partition (`<mount>/linux/`).
- **Boot File Copy Helper:** Added a 1-click copy action (TRIANGLE) in the application UI that copies `zImage` and Device Tree files to the selected memory card partition.
- **Reinstall & Update Support:** Added a reinstall/update shortcut (SQUARE) to refresh or repair memory card files directly from the bundled payload at any time.
- **Interactive On-Device Wi-Fi Manager (`vita-wifi`):** Introduced a lightweight command-line and interactive TUI Wi-Fi management utility running on `/usr/bin/vita-wifi`:
  - `vita-wifi scan`: Scans wireless channels and renders an ASCII table of available SSIDs, signal levels (`[====]`), and security types (WPA2, Open, etc.), with interactive numbered selection.
  - `vita-wifi connect <SSID>`: Prompts for passphrase, creates/updates network blocks, syncs persistently across boot mounts (`/mnt/ux0/linux/`, `/mnt/xmc0/linux/`, `/mnt/uma0/linux/`), and automatically restarts `wpa_supplicant` and `udhcpc`.
  - `vita-wifi status`: Displays live network telemetry including current SSID, BSSID, RSSI dBm signal level, assigned IP address, and MAC address.
  - `vita-wifi off / on`: Toggles wireless power dynamically via `rfkill` / `ip link` to preserve battery.
  - Interactive menu interface launched by running `vita-wifi` without arguments.
- **Dynamic Wi-Fi Service Daemon (`S45wifi`):** Enhanced init script to auto-create control interface sockets (`/var/run/wpa_supplicant`), load multi-mount configurations (`ux0:`, `xmc0:`, `uma0:`), and start an idle fallback supplicant if no network profile exists, allowing immediate zero-configuration onboarding with `vita-wifi`.
- **Buildroot Source Compilation of `wpa_cli` and `wpa_passphrase`:** Configured Buildroot (`BR2_PACKAGE_WPA_SUPPLICANT_CLI=y`, `BR2_PACKAGE_WPA_SUPPLICANT_PASSPHRASE=y`, and `BR2_PACKAGE_WPA_SUPPLICANT_CTRL_IFACE=y`) and added `patches/vita-linux-port/0002-enable-wpa-cli.patch` to compile both utilities natively from official upstream source code during the build process, eliminating pre-built binary blobs from the repository.

### Changed
- **Dual Release Packaging:** Updated release packaging to distribute both the standalone `LinuxOnVita.vpk` (for quick 1-click on-device installs) and `LinuxOnVita-release-*.zip` (full archive with manual payloads and installation guides) as separate release assets.
- **Streamlined Wi-Fi Setup Flow:** Updated the main documentation and quick start guides to highlight `vita-wifi` as the primary on-device connection workflow, eliminating the manual `wpa_supplicant.conf` or `wifi.conf` editing step while keeping it documented as an optional headless alternative.
- **Official Sony Memory Card Requirement:** Clarified that an official physical Sony memory card is strictly required on all hardware models (both 1000 and 2000 consoles) to boot Linux. Corrected misleading documentation that previously suggested PS Vita 2000 Slim could boot using internal 1GB storage without an official memory card.
- **SD2Vita Setup Guide:** Expanded troubleshooting and setup guidance explaining that SD2Vita users must target their official Sony memory card (typically `xmc0:` or `uma0:`) because the baremetal payload only interfaces with MSIF hardware and cannot read from SD2Vita.
- **License Unification (GPL-3.0):** Unified the project under the GNU General Public License v3.0 (GPL-3.0). This aligns the repository license with upstream component requirements, specifically the native `app/` bootstrapper (derived from GPL-3.0 `vita_plugin_linux_loader`) and `fbdoom` (GPL-2.0+).
- **Dynamic Wireless Interface Support (`mlan0` / `wlan0`):** Enhanced all wireless networking scripts, `vita-wifi`, and `network/interfaces` to auto-detect both `mlan0` (native Marvell `mwifiex` hardware driver interface on PS Vita) and standard `wlan0`, ensuring consistent detection and connectivity across any network stack.

### Fixed
- **`wpa_cli` control interface (`CONFIG_CTRL_IFACE`):** Added `BR2_PACKAGE_WPA_SUPPLICANT_CTRL_IFACE=y` to the vita_defconfig. Without this flag the build produced a non-functional `wpa_cli` reporting `CONFIG_CTRL_IFACE not defined - wpa_cli disabled`. With the fix, `wpa_cli` can open its Unix domain socket at `/var/run/wpa_supplicant` and exchange commands with the running `wpa_supplicant` daemon, enabling `vita-wifi scan`, `vita-wifi connect`, and `vita-wifi status` to function correctly.
- **`udhcpc` DHCP client daemon backgrounding:** Fixed conflicting flags (`-b -n -t 5`) in `vita-wifi` where `-n` overrode `-b` and caused the DHCP client to terminate immediately if not answered within 5 seconds, rather than staying active in the background.
- **`vita-wifi` scan table deduplication:** Fixed an AWK array indexing bug where multiple access points or dual-band routers broadcasting the same SSID caused duplicate rows in the ASCII scan table and `/tmp/vita_wifi_scan.list`.
- **`S45wifi` unconfigured template handling:** Updated candidate config scanning in `S45wifi` to verify that found files contain actual network credentials rather than unedited template placeholders (`YourWiFiNetworkName`, `YourNetworkName`), allowing the clean zero-config idle supplicant stack to initialize immediately on unconfigured systems.
- **I/O read error handling in `app/main.c` (`copy_file`):** Added explicit validation of negative return codes from `sceIoRead` to ensure storage read failures are accurately reported as critical errors instead of reporting false `[OK]` status.
- **`build_kernel.sh` fallback branch parity:** Added missing defconfig copying, kernel patch application (`patches/kernel/*.patch`), and EXT4 filesystem configuration to the standalone fallback branch of `build_kernel.sh`.
- **Wi-Fi privacy guarantee in release builds:** Isolated local Wi-Fi configurations during `build_release.sh` (`IS_RELEASE_BUILD=1`) and ensured `build_loaders.sh` always bundles a clean generic template, preventing developer credentials from being packaged into `rootfs.cpio.zst` or `LinuxOnVita.vpk`.

### Removed
- **Static Battery Telemetry (`vita-battery`):** Removed the static bootloader handoff and `vita-battery` command. Because the hardware fuel gauge (TI bq27520) is isolated on the Syscon companion microcontroller's private I2C bus and live streaming is not yet reverse-engineered, the static snapshot did not reflect runtime battery state or charging changes and caused confusion.
- **Dead Buildroot Config (`configs/buildroot.config`):** Removed the 3,840-line unused static Buildroot `.config` file that was superseded by `vita-linux-port/buildroot-vita/configs/vita_defconfig`.
- **Legacy Bootstrapper Directory (`sources/vita_plugin_linux_loader/`):** Removed the untracked clone of the legacy bootstrapper that was replaced by `app/`.
- **Redundant `rootfs.cpio.zst` in release packaging:** Removed separate copying and instruction steps for `rootfs.cpio.zst` from `build_release.sh` since the rootfs is linked directly into `zImage`.

---

## [v1.0.0] - 2026-09-22 - First Public Release

### Added (vs. raw upstream projects)

#### Interactive Input
- **On-screen touch keyboard (`fbkeyboard`):** Full framebuffer virtual keyboard rendered directly on `/dev/fb0` with dual ABC / ?123 layout, Hide/Show toggle, and VT isolation. No UART cable needed.
- **Physical button mapper (`vita-input-mapper`):** D-Pad, Cross (Enter), Circle (Backspace), Square (Space), Triangle (Tab), and L-Trigger (Ctrl+C) mapped via `/dev/uinput` for full terminal navigation.

#### Hardware Fixes
- **Fixed button input mask (`0x4037ffff`):** Corrected the upstream XOR mask `0x4037fcf9` that inverted D-Pad Right, Down, Select, and L-Trigger (causing D-Pad Right to be permanently stuck ON in all applications including DOOM).
- **Analog stick initialization:** Added Syscon command `0x180` during kernel probe and baremetal handover to enable both analog stick axes.

#### Display
- **100% full brightness on boot:** Patched both OLED (Vita 1000) and LCD (Vita 2000) baremetal loaders to initialize at maximum brightness. Upstream defaults to gamma level 0 (OLED) / 50% PWM (LCD).
- **`vita-brightness` CLI:** Runtime brightness control from 0-100% via I²C for LCD models. OLED models hardwired to max.

#### Networking
- **Zero-config Wi-Fi auto-connect:** Drop credentials into `configs/wifi.conf` before building. System auto-joins WPA2 networks and starts OpenSSH on boot.
- **~12 second SSH ready time:** Fixed Linux CRNG entropy stall by enabling the 144 MHz ARM Global Timer clocksource (upstream: ~2.5 minute delay).
- **mDNS hostname:** Accessible as `vita.local` over the local network.

#### Storage & Package Management
- **Auto-mounting:** Automatic mounting of `/mnt/ux0` (SD2Vita / Sony memory card), `/mnt/ur0` (internal eMMC), and `/mnt/uma0` on boot.
- **Alpine Linux chroot (`alpine-chroot`):** Persistent ext4 loopback image on SD card or internal storage with full `apk` package management. Supports configurable size, custom paths, RAM mode, and graceful SIGINT cleanup.

#### Power & Battery
- **Hardware battery telemetry (`vita-battery`):** Percentage, voltage, and charging state captured during bootloader handover and accessible via CLI. Displayed on the SSH login banner.

#### Gaming
- **Framebuffer DOOM (`vita-doom`):** Pure-C `fbdoom` engine with twin-stick and D-Pad controls, right-stick strafe, analog deadzones, and automatic suspension/resumption of background input daemons during gameplay.

#### Build System
- **One-command Docker build:** `./build.sh all` orchestrates all toolchains, kernel patches, Buildroot overlays, and VPK packaging automatically.
- **`./build.sh release`:** Packages a distributable zip for GitHub Releases (no Wi-Fi credentials included).

### Fixed (upstream bugs)
- Button XOR mask causing D-Pad Right to be permanently active (`0x4037fcf9` → `0x4037ffff`)
- CRNG entropy stall delaying boot by ~2.5 minutes (Global Timer clocksource enabled)
- Alpine chroot APK repos now detect tarball version instead of hardcoding v3.20
- Alpine chroot pseudo-filesystems now unmount correctly on SIGINT (Ctrl+C)

### Upstream Projects This Builds Upon
- [vita-linux-port](https://github.com/incognitojam/vita-linux-port) by **incognitojam**: Linux 6.12 port, Wi-Fi power sequencing, eMMC driver, Buildroot integration
- [linux_vita](https://github.com/incognitojam/linux_vita) by **incognitojam**: Modernized Linux 6.12 kernel tree
- [linux_vita](https://github.com/xerpi/linux_vita), [vita-baremetal-loader](https://github.com/xerpi/vita-baremetal-loader), [vita-libbaremetal](https://github.com/xerpi/vita-libbaremetal) by **xerpi**: Original Linux on PS Vita pioneer
- [vita_plugin_linux_loader](https://github.com/DvaMishkiLapa/vita_plugin_linux_loader) by **DvaMishkiLapa**: Bootstrapper VPK

---

*For older history see the [GitHub commit log](https://github.com/devwithzachary/LinuxOnVita/commits/main).*
