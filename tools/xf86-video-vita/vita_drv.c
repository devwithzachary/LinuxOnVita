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

#include <xorg-server.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <xf86.h>
#include <xf86_OSproc.h>
#include <xf86cmap.h>
#include <xf86Module.h>
#include <xf86Opt.h>
#include <xf86platformBus.h>
#include <xf86str.h>
#include <xf86xv.h>
#include <X11/extensions/Xv.h>
#include <fourcc.h>
#include <fb.h>
#include <micmap.h>
#include <mipointer.h>
#include <exa.h>

#define VITA_DRV_NAME		"vita"
#define VITA_DRIVER_NAME	"vita"
#define VITA_VERSION_MAJOR	1
#define VITA_VERSION_MINOR	1
#define VITA_VERSION_PATCH	0
#define VITA_DRIVER_VERSION \
	((VITA_VERSION_MAJOR << 16) | (VITA_VERSION_MINOR << 8) | VITA_VERSION_PATCH)

/* 32 MB CDRAM pool: ~2-3.6 MB visible scanout + ~28 MB EXA offscreen pixmaps */
#define VITA_EXA_POOL_BYTES	(32U * 1024U * 1024U)
/* Tiny rects (< 256 px = 1 KB) avoid ioctl syscall overhead via direct WC CPU */
#define VITA_PTLA_MIN_PIXELS	256

/* Self-contained Linux DRM/KMS + vita-drm UAPI */
#define DRM_IOCTL_BASE			'd'
#define DRM_COMMAND_BASE		0x40
#define DRM_IO(nr)			_IO(DRM_IOCTL_BASE, nr)
#define DRM_IOW(nr, type)		_IOW(DRM_IOCTL_BASE, nr, type)
#define DRM_IOWR(nr, type)		_IOWR(DRM_IOCTL_BASE, nr, type)

#define DRM_DISPLAY_MODE_LEN		32
#define DRM_CLIENT_CAP_UNIVERSAL_PLANES	2

