# LinuxOnVita v2.1.0: Complete User Guide

Welcome to the user manual for **LinuxOnVita v2.1.0**. This guide covers installing and updating LinuxOnVita, using the first-launch setup wizard, navigating XFCE4 Desktop and Alpine CLI modes, PlayStation TV setup, USB Gadget modes, motion sensors, audio/power/storage controls, and troubleshooting.

---

## Table of Contents

1. [Prerequisites & Safety](#1-prerequisites--safety)
2. [Installing & Updating LinuxOnVita](#2-installing--updating-linuxonvita)
3. [First-Launch Setup Wizard (`vita-installer`)](#3-first-launch-setup-wizard-vita-installer)
4. [XFCE4 Desktop & Alpine CLI Modes](#4-xfce4-desktop--alpine-cli-modes)
5. [Controls Reference (Handheld & PlayStation TV)](#5-controls-reference-handheld--playstation-tv)
6. [Networking, Bluetooth & Optional Extras](#6-networking-bluetooth--optional-extras)
7. [Audio, Battery, Sleep & Brightness](#7-audio-battery-sleep--brightness)
8. [Storage Safety, SSH & File Transfers](#8-storage-safety-ssh--file-transfers)
9. [Troubleshooting & Recovery](#9-troubleshooting--recovery)

---

## 1. Prerequisites & Safety

* **Supported Consoles:** PS Vita 1000 (OLED), PS Vita 2000 (Slim LCD), and PlayStation TV (VTE-1000 HDMI).
* **Custom Firmware:** Firmware **3.60 or 3.65** with HENkaku / Enso.
* **Enable Unsafe Homebrew:** Open **Settings -> HENkaku Settings** and enable **Unsafe Homebrew** (required so the kernel loader plugin can execute; otherwise VitaOS reports `0x8002D003`).
* **Storage:** Install boot files to **SD2Vita (`ux0:`)** or **internal storage (`ur0:`)**. No official Sony memory card is required.
* **Backups:** Always back up your SD2Vita microSD card before running baremetal Linux. LinuxOnVita mounts Vita partitions read-only by default to protect VitaOS data.

---

## 2. Installing & Updating LinuxOnVita

1. Download **`LinuxOnVita.vpk`** from the GitHub Releases page.
2. Transfer `LinuxOnVita.vpk` to your console via VitaShell (USB or FTP) and press **CROSS (X)** to install it.
3. Launch **LinuxOnVita** from the LiveArea.
4. Choose your target partition (`ux0:` for SD2Vita or `ur0:` for internal eMMC).
5. Press **CROSS (X)** on **Launch Linux** to write/verify boot files and boot into Linux.
   * **Updating an existing install:** After installing a newer `LinuxOnVita.vpk`, press **TRIANGLE** inside the app to force-reinstall the updated kernel (`zImage`), device trees (`*.dtb`), and baremetal loaders to `<mount>/linux/`.
   * **Boot diagnostics:** Press **SQUARE** inside the app (or **SELECT** during the Linux boot splash) to show live kernel and init output.

---

## 3. First-Launch Setup Wizard (`vita-installer`)

On first boot, **LinuxOnVita Setup** guides you through 8 steps using touch, gamepad buttons, USB mouse, or USB keyboard:

1. **Welcome & Hardware Check:** Verifies console model (1000, 2000, or PSTV), CPU/RAM, SGX543 GPU, and network hardware. Press **CIRCLE** at this step to reboot back to VitaOS.
2. **Wi-Fi / Ethernet Connection:** Scans nearby Wi-Fi networks and detects active wired Ethernet (`eth0` on PSTV). Select a network to enter its password (using the on-screen keyboard or a physical USB keyboard) or continue over Ethernet / offline.
3. **Choose Your Edition:**
   * **Alpine Desktop:** Full XFCE4 desktop with the `Vita-Cobalt-MD3` theme, NetworkManager, Blueman Bluetooth, PipeWire audio, and SGX543 2D/3D acceleration (requires internet).
   * **Alpine CLI:** Lightweight persistent Alpine console with `fbkeyboard` touch typing and gamepad navigation.
4. **Storage & Upgrade Strategy:** Pick `ux0:` or `ur0:` and choose your container size (1 GB to 8 GB). If an existing `alpine.img` is found, you can Keep Existing, Upgrade In-Place, or Fresh Install.
5. **Memory & Swap:** Uses smart ZRAM + swapfile defaults (or customize ZRAM and swap sizes).
6. **Account & System:** Set your Linux username, password, hostname, and `sudo` access. A new account created with sudo enabled and the password left blank gets passwordless sudo for that account.
7. **Optional Extra Software:** Choose optional bundles (`webui`, `gputools`, `vpn`, `docs`, `games`, etc.). Setup automatically checks that selected bundles fit inside your chosen container size.
8. **Install & Launch:** Formats/updates `alpine.img`, installs Alpine Linux 3.25, and boots straight into your chosen edition.

---

## 4. XFCE4 Desktop & Alpine CLI Modes

### Desktop Mode (`XFCE4`)
* **Taskbar (Bottom Panel):**
  * **Apps (Whisker Menu):** Browse installed apps, Terminal, Files, Wi-Fi/Bluetooth settings, Welcome Guide, CPU Power Profiles, and session actions.
  * **System Tray:** NetworkManager Wi-Fi/Ethernet applet, Blueman Bluetooth applet, PipeWire volume slider/mute, handheld battery indicator (hidden on PSTV), clock, and the **Power & Session** button (`vita-power-gui`) in the bottom-right corner.
* **Desktop Icons:** Home, Terminal, Files, and On-Screen Keyboard.
* **Included MD3 Utilities:**
  * **Welcome Guide (`vita-welcome-gui`):** Quick reference for controls and extras, with a "Show on startup" toggle.
  * **CPU Power & Frequency (`vita-cpu-gui`):** Switch between 500 MHz Overclock (opt-in boost), 444 MHz Max, 333 MHz Balanced, Dynamic (`schedutil`), and 111 MHz Powersave.
  * **USB Gadget Modes (`vita-usb-gui`, Vita 1000/2000):** Switch between CDC NCM Ethernet, RNDIS Ethernet, ACM Serial, Composite (NCM + Serial), and Off.
  * **Power & Session (`vita-power-gui`):** Log Out, Restart to VitaOS, or Power Off.

### Switching Between Desktop and CLI Modes
* To switch to **Alpine CLI** from Desktop, run `vita-config` (or `sudo vita-config`) in Terminal -> **Desktop / Boot Mode**, or log out to the console.
* To launch **XFCE4 Desktop** from CLI, run `alpine-desktop` (or `sudo alpine-desktop`).

---

## 5. Controls Reference (Handheld & PlayStation TV)

### PS Vita 1000 / 2000 Handheld Controls
* **Left Analog Stick / Front Touchscreen:** Move mouse cursor (XFCE4)
* **Cross / Single Tap:** Left click (XFCE4) / Select (CLI & Installer)
* **Circle / Two-Finger Tap:** Right click (XFCE4) / Back or Delete
* **D-Pad / Right Analog Stick:** Arrow keys / Scroll
* **L / R Triggers:** Page Up / Page Down
* **PS Button (Tap):** Toggle On-Screen Keyboard (`fbkeyboard` in CLI, virtual keyboard in Desktop)
* **PS Button + Volume Up / Down (Vita 2000 Slim):** Step LCD backlight brightness
* **Volume Up / Down:** Adjust system audio volume
* **START:** Open Apps menu (Desktop) / Confirm (Installer)
* **SELECT:** Escape / Toggle boot log during splash
* **Power Button (Short Press):** Hardware display sleep / wake
* **Power Button (Hold 3+ Seconds):** Clean system shutdown

### PlayStation TV (VTE-1000) Controls & Peripherals
* **USB Host (Rear USB-A Port):** Plug in USB keyboards, mice/trackpads, USB touchscreens, wired PS3/PS4/DualSense, Nintendo Switch, and Xbox controllers, USB audio DACs, flash drives, or USB hubs (all work in both `vita-installer` and XFCE4).
* **Bluetooth Controllers & Peripherals:** Pair DualShock 3/4/DualSense or Bluetooth keyboards/mice via the taskbar Bluetooth icon or `vita-bluetooth`.
* **Wired Ethernet:** Plug an Ethernet cable into the PSTV LAN port for automatic `eth0` DHCP networking.

---

## 6. Networking, Bluetooth & Optional Extras

### Wi-Fi & Ethernet
* **Desktop:** Click the network icon in the taskbar (or open **Wi-Fi Manager** from Apps) to scan and connect. Saved Wi-Fi credentials from setup are automatically imported into NetworkManager.
* **CLI:** Run `vita-wifi` or `nmtui`.
* **SSH:** OpenSSH starts automatically when networking is up. Connect via `ssh <username>@<ip>` (or `ssh <username>@vita.local`).

### Bluetooth
* **Desktop:** Click the Bluetooth icon in the taskbar to open `blueman-manager` and scan/pair devices.
* **CLI:** Run `vita-bluetooth` or `bluetoothctl`.

### USB Gadget Modes (PS Vita 1000 / 2000)
* **Desktop:** Open **USB Gadget Modes** (`vita-usb-gui`) from the Apps menu to switch between CDC NCM Ethernet, RNDIS Ethernet, ACM Serial, Composite (NCM + Serial), or Disable.
* **CLI / TUI:** Run `vita-config usb` or use `vita-usb-gadget` directly:
```sh
vita-usb-gadget status
sudo vita-usb-gadget ncm                            # USB Ethernet at 172.16.42.1/24
sudo vita-usb-gadget rndis                          # Legacy Windows USB Ethernet
sudo vita-usb-gadget serial                         # Exposes /dev/ttyGS0 -> PC /dev/ttyACM0
sudo vita-usb-gadget composite                      # NCM Ethernet + ACM Serial together
sudo vita-usb-gadget mass-storage /path/to/img [ro] # Expose disk image or block device
sudo vita-usb-gadget stop
```
* **Host PC SSH over USB Ethernet:** On a Linux host PC with NCM active, assign `172.16.42.2/24` to the new USB network interface and connect with `ssh <username>@172.16.42.1`.

### Optional Extras (`vita-extras`)
Install or remove optional software bundles inside Alpine anytime:
```sh
vita-extras list
sudo vita-extras install webui      # Web Management Portal on port 8080
sudo vita-extras install gputools   # vita-drm-test, vita-gl-test, vita-gpu-gui
sudo vita-extras install vpn        # WireGuard, OpenSSH, vita-tun
sudo vita-extras install dissent    # GTK4 Discord client from Alpine community
sudo vita-extras install games      # Quake (vita-quake)
```

The desktop installer's **Web Browsers** bundle includes NetSurf, BadWolf, and Dillo. NetSurf opens DuckDuckGo Lite when started with a new profile. Use BadWolf for sites that require JavaScript. On an existing desktop, install NetSurf with `sudo apk add netsurf`, then start a new desktop session to initialize its homepage. Existing NetSurf preferences are preserved.

---

## 7. Audio, Battery, Sleep & Brightness

* **Audio:** PipeWire runs automatically in Desktop mode. Adjust volume from the taskbar speaker icon or with the Vita Volume buttons. On handhelds, plugging in 3.5mm headphones switches output automatically from speakers to headphones. On PSTV, audio routes over HDMI (`PS TV HDMI Audio`).
* **Battery & Thermals (Handhelds):** Run `sensors` in Terminal to view battery and PMIC temperatures, or hover over the taskbar battery icon for live percentage, charging state, and remaining runtime.
* **Sleep Mode (Handhelds):** Short-press the Power button to turn off the OLED/LCD panel and drop CPU/GPU clocks to idle while keeping background SSH/downloads alive. Press Power or the PS button to wake.
* **Brightness (PS Vita 2000 Slim Only):** Hold the **PS Button** and press **Volume Up / Down**, or run `vita-brightness`. (PS Vita 1000 OLED uses fixed Level 15 Gamma; PSTV uses external TV/monitor brightness.)
* **Opt-In 500 MHz CPU Overclock:** Enable `500 MHz Overclock` in `vita-cpu-gui`, `vita-config cpu`, or run `sudo vita-cpu overclock`. Monitor battery and PMIC temperatures via `sensors` during sustained workloads.
* **Motion Sensors (`vita-motion`):** PS Vita 1000 (`Barkley` SPI1) and PS Vita 2000 (`MPU-6500` + `AK09911`) expose 3-axis accelerometer, gyroscope, and compass sensors through Linux `IIO` and `evdev` with automatic idle standby. Run `vita-motion-test` to inspect live readings.

---

## 8. Storage Safety, SSH & File Transfers

* **Read-Only Storage Protection:** `/mnt/ux0` and `/mnt/ur0` are mounted read-only by default. Your persistent Alpine system lives inside `alpine.img` on your chosen partition.
* **Temporarily Enabling Write Access:** Run `sudo vita-storage rw ux0` when needed, then `sudo vita-storage ro ux0` when finished. Always reboot cleanly via `vita-reboot` or the **Power & Session** menu.
* **Wireless File Transfers:** Use `scp`/`sftp` over SSH, or install the `webui` bundle (`sudo vita-extras install webui && sudo vita-webui start`) and open `http://<VITA_IP>:8080` in a browser.

---

## 9. Troubleshooting & Recovery

* **Badwolf startup:** Badwolf uses software rendering on LinuxOnVita. Inside the Alpine chroot, Bubblewrap isolates the whole browser because WebKit cannot start its per-process sandbox there. This gives less separation between browser processes. The fallback can access its profile directories and `~/Downloads` from your home directory. On an older image, install the helper with `sudo apk add setpriv`. If your administrator account requires a password, run `badwolf` in XFCE Terminal so sudo can prompt.

* **Boot Log Inspection:** Boot logs are saved to `/tmp/boot-init.log` and copied to `/mnt/ux0/linux/boot-debug.log` (or `ur0:linux/boot-debug.log`). Press **SELECT** during the boot splash to view live logs on screen.
* **Resetting Setup / Re-running the Installer:** Delete `<mount>/linux/alpine.img` (or choose Fresh Install on Step 4 after booting with a clean trigger) or run `sudo vita-installer` from a root rescue shell.
* **Boot Loop Returning to VitaOS:** Hold **L trigger** while powering on to disable taiHEN plugins temporarily, open VitaShell, and comment out conflicting `*KERNEL*` plugins (such as `VitaUSBStream`, `YAMT`, or `StorageMgr`) in `ur0:tai/config.txt` or `ux0:tai/config.txt`.
