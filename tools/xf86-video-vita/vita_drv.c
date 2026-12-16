/* SPDX-License-Identifier: MIT */
/*
 * xf86-video-vita (vita_drv.so) - Xorg DRM/KMS + SGX543 EXA 2D + IFTU Xv Driver
 *
 * Hardware-accelerated X.Org video driver for PlayStation Vita (1000 OLED,
 * 2000 LCD) and PlayStation TV (HDMI) on Linux 6.12 (vita-drm v1.1+):
 *   1. KMS Modesetting: Allocates a 32 MB contiguous CDRAM pool via vita-drm
 *      for zero-DRAM-footprint scanout + EXA offscreen pixmaps.
 *   2. EXA 2D Acceleration: Accelerates Solid fills, overlap-safe CopyArea
 *      blits/scrolls, and system-RAM UploadToScreen transfers on the PowerVR
 *      SGX543MP4+ Hydra Master PTLA 2D engine through the 2-level BIF MMU.
 *   3. XVideo (Xv) Hardware Overlay: Exposes I420, YV12, and NV12 hardware
 *      video ports backed by SGX543 PTLA YUV DMA + IFTU Plane B hardware
 *      BT.709 YCbCr-to-RGB CSC and arbitrary bilinear scaling.
 */

#include <arm_neon.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <xorg-server.h>

#include <X11/extensions/Xv.h>
#include <exa.h>
#include <fb.h>
#include <fourcc.h>
#include <micmap.h>
#include <mipointer.h>
#include <xf86.h>
#include <xf86Module.h>
#include <xf86Opt.h>
#include <xf86_OSproc.h>
#include <xf86cmap.h>
#include <xf86Cursor.h>
#include <xf86platformBus.h>
#include <xf86str.h>
#include <xf86xv.h>
#include <cursorstr.h>
#include <damage.h>
#include <gcstruct.h>
#include <os.h>
#include <dix.h>
#include <windowstr.h>

#define VITA_DRV_NAME "vita"
#define VITA_DRIVER_NAME "vita"
#define VITA_VERSION_MAJOR 1
#define VITA_VERSION_MINOR 1
#define VITA_VERSION_PATCH 0
#define VITA_DRIVER_VERSION                                                    \
  ((VITA_VERSION_MAJOR << 16) | (VITA_VERSION_MINOR << 8) | VITA_VERSION_PATCH)

/* 32 MB CDRAM pool: ~2-3.6 MB scanout + ~24 MB EXA pixmaps + 4 MB Xv buffer */
#define VITA_EXA_POOL_BYTES (32U * 1024U * 1024U)
#define VITA_XV_RESERVE_BYTES (4U * 1024U * 1024U)
/* Sub-64x64 micro-rects/icons (< 4096 px) copy directly in WC CDRAM (< 5 us) */
#define VITA_PTLA_MIN_PIXELS 4096

/* Self-contained Linux DRM/KMS + vita-drm UAPI */
#define DRM_IOCTL_BASE 'd'
#define DRM_COMMAND_BASE 0x40
#define DRM_IO(nr) _IO(DRM_IOCTL_BASE, nr)
#define DRM_IOW(nr, type) _IOW(DRM_IOCTL_BASE, nr, type)
#define DRM_IOWR(nr, type) _IOWR(DRM_IOCTL_BASE, nr, type)

#define DRM_DISPLAY_MODE_LEN 32
#define DRM_CLIENT_CAP_UNIVERSAL_PLANES 2

#define DRM_FOURCC(a, b, c, d)                                                 \
  ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) |              \
   ((uint32_t)(d) << 24))

#define VITA_DRM_FORMAT_NV12 DRM_FOURCC('N', 'V', '1', '2')
#define VITA_DRM_FORMAT_YUV420 DRM_FOURCC('Y', 'U', '1', '2')

struct vita_drm_set_client_cap {
  uint64_t capability;
  uint64_t value;
};

struct vita_drm_mode_modeinfo {
  uint32_t clock;
  uint16_t hdisplay;
  uint16_t hsync_start;
  uint16_t hsync_end;
  uint16_t htotal;
  uint16_t hskew;
  uint16_t vdisplay;
  uint16_t vsync_start;
  uint16_t vsync_end;
  uint16_t vtotal;
  uint16_t vscan;
  uint32_t vrefresh;
  uint32_t flags;
  uint32_t type;
  char name[DRM_DISPLAY_MODE_LEN];
};

struct vita_drm_mode_card_res {
  uint64_t fb_id_ptr;
  uint64_t crtc_id_ptr;
  uint64_t connector_id_ptr;
  uint64_t encoder_id_ptr;
  uint32_t count_fbs;
  uint32_t count_crtcs;
  uint32_t count_connectors;
  uint32_t count_encoders;
  uint32_t min_width;
  uint32_t max_width;
  uint32_t min_height;
  uint32_t max_height;
};

struct vita_drm_mode_crtc {
  uint64_t set_connectors_ptr;
  uint32_t count_connectors;
  uint32_t crtc_id;
  uint32_t fb_id;
  uint32_t x;
  uint32_t y;
  uint32_t gamma_size;
  uint32_t mode_valid;
  struct vita_drm_mode_modeinfo mode;
};

struct vita_drm_mode_get_connector {
  uint64_t encoders_ptr;
  uint64_t modes_ptr;
  uint64_t props_ptr;
  uint64_t prop_values_ptr;
  uint32_t count_modes;
  uint32_t count_props;
  uint32_t count_encoders;
  uint32_t encoder_id;
  uint32_t connector_id;
  uint32_t connector_type;
  uint32_t connector_type_id;
  uint32_t connection;
  uint32_t mm_width;
  uint32_t mm_height;
  uint32_t subpixel;
  uint32_t pad;
};

struct vita_drm_mode_get_plane_res {
  uint64_t plane_id_ptr;
  uint32_t count_planes;
};

struct vita_drm_mode_get_plane {
  uint32_t plane_id;
  uint32_t crtc_id;
  uint32_t fb_id;
  uint32_t possible_crtcs;
  uint32_t gamma_size;
  uint32_t count_format_types;
  uint64_t format_type_ptr;
};

struct vita_drm_mode_set_plane {
  uint32_t plane_id;
  uint32_t crtc_id;
  uint32_t fb_id;
  uint32_t flags;
  int32_t crtc_x;
  int32_t crtc_y;
  uint32_t crtc_w;
  uint32_t crtc_h;
  uint32_t src_x;
  uint32_t src_y;
  uint32_t src_h;
  uint32_t src_w;
};

struct vita_drm_mode_fb_cmd {
  uint32_t fb_id;
  uint32_t width;
  uint32_t height;
  uint32_t pitch;
  uint32_t bpp;
  uint32_t depth;
  uint32_t handle;
};

struct vita_drm_mode_fb_cmd2 {
  uint32_t fb_id;
  uint32_t width;
  uint32_t height;
  uint32_t pixel_format;
  uint32_t flags;
  uint32_t handles[4];
  uint32_t pitches[4];
  uint32_t offsets[4];
  uint64_t modifier[4];
};

struct vita_drm_mode_create_dumb {
  uint32_t height;
  uint32_t width;
  uint32_t bpp;
  uint32_t flags;
  uint32_t handle;
  uint32_t pitch;
  uint64_t size;
};

struct vita_drm_mode_map_dumb {
  uint32_t handle;
  uint32_t pad;
  uint64_t offset;
};

struct vita_drm_mode_destroy_dumb {
  uint32_t handle;
};

#define VITA_PARAM_GPU_ONLINE 1
#define VITA_PARAM_CORE_ID 2
#define VITA_PARAM_CORE_REV 3

#define VITA_PTLA_FMT_U8 0x00U
#define VITA_PTLA_FMT_RGB565 0x03U
#define VITA_PTLA_FMT_ARGB8888 0x06U
#define VITA_PTLA_FMT_NV12 0x0BU
#define VITA_PTLA_FMT_YUV420_3P 0x0CU

struct drm_vita_get_param {
  uint32_t param;
  uint32_t pad;
  uint64_t value;
};

struct drm_vita_ptla_fill {
  uint32_t dst_handle;
  uint32_t dst_offset;
  uint32_t dst_stride;
  uint32_t fmt;
  uint32_t dx;
  uint32_t dy;
  uint32_t width;
  uint32_t height;
  uint32_t color;
  uint32_t pad;
};

struct drm_vita_ptla_blit {
  uint32_t src_handle;
  uint32_t src_offset;
  uint32_t src_stride;
  uint32_t src_fmt;
  uint32_t dst_handle;
  uint32_t dst_offset;
  uint32_t dst_stride;
  uint32_t dst_fmt;
  uint32_t sx;
  uint32_t sy;
  uint32_t sw;
  uint32_t sh;
  uint32_t dx;
  uint32_t dy;
  uint32_t dw;
  uint32_t dh;
  uint32_t flags;
  uint32_t colorkey;
};

struct drm_vita_ptla_upload {
  uint64_t src_ptr;
  uint64_t src_u_ptr;
  uint64_t src_v_ptr;
  uint32_t dst_handle;
  uint32_t dst_offset;
  uint32_t dst_u_offset;
  uint32_t dst_v_offset;
  uint32_t src_stride;
  uint32_t src_uv_stride;
  uint32_t dst_stride;
  uint32_t dst_uv_stride;
  uint32_t fmt;
  uint32_t dx;
  uint32_t dy;
  uint32_t width;
  uint32_t height;
};

#define VITA_DRM_IOCTL_SET_CLIENT_CAP                                          \
  DRM_IOW(0x0d, struct vita_drm_set_client_cap)
#define VITA_DRM_IOCTL_SET_MASTER DRM_IO(0x1e)
#define VITA_DRM_IOCTL_DROP_MASTER DRM_IO(0x1f)
#define VITA_DRM_IOCTL_GETRESOURCES                                            \
  DRM_IOWR(0xA0, struct vita_drm_mode_card_res)
#define VITA_DRM_IOCTL_GETCRTC DRM_IOWR(0xA1, struct vita_drm_mode_crtc)
#define VITA_DRM_IOCTL_SETCRTC DRM_IOWR(0xA2, struct vita_drm_mode_crtc)
#define VITA_DRM_IOCTL_GETCONNECTOR                                            \
  DRM_IOWR(0xA7, struct vita_drm_mode_get_connector)
#define VITA_DRM_IOCTL_ADDFB DRM_IOWR(0xAE, struct vita_drm_mode_fb_cmd)
#define VITA_DRM_IOCTL_RMFB DRM_IOWR(0xAF, unsigned int)
#define VITA_DRM_IOCTL_CREATE_DUMB                                             \
  DRM_IOWR(0xB2, struct vita_drm_mode_create_dumb)
#define VITA_DRM_IOCTL_MAP_DUMB DRM_IOWR(0xB3, struct vita_drm_mode_map_dumb)
#define VITA_DRM_IOCTL_DESTROY_DUMB                                            \
  DRM_IOWR(0xB4, struct vita_drm_mode_destroy_dumb)
#define VITA_DRM_IOCTL_GETPLANERES                                             \
  DRM_IOWR(0xB5, struct vita_drm_mode_get_plane_res)
#define VITA_DRM_IOCTL_GETPLANE DRM_IOWR(0xB6, struct vita_drm_mode_get_plane)
#define VITA_DRM_IOCTL_SETPLANE DRM_IOWR(0xB7, struct vita_drm_mode_set_plane)
#define VITA_DRM_IOCTL_ADDFB2 DRM_IOWR(0xB8, struct vita_drm_mode_fb_cmd2)

#define DRM_IOCTL_VITA_GET_PARAM                                               \
  DRM_IOWR(DRM_COMMAND_BASE + 0x00, struct drm_vita_get_param)
#define DRM_IOCTL_VITA_PTLA_FILL                                               \
  DRM_IOWR(DRM_COMMAND_BASE + 0x01, struct drm_vita_ptla_fill)
#define DRM_IOCTL_VITA_PTLA_BLIT                                               \
  DRM_IOWR(DRM_COMMAND_BASE + 0x02, struct drm_vita_ptla_blit)
#define DRM_IOCTL_VITA_PTLA_UPLOAD                                             \
  DRM_IOWR(DRM_COMMAND_BASE + 0x03, struct drm_vita_ptla_upload)

#define VITA_X11_PRESENT_SOCK "/tmp/.vita-x11-present.sock"
#define VITA_X11_OP_REGISTER 1U
#define VITA_X11_OP_PRESENT 2U
#define VITA_X11_OP_UNREG 3U
#define VITA_X11_MAX_CLIENTS 16
#define VITA_X11_MAX_BUFS 4

struct vita_drm_gem_close {
  uint32_t handle;
  uint32_t pad;
};

struct vita_drm_prime_handle {
  uint32_t handle;
  uint32_t flags;
  int32_t fd;
};

#define VITA_DRM_IOCTL_GEM_CLOSE DRM_IOW(0x09, struct vita_drm_gem_close)
#define VITA_DRM_IOCTL_PRIME_FD_TO_HANDLE                                      \
  DRM_IOWR(0x2E, struct vita_drm_prime_handle)

struct vita_x11_req {
  uint32_t op;
  uint32_t win_id;
  uint32_t buf_id;
  uint32_t width;
  uint32_t height;
  uint32_t stride;
  uint32_t fmt;
  uint32_t seq;
};

struct vita_x11_rep {
  uint32_t status;
  uint32_t win_w;
  uint32_t win_h;
  uint32_t seq;
  uint32_t dbg_xy;
  uint32_t dbg_px;
};

struct vita_present_buf {
  uint32_t gem_handle;
  uint32_t width;
  uint32_t height;
  uint32_t stride;
  uint32_t fmt;
};

struct vita_present_client {
  int fd;
  struct vita_present_buf bufs[VITA_X11_MAX_BUFS];
};