#define DRM_FOURCC(a, b, c, d) \
	((uint32_t)(a) | ((uint32_t)(b) << 8) | \
	 ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

#define VITA_DRM_FORMAT_NV12		DRM_FOURCC('N', 'V', '1', '2')
#define VITA_DRM_FORMAT_YUV420		DRM_FOURCC('Y', 'U', '1', '2')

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

#define VITA_PARAM_GPU_ONLINE		1
#define VITA_PARAM_CORE_ID		2
#define VITA_PARAM_CORE_REV		3

#define VITA_PTLA_FMT_U8		0x00U
#define VITA_PTLA_FMT_RGB565		0x03U
#define VITA_PTLA_FMT_ARGB8888		0x06U
#define VITA_PTLA_FMT_NV12		0x0BU
#define VITA_PTLA_FMT_YUV420_3P		0x0CU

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

#define VITA_DRM_IOCTL_SET_CLIENT_CAP	DRM_IOW(0x0d, struct vita_drm_set_client_cap)
#define VITA_DRM_IOCTL_SET_MASTER	DRM_IO(0x1e)
#define VITA_DRM_IOCTL_DROP_MASTER	DRM_IO(0x1f)
#define VITA_DRM_IOCTL_GETRESOURCES	DRM_IOWR(0xA0, struct vita_drm_mode_card_res)
#define VITA_DRM_IOCTL_GETCRTC		DRM_IOWR(0xA1, struct vita_drm_mode_crtc)
#define VITA_DRM_IOCTL_SETCRTC		DRM_IOWR(0xA2, struct vita_drm_mode_crtc)
#define VITA_DRM_IOCTL_GETCONNECTOR	DRM_IOWR(0xA7, struct vita_drm_mode_get_connector)
#define VITA_DRM_IOCTL_ADDFB		DRM_IOWR(0xAE, struct vita_drm_mode_fb_cmd)
#define VITA_DRM_IOCTL_RMFB		DRM_IOWR(0xAF, unsigned int)
#define VITA_DRM_IOCTL_CREATE_DUMB	DRM_IOWR(0xB2, struct vita_drm_mode_create_dumb)
#define VITA_DRM_IOCTL_MAP_DUMB		DRM_IOWR(0xB3, struct vita_drm_mode_map_dumb)
#define VITA_DRM_IOCTL_DESTROY_DUMB	DRM_IOWR(0xB4, struct vita_drm_mode_destroy_dumb)
#define VITA_DRM_IOCTL_GETPLANERES	DRM_IOWR(0xB5, struct vita_drm_mode_get_plane_res)
#define VITA_DRM_IOCTL_GETPLANE		DRM_IOWR(0xB6, struct vita_drm_mode_get_plane)
#define VITA_DRM_IOCTL_SETPLANE		DRM_IOWR(0xB7, struct vita_drm_mode_set_plane)
#define VITA_DRM_IOCTL_ADDFB2		DRM_IOWR(0xB8, struct vita_drm_mode_fb_cmd2)

#define DRM_IOCTL_VITA_GET_PARAM	DRM_IOWR(DRM_COMMAND_BASE + 0x00, struct drm_vita_get_param)
#define DRM_IOCTL_VITA_PTLA_FILL	DRM_IOWR(DRM_COMMAND_BASE + 0x01, struct drm_vita_ptla_fill)
#define DRM_IOCTL_VITA_PTLA_BLIT	DRM_IOWR(DRM_COMMAND_BASE + 0x02, struct drm_vita_ptla_blit)
#define DRM_IOCTL_VITA_PTLA_UPLOAD	DRM_IOWR(DRM_COMMAND_BASE + 0x03, struct drm_vita_ptla_upload)

struct vita_xv_bo {
	uint32_t handle;
	uint32_t fb_id;
	uint32_t width;
	uint32_t height;
	uint32_t fourcc;
	uint32_t y_stride;
	uint32_t uv_stride;
	uint32_t y_off;
	uint32_t u_off;
	uint32_t v_off;
	uint64_t size;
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

	/* XVideo (Xv) hardware Plane B overlay state */
	XF86VideoAdaptorPtr xv_adaptor;
	struct vita_xv_bo xv_bo[2];
	int xv_cur_buf;
	Bool xv_active;
	uint32_t xv_set_fb_id;
	int32_t xv_set_cx, xv_set_cy;
	uint32_t xv_set_cw, xv_set_ch;
	uint32_t xv_set_sx, xv_set_sy, xv_set_sw, xv_set_sh;
	short xv_last_sx, xv_last_sy, xv_last_sw, xv_last_sh;
	short xv_last_dx, xv_last_dy, xv_last_dw, xv_last_dh;

	CloseScreenProcPtr CloseScreen;
	OptionInfoPtr Options;
} VitaRec, *VitaPtr;

#define VITAPTR(p) ((VitaPtr)((p)->driverPrivate))

enum {
	OPTION_DRI_DEV,
	OPTION_NO_ACCEL,
};

static const OptionInfoRec VitaOptions[] = {
	{ OPTION_DRI_DEV,  "kmsdev",  OPTV_STRING,  {0}, FALSE },
	{ OPTION_NO_ACCEL, "NoAccel", OPTV_BOOLEAN, {0}, FALSE },
	{ -1,              NULL,      OPTV_NONE,    {0}, FALSE }
};

static SymTabRec VitaChipsets[] = {
	{ 0, "sgx543-iftu" },
	{ -1, NULL }
};

static int vita_ioctl(int fd, unsigned long req, void *arg)
{
	int r;

	do {
		r = ioctl(fd, req, arg);
	} while (r == -1 && errno == EINTR);
	return r;
}

static uint64_t vita_get_param(int fd, uint32_t param)
{
	struct drm_vita_get_param gp;

	memset(&gp, 0, sizeof(gp));
	gp.param = param;
	if (vita_ioctl(fd, DRM_IOCTL_VITA_GET_PARAM, &gp) < 0)
		return 0;
	return gp.value;
}

static uint32_t vita_bpp_to_ptla_fmt(int bpp)
{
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

static void VitaExaWaitMarker(ScreenPtr pScreen, int marker)
{
	(void)pScreen;
	(void)marker;
	/* Kernel PTLA ioctls wait synchronously on TWOD_COMPLETE + SLC flush */
	__sync_synchronize();
}

static Bool VitaExaPrepareAccess(PixmapPtr pPix, int index)
{
	(void)pPix;
	(void)index;
	__sync_synchronize();
	return TRUE;
}

static void VitaExaFinishAccess(PixmapPtr pPix, int index)
{
	(void)pPix;
	(void)index;
	/* Flush Cortex-A9 write-combine store buffer before subsequent PTLA DMA */
	__sync_synchronize();
}

static Bool VitaExaPrepareSolid(PixmapPtr pPixmap, int alu,
				Pixel planemask, Pixel fg)
{
	ScrnInfoPtr pScrn = xf86ScreenToScrn(pPixmap->drawable.pScreen);
	VitaPtr v = VITAPTR(pScrn);
	uint32_t fmt;

	if (alu != GXcopy || !EXA_PM_IS_SOLID(&pPixmap->drawable, planemask))
		return FALSE;

	fmt = vita_bpp_to_ptla_fmt(pPixmap->drawable.bitsPerPixel);
	if (fmt == 0xFFFFFFFFU)
		return FALSE;

	if ((exaGetPixmapPitch(pPixmap) & 3U) != 0)
		return FALSE;

	v->solid_fmt = fmt;
	/* Preserve transparent alpha on depth 32 ARGB8888 pixmaps; only set 0xFF on depth 24 XRGB8888 */
	v->solid_fg = (pPixmap->drawable.depth == 24 && pPixmap->drawable.bitsPerPixel == 32) ?
		      ((uint32_t)fg | 0xFF000000U) : (uint32_t)fg;
	return TRUE;
}

static void VitaExaSolid(PixmapPtr pPixmap, int x1, int y1, int x2, int y2)
{
	ScrnInfoPtr pScrn = xf86ScreenToScrn(pPixmap->drawable.pScreen);
	VitaPtr v = VITAPTR(pScrn);
	int w = x2 - x1;
	int h = y2 - y1;
	unsigned long off = exaGetPixmapOffset(pPixmap);
	unsigned long pitch = exaGetPixmapPitch(pPixmap);

	if (w <= 0 || h <= 0)
		return;

	if (v->gpu_online && (w * h) >= VITA_PTLA_MIN_PIXELS) {
		struct drm_vita_ptla_fill fill;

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

	/* Direct write-combined fallback for tiny micro-rects */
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
}

static void VitaExaDoneSolid(PixmapPtr pPixmap)
{
	(void)pPixmap;
}

static Bool VitaExaPrepareCopy(PixmapPtr pSrcPixmap, PixmapPtr pDstPixmap,
			       int dx, int dy, int alu, Pixel planemask)
{
	ScrnInfoPtr pScrn = xf86ScreenToScrn(pDstPixmap->drawable.pScreen);
	VitaPtr v = VITAPTR(pScrn);
	uint32_t fmt;

	(void)dx;
	(void)dy;
	if (alu != GXcopy || !EXA_PM_IS_SOLID(&pDstPixmap->drawable, planemask))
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

static void VitaExaCopy(PixmapPtr pDstPixmap, int srcX, int srcY,
			int dstX, int dstY, int width, int height)
{
	ScrnInfoPtr pScrn = xf86ScreenToScrn(pDstPixmap->drawable.pScreen);
	VitaPtr v = VITAPTR(pScrn);
	PixmapPtr pSrc = v->copy_src;
	unsigned long src_off, dst_off, src_pitch, dst_pitch;
	size_t bpp_bytes;

	if (!pSrc || width <= 0 || height <= 0)
		return;

	src_off   = exaGetPixmapOffset(pSrc);
	dst_off   = exaGetPixmapOffset(pDstPixmap);
	src_pitch = exaGetPixmapPitch(pSrc);
	dst_pitch = exaGetPixmapPitch(pDstPixmap);

	if (v->gpu_online && (width * height) >= VITA_PTLA_MIN_PIXELS) {
		struct drm_vita_ptla_blit blit;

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
}

static void VitaExaDoneCopy(PixmapPtr pDstPixmap)
{
	(void)pDstPixmap;
}

static Bool VitaExaUploadToScreen(PixmapPtr pDst, int x, int y, int w, int h,
				  char *src, int src_pitch)
{
	ScrnInfoPtr pScrn = xf86ScreenToScrn(pDst->drawable.pScreen);
	VitaPtr v = VITAPTR(pScrn);
	uint32_t fmt = vita_bpp_to_ptla_fmt(pDst->drawable.bitsPerPixel);
	unsigned long dst_off = exaGetPixmapOffset(pDst);
	unsigned long dst_pitch = exaGetPixmapPitch(pDst);
	size_t row_bytes;
	int r;

	if (w <= 0 || h <= 0 || fmt == 0xFFFFFFFFU)
		return FALSE;

	if (v->gpu_online && (w * h) >= VITA_PTLA_MIN_PIXELS) {
		struct drm_vita_ptla_upload up;

		memset(&up, 0, sizeof(up));
		up.src_ptr = (uintptr_t)src;
		up.src_stride = (uint32_t)src_pitch;
		up.dst_handle = v->vram_handle;
		up.dst_offset = (uint32_t)dst_off;
		up.dst_stride = (uint32_t)dst_pitch;
		up.fmt = fmt;
		up.dx = (uint32_t)x;
		up.dy = (uint32_t)y;
		up.width = (uint32_t)w;
		up.height = (uint32_t)h;
		if (vita_ioctl(v->drm_fd, DRM_IOCTL_VITA_PTLA_UPLOAD, &up) == 0)
			return TRUE;
	}

	row_bytes = (size_t)w * (size_t)(pDst->drawable.bitsPerPixel / 8);
	for (r = 0; r < h; r++) {
		memcpy(v->vram_map + dst_off + (size_t)(y + r) * dst_pitch +
		       (size_t)x * (size_t)(pDst->drawable.bitsPerPixel / 8),
		       src + (size_t)r * (size_t)src_pitch,
		       row_bytes);
	}
	return TRUE;
}

static Bool VitaInitExa(ScreenPtr pScreen)
{
	ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
	VitaPtr v = VITAPTR(pScrn);
	ExaDriverPtr exa;

	if (!xf86LoadSubModule(pScrn, "exa"))
		return FALSE;

	exa = exaDriverAlloc();
	if (!exa)
		return FALSE;

	memset(exa, 0, sizeof(*exa));
	exa->exa_major = EXA_VERSION_MAJOR;
	exa->exa_minor = EXA_VERSION_MINOR;
	exa->memoryBase = v->vram_map;
	exa->offScreenBase = (unsigned long)v->scanout_pitch * (unsigned long)pScrn->virtualY;
	exa->memorySize = (unsigned long)v->vram_size;
	exa->pixmapOffsetAlign = 64;
	exa->pixmapPitchAlign = 64;
	exa->flags = EXA_OFFSCREEN_PIXMAPS | EXA_SUPPORTS_OFFSCREEN_OVERLAPS;
	exa->maxX = 4096;
	exa->maxY = 4096;

	exa->WaitMarker     = VitaExaWaitMarker;
	exa->PrepareAccess  = VitaExaPrepareAccess;
	exa->FinishAccess   = VitaExaFinishAccess;
	exa->PrepareSolid   = VitaExaPrepareSolid;
	exa->Solid          = VitaExaSolid;
	exa->DoneSolid      = VitaExaDoneSolid;
	exa->PrepareCopy    = VitaExaPrepareCopy;
	exa->Copy           = VitaExaCopy;
	exa->DoneCopy       = VitaExaDoneCopy;
	exa->UploadToScreen = VitaExaUploadToScreen;

	if (!exaDriverInit(pScreen, exa)) {
		free(exa);
		return FALSE;
	}

	v->exa = exa;
	xf86DrvMsg(pScrn->scrnIndex, X_INFO,
		   "SGX543MP4+ PTLA EXA 2D enabled (%lu MB offscreen CDRAM pixmap pool)\n",
		   (exa->memorySize - exa->offScreenBase) / (1024UL * 1024UL));
	return TRUE;
}

/* -------------------------------------------------------------------------- */
/* XVideo (Xv) Hardware Plane B YUV420 / YV12 / NV12 + Bilinear Scaling       */
/* -------------------------------------------------------------------------- */

static XF86VideoEncodingRec VitaXvEncodings[1] = {
	{ 0, "XV_IMAGE", 1920, 1088, { 1, 1 } }
};

static XF86VideoFormatRec VitaXvFormats[2] = {
	{ 24, TrueColor },
	{ 16, TrueColor }
};

static XF86ImageRec VitaXvImages[3] = {
	XVIMAGE_I420,
	XVIMAGE_YV12,
	XVIMAGE_NV12
};

static void vita_xv_free_bos(VitaPtr v)
{
	int i;

	for (i = 0; i < 2; i++) {
		if (v->xv_bo[i].fb_id)
			vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_RMFB, &v->xv_bo[i].fb_id);
		if (v->xv_bo[i].handle) {
			struct vita_drm_mode_destroy_dumb dreq = { v->xv_bo[i].handle };

			vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_DESTROY_DUMB, &dreq);
		}
		memset(&v->xv_bo[i], 0, sizeof(v->xv_bo[i]));
	}
}

static Bool vita_xv_ensure_bos(VitaPtr v, uint32_t w, uint32_t h, uint32_t drm_fourcc)
{
	uint32_t aligned_w = (w + 31U) & ~31U;
	uint32_t aligned_h = (h + 15U) & ~15U;
	uint32_t y_stride = (aligned_w + 63U) & ~63U;
	uint32_t uv_stride = (drm_fourcc == VITA_DRM_FORMAT_NV12) ?
			     y_stride : (((aligned_w / 2U) + 63U) & ~63U);
	uint32_t y_off = 0;
	uint32_t u_off = y_stride * aligned_h;
	uint32_t v_off = (drm_fourcc == VITA_DRM_FORMAT_NV12) ?
			 0 : (u_off + uv_stride * (aligned_h / 2U));
	uint32_t total = (drm_fourcc == VITA_DRM_FORMAT_NV12) ?
			 (u_off + uv_stride * (aligned_h / 2U)) :
			 (v_off + uv_stride * (aligned_h / 2U));
	int i;

	if (v->xv_bo[0].fb_id && v->xv_bo[1].fb_id &&
	    v->xv_bo[0].width == w && v->xv_bo[0].height == h &&
	    v->xv_bo[0].fourcc == drm_fourcc)
		return TRUE;

	vita_xv_free_bos(v);

	for (i = 0; i < 2; i++) {
		struct vita_drm_mode_create_dumb creq;
		struct vita_drm_mode_fb_cmd2 fb2;

		memset(&creq, 0, sizeof(creq));
		creq.width = y_stride;
		creq.height = (total + y_stride - 1U) / y_stride;
		creq.bpp = 8;
		if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_CREATE_DUMB, &creq) < 0)
			goto err;

		memset(&fb2, 0, sizeof(fb2));
		fb2.width = w;
		fb2.height = h;
		fb2.pixel_format = drm_fourcc;
		fb2.handles[0] = creq.handle;
		fb2.handles[1] = creq.handle;
		fb2.pitches[0] = y_stride;
		fb2.pitches[1] = uv_stride;
		fb2.offsets[0] = y_off;
		fb2.offsets[1] = u_off;
		if (drm_fourcc != VITA_DRM_FORMAT_NV12) {
			fb2.handles[2] = creq.handle;
			fb2.pitches[2] = uv_stride;
			fb2.offsets[2] = v_off;
		}
		if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_ADDFB2, &fb2) < 0) {
			struct vita_drm_mode_destroy_dumb dreq = { creq.handle };

			vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_DESTROY_DUMB, &dreq);
			goto err;
		}

		v->xv_bo[i].handle = creq.handle;
		v->xv_bo[i].fb_id = fb2.fb_id;
		v->xv_bo[i].width = w;
		v->xv_bo[i].height = h;
		v->xv_bo[i].fourcc = drm_fourcc;
		v->xv_bo[i].y_stride = y_stride;
		v->xv_bo[i].uv_stride = uv_stride;
		v->xv_bo[i].y_off = y_off;
		v->xv_bo[i].u_off = u_off;
		v->xv_bo[i].v_off = v_off;
		v->xv_bo[i].size = creq.size;
	}
	return TRUE;

