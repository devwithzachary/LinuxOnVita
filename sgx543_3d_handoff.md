# SGX543MP4+ 3D GPU Handoff & Universal Alpine 3D Roadmap (`v1.8.0-BETA31`+)

## 1. Current Workspace & Hardware Status

- **Branch:** `GPU-TESTING` (leave changes uncommitted in working tree per `AGENTS.md` / `AI.md` policy)
- **Active Test Build:** `v1.8.0-BETA31` in [`app/updater.h`](app/updater.h) (with `output/ux0/linux/zImage` updated for direct `scp` testing)
- **Required Build Chain (`AGENTS.md`):**
  - Any edit to `tools/` or `rootfs-overlay/`: `./build.sh rootfs` -> `./build.sh kernel` -> `./build.sh loaders`
  - Any edit to `vita_drm.c` / `vita_drm.h`: keep [`patches/kernel/0005-vita-drm-display-driver.patch`](patches/kernel/0005-vita-drm-display-driver.patch) synced with `sources/vita-linux-port/linux_vita/`, then run `./build.sh kernel` -> `./build.sh loaders` (or full chain if userspace also changed).
  - Increment `-BETA<n>` in [`app/updater.h`](app/updater.h) (`v1.8.0-BETA19` next) whenever building a new test `LinuxOnVita.vpk`.
- **Core Files Modified in Current 3D Cycle:**
  - Kernel DRM/SGX543 3D Driver & UAPI:
    - `sources/vita-linux-port/linux_vita/drivers/gpu/drm/vita/vita_drm.c`
    - `sources/vita-linux-port/linux_vita/include/uapi/drm/vita_drm.h`
    - [`patches/kernel/0005-vita-drm-display-driver.patch`](patches/kernel/0005-vita-drm-display-driver.patch)
  - Userspace Graphics Stack (`/usr/lib` in Buildroot + `/usr/local/lib` inside Alpine):
    - [`tools/vita-gles/vita_gl_internal.h`](tools/vita-gles/vita_gl_internal.h)
    - [`tools/vita-gles/vita_gbm.c`](tools/vita-gles/vita_gbm.c) (`libgbm.so.1`)
    - [`tools/vita-gles/vita_egl.c`](tools/vita-gles/vita_egl.c) (`libEGL.so.1`)
    - [`tools/vita-gles/vita_gles2.c`](tools/vita-gles/vita_gles2.c) (`libGLESv2.so.2`)
    - [`tools/vita-gles/vita_gl1.c`](tools/vita-gles/vita_gl1.c) (`libGL.so.1` + GLX 1.4 over EGL)
    - [`tools/vita-gles/build_vita_gles.sh`](tools/vita-gles/build_vita_gles.sh)
    - [`tools/vita-gles/vita-gl-test.c`](tools/vita-gles/vita-gl-test.c) (`vita-gpu gl` / `vita-gpu gears`)
  - Alpine Desktop & Quake 1 Integration:
    - [`rootfs-overlay/usr/bin/alpine-desktop`](rootfs-overlay/usr/bin/alpine-desktop)
    - [`rootfs-overlay/usr/bin/alpine-chroot`](rootfs-overlay/usr/bin/alpine-chroot)
    - [`rootfs-overlay/usr/bin/vita-quake`](rootfs-overlay/usr/bin/vita-quake)

### Hardware-Verified Milestones (`BETA4` - `BETA31` / Milestone 1)
1. **4-Core SGX543MP4+ 3D Pipeline & DVFS (`41..222 MHz`):**
   - `130.4 FPS` (`7.67 ms/frame`) offscreen `960x544` 3D `es2gears` (`800 tris/frame`).
   - `39.19 FPS` live VSync KMS/GBM `es2gears` and `29.6 FPS` `960x544` Moonlight `YUV420P` dynamic upload + render.
   - Automatic `111 MHz -> 222 MHz -> 111 MHz` clock scaling with `56/56 MB` CDRAM 3D heap reclaim on process exit.
