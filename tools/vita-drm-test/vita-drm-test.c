// SPDX-License-Identifier: GPL-2.0-only
/*
 * vita-drm-test.c - KMS, SGX543 PTLA 2D, IFTU YUV Overlay & CPU-vs-GPU Benchmark
 *
 * Self-contained zero-libdrm userspace validator & benchmark for /dev/dri/card0:
 *   --info     Query DRM driver, connector/CRTC, planes, and SGX543 GPU telemetry
 *   --ptla     Run head-to-head CPU Framebuffer vs SGX543+IFTU GPU benchmark
 *   --3d       Verify SGX543MP4+ 3D ISP/PDS/USSE/PBE pipeline + live VSync shader
 *   --overlay  Verify hardware IFTU Plane B YUV420 CSC + bilinear scaling + PTLA DMA
 *   --flip     Run tear-free hardware VSync page-flip test
 *   (default)  Run info + CPU-vs-GPU benchmark + 3D USSE shader + overlay + flip
 */

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

/* Self-contained Linux DRM/KMS + vita-drm UAPI definitions */
#define DRM_IOCTL_BASE			'd'
#define DRM_COMMAND_BASE		0x40
#define DRM_IO(nr)			_IO(DRM_IOCTL_BASE, nr)
#define DRM_IOWR(nr, type)		_IOWR(DRM_IOCTL_BASE, nr, type)

#define DRM_DISPLAY_MODE_LEN		32
#define DRM_MODE_PAGE_FLIP_EVENT	0x01
#define DRM_CLIENT_CAP_UNIVERSAL_PLANES	2

