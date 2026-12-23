# LinuxOnVita Roadmap

This roadmap outlines completed releases, active hardware reverse-engineering work, and prioritized upcoming milestones for LinuxOnVita across the PlayStation Vita 1000 (OLED), PlayStation Vita 2000 (Slim LCD), and PlayStation TV (VTE-1000 HDMI). Milestones are organized by practical hardware completeness, handheld ergonomics, and real-world user impact, with the overarching goal of bringing **every PlayStation Vita hardware subsystem** online under mainline Linux 6.12.

> [!NOTE]
> Each hardware subsystem follows our two-stage clean-room reverse-engineering workflow proven on `vita-drm` IFTU, MIPI DSI, and PowerVR SGX543MP4+ 2D/3D:
> 1. **On-Device VitaOS Hardware Probe** (clean-room `.vpk` probe modeled on `tools/probes/vita-gpu-probe`) to capture exact Pervasive clocks/resets, Syscon SPI commands, TrustZone SMC calls, and MMIO register state on physical consoles.
> 2. **Native Linux 6.12 Kernel Driver + Userspace Integration** verified on physical PS Vita hardware with zero proprietary code committed to the repository.

---

## Multi-Release Hardware & Platform Pipeline

```mermaid
flowchart LR
    V17["v1.7.0 (Released)\nIFTU KMS + SGX543 2D\nX11 EXA/Xv + Overlay"] --> V18["v1.8.0 (Released)\nSGX543MP4+ 3D GPU\nEGL + GLES2 + libGL"]
    V18 --> V20["v2.0.0 (Released)\nEnd-to-End Linux + MD3\nAudio + Battery + Sleep"]
    V20 --> V21["v2.1.0\nKernel Perf + 500MHz/BUS\n6-Axis IMU + USB Gadget"]
    V21 --> V22["v2.2.0\nToshiba Venezia DSP\nV4L2 H.264 Hardware Decode"]
    V22 --> V23["v2.3.0\nSony Memory Card (MSIF)\nDual Cameras + DMA"]
    V23 --> V24["v2.4.0\nSysadmin, Dev Suite &\nTurnkey Gaming Hub"]
```

---

## Release Milestones Overview

| Version | Status | Milestone Theme | Primary User Value |
| :--- | :--- | :--- | :--- |
| **[v1.4.0]** | Released | **Core Architecture, Storage Independence & Quad-Core SMP** | 4-Core SMP performance, Sony card independence, persistent read-only storage safety, `CONFIG_TUN` mesh networking, and CLI keyboard reshow button. |
| **[v1.5.0]** | Released | **Handheld Ergonomics, Screen Protection & Performance Controls** | Hardware CPU frequency scaling (`vita-cpu`: 111-444 MHz), first-boot onboarding wizard (`vita-setup`), display sleep and auto-dimming (`vita-powerd`), and gamepad input mapping. |
| **[v1.6.0]** | Released | **Wireless Freedom, Web Management & Peripheral Controls** | Web-based wireless file transfer portal (`http://vita.local:8080`), Bluetooth peripheral pairing (`bluez`), handheld TUI control center (`vita-config`), native X11 Wi-Fi/CPU GUIs, and in-app GitHub update checker. |
| **[v1.7.0]** | Released | **Hardware KMS Display, SGX543 2D GPU & Video Overlay** | `vita-drm` atomic KMS across OLED/LCD/PSTV HDMI, PowerVR SGX543MP4+ PTLA 2D acceleration + BIF MMU, IFTU Plane B YUV420/NV12 scaling overlay, custom `xf86-video-vita` EXA/Xv driver, and `vita-gpu` benchmark suite. |
| **[v1.8.0]** | Released | **PowerVR SGX543MP4+ Full 3D GPU, OpenGL ES 2.0 & Desktop OpenGL** | Full 4-core SGX543MP4+ 3D pipeline (`VDM`/`MTE`/`TE`/`ISP`/`TSP`/`PDS`/`USSE`/`PBE`/`ZLS`), 56 MB CDRAM + 256 MB BIF MMU DRAM heaps, GPU DVFS, zero-copy X11 `DRI2`/`DRI3`, and userspace `EGL` + `GLES2` + `GLESv1_CM` + `libGL` for Moonlight, emulators, and 3D games. |
| **[v2.0.0]** | Released | **End-to-End Linux Experience, Material Design 3, Native Audio & Power Management** | Direct Alpine boot (desktop or CLI), step-by-step MD3 first-launch GUI installer, unified Material Design 3 design across VPK/apps, standard Linux Wi-Fi/Bluetooth/audio tools, on-board audio (`WM1803E` + PSTV HDMI), battery fuel gauge, OLED/LCD sleep, PSTV 720p HDMI + USB Host + Ethernet, and 3D GPU stencil/OpenGL polish. |
| **[v2.1.0]** | Released | **Kernel Performance, 500 MHz CPU / 222 MHz BUS, 6-Axis IMU & USB Gadget** | Low-latency kernel tuning (`PREEMPT`, `HIGH_RES_TIMERS`, `NO_HZ_IDLE`, MGLRU, `schedutil`, debug cleanup), `222 MHz` System BUS + opt-in `500 MHz` CPU overclock, upstreamed `AndroidOnVita` kernel features (`pstore`, `PSI`, cgroups, IPv6, OverlayFS/FUSE/SquashFS), `SceMotion` IMU (`IIO`/SDL2), and PS Vita 1000/2000 USB gadget mode (`ConfigFS`). |
| **[v2.2.0]** | Planned | **Toshiba Venezia Multimedia DSP, H.264 Decode & Community Fixes** | Clean-room Linux `v4l2_m2m` stateful H.264 hardware decoder (`/dev/video0`) on the Toshiba Venezia MeP-c5 DSP cluster for zero-CPU 720p60/1080p60 Moonlight streaming, `mpv`, and `ffmpeg`, plus Wi-Fi persistence, storage/PSVSD clarity, `ur0:` `ext4` container reliability, and Vita 2000 LCD display fixes. |
| **[v2.3.0]** | Planned | **Official Sony Memory Card (`MSIF`), Dual Cameras & Hardware DMA** | Native mounting of official Sony PS Vita Memory Cards without SD2Vita (`vita-msif`), V4L2 front/rear 60 FPS cameras (`SceCamera`), general-purpose SoC DMA, and OLED color-space control. |
| **[v2.4.0]** | Planned | **Pocket Sysadmin, Developer Workstation & Turnkey Gaming Hub** | Network diagnostic suite (`vita-nettools`), one-command dev workstation (`vita-dev`), console font/keyboard scaler (`vita-font`), pre-configured GLES2/framebuffer emulators, fantasy consoles, and community `apk` repo. |

---

## Current Hardware Support Matrix