2. **SGX543 CDRAM Memory Map (`0x20000000..0x27FFFFFF`, 128 MB 1:1 BIF MMU):**
   - `0x20000000..0x23FFFFFF` (`64 MB`): KMS dumb scanout & Xorg EXA 2D pixmap pool.
   - `0x24000000..0x243FFFFF` (`4 MB`): PTLA same-surface overlapping blit bounce buffer.
   - `0x24400000..0x247FFFFF` (`4 MB`, `SGX_3D_CTRL_PA`):
     - `+0x0000..+0x07DF`: Core built-in USSE shaders (`0x0400` 3D MVP VS, `0x0600`/`0x0680` Gouraud FS, `0x0700`/`0x0780` Tex+Modulate FS).
     - `+0x0800..+0x0FFF`: Validated custom per-scene USSE fragment slot (`SGX_3D_USSE_CUSTOM_OFF`).
     - `+0x1000..+0x3FFF`: PDS PixelEvent, PDS SA/Primary stubs, BGOBJ, MTE state, PIM, DPM tables, OTPM CSM.
     - `+0x4000..+0x44FF`: Extended hardware `SOP2` blend shaders (`SGX_3D_USSE_BLEND_EXT_OFF`, modes `1..5` for `{vtxcol, tex_lit}`).
     - `+0x10000..+0x4FFFF`: Per-core region headers (`SGX_3D_RGN_OFF(0..3)`) and Tail Pointer Caches (`SGX_3D_TPC_OFF(0..3)`).
     - `+0x100000..+0x2FFFFF`: `2 MB` DPM hardware parameter buffer (`512` pages).
     - `+0x300000..+0x3BFFFF`: `1,536` multi-draw scene state slots (`0x200` bytes each).
     - `+0x3C0000..+0x3FFFFF`: Multi-draw VDM control stream (`SGX_3D_SCENE_VDM_OFF`).
   - `0x24800000..0x27FFFFFF` (`56 MB`, `SGX_3D_HEAP_PA`): Dynamic `gen_pool` 3D GEM heap (`DRM_IOCTL_VITA_GEM_CREATE`).
   - `0x50000000..0x500FFFFF` (`1 MB`, `SGX_VA_UPLOAD_BUF`): Cache-consistent system DRAM staging buffer (`SGX_MMU_PTE_CACHECONSISTENT`) for `DRM_IOCTL_VITA_PTLA_UPLOAD` and `DRM_IOCTL_VITA_PTLA_READBACK`.
3. **Zero-Copy X11 `DRM_PRIME` Direct Scanout (`BETA24` verified):**
   - Disabled Xorg `Composite` extension in `10-vita-gpu.conf` (`alpine-desktop`) while preserving `DamageRegionAppend` / `DamageRegionProcessPending` fallback in `vita_drv.c`.
   - Windowed X11 `es2gears` jumped from `13.35 FPS` to **97.95 FPS** (`2058 frames in 21.01 s`, `is_scr=1`, direct CDRAM `PTLA_BLIT` scanout).
4. **Hardware `SOP2 MODULATE` / `MODULATE_2X`, `LINEAR_STRIDED GL_REPEAT` & MTE Face Culling (`BETA24` - `BETA26` verified):**
   - `vita-drm-test --3d` Stage 3d2 verified hardware `SOP2` `MOD=0xff3f205f` and `MOD2X=0xff7f40be`.
   - Stage 3b2 verified `TCU LINEAR_STRIDED` native `GL_REPEAT` wrap across `uv = -2..+2` (`TL=0xff00ffff TR=0xffffff00 BL=0xffff00ff BR=0xffffffff`) with no CPU Morton swizzling required.
   - Fixed inverted MTE face culling in `vita_gles2.c` (`cull_ccw ? VITA_3D_CMD_CULL_CCW : VITA_3D_CMD_CULL_CW`, verified by Stage 3d3).
   - Live Alpine `quakespasm` (`v0.97.0`) + LibreQuake `start.bsp` now renders full 3D world geometry, lighting, shotgun viewmodel, and HUD cleanly on hardware.