struct vita_xv_bo {
  uint32_t handle;
  uint32_t width;
  uint32_t height;
  uint32_t stride;
  uint64_t size;
  uint8_t *rgb_stage;
  size_t rgb_stage_bytes;
  uint8_t *pack_stage;
  size_t pack_stage_bytes;
  PixmapPtr scale_pix;
  uint32_t scale_w;
  uint32_t scale_h;
  int scale_depth;
  Bool valid_frame;
};

typedef struct {
  int drm_fd;
  Bool server_fd;
  Bool gpu_online;
  uint32_t core_id;
  uint32_t core_rev;

  uint32_t conn_id;
  uint32_t crtc_id;
  uint32_t ovl_plane_id;
  struct vita_drm_mode_modeinfo kmode;
  struct vita_drm_mode_crtc saved_crtc;

  /* 32 MB linear CDRAM pool (scanout + EXA offscreen pixmaps) */
  uint32_t vram_handle;
  uint32_t scanout_fb_id;
  uint32_t scanout_pitch;
  uint64_t vram_size;
  uint8_t *vram_map;

  /* EXA state */
  Bool no_accel;
  ExaDriverPtr exa;
  uint32_t solid_fg;
  uint32_t solid_fmt;
  PixmapPtr copy_src;
  uint32_t copy_fmt;

  /* XVideo (Xv) NEON + SGX543 PTLA hardware-scaled blitter state */
  XF86VideoAdaptorPtr xv_adaptor;
  uint64_t xv_reserve_off;
  uint64_t xv_reserve_size;
  struct vita_xv_bo xv_bo;
  Bool xv_logged_first;

  /* Zero-copy PRIME X11 present server state */
  int present_listen_fd;
  struct vita_present_client present_clients[VITA_X11_MAX_CLIENTS];

  /* Lock-free IFTU Plane B hardware cursor */
  Bool sw_cursor;
  xf86CursorInfoPtr cursor_info;
  uint32_t cursor_handle;
  uint32_t cursor_fb_id;
  uint32_t cursor_pitch;
  uint64_t cursor_size;
  uint32_t *cursor_map;
  uint32_t cursor_src[64 * 64];
  uint8_t cursor_img_bits[64 * 64 / 4];
  int cursor_img_valid;
  int cursor_x, cursor_y;
  int cursor_shift_x, cursor_shift_y;
  Bool cursor_visible;
  Bool cursor_dirty;

  CloseScreenProcPtr CloseScreen;
  OptionInfoPtr Options;
} VitaRec, *VitaPtr;

#define VITAPTR(p) ((VitaPtr)((p)->driverPrivate))

enum {
  OPTION_DRI_DEV,
  OPTION_NO_ACCEL,
  OPTION_SW_CURSOR,
};

static const OptionInfoRec VitaOptions[] = {
    {OPTION_DRI_DEV, "kmsdev", OPTV_STRING, {0}, FALSE},
    {OPTION_NO_ACCEL, "NoAccel", OPTV_BOOLEAN, {0}, FALSE},
    {OPTION_SW_CURSOR, "SWCursor", OPTV_BOOLEAN, {0}, FALSE},
    {-1, NULL, OPTV_NONE, {0}, FALSE}};

static SymTabRec VitaChipsets[] = {{0, "sgx543-iftu"}, {-1, NULL}};

static int vita_ioctl(int fd, unsigned long req, void *arg) {
  int r;

  do {
    r = ioctl(fd, req, arg);
  } while (r == -1 && errno == EINTR);
  return r;
}

static uint64_t vita_get_param(int fd, uint32_t param) {
  struct drm_vita_get_param gp;

  memset(&gp, 0, sizeof(gp));
  gp.param = param;
  if (vita_ioctl(fd, DRM_IOCTL_VITA_GET_PARAM, &gp) < 0)
    return 0;
  return gp.value;
}

static uint32_t vita_bpp_to_ptla_fmt(int bpp) {
  switch (bpp) {
  case 32:
    return VITA_PTLA_FMT_ARGB8888;
  case 16:
    return VITA_PTLA_FMT_RGB565;
  case 8:
    return VITA_PTLA_FMT_U8;
  default:
    return 0xFFFFFFFFU;
  }
}

/* -------------------------------------------------------------------------- */
/* EXA 2D Hardware Acceleration Callbacks (SGX543MP4+ PTLA)                   */
/* -------------------------------------------------------------------------- */

static void VitaExaWaitMarker(ScreenPtr pScreen, int marker) {
  (void)pScreen;
  (void)marker;
  /* Kernel PTLA ioctls wait synchronously on TWOD_COMPLETE + SLC flush */
  __sync_synchronize();
}

static Bool VitaExaPrepareAccess(PixmapPtr pPix, int index) {
  (void)pPix;
  (void)index;
  __sync_synchronize();
  return TRUE;
}

static void VitaExaFinishAccess(PixmapPtr pPix, int index) {
  (void)pPix;
  (void)index;
  /* Flush Cortex-A9 write-combine store buffer before subsequent PTLA DMA */
  __sync_synchronize();
}

static Bool VitaExaPrepareSolid(PixmapPtr pPixmap, int alu, Pixel planemask,
                                Pixel fg) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pPixmap->drawable.pScreen);
  VitaPtr v = VITAPTR(pScrn);
  uint32_t fmt;

  if (alu != GXcopy || !EXA_PM_IS_SOLID(&pPixmap->drawable, planemask))
    return FALSE;

  /* Keep 8-bpp XRender alpha/glyph masks in L1-cached system RAM */
  if (pPixmap->drawable.bitsPerPixel < 16)
    return FALSE;

  fmt = vita_bpp_to_ptla_fmt(pPixmap->drawable.bitsPerPixel);
  if (fmt == 0xFFFFFFFFU)
    return FALSE;

  if ((exaGetPixmapPitch(pPixmap) & 3U) != 0)
    return FALSE;

  v->solid_fmt = fmt;
  /* Preserve transparent alpha on depth 32 ARGB8888 pixmaps; only set 0xFF on
   * depth 24 XRGB8888 */
  v->solid_fg =
      (pPixmap->drawable.depth == 24 && pPixmap->drawable.bitsPerPixel == 32)
          ? ((uint32_t)fg | 0xFF000000U)
          : (uint32_t)fg;
  return TRUE;
}

static void VitaExaSolid(PixmapPtr pPixmap, int x1, int y1, int x2, int y2) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pPixmap->drawable.pScreen);
  VitaPtr v = VITAPTR(pScrn);
  int w = x2 - x1;
  int h = y2 - y1;
  unsigned long off = exaGetPixmapOffset(pPixmap);
  unsigned long pitch = exaGetPixmapPitch(pPixmap);

  if (w <= 0 || h <= 0)
    return;

  if (v->gpu_online && (w * h) >= VITA_PTLA_MIN_PIXELS && pitch >= 128UL &&
      ((off | pitch) & 63UL) == 0) {
    struct drm_vita_ptla_fill fill;

    __sync_synchronize();
    memset(&fill, 0, sizeof(fill));
    fill.dst_handle = v->vram_handle;
    fill.dst_offset = (uint32_t)off;
    fill.dst_stride = (uint32_t)pitch;
    fill.fmt = v->solid_fmt;
    fill.dx = (uint32_t)x1;
    fill.dy = (uint32_t)y1;
    fill.width = (uint32_t)w;
    fill.height = (uint32_t)h;
    fill.color = v->solid_fg;
    if (vita_ioctl(v->drm_fd, DRM_IOCTL_VITA_PTLA_FILL, &fill) == 0)
      return;
  }

  /* Direct write-combined fallback for small icons/micro-rects */
  if (pPixmap->drawable.bitsPerPixel == 32) {
    uint8_t *row = v->vram_map + off + (size_t)y1 * pitch + (size_t)x1 * 4U;
    int r, c;

    for (r = 0; r < h; r++, row += pitch) {
      uint32_t *px = (uint32_t *)row;

      for (c = 0; c < w; c++)
        px[c] = v->solid_fg;
    }
  } else if (pPixmap->drawable.bitsPerPixel == 16) {
    uint8_t *row = v->vram_map + off + (size_t)y1 * pitch + (size_t)x1 * 2U;
    uint16_t c16 = (uint16_t)v->solid_fg;
    int r, c;

    for (r = 0; r < h; r++, row += pitch) {
      uint16_t *px = (uint16_t *)row;

      for (c = 0; c < w; c++)
        px[c] = c16;
    }
  } else {
    uint8_t *row = v->vram_map + off + (size_t)y1 * pitch + (size_t)x1;
    int r;

    for (r = 0; r < h; r++, row += pitch)
      memset(row, (int)(v->solid_fg & 0xFFU), (size_t)w);
  }
  __sync_synchronize();
}

static void VitaExaDoneSolid(PixmapPtr pPixmap) {
  (void)pPixmap;
  __sync_synchronize();
}

static Bool VitaExaPrepareCopy(PixmapPtr pSrcPixmap, PixmapPtr pDstPixmap,
                               int dx, int dy, int alu, Pixel planemask) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pDstPixmap->drawable.pScreen);
  VitaPtr v = VITAPTR(pScrn);
  uint32_t fmt;

  (void)dx;
  (void)dy;
  if (alu != GXcopy || !EXA_PM_IS_SOLID(&pDstPixmap->drawable, planemask))
    return FALSE;
  if (pDstPixmap->drawable.bitsPerPixel < 16)
    return FALSE;
  if (pSrcPixmap->drawable.bitsPerPixel != pDstPixmap->drawable.bitsPerPixel)
    return FALSE;

  fmt = vita_bpp_to_ptla_fmt(pDstPixmap->drawable.bitsPerPixel);
  if (fmt == 0xFFFFFFFFU)
    return FALSE;

  v->copy_src = pSrcPixmap;
  v->copy_fmt = fmt;
  return TRUE;
}

static void VitaExaCopy(PixmapPtr pDstPixmap, int srcX, int srcY, int dstX,
                        int dstY, int width, int height) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pDstPixmap->drawable.pScreen);
  VitaPtr v = VITAPTR(pScrn);
  PixmapPtr pSrc = v->copy_src;
  unsigned long src_off, dst_off, src_pitch, dst_pitch;
  size_t bpp_bytes;

  if (!pSrc || width <= 0 || height <= 0)
    return;

  src_off = exaGetPixmapOffset(pSrc);
  dst_off = exaGetPixmapOffset(pDstPixmap);
  src_pitch = exaGetPixmapPitch(pSrc);
  dst_pitch = exaGetPixmapPitch(pDstPixmap);

  if (v->gpu_online && (width * height) >= VITA_PTLA_MIN_PIXELS &&
      src_pitch >= 128UL && dst_pitch >= 128UL &&
      ((src_off | dst_off | src_pitch | dst_pitch) & 63UL) == 0) {
    struct drm_vita_ptla_blit blit;

    __sync_synchronize();
    memset(&blit, 0, sizeof(blit));
    blit.src_handle = v->vram_handle;
    blit.src_offset = (uint32_t)src_off;
    blit.src_stride = (uint32_t)src_pitch;
    blit.src_fmt = v->copy_fmt;
    blit.dst_handle = v->vram_handle;
    blit.dst_offset = (uint32_t)dst_off;
    blit.dst_stride = (uint32_t)dst_pitch;
    blit.dst_fmt = v->copy_fmt;
    blit.sx = (uint32_t)srcX;
    blit.sy = (uint32_t)srcY;
    blit.sw = (uint32_t)width;
    blit.sh = (uint32_t)height;
    blit.dx = (uint32_t)dstX;
    blit.dy = (uint32_t)dstY;
    blit.dw = (uint32_t)width;
    blit.dh = (uint32_t)height;
    if (vita_ioctl(v->drm_fd, DRM_IOCTL_VITA_PTLA_BLIT, &blit) == 0)
      return;
  }

  bpp_bytes = (size_t)(pDstPixmap->drawable.bitsPerPixel / 8);
  if (src_off == dst_off && dstY > srcY) {
    int r;

    for (r = height - 1; r >= 0; r--) {
      memmove(v->vram_map + dst_off + (size_t)(dstY + r) * dst_pitch +
                  (size_t)dstX * bpp_bytes,
              v->vram_map + src_off + (size_t)(srcY + r) * src_pitch +
                  (size_t)srcX * bpp_bytes,
              (size_t)width * bpp_bytes);
    }
  } else {
    int r;

    for (r = 0; r < height; r++) {
      memmove(v->vram_map + dst_off + (size_t)(dstY + r) * dst_pitch +
                  (size_t)dstX * bpp_bytes,
              v->vram_map + src_off + (size_t)(srcY + r) * src_pitch +
                  (size_t)srcX * bpp_bytes,
              (size_t)width * bpp_bytes);
    }
  }
  __sync_synchronize();
}

static void VitaExaDoneCopy(PixmapPtr pDstPixmap) {
  (void)pDstPixmap;
  __sync_synchronize();
}

static Bool VitaExaUploadToScreen(PixmapPtr pDst, int x, int y, int w, int h,
                                  char *src, int src_pitch) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pDst->drawable.pScreen);
  VitaPtr v = VITAPTR(pScrn);
  unsigned long dst_off = exaGetPixmapOffset(pDst);
  unsigned long dst_pitch = exaGetPixmapPitch(pDst);
  size_t bpp_bytes, row_bytes;
  int r;

  if (w <= 0 || h <= 0 || pDst->drawable.bitsPerPixel < 16 || src_pitch <= 0)
    return FALSE;

  bpp_bytes = (size_t)(pDst->drawable.bitsPerPixel / 8);
  row_bytes = (size_t)w * bpp_bytes;
  for (r = 0; r < h; r++) {
    memcpy(v->vram_map + dst_off + (size_t)(y + r) * dst_pitch +
               (size_t)x * bpp_bytes,
           src + (size_t)r * (size_t)src_pitch, row_bytes);
  }
  __sync_synchronize();
  return TRUE;
}

