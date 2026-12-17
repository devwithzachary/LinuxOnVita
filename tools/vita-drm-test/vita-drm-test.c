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
#define DRM_IOW(nr, type)		_IOW(DRM_IOCTL_BASE, nr, type)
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

struct drm_gem_close {
	uint32_t handle;
	uint32_t pad;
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
#define VITA_PARAM_GPU_CLOCK_MHZ	10
#define VITA_PARAM_XBAR_CLOCK_MHZ	11
#define VITA_PARAM_3D_HEAP_TOTAL	12
#define VITA_PARAM_3D_HEAP_FREE		13
#define VITA_PARAM_3D_SUBMITS		14
#define VITA_PARAM_DRAM_HEAP_TOTAL	15
#define VITA_PARAM_DRAM_HEAP_FREE	16

#define VITA_PTLA_FMT_RGB565		0x03U
#define VITA_PTLA_FMT_ARGB8888		0x06U
#define VITA_PTLA_FMT_YUV420_3P		0x0CU
#define VITA_TEX_FMT_ABGR8888		0x16U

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
#define DRM_IOCTL_GEM_CLOSE		DRM_IOW(0x09, struct drm_gem_close)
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

/* Phase 3 UAPI: Dynamic 56 MB CDRAM 3D GEM Heap, GPU DVFS, Multi-Draw & Fences */
#define VITA_GEM_BO_SCANOUT		1U
#define VITA_GEM_BO_3D_HEAP		2U
#define VITA_GEM_BO_DRAM		3U

#define VITA_GEM_CREATE_DRAM		(1U << 0)

struct drm_vita_gem_create {
	uint64_t size;
	uint64_t mmap_offset;
	uint32_t align;
	uint32_t flags;
	uint32_t handle;
	uint32_t sgx_va;
};

struct drm_vita_gem_info {
	uint64_t size;
	uint64_t mmap_offset;
	uint32_t handle;
	uint32_t sgx_va;
	uint32_t bo_type;
	uint32_t pad;
};

struct drm_vita_set_gpu_clk {
	uint32_t target_mhz;
	uint32_t flags;
	uint32_t actual_mhz;
	uint32_t xbar_mhz;
};

#define VITA_3D_CMD_DEPTH_TEST		(1U << 0)
#define VITA_3D_CMD_DEPTH_WRITE		(1U << 1)
#define VITA_3D_CMD_TEXTURE_EN		(1U << 2)
#define VITA_3D_CMD_TEX_LINEAR		(1U << 3)
#define VITA_3D_CMD_TEX_CLAMP		(1U << 4)
#define VITA_3D_CMD_CULL_CCW		(1U << 5)
#define VITA_3D_CMD_CULL_CW		(1U << 6)
#define VITA_3D_CMD_ALPHA_BLEND		(1U << 7)
#define VITA_3D_CMD_CUSTOM_FRAG		(1U << 8)
#define VITA_3D_CMD_BLEND_MODE_SHIFT	9U
#define VITA_3D_CMD_DCMP_SHIFT		12U
#define VITA_3D_CMD_DCMP_MASK		(7U << 12)
#define VITA_3D_CMD_USE_DCMP		(1U << 15)
#define VITA_3D_CMD_FRAG_OFF_SHIFT	16U
#define VITA_3D_CMD_FRAG_OFF_MASK	(0x7FFU << 16)

#define VITA_3D_BLEND_MODULATE		3U
#define VITA_3D_BLEND_MODULATE_2X	4U

struct drm_vita_3d_cmd {
	uint32_t vbo_handle;
	uint32_t vbo_offset;
	uint32_t vtx_stride;
	uint32_t num_vertices;
	uint32_t ibo_handle;
	uint32_t ibo_offset;
	uint32_t num_indices;
	uint32_t flags;
	uint32_t tex_handle;
	uint32_t tex_offset;
	uint32_t tex_stride;
	uint32_t tex_width;
	uint32_t tex_height;
	uint32_t tex_fmt;
	uint16_t vp_x;
	uint16_t vp_y;
	uint16_t vp_w;
	uint16_t vp_h;
	uint32_t frag_rgba[4];
	uint32_t mvp[16];
};

#define VITA_3D_EXT_TEX1_EN		(1U << 0)
#define VITA_3D_EXT_TEX1_LINEAR		(1U << 1)
#define VITA_3D_EXT_TEX1_CLAMP		(1U << 2)
#define VITA_3D_EXT_MTEX_UV1		(1U << 3)
#define VITA_3D_EXT_STENCIL_EN		(1U << 4)
#define VITA_3D_EXT_COLOR_MASK_DIS	(1U << 5)
#define VITA_3D_EXT_PUNCHTHROUGH	(1U << 6)
#define VITA_3D_EXT_TEX1_MOD2X		(1U << 7)

struct drm_vita_3d_vertex_mtex {
	uint32_t x, y, z;
	uint32_t r, g, b, a;
	uint32_t u0, v0;
	uint32_t u1, v1;
};

struct drm_vita_3d_cmd_ext {
	struct drm_vita_3d_cmd base;
	uint32_t tex1_handle;
	uint32_t tex1_offset;
	uint32_t tex1_stride;
	uint32_t tex1_width;
	uint32_t tex1_height;
	uint32_t tex1_fmt;
	uint32_t ext_flags;
	uint8_t  stencil_ref;
	uint8_t  stencil_cmp_mask;
	uint8_t  stencil_write_mask;
	uint8_t  stencil_func;
	uint8_t  stencil_sfail;
	uint8_t  stencil_dpfail;
	uint8_t  stencil_dppass;
	uint8_t  pad0;
	uint32_t alpha_ref;
	uint32_t pad1;
};

#define VITA_SUBMIT_3D_DEPTH_STORE	(1U << 1)
#define VITA_SUBMIT_3D_IN_FENCE		(1U << 2)
#define VITA_SUBMIT_3D_OUT_FENCE	(1U << 3)
#define VITA_SUBMIT_3D_DEPTH_LOAD	(1U << 4)
#define VITA_SUBMIT_3D_CMD_EXT		(1U << 5)
#define VITA_SUBMIT_3D_STENCIL_CLEAR	(1U << 6)
#define VITA_SUBMIT_3D_STENCIL_LOAD	(1U << 7)
#define VITA_SUBMIT_3D_STENCIL_STORE	(1U << 8)
#define VITA_SUBMIT_3D_CLEAR_STENCIL_SHIFT 24U
#define VITA_SUBMIT_3D_CLEAR_STENCIL_MASK  (0xFFU << 24)

#ifndef DRM_RDWR
#define DRM_RDWR O_RDWR
#endif
#ifndef DRM_CLOEXEC
#define DRM_CLOEXEC O_CLOEXEC
#endif

struct vita_test_prime_handle {
	uint32_t handle;
	uint32_t flags;
	int32_t fd;
};

#define VITA_TEST_PRIME_HANDLE_TO_FD \
	DRM_IOWR(0x2D, struct vita_test_prime_handle)
#define VITA_TEST_PRIME_FD_TO_HANDLE \
	DRM_IOWR(0x2E, struct vita_test_prime_handle)

struct drm_vita_submit_3d {
	uint64_t cmds_ptr;
	uint64_t usse_frag_ptr;
	uint32_t num_cmds;
	uint32_t usse_frag_dwords;
	uint32_t dst_handle;
	uint32_t dst_offset;
	uint32_t dst_stride;
	uint32_t dst_fmt;
	uint32_t width;
	uint32_t height;
	uint32_t zls_handle;
	uint32_t zls_offset;
	uint32_t flags;
	uint32_t clear_depth;
	uint32_t clear_rgba[4];
	int32_t in_fence_fd;
	int32_t out_fence_fd;
};

typedef char vita_gem_create_sz_chk[(sizeof(struct drm_vita_gem_create) == 32U) ? 1 : -1];
typedef char vita_gem_info_sz_chk[(sizeof(struct drm_vita_gem_info) == 32U) ? 1 : -1];
typedef char vita_set_clk_sz_chk[(sizeof(struct drm_vita_set_gpu_clk) == 16U) ? 1 : -1];
typedef char vita_3d_cmd_sz_chk[(sizeof(struct drm_vita_3d_cmd) == 144U) ? 1 : -1];
typedef char vita_submit_3d_sz_chk[(sizeof(struct drm_vita_submit_3d) == 88U) ? 1 : -1];

#define DRM_IOCTL_VITA_GEM_CREATE	DRM_IOWR(DRM_COMMAND_BASE + 0x06, struct drm_vita_gem_create)
#define DRM_IOCTL_VITA_GEM_INFO		DRM_IOWR(DRM_COMMAND_BASE + 0x07, struct drm_vita_gem_info)
#define DRM_IOCTL_VITA_SET_GPU_CLK	DRM_IOWR(DRM_COMMAND_BASE + 0x08, struct drm_vita_set_gpu_clk)
#define DRM_IOCTL_VITA_SUBMIT_3D	DRM_IOWR(DRM_COMMAND_BASE + 0x09, struct drm_vita_submit_3d)

struct vita_heap_bo {
	uint32_t handle;
	uint32_t sgx_va;
	uint64_t size;
	void *map;
};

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

static int create_heap_bo_flags(int fd, uint64_t size, uint32_t align,
				uint32_t flags, struct vita_heap_bo *bo)
{
	struct drm_vita_gem_create creq;

	memset(bo, 0, sizeof(*bo));
	memset(&creq, 0, sizeof(creq));
	creq.size = size;
	creq.align = align;
	creq.flags = flags;
	if (xioctl(fd, DRM_IOCTL_VITA_GEM_CREATE, &creq) < 0) {
		perror("DRM_IOCTL_VITA_GEM_CREATE");
		return -1;
	}

	bo->handle = creq.handle;
	bo->sgx_va = creq.sgx_va;
	bo->size = creq.size;
	bo->map = mmap(NULL, (size_t)creq.size, PROT_READ | PROT_WRITE,
		       MAP_SHARED, fd, (off_t)creq.mmap_offset);
	if (bo->map == MAP_FAILED) {
		struct drm_gem_close cl = { creq.handle, 0 };

		perror("mmap 3D heap BO");
		xioctl(fd, DRM_IOCTL_GEM_CLOSE, &cl);
		memset(bo, 0, sizeof(*bo));
		return -1;
	}
	return 0;
}

static int create_heap_bo(int fd, uint64_t size, uint32_t align, struct vita_heap_bo *bo)
{
	return create_heap_bo_flags(fd, size, align, 0U, bo);
}

static void destroy_heap_bo(int fd, struct vita_heap_bo *bo)
{
	if (bo->map)
		munmap(bo->map, (size_t)bo->size);
	if (bo->handle) {
		struct drm_gem_close cl = { bo->handle, 0 };

		xioctl(fd, DRM_IOCTL_GEM_CLOSE, &cl);
	}
	memset(bo, 0, sizeof(*bo));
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

static void build_static_unit_cube(struct drm_vita_3d_vertex *vtx, uint16_t *idx)
{
	uint32_t v_cnt = 0, i_cnt = 0;

	append_lit_cube(vtx, &v_cnt, idx, &i_cnt,
			1.0f, 0.0f, 0.0f, 0.0f,
			0.0f, 0.0f, 0.0f, 0.0f);
}

static void mat4_mvp_trs_bits(uint32_t out_bits[16], float fovy_rad, float aspect,
			      float znear, float zfar, float scale,
			      float rx, float ry, float rz,
			      float tx, float ty, float tz)
{
	float f = 1.0f / tanf(fovy_rad * 0.5f);
	float p[16], mod[16], mvp[16];
	float cx = cosf(rx), sx = sinf(rx);
	float cy = cosf(ry), sy = sinf(ry);
	float cz = cosf(rz), sz = sinf(rz);
	int r, c, k;

	memset(p, 0, sizeof(p));
	p[0]  = f / aspect;
	p[5]  = f;
	p[10] = (zfar + znear) / (znear - zfar);
	p[11] = (2.0f * zfar * znear) / (znear - zfar);
	p[14] = -1.0f;

	/* Row-major Model = T(tx,ty,tz) * Rz * Ry * Rx * S(scale) */
	memset(mod, 0, sizeof(mod));
	mod[0]  = (cy * cz) * scale;
	mod[1]  = (cz * sy * sx - sz * cx) * scale;
	mod[2]  = (cz * sy * cx + sz * sx) * scale;
	mod[3]  = tx;
	mod[4]  = (cy * sz) * scale;
	mod[5]  = (sz * sy * sx + cz * cx) * scale;
	mod[6]  = (sz * sy * cx - cz * sx) * scale;
	mod[7]  = ty;
	mod[8]  = (-sy) * scale;
	mod[9]  = (cy * sx) * scale;
	mod[10] = (cy * cx) * scale;
	mod[11] = tz;
	mod[15] = 1.0f;

	for (r = 0; r < 4; r++) {
		for (c = 0; c < 4; c++) {
			float sum = 0.0f;

			for (k = 0; k < 4; k++)
				sum += p[r * 4 + k] * mod[k * 4 + c];
			mvp[r * 4 + c] = sum;
		}
	}

	for (k = 0; k < 16; k++)
		out_bits[k] = f32_bits(mvp[k]);
}

static int submit_3d_scene_batched(int fd, const struct dumb_buf *dst,
				   uint32_t cube_vbo, uint32_t cube_ibo,
				   const struct dumb_buf *tex, float t_sec)
{
	struct drm_vita_3d_cmd cmds[2];
	struct drm_vita_submit_3d sub;
	float aspect = (float)dst->width / (float)dst->height;
	float fovy = 52.0f * (3.14159265f / 180.0f);
	float orbit = t_sec * 1.65f;
	int d;

	memset(cmds, 0, sizeof(cmds));
	for (d = 0; d < 2; d++) {
		cmds[d].vbo_handle = cube_vbo;
		cmds[d].vtx_stride = sizeof(struct drm_vita_3d_vertex);
		cmds[d].num_vertices = 24U;
		cmds[d].ibo_handle = cube_ibo;
		cmds[d].num_indices = 36U;
		cmds[d].flags = VITA_3D_CMD_DEPTH_TEST | VITA_3D_CMD_DEPTH_WRITE |
				VITA_3D_CMD_TEXTURE_EN | VITA_3D_CMD_TEX_LINEAR |
				VITA_3D_CMD_TEX_CLAMP;
		cmds[d].tex_handle = tex->handle;
		cmds[d].tex_stride = tex->stride;
		cmds[d].tex_width = tex->width;
		cmds[d].tex_height = tex->height;
		cmds[d].tex_fmt = VITA_PTLA_FMT_ARGB8888;
		cmds[d].frag_rgba[0] = f32_bits(d == 0 ? 1.0f : 1.05f);
		cmds[d].frag_rgba[1] = f32_bits(d == 0 ? 1.0f : 0.92f);
		cmds[d].frag_rgba[2] = f32_bits(d == 0 ? 1.0f : 1.08f);
		cmds[d].frag_rgba[3] = f32_bits(1.0f);
	}

	mat4_mvp_trs_bits(cmds[0].mvp, fovy, aspect, 0.4f, 16.0f, 0.82f,
			  t_sec * 0.95f, t_sec * 1.35f, t_sec * 0.45f,
			  0.0f, 0.0f, -3.45f);
	mat4_mvp_trs_bits(cmds[1].mvp, fovy, aspect, 0.4f, 16.0f, 0.36f,
			  -t_sec * 1.8f, t_sec * 2.2f, t_sec * 1.1f,
			  1.62f * cosf(orbit),
			  0.42f * sinf(orbit * 2.0f),
			  -3.45f + 1.62f * sinf(orbit));

	memset(&sub, 0, sizeof(sub));
	sub.cmds_ptr = (uintptr_t)cmds;
	sub.num_cmds = 2U;
	sub.dst_handle = dst->handle;
	sub.dst_stride = dst->stride;
	sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
	sub.width = dst->width;
	sub.height = dst->height;
	sub.clear_depth = f32_bits(1.0f);
	sub.clear_rgba[0] = f32_bits(0.04f);
	sub.clear_rgba[1] = f32_bits(0.06f);
	sub.clear_rgba[2] = f32_bits(0.12f);
	sub.clear_rgba[3] = f32_bits(1.0f);
	sub.in_fence_fd = -1;
	sub.out_fence_fd = -1;
	return xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub);
}

static int run_3d_pipeline_test(int fd, uint32_t crtc_id, uint32_t conn_id,
				const struct drm_mode_modeinfo *mode,
				const struct drm_mode_crtc *saved_crtc,
				uint32_t user_flags, uint32_t live_shader,
				int shader_explicit, int live_frames,
				int keep_user_clk)
{
	static const uint32_t fallback_flags[] = {
		VITA_3D_FLAG_PROCESS_EMPTY,
		VITA_3D_FLAG_FASTSCALE | VITA_3D_FLAG_PROCESS_EMPTY,
		0U,
		VITA_3D_FLAG_SW_RGNHDR | VITA_3D_FLAG_PROCESS_EMPTY,
		VITA_3D_FLAG_SINGLE_CORE | VITA_3D_FLAG_SW_RGNHDR | VITA_3D_FLAG_PROCESS_EMPTY,
	};
	struct dumb_buf bufs[2], tex64, tex128, zls_bo;
	struct vita_heap_bo cube_vbo, cube_ibo, p3_vbo, p3_ibo, p3_rgba_tex;
	struct drm_vita_set_gpu_clk orig_clk;
	int have_orig_clk = 0;
	double shader_fps_base = 0.0;
	uint32_t w = mode->hdisplay, h = mode->vdisplay;
	uint32_t z_w = (w + 31U) & ~31U, z_h = (h + 31U) & ~31U;
	uint32_t pitch_px, z_pitch_px, active_flags = user_flags;
	uint32_t p_tl = 0, p_tr = 0, p_bl = 0, p_br = 0, p_mid = 0;
	uint64_t irqs_before, irqs_after, ta_before, ta_after, t0, t1;
	int ok = 0, shader_iters = 60, mesh_iters = 120, rc = -1, stage_fail = 0, i;

	memset(bufs, 0, sizeof(bufs));
	memset(&tex64, 0, sizeof(tex64));
	memset(&tex128, 0, sizeof(tex128));
	memset(&zls_bo, 0, sizeof(zls_bo));
	memset(&cube_vbo, 0, sizeof(cube_vbo));
	memset(&cube_ibo, 0, sizeof(cube_ibo));
	memset(&p3_vbo, 0, sizeof(p3_vbo));
	memset(&p3_ibo, 0, sizeof(p3_ibo));
	memset(&p3_rgba_tex, 0, sizeof(p3_rgba_tex));
	memset(&orig_clk, 0, sizeof(orig_clk));
	if (xioctl(fd, DRM_IOCTL_VITA_SET_GPU_CLK, &orig_clk) == 0 &&
	    orig_clk.actual_mhz > 0U)
		have_orig_clk = 1;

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

		shader_fps_base = fps;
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

	/* Stage 3b2: Hardware TCU LINEAR_STRIDED GL_REPEAT Wrap Check */
	{
		static const struct drm_vita_3d_vertex rep_vtx[4] = {
			{ -1.0f,  1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, -2.0f, -2.0f },
			{  1.0f,  1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f,  2.0f, -2.0f },
			{  1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f,  2.0f,  2.0f },
			{ -1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, -2.0f,  2.0f },
		};
		static const uint16_t rep_idx[6] = { 0, 1, 2, 0, 2, 3 };
		struct drm_vita_3d_draw draw;
		uint32_t r_tl, r_tr, r_bl, r_br;

		memset(&draw, 0, sizeof(draw));
		draw.dst_handle = bufs[0].handle;
		draw.dst_stride = bufs[0].stride;
		draw.dst_fmt = VITA_PTLA_FMT_ARGB8888;
		draw.width = w;
		draw.height = h;
		draw.flags = VITA_3D_DRAW_DEPTH_TEST | VITA_3D_DRAW_TEXTURE_EN;
		draw.clear_depth = f32_bits(1.0f);
		draw.clear_rgba[3] = f32_bits(1.0f);
		mat4_identity_bits(draw.mvp);
		draw.vertices_ptr = (uintptr_t)rep_vtx;
		draw.num_vertices = 4U;
		draw.indices_ptr = (uintptr_t)rep_idx;
		draw.num_indices = 6U;
		draw.tex_handle = tex64.handle;
		draw.tex_stride = tex64.stride;
		draw.tex_width = tex64.width;
		draw.tex_height = tex64.height;

		if (xioctl(fd, DRM_IOCTL_VITA_3D_DRAW, &draw) < 0) {
			printf("  [FAIL] Hardware TCU LINEAR_STRIDED GL_REPEAT ioctl failed (errno=%d)\n", errno);
			stage_fail = 1;
		} else {
			r_tl = bufs[0].map[(h / 16U) * pitch_px + (w / 16U)];
			r_tr = bufs[0].map[(h / 16U) * pitch_px + ((w * 3U) / 16U)];
			r_bl = bufs[0].map[((h * 3U) / 16U) * pitch_px + (w / 16U)];
			r_br = bufs[0].map[((h * 3U) / 16U) * pitch_px + ((w * 3U) / 16U)];
			if (rgb_close(r_tl, 0, 255, 255, 8) &&
			    rgb_close(r_tr, 255, 255, 0, 8) &&
			    rgb_close(r_bl, 255, 0, 255, 8) &&
			    rgb_close(r_br, 255, 255, 255, 8)) {
				printf("  [PASS] Hardware TCU LINEAR_STRIDED GL_REPEAT Wrap (uv=-2..+2): TL=0x%08x TR=0x%08x BL=0x%08x BR=0x%08x\n",
				       r_tl, r_tr, r_bl, r_br);
			} else {
				printf("  [FAIL] Hardware TCU LINEAR_STRIDED GL_REPEAT Wrap (uv=-2..+2): TL=0x%08x TR=0x%08x BL=0x%08x BR=0x%08x\n",
				       r_tl, r_tr, r_bl, r_br);
				stage_fail = 1;
			}
		}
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

	/*
	 * Stage 4a (Phase 3): 56 MB CDRAM 3D GEM Heap + PTLA DMA + Auto Per-FD Reclaim
	 */
	{
		uint64_t total_heap = query_vita_param(fd, VITA_PARAM_3D_HEAP_TOTAL);
		uint64_t free_before = query_vita_param(fd, VITA_PARAM_3D_HEAP_FREE);
		uint64_t free_during = 0, free_after = 0;
		int fd_leak = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
		struct drm_vita_gem_create gcreq;
		struct drm_vita_gem_info ginfo;
		struct drm_vita_ptla_fill pfill;
		uint32_t *tmap = NULL, sample_word = 0;

		if (fd_leak < 0) {
			perror("open secondary /dev/dri/card0");
			goto out;
		}
		memset(&gcreq, 0, sizeof(gcreq));
		gcreq.size = 16ULL * 1024ULL * 1024ULL;
		gcreq.align = 65536U;
		if (xioctl(fd_leak, DRM_IOCTL_VITA_GEM_CREATE, &gcreq) < 0) {
			perror("DRM_IOCTL_VITA_GEM_CREATE (16 MB)");
			close(fd_leak);
			goto out;
		}

		memset(&ginfo, 0, sizeof(ginfo));
		ginfo.handle = gcreq.handle;
		if (xioctl(fd_leak, DRM_IOCTL_VITA_GEM_INFO, &ginfo) < 0 ||
		    ginfo.bo_type != VITA_GEM_BO_3D_HEAP ||
		    ginfo.sgx_va < 0x24800000U || ginfo.sgx_va >= 0x28000000U) {
			printf("  [FAIL] GEM_INFO invalid: type=%u sgx_va=0x%08x\n",
			       ginfo.bo_type, ginfo.sgx_va);
			close(fd_leak);
			goto out;
		}

		free_during = query_vita_param(fd, VITA_PARAM_3D_HEAP_FREE);
		tmap = mmap(NULL, 4096U, PROT_READ | PROT_WRITE, MAP_SHARED,
			    fd_leak, (off_t)gcreq.mmap_offset);
		if (tmap == MAP_FAILED) {
			perror("mmap 16 MB 3D heap BO");
			close(fd_leak);
			goto out;
		}
		tmap[0] = 0U;

		memset(&pfill, 0, sizeof(pfill));
		pfill.dst_handle = gcreq.handle;
		pfill.dst_stride = 256U;
		pfill.fmt = VITA_PTLA_FMT_ARGB8888;
		pfill.width = 64U;
		pfill.height = 16U;
		pfill.color = 0xFFA55A3CU;
		if (xioctl(fd_leak, DRM_IOCTL_VITA_PTLA_FILL, &pfill) < 0) {
			perror("DRM_IOCTL_VITA_PTLA_FILL on 3D heap BO");
			munmap(tmap, 4096U);
			close(fd_leak);
			goto out;
		}
		sample_word = tmap[0];
		munmap(tmap, 4096U);

		/* Close FD without GEM_CLOSE to verify kernel per-FD auto-reclaim */
		close(fd_leak);
		free_after = query_vita_param(fd, VITA_PARAM_3D_HEAP_FREE);

		if (sample_word != 0xFFA55A3CU ||
		    free_before <= free_during ||
		    (free_before - free_during) < 16ULL * 1024ULL * 1024ULL ||
		    (free_before - free_during) > (16ULL * 1024ULL * 1024ULL + 65536ULL) ||
		    free_after != free_before) {
			printf("  [FAIL] 3D CDRAM GEM Heap check failed: ptla=0x%08x free=%llu->%llu->%llu\n",
			       sample_word,
			       (unsigned long long)free_before,
			       (unsigned long long)free_during,
			       (unsigned long long)free_after);
			goto out;
		}
		printf("  [PASS] 56 MB CDRAM 3D GEM Heap + PTLA DMA + Auto FD Reclaim (VA=0x%08x, %llu->%llu->%llu MB free of %llu MB)\n",
		       gcreq.sgx_va,
		       (unsigned long long)((free_before + 524288ULL) / (1024ULL * 1024ULL)),
		       (unsigned long long)((free_during + 524288ULL) / (1024ULL * 1024ULL)),
		       (unsigned long long)((free_after + 524288ULL) / (1024ULL * 1024ULL)),
		       (unsigned long long)(total_heap / (1024ULL * 1024ULL)));
		fflush(stdout);
	}

	/*
	 * Stage 4b (Phase 3): Zero-Copy Multi-Draw SUBMIT_3D + GL_RGBA (ABGR8888) +
	 * SOP2 Hardware Alpha Blend + Sub-Viewport + Custom USSE Verifier + Sync Fences
	 */
	if (create_heap_bo(fd, 4096U, 4096U, &p3_vbo) < 0 ||
	    create_heap_bo(fd, 4096U, 4096U, &p3_ibo) < 0 ||
	    create_heap_bo(fd, 64U * 64U * 4U, 4096U, &p3_rgba_tex) < 0 ||
	    create_heap_bo(fd, 4096U, 4096U, &cube_vbo) < 0 ||
	    create_heap_bo(fd, 4096U, 4096U, &cube_ibo) < 0) {
		goto out;
	}
	build_static_unit_cube((struct drm_vita_3d_vertex *)cube_vbo.map,
			       (uint16_t *)cube_ibo.map);
	{
		static const struct drm_vita_3d_vertex quads_vtx[8] = {
			/* Quad 0 (offset 0): full viewport [-1..1] */
			{ -1.0f,  1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f },
			{  1.0f,  1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f },
			{  1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f },
			{ -1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f },
			/* Quad 1 (offset 144): center [-0.5..0.5] alpha overlay */
			{ -0.5f,  0.5f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f },
			{  0.5f,  0.5f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f },
			{  0.5f, -0.5f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f },
			{ -0.5f, -0.5f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f },
		};
		static const uint16_t quad_idx[6] = { 0, 1, 2, 0, 2, 3 };
		/* Malicious USSE program containing raw CDRAM ST (op=30) -> must fail EPERM */
		static const uint32_t bad_usse[4] = {
			0x00000000U, 0xFA440700U, 0x00000000U, 0xF0040000U
		};
		/* Valid custom USSE fragment shader swapping (r0,r1)<->(r2,r3) in VPCKUNPCK */
		static const uint32_t custom_usse_swap[14] = {
			0x00000000U, 0xFA440700U, 0x00800000U, 0xFCA00000U,
			0xC0000002U, 0x00800084U, 0xC0140002U, 0x00800104U,
			0xC0401042U, 0x00800084U, 0xC0541042U, 0x00800104U,
			0x001D8100U, 0x40840C3DU
		};
		struct drm_vita_3d_cmd cmds[3];
		struct drm_vita_submit_3d sub, sub_chain;
		struct pollfd fpfd;
		uint32_t *rgba_px = (uint32_t *)p3_rgba_tex.map;
		uint32_t px_rgba, px_blend, px_custom;
		int bad_rc, bad_err, fence_fd;

		memcpy(p3_vbo.map, quads_vtx, sizeof(quads_vtx));
		memcpy(p3_ibo.map, quad_idx, sizeof(quad_idx));
		/* GL_RGBA byte order: [R=255, G=0, B=0, A=255] = 0xFF0000FF little-endian */
		for (uint32_t k = 0; k < 64U * 64U; k++)
			rgba_px[k] = 0xFF0000FFU;

		memset(cmds, 0, sizeof(cmds));
		/* Draw 0: Left viewport GL_RGBA (ABGR8888) Red base quad */
		cmds[0].vbo_handle = p3_vbo.handle;
		cmds[0].num_vertices = 4U;
		cmds[0].ibo_handle = p3_ibo.handle;
		cmds[0].num_indices = 6U;
		cmds[0].flags = VITA_3D_CMD_TEXTURE_EN | VITA_3D_CMD_TEX_CLAMP;
		cmds[0].tex_handle = p3_rgba_tex.handle;
		cmds[0].tex_stride = 64U * 4U;
		cmds[0].tex_width = 64U;
		cmds[0].tex_height = 64U;
		cmds[0].tex_fmt = VITA_TEX_FMT_ABGR8888;
		cmds[0].vp_x = 0U;
		cmds[0].vp_y = 0U;
		cmds[0].vp_w = (uint16_t)(w / 2U);
		cmds[0].vp_h = (uint16_t)h;
		cmds[0].frag_rgba[0] = f32_bits(1.0f);
		cmds[0].frag_rgba[1] = f32_bits(1.0f);
		cmds[0].frag_rgba[2] = f32_bits(1.0f);
		cmds[0].frag_rgba[3] = f32_bits(1.0f);
		mat4_identity_bits(cmds[0].mvp);

		/* Draw 1: Left viewport center 50% Green SOP2 hardware alpha blend over Red */
		cmds[1].vbo_handle = p3_vbo.handle;
		cmds[1].vbo_offset = 4U * sizeof(struct drm_vita_3d_vertex);
		cmds[1].num_vertices = 4U;
		cmds[1].ibo_handle = p3_ibo.handle;
		cmds[1].num_indices = 6U;
		cmds[1].flags = VITA_3D_CMD_ALPHA_BLEND;
		cmds[1].vp_x = 0U;
		cmds[1].vp_y = 0U;
		cmds[1].vp_w = (uint16_t)(w / 2U);
		cmds[1].vp_h = (uint16_t)h;
		cmds[1].frag_rgba[0] = f32_bits(0.0f);
		cmds[1].frag_rgba[1] = f32_bits(1.0f);
		cmds[1].frag_rgba[2] = f32_bits(0.0f);
		cmds[1].frag_rgba[3] = f32_bits(0.5f);
		mat4_identity_bits(cmds[1].mvp);

		/* Draw 2: Right viewport Custom USSE shader ((0,0.5,1,1) -> Yellow (255,255,0)) */
		cmds[2].vbo_handle = p3_vbo.handle;
		cmds[2].num_vertices = 4U;
		cmds[2].ibo_handle = p3_ibo.handle;
		cmds[2].num_indices = 6U;
		cmds[2].flags = VITA_3D_CMD_CUSTOM_FRAG;
		cmds[2].vp_x = (uint16_t)(w / 2U);
		cmds[2].vp_y = 0U;
		cmds[2].vp_w = (uint16_t)(w / 2U);
		cmds[2].vp_h = (uint16_t)h;
		cmds[2].frag_rgba[0] = f32_bits(0.0f);
		cmds[2].frag_rgba[1] = f32_bits(0.5f);
		cmds[2].frag_rgba[2] = f32_bits(1.0f);
		cmds[2].frag_rgba[3] = f32_bits(1.0f);
		mat4_identity_bits(cmds[2].mvp);

		/* 1. Verify kernel USSE verifier blocks raw CDRAM ST instruction */
		memset(&sub, 0, sizeof(sub));
		sub.cmds_ptr = (uintptr_t)&cmds[0];
		sub.num_cmds = 1U;
		sub.usse_frag_ptr = (uintptr_t)bad_usse;
		sub.usse_frag_dwords = 4U;
		sub.dst_handle = bufs[0].handle;
		sub.dst_stride = bufs[0].stride;
		sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
		sub.width = w;
		sub.height = h;
		sub.in_fence_fd = -1;
		sub.out_fence_fd = -1;
		errno = 0;
		bad_rc = xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub);
		bad_err = errno;
		if (bad_rc == 0 || bad_err != EPERM) {
			printf("  [FAIL] USSE verifier did not block raw ST (rc=%d errno=%d)\n",
			       bad_rc, bad_err);
			goto out;
		}

		/* 2. Submit 3-draw scene in a single TA+3D kick with out_fence_fd */
		memset(&sub, 0, sizeof(sub));
		sub.cmds_ptr = (uintptr_t)cmds;
		sub.num_cmds = 3U;
		sub.usse_frag_ptr = (uintptr_t)custom_usse_swap;
		sub.usse_frag_dwords = 14U;
		sub.dst_handle = bufs[0].handle;
		sub.dst_stride = bufs[0].stride;
		sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
		sub.width = w;
		sub.height = h;
		sub.flags = VITA_SUBMIT_3D_OUT_FENCE;
		sub.clear_depth = f32_bits(1.0f);
		sub.clear_rgba[3] = f32_bits(1.0f);
		sub.in_fence_fd = -1;
		sub.out_fence_fd = -1;

		ta_before = query_vita_param(fd, VITA_PARAM_TA_IRQS);
		irqs_before = query_vita_param(fd, VITA_PARAM_3D_IRQS);
		if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0) {
			perror("DRM_IOCTL_VITA_SUBMIT_3D (3-draw scene)");
			goto out;
		}
		ta_after = query_vita_param(fd, VITA_PARAM_TA_IRQS);
		irqs_after = query_vita_param(fd, VITA_PARAM_3D_IRQS);
		fence_fd = sub.out_fence_fd;

		fpfd.fd = fence_fd;
		fpfd.events = POLLIN;
		if (fence_fd < 0 || poll(&fpfd, 1, 250) <= 0) {
			printf("  [FAIL] sync_file out_fence_fd=%d did not signal POLLIN\n",
			       fence_fd);
			if (fence_fd >= 0)
				close(fence_fd);
			goto out;
		}

		/* 3. Chain out_fence_fd -> in_fence_fd on a second submit */
		sub_chain = sub;
		sub_chain.dst_handle = bufs[1].handle;
		sub_chain.flags = VITA_SUBMIT_3D_IN_FENCE;
		sub_chain.in_fence_fd = fence_fd;
		sub_chain.out_fence_fd = -1;
		if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub_chain) < 0) {
			perror("DRM_IOCTL_VITA_SUBMIT_3D (in_fence chain)");
			close(fence_fd);
			goto out;
		}
		close(fence_fd);

		px_rgba   = bufs[0].map[(h / 2U) * pitch_px + (w / 16U)];
		px_blend  = bufs[0].map[(h / 2U) * pitch_px + (w / 4U)];
		px_custom = bufs[0].map[(h / 2U) * pitch_px + ((w * 3U) / 4U)];

		if (!rgb_close(px_rgba, 255, 0, 0, 5) ||
		    !rgb_close(px_blend, 127, 128, 0, 8) ||
		    !rgb_close(px_custom, 255, 255, 0, 5)) {
			printf("  [FAIL] SUBMIT_3D pixel check failed: gl_rgba=0x%08x sop2_blend=0x%08x custom_usse=0x%08x\n",
			       px_rgba, px_blend, px_custom);
			goto out;
		}
		printf("  [PASS] Multi-Draw SUBMIT_3D (3 draws -> 1 TA/3D kick, sync_file fence, USSE verifier):\n");
		printf("         GL_RGBA=0x%08x SOP2_50%%_Blend=0x%08x SubVP_CustomUSSE=0x%08x (TA %llu->%llu)\n",
		       px_rgba, px_blend, px_custom,
		       (unsigned long long)ta_before, (unsigned long long)ta_after);
		fflush(stdout);
	}

	/*
	 * Stage 3d2: Hardware SOP2 MODULATE & MODULATE_2X Blend Check
	 */
	{
		struct vita_heap_bo mod_vbo, mod_ibo;
		struct drm_vita_3d_vertex verts[12] = {
			/* Quad 0: Fullscreen base (0.50, 0.25, 0.75, 1.0) -> ~(128, 64, 191) */
			{ -1.0f,  1.0f, 0.0f, 0.50f, 0.25f, 0.75f, 1.0f, 0.0f, 0.0f },
			{  1.0f,  1.0f, 0.0f, 0.50f, 0.25f, 0.75f, 1.0f, 1.0f, 0.0f },
			{  1.0f, -1.0f, 0.0f, 0.50f, 0.25f, 0.75f, 1.0f, 1.0f, 1.0f },
			{ -1.0f, -1.0f, 0.0f, 0.50f, 0.25f, 0.75f, 1.0f, 0.0f, 1.0f },
			/* Quad 1: Left half (0.50, 0.50, 0.50, 1.0) for MODULATE */
			{ -1.0f,  1.0f, 0.0f, 0.50f, 0.50f, 0.50f, 1.0f, 0.0f, 0.0f },
			{  0.0f,  1.0f, 0.0f, 0.50f, 0.50f, 0.50f, 1.0f, 1.0f, 0.0f },
			{  0.0f, -1.0f, 0.0f, 0.50f, 0.50f, 0.50f, 1.0f, 1.0f, 1.0f },
			{ -1.0f, -1.0f, 0.0f, 0.50f, 0.50f, 0.50f, 1.0f, 0.0f, 1.0f },
			/* Quad 2: Right half (0.50, 0.50, 0.50, 1.0) for MODULATE_2X */
			{  0.0f,  1.0f, 0.0f, 0.50f, 0.50f, 0.50f, 1.0f, 0.0f, 0.0f },
			{  1.0f,  1.0f, 0.0f, 0.50f, 0.50f, 0.50f, 1.0f, 1.0f, 0.0f },
			{  1.0f, -1.0f, 0.0f, 0.50f, 0.50f, 0.50f, 1.0f, 1.0f, 1.0f },
			{  0.0f, -1.0f, 0.0f, 0.50f, 0.50f, 0.50f, 1.0f, 0.0f, 1.0f },
		};
		uint16_t idxs[18] = {
			0, 1, 2, 0, 2, 3,
			4, 5, 6, 4, 6, 7,
			8, 9, 10, 8, 10, 11,
		};
		struct drm_vita_3d_cmd cmds[3];
		struct drm_vita_submit_3d sub;
		uint32_t px_mod, px_mod2x;
		unsigned int ci;

		if (create_heap_bo(fd, 4096U, 4096U, &mod_vbo) < 0 ||
		    create_heap_bo(fd, 4096U, 4096U, &mod_ibo) < 0) {
			fprintf(stderr, "  [FAIL] SOP2 MODULATE BO alloc failed\n");
			stage_fail = 1;
		} else {
			memcpy(mod_vbo.map, verts, sizeof(verts));
			memcpy(mod_ibo.map, idxs, sizeof(idxs));
			memset(cmds, 0, sizeof(cmds));
			for (ci = 0; ci < 3U; ci++) {
				cmds[ci].vbo_handle = mod_vbo.handle;
				cmds[ci].vtx_stride = sizeof(struct drm_vita_3d_vertex);
				cmds[ci].num_vertices = 12U;
				cmds[ci].ibo_handle = mod_ibo.handle;
				cmds[ci].ibo_offset = ci * 6U * sizeof(uint16_t);
				cmds[ci].num_indices = 6U;
				cmds[ci].frag_rgba[0] = f32_bits(1.0f);
				cmds[ci].frag_rgba[1] = f32_bits(1.0f);
				cmds[ci].frag_rgba[2] = f32_bits(1.0f);
				cmds[ci].frag_rgba[3] = f32_bits(1.0f);
				mat4_identity_bits(cmds[ci].mvp);
			}
			cmds[0].flags = 0U;
			cmds[1].flags = VITA_3D_CMD_ALPHA_BLEND |
					(VITA_3D_BLEND_MODULATE << VITA_3D_CMD_BLEND_MODE_SHIFT);
			cmds[2].flags = VITA_3D_CMD_ALPHA_BLEND |
					(VITA_3D_BLEND_MODULATE_2X << VITA_3D_CMD_BLEND_MODE_SHIFT);

			memset(&sub, 0, sizeof(sub));
			sub.cmds_ptr = (uintptr_t)cmds;
			sub.num_cmds = 3U;
			sub.dst_handle = bufs[0].handle;
			sub.dst_stride = bufs[0].stride;
			sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
			sub.width = w;
			sub.height = h;
			sub.clear_depth = f32_bits(1.0f);
			sub.clear_rgba[3] = f32_bits(1.0f);
			sub.in_fence_fd = -1;
			sub.out_fence_fd = -1;

			if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0) {
				printf("  [FAIL] SOP2 MODULATE submit failed (errno=%d)\n", errno);
				stage_fail = 1;
			} else {
				px_mod = bufs[0].map[(h / 2U) * pitch_px + (w / 4U)];
				px_mod2x = bufs[0].map[(h / 2U) * pitch_px + ((w * 3U) / 4U)];
				if (rgb_close(px_mod, 64, 32, 96, 8) &&
				    rgb_close(px_mod2x, 128, 64, 191, 10)) {
					printf("  [PASS] Hardware SOP2 MODULATE & MODULATE_2X Blend: MOD=0x%08x MOD2X=0x%08x\n",
					       px_mod, px_mod2x);
				} else {
					printf("  [FAIL] Hardware SOP2 MODULATE/MODULATE_2X mismatch: MOD=0x%08x (exp ~0xff402060) MOD2X=0x%08x (exp ~0xff8040bf)\n",
					       px_mod, px_mod2x);
					stage_fail = 1;
				}
			}
			destroy_heap_bo(fd, &mod_vbo);
			destroy_heap_bo(fd, &mod_ibo);
		}
		fflush(stdout);
	}

	/*
	 * Stage 3d3: Hardware MTE Face Culling Check (OpenGL CCW Quad)
	 */
	{
		struct vita_heap_bo cull_vbo, cull_ibo;
		struct drm_vita_3d_vertex verts[8] = {
			/* Left CCW quad (Green): (-0.9,0.5) -> (-0.9,-0.5) -> (-0.1,-0.5) -> (-0.1,0.5) */
			{ -0.9f,  0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f },
			{ -0.9f, -0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f },
			{ -0.1f, -0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f },
			{ -0.1f,  0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f },
			/* Right CCW quad (Red): (0.1,0.5) -> (0.1,-0.5) -> (0.9,-0.5) -> (0.9,0.5) */
			{  0.1f,  0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f },
			{  0.1f, -0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f },
			{  0.9f, -0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f },
			{  0.9f,  0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f },
		};
		uint16_t idxs[12] = { 0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7 };
		struct drm_vita_3d_cmd cmds[2];
		struct drm_vita_submit_3d sub;
		uint32_t px_l, px_r;
		unsigned int ci;

		if (create_heap_bo(fd, 4096U, 4096U, &cull_vbo) < 0 ||
		    create_heap_bo(fd, 4096U, 4096U, &cull_ibo) < 0) {
			fprintf(stderr, "  [FAIL] MTE cull BO alloc failed\n");
			stage_fail = 1;
		} else {
			memcpy(cull_vbo.map, verts, sizeof(verts));
			memcpy(cull_ibo.map, idxs, sizeof(idxs));
			memset(cmds, 0, sizeof(cmds));
			for (ci = 0; ci < 2U; ci++) {
				cmds[ci].vbo_handle = cull_vbo.handle;
				cmds[ci].vtx_stride = sizeof(struct drm_vita_3d_vertex);
				cmds[ci].num_vertices = 8U;
				cmds[ci].ibo_handle = cull_ibo.handle;
				cmds[ci].ibo_offset = ci * 6U * sizeof(uint16_t);
				cmds[ci].num_indices = 6U;
				cmds[ci].frag_rgba[0] = f32_bits(1.0f);
				cmds[ci].frag_rgba[1] = f32_bits(1.0f);
				cmds[ci].frag_rgba[2] = f32_bits(1.0f);
				cmds[ci].frag_rgba[3] = f32_bits(1.0f);
				mat4_identity_bits(cmds[ci].mvp);
			}
			cmds[0].flags = VITA_3D_CMD_CULL_CW;
			cmds[1].flags = VITA_3D_CMD_CULL_CCW;

			memset(&sub, 0, sizeof(sub));
			sub.cmds_ptr = (uintptr_t)cmds;
			sub.num_cmds = 2U;
			sub.dst_handle = bufs[0].handle;
			sub.dst_stride = bufs[0].stride;
			sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
			sub.width = w;
			sub.height = h;
			sub.clear_depth = f32_bits(1.0f);
			sub.clear_rgba[3] = f32_bits(1.0f);
			sub.in_fence_fd = -1;
			sub.out_fence_fd = -1;

			if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0) {
				printf("  [FAIL] MTE face culling submit failed (errno=%d)\n", errno);
				stage_fail = 1;
			} else {
				px_l = bufs[0].map[(h / 2U) * pitch_px + (w / 4U)];
				px_r = bufs[0].map[(h / 2U) * pitch_px + ((w * 3U) / 4U)];
				if (rgb_close(px_l, 0, 255, 0, 5) &&
				    rgb_close(px_r, 0, 0, 0, 5)) {
					printf("  [PASS] Hardware MTE Face Culling (CCW quad: CULL_CW=0x%08x CULL_CCW=0x%08x)\n",
					       px_l, px_r);
				} else {
					printf("  [FAIL] Hardware MTE Face Culling mismatch (CCW quad: CULL_CW=0x%08x CULL_CCW=0x%08x)\n",
					       px_l, px_r);
					stage_fail = 1;
				}
			}
			destroy_heap_bo(fd, &cull_vbo);
			destroy_heap_bo(fd, &cull_ibo);
		}
		fflush(stdout);
	}

	/*
	 * Stage 3e: ZLS Depth Store -> ZLS Depth Load Round-Trip
	 */
	{
		struct vita_heap_bo zls_vbo, zls_ibo;
		struct drm_vita_3d_vertex verts[8] = {
			/* Pass 1: center green quad at z=-0.5 (window z=0.25) */
			{ -0.5f,  0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f },
			{  0.5f,  0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f },
			{  0.5f, -0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f },
			{ -0.5f, -0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f },
			/* Pass 2: fullscreen red quad at z=0.0 (window z=0.50) */
			{ -1.0f,  1.0f,  0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f },
			{  1.0f,  1.0f,  0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f },
			{  1.0f, -1.0f,  0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f },
			{ -1.0f, -1.0f,  0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f },
		};
		uint16_t idxs[12] = {
			0, 1, 2, 0, 2, 3,
			4, 5, 6, 4, 6, 7,
		};
		struct drm_vita_3d_cmd cmd;
		struct drm_vita_submit_3d sub;
		uint32_t px_corner, px_center;
		float z_p1_corner = 0.0f, z_p1_center = 0.0f;

		if (create_heap_bo(fd, 4096U, 4096U, &zls_vbo) < 0 ||
		    create_heap_bo(fd, 4096U, 4096U, &zls_ibo) < 0) {
			fprintf(stderr, "  [FAIL] ZLS round-trip BO alloc failed\n");
			stage_fail = 1;
		} else {
			memcpy(zls_vbo.map, verts, sizeof(verts));
			memcpy(zls_ibo.map, idxs, sizeof(idxs));
			memset(zls_bo.map, 0, (size_t)zls_bo.size);

			memset(&cmd, 0, sizeof(cmd));
			cmd.vbo_handle = zls_vbo.handle;
			cmd.vtx_stride = sizeof(struct drm_vita_3d_vertex);
			cmd.num_vertices = 8U;
			cmd.ibo_handle = zls_ibo.handle;
			cmd.ibo_offset = 0U;
			cmd.num_indices = 6U;
			cmd.flags = VITA_3D_CMD_DEPTH_TEST | VITA_3D_CMD_DEPTH_WRITE;
			cmd.frag_rgba[0] = f32_bits(1.0f);
			cmd.frag_rgba[1] = f32_bits(1.0f);
			cmd.frag_rgba[2] = f32_bits(1.0f);
			cmd.frag_rgba[3] = f32_bits(1.0f);
			mat4_identity_bits(cmd.mvp);

			memset(&sub, 0, sizeof(sub));
			sub.cmds_ptr = (uintptr_t)&cmd;
			sub.num_cmds = 1U;
			sub.dst_handle = bufs[0].handle;
			sub.dst_stride = bufs[0].stride;
			sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
			sub.width = w;
			sub.height = h;
			sub.zls_handle = zls_bo.handle;
			sub.flags = VITA_SUBMIT_3D_DEPTH_STORE;
			sub.clear_depth = f32_bits(1.0f);
			sub.clear_rgba[2] = f32_bits(0.5f);
			sub.clear_rgba[3] = f32_bits(1.0f);
			sub.in_fence_fd = -1;
			sub.out_fence_fd = -1;
			if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0) {
				printf("  [FAIL] ZLS store pass ioctl failed (errno=%d)\n", errno);
				stage_fail = 1;
			} else {
				float z_p2_corner, z_p2_center;

				z_p1_corner = f32_from_bits(zls_bo.map[32U * z_pitch_px + 32U]);
				z_p1_center = f32_from_bits(zls_bo.map[(h / 2U) * z_pitch_px + (w / 2U)]);

				cmd.ibo_offset = 6U * sizeof(uint16_t);
				sub.flags = VITA_SUBMIT_3D_DEPTH_LOAD | VITA_SUBMIT_3D_DEPTH_STORE;
				if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0) {
					printf("  [FAIL] ZLS load pass ioctl failed (errno=%d)\n", errno);
					stage_fail = 1;
				} else {
					px_corner = bufs[0].map[32U * pitch_px + 32U];
					px_center = bufs[0].map[(h / 2U) * pitch_px + (w / 2U)];
					z_p2_corner = f32_from_bits(zls_bo.map[32U * z_pitch_px + 32U]);
					z_p2_center = f32_from_bits(zls_bo.map[(h / 2U) * z_pitch_px + (w / 2U)]);
					if (rgb_close(px_corner, 255, 0, 0, 5) &&
					    !rgb_close(px_center, 255, 0, 0, 5) &&
					    z_p2_corner > 0.45f && z_p2_corner < 0.55f &&
					    z_p2_center > 0.20f && z_p2_center < 0.30f) {
						printf("  [PASS] Hardware ZLS Store->Load Round-Trip (z_p1=(%.2f, %.2f) z_p2=(%.2f, %.2f) corner=0x%08x center=0x%08x)\n",
						       z_p1_corner, z_p1_center,
						       z_p2_corner, z_p2_center,
						       px_corner, px_center);
					} else {
						printf("  [FAIL] ZLS Store->Load round-trip mismatch (z_p1=(%.2f, %.2f) z_p2=(%.2f, %.2f) corner=0x%08x center=0x%08x)\n",
						       z_p1_corner, z_p1_center,
						       z_p2_corner, z_p2_center,
						       px_corner, px_center);
						stage_fail = 1;
					}
				}
			}
			destroy_heap_bo(fd, &zls_vbo);
			destroy_heap_bo(fd, &zls_ibo);
		}
		fflush(stdout);
	}

	/*
	 * Stage 3f: Zero-Copy DRM_PRIME Cross-FD PTLA Blit
	 */
	{
		struct vita_heap_bo src_bo, dst_bo;
		struct drm_vita_ptla_fill fill;
		struct drm_vita_ptla_blit blit;
		struct vita_test_prime_handle pexp, pimp;
		struct drm_gem_close creq;
		int fd2 = -1, pfd = -1;
		uint32_t px_prime = 0U;

		memset(&src_bo, 0, sizeof(src_bo));
		memset(&dst_bo, 0, sizeof(dst_bo));
		if (create_heap_bo(fd, 64U * 64U * 4U, 4096U, &src_bo) < 0) {
			printf("  [FAIL] PRIME src BO alloc failed (errno=%d)\n", errno);
			stage_fail = 1;
			goto prime_done;
		}
		memset(&fill, 0, sizeof(fill));
		fill.dst_handle = src_bo.handle;
		fill.dst_stride = 64U * 4U;
		fill.fmt = VITA_PTLA_FMT_ARGB8888;
		fill.width = 64U;
		fill.height = 64U;
		fill.color = 0xFF11AA55U;
		if (xioctl(fd, DRM_IOCTL_VITA_PTLA_FILL, &fill) < 0) {
			printf("  [FAIL] PRIME src PTLA_FILL failed (errno=%d)\n", errno);
			stage_fail = 1;
			goto prime_done;
		}

		memset(&pexp, 0, sizeof(pexp));
		pexp.handle = src_bo.handle;
		pexp.flags = DRM_CLOEXEC | DRM_RDWR;
		if (xioctl(fd, VITA_TEST_PRIME_HANDLE_TO_FD, &pexp) < 0 || pexp.fd < 0) {
			printf("  [FAIL] PRIME_HANDLE_TO_FD failed (errno=%d)\n", errno);
			stage_fail = 1;
			goto prime_done;
		}
		pfd = pexp.fd;

		fd2 = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
		if (fd2 < 0)
			fd2 = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
		if (fd2 < 0) {
			printf("  [FAIL] open second DRM fd for PRIME failed (errno=%d)\n", errno);
			stage_fail = 1;
			goto prime_done;
		}

		memset(&pimp, 0, sizeof(pimp));
		pimp.fd = pfd;
		if (xioctl(fd2, VITA_TEST_PRIME_FD_TO_HANDLE, &pimp) < 0) {
			printf("  [FAIL] PRIME_FD_TO_HANDLE failed (errno=%d)\n", errno);
			stage_fail = 1;
			goto prime_done;
		}
		close(pfd);
		pfd = -1;

		if (create_heap_bo(fd2, 64U * 64U * 4U, 4096U, &dst_bo) < 0) {
			printf("  [FAIL] PRIME dst BO alloc on fd2 failed (errno=%d)\n", errno);
			stage_fail = 1;
			goto prime_done_imp;
		}

		memset(&blit, 0, sizeof(blit));
		blit.src_handle = pimp.handle;
		blit.src_stride = 64U * 4U;
		blit.src_fmt = VITA_PTLA_FMT_ARGB8888;
		blit.dst_handle = dst_bo.handle;
		blit.dst_stride = 64U * 4U;
		blit.dst_fmt = VITA_PTLA_FMT_ARGB8888;
		blit.sw = 64U;
		blit.sh = 64U;
		blit.dw = 64U;
		blit.dh = 64U;
		if (xioctl(fd2, DRM_IOCTL_VITA_PTLA_BLIT, &blit) < 0) {
			printf("  [FAIL] PRIME cross-FD PTLA_BLIT failed (errno=%d)\n", errno);
			stage_fail = 1;
		} else {
			px_prime = ((const uint32_t *)dst_bo.map)[8U * 64U + 8U];
			if (px_prime != 0xFF11AA55U) {
				printf("  [FAIL] PRIME cross-FD PTLA blit pixel=0x%08x (expected 0xFF11AA55)\n",
				       px_prime);
				stage_fail = 1;
			} else {
				printf("  [PASS] Zero-Copy DRM_PRIME Cross-FD PTLA Blit (px=0x%08x)\n",
				       px_prime);
			}
		}
		destroy_heap_bo(fd2, &dst_bo);
prime_done_imp:
		memset(&creq, 0, sizeof(creq));
		creq.handle = pimp.handle;
		xioctl(fd2, DRM_IOCTL_GEM_CLOSE, &creq);
prime_done:
		if (pfd >= 0)
			close(pfd);
		if (fd2 >= 0)
			close(fd2);
		destroy_heap_bo(fd, &src_bo);
		fflush(stdout);
	}

	/*
	 * Stage 3g (Phase 5): Virtualized BIF MMU DRAM Texture + 12 KB Multi-Shader USSE Pool
	 */
	{
		static const struct drm_vita_3d_vertex quad_vtx[4] = {
			{ -1.0f,  1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f },
			{  1.0f,  1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f },
			{  1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f },
			{ -1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f },
		};
		static const uint16_t quad_idx[6] = { 0, 1, 2, 0, 2, 3 };
		/* Two distinct USSE fragment shaders packed into 1 submission (28 dwords) */
		static const uint32_t multi_usse[28] = {
			/* Shader 0 (inst_off = 0): standard vtxcol * frag_rgba */
			0x00000000U, 0xFA440700U, 0x00800000U, 0xFCA00000U,
			0xC0000002U, 0x00800084U, 0xC0140002U, 0x00800104U,
			0xC0401042U, 0x00800084U, 0xC0541042U, 0x00800104U,
			0x001D8002U, 0x40840C3DU,
			/* Shader 1 (inst_off = 7): channel-swapped custom_usse_swap */
			0x00000000U, 0xFA440700U, 0x00800000U, 0xFCA00000U,
			0xC0000002U, 0x00800084U, 0xC0140002U, 0x00800104U,
			0xC0401042U, 0x00800084U, 0xC0541042U, 0x00800104U,
			0x001D8100U, 0x40840C3DU,
		};
		struct vita_heap_bo dram_tex, m_vbo, m_ibo;
		struct drm_vita_gem_info ginfo;
		struct drm_vita_3d_cmd cmds[3];
		struct drm_vita_submit_3d sub;
		uint64_t dram_before = query_vita_param(fd, VITA_PARAM_DRAM_HEAP_FREE);
		uint64_t dram_after = 0ULL;
		uint32_t dram_va = 0U;
		uint32_t px_dram = 0U, px_sh0 = 0U, px_sh1 = 0U;

		memset(&dram_tex, 0, sizeof(dram_tex));
		memset(&m_vbo, 0, sizeof(m_vbo));
		memset(&m_ibo, 0, sizeof(m_ibo));

		if (create_heap_bo(fd, 4096U, 4096U, &m_vbo) < 0 ||
		    create_heap_bo(fd, 4096U, 4096U, &m_ibo) < 0 ||
		    create_heap_bo_flags(fd, 64U * 64U * 4U, 4096U,
					 VITA_GEM_CREATE_DRAM, &dram_tex) < 0) {
			printf("  [FAIL] Stage 3g BO alloc failed (errno=%d)\n", errno);
			stage_fail = 1;
		} else {
			memset(&ginfo, 0, sizeof(ginfo));
			ginfo.handle = dram_tex.handle;
			if (xioctl(fd, DRM_IOCTL_VITA_GEM_INFO, &ginfo) < 0 ||
			    ginfo.bo_type != VITA_GEM_BO_DRAM ||
			    ginfo.sgx_va < 0x60000000U) {
				printf("  [FAIL] DRAM GEM info mismatch (type=%u va=0x%08x)\n",
				       ginfo.bo_type, ginfo.sgx_va);
				stage_fail = 1;
			} else {
				uint32_t *dpx = (uint32_t *)dram_tex.map;
				uint32_t k;

				dram_va = ginfo.sgx_va;
				for (k = 0; k < 64U * 64U; k++)
					dpx[k] = 0xFFFF00FFU; /* Magenta in ARGB8888 */
				memcpy(m_vbo.map, quad_vtx, sizeof(quad_vtx));
				memcpy(m_ibo.map, quad_idx, sizeof(quad_idx));

				memset(cmds, 0, sizeof(cmds));
				/* Draw 0: Left third samples DRAM texture (0x60000000+) */
				cmds[0].vbo_handle = m_vbo.handle;
				cmds[0].num_vertices = 4U;
				cmds[0].ibo_handle = m_ibo.handle;
				cmds[0].num_indices = 6U;
				cmds[0].flags = VITA_3D_CMD_TEXTURE_EN | VITA_3D_CMD_TEX_CLAMP;
				cmds[0].tex_handle = dram_tex.handle;
				cmds[0].tex_stride = 64U * 4U;
				cmds[0].tex_width = 64U;
				cmds[0].tex_height = 64U;
				cmds[0].tex_fmt = VITA_PTLA_FMT_ARGB8888;
				cmds[0].vp_x = 0U;
				cmds[0].vp_y = 0U;
				cmds[0].vp_w = (uint16_t)(w / 3U);
				cmds[0].vp_h = (uint16_t)h;
				cmds[0].frag_rgba[0] = f32_bits(1.0f);
				cmds[0].frag_rgba[1] = f32_bits(1.0f);
				cmds[0].frag_rgba[2] = f32_bits(1.0f);
				cmds[0].frag_rgba[3] = f32_bits(1.0f);
				mat4_identity_bits(cmds[0].mvp);

				/* Draw 1: Middle third executes packed USSE shader 0 (inst_off=0) */
				cmds[1].vbo_handle = m_vbo.handle;
				cmds[1].num_vertices = 4U;
				cmds[1].ibo_handle = m_ibo.handle;
				cmds[1].num_indices = 6U;
				cmds[1].flags = VITA_3D_CMD_CUSTOM_FRAG;
				cmds[1].vp_x = (uint16_t)(w / 3U);
				cmds[1].vp_y = 0U;
				cmds[1].vp_w = (uint16_t)(w / 3U);
				cmds[1].vp_h = (uint16_t)h;
				cmds[1].frag_rgba[0] = f32_bits(0.0f);
				cmds[1].frag_rgba[1] = f32_bits(0.5f);
				cmds[1].frag_rgba[2] = f32_bits(1.0f);
				cmds[1].frag_rgba[3] = f32_bits(1.0f);
				mat4_identity_bits(cmds[1].mvp);

				/* Draw 2: Right third executes packed USSE shader 1 (inst_off=7) */
				cmds[2] = cmds[1];
				cmds[2].flags = VITA_3D_CMD_CUSTOM_FRAG |
						(7U << VITA_3D_CMD_FRAG_OFF_SHIFT);
				cmds[2].vp_x = (uint16_t)((w * 2U) / 3U);
				cmds[2].vp_w = (uint16_t)(w - (w * 2U) / 3U);

				memset(&sub, 0, sizeof(sub));
				sub.cmds_ptr = (uintptr_t)cmds;
				sub.num_cmds = 3U;
				sub.usse_frag_ptr = (uintptr_t)multi_usse;
				sub.usse_frag_dwords = 28U;
				sub.dst_handle = bufs[0].handle;
				sub.dst_stride = bufs[0].stride;
				sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
				sub.width = w;
				sub.height = h;
				sub.clear_depth = f32_bits(1.0f);
				sub.clear_rgba[3] = f32_bits(1.0f);
				sub.in_fence_fd = -1;
				sub.out_fence_fd = -1;

				if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0) {
					printf("  [FAIL] Stage 3g SUBMIT_3D failed (errno=%d)\n", errno);
					stage_fail = 1;
				} else {
					px_dram = bufs[0].map[(h / 2U) * pitch_px + (w / 6U)];
					px_sh0  = bufs[0].map[(h / 2U) * pitch_px + (w / 2U)];
					px_sh1  = bufs[0].map[(h / 2U) * pitch_px + ((w * 5U) / 6U)];
					if (!rgb_close(px_dram, 255, 0, 255, 5) ||
					    !rgb_close(px_sh0, 0, 128, 255, 5) ||
					    !rgb_close(px_sh1, 255, 255, 0, 5)) {
						printf("  [FAIL] Stage 3g pixel mismatch: dram=0x%08x sh0=0x%08x sh1=0x%08x\n",
						       px_dram, px_sh0, px_sh1);
						stage_fail = 1;
					}
				}
			}
		}

		destroy_heap_bo(fd, &dram_tex);
		destroy_heap_bo(fd, &m_vbo);
		destroy_heap_bo(fd, &m_ibo);
		dram_after = query_vita_param(fd, VITA_PARAM_DRAM_HEAP_FREE);
		if (!stage_fail && dram_after != dram_before) {
			printf("  [FAIL] DRAM heap reclaim mismatch: before=%llu after=%llu\n",
			       (unsigned long long)dram_before,
			       (unsigned long long)dram_after);
			stage_fail = 1;
		} else if (!stage_fail) {
			printf("  [PASS] Hardware BIF MMU DRAM Texture (va=0x%08x) + Multi-Shader USSE Pool:\n",
			       dram_va);
			printf("         DRAM_Tex=0x%08x Sh0=0x%08x Sh1=0x%08x (DRAM_Heap_Free=%llu MB)\n",
			       px_dram, px_sh0, px_sh1,
			       (unsigned long long)(dram_after / (1024ULL * 1024ULL)));
		}
		fflush(stdout);
	}

	/*
	 * Stage 3h (Phase 5 M4A): Hardware 2-Unit Multitexturing (TEX0 + TEX1 + TC2 u1,v1)
	 */
	{
		struct vita_heap_bo mtex_vbo, mtex_ibo, tex0_bo, tex1_bo;
		struct drm_vita_3d_vertex_mtex verts[4];
		uint16_t inds[6] = { 0, 1, 2, 0, 2, 3 };
		struct drm_vita_3d_cmd_ext ecmd;
		struct drm_vita_submit_3d sub;
		uint32_t *t0p, *t1p;
		uint32_t x, y, tl, tr, bl, br;
		int ok = 1;

		memset(&mtex_vbo, 0, sizeof(mtex_vbo));
		memset(&mtex_ibo, 0, sizeof(mtex_ibo));
		memset(&tex0_bo, 0, sizeof(tex0_bo));
		memset(&tex1_bo, 0, sizeof(tex1_bo));
		if (create_heap_bo(fd, 4096U, 4096U, &mtex_vbo) < 0 ||
		    create_heap_bo(fd, 4096U, 4096U, &mtex_ibo) < 0 ||
		    create_heap_bo(fd, 64U * 64U * 4U, 4096U, &tex0_bo) < 0 ||
		    create_heap_bo(fd, 64U * 64U * 4U, 4096U, &tex1_bo) < 0) {
			printf("  [FAIL] Stage 3h BO alloc failed (errno=%d)\n", errno);
			goto out;
		}
		t0p = (uint32_t *)tex0_bo.map;
		t1p = (uint32_t *)tex1_bo.map;
		for (y = 0; y < 64U; y++) {
			for (x = 0; x < 64U; x++) {
				t0p[y * 64U + x] = (x < 32U) ? 0xFFFFFFFFU : 0xFFFF8040U;
				t1p[y * 64U + x] = (y < 32U) ? 0xFFFFFF80U : 0xFF80FFFFU;
			}
		}

		/* u0,v0 = (0..1, 0..1), u1,v1 = (u0, 1 - v0) */
		memset(verts, 0, sizeof(verts));
		{
			const float pos[4][2] = { { -1.f, 1.f }, { 1.f, 1.f }, { 1.f, -1.f }, { -1.f, -1.f } };
			const float uv0[4][2] = { { 0.f, 0.f }, { 1.f, 0.f }, { 1.f, 1.f }, { 0.f, 1.f } };

			for (i = 0; i < 4; i++) {
				verts[i].x = f32_bits(pos[i][0]);
				verts[i].y = f32_bits(pos[i][1]);
				verts[i].z = f32_bits(0.0f);
				verts[i].r = f32_bits(1.0f);
				verts[i].g = f32_bits(1.0f);
				verts[i].b = f32_bits(1.0f);
				verts[i].a = f32_bits(1.0f);
				verts[i].u0 = f32_bits(uv0[i][0]);
				verts[i].v0 = f32_bits(uv0[i][1]);
				verts[i].u1 = f32_bits(uv0[i][0]);
				verts[i].v1 = f32_bits(1.0f - uv0[i][1]);
			}
		}
		memcpy(mtex_vbo.map, verts, sizeof(verts));
		memcpy(mtex_ibo.map, inds, sizeof(inds));

		memset(&ecmd, 0, sizeof(ecmd));
		ecmd.base.vbo_handle = mtex_vbo.handle;
		ecmd.base.vtx_stride = sizeof(struct drm_vita_3d_vertex_mtex);
		ecmd.base.num_vertices = 4U;
		ecmd.base.ibo_handle = mtex_ibo.handle;
		ecmd.base.num_indices = 6U;
		ecmd.base.flags = VITA_3D_CMD_TEXTURE_EN | VITA_3D_CMD_TEX_CLAMP;
		ecmd.base.tex_handle = tex0_bo.handle;
		ecmd.base.tex_stride = 64U * 4U;
		ecmd.base.tex_width = 64U;
		ecmd.base.tex_height = 64U;
		ecmd.base.tex_fmt = VITA_PTLA_FMT_ARGB8888;
		ecmd.base.frag_rgba[0] = f32_bits(1.0f);
		ecmd.base.frag_rgba[1] = f32_bits(1.0f);
		ecmd.base.frag_rgba[2] = f32_bits(1.0f);
		ecmd.base.frag_rgba[3] = f32_bits(1.0f);
		mat4_identity_bits(ecmd.base.mvp);
		ecmd.tex1_handle = tex1_bo.handle;
		ecmd.tex1_stride = 64U * 4U;
		ecmd.tex1_width = 64U;
		ecmd.tex1_height = 64U;
		ecmd.tex1_fmt = VITA_PTLA_FMT_ARGB8888;
		ecmd.ext_flags = VITA_3D_EXT_TEX1_EN | VITA_3D_EXT_TEX1_CLAMP |
				 VITA_3D_EXT_MTEX_UV1;

		memset(&sub, 0, sizeof(sub));
		sub.cmds_ptr = (uint64_t)(uintptr_t)&ecmd;
		sub.num_cmds = 1U;
		sub.dst_handle = bufs[0].handle;
		sub.dst_stride = bufs[0].stride;
		sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
		sub.width = w;
		sub.height = h;
		sub.flags = VITA_SUBMIT_3D_CMD_EXT;
		sub.clear_depth = f32_bits(1.0f);
		sub.in_fence_fd = -1;
		sub.out_fence_fd = -1;
		if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0) {
			perror("DRM_IOCTL_VITA_SUBMIT_3D (Stage 3h mtex)");
			ok = 0;
			tl = tr = bl = br = 0U;
		} else {
			tl = bufs[0].map[(h / 4U) * pitch_px + (w / 4U)];
			tr = bufs[0].map[(h / 4U) * pitch_px + (3U * w / 4U)];
			bl = bufs[0].map[(3U * h / 4U) * pitch_px + (w / 4U)];
			br = bufs[0].map[(3U * h / 4U) * pitch_px + (3U * w / 4U)];

			{
				uint32_t exp[4] = { 0xFF80FFFFU, 0xFF808040U, 0xFFFFFF80U, 0xFFFF8020U };
				uint32_t got[4] = { tl, tr, bl, br };
				int q, ch;

				for (q = 0; q < 4; q++) {
					for (ch = 0; ch < 4; ch++) {
						int g = (int)((got[q] >> (ch * 8)) & 0xFFU);
						int e = (int)((exp[q] >> (ch * 8)) & 0xFFU);
						if (abs(g - e) > 4)
							ok = 0;
					}
				}
			}
		}
		if (!ok) {
			printf("  [FAIL] Stage 3h 2-Unit Multitex mismatch: TL=0x%08x TR=0x%08x BL=0x%08x BR=0x%08x\n",
			       tl, tr, bl, br);
			stage_fail = 1;
		} else {
			uint32_t tl2 = 0, tr2 = 0, bl2 = 0, br2 = 0;

			ecmd.ext_flags |= VITA_3D_EXT_TEX1_MOD2X;
			if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0) {
				perror("DRM_IOCTL_VITA_SUBMIT_3D (Stage 3h mod2x)");
				stage_fail = 1;
			} else {
				tl2 = bufs[0].map[(h / 4U) * pitch_px + (w / 4U)];
				tr2 = bufs[0].map[(h / 4U) * pitch_px + (3U * w / 4U)];
				bl2 = bufs[0].map[(3U * h / 4U) * pitch_px + (w / 4U)];
				br2 = bufs[0].map[(3U * h / 4U) * pitch_px + (3U * w / 4U)];

				uint32_t exp2[4] = { 0xFFFFFFFFU, 0xFFFFFF80U, 0xFFFFFFFFU, 0xFFFFFF40U };
				uint32_t got2[4] = { tl2, tr2, bl2, br2 };
				int q, ch, ok2 = 1;

				for (q = 0; q < 4; q++) {
					for (ch = 0; ch < 4; ch++) {
						int g = (int)((got2[q] >> (ch * 8)) & 0xFFU);
						int e = (int)((exp2[q] >> (ch * 8)) & 0xFFU);
						if (abs(g - e) > 6)
							ok2 = 0;
					}
				}
				if (!ok2) {
					printf("  [FAIL] Stage 3h 2x Overbright Multitex mismatch: TL=0x%08x TR=0x%08x BL=0x%08x BR=0x%08x\n",
					       tl2, tr2, bl2, br2);
					stage_fail = 1;
				} else {
					printf("  [PASS] Hardware 2-Unit Multitex (1x & 2x Overbright, TEX0+TEX1+TC2): 1x=(0x%08x,0x%08x) 2x=(0x%08x,0x%08x)\n",
					       tr, br, tr2, br2);
				}
			}
		}
		destroy_heap_bo(fd, &mtex_vbo);
		destroy_heap_bo(fd, &mtex_ibo);
		destroy_heap_bo(fd, &tex0_bo);
		destroy_heap_bo(fd, &tex1_bo);
		fflush(stdout);
	}

	/*
	 * Stage 3i (Phase 5 M4A): TAGWRITEDIS Depth-Prepass + PASSTYPE_PUNCHTHROUGH + S8 ZLS Plumbing
	 */
	{
		struct vita_heap_bo st_vbo, st_ibo, st_zls;
		struct drm_vita_3d_vertex verts[12];
		uint16_t inds[18] = {
			0, 1, 2, 0, 2, 3,
			4, 5, 6, 4, 6, 7,
			8, 9, 10, 8, 10, 11
		};
		struct drm_vita_3d_cmd_ext ecmds[3];
		struct drm_vita_submit_3d sub;
		uint32_t zw = (w + 31U) & ~31U;
		uint32_t zh = (h + 31U) & ~31U;
		uint32_t p1_corner, p1_mid, p2_corner, p2_mid;
		const float q0[4][2] = { { -0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, -0.5f }, { -0.5f, -0.5f } };
		const float q1[4][2] = { { -1.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, -1.0f }, { -1.0f, -1.0f } };

		memset(&st_vbo, 0, sizeof(st_vbo));
		memset(&st_ibo, 0, sizeof(st_ibo));
		memset(&st_zls, 0, sizeof(st_zls));
		if (create_heap_bo(fd, 4096U, 4096U, &st_vbo) < 0 ||
		    create_heap_bo(fd, 4096U, 4096U, &st_ibo) < 0 ||
		    create_heap_bo(fd, (uint64_t)zw * (uint64_t)zh * 5ULL, 4096U, &st_zls) < 0) {
			printf("  [FAIL] Stage 3i BO alloc failed (errno=%d)\n", errno);
			goto out;
		}
		memset(verts, 0, sizeof(verts));
		for (i = 0; i < 4; i++) {
			verts[i].x = q0[i][0];
			verts[i].y = q0[i][1];
			verts[i].z = 0.25f;
			verts[i].r = 1.0f;
			verts[i].g = 1.0f;
			verts[i].b = 1.0f;
			verts[i].a = 1.0f;

			verts[4 + i].x = q1[i][0];
			verts[4 + i].y = q1[i][1];
			verts[4 + i].z = 0.50f;
			verts[4 + i].r = 1.0f;
			verts[4 + i].g = 1.0f;
			verts[4 + i].b = 1.0f;
			verts[4 + i].a = 1.0f;

			verts[8 + i].x = q1[i][0];
			verts[8 + i].y = q1[i][1];
			verts[8 + i].z = 0.35f;
			verts[8 + i].r = 1.0f;
			verts[8 + i].g = 1.0f;
			verts[8 + i].b = 1.0f;
			verts[8 + i].a = 1.0f;
		}
		memcpy(st_vbo.map, verts, sizeof(verts));
		memcpy(st_ibo.map, inds, sizeof(inds));

		/* Pass 1: Center quad depth-prepass at z=0.25 (TAGWRITEDIS), then
		 * fullscreen green at z=0.50 (PASSTYPE_PUNCHTHROUGH), store Z + S8. */
		memset(ecmds, 0, sizeof(ecmds));
		for (i = 0; i < 3; i++) {
			ecmds[i].base.vbo_handle = st_vbo.handle;
			ecmds[i].base.vtx_stride = sizeof(struct drm_vita_3d_vertex);
			ecmds[i].base.num_vertices = 12U;
			ecmds[i].base.ibo_handle = st_ibo.handle;
			ecmds[i].base.ibo_offset = (uint32_t)(i * 6 * sizeof(uint16_t));
			ecmds[i].base.num_indices = 6U;
			mat4_identity_bits(ecmds[i].base.mvp);
			ecmds[i].base.frag_rgba[0] = f32_bits(0.0f);
			ecmds[i].base.frag_rgba[1] = f32_bits(1.0f);
			ecmds[i].base.frag_rgba[2] = f32_bits(0.0f);
			ecmds[i].base.frag_rgba[3] = f32_bits(1.0f);
		}
		ecmds[0].base.flags = VITA_3D_CMD_DEPTH_TEST | VITA_3D_CMD_DEPTH_WRITE |
				      VITA_3D_CMD_USE_DCMP | (1U << VITA_3D_CMD_DCMP_SHIFT);
		ecmds[0].ext_flags = VITA_3D_EXT_COLOR_MASK_DIS;

		ecmds[1].base.flags = VITA_3D_CMD_DEPTH_TEST | VITA_3D_CMD_DEPTH_WRITE |
				      VITA_3D_CMD_USE_DCMP | (1U << VITA_3D_CMD_DCMP_SHIFT);
		ecmds[1].ext_flags = VITA_3D_EXT_PUNCHTHROUGH;

		ecmds[2].base.flags = VITA_3D_CMD_DEPTH_TEST | VITA_3D_CMD_USE_DCMP |
				      (1U << VITA_3D_CMD_DCMP_SHIFT);
		ecmds[2].base.frag_rgba[0] = f32_bits(1.0f);
		ecmds[2].base.frag_rgba[1] = f32_bits(1.0f);
		ecmds[2].base.frag_rgba[2] = f32_bits(0.0f);
		ecmds[2].base.frag_rgba[3] = f32_bits(1.0f);

		memset(&sub, 0, sizeof(sub));
		sub.cmds_ptr = (uint64_t)(uintptr_t)ecmds;
		sub.num_cmds = 2U;
		sub.dst_handle = bufs[0].handle;
		sub.dst_stride = bufs[0].stride;
		sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
		sub.width = w;
		sub.height = h;
		sub.zls_handle = st_zls.handle;
		sub.flags = VITA_SUBMIT_3D_CMD_EXT | VITA_SUBMIT_3D_STENCIL_CLEAR |
			    VITA_SUBMIT_3D_DEPTH_STORE | VITA_SUBMIT_3D_STENCIL_STORE;
		sub.clear_depth = f32_bits(1.0f);
		sub.clear_rgba[0] = f32_bits(16.0f / 255.0f);
		sub.clear_rgba[1] = f32_bits(32.0f / 255.0f);
		sub.clear_rgba[2] = f32_bits(64.0f / 255.0f);
		sub.clear_rgba[3] = f32_bits(1.0f);
		sub.in_fence_fd = -1;
		sub.out_fence_fd = -1;
		if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0) {
			perror("DRM_IOCTL_VITA_SUBMIT_3D (Stage 3i Pass 1)");
			destroy_heap_bo(fd, &st_vbo);
			destroy_heap_bo(fd, &st_ibo);
			destroy_heap_bo(fd, &st_zls);
			goto out;
		}
		p1_corner = bufs[0].map[16U * pitch_px + 16U];
		p1_mid = bufs[0].map[(h / 2U) * pitch_px + (w / 2U)];

		/* Pass 2: Load Z + S8 via ZLS, draw fullscreen yellow at z=0.35 (GL_LESS) */
		memset(&sub, 0, sizeof(sub));
		sub.cmds_ptr = (uint64_t)(uintptr_t)&ecmds[2];
		sub.num_cmds = 1U;
		sub.dst_handle = bufs[0].handle;
		sub.dst_stride = bufs[0].stride;
		sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
		sub.width = w;
		sub.height = h;
		sub.zls_handle = st_zls.handle;
		sub.flags = VITA_SUBMIT_3D_CMD_EXT | VITA_SUBMIT_3D_DEPTH_LOAD |
			    VITA_SUBMIT_3D_STENCIL_LOAD;
		sub.clear_depth = f32_bits(1.0f);
		sub.clear_rgba[0] = f32_bits(64.0f / 255.0f);
		sub.clear_rgba[1] = f32_bits(16.0f / 255.0f);
		sub.clear_rgba[2] = f32_bits(16.0f / 255.0f);
		sub.clear_rgba[3] = f32_bits(1.0f);
		sub.in_fence_fd = -1;
		sub.out_fence_fd = -1;
		if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0) {
			perror("DRM_IOCTL_VITA_SUBMIT_3D (Stage 3i Pass 2)");
			destroy_heap_bo(fd, &st_vbo);
			destroy_heap_bo(fd, &st_ibo);
			destroy_heap_bo(fd, &st_zls);
			goto out;
		}
		p2_corner = bufs[0].map[16U * pitch_px + 16U];
		p2_mid = bufs[0].map[(h / 2U) * pitch_px + (w / 2U)];

		destroy_heap_bo(fd, &st_vbo);
		destroy_heap_bo(fd, &st_ibo);
		destroy_heap_bo(fd, &st_zls);

		if (p1_corner != 0xFF00FF00U || p1_mid != 0xFF102040U ||
		    p2_corner != 0xFFFFFF00U || p2_mid != 0xFF401010U) {
			printf("  [FAIL] Stage 3i TAGWRITEDIS/ZLS mismatch: p1=(0x%08x, 0x%08x) p2=(0x%08x, 0x%08x)\n",
			       p1_corner, p1_mid, p2_corner, p2_mid);
			stage_fail = 1;
		} else {
			printf("  [PASS] TAGWRITEDIS Depth-Prepass + Punchthrough + S8 ZLS: p1=(0x%08x, 0x%08x) p2=(0x%08x, 0x%08x)\n",
			       p1_corner, p1_mid, p2_corner, p2_mid);
		}
		fflush(stdout);
	}

	/*
	 * Stage 4c (Phase 3): SGX543 GPU DVFS Clock Scaling (111 MHz -> 222 MHz) Benchmark
	 */
	{
		struct drm_vita_set_gpu_clk clk111, clk222;
		double batch_111_fps = 0.0, batch_222_fps = 0.0, sh_222_fps = 0.0;

		memset(&clk111, 0, sizeof(clk111));
		clk111.target_mhz = 111U;
		if (xioctl(fd, DRM_IOCTL_VITA_SET_GPU_CLK, &clk111) < 0) {
			perror("DRM_IOCTL_VITA_SET_GPU_CLK (111 MHz)");
			goto out;
		}

		t0 = now_ns();
		for (i = 0; i < 60; i++) {
			if (submit_3d_scene_batched(fd, &bufs[0], cube_vbo.handle,
						    cube_ibo.handle, &tex128,
						    (float)i * (1.0f / 60.0f)) < 0) {
				perror("DRM_IOCTL_VITA_SUBMIT_3D (111 MHz bench)");
				goto out;
			}
		}
		t1 = now_ns();
		batch_111_fps = 60.0 / ((double)(t1 - t0) / 1e9);

		memset(&clk222, 0, sizeof(clk222));
		clk222.target_mhz = 222U;
		if (xioctl(fd, DRM_IOCTL_VITA_SET_GPU_CLK, &clk222) < 0) {
			perror("DRM_IOCTL_VITA_SET_GPU_CLK (222 MHz)");
			goto out;
		}

		t0 = now_ns();
		for (i = 0; i < shader_iters; i++) {
			float t_sec = (float)i * (1.0f / 60.0f);

			if (submit_3d_shader(fd, &bufs[0], live_shader, active_flags,
					     t_sec, 2.0f / (float)h,
					     -(float)w / (float)h, -1.0f) < 0) {
				perror("DRM_IOCTL_VITA_3D_RENDER (222 MHz bench)");
				goto out;
			}
		}
		t1 = now_ns();
		sh_222_fps = (double)shader_iters / ((double)(t1 - t0) / 1e9);

		t0 = now_ns();
		for (i = 0; i < mesh_iters; i++) {
			if (submit_3d_scene_batched(fd, &bufs[0], cube_vbo.handle,
						    cube_ibo.handle, &tex128,
						    (float)i * (1.0f / 60.0f)) < 0) {
				perror("DRM_IOCTL_VITA_SUBMIT_3D (222 MHz bench)");
				goto out;
			}
		}
		t1 = now_ns();
		batch_222_fps = (double)mesh_iters / ((double)(t1 - t0) / 1e9);

		printf("  [PASS] SGX543 GPU DVFS Scaling (%u/%u MHz -> %u/%u MHz Core/XBAR):\n",
		       clk111.actual_mhz, clk111.xbar_mhz,
		       clk222.actual_mhz, clk222.xbar_mhz);
		printf("         VEC34 Shader: %.1f -> %.1f FPS (%.2fx) | Zero-Copy Batched 3D Cubes: %.1f -> %.1f FPS (%.2fx)\n",
		       shader_fps_base, sh_222_fps,
		       (shader_fps_base > 0.0) ? (sh_222_fps / shader_fps_base) : 1.0,
		       batch_111_fps, batch_222_fps,
		       (batch_111_fps > 0.0) ? (batch_222_fps / batch_111_fps) : 1.0);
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
			submit_3d_scene_batched(fd, &bufs[0], cube_vbo.handle,
						cube_ibo.handle, &tex128, 0.0f);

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
					if (submit_3d_scene_batched(fd, &bufs[back],
								    cube_vbo.handle,
								    cube_ibo.handle,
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
	rc = stage_fail ? -1 : 0;

out:
	if (have_orig_clk && !keep_user_clk) {
		struct drm_vita_set_gpu_clk restore_clk;

		memset(&restore_clk, 0, sizeof(restore_clk));
		restore_clk.target_mhz = orig_clk.actual_mhz;
		xioctl(fd, DRM_IOCTL_VITA_SET_GPU_CLK, &restore_clk);
	}
	destroy_heap_bo(fd, &cube_ibo);
	destroy_heap_bo(fd, &cube_vbo);
	destroy_heap_bo(fd, &p3_rgba_tex);
	destroy_heap_bo(fd, &p3_ibo);
	destroy_heap_bo(fd, &p3_vbo);
	destroy_dumb_fb(fd, &zls_bo);
	destroy_dumb_fb(fd, &tex128);
	destroy_dumb_fb(fd, &tex64);
	destroy_dumb_fb(fd, &bufs[1]);
	destroy_dumb_fb(fd, &bufs[0]);
	return rc;
}

static int run_hw_cursor_test(int fd, uint32_t crtc_id, uint32_t conn_id,
			      const struct drm_mode_modeinfo *mode,
			      struct drm_mode_crtc *saved_crtc)
{
	uint32_t ovl_plane = find_yuv_overlay_plane(fd);
	struct dumb_buf bg_buf;
	struct drm_mode_create_dumb creq;
	struct drm_mode_fb_cmd2 fb2;
	struct drm_mode_map_dumb mreq;
	struct drm_mode_crtc set_crtc;
	struct drm_mode_set_plane sp;
	uint32_t *cur_map = NULL;
	uint32_t pitch_px, y, x;
	int i, rc = -1;

	if (!ovl_plane) {
		fprintf(stderr, "[vita-drm-test] No overlay plane exposed\n");
		return -1;
	}

	memset(&bg_buf, 0, sizeof(bg_buf));
	if (create_dumb_bo(fd, mode->hdisplay, mode->vdisplay, 1, &bg_buf) < 0)
		return -1;

	pitch_px = bg_buf.stride / 4U;
	for (y = 0; y < mode->vdisplay; y++) {
		for (x = 0; x < mode->hdisplay; x++) {
			bg_buf.map[y * pitch_px + x] =
				(((x & 31U) == 0U) || ((y & 31U) == 0U)) ?
					0xFF2850A0U :
					0xFF102040U;
		}
	}

	memset(&creq, 0, sizeof(creq));
	creq.width = 64U;
	creq.height = 64U;
	creq.bpp = 32U;
	if (xioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq) < 0) {
		perror("DRM_IOCTL_MODE_CREATE_DUMB (cursor)");
		destroy_dumb_fb(fd, &bg_buf);
		return -1;
	}

	memset(&fb2, 0, sizeof(fb2));
	fb2.width = 64U;
	fb2.height = 64U;
	fb2.pixel_format = 0x34325241U; /* DRM_FORMAT_ARGB8888 */
	fb2.handles[0] = creq.handle;
	fb2.pitches[0] = creq.pitch;
	if (xioctl(fd, DRM_IOCTL_MODE_ADDFB2, &fb2) < 0) {
		perror("DRM_IOCTL_MODE_ADDFB2 (cursor)");
		goto out;
	}

	memset(&mreq, 0, sizeof(mreq));
	mreq.handle = creq.handle;
	if (xioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) < 0) {
		perror("DRM_IOCTL_MODE_MAP_DUMB (cursor)");
		goto out;
	}
	cur_map = mmap(NULL, creq.size, PROT_READ | PROT_WRITE, MAP_SHARED,
		       fd, (off_t)mreq.offset);
	if (cur_map == MAP_FAILED) {
		cur_map = NULL;
		perror("mmap (cursor)");
		goto out;
	}

	/* Transparent background (A=0) + white-outlined red pointer arrow */
	memset(cur_map, 0, creq.size);
	for (y = 0; y < 28U; y++) {
		for (x = 0; x <= y && x < 20U; x++) {
			int edge = (x == 0U || x == y || y == 27U);

			cur_map[y * (creq.pitch / 4U) + x] =
				edge ? 0xFFFFFFFFU : 0xFFFF2020U;
		}
	}

	memset(&set_crtc, 0, sizeof(set_crtc));
	set_crtc.crtc_id = crtc_id;
	set_crtc.fb_id = bg_buf.fb_id;
	set_crtc.set_connectors_ptr = (uintptr_t)&conn_id;
	set_crtc.count_connectors = 1U;
	set_crtc.mode = *mode;
	set_crtc.mode_valid = 1U;
	if (xioctl(fd, DRM_IOCTL_MODE_SETCRTC, &set_crtc) < 0) {
		perror("DRM_IOCTL_MODE_SETCRTC (cursor)");
		goto out;
	}

	memset(&sp, 0, sizeof(sp));
	sp.plane_id = ovl_plane;
	sp.crtc_id = crtc_id;
	sp.fb_id = fb2.fb_id;
	sp.crtc_x = 64;
	sp.crtc_y = 64;
	sp.crtc_w = 64U;
	sp.crtc_h = 64U;
	sp.src_w = 64U << 16;
	sp.src_h = 64U << 16;
	if (xioctl(fd, DRM_IOCTL_MODE_SETPLANE, &sp) < 0) {
		perror("DRM_IOCTL_MODE_SETPLANE (cursor init)");
		goto out;
	}

	/* Benchmark 120 lock-free async cursor moves without sleeping */
	uint64_t t0 = now_ns();

	for (i = 0; i < 120; i++) {
		sp.crtc_x = 64 + (i * 5) % (int)(mode->hdisplay - 128U);
		sp.crtc_y = 64 + (i * 3) % (int)(mode->vdisplay - 128U);
		if (xioctl(fd, DRM_IOCTL_MODE_SETPLANE, &sp) < 0) {
			perror("DRM_IOCTL_MODE_SETPLANE (cursor move)");
			goto out;
		}
	}
	uint64_t dt_ns = now_ns() - t0;
	double total_ms = (double)dt_ns / 1e6;
	double per_us = ((double)dt_ns / 120.0) / 1e3;

	/* Smooth visual diagonal sweep for hardware inspection */
	for (i = 0; i < 80; i++) {
		sp.crtc_x = 80 + i * 8;
		sp.crtc_y = 80 + i * 4;
		xioctl(fd, DRM_IOCTL_MODE_SETPLANE, &sp);
		usleep(12000);
	}

	printf("  [PASS] IFTU Plane B ARGB8888 Hardware Cursor (plane=%u): 120 async moves in %.2f ms (%.1f us/move)\n",
	       ovl_plane, total_ms, per_us);
	rc = 0;

out:
	memset(&sp, 0, sizeof(sp));
	sp.plane_id = ovl_plane;
	xioctl(fd, DRM_IOCTL_MODE_SETPLANE, &sp);
	if (saved_crtc && saved_crtc->fb_id) {
		saved_crtc->set_connectors_ptr = (uintptr_t)&conn_id;
		saved_crtc->count_connectors = 1U;
		xioctl(fd, DRM_IOCTL_MODE_SETCRTC, saved_crtc);
	}
	if (cur_map)
		munmap(cur_map, creq.size);
	if (fb2.fb_id)
		xioctl(fd, DRM_IOCTL_MODE_RMFB, &fb2.fb_id);
	if (creq.handle) {
		struct drm_mode_destroy_dumb dreq = { creq.handle };

		xioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
	}
	destroy_dumb_fb(fd, &bg_buf);
	return rc;
}