5. **Hardware `ZLS` 32-bit Depth Store -> Load Round-Trip (`BETA31`+ verified):**
   - Isolated `EUR_CR_ISP_ZLSCTL` (`0x0480`) depth load bitmask on physical SGX543MP4+ (Rev 216) silicon:
     - `zls_load`: `zls_ctl |= 0x00004002U` (`ZLOADEN (bit 14) | FORCEZLOAD (bit 1)`) + `EUR_CR_ISP_ZLOAD_BASE = zls_va & ~0xFU` + `EUR_CR_ISP_BGOBJ = 0x00000300U` + `EUR_CR_BIF_ZLS_REQ_BASE = 0U`.
     - `zls_store`: `zls_ctl |= 0x00140000U` (`ZSTOREEN (bit 18) | FORCEZSTORE (bit 20)`) + `EUR_CR_ISP_ZSTORE_BASE = zls_va & ~0xFU`.
   - Verified in `vita-drm-test --3d` Stage 3e (`[PASS] Hardware ZLS Store->Load Round-Trip`).

---

## 2. Important Technical Findings & Root Causes Learned

### Finding 1: ELF PLT Interposition Between `libGL.so.1` and `libGLESv2.so.2`
- When an application (such as `quakespasm` via `libSDL2` or `WebKitGTK` via `libgstgl`) loads both `libGL.so.1` and `libGLESv2.so.2`, both libraries export overlapping OpenGL symbol names (`glGetString`, `glEnable`, `glBindTexture`, `glDrawArrays`, `glTexImage2D`).
- Without `-Wl,-Bsymbolic`, internal calls inside `libGLESv2.so.2` bounce through the ELF PLT back into `libGL.so.1`, causing infinite stack recursion (`BETA16` hang).
- **Rule:** All 4 userspace GPU libraries in [`tools/vita-gles/build_vita_gles.sh`](tools/vita-gles/build_vita_gles.sh) must always be linked with `-Wl,-Bsymbolic`, and `libGL.so.1` must call `libGLESv2.so.2` exclusively via prefixed `vita_gles2_*` bridge functions.

### Finding 2: Alpine `ld-musl` Path Precedence vs `apk` Dependencies
- Installing 3D apps with `apk add` pulls Alpine's `mesa-gl`, `mesa-egl`, and `mesa-gles` (`softpipe`/`llvmpipe`) into `/usr/lib/`.
- Installing SGX543 libraries into `/usr/local/lib/` and writing `/lib:/usr/local/lib:/usr/lib` to `/etc/ld-musl-armhf.path` overrides software Mesa cleanly without breaking `apk` package metadata, provided our libraries export the complete GLX 1.4 (`glXChooseFBConfig`, `glXGetVisualFromFBConfig`, `glXQueryServerString`, `glXSwapIntervalEXT/MESA/SGI`) and EGL 1.5 (`eglQueryContext`, `XVisualIDFromVisual`) ABI.

### Finding 3: Hardware `SOP2` Blend Encodings on SGX543 rev 216
- Verified on physical PS Vita silicon that `SOP2` (`w0 = 0x10000000U`, `w1_base = 0x80840001U` with `EURASIA_ISPA_PASSTYPE_TRANS` = `1 << 25` in `d_mte[1]`) executes 1-cycle per-pixel blending in PBE/USSE:
  - Mode `0` (`SRC_ALPHA, ONE_MINUS_SRC_ALPHA`): `w1 = 0x80848ADDU`
  - Mode `1` (`ONE, ONE` additive): `w1 = 0x81848805U`
  - Mode `2` (`SRC_ALPHA, ONE` alpha-additive): `w1 = 0x808488C5U`
  - Mode `3` (`ZERO, SRC_COLOR` / `DST_COLOR, ZERO` modulate): `w1 = 0x8084000DU`
  - Mode `4` (`DST_COLOR, SRC_COLOR` 2x overbright modulate): `w1 = 0x8084008DU`
  - Mode `5` (`ZERO, ONE_MINUS_SRC_COLOR` inverse modulate): `w1 = 0x8084800DU`
- Also verified that `vita_sgx_isr` must **never** read slave core banks `0x8000..0x17FFF` directly when cores may be clock-gated (causes ARM imprecise external abort `0x1406`); always read/clear Hydra Master `0x4110..0x4134` only.