| Hardware Subsystem | Linux Driver / Component | Status |
| :--- | :--- | :--- |
| **CPU & DVFS** | 4x ARM Cortex-A9 SMP + `drivers/cpufreq/vita-cpufreq.c` (`111..444 MHz`, opt-in `500 MHz` boost, `222 MHz` BUS, `schedutil`) | **Working (`v2.1.0`)** |
| **Core SoC Buses** | `spi-vita` (`0xE0A00000`), `i2c-vita` (`0xE0500000` / `0xE0510000`), `gpio-vita`, `reset-vita`, `vita-syscon` | Working |
| **Display & Video Overlay** | `vita-drm` IFTU Plane A + Plane B (BT.709 YUV420/NV12 CSC + bilinear scale), OLED/LCD DSI, PSTV ADV7533 HDMI | Working |
| **2D GPU** | PowerVR SGX543MP4+ PTLA 2D blitter + 2-level BIF MMU + `xf86-video-vita` X11 EXA & XVideo | Working |
| **3D GPU (Phases 1-3)** | PowerVR SGX543MP4+ `VDM`/`MTE`/`TE`/`ISP`/`TCU`/`USSE`/`PBE`/`ZLS`, 56 MB CDRAM GEM heap, 222 MHz DVFS (`277.0 FPS` 3D mesh) | **Working (`v1.8.0-BETA14`)** |
| **3D GPU (Phase 4)** | Drop-in `libgbm` + `libEGL` + `libGLESv2` + `libGL` (`X11` & `KMS/GBM`, `29.6 FPS` YUV420P, `130.4 FPS` `es2gears`) | **Working (`v1.8.0-BETA14`)** |
| **3D GPU (Phase 5 M1-M5)** | Zero-copy X11 `DRM_PRIME` (`97.95 FPS` `es2gears`), lock-free IFTU Plane B `ARGB8888` X11 hardware cursor, `ZLS` depth load/store, `256 MB` BIF MMU DRAM heap (`312 MB` total GPU memory), `12 KB` multi-shader USSE pool, `GLSL ES 1.00 -> USSE2` fragment compiler (`reflect`/`smoothstep`/`pow`/`cross`/`saturate`), zero-copy DMA-BUF `EGLImage`, `libGLESv1_CM.so.1`, homogeneous frustum clipping, on-chip TBDR 2-unit 1x/2x overbright multitexturing, `glCopyTexImage2D`, NPOT `GL_REPEAT` auto-POT, and `libGL.so.1` (`GL_ARB_multitexture`, `GL_RGB_SCALE=2.0`, VBO, `GL_TEXTURE` matrix, `GL_FOG`, `glPushAttrib`, `GL_EXT_framebuffer_object`) | **Working (`v1.8.0`)** |
| **3D GPU (Stage Polish)** | Hardware 8-bit stencil buffer (`ISPA`/`ISPB` compare/ops/masks), `glGetTexImage`, display lists, mipmaps, alpha-test discard, and expanded FBO/RBO support | **Working (`v2.0.0`)** |
| **Controls, Touch & RTC** | `vita-buttons` (buttons + dual sticks) + `vita-syscon-ts` (front touchscreen + rear touchpad) + `rtc-vita` | Working |
| **Storage (eMMC / SD2Vita)** | `sdhci-vita` on `SDIF0` (internal eMMC) and `SDIF1` (SD2Vita microSD) | Working |
| **Wireless (Wi-Fi & BT)** | Marvell 88W8787 Wi-Fi (`mwifiex_sdio`) + Bluetooth (`btmrvl_sdio` + BlueZ) on `SDIF2` | Working |
| **On-Board & HDMI Audio** | Wolfson `WM1803E` (`I2C0`, speakers/headphones/mic) + PSTV `ADV7533` HDMI (`I2C1` + Kermit `SPDIF`) + `DMAC4` + PipeWire | **Working (`v2.0.0`)** |
| **PSTV USB Host & Ethernet** | `phy-vita-usb` + `EHCI`/`OHCI` rear USB-A Host (HID keyboards, mice, touchscreens, gamepads, storage) + built-in `RTL8152` Ethernet (`eth0`) | **Working (`v2.0.0`)** |
| **Battery, Charger & Sleep** | Syscon/Abby fuel gauge (`power_supply`), thermal `hwmon`, `softdog` watchdog, and SPI2 OLED/LCD hardware sleep + driver PM callbacks | **Working (`v2.0.0`)** |
| **6-Axis IMU & Vita USB Gadget** | `SceMotion` gyro/accel/compass (`IIO`/`evdev`) and PS Vita 1000/2000 High-Speed USB 2.0 Gadget (`vita-udc` + `ConfigFS`) | **Working (`v2.1.0`)** |
| **Venezia H.264 Codec DSP** | Toshiba Venezia MeP-c5 `v4l2_m2m` H.264 stateful hardware video decoder (`/dev/video0`) | Planned (`v2.2.0`) |
| **MSIF Card & Cameras** | Official Sony Memory Card (`MSIF` `0xE0900000`), front/rear V4L2 CMOS cameras, SoC `DMAC` | Planned (`v2.3.0`) |

---

## Detailed Milestone Specifications

### [v1.4.0] - Core Bootloader Architecture, Storage Independence & SMP Performance (Released)

**Focus Areas:** Full Quad-Core SMP enablement, Sony memory card independence, storage protection, and virtual network tunneling.

* **Full Quad-Core SMP Enablement:**
  * All 4 ARM Cortex-A9 cores online in full Symmetric Multi-Processing (SMP) mode.
  * Corrected scratchpad stack pointer initialization (`0x1F007E00`) and secondary core mailbox handling.
  * Eliminated secondary core initialization stalls, delivering 1152 BogoMIPS total compute power.
* **Sony Memory Card Independence (DRAM Pre-Staging):**
  * Boot Linux directly from SD2Vita (`ux0:`) or internal eMMC (`ur0:`) without requiring a proprietary Sony memory card.
  * In-memory kernel (`zImage`) and Device Tree (`*.dtb`) pre-staging within `baremetal-loader.skprx` during the VitaOS stage.
  * Bypassed MSIF memory card hardware authentication loops, speeding up baremetal boot times by 2 to 3 seconds.
* **Storage Protection & Persistence:**
  * Default read-only mounting for `/mnt/ux0` and `/mnt/ur0` to prevent filesystem corruption and VitaOS database rebuilds.
  * Elevated write-protection in `vita-wifi` to save wireless credentials cleanly.
  * Disk space pre-allocation verification with 32 MB safety margins in `alpine-chroot` and `alpine-desktop`.
* **Direct-to-Desktop Boot Preference:**
  * Autostart IceWM on boot (`vita-autostart`) with a 3-second failsafe console countdown.
* **Console Touch Keyboard Reshow Button:**
  * Prominent, high-contrast `[KEYBOARD]` button on the bottom-right corner when `fbkeyboard` is hidden.
  * Virtual console geometry isolated to 32 rows (`120x32`), protecting the bottom 32 pixels from terminal text scrolling.
* **Virtual Network Tunnels (`CONFIG_TUN` & WireGuard):**
  * Built-in `CONFIG_TUN=y` and `CONFIG_WIREGUARD=y` kernel support for Tailscale, ZeroTier, and WireGuard mesh networking.
  * Netfilter NAT masquerading, packet filtering, and automatic `/dev/net/tun` device provisioning.

---

### [v1.5.0] - Handheld Ergonomics, Screen Protection & First-Boot Setup (Released)

**Focus Areas:** Battery life preservation, OLED burn-in protection, guided onboarding, and gamepad ergonomics.

* **Hardware Power & CPU Frequency Control (`vita-cpu` / `vita-power`):**
  * Dynamic CPU frequency scaling across hardware operating points (`111, 166, 222, 333, 444 MHz`) via `vita-cpufreq`.
  * Baremetal loader primes SoC PLLs and voltage regulators to 444 MHz peak performance prior to standby.
  * Turnkey CLI utility (`vita-cpu [status | max | powersave | ondemand | set <mhz> | gui]`) and IceWM desktop taskbar applet.