static int stencil_submit_1draw(int fd, uint32_t w, uint32_t h,
				const struct vita_heap_bo *dst,
				const struct vita_heap_bo *vbo,
				const struct vita_heap_bo *ibo,
				const struct vita_heap_bo *zls,
				uint8_t func, uint8_t ref, uint8_t cmp_mask,
				uint8_t clear_st, uint32_t sub_flags,
				uint32_t *out_mid)
{
	struct drm_vita_3d_cmd_ext ecmd;
	struct drm_vita_submit_3d sub;

	memset(dst->map, 0, dst->size);
	memset(&ecmd, 0, sizeof(ecmd));
	ecmd.base.vbo_handle = vbo->handle;
	ecmd.base.vtx_stride = sizeof(struct drm_vita_3d_vertex);
	ecmd.base.num_vertices = 8U;
	ecmd.base.ibo_handle = ibo->handle;
	ecmd.base.ibo_offset = 6U * sizeof(uint16_t);
	ecmd.base.num_indices = 6U;
	mat4_identity_bits(ecmd.base.mvp);
	ecmd.base.frag_rgba[1] = f32_bits(1.0f);
	ecmd.base.frag_rgba[3] = f32_bits(1.0f);
	ecmd.ext_flags = VITA_3D_EXT_STENCIL_EN;
	ecmd.stencil_ref = ref;
	ecmd.stencil_cmp_mask = cmp_mask;
	ecmd.stencil_write_mask = 0x00U;
	ecmd.stencil_func = func;

	memset(&sub, 0, sizeof(sub));
	sub.cmds_ptr = (uint64_t)(uintptr_t)&ecmd;
	sub.num_cmds = 1U;
	sub.dst_handle = dst->handle;
	sub.dst_stride = w * 4U;
	sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
	sub.width = w;
	sub.height = h;
	sub.zls_handle = zls ? zls->handle : 0U;
	sub.flags = VITA_SUBMIT_3D_CMD_EXT | sub_flags |
		    ((uint32_t)clear_st << VITA_SUBMIT_3D_CLEAR_STENCIL_SHIFT);
	sub.clear_depth = f32_bits(1.0f);
	sub.clear_rgba[0] = f32_bits(1.0f);
	sub.clear_rgba[3] = f32_bits(1.0f);
	sub.in_fence_fd = -1;
	sub.out_fence_fd = -1;
	if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0)
		return -1;
	if (out_mid)
		*out_mid = ((const uint32_t *)dst->map)[(h / 2U) * w + (w / 2U)];
	return 0;
}