### Finding 4: Why Windowed `es2gears` Froze During Thumbstick Mouse Movement (`BETA18`)
Moving the analog stick while X11 `es2gears` runs triggers three simultaneous contentions:
1. **Single Global `vdev->ptla_lock` Mutex in `vita_drm.c`:** `DRM_IOCTL_VITA_PTLA_BLIT` (2D EXA), `DRM_IOCTL_VITA_PTLA_READBACK` (X11 swap), and `DRM_IOCTL_VITA_SUBMIT_3D` (3D render) all lock the same `vdev->ptla_lock` mutex.
2. **Xorg `SWCursor` Blit Storm:** Because `vita_drv.so` currently uses Xorg software cursor (`SWCursor`) rather than a hardware cursor plane, every `16 ms` `EV_REL` mouse motion tick from `vita-input-mapper` forces Xorg to save-under and restore-under the cursor via `PTLA_BLIT`.
3. **Synchronous X11 Round-Trips Inside `eglSwapBuffers`:** [`tools/vita-gles/vita_egl.c`](tools/vita-gles/vita_egl.c) calls both `XSync(dpy, 0)` and `XGetGeometry(dpy, win, ...)` on every frame (and [`tools/vita-gles/vita-gl-test.c`](tools/vita-gles/vita-gl-test.c) calls `eglQuerySurface` twice per frame). While Xorg's single-threaded event loop is busy servicing `MotionNotify` + `SWCursor` blits, the 3D client blocks waiting for X11 socket replies.

### Finding 5: Why Quake (`BETA18`) Rendered the 3D Gun & UI Cleanly While the 3D World Behind It Was Dark
Comparing `BETA17` (`demo1.dem` small protocol-15 map: walls and characters visible, but grey/black before `SOP2` blend modes were added) vs `BETA18` (`+map start` = `Tainted Tech Threshold` large protocol-666 map + `-nopackedpixels`):
1. **Mid-Frame Scene Flush Resets Hardware Z-Buffer (`ZLS` Load Not Wired):**
   - `start.bsp` (`Tainted Tech Threshold`) exceeds `1,536` draw commands (and performs mid-frame `glTexSubImage2D` lightmap updates), triggering `vita_gl_flush_preserving_color()` in [`tools/vita-gles/vita_gles2.c`](tools/vita-gles/vita_gles2.c).
   - `vita_gl_flush_preserving_color()` saves the RGB buffer via `preserve_bo`, **but resets `EUR_CR_ISP_BGOBJDEPTH` to `1.0f` instead of saving and reloading hardware depth via `EUR_CR_ISP_ZSTORE_BASE` / `EUR_CR_ISP_ZLOAD_BASE`**.
   - By contrast, the 3D shotgun (`R_DrawViewModel`) runs after `glClear(GL_DEPTH_BUFFER_BIT)` at the very end of the 3D frame in `< 10` draw commands, and the 2D HUD runs with `GL_DEPTH_TEST` disabled, so both render intact.
2. **`-nopackedpixels` Inverted Lightmap Fallback & `gl_overbright`:**
   - Passing `-nopackedpixels` in [`rootfs-overlay/usr/bin/vita-quake`](rootfs-overlay/usr/bin/vita-quake) forced QuakeSpasm off its `GL_BGRA + GL_UNSIGNED_INT_8_8_8_8_REV (0x8367)` path (which is now supported in `vita_gles2.c`) onto its legacy inverted lightmap path while `gl_overbright 1` expected `GL_ARB_texture_env_combine` `RGB_SCALE = 2.0`. Note also that QuakeSpasm has no `set` console command (`Unknown command "set"` in the `BETA18` log; cvars on the CLI use `+gl_max_size 512` directly without `set`).
3. **Missing SGX543 MTE Near-Plane Homogeneous Clipping (`w <= 0`):**
   - `d_mte[0] = 0x0000DF43U` in `vita_drm.c` does not yet enable MTE homogeneous near/far plane clipping (`EURASIA_TAOBJCTRL_CLIPENABLE`) or CPU/VS clip-space clipping for `w <= 0`. Small meshes completely in front of the camera (`v_shot.mdl`, `es2gears`) project cleanly (`w > 0` on all vertices), whereas large indoor room walls/floors straddling `w <= 0` behind the camera require proper near-plane clipping.