err:
	vita_xv_free_bos(v);
	return FALSE;
}

static void VitaXvStopVideo(ScrnInfoPtr pScrn, void *data, Bool cleanup)
{
	VitaPtr v = data;
	struct vita_drm_mode_set_plane sp;

	(void)pScrn;
	if (v->ovl_plane_id && v->xv_active) {
		memset(&sp, 0, sizeof(sp));
		sp.plane_id = v->ovl_plane_id;
		vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_SETPLANE, &sp);
	}
	v->xv_active = FALSE;
	v->xv_set_fb_id = 0;
	if (cleanup)
		vita_xv_free_bos(v);
}

static int VitaXvSetPortAttribute(ScrnInfoPtr pScrn, Atom attribute,
				  INT32 value, void *data)
{
	(void)pScrn;
	(void)attribute;
	(void)value;
	(void)data;
	return Success;
}

static int VitaXvGetPortAttribute(ScrnInfoPtr pScrn, Atom attribute,
				  INT32 *value, void *data)
{
	(void)pScrn;
	(void)attribute;
	(void)data;
	if (value)
		*value = 0;
	return Success;
}

static void VitaXvQueryBestSize(ScrnInfoPtr pScrn, Bool motion,
				short vid_w, short vid_h,
				short drw_w, short drw_h,
				unsigned int *p_w, unsigned int *p_h,
				void *data)
{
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
				      int *pitches, int *offsets)
{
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

static int vita_xv_present_plane(ScrnInfoPtr pScrn, VitaPtr v, int buf_idx,
				 short src_x, short src_y, short drw_x, short drw_y,
				 short src_w, short src_h, short drw_w, short drw_h,
				 RegionPtr clipBoxes, DrawablePtr pDraw)
{
	BoxRec dstBox;
	INT32 xa = src_x, xb = src_x + src_w;
	INT32 ya = src_y, yb = src_y + src_h;
	uint32_t w = v->xv_bo[buf_idx].width;
	uint32_t h = v->xv_bo[buf_idx].height;
	struct vita_drm_mode_set_plane sp;

	dstBox.x1 = drw_x;
	dstBox.y1 = drw_y;
	dstBox.x2 = drw_x + drw_w;
	dstBox.y2 = drw_y + drw_h;

	if (!xf86XVClipVideoHelper(&dstBox, &xa, &xb, &ya, &yb,
				   clipBoxes, (INT32)w, (INT32)h)) {
		VitaXvStopVideo(pScrn, v, FALSE);
		return Success;
	}

	if (dstBox.x2 <= dstBox.x1 || dstBox.y2 <= dstBox.y1) {
		VitaXvStopVideo(pScrn, v, FALSE);
		return Success;
	}

	if (pDraw)
		xf86XVFillKeyHelperDrawable(pDraw, 0x00000000U, clipBoxes);

	memset(&sp, 0, sizeof(sp));
	sp.plane_id = v->ovl_plane_id;
	sp.crtc_id = v->crtc_id;
	sp.fb_id = v->xv_bo[buf_idx].fb_id;
	sp.crtc_x = dstBox.x1;
	sp.crtc_y = dstBox.y1;
	sp.crtc_w = (uint32_t)(dstBox.x2 - dstBox.x1);
	sp.crtc_h = (uint32_t)(dstBox.y2 - dstBox.y1);
	sp.src_x = (uint32_t)xa;
	sp.src_y = (uint32_t)ya;
	sp.src_w = (uint32_t)(xb - xa);
	sp.src_h = (uint32_t)(yb - ya);

	/*
	 * Avoid blocking Xorg's event loop on synchronous atomic SETPLANE VBlank
	 * waits when Plane B is already scanning out this CDRAM BO at the exact
	 * same clipped source/destination geometry.
	 */
	if (v->xv_active &&
	    v->xv_set_fb_id == sp.fb_id &&
	    v->xv_set_cx == sp.crtc_x && v->xv_set_cy == sp.crtc_y &&
	    v->xv_set_cw == sp.crtc_w && v->xv_set_ch == sp.crtc_h &&
	    v->xv_set_sx == sp.src_x && v->xv_set_sy == sp.src_y &&
	    v->xv_set_sw == sp.src_w && v->xv_set_sh == sp.src_h) {
		return Success;
	}

	if (vita_ioctl(v->drm_fd, VITA_DRM_IOCTL_SETPLANE, &sp) == 0) {
		v->xv_active = TRUE;
		v->xv_set_fb_id = sp.fb_id;
		v->xv_set_cx = sp.crtc_x;
		v->xv_set_cy = sp.crtc_y;
		v->xv_set_cw = sp.crtc_w;
		v->xv_set_ch = sp.crtc_h;
		v->xv_set_sx = sp.src_x;
		v->xv_set_sy = sp.src_y;
		v->xv_set_sw = sp.src_w;
		v->xv_set_sh = sp.src_h;
	}

	return Success;
}

static int VitaXvPutImage(ScrnInfoPtr pScrn,
			  short src_x, short src_y, short drw_x, short drw_y,
			  short src_w, short src_h, short drw_w, short drw_h,
			  int id, unsigned char *buf,
			  short width, short height, Bool sync,
			  RegionPtr clipBoxes, void *data, DrawablePtr pDraw)
{
	VitaPtr v = data;
	uint32_t w = (uint32_t)(width & ~1);
	uint32_t h = (uint32_t)(height & ~1);
	uint32_t drm_fourcc = (id == FOURCC_NV12) ?
			      VITA_DRM_FORMAT_NV12 : VITA_DRM_FORMAT_YUV420;
	int next_buf;
	struct drm_vita_ptla_upload up;

	(void)sync;
	if (!v->ovl_plane_id || w < 2 || h < 2)
		return BadMatch;

	if (!vita_xv_ensure_bos(v, w, h, drm_fourcc))
		return BadAlloc;

	/*
	 * Upload directly into xv_bo[0] via SGX543 PTLA (~1.7 ms for 640x360)
	 * so IFTU Plane B scans out updated frames without per-frame SETPLANE
	 * VBlank stalls inside Xorg.
	 */
	next_buf = 0;
	memset(&up, 0, sizeof(up));
	up.dst_handle = v->xv_bo[next_buf].handle;
	up.dst_offset = v->xv_bo[next_buf].y_off;
	up.dst_u_offset = v->xv_bo[next_buf].u_off;
	up.dst_v_offset = v->xv_bo[next_buf].v_off;
	up.dst_stride = v->xv_bo[next_buf].y_stride;
	up.dst_uv_stride = v->xv_bo[next_buf].uv_stride;
	up.width = w;
	up.height = h;

	if (id == FOURCC_NV12) {
		uint32_t pitch_y = ((uint32_t)width + 3U) & ~3U;

		up.src_ptr = (uintptr_t)buf;
		up.src_u_ptr = (uintptr_t)(buf + pitch_y * (uint32_t)height);
		up.src_stride = pitch_y;
		up.src_uv_stride = pitch_y;
		up.fmt = VITA_PTLA_FMT_NV12;
	} else {
		uint32_t pitch_y = ((uint32_t)width + 3U) & ~3U;
		uint32_t pitch_uv = (((uint32_t)width / 2U) + 3U) & ~3U;
		const unsigned char *p1 = buf + pitch_y * (uint32_t)height;
		const unsigned char *p2 = p1 + pitch_uv * ((uint32_t)height / 2U);

		up.src_ptr = (uintptr_t)buf;
		if (id == FOURCC_YV12) {
			up.src_v_ptr = (uintptr_t)p1;
			up.src_u_ptr = (uintptr_t)p2;
		} else {
			up.src_u_ptr = (uintptr_t)p1;
			up.src_v_ptr = (uintptr_t)p2;
		}
		up.src_stride = pitch_y;
		up.src_uv_stride = pitch_uv;
		up.fmt = VITA_PTLA_FMT_YUV420_3P;
	}

	if (vita_ioctl(v->drm_fd, DRM_IOCTL_VITA_PTLA_UPLOAD, &up) < 0)
		return BadImplementation;

	v->xv_cur_buf = next_buf;
	v->xv_last_sx = src_x; v->xv_last_sy = src_y;
	v->xv_last_sw = src_w; v->xv_last_sh = src_h;
	v->xv_last_dx = drw_x; v->xv_last_dy = drw_y;
	v->xv_last_dw = drw_w; v->xv_last_dh = drw_h;

	return vita_xv_present_plane(pScrn, v, next_buf,
				     src_x, src_y, drw_x, drw_y,
				     src_w, src_h, drw_w, drw_h,
				     clipBoxes, pDraw);
}

static int VitaXvReputImage(ScrnInfoPtr pScrn,
			    short src_x, short src_y, short drw_x, short drw_y,
			    short src_w, short src_h, short drw_w, short drw_h,
			    RegionPtr clipBoxes, void *data, DrawablePtr pDraw)
{
	VitaPtr v = data;

	if (!v->xv_active || !v->xv_bo[v->xv_cur_buf].fb_id)
		return Success;

	return vita_xv_present_plane(pScrn, v, v->xv_cur_buf,
				     src_x, src_y, drw_x, drw_y,
				     src_w, src_h, drw_w, drw_h,
				     clipBoxes, pDraw);
}

static void VitaInitVideo(ScreenPtr pScreen)
{
	ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
	VitaPtr v = VITAPTR(pScrn);
	XF86VideoAdaptorPtr adapt;

	if (!v->ovl_plane_id)
		return;

	adapt = xf86XVAllocateVideoAdaptorRec(pScrn);
	if (!adapt)
		return;

	adapt->type = XvWindowMask | XvInputMask | XvImageMask;
	adapt->flags = VIDEO_OVERLAID_IMAGES;
	adapt->name = "Vita IFTU+PTLA Hardware YUV Video Overlay";
	adapt->nEncodings = 1;
	adapt->pEncodings = VitaXvEncodings;
	adapt->nFormats = 2;
	adapt->pFormats = VitaXvFormats;
	adapt->nPorts = 1;
	adapt->pPortPrivates = xnfalloc(sizeof(DevUnion));
	adapt->pPortPrivates[0].ptr = v;
	adapt->nAttributes = 0;
	adapt->pAttributes = NULL;
	adapt->nImages = 3;
	adapt->pImages = VitaXvImages;

	adapt->StopVideo            = VitaXvStopVideo;
	adapt->SetPortAttribute     = VitaXvSetPortAttribute;
	adapt->GetPortAttribute     = VitaXvGetPortAttribute;
	adapt->QueryBestSize        = VitaXvQueryBestSize;
	adapt->PutImage             = VitaXvPutImage;
	adapt->ReputImage           = VitaXvReputImage;
	adapt->QueryImageAttributes = VitaXvQueryImageAttributes;

	if (xf86XVScreenInit(pScreen, &adapt, 1)) {
		v->xv_adaptor = adapt;
		xf86DrvMsg(pScrn->scrnIndex, X_INFO,
			   "IFTU Plane B + SGX543 PTLA XVideo overlay enabled (plane %u: I420, YV12, NV12)\n",
			   v->ovl_plane_id);
	} else {
		free(adapt->pPortPrivates);
		xf86XVFreeVideoAdaptorRec(adapt);
	}
}

/* -------------------------------------------------------------------------- */
/* DRM/KMS Discovery, Modesetting & Screen Lifecycle                          */
/* -------------------------------------------------------------------------- */

static uint32_t vita_discover_overlay_plane(int fd)
{
	struct vita_drm_set_client_cap cap = { DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1 };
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
			if (fmts[j] == VITA_DRM_FORMAT_YUV420 ||
			    fmts[j] == VITA_DRM_FORMAT_NV12)
				return plane_ids[i];
		}
	}
	return 0;
}