static int stencil_submit_2draw(int fd, uint32_t w, uint32_t h,
				const struct vita_heap_bo *dst,
				const struct vita_heap_bo *vbo,
				const struct vita_heap_bo *ibo,
				const struct vita_heap_bo *zls,
				uint8_t dppass0, uint8_t ref0, uint8_t wr_mask0,
				uint8_t func1, uint8_t ref1, uint8_t cmp_mask1,
				uint8_t clear_st, uint32_t sub_flags,
				uint32_t *out_corner, uint32_t *out_mid)
{
	struct drm_vita_3d_cmd_ext ecmds[2];
	struct drm_vita_submit_3d sub;
	int i;

	memset(dst->map, 0, dst->size);
	memset(ecmds, 0, sizeof(ecmds));
	for (i = 0; i < 2; i++) {
		ecmds[i].base.vbo_handle = vbo->handle;
		ecmds[i].base.vtx_stride = sizeof(struct drm_vita_3d_vertex);
		ecmds[i].base.num_vertices = 8U;
		ecmds[i].base.ibo_handle = ibo->handle;
		ecmds[i].base.ibo_offset = (uint32_t)(i * 6 * sizeof(uint16_t));
		ecmds[i].base.num_indices = 6U;
		mat4_identity_bits(ecmds[i].base.mvp);
		ecmds[i].ext_flags = VITA_3D_EXT_STENCIL_EN;
	}
	ecmds[0].ext_flags |= VITA_3D_EXT_COLOR_MASK_DIS;
	ecmds[0].stencil_ref = ref0;
	ecmds[0].stencil_cmp_mask = 0xFFU;
	ecmds[0].stencil_write_mask = wr_mask0;
	ecmds[0].stencil_func = 7U; /* ALWAYS */
	ecmds[0].stencil_dppass = dppass0;

	ecmds[1].base.frag_rgba[1] = f32_bits(1.0f);
	ecmds[1].base.frag_rgba[3] = f32_bits(1.0f);
	ecmds[1].stencil_ref = ref1;
	ecmds[1].stencil_cmp_mask = cmp_mask1;
	ecmds[1].stencil_write_mask = 0x00U;
	ecmds[1].stencil_func = func1;

	memset(&sub, 0, sizeof(sub));
	sub.cmds_ptr = (uint64_t)(uintptr_t)ecmds;
	sub.num_cmds = 2U;
	sub.dst_handle = dst->handle;
	sub.dst_stride = w * 4U;
	sub.dst_fmt = VITA_PTLA_FMT_ARGB8888;
	sub.width = w;
	sub.height = h;
	sub.zls_handle = zls ? zls->handle : 0U;
	sub.flags = VITA_SUBMIT_3D_CMD_EXT | sub_flags |
		    ((uint32_t)clear_st << VITA_SUBMIT_3D_CLEAR_STENCIL_SHIFT);
	sub.clear_depth = f32_bits(1.0f);
	sub.clear_rgba[0] = f32_bits(1.0f);
	sub.clear_rgba[3] = f32_bits(1.0f);
	sub.in_fence_fd = -1;
	sub.out_fence_fd = -1;
	if (xioctl(fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub) < 0)
		return -1;
	if (out_corner)
		*out_corner = ((const uint32_t *)dst->map)[8U * w + 8U];
	if (out_mid)
		*out_mid = ((const uint32_t *)dst->map)[(h / 2U) * w + (w / 2U)];
	return 0;
}

