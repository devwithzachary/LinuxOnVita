/* SPDX-License-Identifier: MIT */
/*
 * vita_gl_internal.h - Shared GBM, EGL 1.4/1.5, GLES 2.0 & vita-drm 3D definitions
 *
 * Clean-room hardware-accelerated userspace graphics stack for Sony PlayStation Vita
 * PowerVR SGX543MP4+ (vita-drm v1.2+ Phase 3 UAPI).
 */

#ifndef VITA_GL_INTERNAL_H
#define VITA_GL_INTERNAL_H

#include <stdint.h>
#include <stddef.h>
#include <sys/ioctl.h>

#if defined(__cplusplus)
extern "C" {
#endif

#define VITA_GL_EXPORT __attribute__((visibility("default")))

#define VITA_EGL_IMAGE_MAGIC	0x5645494DU /* 'VEIM' */

struct vita_egl_image {
	uint32_t magic;
	int drm_fd;
	uint32_t gem_handle;
	uint32_t sgx_va;
	uint32_t width;
	uint32_t height;
	uint32_t stride;
	uint32_t offset;
	uint32_t hw_fmt;
	int owns_handle;
};

/* Magic tags to distinguish GBM pointers from X11 Display/Window handles */
#define VITA_GBM_DEV_MAGIC	0x5647424DU /* 'VGBM' */
#define VITA_GBM_SURF_MAGIC	0x56474253U /* 'VGBS' */
#define VITA_GBM_BO_MAGIC	0x5647424FU /* 'VGBO' */

/* Self-contained Linux DRM/KMS + vita-drm UAPI */
#define DRM_IOCTL_BASE			'd'
#define DRM_COMMAND_BASE		0x40
#define DRM_IO(nr)			_IO(DRM_IOCTL_BASE, nr)
#define DRM_IOW(nr, type)		_IOW(DRM_IOCTL_BASE, nr, type)
#define DRM_IOWR(nr, type)		_IOWR(DRM_IOCTL_BASE, nr, type)

#define DRM_DISPLAY_MODE_LEN		32
#define DRM_MODE_PAGE_FLIP_EVENT	0x01

#define VITA_FOURCC(a, b, c, d) \
	((uint32_t)(a) | ((uint32_t)(b) << 8) | \
	 ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

#define GBM_FORMAT_XRGB8888		VITA_FOURCC('X', 'R', '2', '4')
#define GBM_FORMAT_ARGB8888		VITA_FOURCC('A', 'R', '2', '4')
#define GBM_FORMAT_XBGR8888		VITA_FOURCC('X', 'B', '2', '4')
#define GBM_FORMAT_ABGR8888		VITA_FOURCC('A', 'B', '2', '4')
#define GBM_FORMAT_RGB565		VITA_FOURCC('R', 'G', '1', '6')
#define GBM_BO_FORMAT_XRGB8888		0U
#define GBM_BO_FORMAT_ARGB8888		1U

#define GBM_BO_USE_SCANOUT		(1U << 0)
#define GBM_BO_USE_CURSOR		(1U << 1)
#define GBM_BO_USE_RENDERING		(1U << 2)
#define GBM_BO_USE_WRITE		(1U << 3)
#define GBM_BO_USE_LINEAR		(1U << 4)

#define GBM_BO_TRANSFER_READ		(1U << 0)
#define GBM_BO_TRANSFER_WRITE		(1U << 1)
#define GBM_BO_TRANSFER_READ_WRITE	(GBM_BO_TRANSFER_READ | GBM_BO_TRANSFER_WRITE)

struct drm_gem_close {
	uint32_t handle;
	uint32_t pad;
};

struct drm_prime_handle {
	uint32_t handle;
	uint32_t flags;
	int32_t fd;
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

struct drm_mode_fb_cmd {
	uint32_t fb_id;
	uint32_t width;
	uint32_t height;
	uint32_t pitch;
	uint32_t bpp;
	uint32_t depth;
	uint32_t handle;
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

/* vita-drm Phase 1-3 UAPI */
#define VITA_PARAM_GPU_ONLINE		1U
#define VITA_PARAM_CORE_ID		2U
#define VITA_PARAM_CORE_REV		3U
#define VITA_PARAM_PTLA_IRQS		4U
#define VITA_PARAM_PANEL_TYPE		5U
#define VITA_PARAM_VRAM_SIZE		6U
#define VITA_PARAM_UPLOAD_SIZE		7U
#define VITA_PARAM_3D_IRQS		8U
#define VITA_PARAM_TA_IRQS		9U
#define VITA_PARAM_GPU_CLOCK_MHZ	10U
#define VITA_PARAM_XBAR_CLOCK_MHZ	11U
#define VITA_PARAM_3D_HEAP_TOTAL	12U
#define VITA_PARAM_3D_HEAP_FREE		13U
#define VITA_PARAM_3D_SUBMITS		14U
#define VITA_PARAM_DRAM_HEAP_TOTAL	15U
#define VITA_PARAM_DRAM_HEAP_FREE	16U

#define VITA_PTLA_FMT_RGB565		0x03U
#define VITA_PTLA_FMT_ARGB8888		0x06U
#define VITA_TEX_FMT_ABGR8888		0x16U

#define VITA_GEM_BO_SCANOUT		1U
#define VITA_GEM_BO_3D_HEAP		2U
#define VITA_GEM_BO_DRAM		3U

#define VITA_GEM_CREATE_DRAM		(1U << 0)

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

#define VITA_GPU_CLK_AUTO_RESTORE	(1U << 0)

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
#define VITA_3D_CMD_BLEND_MODE_MASK	(7U << 9)
#define VITA_3D_CMD_DCMP_SHIFT		12U
#define VITA_3D_CMD_DCMP_MASK		(7U << 12)
#define VITA_3D_CMD_USE_DCMP		(1U << 15)
#define VITA_3D_CMD_FRAG_OFF_SHIFT	16U
#define VITA_3D_CMD_FRAG_OFF_MASK	(0x7FFU << 16)

#define VITA_3D_BLEND_ALPHA		0U
#define VITA_3D_BLEND_ADD		1U
#define VITA_3D_BLEND_SRC_ALPHA_ADD	2U
#define VITA_3D_BLEND_MODULATE		3U
#define VITA_3D_BLEND_MODULATE_2X	4U
#define VITA_3D_BLEND_INV_MODULATE	5U

struct drm_vita_3d_vertex {
	float x, y, z;
	float r, g, b, a;
	float u, v;
};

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
	float x, y, z;
	float r, g, b, a;
	float u0, v0;
	float u1, v1;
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

struct drm_vita_ptla_readback {
	uint64_t dst_ptr;
	uint32_t src_handle;
	uint32_t src_offset;
	uint32_t src_stride;
	uint32_t dst_stride;
	uint32_t fmt;
	uint32_t sx;
	uint32_t sy;
	uint32_t width;
	uint32_t height;
	uint32_t pad;
};

typedef char vita_gl_vtx_chk[(sizeof(struct drm_vita_3d_vertex) == 36U) ? 1 : -1];
typedef char vita_gl_gem_chk[(sizeof(struct drm_vita_gem_create) == 32U) ? 1 : -1];
typedef char vita_gl_cmd_chk[(sizeof(struct drm_vita_3d_cmd) == 144U) ? 1 : -1];
typedef char vita_gl_sub_chk[(sizeof(struct drm_vita_submit_3d) == 88U) ? 1 : -1];
typedef char vita_gl_rdb_chk[(sizeof(struct drm_vita_ptla_readback) == 48U) ? 1 : -1];

#define DRM_IOCTL_GEM_CLOSE		DRM_IOW(0x09, struct drm_gem_close)
#define DRM_IOCTL_SET_MASTER		DRM_IO(0x1e)
#define DRM_IOCTL_DROP_MASTER		DRM_IO(0x1f)
#define DRM_IOCTL_PRIME_HANDLE_TO_FD	DRM_IOWR(0x2d, struct drm_prime_handle)
#define DRM_IOCTL_PRIME_FD_TO_HANDLE	DRM_IOWR(0x2e, struct drm_prime_handle)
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

#define DRM_IOCTL_VITA_GET_PARAM	DRM_IOWR(DRM_COMMAND_BASE + 0x00, struct drm_vita_get_param)
#define DRM_IOCTL_VITA_PTLA_FILL	DRM_IOWR(DRM_COMMAND_BASE + 0x01, struct drm_vita_ptla_fill)
#define DRM_IOCTL_VITA_PTLA_BLIT	DRM_IOWR(DRM_COMMAND_BASE + 0x02, struct drm_vita_ptla_blit)
#define DRM_IOCTL_VITA_GEM_CREATE	DRM_IOWR(DRM_COMMAND_BASE + 0x06, struct drm_vita_gem_create)
#define DRM_IOCTL_VITA_GEM_INFO		DRM_IOWR(DRM_COMMAND_BASE + 0x07, struct drm_vita_gem_info)
#define DRM_IOCTL_VITA_SET_GPU_CLK	DRM_IOWR(DRM_COMMAND_BASE + 0x08, struct drm_vita_set_gpu_clk)
#define DRM_IOCTL_VITA_SUBMIT_3D	DRM_IOWR(DRM_COMMAND_BASE + 0x09, struct drm_vita_submit_3d)
#define DRM_IOCTL_VITA_PTLA_READBACK	DRM_IOWR(DRM_COMMAND_BASE + 0x0A, struct drm_vita_ptla_readback)

/* Shared GBM structures */
union gbm_bo_handle {
	void *ptr;
	int32_t s32;
	uint32_t u32;
	int64_t s64;
	uint64_t u64;
};

struct gbm_device {
	uint32_t magic;
	int fd;
	char backend_name[16];
};

struct gbm_bo {
	uint32_t magic;
	struct gbm_device *gbm;
	uint32_t width;
	uint32_t height;
	uint32_t stride;
	uint32_t format;
	uint32_t bpp;
	uint32_t flags;
	union gbm_bo_handle handle;
	uint64_t size;
	void *map;
	int is_dumb;
	int is_surface_owned;
	int locked;
	void *user_data;
	void (*destroy_user_data)(struct gbm_bo *, void *);
};

#define VITA_GBM_SURF_BUFFERS		2

struct gbm_surface {
	uint32_t magic;
	struct gbm_device *gbm;
	uint32_t width;
	uint32_t height;
	uint32_t format;
	uint32_t flags;
	struct gbm_bo *bos[VITA_GBM_SURF_BUFFERS];
	int back_idx;
	int front_idx;
	int has_front;
};

/* Bridge hooks between libEGL.so.1 and libGLESv2.so.2 */
struct vita_gl_context;

VITA_GL_EXPORT struct vita_gl_context *vita_gl_ctx_create(int drm_fd);
VITA_GL_EXPORT void vita_gl_ctx_destroy(struct vita_gl_context *ctx);
VITA_GL_EXPORT void vita_gl_ctx_make_current(struct vita_gl_context *ctx, int drm_fd,
					     uint32_t target_handle, uint32_t target_stride,
					     uint32_t target_fmt, uint32_t width, uint32_t height,
					     void *target_map);
VITA_GL_EXPORT void vita_gl_ctx_update_surface(struct vita_gl_context *ctx,
					       uint32_t target_handle, uint32_t target_stride,
					       uint32_t target_fmt, uint32_t width, uint32_t height,
					       void *target_map);
VITA_GL_EXPORT void vita_gl_ctx_flush(struct vita_gl_context *ctx);
VITA_GL_EXPORT void *vita_gl_get_proc_address(const char *name);

/* Direct GLES2 entry points called by libGL.so.1 to avoid symbol recursion */
VITA_GL_EXPORT void vita_gles2_enable(uint32_t cap);
VITA_GL_EXPORT void vita_gles2_disable(uint32_t cap);
VITA_GL_EXPORT unsigned char vita_gles2_is_enabled(uint32_t cap);
VITA_GL_EXPORT const unsigned char *vita_gles2_get_string(uint32_t name);
VITA_GL_EXPORT void vita_gles2_bind_texture(uint32_t target, uint32_t tex);
VITA_GL_EXPORT void vita_gles2_clear(uint32_t mask);
VITA_GL_EXPORT void vita_gles2_viewport(int x, int y, int width, int height);
VITA_GL_EXPORT void vita_gles2_scissor(int x, int y, int width, int height);
VITA_GL_EXPORT void vita_gles2_depth_func(uint32_t func);
VITA_GL_EXPORT void vita_gles2_depth_mask(unsigned char flag);
VITA_GL_EXPORT void vita_gles2_depth_rangef(float n, float f);
VITA_GL_EXPORT void vita_gles2_cull_face(uint32_t mode);
VITA_GL_EXPORT void vita_gles2_front_face(uint32_t mode);
VITA_GL_EXPORT void vita_gles2_blend_func(uint32_t sfactor, uint32_t dfactor);
VITA_GL_EXPORT void vita_gles2_color_mask(unsigned char r, unsigned char g,
					  unsigned char b, unsigned char a);
VITA_GL_EXPORT void vita_gles2_tex_image_2d(uint32_t target, int level, int internalformat,
					    int width, int height, int border,
					    uint32_t format, uint32_t type, const void *pixels);
VITA_GL_EXPORT void vita_gles2_tex_sub_image_2d(uint32_t target, int level,
						int xoffset, int yoffset,
						int width, int height,
						uint32_t format, uint32_t type,
						const void *pixels);
VITA_GL_EXPORT void vita_gles2_tex_parameteri(uint32_t target, uint32_t pname, int param);
VITA_GL_EXPORT void vita_gles2_tex_parameterf(uint32_t target, uint32_t pname, float param);
VITA_GL_EXPORT void vita_gles2_flush(void);
VITA_GL_EXPORT void vita_gles2_finish(void);
VITA_GL_EXPORT void vita_gles2_draw_arrays(uint32_t mode, int first, int count);
VITA_GL_EXPORT void vita_gles2_draw_elements(uint32_t mode, int count,
					     uint32_t type, const void *indices);
VITA_GL_EXPORT void vita_gles2_read_pixels(int x, int y, int width, int height,
					   uint32_t format, uint32_t type, void *pixels);
VITA_GL_EXPORT void vita_gles2_get_tex_image(uint32_t target, int level,
					     uint32_t format, uint32_t type, void *pixels);
VITA_GL_EXPORT void vita_gles2_active_texture(uint32_t texture);
VITA_GL_EXPORT void vita_gles2_gen_buffers(int n, uint32_t *buffers);
VITA_GL_EXPORT void vita_gles2_delete_buffers(int n, const uint32_t *buffers);
VITA_GL_EXPORT void vita_gles2_bind_buffer(uint32_t target, uint32_t buffer);
VITA_GL_EXPORT void vita_gles2_buffer_data(uint32_t target, ptrdiff_t size,
					   const void *data, uint32_t usage);
VITA_GL_EXPORT void vita_gles2_buffer_sub_data(uint32_t target, ptrdiff_t offset,
					       ptrdiff_t size, const void *data);
VITA_GL_EXPORT void vita_gles2_get_buffer_parameteriv(uint32_t target, uint32_t pname,
						      int *params);
VITA_GL_EXPORT unsigned char vita_gles2_is_buffer(uint32_t buffer);
VITA_GL_EXPORT void vita_gles2_get_integerv(uint32_t pname, int *params);
VITA_GL_EXPORT void vita_gles2_get_floatv(uint32_t pname, float *params);
VITA_GL_EXPORT void vita_gles2_generate_mipmap(uint32_t target);
VITA_GL_EXPORT void vita_gles2_copy_tex_image_2d(uint32_t target, int level,
						 uint32_t internalformat,
						 int x, int y, int width,
						 int height, int border);
VITA_GL_EXPORT void vita_gles2_copy_tex_sub_image_2d(uint32_t target, int level,
						     int xoffset, int yoffset,
						     int x, int y, int width,
						     int height);
VITA_GL_EXPORT void vita_gles2_polygon_offset(float factor, float units);
VITA_GL_EXPORT void glEGLImageTargetTexture2DOES(uint32_t target, void *image);
VITA_GL_EXPORT void vita_gles2_gen_framebuffers(int n, unsigned int *framebuffers);
VITA_GL_EXPORT void vita_gles2_delete_framebuffers(int n, const unsigned int *framebuffers);
VITA_GL_EXPORT unsigned char vita_gles2_is_framebuffer(unsigned int fb);
VITA_GL_EXPORT void vita_gles2_bind_framebuffer(uint32_t target, unsigned int framebuffer);
VITA_GL_EXPORT void vita_gles2_framebuffer_texture_2d(uint32_t target, uint32_t attachment,
						      uint32_t textarget, unsigned int texture,
						      int level);
VITA_GL_EXPORT uint32_t vita_gles2_check_framebuffer_status(uint32_t target);
VITA_GL_EXPORT void vita_gles2_gen_renderbuffers(int n, unsigned int *renderbuffers);
VITA_GL_EXPORT void vita_gles2_delete_renderbuffers(int n, const unsigned int *renderbuffers);
VITA_GL_EXPORT unsigned char vita_gles2_is_renderbuffer(unsigned int rb);
VITA_GL_EXPORT void vita_gles2_bind_renderbuffer(uint32_t target, unsigned int renderbuffer);
VITA_GL_EXPORT void vita_gles2_renderbuffer_storage(uint32_t target, uint32_t internalformat,
						    int width, int height);
VITA_GL_EXPORT void vita_gles2_framebuffer_renderbuffer(uint32_t target, uint32_t attachment,
							 uint32_t renderbuffertarget,
							 unsigned int renderbuffer);
VITA_GL_EXPORT void vita_gles2_alpha_func(uint32_t func, float ref);
VITA_GL_EXPORT void vita_gles2_blit_framebuffer(int srcX0, int srcY0, int srcX1, int srcY1,
						int dstX0, int dstY0, int dstX1, int dstY1,
						uint32_t mask, uint32_t filter);

#if defined(__cplusplus)
}
#endif

#endif /* VITA_GL_INTERNAL_H */