static Bool VitaExaDownloadFromScreen(PixmapPtr pSrc, int x, int y, int w,
                                      int h, char *dst, int dst_pitch) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pSrc->drawable.pScreen);
  VitaPtr v = VITAPTR(pScrn);
  unsigned long src_off = exaGetPixmapOffset(pSrc);
  unsigned long src_pitch = exaGetPixmapPitch(pSrc);
  size_t bpp_bytes, row_bytes;
  int r;

  if (w <= 0 || h <= 0 || pSrc->drawable.bitsPerPixel < 8 || dst_pitch <= 0)
    return FALSE;

  __sync_synchronize();
  bpp_bytes = (size_t)(pSrc->drawable.bitsPerPixel / 8);
  row_bytes = (size_t)w * bpp_bytes;
  for (r = 0; r < h; r++) {
    memcpy(dst + (size_t)r * (size_t)dst_pitch,
           v->vram_map + src_off + (size_t)(y + r) * src_pitch +
               (size_t)x * bpp_bytes,
           row_bytes);
  }
  return TRUE;
}

static Bool VitaInitExa(ScreenPtr pScreen) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
  VitaPtr v = VITAPTR(pScrn);
  ExaDriverPtr exa;
  unsigned long scanout_bytes;

  if (!xf86LoadSubModule(pScrn, "exa"))
    return FALSE;

  exa = exaDriverAlloc();
  if (!exa)
    return FALSE;

  scanout_bytes =
      ((unsigned long)v->scanout_pitch * (unsigned long)pScrn->virtualY +
       4095UL) &
      ~4095UL;
  scanout_bytes += 65536UL;
  v->xv_reserve_off = 0;
  v->xv_reserve_size = 0;

  memset(exa, 0, sizeof(*exa));
  exa->exa_major = EXA_VERSION_MAJOR;
  exa->exa_minor = EXA_VERSION_MINOR;
  exa->memoryBase = v->vram_map;
  exa->offScreenBase = scanout_bytes;
  exa->memorySize = (unsigned long)v->vram_size;
  exa->pixmapOffsetAlign = 128;
  exa->pixmapPitchAlign = 128;
  exa->flags = EXA_OFFSCREEN_PIXMAPS | EXA_SUPPORTS_OFFSCREEN_OVERLAPS;
  exa->maxX = 4096;
  exa->maxY = 4096;

  exa->WaitMarker = VitaExaWaitMarker;
  exa->PrepareAccess = VitaExaPrepareAccess;
  exa->FinishAccess = VitaExaFinishAccess;
  exa->PrepareSolid = VitaExaPrepareSolid;
  exa->Solid = VitaExaSolid;
  exa->DoneSolid = VitaExaDoneSolid;
  exa->PrepareCopy = VitaExaPrepareCopy;
  exa->Copy = VitaExaCopy;
  exa->DoneCopy = VitaExaDoneCopy;
  exa->UploadToScreen = VitaExaUploadToScreen;
  exa->DownloadFromScreen = VitaExaDownloadFromScreen;

  if (!exaDriverInit(pScreen, exa)) {
    free(exa);
    return FALSE;
  }

  v->exa = exa;
  xf86DrvMsg(pScrn->scrnIndex, X_INFO,
             "SGX543MP4+ PTLA EXA 2D enabled (%lu MB offscreen CDRAM pixmap "
             "pool)\n",
             (exa->memorySize - exa->offScreenBase) / (1024UL * 1024UL));
  return TRUE;
}

/* -------------------------------------------------------------------------- */
/* XVideo (Xv) ARMv7 NEON CSC + SGX543 PTLA Hardware Bilinear Scaling Blitter */
/* -------------------------------------------------------------------------- */

static XF86VideoEncodingRec VitaXvEncodings[1] = {
    {0, "XV_IMAGE", 1920, 1088, {1, 1}}};

static XF86VideoFormatRec VitaXvFormats[4] = {
    {24, TrueColor}, {32, TrueColor}, {16, TrueColor}, {15, TrueColor}};

static XF86ImageRec VitaXvImages[3] = {XVIMAGE_I420, XVIMAGE_YV12,
                                       XVIMAGE_NV12};

static inline uint8_t vita_clamp_u8(int val) {
  if (val < 0)
    return 0;
  if (val > 255)
    return 255;
  return (uint8_t)val;
}

/*
 * ARMv7 Cortex-A9 NEON SIMD BT.709 YUV420 (I420/YV12/NV12) -> XRGB8888
 * Converts 8 pixels per iteration at 1:1 source resolution (~0.5 ms for
 * 640x360), leaving all arbitrary window/fullscreen scaling and clipping to
 * SGX543 PTLA.
 */
static void vita_neon_yuv420_to_xrgb(const uint8_t *y_src, uint32_t y_pitch,
                                     const uint8_t *u_src, const uint8_t *v_src,
                                     uint32_t uv_pitch, Bool is_nv12,
                                     uint8_t *dst_rgb, uint32_t dst_pitch,
                                     uint32_t width, uint32_t height) {
  const uint8x8_t y_bias = vdup_n_u8(16);
  const int16x8_t uv_bias = vdupq_n_s16(128);
  const int32x4_t round_half = vdupq_n_s32(128);
  const uint8x8_t alpha_ff = vdup_n_u8(0xFF);
  uint32_t y;

  for (y = 0; y < height; y++) {
    const uint8_t *yp = y_src + (size_t)y * y_pitch;
    const uint8_t *up = u_src + (size_t)(y >> 1) * uv_pitch;
    const uint8_t *vp = v_src ? (v_src + (size_t)(y >> 1) * uv_pitch) : NULL;
    uint8_t *dp = dst_rgb + (size_t)y * dst_pitch;
    uint32_t x = 0;

    for (; x + 8U <= width; x += 8U) {
      uint8x8_t y8 = vld1_u8(yp + x);
      uint8x8_t u8, v8;
      int16x8_t c, d, e;
      int32x4_t y_lo, y_hi, r_lo, r_hi, g_lo, g_hi, b_lo, b_hi;
      uint8x8x4_t bgra;

      if (is_nv12) {
        uint8x8_t uv_raw = vld1_u8(up + x);
        uint8x8x2_t deint = vuzp_u8(uv_raw, uv_raw);

        u8 = vzip_u8(deint.val[0], deint.val[0]).val[0];
        v8 = vzip_u8(deint.val[1], deint.val[1]).val[0];
      } else {
        uint32_t u4, v4;
        uint8x8_t u_half, v_half;

        memcpy(&u4, up + (x >> 1), 4);
        memcpy(&v4, vp + (x >> 1), 4);
        u_half = vreinterpret_u8_u32(vdup_n_u32(u4));
        v_half = vreinterpret_u8_u32(vdup_n_u32(v4));
        u8 = vzip_u8(u_half, u_half).val[0];
        v8 = vzip_u8(v_half, v_half).val[0];
      }

      c = vreinterpretq_s16_u16(vmovl_u8(vqsub_u8(y8, y_bias)));
      d = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(u8)), uv_bias);
      e = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(v8)), uv_bias);

      y_lo = vmlal_n_s16(round_half, vget_low_s16(c), 298);
      y_hi = vmlal_n_s16(round_half, vget_high_s16(c), 298);

      r_lo = vmlal_n_s16(y_lo, vget_low_s16(e), 459);
      r_hi = vmlal_n_s16(y_hi, vget_high_s16(e), 459);

      g_lo = vmlsl_n_s16(vmlsl_n_s16(y_lo, vget_low_s16(d), 55),
                         vget_low_s16(e), 136);
      g_hi = vmlsl_n_s16(vmlsl_n_s16(y_hi, vget_high_s16(d), 55),
                         vget_high_s16(e), 136);

      b_lo = vmlal_n_s16(y_lo, vget_low_s16(d), 541);
      b_hi = vmlal_n_s16(y_hi, vget_high_s16(d), 541);

      bgra.val[0] = vqmovn_u16(
          vcombine_u16(vqshrun_n_s32(b_lo, 8), vqshrun_n_s32(b_hi, 8)));
      bgra.val[1] = vqmovn_u16(
          vcombine_u16(vqshrun_n_s32(g_lo, 8), vqshrun_n_s32(g_hi, 8)));
      bgra.val[2] = vqmovn_u16(
          vcombine_u16(vqshrun_n_s32(r_lo, 8), vqshrun_n_s32(r_hi, 8)));
      bgra.val[3] = alpha_ff;
      vst4_u8(dp + x * 4U, bgra);
    }

    for (; x < width; x++) {
      int cy = (int)yp[x] - 16;
      int cu = is_nv12 ? ((int)up[x & ~1U] - 128) : ((int)up[x >> 1] - 128);
      int cv =
          is_nv12 ? ((int)up[(x & ~1U) + 1U] - 128) : ((int)vp[x >> 1] - 128);
      int r, g, b;

      if (cy < 0)
        cy = 0;
      r = (298 * cy + 459 * cv + 128) >> 8;
      g = (298 * cy - 55 * cu - 136 * cv + 128) >> 8;
      b = (298 * cy + 541 * cu + 128) >> 8;

      dp[x * 4U + 0U] = vita_clamp_u8(b);
      dp[x * 4U + 1U] = vita_clamp_u8(g);
      dp[x * 4U + 2U] = vita_clamp_u8(r);
      dp[x * 4U + 3U] = 0xFFU;
    }
  }
}

static void vita_xv_free_bos(ScreenPtr pScreen, VitaPtr v) {
  if (v->xv_bo.scale_pix && pScreen) {
    pScreen->DestroyPixmap(v->xv_bo.scale_pix);
    v->xv_bo.scale_pix = NULL;
  }
  if (v->xv_bo.handle) {
    struct vita_drm_mode_destroy_dumb dreq = {v->xv_bo.handle};

    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_DESTROY_DUMB, &dreq);
  }
  free(v->xv_bo.rgb_stage);
  free(v->xv_bo.pack_stage);
  memset(&v->xv_bo, 0, sizeof(v->xv_bo));
}

static Bool vita_xv_ensure_bos(ScreenPtr pScreen, VitaPtr v, uint32_t w,
                               uint32_t h) {
  struct vita_drm_mode_create_dumb creq;
  uint32_t stage_stride = (w * 4U + 63U) & ~63U;
  size_t stage_bytes = (size_t)stage_stride * (size_t)h;

  if (v->xv_bo.rgb_stage && v->xv_bo.width == w && v->xv_bo.height == h)
    return TRUE;

  vita_xv_free_bos(pScreen, v);

  v->xv_bo.rgb_stage = malloc(stage_bytes);
  if (!v->xv_bo.rgb_stage)
    return FALSE;
  v->xv_bo.rgb_stage_bytes = stage_bytes;
  v->xv_bo.width = w;
  v->xv_bo.height = h;

  if (v->gpu_online) {
    memset(&creq, 0, sizeof(creq));
    creq.width = w;
    creq.height = h;
    creq.bpp = 32;
    if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_CREATE_DUMB, &creq) == 0) {
      v->xv_bo.handle = creq.handle;
      v->xv_bo.stride = creq.pitch;
      v->xv_bo.size = creq.size;
    }
  }
  return TRUE;
}

static uint8_t *vita_xv_ensure_pack_buf(VitaPtr v, size_t need_bytes) {
  uint8_t *nbuf;

  if (v->xv_bo.pack_stage && v->xv_bo.pack_stage_bytes >= need_bytes)
    return v->xv_bo.pack_stage;

  nbuf = realloc(v->xv_bo.pack_stage, need_bytes);
  if (!nbuf)
    return NULL;
  v->xv_bo.pack_stage = nbuf;
  v->xv_bo.pack_stage_bytes = need_bytes;
  return nbuf;
}

static void VitaXvStopVideo(ScrnInfoPtr pScrn, void *data, Bool cleanup) {
  VitaPtr v = data;

  if (cleanup)
    vita_xv_free_bos(pScrn ? pScrn->pScreen : NULL, v);
}

static int VitaXvSetPortAttribute(ScrnInfoPtr pScrn, Atom attribute,
                                  INT32 value, void *data) {
  (void)pScrn;
  (void)attribute;
  (void)value;
  (void)data;
  return Success;
}

static int VitaXvGetPortAttribute(ScrnInfoPtr pScrn, Atom attribute,
                                  INT32 *value, void *data) {
  (void)pScrn;
  (void)attribute;
  (void)data;
  if (value)
    *value = 0;
  return Success;
}

static void VitaXvQueryBestSize(ScrnInfoPtr pScrn, Bool motion, short vid_w,
                                short vid_h, short drw_w, short drw_h,
                                unsigned int *p_w, unsigned int *p_h,
                                void *data) {
  (void)pScrn;
  (void)motion;
  (void)vid_w;
  (void)vid_h;
  (void)data;
  *p_w = (unsigned int)drw_w;
  *p_h = (unsigned int)drw_h;
}

static int VitaXvQueryImageAttributes(ScrnInfoPtr pScrn, int id,
                                      unsigned short *w, unsigned short *h,
                                      int *pitches, int *offsets) {
  int size, tmp;

  (void)pScrn;
  if (*w > 1920)
    *w = 1920;
  if (*h > 1088)
    *h = 1088;

  *w = (*w + 1) & ~1;
  *h = (*h + 1) & ~1;

  if (offsets)
    offsets[0] = 0;

  switch (id) {
  case FOURCC_NV12:
    tmp = (*w + 3) & ~3;
    size = tmp * (*h);
    if (pitches) {
      pitches[0] = tmp;
      pitches[1] = tmp;
    }
    if (offsets)
      offsets[1] = size;
    size += tmp * (*h / 2);
    break;
  case FOURCC_YV12:
  case FOURCC_I420:
  default:
    tmp = (*w + 3) & ~3;
    size = tmp * (*h);
    if (pitches)
      pitches[0] = tmp;
    tmp = ((*w / 2) + 3) & ~3;
    if (offsets) {
      offsets[1] = size;
      offsets[2] = size + tmp * (*h / 2);
    }
    if (pitches) {
      pitches[1] = tmp;
      pitches[2] = tmp;
    }
    size += tmp * (*h);
    break;
  }
  return size;
}