---

## 3. Remaining Work for True Out-of-the-Box 3D Support (`apk add` Standard)

To reach the standard where an end user can run `apk add <any-3d-app>` (games, emulators, media players, benchmarks) inside `alpine-desktop` and launch it with **zero custom flags, wrappers, or patches**, the following 6 engineering pillars remain:

### Pillar 1: Zero-Copy X11 `DRI2`/`DRI3` Presentation & Hardware Cursor (Direct Scanout Completed in `BETA24`)
1. **Direct CDRAM-to-CDRAM Window Blit (DONE - `97.95 FPS`):** Direct CDRAM render-BO -> Xorg screen `PTLA_BLIT` via `DRM_PRIME` with Xorg `Composite` disabled (`is_scr=1`).
2. **Async X11 Swap (DONE) & Lock Decoupling (Optional):** `vita_egl.c` presents via async `present_fd` without per-frame `XGetGeometry`/`XSync` round-trips; splitting `ptla_lock` from 3D command preparation remains optional.
3. **60 Hz Mouse Motion Pacing (M4C - DONE) & Lock-Free IFTU Plane B Hardware Cursor (M5 - Implemented):** `vita-input-mapper` paces desktop `EV_REL` mouse emission with `CLOCK_MONOTONIC` at `60 Hz` (`TICK_MS = 16`) without delaying `EV_KEY` presses; `vita_drm.c` enables per-pixel `ARGB8888` premultiplied alpha (`SCE_IFTU_FMT_RGBX8888_MULT`) and lock-free async `legacy_cursor_update` commits on Plane B, wired to `xf86Cursor` in `vita_drv.c` (with `vita-drm-test --cursor` benchmark).

### Pillar 2: Real GLSL ES 1.00 -> SGX543 USSE Compiler + Desktop OpenGL 1.5 (`libGL.so.1`)
1. **Desktop OpenGL 1.5 Multitexturing, Combine, VBOs, TexMatrix, Fog & State Stack (M4B/M4C - Implemented in `vita_gl1.c`):** Added `GL_ARB_multitexture`, `GL_ARB_texture_env_combine` (`GL_RGB_SCALE=2.0`), `GL_ARB_vertex_buffer_object`, `GL_TEXTURE` matrix transform, `GL_FOG` (`GL_LINEAR`/`GL_EXP`/`GL_EXP2`), `glPushAttrib`/`glPopAttrib`, `glGetFloatv`, and `glCopyTexImage2D`/`glCopyTexSubImage2D` in [`tools/vita-gles/vita_gl1.c`](tools/vita-gles/vita_gl1.c), allowing `vita-quake` to run without `-nomtex` or `-novbo`.
2. **Core GLSL ES 1.00 -> SGX543 USSE2 Fragment Compiler (DONE & Expanded in M4B):** Implemented `tools/vita-gles/vita_glsl_usse.c` + 12 KB per-scene multi-shader USSE pool (`SGX_3D_USSE_CUSTOM_OFF = 0x5000`, `3072` dwords) emitting `PHAS`, `LIMM`, `VMAD` (`s0_comp=w0[18]`, `s1_comp=w0[20]`, `s2_comp=w1[13]`), `VPCKUNPCK`, all 6 `SOP2` blend variants, `sa0..sa3` scalar uniforms, and algebraic built-ins (`reflect`, `smoothstep`, `pow`, `cross`, `saturate`, plus constant-folded `abs`/`min`/`max`/`floor`/`fract`/`length`/`distance`); remaining: GLSL `discard`/`ATST`.