* **Display Sleep, Auto-Dimming & Power Management (`vita-powerd`):**
  * Background event monitor tracking `/dev/input/event*` for touch, stick, and button activity with automated dimming and panel blanking.
  * Short Power button press toggles display sleep/wake; long press (3 seconds) initiates a clean shutdown (`poweroff`).
* **Interactive First-Boot Setup Wizard (`vita-setup`):**
  * Guided Wi-Fi configuration, storage auto-mount preferences, permanent `alpine.img` provisioning, desktop setup, and ZRAM/swap optimization.
* **Gamepad Input Mapping & Keyboard Polish:**
  * Key repeat on long-press and double-tap Shift Caps Lock in `fbkeyboard`.
  * `BTN_SELECT` mapped to `KEY_ESC`, `BTN_MODE` (PS Button) toggles `fbkeyboard`, and `vita-led` controls PS button LED activity triggers.

---

### [v1.6.0] - Wireless Freedom, Web Management & Performance Controls (Released)

**Focus Areas:** Cable-free file management, Bluetooth peripherals, handheld TUI configuration, and desktop network management.

* **Web-Based Management Portal & Wireless File Transfer (`vita-webui`):**
  * Zero-dependency static C HTTP server at `http://vita.local:8080` with drag-and-drop file uploads (16 KB streaming chunks with automatic `ro`/`rw` storage elevation), live system telemetry, and an in-browser web terminal.
* **Bluetooth Subsystem & Peripheral Pairing (`bluez` / `vita-bluetooth`):**
  * Marvell 88W8787 `btmrvl_sdio` Bluetooth bring-up running concurrently alongside Wi-Fi on `SDIF2`, paired with `vita-bluetooth` CLI/GUI for gamepads, keyboards, mice, and Bluetooth audio routing.
* **Handheld Control Center TUI (`vita-config`):**
  * Unified interactive console utility covering Wireless, Bluetooth, model-aware Display & Backlight (`vita-brightness` on Vita 2000 LCD, blanking on Vita 1000 OLED), CPU profiles, Storage protection, ZRAM, and Power.
* **Native C + X11 Desktop GUIs & In-App Updater:**
  * Instant-open static X11 apps (`vita-wifi-gui`, `vita-cpu-gui`, `vita-reboot-gui`, `vita-welcome-gui`), `vita-wifi-widget` tray applet, `vita-wifi-daemon` auto-reconnect, and TLSv1.2/1.3 GitHub VPK update checker inside `LinuxOnVita.vpk`.

---

### [v1.7.0] - Hardware KMS Display, SGX543 2D GPU & Video Overlay Acceleration (Released)

**Focus Areas:** Kernel DRM/KMS display modesetting, PowerVR SGX543MP4+ 2D hardware blitter, hardware-scaled YUV video overlay, and X11 desktop acceleration.

* **Unified Atomic DRM/KMS Display Driver (`vita-drm`):**
  * Hardware modesetting, VBlank interrupts, and tear-free page flipping across PS Vita 1000 (`960x544` Samsung OLED), PS Vita 2000 (`960x544` LCD), and PlayStation TV (`1280x720p60` ADV7533 HDMI).
  * Glitch-free VBlank handoff from `simple-framebuffer` (`0x20000000`) to a dedicated 64 MB CDRAM scanout, pixmap, and video pool (`0x20400000..0x243FFFFF`).
* **PowerVR SGX543MP4+ 2D Engine (`PTLA`) & 2-Level BIF MMU:**
  * Clean-room cold bring-up of the SGX543MP4+ GPU (`CORE_ID=0x01174403`, `REV=0x00020106`) via Syscon `0x088E` `VDD_GPU` voltage control, TrustZone SMC power/clock/Grab bridge sequence, Hydra Master + 4 slave core reset, and 1:1 CDRAM + coherent DRAM BIF MMU page tables.
  * Hardware-accelerated 2D solid fills, VRAM-to-VRAM blits (with CDRAM overlap bounce buffer), format conversion, and DMA uploads via `DRM_IOCTL_VITA_PTLA_*`.
* **Hardware YUV420 / NV12 Video Overlay (`IFTU Plane B`) & Custom Xorg Driver (`xf86-video-vita`):**
  * Hardware BT.709 YCbCr-to-RGB color-space conversion and arbitrary bilinear scaling on IFTU Overlay Plane B.
  * Custom Xorg `vita_drv.so` driver providing EXA 2D acceleration, DRI/KMS page-flipping, and XVideo (`Xv`) hardware-scaled video playback (`vita-gpu`, `vita-gpu-gui`, and bundled H.264 demo clip).

---

### [v1.8.0] - PowerVR SGX543MP4+ Full 3D GPU, OpenGL ES 2.0 & Desktop OpenGL (Released)

**Priority:** CRITICAL (Released)
**Focus Areas:** Complete 4-core hardware 3D graphics pipeline, CDRAM 3D memory management, GPU frequency scaling, and userspace `EGL` + `OpenGL ES 2.0` + `gl4es`.

* **Why This Unlocks Moonlight, Emulators & 3D Games:**
  * Inside X11 (`alpine-desktop`), SDL2 requires `libEGL.so` + `libGLESv2.so` (`opengles2`) for hardware-accelerated rendering and otherwise falls back to slow `SDL_RENDERER_SOFTWARE` CPU compositing. Outside X11 on KMS, Moonlight's `DRMRenderer` uses 8-bpp YUV420 dumb buffers on IFTU Plane B (32-byte pitch alignment enabled in `v1.8.0-BETA4`).