static int vita_xv_present_rgb(ScrnInfoPtr pScrn, short src_x, short src_y,
                               short drw_x, short drw_y, short src_w,
                               short src_h, short drw_w, short drw_h,
                               RegionPtr clipBoxes, VitaPtr v,
                               DrawablePtr pDraw) {
  ScreenPtr pScreen = pScrn->pScreen;
  uint32_t w = v->xv_bo.width;
  uint32_t h = v->xv_bo.height;
  uint32_t rgb_stride = (w * 4U + 63U) & ~63U;
  GCPtr pGC;
  ChangeGCVal gcvals[2];
  int nbox, i;
  BoxPtr pbox;
  Bool scaled_on_gpu = FALSE;

  if (!pDraw || !v->xv_bo.rgb_stage || !v->xv_bo.valid_frame || w < 2 ||
      h < 2 || drw_w <= 0 || drw_h <= 0 || src_w <= 0 || src_h <= 0)
    return Success;

  nbox = RegionNumRects(clipBoxes);
  pbox = RegionRects(clipBoxes);
  if (nbox <= 0)
    return Success;

  pGC = GetScratchGC(pDraw->depth, pScreen);
  if (!pGC)
    return BadAlloc;

  gcvals[0].val = IncludeInferiors;
  gcvals[1].val = FALSE;
  ChangeGC(NullClient, pGC, GCSubwindowMode | GCGraphicsExposures, gcvals);
  ValidateGC(pDraw, pGC);

  /*
   * Hardware Bilinear Scaling Path:
   * Upload 1:1 NEON-converted RGB frame to CDRAM via PTLA DMA, perform
   * SGX543 PTLA hardware bilinear scaling into an EXA offscreen CDRAM pixmap,
   * and present visible clip rects via validated CopyArea (VitaExaCopy).
   */
  if (v->gpu_online && v->exa && v->xv_bo.handle &&
      pDraw->bitsPerPixel == 32 && (drw_w != src_w || drw_h != src_h) &&
      drw_w <= 2048 && drw_h <= 2048) {
    int clamp_sx = (src_x < 0) ? 0 : (int)src_x;
    int clamp_sy = (src_y < 0) ? 0 : (int)src_y;
    int clamp_sw = (int)src_w;
    int clamp_sh = (int)src_h;

    if (clamp_sx >= (int)w)
      clamp_sx = (int)w - 1;
    if (clamp_sy >= (int)h)
      clamp_sy = (int)h - 1;
    if (clamp_sx + clamp_sw > (int)w)
      clamp_sw = (int)w - clamp_sx;
    if (clamp_sy + clamp_sh > (int)h)
      clamp_sh = (int)h - clamp_sy;

    if (clamp_sw > 0 && clamp_sh > 0) {
      if (!v->xv_bo.scale_pix || v->xv_bo.scale_w != (uint32_t)drw_w ||
          v->xv_bo.scale_h != (uint32_t)drw_h ||
          v->xv_bo.scale_depth != (int)pDraw->depth) {
        if (v->xv_bo.scale_pix)
          pScreen->DestroyPixmap(v->xv_bo.scale_pix);
        v->xv_bo.scale_pix =
            pScreen->CreatePixmap(pScreen, (int)drw_w, (int)drw_h, pDraw->depth, 0);
        v->xv_bo.scale_w = (uint32_t)drw_w;
        v->xv_bo.scale_h = (uint32_t)drw_h;
        v->xv_bo.scale_depth = (int)pDraw->depth;
      }

      if (v->xv_bo.scale_pix) {
        if (!exaDrawableIsOffscreen(&v->xv_bo.scale_pix->drawable))
          exaMoveInPixmap(v->xv_bo.scale_pix);

        if (exaDrawableIsOffscreen(&v->xv_bo.scale_pix->drawable)) {
          struct drm_vita_ptla_upload up;
          struct drm_vita_ptla_blit blit;
          uint32_t adj_sw = (uint32_t)clamp_sw;
          uint32_t adj_sh = (uint32_t)clamp_sh;

          if ((uint32_t)drw_w > adj_sw && (uint32_t)drw_h == adj_sh &&
              adj_sh > 1U)
            adj_sh--;
          else if ((uint32_t)drw_h > adj_sh && (uint32_t)drw_w == adj_sw &&
                   adj_sw > 1U)
            adj_sw--;

          memset(&up, 0, sizeof(up));
          up.src_ptr = (uintptr_t)v->xv_bo.rgb_stage;
          up.src_stride = rgb_stride;
          up.dst_handle = v->xv_bo.handle;
          up.dst_offset = 0;
          up.dst_stride = v->xv_bo.stride;
          up.fmt = VITA_PTLA_FMT_ARGB8888;
          up.width = w;
          up.height = h;

          memset(&blit, 0, sizeof(blit));
          blit.src_handle = v->xv_bo.handle;
          blit.src_offset = 0;
          blit.src_stride = v->xv_bo.stride;
          blit.src_fmt = VITA_PTLA_FMT_ARGB8888;
          blit.dst_handle = v->vram_handle;
          blit.dst_offset = (uint32_t)exaGetPixmapOffset(v->xv_bo.scale_pix);
          blit.dst_stride = (uint32_t)exaGetPixmapPitch(v->xv_bo.scale_pix);
          blit.dst_fmt = VITA_PTLA_FMT_ARGB8888;
          blit.sx = (uint32_t)clamp_sx;
          blit.sy = (uint32_t)clamp_sy;
          blit.sw = adj_sw;
          blit.sh = adj_sh;
          blit.dx = 0;
          blit.dy = 0;
          blit.dw = (uint32_t)drw_w;
          blit.dh = (uint32_t)drw_h;

          if (vita_ioctl(v->drm_fd, DRM_IOCTL_VITA_PTLA_UPLOAD, &up) == 0 &&
              vita_ioctl(v->drm_fd, DRM_IOCTL_VITA_PTLA_BLIT, &blit) == 0) {
            BoxRec sbox = {0, 0, drw_w, drw_h};
            RegionRec sreg;

            RegionInit(&sreg, &sbox, 1);
            DamageDamageRegion(&v->xv_bo.scale_pix->drawable, &sreg);
            RegionUninit(&sreg);
            scaled_on_gpu = TRUE;
          }
        }
      }
    }
  }

  for (i = 0; i < nbox; i++) {
    int bx1 = (pbox[i].x1 > drw_x) ? pbox[i].x1 : drw_x;
    int by1 = (pbox[i].y1 > drw_y) ? pbox[i].y1 : drw_y;
    int bx2 = (pbox[i].x2 < drw_x + drw_w) ? pbox[i].x2 : (drw_x + drw_w);
    int by2 = (pbox[i].y2 < drw_y + drw_h) ? pbox[i].y2 : (drw_y + drw_h);
    int bw = bx2 - bx1;
    int bh = by2 - by1;
    int dst_rel_x, dst_rel_y;

    if (bw <= 0 || bh <= 0)
      continue;

    dst_rel_x = bx1 - (int)pDraw->x;
    dst_rel_y = by1 - (int)pDraw->y;

    if (scaled_on_gpu) {
      RegionPtr exp = pGC->ops->CopyArea(
          &v->xv_bo.scale_pix->drawable, pDraw, pGC, bx1 - (int)drw_x,
          by1 - (int)drw_y, bw, bh, dst_rel_x, dst_rel_y);
      if (exp)
        RegionDestroy(exp);
      continue;
    }

    /* 1:1 Direct UploadToScreen fast path & arbitrary ratio/depth fallback */
    if (pDraw->bitsPerPixel == 32) {
      int sx = (int)src_x + ((bx1 - (int)drw_x) * (int)src_w) / (int)drw_w;
      int sy = (int)src_y + ((by1 - (int)drw_y) * (int)src_h) / (int)drw_h;
      int sw = (bw * (int)src_w + (int)drw_w - 1) / (int)drw_w;
      int sh = (bh * (int)src_h + (int)drw_h - 1) / (int)drw_h;
      size_t dst_row_bytes = (size_t)bw * 4U;

      if (sx < 0)
        sx = 0;
      if (sy < 0)
        sy = 0;
      if (sx >= (int)w)
        sx = (int)w - 1;
      if (sy >= (int)h)
        sy = (int)h - 1;
      if (sx + sw > (int)w)
        sw = (int)w - sx;
      if (sy + sh > (int)h)
        sh = (int)h - sy;
      if (sw <= 0 || sh <= 0)
        continue;

      if (bw == sw && bh == sh && dst_row_bytes == (size_t)rgb_stride &&
          sx == 0) {
        pGC->ops->PutImage(pDraw, pGC, pDraw->depth, dst_rel_x, dst_rel_y, bw,
                           bh, 0, ZPixmap,
                           (char *)(v->xv_bo.rgb_stage +
                                    (size_t)sy * (size_t)rgb_stride));
      } else {
        uint8_t *pack = vita_xv_ensure_pack_buf(v, dst_row_bytes * (size_t)bh);
        int row, col;

        if (!pack)
          continue;
        for (row = 0; row < bh; row++) {
          int s_row = sy + (row * sh) / bh;
          const uint32_t *sptr =
              (const uint32_t *)(v->xv_bo.rgb_stage +
                                 (size_t)s_row * (size_t)rgb_stride);
          uint32_t *dptr = (uint32_t *)(pack + (size_t)row * dst_row_bytes);

          if (bw == sw) {
            memcpy(dptr, sptr + sx, dst_row_bytes);
          } else {
            for (col = 0; col < bw; col++)
              dptr[col] = sptr[sx + (col * sw) / bw];
          }
        }
        pGC->ops->PutImage(pDraw, pGC, pDraw->depth, dst_rel_x, dst_rel_y, bw,
                           bh, 0, ZPixmap, (char *)pack);
      }
    } else if (pDraw->bitsPerPixel == 16) {
      int sx = (int)src_x + ((bx1 - (int)drw_x) * (int)src_w) / (int)drw_w;
      int sy = (int)src_y + ((by1 - (int)drw_y) * (int)src_h) / (int)drw_h;
      int sw = (bw * (int)src_w + (int)drw_w - 1) / (int)drw_w;
      int sh = (bh * (int)src_h + (int)drw_h - 1) / (int)drw_h;
      size_t dst_row_bytes = (((size_t)bw * 2U) + 3U) & ~3UL;
      uint8_t *pack = vita_xv_ensure_pack_buf(v, dst_row_bytes * (size_t)bh);
      int row, col;

      if (!pack || sw <= 0 || sh <= 0)
        continue;
      if (sx < 0)
        sx = 0;
      if (sy < 0)
        sy = 0;
      if (sx >= (int)w)
        sx = (int)w - 1;
      if (sy >= (int)h)
        sy = (int)h - 1;
      if (sx + sw > (int)w)
        sw = (int)w - sx;
      if (sy + sh > (int)h)
        sh = (int)h - sy;

      for (row = 0; row < bh; row++) {
        int s_row = sy + (row * sh) / bh;
        const uint32_t *sptr =
            (const uint32_t *)(v->xv_bo.rgb_stage +
                               (size_t)s_row * (size_t)rgb_stride);
        uint16_t *dptr = (uint16_t *)(pack + (size_t)row * dst_row_bytes);

        for (col = 0; col < bw; col++) {
          uint32_t px = sptr[sx + (col * sw) / bw];
          uint16_t r5 = (uint16_t)((px >> 19) & 0x1FU);
          uint16_t g6 = (uint16_t)((px >> 10) & 0x3FU);
          uint16_t b5 = (uint16_t)((px >> 3) & 0x1FU);

          dptr[col] = (uint16_t)((r5 << 11) | (g6 << 5) | b5);
        }
      }
      pGC->ops->PutImage(pDraw, pGC, pDraw->depth, dst_rel_x, dst_rel_y, bw, bh,
                         0, ZPixmap, (char *)pack);
    }
  }

  FreeScratchGC(pGC);

  if (!v->xv_logged_first) {
    v->xv_logged_first = TRUE;
    xf86DrvMsg(pScrn->scrnIndex, X_INFO,
               "XVideo active: %ux%u -> %dx%d (depth=%u, boxes=%d, mode=%s)\n",
               w, h, (int)drw_w, (int)drw_h, (unsigned int)pDraw->depth, nbox,
               scaled_on_gpu ? "SGX543-PTLA-scale" : "NEON+EXA-1:1");
  }

  return Success;
}

static int VitaXvPutImage(ScrnInfoPtr pScrn, short src_x, short src_y,
                          short drw_x, short drw_y, short src_w, short src_h,
                          short drw_w, short drw_h, int id, unsigned char *buf,
                          short width, short height, Bool sync,
                          RegionPtr clipBoxes, void *data, DrawablePtr pDraw) {
  VitaPtr v = data;
  ScreenPtr pScreen = pScrn->pScreen;
  uint32_t w = (uint32_t)(width & ~1);
  uint32_t h = (uint32_t)(height & ~1);
  uint32_t stage_stride = (w * 4U + 63U) & ~63U;

  (void)sync;
  if (!pDraw || !buf || w < 2 || h < 2 || drw_w <= 0 || drw_h <= 0 ||
      src_w <= 0 || src_h <= 0)
    return Success;

  if (!vita_xv_ensure_bos(pScreen, v, w, h))
    return BadAlloc;

  if (id == FOURCC_NV12) {
    uint32_t pitch_y = ((uint32_t)width + 3U) & ~3U;

    vita_neon_yuv420_to_xrgb(buf, pitch_y, buf + pitch_y * (uint32_t)height,
                             NULL, pitch_y, TRUE, v->xv_bo.rgb_stage,
                             stage_stride, w, h);
  } else {
    uint32_t pitch_y = ((uint32_t)width + 3U) & ~3U;
    uint32_t pitch_uv = (((uint32_t)width / 2U) + 3U) & ~3U;
    const uint8_t *p1 = buf + pitch_y * (uint32_t)height;
    const uint8_t *p2 = p1 + pitch_uv * ((uint32_t)height / 2U);
    const uint8_t *u_plane = (id == FOURCC_YV12) ? p2 : p1;
    const uint8_t *v_plane = (id == FOURCC_YV12) ? p1 : p2;

    vita_neon_yuv420_to_xrgb(buf, pitch_y, u_plane, v_plane, pitch_uv, FALSE,
                             v->xv_bo.rgb_stage, stage_stride, w, h);
  }
  v->xv_bo.valid_frame = TRUE;

  return vita_xv_present_rgb(pScrn, src_x, src_y, drw_x, drw_y, src_w, src_h,
                             drw_w, drw_h, clipBoxes, v, pDraw);
}