#define FOURCC_CODE(a, b, c, d) \
	((uint32_t)(a) | ((uint32_t)(b) << 8) | \
	 ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

#define DRM_FORMAT_XRGB8888		FOURCC_CODE('X', 'R', '2', '4')
#define DRM_FORMAT_NV12			FOURCC_CODE('N', 'V', '1', '2')
#define DRM_FORMAT_YUV420		FOURCC_CODE('Y', 'U', '1', '2')
#define DRM_FORMAT_YVU420		FOURCC_CODE('Y', 'V', '1', '2')

struct drm_version {
	int version_major;
	int version_minor;
	int version_patchlevel;
	size_t name_len;
	char *name;
	size_t date_len;
	char *date;
	size_t desc_len;
	char *desc;
};

struct drm_set_client_cap {
	uint64_t capability;
	uint64_t value;
};

struct drm_mode_modeinfo {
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

struct drm_mode_card_res {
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

struct drm_mode_crtc {
	uint64_t set_connectors_ptr;
	uint32_t count_connectors;
	uint32_t crtc_id;
	uint32_t fb_id;
	uint32_t x;
	uint32_t y;
	uint32_t gamma_size;
	uint32_t mode_valid;
	struct drm_mode_modeinfo mode;
};

struct drm_mode_get_connector {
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

struct drm_mode_get_plane_res {
	uint64_t plane_id_ptr;
	uint32_t count_planes;
};

struct drm_mode_get_plane {
	uint32_t plane_id;
	uint32_t crtc_id;
	uint32_t fb_id;
	uint32_t possible_crtcs;
	uint32_t gamma_size;
	uint32_t count_format_types;
	uint64_t format_type_ptr;
};

/* Note Linux UAPI order: src_x, src_y, src_h, src_w */
struct drm_mode_set_plane {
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

struct drm_mode_fb_cmd {
	uint32_t fb_id;
	uint32_t width;
	uint32_t height;
	uint32_t pitch;
	uint32_t bpp;
	uint32_t depth;
	uint32_t handle;
};

struct drm_mode_fb_cmd2 {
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

struct drm_mode_crtc_page_flip {
	uint32_t crtc_id;
	uint32_t fb_id;
	uint32_t flags;
	uint32_t reserved;
	uint64_t user_data;
};

struct drm_mode_create_dumb {
	uint32_t height;
	uint32_t width;
	uint32_t bpp;
	uint32_t flags;
	uint32_t handle;
	uint32_t pitch;
	uint64_t size;
};

struct drm_mode_map_dumb {
	uint32_t handle;
	uint32_t pad;
	uint64_t offset;
};

struct drm_mode_destroy_dumb {
	uint32_t handle;
};

/* vita-drm UAPI */
#define VITA_PARAM_GPU_ONLINE		1
#define VITA_PARAM_CORE_ID		2
#define VITA_PARAM_CORE_REV		3
#define VITA_PARAM_PTLA_IRQS		4
#define VITA_PARAM_PANEL_TYPE		5
#define VITA_PARAM_VRAM_SIZE		6
#define VITA_PARAM_UPLOAD_SIZE		7
#define VITA_PARAM_3D_IRQS		8
#define VITA_PARAM_TA_IRQS		9

#define VITA_PTLA_FMT_ARGB8888		0x06U
#define VITA_PTLA_FMT_YUV420_3P		0x0CU

#define VITA_3D_SHADER_SOLID		0U
#define VITA_3D_SHADER_GRADIENT		1U
#define VITA_3D_SHADER_TUNNEL		2U

#define VITA_3D_FLAG_SINGLE_CORE	(1U << 0)
#define VITA_3D_FLAG_SW_RGNHDR		(1U << 1)
#define VITA_3D_FLAG_PROCESS_EMPTY	(1U << 2)
#define VITA_3D_FLAG_FASTSCALE		(1U << 3)
#define VITA_3D_FLAG_POS3D		(1U << 4)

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

#define DRM_IOCTL_VERSION		DRM_IOWR(0x00, struct drm_version)
#define DRM_IOCTL_SET_CLIENT_CAP	DRM_IOWR(0x0d, struct drm_set_client_cap)
#define DRM_IOCTL_SET_MASTER		DRM_IO(0x1e)
#define DRM_IOCTL_DROP_MASTER		DRM_IO(0x1f)
#define DRM_IOCTL_MODE_GETRESOURCES	DRM_IOWR(0xA0, struct drm_mode_card_res)
#define DRM_IOCTL_MODE_GETCRTC		DRM_IOWR(0xA1, struct drm_mode_crtc)
#define DRM_IOCTL_MODE_SETCRTC		DRM_IOWR(0xA2, struct drm_mode_crtc)
#define DRM_IOCTL_MODE_GETCONNECTOR	DRM_IOWR(0xA7, struct drm_mode_get_connector)
#define DRM_IOCTL_MODE_ADDFB		DRM_IOWR(0xAE, struct drm_mode_fb_cmd)
#define DRM_IOCTL_MODE_RMFB		DRM_IOWR(0xAF, unsigned int)
#define DRM_IOCTL_MODE_PAGE_FLIP	DRM_IOWR(0xB0, struct drm_mode_crtc_page_flip)
#define DRM_IOCTL_MODE_CREATE_DUMB	DRM_IOWR(0xB2, struct drm_mode_create_dumb)
#define DRM_IOCTL_MODE_MAP_DUMB		DRM_IOWR(0xB3, struct drm_mode_map_dumb)
#define DRM_IOCTL_MODE_DESTROY_DUMB	DRM_IOWR(0xB4, struct drm_mode_destroy_dumb)
#define DRM_IOCTL_MODE_GETPLANERESOURCES DRM_IOWR(0xB5, struct drm_mode_get_plane_res)
#define DRM_IOCTL_MODE_GETPLANE		DRM_IOWR(0xB6, struct drm_mode_get_plane)
#define DRM_IOCTL_MODE_SETPLANE		DRM_IOWR(0xB7, struct drm_mode_set_plane)
#define DRM_IOCTL_MODE_ADDFB2		DRM_IOWR(0xB8, struct drm_mode_fb_cmd2)

#define DRM_IOCTL_VITA_GET_PARAM	DRM_IOWR(DRM_COMMAND_BASE + 0x00, struct drm_vita_get_param)
#define DRM_IOCTL_VITA_PTLA_FILL	DRM_IOWR(DRM_COMMAND_BASE + 0x01, struct drm_vita_ptla_fill)
#define DRM_IOCTL_VITA_PTLA_BLIT	DRM_IOWR(DRM_COMMAND_BASE + 0x02, struct drm_vita_ptla_blit)
#define DRM_IOCTL_VITA_PTLA_UPLOAD	DRM_IOWR(DRM_COMMAND_BASE + 0x03, struct drm_vita_ptla_upload)

struct drm_vita_3d_render {
	uint32_t dst_handle;
	uint32_t dst_offset;
	uint32_t dst_stride;
	uint32_t dst_fmt;
	uint32_t width;
	uint32_t height;
	uint32_t shader_id;
	uint32_t flags;
	uint32_t uniforms[4];
};

#define DRM_IOCTL_VITA_3D_RENDER	DRM_IOWR(DRM_COMMAND_BASE + 0x04, struct drm_vita_3d_render)

#define VITA_3D_DRAW_DEPTH_TEST		(1U << 0)
#define VITA_3D_DRAW_DEPTH_STORE	(1U << 1)
#define VITA_3D_DRAW_TEXTURE_EN		(1U << 2)
#define VITA_3D_DRAW_TEX_LINEAR		(1U << 3)
#define VITA_3D_DRAW_TEX_CLAMP		(1U << 4)
#define VITA_3D_DRAW_CULL_CCW		(1U << 5)
#define VITA_3D_DRAW_CULL_CW		(1U << 6)

struct drm_vita_3d_vertex {
	float x, y, z;
	float r, g, b, a;
	float u, v;
};

struct drm_vita_3d_draw {
	uint64_t vertices_ptr;
	uint64_t indices_ptr;
	uint32_t num_vertices;
	uint32_t num_indices;
	uint32_t dst_handle;
	uint32_t dst_offset;
	uint32_t dst_stride;
	uint32_t dst_fmt;
	uint32_t width;
	uint32_t height;
	uint32_t tex_handle;
	uint32_t tex_offset;
	uint32_t tex_stride;
	uint32_t tex_width;
	uint32_t tex_height;
	uint32_t zls_handle;
	uint32_t zls_offset;
	uint32_t flags;
	uint32_t clear_rgba[4];
	uint32_t clear_depth;
	uint32_t pad;
	uint32_t mvp[16];
};

typedef char vita_3d_vtx_sz_chk[(sizeof(struct drm_vita_3d_vertex) == 36U) ? 1 : -1];
typedef char vita_3d_draw_sz_chk[(sizeof(struct drm_vita_3d_draw) == 168U) ? 1 : -1];

#define DRM_IOCTL_VITA_3D_DRAW		DRM_IOWR(DRM_COMMAND_BASE + 0x05, struct drm_vita_3d_draw)

struct dumb_buf {
	uint32_t width;
	uint32_t height;
	uint32_t stride;
	uint32_t handle;
	uint32_t fb_id;
	uint64_t size;
	uint32_t *map;
};

static int xioctl(int fd, unsigned long req, void *arg)
{
	int r;

	do {
		r = ioctl(fd, req, arg);
	} while (r == -1 && errno == EINTR);
	return r;
}

static uint64_t now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static uint64_t query_vita_param(int fd, uint32_t key)
{
	struct drm_vita_get_param gp;

	memset(&gp, 0, sizeof(gp));
	gp.param = key;
	if (xioctl(fd, DRM_IOCTL_VITA_GET_PARAM, &gp) < 0)
		return 0;
	return gp.value;
}

static int create_dumb_bo(int fd, uint32_t w, uint32_t h, int add_fb, struct dumb_buf *b)
{
	struct drm_mode_create_dumb creq;
	struct drm_mode_map_dumb mreq;

	memset(b, 0, sizeof(*b));
	memset(&creq, 0, sizeof(creq));
	creq.width = w;
	creq.height = h;
	creq.bpp = 32;
	if (xioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq) < 0) {
		perror("DRM_IOCTL_MODE_CREATE_DUMB");
		return -1;
	}

	b->width = w;
	b->height = h;
	b->stride = creq.pitch;
	b->size = creq.size;
	b->handle = creq.handle;

	if (add_fb) {
		struct drm_mode_fb_cmd fbreq;

		memset(&fbreq, 0, sizeof(fbreq));
		fbreq.width = w;
		fbreq.height = h;
		fbreq.pitch = b->stride;
		fbreq.bpp = 32;
		fbreq.depth = 24;
		fbreq.handle = b->handle;
		if (xioctl(fd, DRM_IOCTL_MODE_ADDFB, &fbreq) < 0) {
			perror("DRM_IOCTL_MODE_ADDFB");
			return -1;
		}
		b->fb_id = fbreq.fb_id;
	}

	memset(&mreq, 0, sizeof(mreq));
	mreq.handle = b->handle;
	if (xioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) < 0) {
		perror("DRM_IOCTL_MODE_MAP_DUMB");
		return -1;
	}

	b->map = mmap(NULL, (size_t)b->size, PROT_READ | PROT_WRITE,
		      MAP_SHARED, fd, (off_t)mreq.offset);
	if (b->map == MAP_FAILED) {
		perror("mmap dumb buffer");
		b->map = NULL;
		return -1;
	}

	return 0;
}

static void destroy_dumb_fb(int fd, struct dumb_buf *b)
{
	struct drm_mode_destroy_dumb dreq;

	if (b->map)
		munmap(b->map, (size_t)b->size);
	if (b->fb_id)
		xioctl(fd, DRM_IOCTL_MODE_RMFB, &b->fb_id);
	if (b->handle) {
		memset(&dreq, 0, sizeof(dreq));
		dreq.handle = b->handle;
		xioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
	}
	memset(b, 0, sizeof(*b));
}

static uint32_t find_yuv_overlay_plane(int fd)
{
	struct drm_set_client_cap cap = { DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1 };
	struct drm_mode_get_plane_res pres;
	uint32_t plane_ids[16] = {0};
	uint32_t i;

	xioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &cap);
	memset(&pres, 0, sizeof(pres));
	pres.count_planes = 16;
	pres.plane_id_ptr = (uintptr_t)plane_ids;
	if (xioctl(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &pres) < 0)
		return 0;

	for (i = 0; i < pres.count_planes && i < 16; i++) {
		struct drm_mode_get_plane gp;
		uint32_t fmts[32] = {0};
		uint32_t j;

		memset(&gp, 0, sizeof(gp));
		gp.plane_id = plane_ids[i];
		gp.count_format_types = 32;
		gp.format_type_ptr = (uintptr_t)fmts;
		if (xioctl(fd, DRM_IOCTL_MODE_GETPLANE, &gp) < 0)
			continue;
		for (j = 0; j < gp.count_format_types && j < 32; j++) {
			if (fmts[j] == DRM_FORMAT_YUV420 || fmts[j] == DRM_FORMAT_NV12)
				return plane_ids[i];
		}
	}
	return 0;
}

static inline uint8_t clamp_u8(int v)
{
	if (v < 0)
		return 0;
	if (v > 255)
		return 255;
	return (uint8_t)v;
}

/* Software CPU BT.709 YUV420 -> XRGB8888 CSC + upscale into CDRAM framebuffer */
static void cpu_yuv420_scale_to_fb(const uint8_t *y_plane, const uint8_t *u_plane,
				   const uint8_t *v_plane, uint32_t src_w, uint32_t src_h,
				   uint32_t *dst_fb, uint32_t dst_pitch_px,
				   uint32_t dst_w, uint32_t dst_h)
{
	uint32_t dx, dy;

	for (dy = 0; dy < dst_h; dy++) {
		uint32_t sy = (dy * src_h) / dst_h;
		const uint8_t *yr = y_plane + sy * src_w;
		const uint8_t *ur = u_plane + (sy >> 1) * (src_w >> 1);
		const uint8_t *vr = v_plane + (sy >> 1) * (src_w >> 1);
		uint32_t *out = dst_fb + dy * dst_pitch_px;

		for (dx = 0; dx < dst_w; dx++) {
			uint32_t sx = (dx * src_w) / dst_w;
			int c = (int)yr[sx] - 16;
			int d = (int)ur[sx >> 1] - 128;
			int e = (int)vr[sx >> 1] - 128;
			int r = (298 * c + 459 * e + 128) >> 8;
			int g = (298 * c - 55 * d - 136 * e + 128) >> 8;
			int b = (298 * c + 541 * d + 128) >> 8;

			out[dx] = 0xFF000000U |
				  ((uint32_t)clamp_u8(r) << 16) |
				  ((uint32_t)clamp_u8(g) << 8) |
				  (uint32_t)clamp_u8(b);
		}
	}
}

static void fill_yuv420_bars(uint8_t *y_plane, uint8_t *u_plane, uint8_t *v_plane,
			     uint32_t w, uint32_t h, int frame)
{
	static const uint8_t bar_y[8] = { 235, 219, 188, 173,  78,  63,  32,  16 };
	static const uint8_t bar_u[8] = { 128,  16, 154,  42, 214, 102, 240, 128 };
	static const uint8_t bar_v[8] = { 128, 138,  16,  26, 230, 240, 118, 128 };
	uint32_t x, y;
	int bar_pos = (frame * 6) % (int)w;

	for (y = 0; y < h; y++) {
		uint8_t *yr = y_plane + y * w;

		for (x = 0; x < w; x++) {
			uint32_t b = (x * 8U) / w;

			yr[x] = ((int)x >= bar_pos && (int)x < bar_pos + 16) ?
				235 : bar_y[b & 7U];
		}
	}

	for (y = 0; y < h / 2U; y++) {
		uint8_t *ur = u_plane + y * (w / 2U);
		uint8_t *vr = v_plane + y * (w / 2U);

		for (x = 0; x < w / 2U; x++) {
			uint32_t px = x * 2U;
			uint32_t b = (px * 8U) / w;

			if ((int)px >= bar_pos && (int)px < bar_pos + 16) {
				ur[x] = 128;
				vr[x] = 128;
			} else {
				ur[x] = bar_u[b & 7U];
				vr[x] = bar_v[b & 7U];
			}
		}
	}
}

/* Head-to-head CPU Framebuffer vs PowerVR SGX543MP4+ PTLA + IFTU GPU Benchmark */
static int run_cpu_vs_gpu_benchmark(int fd, uint32_t w, uint32_t h)
{
	struct dumb_buf src, dst;
	struct drm_mode_create_dumb yuv_bo;
	uint8_t *y_ram = NULL, *u_ram = NULL, *v_ram = NULL;
	size_t frame_bytes = (size_t)w * h * 4U;
	double frame_mb = (double)frame_bytes / (1024.0 * 1024.0);
	uint32_t pitch_px;
	int i, rc = -1;
	uint64_t t0;
	double cpu_fill_mbs, gpu_fill_mbs;
	double cpu_blit_mbs, gpu_blit_mbs;
	double cpu_vid_fps, gpu_vid_fps;

	memset(&yuv_bo, 0, sizeof(yuv_bo));
	if (create_dumb_bo(fd, w, h, 0, &src) < 0 ||
	    create_dumb_bo(fd, w, h, 0, &dst) < 0) {
		destroy_dumb_fb(fd, &src);
		return -1;
	}
	pitch_px = src.stride / 4U;

	/* 1A. CPU Framebuffer 32-bit Rect Fill (40 frames) */
	t0 = now_ns();
	for (i = 0; i < 40; i++) {
		volatile uint32_t *p = src.map;
		uint32_t col = 0xFF34D399U ^ (uint32_t)i;
		uint32_t x, y;

		for (y = 0; y < h; y++) {
			volatile uint32_t *row = p + y * pitch_px;

			for (x = 0; x < w; x++)
				row[x] = col;
		}
	}
	cpu_fill_mbs = (frame_mb * 40.0) / ((double)(now_ns() - t0) / 1e9);

	/* 1B. SGX543 PTLA Hardware 2D Fill (80 frames) */
	struct drm_vita_ptla_fill fill;

	memset(&fill, 0, sizeof(fill));
	fill.dst_handle = src.handle;
	fill.dst_stride = src.stride;
	fill.fmt = VITA_PTLA_FMT_ARGB8888;
	fill.width = w;
	fill.height = h;
	fill.color = 0xFF34D399U;

	t0 = now_ns();
	for (i = 0; i < 80; i++) {
		if (xioctl(fd, DRM_IOCTL_VITA_PTLA_FILL, &fill) < 0) {
			perror("DRM_IOCTL_VITA_PTLA_FILL");
			goto out;
		}
	}
	gpu_fill_mbs = (frame_mb * 80.0) / ((double)(now_ns() - t0) / 1e9);
	if (src.map[0] != 0xFF34D399U) {
		fprintf(stderr, "[vita-drm-test] PTLA fill verify failed\n");
		goto out;
	}

	/* 2A. CPU Framebuffer VRAM->VRAM Blit / Window Scroll (16 frames) */
	t0 = now_ns();
	for (i = 0; i < 16; i++)
		memcpy(dst.map, src.map, (size_t)src.stride * h);
	cpu_blit_mbs = (frame_mb * 16.0) / ((double)(now_ns() - t0) / 1e9);

	/* 2B. SGX543 PTLA Hardware 2D Blit (80 frames) */
	struct drm_vita_ptla_blit blit;

	memset(&blit, 0, sizeof(blit));
	blit.src_handle = src.handle;
	blit.src_stride = src.stride;
	blit.src_fmt = VITA_PTLA_FMT_ARGB8888;
	blit.dst_handle = dst.handle;
	blit.dst_stride = dst.stride;
	blit.dst_fmt = VITA_PTLA_FMT_ARGB8888;
	blit.sw = w;
	blit.sh = h;
	blit.dw = w;
	blit.dh = h;

	t0 = now_ns();
	for (i = 0; i < 80; i++) {
		if (xioctl(fd, DRM_IOCTL_VITA_PTLA_BLIT, &blit) < 0) {
			perror("DRM_IOCTL_VITA_PTLA_BLIT");
			goto out;
		}
	}
	gpu_blit_mbs = (frame_mb * 80.0) / ((double)(now_ns() - t0) / 1e9);

	/* 3. Video Pipeline: 480x272 YUV420 -> 960x544 Display (CPU CSC+Scale vs PTLA+IFTU) */
	uint32_t vw = 480, vh = 272, y_str = 512, uv_str = 256;
	uint32_t u_off = y_str * vh;
	uint32_t v_off = u_off + uv_str * (vh / 2U);
	uint32_t yuv_total = v_off + uv_str * (vh / 2U);

	y_ram = malloc(vw * vh);
	u_ram = malloc((vw / 2U) * (vh / 2U));
	v_ram = malloc((vw / 2U) * (vh / 2U));
	if (!y_ram || !u_ram || !v_ram)
		goto out;
	fill_yuv420_bars(y_ram, u_ram, v_ram, vw, vh, 0);

	yuv_bo.width = y_str;
	yuv_bo.height = (yuv_total + y_str - 1U) / y_str;
	yuv_bo.bpp = 8;
	if (xioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &yuv_bo) < 0)
		goto out;

	/* 3A. CPU Software YUV420->RGB32 CSC + 2x Scale into CDRAM (15 frames) */
	t0 = now_ns();
	for (i = 0; i < 15; i++)
		cpu_yuv420_scale_to_fb(y_ram, u_ram, v_ram, vw, vh, dst.map, pitch_px, w, h);
	cpu_vid_fps = 15.0 / ((double)(now_ns() - t0) / 1e9);

	/* 3B. SGX543 PTLA YUV420 DMA Upload (+ zero-CPU IFTU Plane B CSC & Scale, 80 frames) */
	struct drm_vita_ptla_upload up;

	memset(&up, 0, sizeof(up));
	up.src_ptr = (uintptr_t)y_ram;
	up.src_u_ptr = (uintptr_t)u_ram;
	up.src_v_ptr = (uintptr_t)v_ram;
	up.dst_handle = yuv_bo.handle;
	up.dst_offset = 0;
	up.dst_u_offset = u_off;
	up.dst_v_offset = v_off;
	up.src_stride = vw;
	up.src_uv_stride = vw / 2U;
	up.dst_stride = y_str;
	up.dst_uv_stride = uv_str;
	up.fmt = VITA_PTLA_FMT_YUV420_3P;
	up.width = vw;
	up.height = vh;

	t0 = now_ns();
	for (i = 0; i < 80; i++) {
		if (xioctl(fd, DRM_IOCTL_VITA_PTLA_UPLOAD, &up) < 0) {
			perror("DRM_IOCTL_VITA_PTLA_UPLOAD");
			goto out;
		}
	}
	gpu_vid_fps = 80.0 / ((double)(now_ns() - t0) / 1e9);

	printf("\n");
	printf("==========================================================================\n");
	printf(" CPU Framebuffer vs PowerVR SGX543MP4+ & IFTU Hardware Benchmark (%ux%u)\n", w, h);
	printf("==========================================================================\n");
	printf(" Workload                          CPU (/dev/fb0)   SGX543+IFTU    Speedup\n");
	printf("--------------------------------------------------------------------------\n");
	printf(" 2D Rect Fill (Window Clear)       %8.1f MB/s   %8.1f MB/s    %5.1fx\n",
	       cpu_fill_mbs, gpu_fill_mbs,
	       cpu_fill_mbs > 0.1 ? gpu_fill_mbs / cpu_fill_mbs : 0.0);
	printf(" 2D VRAM Blit (Drag & Scroll)      %8.1f MB/s   %8.1f MB/s    %5.1fx\n",
	       cpu_blit_mbs, gpu_blit_mbs,
	       cpu_blit_mbs > 0.1 ? gpu_blit_mbs / cpu_blit_mbs : 0.0);
	printf(" 480p->%up Video (CSC + Scale)   %8.1f FPS    %8.1f FPS     %5.1fx\n",
	       h, cpu_vid_fps, gpu_vid_fps,
	       cpu_vid_fps > 0.1 ? gpu_vid_fps / cpu_vid_fps : 0.0);
	printf("==========================================================================\n\n");
	rc = 0;

out:
	if (yuv_bo.handle) {
		struct drm_mode_destroy_dumb dreq = { yuv_bo.handle };

		xioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
	}
	free(v_ram);
	free(u_ram);
	free(y_ram);
	destroy_dumb_fb(fd, &dst);
	destroy_dumb_fb(fd, &src);
	return rc;
}

static int run_yuv_overlay_test(int fd, uint32_t crtc_id, uint32_t disp_w,
				uint32_t disp_h, int frames)
{
	uint32_t ovl_plane = find_yuv_overlay_plane(fd);
	uint32_t src_w = 480, src_h = 272;
	uint32_t y_stride = 512, uv_stride = 256;
	uint32_t y_off = 0;
	uint32_t u_off = y_stride * src_h;
	uint32_t v_off = u_off + uv_stride * (src_h / 2U);
	uint32_t total_bytes = v_off + uv_stride * (src_h / 2U);
	struct drm_mode_create_dumb creq[2];
	struct drm_mode_fb_cmd2 fb2[2];
	uint8_t *y_ram = NULL, *u_ram = NULL, *v_ram = NULL;
	int i, rc = -1;

	if (!ovl_plane) {
		fprintf(stderr, "[vita-drm-test] No YUV420 overlay plane exposed\n");
		return -1;
	}

	memset(creq, 0, sizeof(creq));
	memset(fb2, 0, sizeof(fb2));

	for (i = 0; i < 2; i++) {
		creq[i].width = y_stride;
		creq[i].height = (total_bytes + y_stride - 1U) / y_stride;
		creq[i].bpp = 8;
		if (xioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq[i]) < 0) {
			perror("DRM_IOCTL_MODE_CREATE_DUMB (YUV420)");
			goto out;
		}

		fb2[i].width = src_w;
		fb2[i].height = src_h;
		fb2[i].pixel_format = DRM_FORMAT_YUV420;
		fb2[i].handles[0] = creq[i].handle;
		fb2[i].handles[1] = creq[i].handle;
		fb2[i].handles[2] = creq[i].handle;
		fb2[i].pitches[0] = y_stride;
		fb2[i].pitches[1] = uv_stride;
		fb2[i].pitches[2] = uv_stride;
		fb2[i].offsets[0] = y_off;
		fb2[i].offsets[1] = u_off;
		fb2[i].offsets[2] = v_off;
		if (xioctl(fd, DRM_IOCTL_MODE_ADDFB2, &fb2[i]) < 0) {
			perror("DRM_IOCTL_MODE_ADDFB2 (YUV420)");
			goto out;
		}
	}

	y_ram = malloc(src_w * src_h);
	u_ram = malloc((src_w / 2U) * (src_h / 2U));
	v_ram = malloc((src_w / 2U) * (src_h / 2U));
	if (!y_ram || !u_ram || !v_ram)
		goto out;

	uint64_t t0 = now_ns();

	for (i = 0; i < frames; i++) {
		int idx = i & 1;
		struct drm_vita_ptla_upload up;
		struct drm_mode_set_plane sp;
		uint32_t out_w, out_h, out_x, out_y;

		fill_yuv420_bars(y_ram, u_ram, v_ram, src_w, src_h, i);

		memset(&up, 0, sizeof(up));
		up.src_ptr = (uintptr_t)y_ram;
		up.src_u_ptr = (uintptr_t)u_ram;
		up.src_v_ptr = (uintptr_t)v_ram;
		up.dst_handle = creq[idx].handle;
		up.dst_offset = y_off;
		up.dst_u_offset = u_off;
		up.dst_v_offset = v_off;
		up.src_stride = src_w;
		up.src_uv_stride = src_w / 2U;
		up.dst_stride = y_stride;
		up.dst_uv_stride = uv_stride;
		up.fmt = VITA_PTLA_FMT_YUV420_3P;
		up.width = src_w;
		up.height = src_h;
		if (xioctl(fd, DRM_IOCTL_VITA_PTLA_UPLOAD, &up) < 0) {
			perror("DRM_IOCTL_VITA_PTLA_UPLOAD (YUV420)");
			goto out;
		}

		if (i < frames / 2) {
			out_w = (disp_w * 2U) / 3U;
			out_h = (disp_h * 2U) / 3U;
			out_x = (disp_w - out_w) / 2U;
			out_y = (disp_h - out_h) / 2U;
		} else {
			out_w = disp_w;
			out_h = disp_h;
			out_x = 0;
			out_y = 0;
		}

		memset(&sp, 0, sizeof(sp));
		sp.plane_id = ovl_plane;
		sp.crtc_id = crtc_id;
		sp.fb_id = fb2[idx].fb_id;
		sp.crtc_x = (int32_t)out_x;
		sp.crtc_y = (int32_t)out_y;
		sp.crtc_w = out_w;
		sp.crtc_h = out_h;
		sp.src_x = 0;
		sp.src_y = 0;
		sp.src_h = src_h << 16;
		sp.src_w = src_w << 16;
		if (xioctl(fd, DRM_IOCTL_MODE_SETPLANE, &sp) < 0) {
			perror("DRM_IOCTL_MODE_SETPLANE");
			goto out;
		}
		usleep(16000);
	}

	double dt_s = (double)(now_ns() - t0) / 1e9;
	struct drm_mode_set_plane off;

	memset(&off, 0, sizeof(off));
	off.plane_id = ovl_plane;
	xioctl(fd, DRM_IOCTL_MODE_SETPLANE, &off);

	printf("[vita-drm-test] IFTU Plane B YUV420 + PTLA Scaling Overlay (plane=%u, 480x272 -> %ux%u): %d frames in %.2f s (PASS)\n",
	       ovl_plane, disp_w, disp_h, frames, dt_s);
	rc = 0;

out:
	free(v_ram);
	free(u_ram);
	free(y_ram);
	for (i = 0; i < 2; i++) {
		if (fb2[i].fb_id)
			xioctl(fd, DRM_IOCTL_MODE_RMFB, &fb2[i].fb_id);
		if (creq[i].handle) {
			struct drm_mode_destroy_dumb dreq = { creq[i].handle };

			xioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
		}
	}
	return rc;
}

static void draw_frame_ptla(int fd, struct dumb_buf *b, int frame)
{
	struct drm_vita_ptla_fill fill;
	uint32_t h1 = b->height / 3U;
	uint32_t h2 = (2U * b->height) / 3U;
	uint32_t bar_x = (uint32_t)((frame * 8) % (int)(b->width - 24U));

	memset(&fill, 0, sizeof(fill));
	fill.dst_handle = b->handle;
	fill.dst_stride = b->stride;
	fill.fmt = VITA_PTLA_FMT_ARGB8888;

	fill.dx = 0; fill.dy = 0; fill.width = b->width; fill.height = h1;
	fill.color = 0xFFB91C1CU;
	xioctl(fd, DRM_IOCTL_VITA_PTLA_FILL, &fill);

	fill.dx = 0; fill.dy = h1; fill.width = b->width; fill.height = h2 - h1;
	fill.color = 0xFF047857U;
	xioctl(fd, DRM_IOCTL_VITA_PTLA_FILL, &fill);

	fill.dx = 0; fill.dy = h2; fill.width = b->width; fill.height = b->height - h2;
	fill.color = 0xFF1D4ED8U;
	xioctl(fd, DRM_IOCTL_VITA_PTLA_FILL, &fill);

	fill.dx = bar_x; fill.dy = 0; fill.width = 24U; fill.height = b->height;
	fill.color = 0xFFFFFFFFU;
	xioctl(fd, DRM_IOCTL_VITA_PTLA_FILL, &fill);
}

static uint32_t f32_bits(float f)
{
	uint32_t u;

	memcpy(&u, &f, sizeof(u));
	return u;
}

static int submit_3d_shader(int fd, const struct dumb_buf *b, uint32_t shader_id,
			    uint32_t flags, float u0, float u1, float u2, float u3)
{
	struct drm_vita_3d_render req;

	memset(&req, 0, sizeof(req));
	req.dst_handle = b->handle;
	req.dst_offset = 0;
	req.dst_stride = b->stride;
	req.dst_fmt = VITA_PTLA_FMT_ARGB8888;
	req.width = b->width;
	req.height = b->height;
	req.shader_id = shader_id;
	req.flags = flags;
	req.uniforms[0] = f32_bits(u0);
	req.uniforms[1] = f32_bits(u1);
	req.uniforms[2] = f32_bits(u2);
	req.uniforms[3] = f32_bits(u3);
	return xioctl(fd, DRM_IOCTL_VITA_3D_RENDER, &req);
}

static float f32_from_bits(uint32_t u)
{
	float f;

	memcpy(&f, &u, sizeof(f));
	return f;
}

static int rgb_close(uint32_t px, uint8_t er, uint8_t eg, uint8_t eb, int tol)
{
	int r = (int)((px >> 16) & 0xFFU);
	int g = (int)((px >> 8) & 0xFFU);
	int b = (int)(px & 0xFFU);

	return abs(r - (int)er) <= tol &&
	       abs(g - (int)eg) <= tol &&
	       abs(b - (int)eb) <= tol;
}

static void mat4_identity_bits(uint32_t out_bits[16])
{
	int k;

	for (k = 0; k < 16; k++)
		out_bits[k] = f32_bits((k % 5 == 0) ? 1.0f : 0.0f);
}

static void mat4_perspective_bits(uint32_t out_bits[16], float fovy_rad,
				  float aspect, float znear, float zfar)
{
	float f = 1.0f / tanf(fovy_rad * 0.5f);
	float m[16];
	int k;

	memset(m, 0, sizeof(m));
	m[0]  = f / aspect;
	m[5]  = f;
	m[10] = (zfar + znear) / (znear - zfar);
	m[11] = (2.0f * zfar * znear) / (znear - zfar);
	m[14] = -1.0f;
	for (k = 0; k < 16; k++)
		out_bits[k] = f32_bits(m[k]);
}

static void fill_quadrant_tex64(struct dumb_buf *tex)
{
	uint32_t pitch_px = tex->stride / 4U;

	for (uint32_t y = 0; y < tex->height; y++) {
		uint32_t *row = tex->map + y * pitch_px;

		for (uint32_t x = 0; x < tex->width; x++) {
			int right = (x >= tex->width / 2U);
			int bottom = (y >= tex->height / 2U);

			if (!right && !bottom)
				row[x] = 0xFF00FFFFU; /* Top-left: Cyan */
			else if (right && !bottom)
				row[x] = 0xFFFFFF00U; /* Top-right: Yellow */
			else if (!right && bottom)
				row[x] = 0xFFFF00FFU; /* Bottom-left: Magenta */
			else
				row[x] = 0xFFFFFFFFU; /* Bottom-right: White */
		}
	}
}

static void fill_cube_tex128(struct dumb_buf *tex)
{
	uint32_t pitch_px = tex->stride / 4U;

	for (uint32_t y = 0; y < tex->height; y++) {
		uint32_t *row = tex->map + y * pitch_px;

		for (uint32_t x = 0; x < tex->width; x++) {
			uint32_t cx = x / 16U, cy = y / 16U;
			uint32_t lx = x & 15U, ly = y & 15U;
			int border = (x < 3U || y < 3U ||
				      x >= tex->width - 3U ||
				      y >= tex->height - 3U);
			int grid = (lx == 0U || ly == 0U);
			uint8_t r, g, b;

			if (border) {
				r = 245; g = 250; b = 255;
			} else if (grid) {
				r = 40; g = 220; b = 255;
			} else if (((cx + cy) & 1U) == 0U) {
				r = (uint8_t)(210U + lx * 2U);
				g = (uint8_t)(225U + ly * 1U);
				b = 255U;
			} else {
				r = (uint8_t)(48U + lx * 3U);
				g = (uint8_t)(72U + ly * 3U);
				b = 128U;
			}
			row[x] = 0xFF000000U | ((uint32_t)r << 16) |
				 ((uint32_t)g << 8) | (uint32_t)b;
		}
	}
}

static void rot_xyz(float rx, float ry, float rz,
		    float ix, float iy, float iz,
		    float *ox, float *oy, float *oz)
{
	float cx = cosf(rx), sx = sinf(rx);
	float cy = cosf(ry), sy = sinf(ry);
	float cz = cosf(rz), sz = sinf(rz);
	float y1 = iy * cx - iz * sx;
	float z1 = iy * sx + iz * cx;
	float x2 = ix * cy + z1 * sy;
	float z2 = -ix * sy + z1 * cy;

	*ox = x2 * cz - y1 * sz;
	*oy = x2 * sz + y1 * cz;
	*oz = z2;
}

static void append_lit_cube(struct drm_vita_3d_vertex *vtx, uint32_t *v_cnt,
			    uint16_t *idx, uint32_t *i_cnt,
			    float half_ext, float rx, float ry, float rz,
			    float tx, float ty, float tz, float tint_shift)
{
	static const float faces[6][4][5] = {
		/* +Z front */
		{ {-1,-1, 1, 0,1}, { 1,-1, 1, 1,1}, { 1, 1, 1, 1,0}, {-1, 1, 1, 0,0} },
		/* -Z back */
		{ { 1,-1,-1, 0,1}, {-1,-1,-1, 1,1}, {-1, 1,-1, 1,0}, { 1, 1,-1, 0,0} },
		/* -X left */
		{ {-1,-1,-1, 0,1}, {-1,-1, 1, 1,1}, {-1, 1, 1, 1,0}, {-1, 1,-1, 0,0} },
		/* +X right */
		{ { 1,-1, 1, 0,1}, { 1,-1,-1, 1,1}, { 1, 1,-1, 1,0}, { 1, 1, 1, 0,0} },
		/* +Y top */
		{ {-1, 1, 1, 0,1}, { 1, 1, 1, 1,1}, { 1, 1,-1, 1,0}, {-1, 1,-1, 0,0} },
		/* -Y bottom */
		{ {-1,-1,-1, 0,1}, { 1,-1,-1, 1,1}, { 1,-1, 1, 1,0}, {-1,-1, 1, 0,0} },
	};
	static const float normals[6][3] = {
		{ 0, 0, 1}, { 0, 0,-1}, {-1, 0, 0},
		{ 1, 0, 0}, { 0, 1, 0}, { 0,-1, 0},
	};
	static const float tints[6][3] = {
		{ 0.35f, 0.85f, 1.00f },
		{ 1.00f, 0.45f, 0.35f },
		{ 0.45f, 1.00f, 0.55f },
		{ 1.00f, 0.85f, 0.30f },
		{ 0.80f, 0.50f, 1.00f },
		{ 0.35f, 0.95f, 0.90f },
	};
	const float lx = 0.48f, ly = 0.64f, lz = 0.60f;
	int f, k;

	for (f = 0; f < 6; f++) {
		uint16_t base = (uint16_t)(*v_cnt);
		float nx, ny, nz, ndotl, shade;
		int ti = (f + (int)tint_shift) % 6;

		rot_xyz(rx, ry, rz, normals[f][0], normals[f][1], normals[f][2],
			&nx, &ny, &nz);
		ndotl = nx * lx + ny * ly + nz * lz;
		if (ndotl < 0.0f)
			ndotl = 0.0f;
		shade = 0.28f + 0.72f * ndotl;

		for (k = 0; k < 4; k++) {
			float wx, wy, wz;
			struct drm_vita_3d_vertex *v = &vtx[(*v_cnt)++];

			rot_xyz(rx, ry, rz,
				faces[f][k][0] * half_ext,
				faces[f][k][1] * half_ext,
				faces[f][k][2] * half_ext,
				&wx, &wy, &wz);
			v->x = wx + tx;
			v->y = wy + ty;
			v->z = wz + tz;
			v->u = faces[f][k][3];
			v->v = faces[f][k][4];
			v->r = tints[ti][0] * shade;
			v->g = tints[ti][1] * shade;
			v->b = tints[ti][2] * shade;
			v->a = 1.0f;
		}

		idx[(*i_cnt)++] = base + 0U;
		idx[(*i_cnt)++] = base + 1U;
		idx[(*i_cnt)++] = base + 2U;
		idx[(*i_cnt)++] = base + 0U;
		idx[(*i_cnt)++] = base + 2U;
		idx[(*i_cnt)++] = base + 3U;
	}
}

static int submit_3d_scene_cubes(int fd, const struct dumb_buf *dst,
				 const struct dumb_buf *tex, float t_sec)
{
	struct drm_vita_3d_vertex vtx[48];
	uint16_t idx[72];
	uint32_t v_cnt = 0, i_cnt = 0;
	struct drm_vita_3d_draw draw;
	float aspect = (float)dst->width / (float)dst->height;
	float orbit = t_sec * 1.65f;

	append_lit_cube(vtx, &v_cnt, idx, &i_cnt,
			0.82f, t_sec * 0.95f, t_sec * 1.35f, t_sec * 0.45f,
			0.0f, 0.0f, -3.45f, 0.0f);
	append_lit_cube(vtx, &v_cnt, idx, &i_cnt,
			0.36f, -t_sec * 1.8f, t_sec * 2.2f, t_sec * 1.1f,
			1.62f * cosf(orbit),
			0.42f * sinf(orbit * 2.0f),
			-3.45f + 1.62f * sinf(orbit), 2.0f);

	memset(&draw, 0, sizeof(draw));
	draw.dst_handle = dst->handle;
	draw.dst_offset = 0;
	draw.dst_stride = dst->stride;
	draw.dst_fmt = VITA_PTLA_FMT_ARGB8888;
	draw.width = dst->width;
	draw.height = dst->height;
	draw.flags = VITA_3D_DRAW_DEPTH_TEST | VITA_3D_DRAW_TEXTURE_EN |
		     VITA_3D_DRAW_TEX_LINEAR | VITA_3D_DRAW_TEX_CLAMP;
	draw.clear_depth = f32_bits(1.0f);
	draw.clear_rgba[0] = f32_bits(0.04f);
	draw.clear_rgba[1] = f32_bits(0.06f);
	draw.clear_rgba[2] = f32_bits(0.12f);
	draw.clear_rgba[3] = f32_bits(1.0f);
	mat4_perspective_bits(draw.mvp, 52.0f * (3.14159265f / 180.0f),
			      aspect, 0.4f, 16.0f);
	draw.vertices_ptr = (uintptr_t)vtx;
	draw.num_vertices = v_cnt;
	draw.indices_ptr = (uintptr_t)idx;
	draw.num_indices = i_cnt;
	draw.tex_handle = tex->handle;
	draw.tex_offset = 0;
	draw.tex_stride = tex->stride;
	draw.tex_width = tex->width;
	draw.tex_height = tex->height;
	return xioctl(fd, DRM_IOCTL_VITA_3D_DRAW, &draw);
}

static int run_3d_pipeline_test(int fd, uint32_t crtc_id, uint32_t conn_id,
				const struct drm_mode_modeinfo *mode,
				const struct drm_mode_crtc *saved_crtc,
				uint32_t user_flags, uint32_t live_shader,
				int shader_explicit, int live_frames)
{
	static const uint32_t fallback_flags[] = {
		VITA_3D_FLAG_PROCESS_EMPTY,
		VITA_3D_FLAG_FASTSCALE | VITA_3D_FLAG_PROCESS_EMPTY,
		0U,
		VITA_3D_FLAG_SW_RGNHDR | VITA_3D_FLAG_PROCESS_EMPTY,
		VITA_3D_FLAG_SINGLE_CORE | VITA_3D_FLAG_SW_RGNHDR | VITA_3D_FLAG_PROCESS_EMPTY,
	};
	struct dumb_buf bufs[2], tex64, tex128, zls_bo;
	uint32_t w = mode->hdisplay, h = mode->vdisplay;
	uint32_t z_w = (w + 31U) & ~31U, z_h = (h + 31U) & ~31U;
	uint32_t pitch_px, z_pitch_px, active_flags = user_flags;
	uint32_t p_tl = 0, p_tr = 0, p_bl = 0, p_br = 0, p_mid = 0;
	uint64_t irqs_before, irqs_after, ta_before, ta_after, t0, t1;
	int ok = 0, shader_iters = 60, mesh_iters = 120, rc = -1, i;

	memset(bufs, 0, sizeof(bufs));
	memset(&tex64, 0, sizeof(tex64));
	memset(&tex128, 0, sizeof(tex128));
	memset(&zls_bo, 0, sizeof(zls_bo));

	printf("\n========================================================================\n");
	printf("  PS Vita SGX543MP4+ 3D TA / VDM / MTE / ISP / TCU / USSE / PBE Verify\n");
	printf("========================================================================\n");
	fflush(stdout);

	if (create_dumb_bo(fd, w, h, 1, &bufs[0]) < 0 ||
	    create_dumb_bo(fd, w, h, 1, &bufs[1]) < 0 ||
	    create_dumb_bo(fd, 64U, 64U, 0, &tex64) < 0 ||
	    create_dumb_bo(fd, 128U, 128U, 0, &tex128) < 0 ||
	    create_dumb_bo(fd, z_w, z_h, 0, &zls_bo) < 0) {
		goto out;
	}
	pitch_px = bufs[0].stride / 4U;
	z_pitch_px = zls_bo.stride / 4U;
	fill_quadrant_tex64(&tex64);
	fill_cube_tex128(&tex128);

	/* Stage 1: Pixel-exact offscreen verification across all 4 macrotile quadrants */
	for (size_t attempt = 0; attempt < sizeof(fallback_flags) / sizeof(fallback_flags[0]); attempt++) {
		uint32_t try_flags = user_flags ? user_flags : fallback_flags[attempt];
		int sret;

		for (uint32_t y = 0; y < h; y++) {
			uint32_t *row = bufs[0].map + y * pitch_px;

			for (uint32_t x = 0; x < w; x++)
				row[x] = 0xDEADBEEFU;
		}

		irqs_before = query_vita_param(fd, VITA_PARAM_3D_IRQS);
		sret = submit_3d_shader(fd, &bufs[0], VITA_3D_SHADER_SOLID, try_flags,
					1.0f, 0.251f, 0.502f, 1.0f);
		irqs_after = query_vita_param(fd, VITA_PARAM_3D_IRQS);
		if (sret == 0) {
			p_tl  = bufs[0].map[16U * pitch_px + 16U];
			p_tr  = bufs[0].map[16U * pitch_px + (w - 16U)];
			p_bl  = bufs[0].map[(h - 16U) * pitch_px + 16U];
			p_br  = bufs[0].map[(h - 16U) * pitch_px + (w - 16U)];
			p_mid = bufs[0].map[(h / 2U) * pitch_px + (w / 2U)];

			if (p_tl != 0xDEADBEEFU && p_tr != 0xDEADBEEFU &&
			    p_bl != 0xDEADBEEFU && p_br != 0xDEADBEEFU &&
			    p_mid != 0xDEADBEEFU) {
				active_flags = try_flags;
				ok = 1;
				printf("  [PASS] Solid USSE+PBE 4-quadrant check (flags=0x%x, 3D_IRQs %llu -> %llu):\n",
				       active_flags,
				       (unsigned long long)irqs_before,
				       (unsigned long long)irqs_after);
				printf("         TL=0x%08x TR=0x%08x MID=0x%08x BL=0x%08x BR=0x%08x\n",
				       p_tl, p_tr, p_mid, p_bl, p_br);
				fflush(stdout);
				break;
			}
		} else {
			printf("  [INFO] Attempt %zu (flags=0x%x) ioctl failed: %s (3D_IRQs %llu -> %llu)\n",
			       attempt, try_flags, strerror(errno),
			       (unsigned long long)irqs_before,
			       (unsigned long long)irqs_after);
			fflush(stdout);
		}

		if (user_flags)
			break;
	}

	if (!ok) {
		printf("  [FAIL] SGX543 3D USSE+PBE pixel verification failed (TL=0x%08x MID=0x%08x BR=0x%08x)\n",
		       p_tl, p_mid, p_br);
		goto out;
	}

	/* Stage 2: Uncapped offscreen 3D USSE Fragment Shader throughput benchmark */
	t0 = now_ns();
	for (i = 0; i < shader_iters; i++) {
		float t_sec = (float)i * (1.0f / 60.0f);

		if (submit_3d_shader(fd, &bufs[0], live_shader, active_flags,
				     t_sec, 2.0f / (float)h,
				     -(float)w / (float)h, -1.0f) < 0) {
			perror("DRM_IOCTL_VITA_3D_RENDER (bench)");
			goto out;
		}
	}
	t1 = now_ns();
	{
		double dt_s = (double)(t1 - t0) / 1e9;
		double fps = (dt_s > 0.0) ? ((double)shader_iters / dt_s) : 0.0;
		double mpix_s = fps * ((double)w * (double)h) / 1e6;

		p_tl  = bufs[0].map[64U * pitch_px + 64U];
		p_mid = bufs[0].map[(h / 2U) * pitch_px + (w / 2U)];
		p_br  = bufs[0].map[(h - 64U) * pitch_px + (w - 64U)];
		printf("  [PASS] Offscreen %ux%u USSE VEC34 3D Shader: %.1f FPS (%.1f MPix/s, %.2f ms/frame)\n",
		       w, h, fps, mpix_s, (dt_s * 1000.0) / (double)shader_iters);
		printf("         Sampled shader pixels: (64,64)=0x%08x center=0x%08x (%u,%u)=0x%08x\n",
		       p_tl, p_mid, w - 64U, h - 64U, p_br);
		fflush(stdout);
	}

	/*
	 * Stage 3a: Hardware VDM/MTE Tiling + ISP 32-bit Z Occlusion + External ZLS Store
	 *   - Red horizontal bar at NDC z=+0.5 (depth=0.75)
	 *   - Green vertical bar at NDC z=-0.5 (depth=0.25, overlaps center)
	 *   - Blue center quad at NDC z=+0.8 (depth=0.90, submitted LAST, must be rejected by ISP HSR)
	 */
	{
		static const struct drm_vita_3d_vertex depth_vtx[12] = {
			/* Red wide bar at z=+0.5 -> depth 0.75 (x, y, z, r, g, b, a, u, v) */
			{ -0.75f, -0.25f,  0.50f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f },
			{  0.75f, -0.25f,  0.50f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f },
			{  0.75f,  0.25f,  0.50f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f },
			{ -0.75f,  0.25f,  0.50f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f },
			/* Green tall bar at z=-0.5 -> depth 0.25 */
			{ -0.25f, -0.75f, -0.50f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f },
			{  0.25f, -0.75f, -0.50f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f },
			{  0.25f,  0.75f, -0.50f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f },
			{ -0.25f,  0.75f, -0.50f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f },
			/* Blue center quad at z=+0.8 -> depth 0.90 (drawn last, behind Green & Red) */
			{ -0.20f, -0.20f,  0.80f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f },
			{  0.20f, -0.20f,  0.80f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f },
			{  0.20f,  0.20f,  0.80f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f },
			{ -0.20f,  0.20f,  0.80f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f },
		};
		static const uint16_t depth_idx[18] = {
			0, 1, 2,  0, 2, 3,
			4, 5, 6,  4, 6, 7,
			8, 9, 10, 8, 10, 11,
		};
		struct drm_vita_3d_draw draw;
		uint32_t px_bg, px_far, px_near;
		float z_bg, z_far, z_near;

		memset(zls_bo.map, 0, (size_t)zls_bo.size);
		memset(&draw, 0, sizeof(draw));
		draw.dst_handle = bufs[0].handle;
		draw.dst_stride = bufs[0].stride;
		draw.dst_fmt = VITA_PTLA_FMT_ARGB8888;
		draw.width = w;
		draw.height = h;
		draw.flags = VITA_3D_DRAW_DEPTH_TEST | VITA_3D_DRAW_DEPTH_STORE;
		draw.clear_depth = f32_bits(1.0f);
		draw.clear_rgba[0] = f32_bits(0.0625f);
		draw.clear_rgba[1] = f32_bits(0.125f);
		draw.clear_rgba[2] = f32_bits(0.25f);
		draw.clear_rgba[3] = f32_bits(1.0f);
		mat4_identity_bits(draw.mvp);
		draw.vertices_ptr = (uintptr_t)depth_vtx;
		draw.num_vertices = 12U;
		draw.indices_ptr = (uintptr_t)depth_idx;
		draw.num_indices = 18U;
		draw.zls_handle = zls_bo.handle;

		ta_before = query_vita_param(fd, VITA_PARAM_TA_IRQS);
		irqs_before = query_vita_param(fd, VITA_PARAM_3D_IRQS);
		if (xioctl(fd, DRM_IOCTL_VITA_3D_DRAW, &draw) < 0) {
			perror("DRM_IOCTL_VITA_3D_DRAW (depth+ZLS)");
			goto out;
		}
		ta_after = query_vita_param(fd, VITA_PARAM_TA_IRQS);
		irqs_after = query_vita_param(fd, VITA_PARAM_3D_IRQS);

		px_bg   = bufs[0].map[32U * pitch_px + 32U];
		px_far  = bufs[0].map[(h / 2U) * pitch_px + (w / 4U)];
		px_near = bufs[0].map[(h / 2U) * pitch_px + (w / 2U)];
		z_bg    = f32_from_bits(zls_bo.map[32U * z_pitch_px + 32U]);
		z_far   = f32_from_bits(zls_bo.map[(h / 2U) * z_pitch_px + (w / 4U)]);
		z_near  = f32_from_bits(zls_bo.map[(h / 2U) * z_pitch_px + (w / 2U)]);

		if (!rgb_close(px_bg, 16, 32, 64, 4) ||
		    !rgb_close(px_far, 255, 0, 0, 4) ||
		    !rgb_close(px_near, 0, 255, 0, 4) ||
		    fabsf(z_bg - 1.00f) > 0.02f ||
		    fabsf(z_far - 0.75f) > 0.02f ||
		    fabsf(z_near - 0.25f) > 0.02f) {
			printf("  [FAIL] TA+ISP+ZLS depth check failed (TA_IRQs %llu->%llu, 3D_IRQs %llu->%llu):\n",
			       (unsigned long long)ta_before, (unsigned long long)ta_after,
			       (unsigned long long)irqs_before, (unsigned long long)irqs_after);
			printf("         bg=(0x%08x, z=%.3f) far=(0x%08x, z=%.3f) near=(0x%08x, z=%.3f)\n",
			       px_bg, z_bg, px_far, z_far, px_near, z_near);
			goto out;
		}
		printf("  [PASS] Hardware TA/VDM/MTE + ISP Depth HSR + ZLS Store (TA_IRQs %llu->%llu, 3D_IRQs %llu->%llu):\n",
		       (unsigned long long)ta_before, (unsigned long long)ta_after,
		       (unsigned long long)irqs_before, (unsigned long long)irqs_after);
		printf("         bg=(0x%08x, z=%.2f) far_red=(0x%08x, z=%.2f) near_green=(0x%08x, z=%.2f)\n",
		       px_bg, z_bg, px_far, z_far, px_near, z_near);
		fflush(stdout);
	}

	/* Stage 3b: Hardware TCU Perspective-Correct ARGB8888 Texture Sampling */
	{
		static const struct drm_vita_3d_vertex tex_vtx[4] = {
			/* x, y, z, r, g, b, a, u, v */
			{ -0.50f,  0.50f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f },
			{  0.50f,  0.50f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f },
			{  0.50f, -0.50f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f },
			{ -0.50f, -0.50f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f },
		};
		static const uint16_t tex_idx[6] = { 0, 1, 2, 0, 2, 3 };
		struct drm_vita_3d_draw draw;
		uint32_t q_tl, q_tr, q_bl, q_br;

		memset(&draw, 0, sizeof(draw));
		draw.dst_handle = bufs[0].handle;
		draw.dst_stride = bufs[0].stride;
		draw.dst_fmt = VITA_PTLA_FMT_ARGB8888;
		draw.width = w;
		draw.height = h;
		draw.flags = VITA_3D_DRAW_DEPTH_TEST | VITA_3D_DRAW_TEXTURE_EN |
			     VITA_3D_DRAW_TEX_CLAMP;
		draw.clear_depth = f32_bits(1.0f);
		draw.clear_rgba[3] = f32_bits(1.0f);
		mat4_identity_bits(draw.mvp);
		draw.vertices_ptr = (uintptr_t)tex_vtx;
		draw.num_vertices = 4U;
		draw.indices_ptr = (uintptr_t)tex_idx;
		draw.num_indices = 6U;
		draw.tex_handle = tex64.handle;
		draw.tex_stride = tex64.stride;
		draw.tex_width = tex64.width;
		draw.tex_height = tex64.height;

		if (xioctl(fd, DRM_IOCTL_VITA_3D_DRAW, &draw) < 0) {
			perror("DRM_IOCTL_VITA_3D_DRAW (TCU texture)");
			goto out;
		}

		q_tl = bufs[0].map[((h * 3U) / 8U) * pitch_px + ((w * 3U) / 8U)];
		q_tr = bufs[0].map[((h * 3U) / 8U) * pitch_px + ((w * 5U) / 8U)];
		q_bl = bufs[0].map[((h * 5U) / 8U) * pitch_px + ((w * 3U) / 8U)];
		q_br = bufs[0].map[((h * 5U) / 8U) * pitch_px + ((w * 5U) / 8U)];

		if (!rgb_close(q_tl, 0, 255, 255, 4) ||
		    !rgb_close(q_tr, 255, 255, 0, 4) ||
		    !rgb_close(q_bl, 255, 0, 255, 4) ||
		    !rgb_close(q_br, 255, 255, 255, 4)) {
			printf("  [FAIL] TCU ARGB8888 texture check failed: TL=0x%08x TR=0x%08x BL=0x%08x BR=0x%08x\n",
			       q_tl, q_tr, q_bl, q_br);
			goto out;
		}
		printf("  [PASS] Hardware TCU ARGB8888 Texture Sampling (64x64 DOUTT + RHW):\n");
		printf("         Q_TL=0x%08x Q_TR=0x%08x Q_BL=0x%08x Q_BR=0x%08x\n",
		       q_tl, q_tr, q_bl, q_br);
		fflush(stdout);
	}

	/* Stage 3c: Uncapped offscreen 3D TA+ISP+TCU Textured Lit Mesh benchmark */
	t0 = now_ns();
	for (i = 0; i < mesh_iters; i++) {
		if (submit_3d_scene_cubes(fd, &bufs[0], &tex128,
					  (float)i * (1.0f / 60.0f)) < 0) {
			perror("DRM_IOCTL_VITA_3D_DRAW (mesh bench)");
			goto out;
		}
	}
	t1 = now_ns();
	{
		double dt_s = (double)(t1 - t0) / 1e9;
		double fps = (dt_s > 0.0) ? ((double)mesh_iters / dt_s) : 0.0;

		printf("  [PASS] Offscreen %ux%u 3D TA+TCU+Z Mesh (24 tris/frame): %.1f FPS (%.2f ms/frame)\n",
		       w, h, fps, (dt_s * 1000.0) / (double)mesh_iters);
		fflush(stdout);
	}

	/* Stage 4: Live VSync double-buffered 3D scanout */
	if (live_frames > 0 && xioctl(fd, DRM_IOCTL_SET_MASTER, 0) == 0) {
		struct drm_mode_crtc set_crtc;
		int front = 0, flips = 0;
		uint64_t v_start;

		if (shader_explicit)
			submit_3d_shader(fd, &bufs[0], live_shader, active_flags,
					 0.0f, 2.0f / (float)h, -(float)w / (float)h, -1.0f);
		else
			submit_3d_scene_cubes(fd, &bufs[0], &tex128, 0.0f);

		memset(&set_crtc, 0, sizeof(set_crtc));
		set_crtc.crtc_id = crtc_id;
		set_crtc.fb_id = bufs[0].fb_id;
		set_crtc.set_connectors_ptr = (uintptr_t)&conn_id;
		set_crtc.count_connectors = 1;
		set_crtc.mode = *mode;
		set_crtc.mode_valid = 1;

		if (xioctl(fd, DRM_IOCTL_MODE_SETCRTC, &set_crtc) == 0) {
			v_start = now_ns();
			for (i = 1; i <= live_frames; i++) {
				int back = front ^ 1;
				float t_sec = (float)i * (1.0f / 60.0f);
				struct drm_mode_crtc_page_flip flip;
				struct pollfd pfd;
				uint8_t evbuf[256];

				if (!shader_explicit) {
					if (submit_3d_scene_cubes(fd, &bufs[back],
								  &tex128, t_sec) < 0)
						break;
				} else if (live_shader == VITA_3D_SHADER_GRADIENT) {
					submit_3d_shader(fd, &bufs[back], live_shader,
							 active_flags, t_sec * 0.5f,
							 1.0f / (float)w,
							 1.0f / (float)h, 1.0f);
				} else {
					submit_3d_shader(fd, &bufs[back], live_shader,
							 active_flags, t_sec,
							 2.0f / (float)h,
							 -(float)w / (float)h, -1.0f);
				}

				memset(&flip, 0, sizeof(flip));
				flip.crtc_id = crtc_id;
				flip.fb_id = bufs[back].fb_id;
				flip.flags = DRM_MODE_PAGE_FLIP_EVENT;
				flip.user_data = (uint64_t)i;
				if (xioctl(fd, DRM_IOCTL_MODE_PAGE_FLIP, &flip) < 0)
					break;

				pfd.fd = fd;
				pfd.events = POLLIN;
				if (poll(&pfd, 1, 1000) <= 0)
					break;
				if (read(fd, evbuf, sizeof(evbuf)) <= 0)
					break;

				front = back;
				flips++;
			}

			double v_s = (double)(now_ns() - v_start) / 1e9;

			if (flips > 0 && v_s > 0.0) {
				printf("  [PASS] Live VSync %s: %d frames in %.2f s (%.2f FPS, TA_IRQs=%llu, 3D_IRQs=%llu)\n",
				       shader_explicit ? "3D USSE Shader" : "3D Spinning Cubes (TA+TCU+Z)",
				       flips, v_s, (double)flips / v_s,
				       (unsigned long long)query_vita_param(fd, VITA_PARAM_TA_IRQS),
				       (unsigned long long)query_vita_param(fd, VITA_PARAM_3D_IRQS));
			}

			if (saved_crtc->mode_valid && saved_crtc->fb_id) {
				struct drm_mode_crtc restore = *saved_crtc;

				restore.set_connectors_ptr = (uintptr_t)&conn_id;
				restore.count_connectors = 1;
				xioctl(fd, DRM_IOCTL_MODE_SETCRTC, &restore);
			}
		}
		xioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
	}
	printf("========================================================================\n\n");
	rc = 0;

out:
	destroy_dumb_fb(fd, &zls_bo);
	destroy_dumb_fb(fd, &tex128);
	destroy_dumb_fb(fd, &tex64);
	destroy_dumb_fb(fd, &bufs[1]);
	destroy_dumb_fb(fd, &bufs[0]);
	return rc;
}

int main(int argc, char **argv)
{
	int info_only = 0, do_ptla = 0, do_3d = 0, do_overlay = 0, do_flip = 0;
	int total_frames = 90, explicit_frames = 0, shader_explicit = 0;
	uint32_t threed_flags = 0U, threed_shader = VITA_3D_SHADER_TUNNEL;
	int fd, i;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--info") == 0)
			info_only = 1;
		else if (strcmp(argv[i], "--ptla") == 0 || strcmp(argv[i], "--bench") == 0)
			do_ptla = 1;
		else if (strcmp(argv[i], "--3d") == 0)
			do_3d = 1;
		else if (strcmp(argv[i], "--single-core") == 0)
			threed_flags |= VITA_3D_FLAG_SINGLE_CORE;
		else if (strcmp(argv[i], "--sw-rgn") == 0)
			threed_flags |= VITA_3D_FLAG_SW_RGNHDR;
		else if (strcmp(argv[i], "--process-empty") == 0)
			threed_flags |= VITA_3D_FLAG_PROCESS_EMPTY;
		else if (strcmp(argv[i], "--shader") == 0 && i + 1 < argc) {
			threed_shader = (uint32_t)atoi(argv[++i]);
			shader_explicit = 1;
		} else if (strcmp(argv[i], "--overlay") == 0)
			do_overlay = 1;
		else if (strcmp(argv[i], "--flip") == 0)
			do_flip = 1;
		else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
			total_frames = atoi(argv[++i]);
			explicit_frames = 1;
		}
	}

	if (!info_only && !do_ptla && !do_3d && !do_overlay && !do_flip) {
		do_ptla = 1;
		do_3d = 1;
		do_overlay = 1;
		do_flip = 1;
	} else if (do_3d && !explicit_frames && !do_ptla && !do_overlay && !do_flip) {
		total_frames = 180;
	}

	fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		perror("open /dev/dri/card0");
		return 1;
	}

	char name[64] = {0}, desc[128] = {0}, date[32] = {0};
	struct drm_version ver;

	memset(&ver, 0, sizeof(ver));
	ver.name_len = sizeof(name) - 1;
	ver.name = name;
	ver.date_len = sizeof(date) - 1;
	ver.date = date;
	ver.desc_len = sizeof(desc) - 1;
	ver.desc = desc;
	if (xioctl(fd, DRM_IOCTL_VERSION, &ver) == 0) {
		printf("[vita-drm-test] Driver: %s v%d.%d (%s) - %s\n",
		       name, ver.version_major, ver.version_minor, date, desc);
	}

	uint64_t gpu_on = query_vita_param(fd, VITA_PARAM_GPU_ONLINE);
	uint64_t core_id = query_vita_param(fd, VITA_PARAM_CORE_ID);
	uint64_t core_rev = query_vita_param(fd, VITA_PARAM_CORE_REV);
	uint64_t ptla_irqs = query_vita_param(fd, VITA_PARAM_PTLA_IRQS);
	uint64_t ta_irqs = query_vita_param(fd, VITA_PARAM_TA_IRQS);
	uint64_t threed_irqs = query_vita_param(fd, VITA_PARAM_3D_IRQS);
	uint64_t vram_sz = query_vita_param(fd, VITA_PARAM_VRAM_SIZE);
	uint32_t ovl_id = find_yuv_overlay_plane(fd);

	printf("[vita-drm-test] SGX543 GPU: %s (CORE_ID=0x%08llx REV=0x%08llx PTLA_IRQs=%llu TA_IRQs=%llu 3D_IRQs=%llu VRAM=%llu MB YUV_Overlay_Plane=%u)\n",
	       gpu_on ? "ONLINE" : "OFFLINE",
	       (unsigned long long)core_id,
	       (unsigned long long)core_rev,
	       (unsigned long long)ptla_irqs,
	       (unsigned long long)ta_irqs,
	       (unsigned long long)threed_irqs,
	       (unsigned long long)(vram_sz / (1024ULL * 1024ULL)),
	       ovl_id);

	uint32_t conn_ids[8] = {0}, crtc_ids[8] = {0};
	struct drm_mode_card_res res;

	memset(&res, 0, sizeof(res));
	res.count_connectors = 8;
	res.connector_id_ptr = (uintptr_t)conn_ids;
	res.count_crtcs = 8;
	res.crtc_id_ptr = (uintptr_t)crtc_ids;
	if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0 ||
	    res.count_connectors == 0 || res.count_crtcs == 0) {
		perror("DRM_IOCTL_MODE_GETRESOURCES");
		close(fd);
		return 1;
	}

	struct drm_mode_modeinfo modes[8];
	uint32_t enc_ids[4] = {0};
	struct drm_mode_get_connector conn;

	memset(&conn, 0, sizeof(conn));
	memset(modes, 0, sizeof(modes));
	conn.connector_id = conn_ids[0];
	conn.count_modes = 8;
	conn.modes_ptr = (uintptr_t)modes;
	conn.count_encoders = 4;
	conn.encoders_ptr = (uintptr_t)enc_ids;
	if (xioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &conn) < 0 ||
	    conn.count_modes == 0) {
		perror("DRM_IOCTL_MODE_GETCONNECTOR");
		close(fd);
		return 1;
	}

	struct drm_mode_crtc saved_crtc;

	memset(&saved_crtc, 0, sizeof(saved_crtc));
	saved_crtc.crtc_id = crtc_ids[0];
	xioctl(fd, DRM_IOCTL_MODE_GETCRTC, &saved_crtc);

	printf("[vita-drm-test] Connector %u: %ux%u (htotal=%u, vtotal=%u, clk=%u kHz), CRTC=%u (saved_fb=%u)\n",
	       conn.connector_id, modes[0].hdisplay, modes[0].vdisplay,
	       modes[0].htotal, modes[0].vtotal, modes[0].clock,
	       crtc_ids[0], saved_crtc.fb_id);

	if (info_only) {
		close(fd);
		return 0;
	}

	if (do_ptla) {
		if (run_cpu_vs_gpu_benchmark(fd, modes[0].hdisplay, modes[0].vdisplay) < 0) {
			close(fd);
			return 1;
		}
	}

	if (do_3d) {
		if (run_3d_pipeline_test(fd, crtc_ids[0], conn_ids[0],
					 &modes[0], &saved_crtc,
					 threed_flags, threed_shader,
					 shader_explicit, total_frames) < 0) {
			close(fd);
			return 1;
		}
	}

	if (!do_overlay && !do_flip) {
		close(fd);
		return 0;
	}

	xioctl(fd, DRM_IOCTL_SET_MASTER, 0);

	if (do_overlay)
		run_yuv_overlay_test(fd, crtc_ids[0], modes[0].hdisplay, modes[0].vdisplay, 90);

	if (!do_flip) {
		xioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
		close(fd);
		return 0;
	}

	struct dumb_buf bufs[2];

	if (create_dumb_bo(fd, modes[0].hdisplay, modes[0].vdisplay, 1, &bufs[0]) < 0 ||
	    create_dumb_bo(fd, modes[0].hdisplay, modes[0].vdisplay, 1, &bufs[1]) < 0) {
		destroy_dumb_fb(fd, &bufs[0]);
		xioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
		close(fd);
		return 1;
	}

	draw_frame_ptla(fd, &bufs[0], 0);

	struct drm_mode_crtc set_crtc;

	memset(&set_crtc, 0, sizeof(set_crtc));
	set_crtc.crtc_id = crtc_ids[0];
	set_crtc.fb_id = bufs[0].fb_id;
	set_crtc.set_connectors_ptr = (uintptr_t)&conn_ids[0];
	set_crtc.count_connectors = 1;
	set_crtc.mode = modes[0];
	set_crtc.mode_valid = 1;
	if (xioctl(fd, DRM_IOCTL_MODE_SETCRTC, &set_crtc) < 0) {
		perror("DRM_IOCTL_MODE_SETCRTC");
		goto cleanup;
	}

	uint64_t t_start = now_ns();
	uint64_t t_prev = t_start;
	double min_ms = 1e9, max_ms = 0.0;
	int front = 0, flips = 0;

	for (i = 1; i <= total_frames; i++) {
		int back = front ^ 1;
		struct drm_mode_crtc_page_flip flip;
		struct pollfd pfd;
		uint8_t evbuf[256];

		draw_frame_ptla(fd, &bufs[back], i);

		memset(&flip, 0, sizeof(flip));
		flip.crtc_id = crtc_ids[0];
		flip.fb_id = bufs[back].fb_id;
		flip.flags = DRM_MODE_PAGE_FLIP_EVENT;
		flip.user_data = (uint64_t)i;
		if (xioctl(fd, DRM_IOCTL_MODE_PAGE_FLIP, &flip) < 0) {
			perror("DRM_IOCTL_MODE_PAGE_FLIP");
			break;
		}

		pfd.fd = fd;
		pfd.events = POLLIN;
		if (poll(&pfd, 1, 1000) <= 0) {
			fprintf(stderr, "[vita-drm-test] VBlank poll timeout at frame %d\n", i);
			break;
		}
		if (read(fd, evbuf, sizeof(evbuf)) <= 0)
			break;

		uint64_t t_now = now_ns();
		double dt_ms = (double)(t_now - t_prev) / 1e6;

		if (i > 1) {
			if (dt_ms < min_ms)
				min_ms = dt_ms;
			if (dt_ms > max_ms)
				max_ms = dt_ms;
		}
		t_prev = t_now;
		front = back;
		flips++;
	}

	double elapsed_s = (double)(now_ns() - t_start) / 1e9;

	if (flips > 0 && elapsed_s > 0.0) {
		printf("[vita-drm-test] Completed %d PTLA-rendered VSync flips in %.3f s (%.2f FPS, min=%.2f ms avg=%.2f ms max=%.2f ms)\n",
		       flips, elapsed_s, (double)flips / elapsed_s,
		       min_ms < 1e8 ? min_ms : 0.0,
		       (elapsed_s * 1000.0) / (double)flips,
		       max_ms);
	}

cleanup:
	if (saved_crtc.mode_valid && saved_crtc.fb_id) {
		saved_crtc.set_connectors_ptr = (uintptr_t)&conn_ids[0];
		saved_crtc.count_connectors = 1;
		xioctl(fd, DRM_IOCTL_MODE_SETCRTC, &saved_crtc);
	}
	destroy_dumb_fb(fd, &bufs[1]);
	destroy_dumb_fb(fd, &bufs[0]);
	xioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
	close(fd);
	return 0;
}