* **4-Phase 3D Bring-Up Plan:**
  1. **Phase 1 - Hardware 3D Fragment & Tile Pipeline (Completed & Verified on Hardware in `v1.8.0-BETA4`):**
     * Hardware `TE_RGNHDR_INIT` region header generation across all 4 slave cores, `SceGpuEs4Init` USSE/DMS/PDS/TSP post-reset configuration, full `SLC`/`TSP`/`DCU`/`TCU`/`USE`/`PDS` cache invalidation, and `ISP -> TSP -> PDS -> USSE -> PBE` fragment execution with `PIXELBE_END_RENDER` interrupts.
     * Verified live on PS Vita hardware at **98.5 FPS** (`51.4 MPix/s`, `10.15 ms/frame`) for a `960x544` 32-bit VEC34 3D shader in `vita-drm-test --3d`.
  2. **Phase 2 - Hardware Vertex Shader, Tiler, Depth/Stencil & Texturing (Completed & Verified on Hardware in `v1.8.0-BETA6`):**
     * Brought up Vertex Data Master (`VDM`), Macrotile/Tile Engines (`MTE`/`TE`), 2 MB Dynamic Parameter Manager (`DPM`) parameter buffer, 32-bit float `LEQUAL` HSR + external `ZLS` depth store, and perspective-correct `TCU` `ARGB8888` texture sampling.
     * Verified live on PS Vita hardware at **165.2 FPS** (`6.05 ms/frame` @ `111 MHz`) for a `960x544` textured, depth-buffered 3D mesh in `vita-gpu 3d`.
  3. **Phase 3 - `vita-drm` 3D CDRAM GEM Allocator, Multi-Client UAPI & GPU DVFS (Completed & Verified on Hardware in `v1.8.0-BETA8`):**
     * Dynamic 56 MB CDRAM 3D GEM heap (`0x24800000..0x27FFFFFF`) with write-combined `mmap`, PTLA 2D DMA support, and automatic per-FD leak-free reclaim.
     * Zero-copy multi-draw `DRM_IOCTL_VITA_SUBMIT_3D` (`GL_RGBA` `ABGR8888`, `RGB565`, `SOP2` hardware alpha blending, sub-viewports, USSE security verifier, `sync_file` fences) and runtime `41..222 MHz` SGX543 DVFS (**193.3 FPS** VEC34 shader and **249.8 FPS** batched 3D scene @ `222 MHz`).
  4. **Phase 4 - Userspace `libgbm` + `libEGL` + `libGLESv2` + `libGL` Foundation (Completed & Verified on Hardware in `v1.8.0-BETA14`..`BETA18`):**
     * Clean-room drop-in `libgbm.so.1`, `libEGL.so.1` (EGL 1.5 across KMS/GBM, X11 windows with `MIT-SHM` + `DRM_IOCTL_VITA_PTLA_READBACK`, and Pbuffers with crash-safe auto `222 MHz` 3D clock boost), `libGLESv2.so.2` (8 MB CDRAM streaming ring, 1,536-draw scene batching, FBO render-to-texture with normalized `DOUTT3_FCNORM` float unpack, multi-mode 1-cycle `SOP2` hardware blending, OpenGL 1.2+ packed-pixel texture formats, ARMv7 NEON + SGX543 multi-plane `YUV420P`/`NV12` video fusion, Gouraud normal lighting), and `libGL.so.1` (OpenGL 1.x + GLX 1.4 over EGL, built with `-Wl,-Bsymbolic`).
     * Verified live on PS Vita hardware in `vita-gpu gl` at **130.4 FPS** (`7.67 ms/frame`) offscreen `960x544` 3D `es2gears` (`800 tris/frame`), **39.19 FPS** live VSync KMS `es2gears`, **13.35 FPS** windowed X11 `es2gears`, **29.6 FPS** `960x544` Moonlight `YUV420P` dynamic upload + render, and live Alpine `quakespasm` (`v0.97.0`) 3D weapon + HUD rendering.
  5. **Phase 5 - Universal Out-of-the-Box Alpine 3D Support (`apk add` Zero-Patch Standard - Completed for `v1.8.0` Release):**
     * **Zero-Copy X11 `DRI2`/`DRI3` Swap, 60 Hz Input Pacing & Lock-Free Hardware Cursor:** Present X11 3D backbuffers via direct CDRAM-to-CDRAM `PTLA_BLIT` (**verified at `97.95 FPS` windowed `es2gears`** with Xorg `Composite` disabled), async `present_fd` swap, true `60 Hz` `CLOCK_MONOTONIC`-paced `EV_REL` mouse emission in `vita-input-mapper`, and lock-free async IFTU Plane B `ARGB8888` hardware cursor (`vita_drm.c` + `xf86Cursor` in `vita_drv.c`).
     * **Full GLSL ES 1.00 -> SGX543 USSE2 Compiler + Desktop OpenGL 1.5 (`libGL.so.1`):** Core `GLSL ES 1.00 -> SGX543 USSE2` fragment compiler and `12 KB` multi-shader USSE pool **verified bit-exact on hardware**, expanded with `reflect`, `smoothstep`, `pow`, `cross`, `saturate`, and constant-folded `abs`/`min`/`max`/`floor`/`fract`/`length`/`distance`; `libGL.so.1` implements `GL_ARB_multitexture`, `GL_ARB_texture_env_combine` (`GL_RGB_SCALE=2.0`), `GL_ARB_vertex_buffer_object`, `GL_TEXTURE` matrix transform, `GL_FOG`, `glPushAttrib`/`glPopAttrib`, `glGetFloatv`, and `glCopyTexImage2D`/`glCopyTexSubImage2D` natively on hardware.
     * **Hardware Pipeline Completeness (`ZLS` Load/Store, Frustum Clipping, 2-Unit 1x/2x TBDR Multitexture, NPOT `GL_REPEAT` & Punchthrough Plumbing):** 32-bit `ZLS` depth store/load round-trip, inverted MTE face culling fix, hardware `SOP2 MODULATE`/`MODULATE_2X`, `LINEAR_STRIDED GL_REPEAT`, NPOT `GL_REPEAT` auto-POT resampling, 3-plane homogeneous frustum clipping (`w <= 0`), transparent single-submit on-chip TBDR 2-draw `SOP2 MODULATE` / `MODULATE_2X` (`VITA_3D_EXT_TEX1_MOD2X` at `+0x0900U`), `TAGWRITEDIS`, and `PASSTYPE_PUNCHTHROUGH` + S8 ZLS plumbing implemented; remaining: SGX543 rev-216 `ISPA`/`ISPB` 8-bit stencil bit discovery and USSE `ATST` alpha discard.
     * **Virtualized SGX BIF MMU DRAM Texture Paging (`256 MB` Heap - Verified on Hardware):** 256 MB BIF MMU DRAM heap (`0x60000000..0x6FFFFFFF`, `312 MB` total GPU memory alongside the 56 MB CDRAM heap) with automatic texture overflow and FBO CDRAM migration verified in `vita-drm-test --3d` and `VITA_GL_FORCE_DRAM_TEX=1 vita-gpu gl`.
     * **Zero-Config Alpine Session, `EGLImage`, `GLESv1_CM` & Auto-Yield (Verified on Hardware):** `libGLESv1_CM.so.1`, `EGL_EXT_image_dma_buf_import` + `glEGLImageTargetTexture2DOES` verified zero-copy at `dmabuf=(0,220,240)`, `/etc/profile.d/vita-gpu.sh` (`SDL_JOYSTICK_DISABLE_UDEV=1`, `SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1`), and `vita-input-mapper` evdev auto-yield.

---

### [v2.0.0] - End-to-End Linux Experience, Material Design 3, Native Audio & Power Management (Released)

**Priority:** CRITICAL (Next Major Release - Merges previous `v1.9.0` Audio & `v2.0.0` Power milestones)
**Focus Areas:** Transition LinuxOnVita from a developer-oriented initramfs setup into a cohesive, end-to-end Linux distribution experience with unified Material Design 3 styling, direct Alpine boot, standard Linux system utilities, native on-board audio, battery telemetry, deep sleep, PSTV polish, and remaining 3D GPU polish.

#### v2.0.0 Beta Release Plan (Path to Stable)

To ship `v2.0.0` safely with real hardware feedback at each stage, development is split into six public beta phases before cutting stable `v2.0.0`:

| Phase | Status | Theme | Key Deliverables & Hardware Verification |
| :--- | :--- | :--- | :--- |
| **`v2.0.0-BETA-1`** | **Built** | **Alpine-First Foundation & Guided Installers** | 4-step MD3 VPK wizard, first-launch graphical Linux installer, direct Alpine boot (Desktop/CLI), MD3 boot splash, lightweight XFCE4 + MD3 theme, non-root user login, zRAM/swap setup, single-pass install + `zstd` initramfs, native Alpine SSH, accurate dynamic timer clock, and DNS/input/Quake/Bluetooth/reboot fixes. |
| **`v2.0.0-BETA-2`** | **Built** | **Alpine 3.25 & Standard Linux Desktop Tools** | Upgrade Alpine base from `3.24` to `3.25` (verified across XFCE4, `glycin`/`bwrap`, `sdl3`, and `vita-quake`). Replace custom network and Bluetooth desktop wrappers with standard upstream tools (`NetworkManager`/`nm-applet`/`nmtui`, `blueman`/`bluetoothctl`). Address early `BETA-1` tester reports. |
| **`v2.0.0-BETA-3`** | **Built** | **Native On-Board Audio (Vita Speakers, Headphones & Mic)** | Clean-room `tools/probes/vita-audio-probe` on VitaOS (`WM1803E` on `I2C0`, Pervasive clocks/resets, Kermit `I2S7` TX / `I2S1` RX + `DMAC4`), full-duplex ALSA driver (`sound/arm/vita-audio.c`), 3.5mm auto jack-sense routing, PipeWire + WirePlumber + `pavucontrol` + XFCE4 panel volume applet + OSD, and physical `VOL+`/`VOL-` audio volume (`PS + VOL` Slim brightness). |
| **`v2.0.0-BETA-4`** | **Built** | **Battery Fuel Gauge, Thermals & Hardware Sleep** | Syscon/Abby battery fuel gauge (`vita-battery` + `vita-usb` Mains/USB + PSTV `vita-ac`), `vita_thermal` `hwmon`, `xfce4-battery-plugin`, `lm-sensors`, `softdog` watchdog, critical battery/thermal shutdown (`vita-powerd`), SPI2 DCS OLED/LCD hardware sleep, CPU/GPU/audio low-power standby, and kernel driver PM callbacks. |
| **`v2.0.0-BETA-5`** | **Built** | **3D GPU Polish, Initramfs Slimming & Optional Extras** | Complete remaining `v1.8.0` 3D GPU items (SGX543 8-bit hardware stencil + USSE `ATST` alpha discard, `glGetTexImage`/display lists/auto-mipmaps, FBO/RBO completeness + `glBlitFramebuffer`, and post-3D/post-sleep/boot EXA/PTLA titlebar striping fix). Slim `zImage` by removing unused bundled apps/media (`fbdoom`, `vita-gpu-demo.mp4`, legacy `vita-setup`, duplicate static tools), moving optional utilities (`webui`, `gputools`, `vpn`, `quake`) into `vita-extras`, rebuilding Welcome Guide & CPU Power Profiles in MD3, wiring native Whisker Menu power buttons, and fixing physical audio volume, Bluetooth panel/manager, Wi-Fi logout/restart, and battery indicator bugs. |
| **`v2.0.0-BETA-6`** | **Built** | **PlayStation TV (PSTV) Hardware Bring-Up, HDMI Audio & Polish** | Validate end-to-end boot and `pstv.dtb` HDMI output (`ADV7533`), splash/installer/desktop scaling, controller-only and Bluetooth keyboard/mouse UX, wired Ethernet evaluation, PSTV `ADV7533` HDMI I2S digital audio on top of the `BETA-3` audio stack, and AC-powered / no-backlight / no-battery model handling. |
| **`v2.0.0` Stable** | **Released** | **Cross-Hardware QA, Repo Cleanup & Docs Rewrite** | Full regression pass on Vita 1000 (OLED), Vita 2000 (Slim LCD), and PSTV (HDMI) for fresh installs and upgrades. Remove obsolete `v1.x` scripts/wrappers/stale notes, rewrite `README.md`, `USER_GUIDE.md`, and developer docs for `v2.0.0`, merge `2.0.0` into `main`, and cut stable `v2.0.0`. |

#### Detailed v2.0.0 Feature Breakdown

* **Direct Alpine Linux Boot (Desktop or CLI) & Hidden Read-Only Initramfs:**
  * Require Alpine Linux (Desktop or CLI) as the standard runtime environment and boot directly into it instead of exposing the read-only Buildroot environment to end users.
  * Keep the Buildroot initramfs strictly as an internal boot, storage-mount, and recovery stage so users always land directly in a persistent, writable Alpine Linux session.
* **Step-by-Step Guided Installers (VitaOS VPK & First-Launch Linux GUI):**
  * Add a 4-step Material Design 3 guided installation wizard in `LinuxOnVita.vpk` (Hardware Check -> Storage Selection -> Live Asset Installation -> Launch Linux).
  * Introduce a guided, step-by-step graphical installer on first launch in Linux to walk users through storage setup, choosing Alpine Desktop or CLI mode, Wi-Fi onboarding, user/SSH configuration, and hardware defaults.
* **Unified Material Design 3 (MD3) Design Language:**
  * Build and adopt a consistent Material Design 3 design language across the LinuxOnVita website, the `LinuxOnVita.vpk` VitaOS launcher/installer, and all custom LinuxOnVita GUI utilities.
* **Standard Linux Applications First (Custom Fallbacks Only When Necessary):**
  * Replace custom one-off system wrappers with standard upstream Linux applications wherever possible across both GUI and CLI: NetworkManager (`nm-applet` / `nmtui`) for Wi-Fi, BlueZ / `blueman` / `bluetoothctl` for Bluetooth, PipeWire / `pavucontrol` for audio, and standard desktop accessories.
  * Reserve custom LinuxOnVita tools strictly for Vita-specific hardware controls where no standard upstream application exists (such as CPU/GPU frequency profiles, Slim LCD backlight control, gamepad-to-keyboard/mouse mapping, and Syscon hardware actions).
* **Native On-Board Audio (`snd-soc-vita`: Speakers, Headphones, Mic & PSTV HDMI - Merged from `v1.9.0`):**
  * Build `tools/probes/vita-audio-probe` on VitaOS to capture `I2C1` Wolfson `WM1803E` / `WM1804E` codec initialization, Pervasive audio clocks/resets, GPIO speaker/headphone amplifier enables, and Kermit `I2S` (`0xE0600000+`) + DMA ringbuffer registers during `sceAudioOutOutput`.
  * Implement `sound/soc/vita/vita-i2s.c` and `sound/soc/codecs/wm1803.c` for `44.1 kHz` / `48 kHz` stereo playback and built-in microphone capture.
  * Configure I2S audio packetizer registers on the `ADV7533` HDMI transmitter (`I2C1`) for native PlayStation TV HDMI digital audio.
  * Route Syscon/GPIO 3.5mm jack-sense interrupts and physical `VOL+` / `VOL-` buttons into PipeWire/ALSA profile switching and master volume control (preserving an optional brightness shortcut chord in `vita-input-mapper`).
* **Syscon Battery Fuel Gauge, USB Charging, Thermal Telemetry & True Suspend-to-RAM (`PM_SUSPEND_MEM`):**
  * Probe and implement Ernie/Abby Syscon SPI packet commands (`sceSysconGetBatteryRemainCapacity`, `sceSysconGetCurrentFullCap`, `sceSysconGetBatteryVolt`, `sceSysconGetBatteryCurrent`, `sceSysconGetBatteryTemp`, and USB charger state) over `vita-syscon`.
  * Expose standard `/sys/class/power_supply/vita-battery` and `/sys/class/power_supply/vita-usb` nodes so desktop status bars and standard Linux power tools report real hardware battery percentage, voltage, current draw, temperature, and charging state.
  * Implement clean suspend/resume callbacks across `vita-drm` (SGX543 + DSI/HDMI), `sdhci-vita` (`mwifiex`/`btmrvl`), audio, and Cortex-A9 SMP cores for multi-day deep sleep (`PM_SUSPEND_MEM`) on short Power-button press with instant wake.
  * Expose SoC and battery thermal `hwmon` sensors and a hardware watchdog (`vita-wdt`) for thermal throttling and clean emergency shutdown on critical battery (< 3%).