static int VitaXvReputImage(ScrnInfoPtr pScrn, short src_x, short src_y,
                            short drw_x, short drw_y, short src_w, short src_h,
                            short drw_w, short drw_h, RegionPtr clipBoxes,
                            void *data, DrawablePtr pDraw) {
  VitaPtr v = data;

  return vita_xv_present_rgb(pScrn, src_x, src_y, drw_x, drw_y, src_w, src_h,
                             drw_w, drw_h, clipBoxes, v, pDraw);
}

static void VitaInitVideo(ScreenPtr pScreen) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
  VitaPtr v = VITAPTR(pScrn);
  XF86VideoAdaptorPtr adapt;

  adapt = xf86XVAllocateVideoAdaptorRec(pScrn);
  if (!adapt)
    return;

  adapt->type = XvWindowMask | XvInputMask | XvImageMask;
  adapt->flags = 0;
  adapt->name = "Vita SGX543 PTLA + NEON Hardware-Scaled Video Blitter";
  adapt->nEncodings = 1;
  adapt->pEncodings = VitaXvEncodings;
  adapt->nFormats = 4;
  adapt->pFormats = VitaXvFormats;
  adapt->nPorts = 1;
  adapt->pPortPrivates = xnfalloc(sizeof(DevUnion));
  adapt->pPortPrivates[0].ptr = v;
  adapt->nAttributes = 0;
  adapt->pAttributes = NULL;
  adapt->nImages = 3;
  adapt->pImages = VitaXvImages;

  adapt->StopVideo = VitaXvStopVideo;
  adapt->SetPortAttribute = VitaXvSetPortAttribute;
  adapt->GetPortAttribute = VitaXvGetPortAttribute;
  adapt->QueryBestSize = VitaXvQueryBestSize;
  adapt->PutImage = VitaXvPutImage;
  adapt->ReputImage = VitaXvReputImage;
  adapt->QueryImageAttributes = VitaXvQueryImageAttributes;

  if (xf86XVScreenInit(pScreen, &adapt, 1)) {
    v->xv_adaptor = adapt;
    xf86DrvMsg(pScrn->scrnIndex, X_INFO,
               "SGX543 PTLA + NEON XVideo hardware-scaled blitter enabled "
               "(I420, YV12, NV12)\n");
  } else {
    free(adapt->pPortPrivates);
    xf86XVFreeVideoAdaptorRec(adapt);
  }
}

/* -------------------------------------------------------------------------- */
/* DRM/KMS Discovery, Modesetting & Screen Lifecycle                          */
/* -------------------------------------------------------------------------- */

static uint32_t vita_discover_overlay_plane(int fd) {
  struct vita_drm_set_client_cap cap = {DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1};
  struct vita_drm_mode_get_plane_res pres;
  uint32_t plane_ids[16] = {0};
  uint32_t i;

  vita_ioctl(fd, VITA_DRM_IOCTL_SET_CLIENT_CAP, &cap);
  memset(&pres, 0, sizeof(pres));
  pres.count_planes = 16;
  pres.plane_id_ptr = (uintptr_t)plane_ids;
  if (vita_ioctl(fd, VITA_DRM_IOCTL_GETPLANERES, &pres) < 0)
    return 0;

  for (i = 0; i < pres.count_planes && i < 16; i++) {
    struct vita_drm_mode_get_plane gp;
    uint32_t fmts[32] = {0};
    uint32_t j;

    memset(&gp, 0, sizeof(gp));
    gp.plane_id = plane_ids[i];
    gp.count_format_types = 32;
    gp.format_type_ptr = (uintptr_t)fmts;
    if (vita_ioctl(fd, VITA_DRM_IOCTL_GETPLANE, &gp) < 0)
      continue;
    for (j = 0; j < gp.count_format_types && j < 32; j++) {
      if (fmts[j] == VITA_DRM_FORMAT_YUV420 || fmts[j] == VITA_DRM_FORMAT_NV12)
        return plane_ids[i];
    }
  }
  return 0;
}

static Bool VitaSetKmsMode(ScrnInfoPtr pScrn) {
  VitaPtr v = VITAPTR(pScrn);
  struct vita_drm_mode_crtc set_crtc;

  if (!v->server_fd)
    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_SET_MASTER, 0);

  memset(&set_crtc, 0, sizeof(set_crtc));
  set_crtc.crtc_id = v->crtc_id;
  set_crtc.fb_id = v->scanout_fb_id;
  set_crtc.set_connectors_ptr = (uintptr_t)&v->conn_id;
  set_crtc.count_connectors = 1;
  set_crtc.mode = v->kmode;
  set_crtc.mode_valid = 1;
  if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_SETCRTC, &set_crtc) < 0) {
    xf86DrvMsg(pScrn->scrnIndex, X_ERROR, "DRM_IOCTL_MODE_SETCRTC failed: %s\n",
               strerror(errno));
    return FALSE;
  }
  return TRUE;
}

static void VitaRestoreConsole(ScrnInfoPtr pScrn) {
  VitaPtr v = VITAPTR(pScrn);

  if (!v || v->drm_fd < 0)
    return;

  VitaXvStopVideo(pScrn, v, FALSE);

  if (v->saved_crtc.mode_valid && v->saved_crtc.fb_id) {
    v->saved_crtc.set_connectors_ptr = (uintptr_t)&v->conn_id;
    v->saved_crtc.count_connectors = 1;
    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_SETCRTC, &v->saved_crtc);
  }
  if (!v->server_fd)
    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_DROP_MASTER, 0);
}

static void vita_cursor_disable_plane(VitaPtr v) {
  struct vita_drm_mode_set_plane sp;

  if (!v->ovl_plane_id || v->drm_fd < 0)
    return;
  memset(&sp, 0, sizeof(sp));
  sp.plane_id = v->ovl_plane_id;
  vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_SETPLANE, &sp);
}

static void vita_cursor_upload_shifted(VitaPtr v, int shift_x, int shift_y) {
  uint32_t stride_px = v->cursor_pitch / 4U;
  int sy, sx;

  if (!v->cursor_map)
    return;
  memset(v->cursor_map, 0, (size_t)v->cursor_pitch * 64U);
  for (sy = 0; sy < 64; sy++) {
    int dy = sy + shift_y;

    if (dy < 0 || dy >= 64)
      continue;
    for (sx = 0; sx < 64; sx++) {
      int dx = sx + shift_x;

      if (dx < 0 || dx >= 64)
        continue;
      v->cursor_map[(uint32_t)dy * stride_px + (uint32_t)dx] =
          v->cursor_src[sy * 64 + sx];
    }
  }
  v->cursor_shift_x = shift_x;
  v->cursor_shift_y = shift_y;
  v->cursor_dirty = FALSE;
}

static void vita_cursor_commit(ScrnInfoPtr pScrn) {
  VitaPtr v = VITAPTR(pScrn);
  struct vita_drm_mode_set_plane sp;
  int max_x = pScrn->virtualX > 64 ? pScrn->virtualX - 64 : 0;
  int max_y = pScrn->virtualY > 64 ? pScrn->virtualY - 64 : 0;
  int px, py, shift_x, shift_y;

  if (!v->cursor_visible || !v->cursor_fb_id || !v->ovl_plane_id ||
      !pScrn->vtSema)
    return;

  px = v->cursor_x;
  py = v->cursor_y;
  if (px < 0)
    px = 0;
  if (px > max_x)
    px = max_x;
  if (py < 0)
    py = 0;
  if (py > max_y)
    py = max_y;

  shift_x = v->cursor_x - px;
  shift_y = v->cursor_y - py;
  if (v->cursor_dirty || shift_x != v->cursor_shift_x ||
      shift_y != v->cursor_shift_y)
    vita_cursor_upload_shifted(v, shift_x, shift_y);

  memset(&sp, 0, sizeof(sp));
  sp.plane_id = v->ovl_plane_id;
  sp.crtc_id = v->crtc_id;
  sp.fb_id = v->cursor_fb_id;
  sp.crtc_x = px;
  sp.crtc_y = py;
  sp.crtc_w = 64;
  sp.crtc_h = 64;
  sp.src_x = 0;
  sp.src_y = 0;
  sp.src_w = 64U << 16;
  sp.src_h = 64U << 16;
  vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_SETPLANE, &sp);
}

static Bool VitaUseHWCursorARGB(ScreenPtr pScreen, CursorPtr pCursor) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
  VitaPtr v = VITAPTR(pScrn);

  return (v->cursor_fb_id && pCursor && pCursor->bits &&
          pCursor->bits->width <= 64 && pCursor->bits->height <= 64);
}

static void VitaLoadCursorARGB(ScrnInfoPtr pScrn, CursorPtr pCursor) {
  VitaPtr v = VITAPTR(pScrn);
  int w, h, y, x;

  if (!pCursor || !pCursor->bits || !pCursor->bits->argb)
    return;
  w = pCursor->bits->width;
  h = pCursor->bits->height;
  if (w > 64)
    w = 64;
  if (h > 64)
    h = 64;
  memset(v->cursor_src, 0, sizeof(v->cursor_src));
  for (y = 0; y < h; y++) {
    for (x = 0; x < w; x++) {
      v->cursor_src[y * 64 + x] =
          pCursor->bits->argb[y * pCursor->bits->width + x];
    }
  }
  v->cursor_img_valid = 0;
  v->cursor_dirty = TRUE;
  vita_cursor_commit(pScrn);
}

static Bool VitaUseHWCursor(ScreenPtr pScreen, CursorPtr pCursor) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
  VitaPtr v = VITAPTR(pScrn);

  return (v->cursor_fb_id && pCursor && pCursor->bits &&
          pCursor->bits->width <= 64 && pCursor->bits->height <= 64);
}

static void vita_cursor_render_2color(VitaPtr v, uint32_t bg, uint32_t fg) {
  const uint8_t *src = v->cursor_img_bits;
  const uint8_t *mask = v->cursor_img_bits + 512;
  int y, x;

  for (y = 0; y < 64; y++) {
    for (x = 0; x < 64; x++) {
      int byte_idx = y * 8 + (x >> 3);
      uint8_t bit = (uint8_t)(1U << (x & 7));

      if ((mask[byte_idx] & bit) == 0U)
        v->cursor_src[y * 64 + x] = 0x00000000U;
      else if (src[byte_idx] & bit)
        v->cursor_src[y * 64 + x] = 0xFF000000U | (fg & 0x00FFFFFFU);
      else
        v->cursor_src[y * 64 + x] = 0xFF000000U | (bg & 0x00FFFFFFU);
    }
  }
}

static void VitaLoadCursorImage(ScrnInfoPtr pScrn, unsigned char *bits) {
  VitaPtr v = VITAPTR(pScrn);

  if (!bits)
    return;
  memcpy(v->cursor_img_bits, bits, sizeof(v->cursor_img_bits));
  v->cursor_img_valid = 1;
  vita_cursor_render_2color(v, 0x000000U, 0xFFFFFFU);
  v->cursor_dirty = TRUE;
  vita_cursor_commit(pScrn);
}

static void VitaSetCursorColors(ScrnInfoPtr pScrn, int bg, int fg) {
  VitaPtr v = VITAPTR(pScrn);

  if (!v->cursor_img_valid)
    return;
  vita_cursor_render_2color(v, (uint32_t)bg, (uint32_t)fg);
  v->cursor_dirty = TRUE;
  vita_cursor_commit(pScrn);
}

static void VitaSetCursorPosition(ScrnInfoPtr pScrn, int x, int y) {
  VitaPtr v = VITAPTR(pScrn);

  v->cursor_x = x;
  v->cursor_y = y;
  vita_cursor_commit(pScrn);
}

static void VitaShowCursor(ScrnInfoPtr pScrn) {
  VitaPtr v = VITAPTR(pScrn);

  v->cursor_visible = TRUE;
  vita_cursor_commit(pScrn);
}

static void VitaHideCursor(ScrnInfoPtr pScrn) {
  VitaPtr v = VITAPTR(pScrn);

  v->cursor_visible = FALSE;
  vita_cursor_disable_plane(v);
}