static Bool VitaSetKmsMode(ScrnInfoPtr pScrn)
{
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
		xf86DrvMsg(pScrn->scrnIndex, X_ERROR,
			   "DRM_IOCTL_MODE_SETCRTC failed: %s\n", strerror(errno));
		return FALSE;
	}
	return TRUE;
}

static void VitaRestoreConsole(ScrnInfoPtr pScrn)
{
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

static Bool VitaEnterVT(ScrnInfoPtr pScrn)
{
	return VitaSetKmsMode(pScrn);
}

static void VitaLeaveVT(ScrnInfoPtr pScrn)
{
	VitaRestoreConsole(pScrn);
}

static Bool VitaSwitchMode(ScrnInfoPtr pScrn, DisplayModePtr mode)
{
	(void)mode;
	return VitaSetKmsMode(pScrn);
}

static void VitaAdjustFrame(ScrnInfoPtr pScrn, int x, int y)
{
	(void)pScrn;
	(void)x;
	(void)y;
}

static ModeStatus VitaValidMode(ScrnInfoPtr pScrn, DisplayModePtr mode,
				Bool verbose, int flags)
{
	VitaPtr v = VITAPTR(pScrn);

	(void)verbose;
	(void)flags;
	if (mode->HDisplay != (int)v->kmode.hdisplay ||
	    mode->VDisplay != (int)v->kmode.vdisplay)
		return MODE_BAD;
	return MODE_OK;
}

static Bool VitaSaveScreen(ScreenPtr pScreen, int mode)
{
	(void)pScreen;
	(void)mode;
	return TRUE;
}

static void VitaDPMSSet(ScrnInfoPtr pScrn, int mode, int flags)
{
	(void)pScrn;
	(void)mode;
	(void)flags;
}

static void VitaLoadPalette(ScrnInfoPtr pScrn, int numColors, int *indices,
			    LOCO *colors, VisualPtr pVisual)
{
	(void)pScrn;
	(void)numColors;
	(void)indices;
	(void)colors;
	(void)pVisual;
}

static Bool VitaCloseScreen(ScreenPtr pScreen)
{
	ScrnInfoPtr pScrn = xf86ScreenToScrn(pScreen);
	VitaPtr v = VITAPTR(pScrn);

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
		struct vita_drm_mode_destroy_dumb dreq = { v->vram_handle };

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

static void VitaFreeScreen(ScrnInfoPtr pScrn)
{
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

static Bool VitaPreInit(ScrnInfoPtr pScrn, int flags)
{
	VitaPtr v;
	EntityInfoPtr pEnt;
	rgb defaultWeight = { 0, 0, 0 };
	Gamma zeros = { 0.0, 0.0, 0.0 };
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
	devpath = xf86GetOptValString(v->Options, OPTION_DRI_DEV);

#ifdef XSERVER_PLATFORM_BUS
	if (v->drm_fd < 0 && pEnt->location.type == BUS_PLATFORM && pEnt->location.id.plat) {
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
			xf86DrvMsg(pScrn->scrnIndex, X_ERROR,
				   "Failed to open %s: %s\n", devpath, strerror(errno));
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

	v->gpu_online = !v->no_accel && (vita_get_param(v->drm_fd, VITA_PARAM_GPU_ONLINE) != 0);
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
	pScrn->displayWidth = (mode->HDisplay + 15) & ~15;
	pScrn->videoRam = (int)(VITA_EXA_POOL_BYTES / 1024U);

	xf86PrintModes(pScrn);
	xf86SetDpi(pScrn, 96, 96);
	if (!xf86SetGamma(pScrn, zeros))
		return FALSE;

	if (!xf86LoadSubModule(pScrn, "fb"))
		return FALSE;

	xf86DrvMsg(pScrn->scrnIndex, X_INFO,
		   "Initialized %dx%d KMS + SGX543 (%s, CORE_ID=0x%08x, Xv_plane=%u)\n",
		   pScrn->virtualX, pScrn->virtualY,
		   v->gpu_online ? "PTLA 2D active" : "software",
		   v->core_id, v->ovl_plane_id);
	return TRUE;
}

static Bool VitaScreenInit(ScreenPtr pScreen, int argc, char **argv)
{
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
		xf86DrvMsg(pScrn->scrnIndex, X_ERROR,
			   "ADDFB failed: %s\n", strerror(errno));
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

	if (!fbScreenInit(pScreen, v->vram_map,
			  pScrn->virtualX, pScrn->virtualY,
			  pScrn->xDpi, pScrn->yDpi,
			  pScrn->displayWidth, pScrn->bitsPerPixel))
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
	xf86SetBackingStore(pScreen);
	xf86SetSilkenMouse(pScreen);
	miDCInitialize(pScreen, xf86GetPointerScreenFuncs());

	if (!miCreateDefColormap(pScreen))
		return FALSE;
	if (!xf86HandleColormaps(pScreen, 256, 8, VitaLoadPalette, NULL,
				 CMAP_PALETTED_TRUECOLOR | CMAP_RELOAD_ON_MODE_SWITCH))
		return FALSE;

	xf86DPMSInit(pScreen, VitaDPMSSet, 0);
	VitaInitVideo(pScreen);

	pScrn->vtSema = TRUE;
	pScreen->SaveScreen = VitaSaveScreen;
	v->CloseScreen = pScreen->CloseScreen;
	pScreen->CloseScreen = VitaCloseScreen;

	return TRUE;
}

static void VitaBindScrnHooks(ScrnInfoPtr pScrn)
{
	pScrn->driverVersion = VITA_DRIVER_VERSION;
	pScrn->driverName    = VITA_DRIVER_NAME;
	pScrn->name          = VITA_DRV_NAME;
	pScrn->Probe         = NULL;
	pScrn->PreInit       = VitaPreInit;
	pScrn->ScreenInit    = VitaScreenInit;
	pScrn->SwitchMode    = VitaSwitchMode;
	pScrn->AdjustFrame   = VitaAdjustFrame;
	pScrn->EnterVT       = VitaEnterVT;
	pScrn->LeaveVT       = VitaLeaveVT;
	pScrn->FreeScreen    = VitaFreeScreen;
	pScrn->ValidMode     = VitaValidMode;
}

static void VitaIdentify(int flags)
{
	(void)flags;
	xf86PrintChipsets(VITA_DRV_NAME,
			  "PlayStation Vita IFTU KMS + SGX543 PTLA 2D + Xv Driver",
			  VitaChipsets);
}

static const OptionInfoRec *VitaAvailableOptions(int chipid, int bustype)
{
	(void)chipid;
	(void)bustype;
	return VitaOptions;
}

static Bool VitaDriverFunc(ScrnInfoPtr pScrn, xorgDriverFuncOp op, void *data)
{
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
			      struct xf86_platform_device *dev, intptr_t match_data)
{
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

static Bool VitaProbe(DriverPtr drv, int flags)
{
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
		ScrnInfoPtr pScrn = xf86ConfigFbEntity(NULL, 0, entity,
						       NULL, NULL, NULL, NULL);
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
	VITA_DRIVER_NAME,
	MODULEVENDORSTRING,
	MODINFOSTRING1,
	MODINFOSTRING2,
	XORG_VERSION_CURRENT,
	VITA_VERSION_MAJOR,
	VITA_VERSION_MINOR,
	VITA_VERSION_PATCH,
	ABI_CLASS_VIDEODRV,
	ABI_VIDEODRV_VERSION,
	MOD_CLASS_VIDEODRV,
	{ 0, 0, 0, 0 }
};

static void *VitaSetup(void *module, void *opts, int *errmaj, int *errmin)
{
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

_X_EXPORT XF86ModuleData vitaModuleData = {
	&VitaVersRec,
	VitaSetup,
	NULL
};