* **Known Limitations & Remaining `v1.8.0` 3D GPU Polish Items:**
  * **Hardware 8-bit Stencil & USSE `ATST` Alpha Discard:** Complete SGX543 rev-216 `ISPA`/`ISPB` stencil control bit discovery and USSE `ATST` alpha-test discard alongside the existing `TAGWRITEDIS` + `PASSTYPE_PUNCHTHROUGH` + S8 ZLS plumbing.
  * **Remaining Desktop OpenGL 1.x Compatibility:** Implement `glGetTexImage` texture readback, display lists (`glNewList`/`glCallList`), automatic mipmap generation, and remaining uncommon pixel format conversions if needed by target OpenGL applications.
  * **FBO Completeness & Multi-Attachment Edge Cases:** Expand `libGL.so.1` FBO/RBO completeness and multi-attachment edge handling beyond standard single-color/depth-renderbuffer FBOs.
  * **Post-3D EXA/PTLA Titlebar Pixmap Corruption:** Fix window titlebars turning into striped bars after exiting 3D applications like `quakespasm` (currently worked around by running `xfwm4 --replace`).
* **PlayStation TV (PSTV) Hardware Testing & Polish Phase:**
  * Validate end-to-end boot, `pstv.dtb` HDMI output (`ADV7533`), resolution/aspect scaling, `vita-splash` and first-launch `vita-installer` layout, hardware cursor, and 2D/3D SGX543 presentation on physical PSTV hardware.
  * Polish controller-only and desktop peripheral UX for a screenless, touchless console: Bluetooth DualShock 3/4/DualSense and keyboard/mouse navigation across the guided installer and XFCE4 desktop, plus evaluating wired Ethernet (`eth0`) and pulling basic PSTV rear USB-A input forward if needed for first-boot setup.
  * Verify native HDMI digital audio (`ADV7533` I2S) directly on physical PSTV hardware during the `v2.0.0` audio phase.
  * Ensure all power, brightness, and telemetry tools cleanly detect PSTV (hiding LCD backlight controls and displaying AC-powered / no-battery state accurately).
* **Initramfs (`zImage`) Slimming & Optional Alpine Extras (End of v2.0.0):**
  * Remove unused bundled apps and media completely from `zImage` and `tools/` (`fbdoom`, `vita-gpu-demo.mp4`, legacy `v1.x` TUI scripts such as `vita-setup`, and duplicate `vita-gl-test` copies) to reduce `LinuxOnVita.vpk` size and free initramfs RAM at runtime.
  * Move optional utilities out of `zImage` into optional Alpine Linux extra bundles selectable during install (starting with the Web Management Portal `vita-webui-server` / `S60vita-webui`, `vita-drm-test` / `vita-gl-test`, and `vita-tun`), and review relocating/dynamically linking the static X11 `vita-*-gui` tools inside Alpine.
  * Audit Buildroot initramfs packages so `zImage` keeps only what is needed to boot, show the splash, run the installer, handle Vita input/power/storage/Wi-Fi/SSH rescue, and provide the SGX543 GPU drivers.
* **Repository Cleanup & Full Documentation Rewrite (End of v2.0.0):**
  * Remove obsolete `v1.x` Buildroot user-facing scripts, legacy custom wrappers replaced by standard Linux tools, stale scratch/handoff notes, and outdated screenshots across the repository.
  * Rewrite `README.md`, `USER_GUIDE.md`, and contributor/developer docs from scratch to reflect the `v2.0.0` Alpine-first architecture, guided VPK + Linux installers, Material Design 3 design system, and complete hardware feature set.

---

### [v2.1.0] - Kernel Performance, 500 MHz CPU / 222 MHz BUS, 6-Axis IMU & USB 2.0 Host / Gadget (Released)

**Priority:** MEDIUM-HIGH
**Focus Areas:** Shared Linux 6.12 latency and memory tuning, `222 MHz` System BUS and opt-in `500 MHz` CPU overclock, upstreaming `AndroidOnVita` kernel capabilities, handheld gyro aiming and motion controls, PSTV rear USB-A port activation, and Vita USB gadget networking/storage.

#### Recommended `v2.1.0` Starting Sequence
1. **Hardware Clock & Silicon Probe (Read-Only First):** Dump Pervasive BaseClk (`0xE3103000..0xE3103060`) right after Linux boot on physical Vita 1000/2000 hardware to check the inherited System BUS clock (`111`, `166`, or `222 MHz`), read Cortex-A9 `MIDR` and PL310 `L2X0_CACHE_ID` / prefetch control registers for errata & L2 tuning, and probe `500 MHz` ARM register (`0xE3103000`/`0xE3103004`) + Syscon `VDD_ARM` state on VitaOS.
2. **Shared Kernel Defconfig Latency, Memory & Cleanup Pass:** Apply and benchmark the low-latency defconfig overhaul (`HIGH_RES_TIMERS`, `NO_HZ_IDLE`, `HZ_300`, `PREEMPT`, `LRU_GEN`, `CPU_IDLE_GOV_TEO`, `SCHEDUTIL`, `SQUASHFS_DECOMP_MULTI_PERCPU`, `KERNEL_LZ4`, `UNWINDER_ARM`, and disabling `MMC_DEBUG`/`DYNAMIC_DEBUG`/`SLUB_DEBUG`/`SCHED_DEBUG`) across both `LinuxOnVita` and `AndroidOnVita`.
3. **Enable `222 MHz` System BUS & Opt-In `500 MHz` CPU:** Wire verified `222 MHz` System BUS initialization and opt-in `500 MHz` CPU OPP into `vita-cpufreq` / `clk-vita` / `vita-cpu` and verify timer stability and thermals.
4. **Bring Up `SceMotion` IMU & USB 2.0 Gadget (`ConfigFS`):** Probe and implement `vita-motion` (`IIO`/`evdev`) and Vita USB 2.0 Gadget (`RNDIS/NCM`, mass storage, serial, and `FunctionFS` for Android ADB/MTP).

* **CPU 500 MHz Overclock & 222 MHz System BUS Scaling:**
  * Probe Pervasive BaseClk (`0xE3103000..0xE3103060`) and Syscon `VDD_ARM` rails on physical Vita 1000/2000 hardware to confirm exact `500 MHz` ARM PLL/multiplier encoding, voltage stability, and timer scaling (`clk-vita.c`), and inspect the inherited System BUS clock at Linux boot.
  * Bring up `222 MHz` System BUS scaling (if currently inheriting VitaOS idle `111/166 MHz`) to improve LPDDR2, DMA, and peripheral throughput across both `LinuxOnVita` and `AndroidOnVita`.
  * Expose `500 MHz` CPU (+12.5%) as an opt-in overclock/performance tier in `vita-cpufreq`, `clk-vita`, and `vita-cpu`, and enable `CONFIG_CPU_FREQ_GOV_SCHEDUTIL=y` for responsive dynamic frequency scaling.