static void VitaInitCursor(ScreenPtr pScreen) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
  VitaPtr v = VITAPTR(pScrn);
  struct vita_drm_mode_create_dumb creq;
  struct vita_drm_mode_fb_cmd2 fb2;
  struct vita_drm_mode_map_dumb mreq;
  xf86CursorInfoPtr c;

  if (v->sw_cursor || !v->ovl_plane_id)
    return;

  xf86LoadSubModule(pScrn, "ramdac");

  memset(&creq, 0, sizeof(creq));
  creq.width = 64;
  creq.height = 64;
  creq.bpp = 32;
  if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_CREATE_DUMB, &creq) < 0)
    return;
  v->cursor_handle = creq.handle;
  v->cursor_pitch = creq.pitch;
  v->cursor_size = creq.size;

  memset(&fb2, 0, sizeof(fb2));
  fb2.width = 64;
  fb2.height = 64;
  fb2.pixel_format = 0x34325241U; /* DRM_FORMAT_ARGB8888 */
  fb2.handles[0] = v->cursor_handle;
  fb2.pitches[0] = v->cursor_pitch;
  if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_ADDFB2, &fb2) < 0) {
    struct vita_drm_mode_destroy_dumb dreq = {v->cursor_handle};

    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_DESTROY_DUMB, &dreq);
    v->cursor_handle = 0;
    return;
  }
  v->cursor_fb_id = fb2.fb_id;

  memset(&mreq, 0, sizeof(mreq));
  mreq.handle = v->cursor_handle;
  if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_MAP_DUMB, &mreq) < 0) {
    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_RMFB, &v->cursor_fb_id);
    v->cursor_fb_id = 0;
    return;
  }
  v->cursor_map = mmap(NULL, (size_t)v->cursor_size, PROT_READ | PROT_WRITE,
                       MAP_SHARED, v->drm_fd, (off_t)mreq.offset);
  if (v->cursor_map == MAP_FAILED) {
    v->cursor_map = NULL;
    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_RMFB, &v->cursor_fb_id);
    v->cursor_fb_id = 0;
    return;
  }
  memset(v->cursor_map, 0, (size_t)v->cursor_size);

  c = xf86CreateCursorInfoRec();
  if (!c)
    return;
  c->MaxWidth = 64;
  c->MaxHeight = 64;
  c->Flags = HARDWARE_CURSOR_TRUECOLOR_AT_8BPP |
             HARDWARE_CURSOR_UPDATE_UNHIDDEN |
             HARDWARE_CURSOR_SOURCE_MASK_NOT_INTERLEAVED |
             HARDWARE_CURSOR_ARGB;
  c->SetCursorColors = VitaSetCursorColors;
  c->SetCursorPosition = VitaSetCursorPosition;
  c->LoadCursorImage = VitaLoadCursorImage;
  c->HideCursor = VitaHideCursor;
  c->ShowCursor = VitaShowCursor;
  c->UseHWCursor = VitaUseHWCursor;
  c->UseHWCursorARGB = VitaUseHWCursorARGB;
  c->LoadCursorARGB = VitaLoadCursorARGB;

  if (!xf86InitCursor(pScreen, c)) {
    xf86DestroyCursorInfoRec(c);
    return;
  }
  v->cursor_info = c;
  xf86DrvMsg(pScrn->scrnIndex, X_INFO,
             "IFTU Plane B hardware cursor initialized (plane=%u, 64x64 ARGB8888, lock-free async)\n",
             v->ovl_plane_id);
}

static void VitaCloseCursor(ScrnInfoPtr pScrn) {
  VitaPtr v = VITAPTR(pScrn);

  vita_cursor_disable_plane(v);
  if (v->cursor_info) {
    xf86DestroyCursorInfoRec(v->cursor_info);
    v->cursor_info = NULL;
  }
  if (v->cursor_map) {
    munmap(v->cursor_map, (size_t)v->cursor_size);
    v->cursor_map = NULL;
  }
  if (v->cursor_fb_id) {
    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_RMFB, &v->cursor_fb_id);
    v->cursor_fb_id = 0;
  }
  if (v->cursor_handle) {
    struct vita_drm_mode_destroy_dumb dreq = {v->cursor_handle};

    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_DESTROY_DUMB, &dreq);
    v->cursor_handle = 0;
  }
}

static Bool VitaEnterVT(ScrnInfoPtr pScrn) {
  VitaPtr v = VITAPTR(pScrn);

  if (!VitaSetKmsMode(pScrn))
    return FALSE;
  if (v->cursor_visible)
    vita_cursor_commit(pScrn);
  return TRUE;
}

static void VitaLeaveVT(ScrnInfoPtr pScrn) {
  VitaPtr v = VITAPTR(pScrn);

  vita_cursor_disable_plane(v);
  VitaRestoreConsole(pScrn);
}

static Bool VitaSwitchMode(ScrnInfoPtr pScrn, DisplayModePtr mode) {
  (void)mode;
  return VitaSetKmsMode(pScrn);
}

static void VitaAdjustFrame(ScrnInfoPtr pScrn, int x, int y) {
  (void)pScrn;
  (void)x;
  (void)y;
}

static ModeStatus VitaValidMode(ScrnInfoPtr pScrn, DisplayModePtr mode,
                                Bool verbose, int flags) {
  VitaPtr v = VITAPTR(pScrn);

  (void)verbose;
  (void)flags;
  if (mode->HDisplay != (int)v->kmode.hdisplay ||
      mode->VDisplay != (int)v->kmode.vdisplay)
    return MODE_BAD;
  return MODE_OK;
}

static Bool VitaSaveScreen(ScreenPtr pScreen, int mode) {
  (void)pScreen;
  (void)mode;
  return TRUE;
}

static void VitaDPMSSet(ScrnInfoPtr pScrn, int mode, int flags) {
  (void)pScrn;
  (void)mode;
  (void)flags;
}

static void VitaLoadPalette(ScrnInfoPtr pScrn, int numColors, int *indices,
                            LOCO *colors, VisualPtr pVisual) {
  (void)pScrn;
  (void)numColors;
  (void)indices;
  (void)colors;
  (void)pVisual;
}

static void vita_present_close_slot(VitaPtr v, struct vita_present_client *cl,
                                    int idx) {
  if (cl->bufs[idx].gem_handle) {
    struct vita_drm_gem_close creq = {cl->bufs[idx].gem_handle, 0};

    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_GEM_CLOSE, &creq);
    memset(&cl->bufs[idx], 0, sizeof(cl->bufs[idx]));
  }
}

static void vita_present_drop_client(VitaPtr v, struct vita_present_client *cl) {
  int i;

  if (cl->fd >= 0) {
    RemoveNotifyFd(cl->fd);
    close(cl->fd);
    cl->fd = -1;
  }
  for (i = 0; i < VITA_X11_MAX_BUFS; i++)
    vita_present_close_slot(v, cl, i);
}

static void VitaPresentClientCb(int fd, int xevents, void *data) {
  ScreenPtr pScreen = (ScreenPtr)data;
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
  VitaPtr v = VITAPTR(pScrn);
  struct vita_present_client *cl = NULL;
  int i;

  (void)xevents;
  for (i = 0; i < VITA_X11_MAX_CLIENTS; i++) {
    if (v->present_clients[i].fd == fd) {
      cl = &v->present_clients[i];
      break;
    }
  }
  if (!cl) {
    RemoveNotifyFd(fd);
    close(fd);
    return;
  }

  for (;;) {
    struct vita_x11_req req;
    struct vita_x11_rep rep;
    struct msghdr msg;
    struct iovec iov;
    char cbuf[CMSG_SPACE(sizeof(int))];
    struct cmsghdr *cmsg;
    int recv_fd = -1;
    ssize_t n;

    memset(&msg, 0, sizeof(msg));
    iov.iov_base = &req;
    iov.iov_len = sizeof(req);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cbuf;
    msg.msg_controllen = sizeof(cbuf);

    n = recvmsg(fd, &msg, 0);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
      break;
    if (n <= 0 || (size_t)n != sizeof(req)) {
      for (cmsg = CMSG_FIRSTHDR(&msg); cmsg; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
        if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS) {
          memcpy(&recv_fd, CMSG_DATA(cmsg), sizeof(int));
          if (recv_fd >= 0)
            close(recv_fd);
        }
      }
      vita_present_drop_client(v, cl);
      return;
    }

    for (cmsg = CMSG_FIRSTHDR(&msg); cmsg; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
      if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS) {
        memcpy(&recv_fd, CMSG_DATA(cmsg), sizeof(int));
        break;
      }
    }

    memset(&rep, 0, sizeof(rep));
    rep.status = (uint32_t)-1;
    rep.seq = req.seq;

    if (req.op == VITA_X11_OP_REGISTER) {
      if (recv_fd >= 0 && req.buf_id < VITA_X11_MAX_BUFS && req.width > 0 &&
          req.height > 0 && req.stride >= req.width * 2U) {
        struct vita_drm_prime_handle pimp;

        memset(&pimp, 0, sizeof(pimp));
        pimp.fd = recv_fd;
        if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_PRIME_FD_TO_HANDLE, &pimp) == 0) {
          vita_present_close_slot(v, cl, (int)req.buf_id);
          cl->bufs[req.buf_id].gem_handle = pimp.handle;
          cl->bufs[req.buf_id].width = req.width;
          cl->bufs[req.buf_id].height = req.height;
          cl->bufs[req.buf_id].stride = req.stride;
          cl->bufs[req.buf_id].fmt = req.fmt;
          rep.status = 0;
        } else {
          xf86DrvMsg(pScrn->scrnIndex, X_WARNING,
                     "PRIME_FD_TO_HANDLE failed: %s\n", strerror(errno));
        }
      }
      if (recv_fd >= 0)
        close(recv_fd);
    } else if (req.op == VITA_X11_OP_UNREG) {
      if (recv_fd >= 0)
        close(recv_fd);
      if (req.buf_id < VITA_X11_MAX_BUFS) {
        vita_present_close_slot(v, cl, (int)req.buf_id);
        rep.status = 0;
      }
    } else if (req.op == VITA_X11_OP_PRESENT) {
      static int present_warn_cnt = 0;
      WindowPtr pWin = NULL;

      if (recv_fd >= 0)
        close(recv_fd);
      if (req.buf_id < VITA_X11_MAX_BUFS &&
          dixLookupWindow(&pWin, (XID)req.win_id, serverClient, DixWriteAccess) ==
              Success &&
          pWin) {
        struct vita_present_buf *buf = &cl->bufs[req.buf_id];

        rep.win_w = pWin->drawable.width;
        rep.win_h = pWin->drawable.height;
        rep.status = 0;

        if (!pScrn->vtSema) {
          rep.status = 16U;
          rep.dbg_px = ((uint32_t)pWin->viewable) |
                       ((uint32_t)pWin->mapped << 1) |
                       ((uint32_t)pWin->realized << 2);
          if (present_warn_cnt < 5) {
            present_warn_cnt++;
            xf86DrvMsg(pScrn->scrnIndex, X_WARNING,
                       "PRIME present skipped: vtSema=0 win=0x%x flags=0x%x\n",
                       req.win_id, rep.dbg_px);
          }
        } else if (!pWin->viewable) {
          rep.status = 15U;
          rep.dbg_px = ((uint32_t)pWin->viewable) |
                       ((uint32_t)pWin->mapped << 1) |
                       ((uint32_t)pWin->realized << 2) |
                       ((uint32_t)pScrn->vtSema << 3);
          if (present_warn_cnt < 5) {
            present_warn_cnt++;
            xf86DrvMsg(pScrn->scrnIndex, X_WARNING,
                       "PRIME present skipped: !viewable win=0x%x flags=0x%x\n",
                       req.win_id, rep.dbg_px);
          }
        } else if (!v->gpu_online || !buf->gem_handle) {
          rep.status = 13U;
        } else {
          int bw = (int)((buf->width < rep.win_w) ? buf->width : rep.win_w);
          int bh = (int)((buf->height < rep.win_h) ? buf->height : rep.win_h);

          if (bw > pScreen->width)
            bw = pScreen->width;
          if (bh > pScreen->height)
            bh = pScreen->height;

          if (bw <= 0 || bh <= 0) {
            rep.status = 14U;
          } else {
            PixmapPtr pScreenPix = pScreen->GetScreenPixmap(pScreen);
            PixmapPtr pWinPix = pScreen->GetWindowPixmap(pWin);
            Bool is_scr = (!pWinPix || pWinPix == pScreenPix);
            unsigned long dst_off = 0UL, dst_pitch = 0UL;
            uint32_t dst_fmt = 0xFFFFFFFFU;
            int pix_x = 0, pix_y = 0;
            Bool dst_ok = FALSE;
            RegionPtr reg = &pWin->clipList;
            int nbox = 0;
            int blitted = 0;
            int blit_err = 0;
            int last_dx = 0, last_dy = 0, last_sw = 0, last_sh = 0;
            int dmg_x1 = 0, dmg_y1 = 0, dmg_x2 = 0, dmg_y2 = 0;

            if (is_scr) {
              dst_off = 0UL;
              dst_pitch = (unsigned long)v->scanout_pitch;
              dst_fmt = vita_bpp_to_ptla_fmt(pScrn->bitsPerPixel);
              if (dst_fmt == 0xFFFFFFFFU)
                dst_fmt = VITA_PTLA_FMT_ARGB8888;
              pix_x = 0;
              pix_y = 0;
              dst_ok = TRUE;
            } else if (v->exa) {
              if (!exaDrawableIsOffscreen(&pWinPix->drawable))
                exaMoveInPixmap(pWinPix);
              if (exaDrawableIsOffscreen(&pWinPix->drawable)) {
                dst_off = exaGetPixmapOffset(pWinPix);
                dst_pitch = exaGetPixmapPitch(pWinPix);
                dst_fmt = vita_bpp_to_ptla_fmt(pWinPix->drawable.bitsPerPixel);
                pix_x = pWinPix->screen_x;
                pix_y = pWinPix->screen_y;
                dst_ok = (dst_fmt != 0xFFFFFFFFU);
              }
            }

            if (!RegionNotEmpty(reg) && RegionNotEmpty(&pWin->borderClip))
              reg = &pWin->borderClip;

            if (dst_ok && RegionNotEmpty(reg)) {
              BoxPtr pbox = RegionRects(reg);
              int bi;

              nbox = RegionNumRects(reg);
              for (bi = 0; bi < nbox; bi++) {
                int bx1 = (pbox[bi].x1 > pWin->drawable.x) ? pbox[bi].x1
                                                           : pWin->drawable.x;
                int by1 = (pbox[bi].y1 > pWin->drawable.y) ? pbox[bi].y1
                                                           : pWin->drawable.y;
                int bx2 = (pbox[bi].x2 < pWin->drawable.x + bw)
                              ? pbox[bi].x2
                              : (pWin->drawable.x + bw);
                int by2 = (pbox[bi].y2 < pWin->drawable.y + bh)
                              ? pbox[bi].y2
                              : (pWin->drawable.y + bh);
                int sw, sh, sx, sy, dx, dy;

                if (bx1 < 0)
                  bx1 = 0;
                if (by1 < 0)
                  by1 = 0;
                if (bx2 > pScreen->width)
                  bx2 = pScreen->width;
                if (by2 > pScreen->height)
                  by2 = pScreen->height;
                sw = bx2 - bx1;
                sh = by2 - by1;
                sx = bx1 - pWin->drawable.x;
                sy = by1 - pWin->drawable.y;
                dx = bx1 - pix_x;
                dy = by1 - pix_y;
                if (sw > 0 && sh > 0 && sx >= 0 && sy >= 0 && dx >= 0 &&
                    dy >= 0 && (uint32_t)(sx + sw) <= buf->width &&
                    (uint32_t)(sy + sh) <= buf->height) {
                  struct drm_vita_ptla_blit blit;

                  memset(&blit, 0, sizeof(blit));
                  blit.src_handle = buf->gem_handle;
                  blit.src_offset = 0;
                  blit.src_stride = buf->stride;
                  blit.src_fmt = buf->fmt;
                  blit.dst_handle = v->vram_handle;
                  blit.dst_offset = (uint32_t)dst_off;
                  blit.dst_stride = (uint32_t)dst_pitch;
                  blit.dst_fmt = dst_fmt;
                  blit.sx = (uint32_t)sx;
                  blit.sy = (uint32_t)sy;
                  blit.sw = (uint32_t)sw;
                  blit.sh = (uint32_t)sh;
                  blit.dx = (uint32_t)dx;
                  blit.dy = (uint32_t)dy;
                  blit.dw = (uint32_t)sw;
                  blit.dh = (uint32_t)sh;
                  if (vita_ioctl(v->drm_fd, DRM_IOCTL_VITA_PTLA_BLIT, &blit) == 0) {
                    if (blitted == 0) {
                      dmg_x1 = bx1;
                      dmg_y1 = by1;
                      dmg_x2 = bx2;
                      dmg_y2 = by2;
                    } else {
                      if (bx1 < dmg_x1) dmg_x1 = bx1;
                      if (by1 < dmg_y1) dmg_y1 = by1;
                      if (bx2 > dmg_x2) dmg_x2 = bx2;
                      if (by2 > dmg_y2) dmg_y2 = by2;
                    }
                    blitted++;
                    last_dx = dx;
                    last_dy = dy;
                    last_sw = sw;
                    last_sh = sh;
                  } else {
                    blit_err = errno;
                  }
                }
              }
            }

            if (blitted > 0) {
              if (!is_scr) {
                BoxRec dbox = {(short)dmg_x1, (short)dmg_y1,
                               (short)dmg_x2, (short)dmg_y2};
                RegionRec dreg;

                RegionInit(&dreg, &dbox, 1);
                DamageRegionAppend(&pWin->drawable, &dreg);
                DamageRegionProcessPending(&pWin->drawable);
                RegionUninit(&dreg);
              }
              rep.dbg_xy = ((uint32_t)last_dx & 0x7FFFU) |
                           (((uint32_t)last_dy & 0x7FFFU) << 16) |
                           (is_scr ? 0x80000000U : 0U);
              if (v->vram_map && dst_pitch >= 4UL) {
                size_t px_off = dst_off +
                                (size_t)(last_dy + last_sh / 2) * dst_pitch +
                                (size_t)(last_dx + last_sw / 2) * 4U;
                if (px_off + 4U <= (size_t)v->vram_size) {
                  __sync_synchronize();
                  rep.dbg_px =
                      *(volatile uint32_t *)((const uint8_t *)v->vram_map +
                                             px_off);
                }
              }
            } else {
              rep.status = blit_err
                               ? (1000U + (uint32_t)blit_err)
                               : (!dst_ok ? 10U
                                          : (!RegionNotEmpty(reg) ? 11U : 12U));
              if (present_warn_cnt < 5) {
                present_warn_cnt++;
                xf86DrvMsg(
                    pScrn->scrnIndex, X_WARNING,
                    "PRIME present skipped/failed: status=%u err=%d "
                    "win=0x%x(%d,%d %ux%u) is_scr=%d nbox=%d "
                    "src=(h=%u %ux%u st=%u fmt=%u) "
                    "dst=(off=%lu pitch=%lu fmt=%u) ext=(%d,%d,%d,%d)\n",
                    rep.status, blit_err, req.win_id, pWin->drawable.x,
                    pWin->drawable.y, pWin->drawable.width,
                    pWin->drawable.height,
                    (!pWinPix || pWinPix == pScreenPix) ? 1 : 0, nbox,
                    buf->gem_handle, buf->width, buf->height, buf->stride,
                    buf->fmt, dst_off, dst_pitch, dst_fmt,
                    reg->extents.x1, reg->extents.y1, reg->extents.x2,
                    reg->extents.y2);
              }
            }
          }
        }
      } else if (present_warn_cnt < 5) {
        present_warn_cnt++;
        xf86DrvMsg(pScrn->scrnIndex, X_WARNING,
                   "PRIME present dixLookupWindow failed: win=0x%x buf=%u\n",
                   req.win_id, req.buf_id);
      }
    } else if (recv_fd >= 0) {
      close(recv_fd);
    }

    send(fd, &rep, sizeof(rep), MSG_NOSIGNAL);
  }
}