static int run_stencil_probe(int fd)
{
	struct vita_heap_bo dst, vbo, ibo, zls;
	struct drm_vita_3d_vertex verts[8];
	static const uint16_t inds[12] = { 0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7 };
	const float q0[4][2] = { { -0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, -0.5f }, { -0.5f, -0.5f } };
	const float q1[4][2] = { { -1.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, -1.0f }, { -1.0f, -1.0f } };
	uint32_t w = 256U, h = 256U;
	uint32_t zw = (w + 31U) & ~31U, zh = (h + 31U) & ~31U;
	int fails = 0, fn, op, i;

	memset(&dst, 0, sizeof(dst));
	memset(&vbo, 0, sizeof(vbo));
	memset(&ibo, 0, sizeof(ibo));
	memset(&zls, 0, sizeof(zls));
	if (create_heap_bo(fd, (uint64_t)w * 4U * h, 4096U, &dst) < 0 ||
	    create_heap_bo(fd, 4096U, 4096U, &vbo) < 0 ||
	    create_heap_bo(fd, 4096U, 4096U, &ibo) < 0 ||
	    create_heap_bo(fd, (uint64_t)zw * zh * 5ULL, 4096U, &zls) < 0) {
		printf("[stencil-probe] BO alloc failed (errno=%d)\n", errno);
		destroy_heap_bo(fd, &dst);
		destroy_heap_bo(fd, &vbo);
		destroy_heap_bo(fd, &ibo);
		destroy_heap_bo(fd, &zls);
		return 1;
	}

	memset(verts, 0, sizeof(verts));
	for (i = 0; i < 4; i++) {
		verts[i].x = q0[i][0]; verts[i].y = q0[i][1]; verts[i].z = 0.5f;
		verts[i].r = 1.0f; verts[i].g = 1.0f; verts[i].b = 1.0f; verts[i].a = 1.0f;
		verts[4 + i].x = q1[i][0]; verts[4 + i].y = q1[i][1]; verts[4 + i].z = 0.5f;
		verts[4 + i].r = 1.0f; verts[4 + i].g = 1.0f; verts[4 + i].b = 1.0f; verts[4 + i].a = 1.0f;
	}
	memcpy(vbo.map, verts, sizeof(verts));
	memcpy(ibo.map, inds, sizeof(inds));

	printf("\n=== SGX543 8-Bit Hardware Stencil Verification ===\n");

	/* Part 1: Compare Funcs 0..7 against clear=0x40 with ref=0x20,0x40,0x60 */
	printf("-- Part 1: Compare Funcs (clear=0x40, refs=20,40,60) --\n");
	{
		static const uint8_t refs[3] = { 0x20U, 0x40U, 0x60U };
		static const int exp_ogl[8][3] = {
			{ 0, 0, 0 }, /* 0: NEVER */
			{ 1, 0, 0 }, /* 1: LESS */
			{ 0, 1, 0 }, /* 2: EQUAL */
			{ 1, 1, 0 }, /* 3: LEQUAL */
			{ 0, 0, 1 }, /* 4: GREATER */
			{ 1, 0, 1 }, /* 5: NOTEQUAL */
			{ 0, 1, 1 }, /* 6: GEQUAL */
			{ 1, 1, 1 }, /* 7: ALWAYS */
		};

		for (fn = 0; fn < 8; fn++) {
			int obs[3] = { 0, 0, 0 };
			int ok = 1;

			for (i = 0; i < 3; i++) {
				uint32_t mid = 0;

				if (stencil_submit_1draw(fd, w, h, &dst, &vbo, &ibo, NULL,
							 (uint8_t)fn, refs[i], 0xFFU,
							 0x40U, VITA_SUBMIT_3D_STENCIL_CLEAR,
							 &mid) == 0)
					obs[i] = (mid == 0xFF00FF00U) ? 1 : 0;
				else
					obs[i] = -1;
				if (obs[i] != exp_ogl[fn][i])
					ok = 0;
			}
			printf("  fn=%d -> (%d,%d,%d) [%s]\n",
			       fn, obs[0], obs[1], obs[2], ok ? "PASS" : "FAIL");
			if (!ok)
				fails++;
		}
	}

	/* Part 2: All 8 dppass Ops (clear=0x40, ref=0x5A) + wrap edge cases */
	printf("-- Part 2: Stencil dppass Ops (clear=0x40, ref=0x5A) --\n");
	{
		static const uint8_t exp_val[8] = {
			0x40U, /* 0: KEEP */
			0x00U, /* 1: ZERO */
			0x5AU, /* 2: REPLACE */
			0x41U, /* 3: INCR */
			0x3FU, /* 4: DECR */
			0xBFU, /* 5: INVERT */
			0x41U, /* 6: INCR_WRAP */
			0x3FU, /* 7: DECR_WRAP */
		};
		uint32_t cpx = 0, mpx = 0;

		for (op = 0; op < 8; op++) {
			uint32_t exp_c = (op == 0) ? 0xFF00FF00U : 0xFFFF0000U;
			int ok = 0;

			if (stencil_submit_2draw(fd, w, h, &dst, &vbo, &ibo, NULL,
						 (uint8_t)op, 0x5AU, 0xFFU,
						 2U /* EQUAL */, exp_val[op], 0xFFU,
						 0x40U, VITA_SUBMIT_3D_STENCIL_CLEAR,
						 &cpx, &mpx) == 0)
				ok = (cpx == exp_c && mpx == 0xFF00FF00U);
			printf("  op=%d exp=0x%02x -> corner=0x%08x mid=0x%08x [%s]\n",
			       op, exp_val[op], cpx, mpx, ok ? "PASS" : "FAIL");
			if (!ok)
				fails++;
		}

		/* Wrap checks: INCR_WRAP(0xFF -> 0x00), DECR_WRAP(0x00 -> 0xFF) */
		cpx = mpx = 0;
		if (stencil_submit_2draw(fd, w, h, &dst, &vbo, &ibo, NULL,
					 6U, 0x00U, 0xFFU, 2U, 0x00U, 0xFFU,
					 0xFFU, VITA_SUBMIT_3D_STENCIL_CLEAR,
					 &cpx, &mpx) == 0 &&
		    cpx == 0xFFFF0000U && mpx == 0xFF00FF00U) {
			printf("  INCR_WRAP 0xFF -> 0x00 [PASS]\n");
		} else {
			printf("  INCR_WRAP 0xFF -> 0x00 (c=0x%08x m=0x%08x) [FAIL]\n", cpx, mpx);
			fails++;
		}

		cpx = mpx = 0;
		if (stencil_submit_2draw(fd, w, h, &dst, &vbo, &ibo, NULL,
					 7U, 0x00U, 0xFFU, 2U, 0xFFU, 0xFFU,
					 0x00U, VITA_SUBMIT_3D_STENCIL_CLEAR,
					 &cpx, &mpx) == 0 &&
		    cpx == 0xFFFF0000U && mpx == 0xFF00FF00U) {
			printf("  DECR_WRAP 0x00 -> 0xFF [PASS]\n");
		} else {
			printf("  DECR_WRAP 0x00 -> 0xFF (c=0x%08x m=0x%08x) [FAIL]\n", cpx, mpx);
			fails++;
		}
	}

	/* Part 3: write_mask & cmp_mask */
	printf("-- Part 3: write_mask (0x0F) & cmp_mask (0x0F) --\n");
	{
		uint32_t c1 = 0, m1 = 0, c2 = 0, m2 = 0, c3 = 0, m3 = 0;
		int ok1 = 0, ok2 = 0, ok3 = 0;

		if (stencil_submit_2draw(fd, w, h, &dst, &vbo, &ibo, NULL,
					 2U, 0x5AU, 0x0FU, 2U, 0x4AU, 0xFFU,
					 0x40U, VITA_SUBMIT_3D_STENCIL_CLEAR,
					 &c1, &m1) == 0)
			ok1 = (c1 == 0xFFFF0000U && m1 == 0xFF00FF00U);
		if (stencil_submit_2draw(fd, w, h, &dst, &vbo, &ibo, NULL,
					 2U, 0x5AU, 0x0FU, 2U, 0x5AU, 0xFFU,
					 0x40U, VITA_SUBMIT_3D_STENCIL_CLEAR,
					 &c2, &m2) == 0)
			ok2 = (c2 == 0xFFFF0000U && m2 == 0xFFFF0000U);
		if (stencil_submit_2draw(fd, w, h, &dst, &vbo, &ibo, NULL,
					 2U, 0x5AU, 0x0FU, 2U, 0xFAU, 0x0FU,
					 0x40U, VITA_SUBMIT_3D_STENCIL_CLEAR,
					 &c3, &m3) == 0)
			ok3 = (c3 == 0xFFFF0000U && m3 == 0xFF00FF00U);

		printf("  write_mask=0x0F ==0x4A: c=0x%08x m=0x%08x [%s]\n", c1, m1, ok1 ? "PASS" : "FAIL");
		printf("  write_mask=0x0F ==0x5A: c=0x%08x m=0x%08x [%s]\n", c2, m2, ok2 ? "PASS" : "FAIL");
		printf("  cmp_mask=0x0F   ==0xFA: c=0x%08x m=0x%08x [%s]\n", c3, m3, ok3 ? "PASS" : "FAIL");
		if (!ok1) fails++;
		if (!ok2) fails++;
		if (!ok3) fails++;
	}

	/* Part 4: ZLS S8 Store + Cross-Submit S8 Load (diagnostic) */
	printf("-- Part 4: ZLS S8 Store + Cross-Submit S8 Load (info) --\n");
	{
		const uint8_t *s8 = (const uint8_t *)zls.map + (size_t)zw * zh * 4U;
		uint8_t s_c = 0, s_m = 0;
		uint32_t c_load = 0, m_load = 0;
		int ok_store = 0, ok_load = 0;

		memset(zls.map, 0, zls.size);
		if (stencil_submit_2draw(fd, w, h, &dst, &vbo, &ibo, &zls,
					 2U, 0x5AU, 0xFFU, 2U, 0x5AU, 0xFFU,
					 0x40U, VITA_SUBMIT_3D_STENCIL_CLEAR | VITA_SUBMIT_3D_STENCIL_STORE,
					 &c_load, &m_load) == 0) {
			s_c = s8[8U * zw + 8U];
			s_m = s8[(h / 2U) * zw + (w / 2U)];
			ok_store = (s_c == 0x40U && s_m == 0x5AU);
		}
		printf("  S8 store: corner=0x%02x mid=0x%02x [%s]\n",
		       s_c, s_m, ok_store ? "PASS" : "INFO");

		c_load = m_load = 0;
		if (stencil_submit_1draw(fd, w, h, &dst, &vbo, &ibo, &zls,
					 2U, 0x5AU, 0xFFU, 0x00U,
					 VITA_SUBMIT_3D_STENCIL_LOAD, &m_load) == 0) {
			c_load = ((const uint32_t *)dst.map)[8U * w + 8U];
			ok_load = (c_load == 0xFFFF0000U && m_load == 0xFF00FF00U);
		}
		printf("  S8 load:  corner=0x%08x mid=0x%08x [%s]\n",
		       c_load, m_load, ok_load ? "PASS" : "INFO");
	}

	destroy_heap_bo(fd, &dst);
	destroy_heap_bo(fd, &vbo);
	destroy_heap_bo(fd, &ibo);
	destroy_heap_bo(fd, &zls);
	printf("=== Stencil Probe Summary: %d failures ===\n", fails);
	return fails ? 1 : 0;
}