* **Shared Linux 6.12 Kernel Performance, Latency & Stability Overhaul (Shared with `AndroidOnVita`):**
  * **Timers, Preemption & Idle:** Enable `CONFIG_HIGH_RES_TIMERS=y`, `CONFIG_NO_HZ_IDLE=y`, `CONFIG_HZ_300=y` (eliminating `10 ms` jiffy quantization on 60 FPS frame pacing, PipeWire audio, and 16 ms touch/gamepad polling), `CONFIG_PREEMPT=y`, and `CONFIG_CPU_IDLE_GOV_TEO=y` (replacing `LADDER`).
  * **Low-RAM Memory & Scheduler Tuning:** Enable Multi-Gen LRU (`CONFIG_LRU_GEN=y`, `CONFIG_LRU_GEN_ENABLED=y`) to reduce `kswapd0` thrashing with 384 MB LZ4 zRAM, evaluate `CONFIG_ZRAM_MULTI_COMP=y` (`LZ4` hot + `ZSTD` secondary recompression for cold swap pages), and enable `CONFIG_SCHED_AUTOGROUP=y`, `CONFIG_NET_SCH_FQ_CODEL=y`, and `CONFIG_TCP_CONG_BBR=y`.
  * **Upstream `AndroidOnVita` Kernel Capabilities into `vita_defconfig`:** Adopt `CONFIG_PSTORE_RAM=y` (crash log persistence across warm reboots), `CONFIG_PSI=y` (memory/CPU/IO stall telemetry), `CONFIG_CGROUPS=y` / `CONFIG_MEMCG=y`, `CONFIG_IPV6=y`, `CONFIG_OVERLAY_FS=y`, `CONFIG_FUSE_FS=y`, `CONFIG_SQUASHFS=y` with `CONFIG_SQUASHFS_DECOMP_MULTI_PERCPU=y` (parallel 4-core decompression), `CONFIG_SYNC_FILE=y`, and `CONFIG_DMABUF_HEAPS=y`.
  * **Production Cleanup & Hardware Audit:** Switch `CONFIG_KERNEL_GZIP=y` to `CONFIG_KERNEL_LZ4=y` (faster `zImage` boot decompression on 444 MHz ARMv7), disable `CONFIG_MMC_DEBUG=y`, `CONFIG_DYNAMIC_DEBUG=y`, `CONFIG_SLUB_DEBUG=y`, and `CONFIG_SCHED_DEBUG=y` (keeping `CONFIG_DEBUG_PREEMPT` off), switch `CONFIG_UNWINDER_FRAME_POINTER=y` to `CONFIG_UNWINDER_ARM=y` (freeing ARM register `r11`), evaluate `CONFIG_THUMB2_KERNEL=y` (smaller kernel `.text` for the 32 KB Cortex-A9 L1I cache), audit Cortex-A9 & PL310 L2 cache hardware revisions for required errata and L2 prefetch/Full-Line-of-Zero settings, audit `sdif0`/`sdif2` high-speed + `cap-sdio-irq` DTS flags, optimize idle Syscon SPI polling between `vita-syscon-ts` and `vita-buttons` (throttle/pause touch polling during `sleep_mode=1` or idle), and harden `btmrvl_sdio` + `mwifiex_sdio` coexistence (or make `btmrvl_sdio` modular).
* **6-Axis Gyroscope, Accelerometer & 3-Axis Compass (`SceMotion`):**
  * Probe and bring up the internal 3-axis gyroscope, 3-axis accelerometer, and AK8975/AK8963 magnetometer (`drivers/iio/imu/vita-motion.c`).
  * Expose both Linux `IIO` sensors and `evdev` `INPUT_PROP_ACCELEROMETER` / motion axes so **SDL2 (`SDL_SENSOR_GYRO` / `SDL_SENSOR_ACCEL`)**, **Moonlight** (gyro aiming), **RetroArch**, and **Steam Link** detect Vita motion controls automatically.
* **USB 2.0 Dual-Role Controller (Host + Gadget):**
  * Bring up the Kermit USB 2.0 EHCI / OTG controller and Syscon VBUS power switching:
    * **PlayStation TV:** Enables the rear **USB-A Host Port** for wired DualShock 3, DualShock 4, DualSense, and Xbox controllers (`CONFIG_HID_NINTENDO`, `CONFIG_JOYSTICK_XPAD`), USB keyboards/mice, USB audio DACs (`CONFIG_SND_USB_AUDIO`), and external flash drives.
    * **PS Vita 1000 / 2000:** Enables **ConfigFS USB Gadget** (`RNDIS/NCM` USB Ethernet networking over the Vita USB cable, USB mass-storage/MTP export, USB serial console, and `FunctionFS` / `CONFIG_USB_CONFIGFS_F_FS` for Android wired ADB/MTP).

---

### [v2.2.0] - Toshiba Venezia Multimedia DSP & Hardware H.264 Video Decoding (`v4l2_m2m`)

**Priority:** MEDIUM-HIGH
**Focus Areas:** Dedicated hardware H.264 bitstream decoding for zero-CPU 720p60/1080p60 Moonlight game streaming and HD media playback.

* **Clean-Room Toshiba Venezia DSP Architecture:**
  * PlayStation Vita H.264 bitstream decoding runs on **Toshiba Venezia**, a multi-core Toshiba MeP-c5 DSP cluster powered via **TrustZone `SMC 0x110`** (the same SMC interface used for SGX543) + `ScePervasive` reset, executing MeP code from mapped DRAM/CDRAM with SPRAM mailbox rings.
  * **Stage 1 - `tools/vita-venezia-probe` & On-Device Firmware Extractor:**
    * Trace `venezia.skprx` and `avcodec.skprx` during `sceAvcdecDecode` on VitaOS to document exact `SMC 0x110` domain IDs, Pervasive clock/reset bits, `0xE2000000+` MMIO translation registers, SPRAM command rings, and CDRAM H.264 NAL + NV12 reference-frame layouts.
    * Add an on-device firmware dumper step inside the `LinuxOnVita` VitaOS installer app to extract the user's own Venezia codec firmware from `os0:kd/` to `ux0:/linux/firmware/venezia/` so **zero proprietary firmware blobs are ever distributed**.
  * **Stage 2 - Linux `vita-venezia-vdec` Stateful `v4l2_m2m` Driver (`/dev/video0`):**
    * Implement the standard Linux `V4L2_PIX_FMT_H264` to `V4L2_PIX_FMT_NV12` Memory-to-Memory stateful video decoder API exporting zero-copy CDRAM `DRM_PRIME` DMA-BUFs directly into IFTU Plane B or SGX543 `EGLImage` textures.
    * Unlocks native `-hwaccel v4l2m2m` in **FFmpeg**, **Moonlight** (`960x544p60` on handheld and `720p60`/`1080p60` on PSTV with minimal CPU load), and **`mpv --hwdec=v4l2m2m`**.
  * **Stage 3 - Moonlight Game Streaming (`moonlight-qt`) Integration:**
    * Package a turnkey Moonlight launcher/profile once `vita-venezia-vdec` (`h264_v4l2m2m`) hardware H.264 decoding and native on-board ALSA audio are active, targeting Vita-native `960x544p60` streaming without CPU decode bottlenecks.
    * Include known Alpine Qt6/SDL3 runtime workarounds (`QT_QUICK_BACKEND=software` for QML UI rendering, `SDL_RENDER_DRIVER=opengles2` and `SDL_VIDEO_FORCE_EGL=1` to avoid Alpine `sdl3`/`sdl2-compat` `X11_SyncWindow` crashes) and tuned UDP socket receive buffers (`net.core.rmem_max` / `net.core.rmem_default`) to prevent Wi-Fi IDR keyframe packet loss.