static void VitaPresentListenCb(int fd, int xevents, void *data) {
  ScreenPtr pScreen = (ScreenPtr)data;
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
  VitaPtr v = VITAPTR(pScrn);

  (void)xevents;
  for (;;) {
    int cfd = accept(fd, NULL, NULL);
    int i, fl;

    if (cfd < 0)
      break;
    fl = fcntl(cfd, F_GETFL, 0);
    if (fl >= 0)
      fcntl(cfd, F_SETFL, fl | O_NONBLOCK);
    fcntl(cfd, F_SETFD, FD_CLOEXEC);

    for (i = 0; i < VITA_X11_MAX_CLIENTS; i++) {
      if (v->present_clients[i].fd < 0) {
        memset(&v->present_clients[i], 0, sizeof(v->present_clients[i]));
        v->present_clients[i].fd = cfd;
        SetNotifyFd(cfd, VitaPresentClientCb, X_NOTIFY_READ, pScreen);
        break;
      }
    }
    if (i == VITA_X11_MAX_CLIENTS)
      close(cfd);
  }
}

static void VitaInitPresent(ScreenPtr pScreen) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
  VitaPtr v = VITAPTR(pScrn);
  struct sockaddr_un sa;
  int i, lfd, fl;

  v->present_listen_fd = -1;
  for (i = 0; i < VITA_X11_MAX_CLIENTS; i++) {
    memset(&v->present_clients[i], 0, sizeof(v->present_clients[i]));
    v->present_clients[i].fd = -1;
  }

  lfd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (lfd < 0)
    return;
  fl = fcntl(lfd, F_GETFL, 0);
  if (fl >= 0)
    fcntl(lfd, F_SETFL, fl | O_NONBLOCK);
  fcntl(lfd, F_SETFD, FD_CLOEXEC);

  unlink(VITA_X11_PRESENT_SOCK);
  memset(&sa, 0, sizeof(sa));
  sa.sun_family = AF_UNIX;
  snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", VITA_X11_PRESENT_SOCK);
  if (bind(lfd, (struct sockaddr *)&sa, sizeof(sa)) < 0 || listen(lfd, 8) < 0) {
    xf86DrvMsg(pScrn->scrnIndex, X_WARNING,
               "Zero-copy PRIME X11 present socket bind/listen failed: %s\n",
               strerror(errno));
    close(lfd);
    return;
  }
  chmod(VITA_X11_PRESENT_SOCK, 0666);
  v->present_listen_fd = lfd;
  SetNotifyFd(lfd, VitaPresentListenCb, X_NOTIFY_READ, pScreen);
  xf86DrvMsg(pScrn->scrnIndex, X_INFO,
             "Zero-copy PRIME X11 present socket active: %s\n",
             VITA_X11_PRESENT_SOCK);
}

static void VitaClosePresent(ScreenPtr pScreen) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
  VitaPtr v = VITAPTR(pScrn);
  int i;

  for (i = 0; i < VITA_X11_MAX_CLIENTS; i++) {
    if (v->present_clients[i].fd >= 0)
      vita_present_drop_client(v, &v->present_clients[i]);
  }
  if (v->present_listen_fd >= 0) {
    RemoveNotifyFd(v->present_listen_fd);
    close(v->present_listen_fd);
    v->present_listen_fd = -1;
    unlink(VITA_X11_PRESENT_SOCK);
  }
}

static Bool VitaCloseScreen(ScreenPtr pScreen) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
  VitaPtr v = VITAPTR(pScrn);

  VitaClosePresent(pScreen);
  VitaCloseCursor(pScrn);
  VitaXvStopVideo(pScrn, v, TRUE);

  if (v->exa) {
    exaDriverFini(pScreen);
    free(v->exa);
    v->exa = NULL;
  }

  if (pScrn->vtSema)
    VitaRestoreConsole(pScrn);

  if (v->vram_map) {
    munmap(v->vram_map, (size_t)v->vram_size);
    v->vram_map = NULL;
  }
  if (v->scanout_fb_id) {
    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_RMFB, &v->scanout_fb_id);
    v->scanout_fb_id = 0;
  }
  if (v->vram_handle) {
    struct vita_drm_mode_destroy_dumb dreq = {v->vram_handle};

    vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_DESTROY_DUMB, &dreq);
    v->vram_handle = 0;
  }
  if (v->xv_adaptor) {
    free(v->xv_adaptor->pPortPrivates);
    xf86XVFreeVideoAdaptorRec(v->xv_adaptor);
    v->xv_adaptor = NULL;
  }

  pScrn->vtSema = FALSE;
  pScreen->CloseScreen = v->CloseScreen;
  return (*pScreen->CloseScreen)(pScreen);
}

static void VitaFreeScreen(ScrnInfoPtr pScrn) {
  VitaPtr v;

  if (!pScrn || !pScrn->driverPrivate)
    return;
  v = VITAPTR(pScrn);
  if (v->drm_fd >= 0 && !v->server_fd)
    close(v->drm_fd);
  free(v->Options);
  free(v);
  pScrn->driverPrivate = NULL;
}