### Pillar 3: Complete SGX543 3D Pipeline State (`ZLS`, Frustum Clipping, 2-Unit 1x/2x TBDR Multitexture & Punchthrough Plumbing)
1. **Hardware `ZLS` Depth Load + Store (`VITA_SUBMIT_3D_DEPTH_LOAD | DEPTH_STORE` - DONE):** Wired `EUR_CR_ISP_ZLSCTL` (`0x00004002U` load / `0x00140000U` store), `EUR_CR_ISP_ZLOAD_BASE` (`0x0484`), and `EUR_CR_ISP_ZSTORE_BASE` (`0x0488`) in `vita_drm.c` with `EUR_CR_ISP_BGOBJ = 0x00000300U` and `EUR_CR_BIF_ZLS_REQ_BASE = 0U`.
2. **Near-Plane (`w <= 0`) Homogeneous Clipping (M4A):** Implemented 3-plane homogeneous frustum clipping in `vita_gles2.c` (`clip_tri_homogeneous`, handling `w < 0` camera-straddling triangles cleanly).
3. **2-Unit 1x & 2x Overbright Multitexturing (M4A/M4B - On-Chip TBDR 2-Draw `SOP2 MODULATE` / `MODULATE_2X`):** `vita_drm.c` transparently expands `VITA_3D_EXT_TEX1_EN` draws into two on-chip TBDR passes (`TEX0` then `TEX1` using `TC2 = 0x0C00F902U` with `sgx543_usse_p4_tex_modulate` at `+0x0980U`, or `sgx543_usse_p4_tex_modulate_2x` at `+0x0900U` when `VITA_3D_EXT_TEX1_MOD2X` is set).
4. **`TAGWRITEDIS` + `PASSTYPE_PUNCHTHROUGH` + S8 ZLS Plumbing (M4A) & 8-Bit Stencil / `ATST` (Future):** Wired `TAGWRITEDIS` (`1 << 21`), `PASSTYPE_PUNCHTHROUGH` (`2 << 25`), and S8 ZLS load/store UAPI (`VITA_SUBMIT_3D_CMD_EXT`); SGX543 rev-216 `ISPA`/`ISPB` 8-bit stencil bits and USSE `ATST` alpha discard remain for future silicon discovery.
5. **`glCopyTexImage2D` & NPOT `GL_REPEAT` Auto-POT (M4C - Implemented in `vita_gles2.c`):** Added real `glCopyTexImage2D`/`glCopyTexSubImage2D` readback-upload and automatic power-of-two resampling (`ensure_tex_pot_for_repeat`) for non-power-of-two `GL_REPEAT` textures.

### Pillar 4: Virtualized 3D Memory via SGX BIF MMU (`256 MB` DRAM Texture Address Space - DONE & Hardware-Verified)
- Added a 256 MB BIF MMU DRAM heap (`0x60000000..0x6FFFFFFF`, `VITA_GEM_CREATE_DRAM`, 64 lazy coherent page tables) alongside the 56 MB CDRAM heap (`312 MB` total GPU memory).
- Automatic texture overflow to DRAM and FBO DRAM->CDRAM migration verified on silicon in `vita-drm-test --3d` (`DRAM_Tex=0xffff00ff`, `DRAM_Heap=256/256 MB free`) and `VITA_GL_FORCE_DRAM_TEX=1 vita-gpu gl`.

### Pillar 5: Complete Standard Library & `EGLImage` / `GLESv1_CM` Surface (DONE & Hardware-Verified)
- Implemented and verified `libGLESv1_CM.so.1`, `EGL_KHR_image_base`, `EGL_KHR_image`, `EGL_EXT_image_dma_buf_import`, `GL_OES_EGL_image`, `GL_OES_EGL_image_external`, and `glEGLImageTargetTexture2DOES` zero-copy on physical hardware in `vita-gpu gl` (`dmabuf=(0,220,240)`).

### Pillar 6: Zero-Config Vita Controller Auto-Mapping & Mouse Auto-Yield (DONE)
1. **Session-Wide SDL2 Gamepad Config:** `/etc/profile.d/vita-gpu.sh` exports `SDL_JOYSTICK_DISABLE_UDEV=1` and `SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1` (paired with `alpine-desktop`/`alpine-chroot` library sync) so SDL2 games recognize `"PlayStation Vita Buttons (Syscon)"` automatically.
2. **Automatic `vita-input-mapper` Coexistence:** `vita-input-mapper` implements automatic mouse/key auto-yield (`buttons_used_by_game()`) whenever a game opens the `vita-buttons` evdev node.