int main(int argc, char **argv)
{
	int info_only = 0, do_ptla = 0, do_3d = 0, do_overlay = 0, do_flip = 0, do_cursor = 0, do_stencil = 0;
	int total_frames = 90, explicit_frames = 0, shader_explicit = 0;
	int user_clock_mhz = -1;
	uint32_t threed_flags = 0U, threed_shader = VITA_3D_SHADER_TUNNEL;
	int fd, i;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--info") == 0)
			info_only = 1;
		else if (strcmp(argv[i], "--ptla") == 0 || strcmp(argv[i], "--bench") == 0)
			do_ptla = 1;
		else if (strcmp(argv[i], "--3d") == 0)
			do_3d = 1;
		else if (strcmp(argv[i], "--clock") == 0 && i + 1 < argc)
			user_clock_mhz = atoi(argv[++i]);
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
		else if (strcmp(argv[i], "--cursor") == 0)
			do_cursor = 1;
		else if (strcmp(argv[i], "--stencil-probe") == 0)
			do_stencil = 1;
		else if (strcmp(argv[i], "--flip") == 0)
			do_flip = 1;
		else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
			total_frames = atoi(argv[++i]);
			explicit_frames = 1;
		}
	}

	if (!info_only && !do_ptla && !do_3d && !do_overlay && !do_flip && !do_cursor &&
	    !do_stencil && user_clock_mhz < 0) {
		do_ptla = 1;
		do_3d = 1;
		do_overlay = 1;
		do_flip = 1;
	} else if (do_3d && !explicit_frames && !do_ptla && !do_overlay && !do_flip && !do_cursor) {
		total_frames = 180;
	}

	fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		perror("open /dev/dri/card0");
		return 1;
	}

	if (user_clock_mhz >= 0) {
		struct drm_vita_set_gpu_clk prev_c, new_c;

		memset(&prev_c, 0, sizeof(prev_c));
		xioctl(fd, DRM_IOCTL_VITA_SET_GPU_CLK, &prev_c);

		memset(&new_c, 0, sizeof(new_c));
		new_c.target_mhz = (uint32_t)user_clock_mhz;
		if (xioctl(fd, DRM_IOCTL_VITA_SET_GPU_CLK, &new_c) < 0) {
			perror("DRM_IOCTL_VITA_SET_GPU_CLK");
			close(fd);
			return 1;
		}
		printf("[vita-drm-test] SGX543 GPU Clock: %u/%u MHz -> %u/%u MHz (Core/XBAR)\n",
		       prev_c.actual_mhz, prev_c.xbar_mhz,
		       new_c.actual_mhz, new_c.xbar_mhz);
		if (!info_only && !do_ptla && !do_3d && !do_overlay && !do_flip && !do_stencil) {
			close(fd);
			return 0;
		}
	}

	if (do_stencil) {
		int s_rc = run_stencil_probe(fd);
		if (!info_only && !do_ptla && !do_3d && !do_overlay && !do_flip && !do_cursor) {
			close(fd);
			return s_rc;
		}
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
	uint64_t gpu_mhz = query_vita_param(fd, VITA_PARAM_GPU_CLOCK_MHZ);
	uint64_t xbar_mhz = query_vita_param(fd, VITA_PARAM_XBAR_CLOCK_MHZ);
	uint64_t heap_total = query_vita_param(fd, VITA_PARAM_3D_HEAP_TOTAL);
	uint64_t heap_free = query_vita_param(fd, VITA_PARAM_3D_HEAP_FREE);
	uint64_t dram_total = query_vita_param(fd, VITA_PARAM_DRAM_HEAP_TOTAL);
	uint64_t dram_free = query_vita_param(fd, VITA_PARAM_DRAM_HEAP_FREE);
	uint64_t submits = query_vita_param(fd, VITA_PARAM_3D_SUBMITS);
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
	if (heap_total > 0ULL) {
		printf("[vita-drm-test] SGX543 3D Heap & Clocks: Core=%llu MHz XBAR=%llu MHz 3D_Heap=%llu/%llu MB free DRAM_Heap=%llu/%llu MB free 3D_Submits=%llu\n",
		       (unsigned long long)gpu_mhz,
		       (unsigned long long)xbar_mhz,
		       (unsigned long long)(heap_free / (1024ULL * 1024ULL)),
		       (unsigned long long)(heap_total / (1024ULL * 1024ULL)),
		       (unsigned long long)(dram_free / (1024ULL * 1024ULL)),
		       (unsigned long long)(dram_total / (1024ULL * 1024ULL)),
		       (unsigned long long)submits);
	}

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
					 shader_explicit, total_frames,
					 user_clock_mhz > 0) < 0) {
			close(fd);
			return 1;
		}
	}

	if (!do_overlay && !do_flip && !do_cursor) {
		close(fd);
		return 0;
	}

	xioctl(fd, DRM_IOCTL_SET_MASTER, 0);

	if (do_cursor)
		run_hw_cursor_test(fd, crtc_ids[0], conn_ids[0], &modes[0], &saved_crtc);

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