static Bool VitaPreInit(ScrnInfoPtr pScrn, int flags) {
  VitaPtr v;
  EntityInfoPtr pEnt;
  rgb defaultWeight = {0, 0, 0};
  Gamma zeros = {0.0, 0.0, 0.0};
  const char *devpath = NULL;
  uint32_t conn_ids[8] = {0}, crtc_ids[8] = {0}, enc_ids[4] = {0};
  struct vita_drm_mode_card_res res;
  struct vita_drm_mode_get_connector conn;
  struct vita_drm_mode_modeinfo modes[8];
  DisplayModePtr mode;

  if (flags & PROBE_DETECT)
    return FALSE;

  if (pScrn->numEntities != 1)
    return FALSE;

  if (!pScrn->driverPrivate) {
    pScrn->driverPrivate = xnfcalloc(1, sizeof(VitaRec));
    VITAPTR(pScrn)->drm_fd = -1;
  }
  v = VITAPTR(pScrn);

  pEnt = xf86GetEntityInfo(pScrn->entityList[0]);
  pScrn->monitor = pScrn->confScreen->monitor;
  pScrn->progClock = TRUE;
  pScrn->rgbBits = 8;
  pScrn->chipset = "sgx543-iftu";

  if (!xf86SetDepthBpp(pScrn, 24, 32, 32, Support32bppFb))
    return FALSE;
  xf86PrintDepthBpp(pScrn);

  if (!xf86SetWeight(pScrn, defaultWeight, defaultWeight))
    return FALSE;
  if (!xf86SetDefaultVisual(pScrn, TrueColor))
    return FALSE;

  xf86CollectOptions(pScrn, NULL);
  v->Options = malloc(sizeof(VitaOptions));
  if (!v->Options)
    return FALSE;
  memcpy(v->Options, VitaOptions, sizeof(VitaOptions));
  xf86ProcessOptions(pScrn->scrnIndex, pScrn->options, v->Options);

  v->no_accel = xf86ReturnOptValBool(v->Options, OPTION_NO_ACCEL, FALSE);
  v->sw_cursor = xf86ReturnOptValBool(v->Options, OPTION_SW_CURSOR, FALSE);
  devpath = xf86GetOptValString(v->Options, OPTION_DRI_DEV);

#ifdef XSERVER_PLATFORM_BUS
  if (v->drm_fd < 0 && pEnt->location.type == BUS_PLATFORM &&
      pEnt->location.id.plat) {
    int sfd = xf86_get_platform_device_int_attrib(pEnt->location.id.plat,
                                                  ODEV_ATTRIB_FD, -1);
    if (sfd >= 0) {
      v->drm_fd = sfd;
      v->server_fd = TRUE;
    } else if (!devpath) {
      devpath = xf86_get_platform_device_attrib(pEnt->location.id.plat,
                                                ODEV_ATTRIB_PATH);
    }
  }
#endif
  free(pEnt);

  if (v->drm_fd < 0) {
    if (!devpath)
      devpath = "/dev/dri/card0";
    v->drm_fd = open(devpath, O_RDWR | O_CLOEXEC);
    if (v->drm_fd < 0) {
      xf86DrvMsg(pScrn->scrnIndex, X_ERROR, "Failed to open %s: %s\n", devpath,
                 strerror(errno));
      return FALSE;
    }
  }

  memset(&res, 0, sizeof(res));
  res.count_connectors = 8;
  res.connector_id_ptr = (uintptr_t)conn_ids;
  res.count_crtcs = 8;
  res.crtc_id_ptr = (uintptr_t)crtc_ids;
  if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_GETRESOURCES, &res) < 0 ||
      res.count_connectors == 0 || res.count_crtcs == 0) {
    xf86DrvMsg(pScrn->scrnIndex, X_ERROR, "DRM GETRESOURCES failed\n");
    return FALSE;
  }

  v->conn_id = conn_ids[0];
  v->crtc_id = crtc_ids[0];

  memset(&conn, 0, sizeof(conn));
  memset(modes, 0, sizeof(modes));
  conn.connector_id = v->conn_id;
  conn.count_modes = 8;
  conn.modes_ptr = (uintptr_t)modes;
  conn.count_encoders = 4;
  conn.encoders_ptr = (uintptr_t)enc_ids;
  if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_GETCONNECTOR, &conn) < 0 ||
      conn.count_modes == 0) {
    xf86DrvMsg(pScrn->scrnIndex, X_ERROR, "DRM GETCONNECTOR failed\n");
    return FALSE;
  }

  v->kmode = modes[0];
  memset(&v->saved_crtc, 0, sizeof(v->saved_crtc));
  v->saved_crtc.crtc_id = v->crtc_id;
  vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_GETCRTC, &v->saved_crtc);

  v->gpu_online =
      !v->no_accel && (vita_get_param(v->drm_fd, VITA_PARAM_GPU_ONLINE) != 0);
  v->core_id = (uint32_t)vita_get_param(v->drm_fd, VITA_PARAM_CORE_ID);
  v->core_rev = (uint32_t)vita_get_param(v->drm_fd, VITA_PARAM_CORE_REV);
  v->ovl_plane_id = vita_discover_overlay_plane(v->drm_fd);

  /* Populate Xorg native DisplayModeRec from KMS mode */
  mode = xnfcalloc(1, sizeof(DisplayModeRec));
  mode->prev = mode;
  mode->next = mode;
  mode->name = xnfstrdup(v->kmode.name[0] ? v->kmode.name : "960x544");
  mode->status = MODE_OK;
  mode->type = M_T_BUILTIN | M_T_PREFERRED;
  mode->Clock = (int)v->kmode.clock;
  mode->HDisplay = (int)v->kmode.hdisplay;
  mode->HSyncStart = (int)v->kmode.hsync_start;
  mode->HSyncEnd = (int)v->kmode.hsync_end;
  mode->HTotal = (int)v->kmode.htotal;
  mode->VDisplay = (int)v->kmode.vdisplay;
  mode->VSyncStart = (int)v->kmode.vsync_start;
  mode->VSyncEnd = (int)v->kmode.vsync_end;
  mode->VTotal = (int)v->kmode.vtotal;

  pScrn->modes = mode;
  pScrn->currentMode = mode;
  pScrn->virtualX = mode->HDisplay;
  pScrn->virtualY = mode->VDisplay;
  pScrn->frameX0 = 0;
  pScrn->frameY0 = 0;
  pScrn->frameX1 = pScrn->virtualX - 1;
  pScrn->frameY1 = pScrn->virtualY - 1;
  pScrn->displayWidth = (mode->HDisplay + 15) & ~15;
  pScrn->videoRam = (int)(VITA_EXA_POOL_BYTES / 1024U);

  xf86PrintModes(pScrn);
  xf86SetDpi(pScrn, 96, 96);
  if (!xf86SetGamma(pScrn, zeros))
    return FALSE;

  if (!xf86LoadSubModule(pScrn, "fb"))
    return FALSE;

  xf86DrvMsg(
      pScrn->scrnIndex, X_INFO,
      "Initialized %dx%d KMS + SGX543 (%s, CORE_ID=0x%08x, Xv_plane=%u)\n",
      pScrn->virtualX, pScrn->virtualY,
      v->gpu_online ? "PTLA 2D active" : "software", v->core_id,
      v->ovl_plane_id);
  return TRUE;
}

static Bool VitaScreenInit(ScreenPtr pScreen, int argc, char **argv) {
  ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
  VitaPtr v = VITAPTR(pScrn);
  VisualPtr visual;
  struct vita_drm_mode_create_dumb creq;
  struct vita_drm_mode_fb_cmd fbreq;
  struct vita_drm_mode_map_dumb mreq;
  uint32_t pitch_bytes;

  (void)argc;
  (void)argv;

  pitch_bytes = ((uint32_t)pScrn->virtualX * 4U + 63U) & ~63U;

  memset(&creq, 0, sizeof(creq));
  creq.width = pitch_bytes / 4U;
  creq.height = VITA_EXA_POOL_BYTES / pitch_bytes;
  creq.bpp = 32;
  if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_CREATE_DUMB, &creq) < 0) {
    /* Fallback to 8 MB pool if CDRAM has fewer than 32 MB free */
    creq.height = (8U * 1024U * 1024U) / pitch_bytes;
    if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_CREATE_DUMB, &creq) < 0) {
      xf86DrvMsg(pScrn->scrnIndex, X_ERROR,
                 "CREATE_DUMB CDRAM pool failed: %s\n", strerror(errno));
      return FALSE;
    }
  }

  v->vram_handle = creq.handle;
  v->scanout_pitch = creq.pitch;
  v->vram_size = creq.size;
  pScrn->displayWidth = (int)(v->scanout_pitch / 4U);

  memset(&fbreq, 0, sizeof(fbreq));
  fbreq.width = (uint32_t)pScrn->virtualX;
  fbreq.height = (uint32_t)pScrn->virtualY;
  fbreq.pitch = v->scanout_pitch;
  fbreq.bpp = 32;
  fbreq.depth = 24;
  fbreq.handle = v->vram_handle;
  if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_ADDFB, &fbreq) < 0) {
    xf86DrvMsg(pScrn->scrnIndex, X_ERROR, "ADDFB failed: %s\n",
               strerror(errno));
    return FALSE;
  }
  v->scanout_fb_id = fbreq.fb_id;

  memset(&mreq, 0, sizeof(mreq));
  mreq.handle = v->vram_handle;
  if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_MAP_DUMB, &mreq) < 0)
    return FALSE;

  v->vram_map = mmap(NULL, (size_t)v->vram_size, PROT_READ | PROT_WRITE,
                     MAP_SHARED, v->drm_fd, (off_t)mreq.offset);
  if (v->vram_map == MAP_FAILED) {
    v->vram_map = NULL;
    return FALSE;
  }
  memset(v->vram_map, 0, (size_t)v->scanout_pitch * (size_t)pScrn->virtualY);

  if (!VitaSetKmsMode(pScrn))
    return FALSE;

  miClearVisualTypes();
  if (!miSetVisualTypes(pScrn->depth, TrueColorMask, pScrn->rgbBits, TrueColor))
    return FALSE;
  if (!miSetPixmapDepths())
    return FALSE;

  if (!fbScreenInit(pScreen, v->vram_map, pScrn->virtualX, pScrn->virtualY,
                    pScrn->xDpi, pScrn->yDpi, pScrn->displayWidth,
                    pScrn->bitsPerPixel))
    return FALSE;

  /* Fix RGB visual channel offsets for XRGB8888 little-endian */
  for (visual = pScreen->visuals;
       visual < pScreen->visuals + pScreen->numVisuals; visual++) {
    if ((visual->class | DynamicClass) == DirectColor) {
      visual->offsetRed = 16;
      visual->offsetGreen = 8;
      visual->offsetBlue = 0;
      visual->redMask = 0x00FF0000U;
      visual->greenMask = 0x0000FF00U;
      visual->blueMask = 0x000000FFU;
    }
  }

  fbPictureInit(pScreen, NULL, 0);

  if (!v->no_accel)
    VitaInitExa(pScreen);

  xf86SetBlackWhitePixels(pScreen);
  /*
   * Keep BackingStore disabled: Composite backing store redirects windows into
   * offscreen pixmaps, doubling scanout bandwidth and causing cursor flicker.
   */
  xf86SetSilkenMouse(pScreen);
  miDCInitialize(pScreen, xf86GetPointerScreenFuncs());
  VitaInitCursor(pScreen);

  if (!miCreateDefColormap(pScreen))
    return FALSE;
  if (!xf86HandleColormaps(pScreen, 256, 8, VitaLoadPalette, NULL,
                           CMAP_PALETTED_TRUECOLOR |
                               CMAP_RELOAD_ON_MODE_SWITCH))
    return FALSE;

  xf86DPMSInit(pScreen, VitaDPMSSet, 0);
  VitaInitVideo(pScreen);
  VitaInitPresent(pScreen);

  pScrn->vtSema = TRUE;
  pScreen->SaveScreen = VitaSaveScreen;
  v->CloseScreen = pScreen->CloseScreen;
  pScreen->CloseScreen = VitaCloseScreen;

  return TRUE;
}

static void VitaBindScrnHooks(ScrnInfoPtr pScrn) {
  pScrn->driverVersion = VITA_DRIVER_VERSION;
  pScrn->driverName = VITA_DRIVER_NAME;
  pScrn->name = VITA_DRV_NAME;
  pScrn->Probe = NULL;
  pScrn->PreInit = VitaPreInit;
  pScrn->ScreenInit = VitaScreenInit;
  pScrn->SwitchMode = VitaSwitchMode;
  pScrn->AdjustFrame = VitaAdjustFrame;
  pScrn->EnterVT = VitaEnterVT;
  pScrn->LeaveVT = VitaLeaveVT;
  pScrn->FreeScreen = VitaFreeScreen;
  pScrn->ValidMode = VitaValidMode;
}

static void VitaIdentify(int flags) {
  (void)flags;
  xf86PrintChipsets(VITA_DRV_NAME,
                    "PlayStation Vita IFTU KMS + SGX543 PTLA 2D + Xv Driver",
                    VitaChipsets);
}

static const OptionInfoRec *VitaAvailableOptions(int chipid, int bustype) {
  (void)chipid;
  (void)bustype;
  return VitaOptions;
}

static Bool VitaDriverFunc(ScrnInfoPtr pScrn, xorgDriverFuncOp op, void *data) {
  xorgHWFlags *flag;

  (void)pScrn;
  switch (op) {
  case GET_REQUIRED_HW_INTERFACES:
    flag = (xorgHWFlags *)data;
    *flag = HW_SKIP_CONSOLE;
    return TRUE;
  case SUPPORTS_SERVER_FDS:
    return TRUE;
  default:
    return FALSE;
  }
}

#ifdef XSERVER_PLATFORM_BUS
static Bool VitaPlatformProbe(DriverPtr drv, int entity_num, int flags,
                              struct xf86_platform_device *dev,
                              intptr_t match_data) {
  ScrnInfoPtr pScrn;
  int scr_flags = 0;

  (void)dev;
  (void)match_data;
  if (flags & PLATFORM_PROBE_GPU_SCREEN)
    scr_flags = XF86_ALLOCATE_GPU_SCREEN;

  pScrn = xf86AllocateScreen(drv, scr_flags);
  if (!pScrn)
    return FALSE;

  if (xf86IsEntitySharable(entity_num))
    xf86SetEntityShared(entity_num);
  xf86AddEntityToScreen(pScrn, entity_num);
  VitaBindScrnHooks(pScrn);
  return TRUE;
}
#endif

static Bool VitaProbe(DriverPtr drv, int flags) {
  GDevPtr *devSections;
  int numDevSections, i;
  Bool foundScreen = FALSE;

  if (flags & PROBE_DETECT)
    return FALSE;

  numDevSections = xf86MatchDevice(VITA_DRIVER_NAME, &devSections);
  if (numDevSections <= 0)
    return FALSE;

  if (access("/dev/dri/card0", R_OK | W_OK) != 0) {
    free(devSections);
    return FALSE;
  }

  for (i = 0; i < numDevSections; i++) {
    int entity = xf86ClaimFbSlot(drv, 0, devSections[i], TRUE);
    ScrnInfoPtr pScrn =
        xf86ConfigFbEntity(NULL, 0, entity, NULL, NULL, NULL, NULL);
    if (pScrn) {
      foundScreen = TRUE;
      VitaBindScrnHooks(pScrn);
    }
  }

  free(devSections);
  return foundScreen;
}

_X_EXPORT DriverRec VITA = {
    VITA_DRIVER_VERSION,
    VITA_DRIVER_NAME,
    VitaIdentify,
    VitaProbe,
    VitaAvailableOptions,
    NULL,
    0,
    VitaDriverFunc,
    NULL,
    NULL,
#ifdef XSERVER_PLATFORM_BUS
    VitaPlatformProbe,
#endif
};

static XF86ModuleVersionInfo VitaVersRec = {
    VITA_DRIVER_NAME,     MODULEVENDORSTRING,   MODINFOSTRING1,
    MODINFOSTRING2,       XORG_VERSION_CURRENT, VITA_VERSION_MAJOR,
    VITA_VERSION_MINOR,   VITA_VERSION_PATCH,   ABI_CLASS_VIDEODRV,
    ABI_VIDEODRV_VERSION, MOD_CLASS_VIDEODRV,   {0, 0, 0, 0}};

static void *VitaSetup(void *module, void *opts, int *errmaj, int *errmin) {
  static Bool setupDone = FALSE;

  (void)opts;
  (void)errmin;
  if (!setupDone) {
    setupDone = TRUE;
    xf86AddDriver(&VITA, module, HaveDriverFuncs);
    return (void *)1;
  }
  if (errmaj)
    *errmaj = LDR_ONCEONLY;
  return NULL;
}

_X_EXPORT XF86ModuleData vitaModuleData = {&VitaVersRec, VitaSetup, NULL};