* **Community Issue Fixes, Storage Reliability & Hardware Compatibility:**
  * **Wi-Fi Credential Persistence & NetworkManager Sync (`#29`):** Fix `vita-wifi` saving `wpa_supplicant.conf` to an unmounted `/mnt/ux0` directory instead of mounted `/mnt/ur0` (require a `/proc/mounts` match instead of `|| [ -d "$m" ]`), and update `vita-alpine-services` `import_wpa_to_nm()` to refresh existing `.nmconnection` PSKs when `wpa_supplicant.conf` changes.
  * **Storage Detection Clarity for Sony Memory Card & PSVSD (`#30`, `#34`):** Clarify the unmounted `/mnt/ux0` status label in `vita-installer` and the Vita launcher (`app/main.c`) so users know `/mnt/ux0` in Linux requires SD2Vita until Sony Memory Card (`MSIF`) and PSVSD drivers are available.
  * **PSVSD Support on PS Vita 1000 3G (`#34`):** Investigate and enable the internal 3G Mini-PCIe USB host bus and power rail on Vita 1000 3G models and extend `vita-storage` / `S05vita` to discover and mount USB mass storage (`/dev/sd*`) for PSVSD adapters (pending physical 3G PSVSD hardware verification).
  * **Internal Storage (`ur0:`) Container Integrity & `ext4` Journaling (`#33`):** Enable `e2fsprogs` (`mkfs.ext4` + `e2fsck -p`) in Buildroot so `alpine.img` uses journaled `ext4` with pre-mount repair instead of unjournaled BusyBox `ext2`, validate container mount/write health at the end of `vita-alpine-install` before writing `boot.conf`, stop `vita-login` from looping silently on container I/O errors in `alpine-chroot` / `alpine-desktop`, and investigate VitaOS `ur0:` TexFAT/exFAT dirty-mount I/O errors.
  * **PS Vita 2000 (Slim LCD) Top/Bottom Scanline Corruption (`#31`):** Audit baremetal `vita-libbaremetal` LCD/DSI initialization (`display.c`, `dsi.c`, `lcd.c` panel DDB detection and vertical porch / `0xC0` timing registers) on physical Vita 2000 LCD panel revisions (`PCH-2001` / `PCH-2016`).
  * **Large Container Images (>= 2 GB) & In-Place Expansion (`#37`):** Build native ARMv7 tools (`tools/Makefile`) with `-D_FILE_OFFSET_BITS=64` so `stat()`/`statvfs()` handle `>= 2 GB` images and large SD cards cleanly, detect FAT32 vs exFAT on `ux0:` with a clear single-file limit check on FAT32, and add an in-place container expansion workflow (`dd` append + `e2fsck -f` + `resize2fs`) using `e2fsprogs` so users can start with a small `alpine.img` and grow it later without reinstalling.
  * **Manual Controller / Mouse Toggle & Custom Keybinds (`#36`):** Add a manual toggle hotkey/command and user-configurable keybind file to `vita-input-mapper` alongside its existing automatic game-yield behavior so users can switch between raw controller input and desktop mouse/keyboard mode at any time.

---

### [v2.3.0] - Official Sony Memory Card (`MSIF`), Dual Cameras & Hardware DMA

**Priority:** MEDIUM
**Focus Areas:** Complete remaining proprietary PlayStation Vita buses and capture interfaces.

* **Official Sony PS Vita Memory Card (`MSIF` Controller at `0xE0900000`):**
  * Implement the MSIF host controller and Syscon card-authentication sequence (`drivers/memstick/host/vita-msif.c`) so Vita 1000 consoles using only an official Sony Memory Card (without SD2Vita) can mount `ux0:` natively in Linux.
* **Front & Rear Cameras (`SceCamera` V4L2 Capture):**
  * Initialize the front and rear I2C CMOS sensors and parallel/CSI capture DMA into CDRAM, exposing `/dev/video1` and `/dev/video2` (`640x480 @ 60 FPS`) for V4L2 apps, QR scanning, and vision projects.
* **General-Purpose SoC DMA & OLED Color-Space Controls:**
  * Bring up the Kermit `DMAC` scatter-gather engine to offload SDIO/SPI/audio transfers, and expose Vita 1000 OLED original wide-gamut vs calibrated sRGB color-matrix switching in `vita-drm` and `vita-config`.
* **Handheld USB Host / OTG Role Switching (Powered Hub / OTG Y-Cable):**
  * Add an optional runtime role switch on PS Vita 1000 and 2000 Port 2 between USB Gadget mode (`vita-udc`) and USB Host mode (`ehci2`/`ohci2`) for keyboards, mice, gamepads, and flash drives when paired with an externally powered OTG Y-cable or self-powered USB hub (since handhelds do not have a 5V VBUS boost regulator on the bottom port).

---

### [v2.4.0] - Pocket Sysadmin, Developer Workstation & Turnkey Gaming Hub

**Priority:** MEDIUM
**Focus Areas:** Turnkey software suites, developer workflows, console readability, and pre-configured GPU-accelerated gaming/emulation.

* **Pocket Sysadmin & Network Swiss Army Knife (`vita-nettools`):**
  * Curated network auditing and mesh VPN helper suite (`nmap`, `iperf3`, `tcpdump`, `wavemon`, `arp-scan`, `wakeonlan`, Tailscale, and ZeroTier) with a D-Pad friendly `vita-netmenu` TUI.
* **Pocket Developer Workstation (`vita-dev`) & Remote Desktop:**
  * One-command setup (`vita-dev setup`) provisioning Python 3, GCC/Make, Git, and gamepad-tuned Neovim/Micro, alongside VNC/RDP client + `x11vnc` server helpers.
* **High-DPI Console Font Switcher (`vita-font`) & Dynamic Keyboard Sizing:**
  * Instant CLI switching (`vita-font [small | medium | large]`) with bundled Terminus `12x24` and `16x32` fonts and coordinated `fbkeyboard` height presets.
* **Turnkey GLES2 / KMS Gaming, Fantasy Consoles & Emulation Hub:**
  * Pre-mapped physical Vita controls and SGX543 GLES2 / KMS launchers for **Moonlight**, **TIC-80**, **Fake-08 (Pico-8)**, **ScummVM**, **RetroArch / mGBA / PCSX-ReARMed / PPSSPP**, **box86 / QEMU user-mode**, and a dedicated LinuxOnVita community `apk` repository.

---

## Community & Feedback

LinuxOnVita is an open-source, community-driven project. We invite hardware testing reports, reverse-engineering collaboration, and contributions:

* **Discord Community:** Join discussions, share ideas, and get support on [Discord](https://discord.gg/QdT9yCrKmV).
* **Issue Tracker:** Submit feature requests and bug reports on the [GitHub Issue Tracker](https://github.com/devwithzachary/LinuxOnVita/issues).
* **Contributions:** Pull requests are always welcome. Please review our documentation and contribution guidelines before submitting.
