/* SPDX-License-Identifier: MIT */
/*
 * vita_egl.c - Drop-in libEGL.so.1 for PlayStation Vita SGX543MP4+ (vita-drm)
 *
 * Supports 3 windowing/display backends with zero compile-time X11 dependencies:
 *   1. GBM / KMSDRM (SDL2 KMSDRM, Moonlight Embedded, mpv --vo=gpu --gpu-context=drm)
 *   2. X11 Windowing (IceWM alpine-desktop apps, SDL2 X11, es2gears_x11, gl4es)
 *   3. Standalone KMS / Surfaceless Pbuffer (headless FBOs, console vita-gl-test)
 *
 * Automatically scales SGX543 GPU clock to 222 MHz (XBAR 166 MHz) while an
 * active 3D EGLContext exists (override via VITA_GPU_MHZ), restoring idle
 * clocks on teardown.
 */

#include "vita_gl_internal.h"

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

#ifndef VITA_GL_NO_X11_DLOPEN
#include <dlfcn.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#endif
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

/* EGL 1.4 / 1.5 types & constants */
typedef unsigned int EGLBoolean;
typedef unsigned int EGLenum;
typedef int32_t      EGLint;
typedef intptr_t     EGLAttrib;
typedef void        *EGLDisplay;
typedef void        *EGLConfig;
typedef void        *EGLSurface;
typedef void        *EGLContext;
typedef void        *EGLNativeDisplayType;
typedef uintptr_t    EGLNativeWindowType;
typedef uintptr_t    EGLNativePixmapType;
typedef void (*__eglMustCastToProperFunctionPointerType)(void);

#define EGL_FALSE			0U
#define EGL_TRUE			1U
#define EGL_DEFAULT_DISPLAY		((EGLNativeDisplayType)0)
#define EGL_NO_CONTEXT			((EGLContext)0)
#define EGL_NO_DISPLAY			((EGLDisplay)0)
#define EGL_NO_SURFACE			((EGLSurface)0)
#define EGL_DONT_CARE			((EGLint)-1)

#define EGL_SUCCESS			0x3000
#define EGL_NOT_INITIALIZED		0x3001
#define EGL_BAD_ACCESS			0x3002
#define EGL_BAD_ALLOC			0x3003
#define EGL_BAD_ATTRIBUTE		0x3004
#define EGL_BAD_CONFIG			0x3005
#define EGL_BAD_CONTEXT			0x3006
#define EGL_BAD_CURRENT_SURFACE		0x3007
#define EGL_BAD_DISPLAY			0x3008
#define EGL_BAD_MATCH			0x3009
#define EGL_BAD_NATIVE_PIXMAP		0x300A
#define EGL_BAD_NATIVE_WINDOW		0x300B
#define EGL_BAD_PARAMETER		0x300C
#define EGL_BAD_SURFACE			0x300D

#define EGL_BUFFER_SIZE			0x3020
#define EGL_ALPHA_SIZE			0x3021
#define EGL_BLUE_SIZE			0x3022
#define EGL_GREEN_SIZE			0x3023
#define EGL_RED_SIZE			0x3024
#define EGL_DEPTH_SIZE			0x3025
#define EGL_STENCIL_SIZE		0x3026
#define EGL_CONFIG_CAVEAT		0x3027
#define EGL_CONFIG_ID			0x3028
#define EGL_LEVEL			0x3029
#define EGL_MAX_PBUFFER_HEIGHT		0x302A
#define EGL_MAX_PBUFFER_PIXELS		0x302B
#define EGL_MAX_PBUFFER_WIDTH		0x302C
#define EGL_NATIVE_RENDERABLE		0x302D
#define EGL_NATIVE_VISUAL_ID		0x302E
#define EGL_NATIVE_VISUAL_TYPE		0x302F
#define EGL_SAMPLES			0x3031
#define EGL_SAMPLE_BUFFERS		0x3032
#define EGL_SURFACE_TYPE		0x3033
#define EGL_TRANSPARENT_TYPE		0x3034
#define EGL_NONE			0x3038
#define EGL_RENDERABLE_TYPE		0x3040

#define EGL_PBUFFER_BIT			0x0001
#define EGL_PIXMAP_BIT			0x0002
#define EGL_WINDOW_BIT			0x0004
#define EGL_OPENGL_ES_BIT		0x0001
#define EGL_OPENGL_ES2_BIT		0x0004
#define EGL_OPENGL_BIT			0x0008

#define EGL_VENDOR			0x3053
#define EGL_VERSION			0x3054
#define EGL_EXTENSIONS			0x3055
#define EGL_CLIENT_APIS			0x308D

#define EGL_HEIGHT			0x3056
#define EGL_WIDTH			0x3057
#define EGL_RENDER_BUFFER		0x3086
#define EGL_BACK_BUFFER			0x3084

#define EGL_OPENGL_ES_API		0x30A0
#define EGL_OPENGL_API			0x30A2

#define EGL_PLATFORM_X11_KHR		0x31D5
#define EGL_PLATFORM_GBM_KHR		0x31D7
#define EGL_PLATFORM_SURFACELESS_MESA	0x31DD

/* Minimal runtime-loaded libX11 types & function table */
typedef struct _XDisplay X11Display;
typedef unsigned long X11Window;
typedef unsigned long X11Drawable;
typedef void *X11Visual;
typedef void *X11GC;

typedef struct {
	int width, height;
	int xoffset;
	int format;
	char *data;
	int byte_order;
	int bitmap_unit;
	int bitmap_bit_order;
	int bitmap_pad;
	int depth;
	int bytes_per_line;
	int bits_per_pixel;
	unsigned long red_mask;
	unsigned long green_mask;
	unsigned long blue_mask;
	char *obdata;
	struct {
		void *create_image;
		int (*destroy_image)(void *);
		unsigned long (*get_pixel)(void *, int, int);
		int (*put_pixel)(void *, int, int, unsigned long);
		void *(*sub_image)(void *, int, int, unsigned int, unsigned int);
		int (*add_pixel)(void *, long);
	} f;
} VitaXImage;

typedef struct {
	unsigned long shmseg;
	int shmid;
	char *shmaddr;
	int readOnly;
} VitaXShmSegmentInfo;

struct vita_x11_ftbl {
	void *handle;
	void *xext_handle;
	int ready;
	int has_shm;
	X11Display *(*XOpenDisplay)(const char *);
	int (*XCloseDisplay)(X11Display *);
	int (*XDefaultScreen)(X11Display *);
	int (*XDefaultDepth)(X11Display *, int);
	X11Visual (*XDefaultVisual)(X11Display *, int);
	unsigned long (*XVisualIDFromVisual)(X11Visual);
	X11GC (*XDefaultGC)(X11Display *, int);
	int (*XGetGeometry)(X11Display *, X11Drawable, X11Window *,
			    int *, int *, unsigned int *, unsigned int *,
			    unsigned int *, unsigned int *);
	VitaXImage *(*XCreateImage)(X11Display *, X11Visual, unsigned int, int,
				    int, char *, unsigned int, unsigned int,
				    int, int);
	int (*XPutImage)(X11Display *, X11Drawable, X11GC, VitaXImage *,
			 int, int, int, int, unsigned int, unsigned int);
	int (*XFlush)(X11Display *);
	int (*XSync)(X11Display *, int);
	int (*XShmQueryExtension)(X11Display *);
	VitaXImage *(*XShmCreateImage)(X11Display *, X11Visual, unsigned int, int,
				       char *, VitaXShmSegmentInfo *,
				       unsigned int, unsigned int);
	int (*XShmAttach)(X11Display *, VitaXShmSegmentInfo *);
	int (*XShmDetach)(X11Display *, VitaXShmSegmentInfo *);
	int (*XShmPutImage)(X11Display *, X11Drawable, X11GC, VitaXImage *,
			    int, int, int, int, unsigned int, unsigned int, int);
};

static struct vita_x11_ftbl g_x11;

static int load_x11_ftbl(void)
{
#ifdef VITA_GL_NO_X11_DLOPEN
	return 0;
#else
	if (g_x11.ready)
		return 1;
	if (!g_x11.handle)
		g_x11.handle = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
	if (!g_x11.handle)
		g_x11.handle = dlopen("libX11.so", RTLD_LAZY | RTLD_LOCAL);
	if (!g_x11.handle)
		return 0;

	g_x11.XOpenDisplay   = dlsym(g_x11.handle, "XOpenDisplay");
	g_x11.XCloseDisplay  = dlsym(g_x11.handle, "XCloseDisplay");
	g_x11.XDefaultScreen = dlsym(g_x11.handle, "XDefaultScreen");
	g_x11.XDefaultDepth  = dlsym(g_x11.handle, "XDefaultDepth");
	g_x11.XDefaultVisual = dlsym(g_x11.handle, "XDefaultVisual");
	g_x11.XVisualIDFromVisual = dlsym(g_x11.handle, "XVisualIDFromVisual");
	g_x11.XDefaultGC     = dlsym(g_x11.handle, "XDefaultGC");
	g_x11.XGetGeometry   = dlsym(g_x11.handle, "XGetGeometry");
	g_x11.XCreateImage   = dlsym(g_x11.handle, "XCreateImage");
	g_x11.XPutImage      = dlsym(g_x11.handle, "XPutImage");
	g_x11.XFlush         = dlsym(g_x11.handle, "XFlush");
	g_x11.XSync          = dlsym(g_x11.handle, "XSync");

	if (!g_x11.XOpenDisplay || !g_x11.XGetGeometry ||
	    !g_x11.XCreateImage || !g_x11.XPutImage || !g_x11.XFlush)
		return 0;

	if (!g_x11.xext_handle)
		g_x11.xext_handle = dlopen("libXext.so.6", RTLD_LAZY | RTLD_LOCAL);
	if (!g_x11.xext_handle)
		g_x11.xext_handle = dlopen("libXext.so", RTLD_LAZY | RTLD_LOCAL);
	if (g_x11.xext_handle && g_x11.XSync) {
		g_x11.XShmQueryExtension = dlsym(g_x11.xext_handle, "XShmQueryExtension");
		g_x11.XShmCreateImage    = dlsym(g_x11.xext_handle, "XShmCreateImage");
		g_x11.XShmAttach         = dlsym(g_x11.xext_handle, "XShmAttach");
		g_x11.XShmDetach         = dlsym(g_x11.xext_handle, "XShmDetach");
		g_x11.XShmPutImage       = dlsym(g_x11.xext_handle, "XShmPutImage");
		if (g_x11.XShmQueryExtension && g_x11.XShmCreateImage &&
		    g_x11.XShmAttach && g_x11.XShmDetach && g_x11.XShmPutImage)
			g_x11.has_shm = 1;
	}

	g_x11.ready = 1;
	return 1;
#endif
}

enum vita_egl_plat {
	VITA_PLAT_STANDALONE = 0,
	VITA_PLAT_GBM        = 1,
	VITA_PLAT_X11        = 2,
};

struct vita_egl_display {
	enum vita_egl_plat plat;
	int initialized;
	int drm_fd;
	int owns_drm_fd;
	struct gbm_device *gbm;
	X11Display *x11_dpy;
	int owns_x11_dpy;
	int swap_interval;
};

enum vita_surf_kind {
	VITA_SURF_GBM     = 0,
	VITA_SURF_X11     = 1,
	VITA_SURF_KMS     = 2,
	VITA_SURF_PBUFFER = 3,
};

struct vita_kms_fb {
	uint32_t handle;
	uint32_t fb_id;
	uint32_t stride;
	uint64_t size;
	void *map;
};

#define VITA_X11_PRESENT_SOCK		"/tmp/.vita-x11-present.sock"
#define VITA_X11_OP_REGISTER		1U
#define VITA_X11_OP_PRESENT		2U
#define VITA_X11_OP_UNREG		3U

#ifndef DRM_RDWR
#define DRM_RDWR O_RDWR
#endif
#ifndef DRM_CLOEXEC
#define DRM_CLOEXEC O_CLOEXEC
#endif

struct vita_drm_prime_handle {
	uint32_t handle;
	uint32_t flags;
	int32_t fd;
};

#define VITA_DRM_IOCTL_PRIME_HANDLE_TO_FD \
	DRM_IOWR(0x2D, struct vita_drm_prime_handle)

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

struct vita_egl_surface {
	struct vita_egl_display *dpy;
	enum vita_surf_kind kind;
	uint32_t width;
	uint32_t height;
	uint32_t fmt;

	/* GBM surface */
	struct gbm_surface *gbm_surf;

	/* Offscreen / X11 render BO */
	uint32_t bo_handle;
	uint32_t bo_stride;
	uint64_t bo_size;
	void *bo_map;

	/* X11 window presentation */
	X11Window x11_win;
	VitaXImage *ximg;
	uint32_t *ximg_buf;
	int use_shm;
	VitaXShmSegmentInfo shminfo;

	/* Zero-copy PRIME X11 double-buffered presentation */
	int present_fd;
	uint32_t x11_bo_handles[2];
	uint32_t x11_bo_strides[2];
	uint64_t x11_bo_sizes[2];
	void *x11_bo_maps[2];
	int x11_cur_buf;
	uint32_t present_seq;
	int present_inflight;
	int present_soft_fails;
	uint32_t present_frames;
	uint32_t inflight_src_px;
	uint32_t fallback_geom_tick;

	/* Standalone KMS double-buffered scanout */
	int kms_master;
	uint32_t crtc_id;
	uint32_t conn_id;
	struct drm_mode_modeinfo mode;
	struct drm_mode_crtc saved_crtc;
	struct vita_kms_fb kms_fbs[2];
	int kms_back;
};

struct vita_egl_ctx_wrap {
	struct vita_egl_display *dpy;
	struct vita_gl_context *gl;
};

static EGLint g_egl_err = EGL_SUCCESS;
static EGLenum g_bound_api = EGL_OPENGL_ES_API;
static struct vita_egl_display *g_cur_dpy;
static struct vita_egl_surface *g_cur_surf;
static struct vita_egl_ctx_wrap *g_cur_ctx;
static int g_active_ctx_count;
static uint32_t g_saved_gpu_mhz;
static int g_x11_present_mode; /* 0=uninit, 1=PRIME, 2=SHM */
static int g_x11_present_logged;

/* Static single-config descriptor (ARGB8888 + 24/32-bit Z, GBM XRGB8888 visual) */
static const int g_vita_cfg_token = 1;
#define VITA_EGL_CFG ((EGLConfig)(uintptr_t)&g_vita_cfg_token)

static int egl_xioctl(int fd, unsigned long req, void *arg)
{
	int r;

	do {
		r = ioctl(fd, req, arg);
	} while (r == -1 && errno == EINTR);
	return r;
}

static int open_vita_drm_node(int prefer_render)
{
	int fd = -1;

	if (prefer_render)
		fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
	if (fd < 0)
		fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	return fd;
}

static void boost_gpu_clock(int drm_fd)
{
	struct drm_vita_set_gpu_clk q, s;
	const char *env_mhz = getenv("VITA_GPU_MHZ");
	uint32_t target = 222U;

	if (drm_fd < 0)
		return;
	if (env_mhz && env_mhz[0]) {
		int v = atoi(env_mhz);

		if (v >= 41 && v <= 222)
			target = (uint32_t)v;
	}
	memset(&q, 0, sizeof(q));
	if (egl_xioctl(drm_fd, DRM_IOCTL_VITA_SET_GPU_CLK, &q) == 0 &&
	    q.actual_mhz > 0U && g_saved_gpu_mhz == 0U)
		g_saved_gpu_mhz = q.actual_mhz;

	memset(&s, 0, sizeof(s));
	s.target_mhz = target;
	s.flags = VITA_GPU_CLK_AUTO_RESTORE;
	egl_xioctl(drm_fd, DRM_IOCTL_VITA_SET_GPU_CLK, &s);
}

static void restore_gpu_clock(int drm_fd)
{
	struct drm_vita_set_gpu_clk s;

	if (drm_fd < 0 || g_saved_gpu_mhz == 0U)
		return;
	memset(&s, 0, sizeof(s));
	s.target_mhz = g_saved_gpu_mhz;
	s.flags = VITA_GPU_CLK_AUTO_RESTORE;
	egl_xioctl(drm_fd, DRM_IOCTL_VITA_SET_GPU_CLK, &s);
	g_saved_gpu_mhz = 0U;
}

static int alloc_render_bo(int drm_fd, uint32_t w, uint32_t h,
			   uint32_t *handle, uint32_t *stride,
			   uint64_t *size, void **map_out)
{
	struct drm_vita_gem_create creq;
	uint32_t st = (w * 4U + 63U) & ~63U;
	void *m;

	memset(&creq, 0, sizeof(creq));
	creq.size = (uint64_t)st * h;
	creq.align = 4096U;
	if (egl_xioctl(drm_fd, DRM_IOCTL_VITA_GEM_CREATE, &creq) < 0)
		return -1;
	m = mmap(NULL, (size_t)creq.size, PROT_READ | PROT_WRITE, MAP_SHARED,
		 drm_fd, (off_t)creq.mmap_offset);
	if (m == MAP_FAILED) {
		struct drm_gem_close cl = { creq.handle, 0 };

		egl_xioctl(drm_fd, DRM_IOCTL_GEM_CLOSE, &cl);
		return -1;
	}
	*handle = creq.handle;
	*stride = st;
	*size = creq.size;
	*map_out = m;
	return 0;
}

static void free_render_bo(int drm_fd, uint32_t *handle, uint64_t *size, void **map_out)
{
	if (*map_out) {
		munmap(*map_out, (size_t)(*size));
		*map_out = NULL;
	}
	if (drm_fd >= 0 && *handle) {
		struct drm_gem_close cl = { *handle, 0 };

		egl_xioctl(drm_fd, DRM_IOCTL_GEM_CLOSE, &cl);
		*handle = 0U;
	}
	*size = 0ULL;
}

static void bind_surface_to_gl(struct vita_egl_ctx_wrap *cw,
			       struct vita_egl_surface *s)
{
	if (!cw || !cw->gl)
		return;
	if (!s) {
		vita_gl_ctx_make_current(cw->gl, cw->dpy->drm_fd, 0U, 0U, 0U, 0U, 0U, NULL);
		return;
	}
	if (s->kind == VITA_SURF_GBM && s->gbm_surf) {
		struct gbm_bo *bo = s->gbm_surf->bos[s->gbm_surf->back_idx];
		uint32_t fmt = (bo->bpp == 16U) ? VITA_PTLA_FMT_RGB565 : VITA_PTLA_FMT_ARGB8888;

		vita_gl_ctx_make_current(cw->gl, cw->dpy->drm_fd,
					 bo->handle.u32, bo->stride, fmt,
					 bo->width, bo->height, bo->map);
	} else if (s->kind == VITA_SURF_KMS) {
		struct vita_kms_fb *fb = &s->kms_fbs[s->kms_back];

		vita_gl_ctx_make_current(cw->gl, cw->dpy->drm_fd,
					 fb->handle, fb->stride, VITA_PTLA_FMT_ARGB8888,
					 s->width, s->height, fb->map);
	} else {
		vita_gl_ctx_make_current(cw->gl, cw->dpy->drm_fd,
					 s->bo_handle, s->bo_stride, VITA_PTLA_FMT_ARGB8888,
					 s->width, s->height, s->bo_map);
	}
}

/* ========================================================================
 * Exported EGL 1.4 / 1.5 Entry Points
 * ======================================================================== */

VITA_GL_EXPORT EGLint eglGetError(void)
{
	EGLint e = g_egl_err;

	g_egl_err = EGL_SUCCESS;
	return e;
}

VITA_GL_EXPORT EGLDisplay eglGetPlatformDisplay(EGLenum platform,
						void *native_display,
						const EGLAttrib *attrib_list)
{
	struct vita_egl_display *dpy;

	(void)attrib_list;
	dpy = calloc(1, sizeof(*dpy));
	if (!dpy) {
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_DISPLAY;
	}
	dpy->drm_fd = -1;
	dpy->swap_interval = 1;

	if (platform == EGL_PLATFORM_GBM_KHR) {
		struct gbm_device *gbm = (struct gbm_device *)native_display;

		if (!gbm || gbm->magic != VITA_GBM_DEV_MAGIC) {
			free(dpy);
			g_egl_err = EGL_BAD_PARAMETER;
			return EGL_NO_DISPLAY;
		}
		dpy->plat = VITA_PLAT_GBM;
		dpy->gbm = gbm;
		dpy->drm_fd = gbm->fd;
		return (EGLDisplay)dpy;
	}

	if (platform == EGL_PLATFORM_X11_KHR) {
		if (!load_x11_ftbl()) {
			free(dpy);
			g_egl_err = EGL_BAD_DISPLAY;
			return EGL_NO_DISPLAY;
		}
		dpy->plat = VITA_PLAT_X11;
		if (native_display) {
			dpy->x11_dpy = (X11Display *)native_display;
		} else {
			dpy->x11_dpy = g_x11.XOpenDisplay(NULL);
			dpy->owns_x11_dpy = 1;
		}
		dpy->drm_fd = open_vita_drm_node(1);
		dpy->owns_drm_fd = 1;
		if (!dpy->x11_dpy || dpy->drm_fd < 0) {
			if (dpy->owns_x11_dpy && dpy->x11_dpy)
				g_x11.XCloseDisplay(dpy->x11_dpy);
			if (dpy->drm_fd >= 0)
				close(dpy->drm_fd);
			free(dpy);
			g_egl_err = EGL_BAD_DISPLAY;
			return EGL_NO_DISPLAY;
		}
		return (EGLDisplay)dpy;
	}

	/* Surfaceless / Standalone KMS */
	dpy->plat = VITA_PLAT_STANDALONE;
	dpy->drm_fd = open_vita_drm_node(0);
	dpy->owns_drm_fd = 1;
	if (dpy->drm_fd < 0) {
		free(dpy);
		g_egl_err = EGL_BAD_DISPLAY;
		return EGL_NO_DISPLAY;
	}
	return (EGLDisplay)dpy;
}

VITA_GL_EXPORT EGLDisplay eglGetPlatformDisplayEXT(EGLenum platform,
						   void *native_display,
						   const EGLint *attrib_list)
{
	(void)attrib_list;
	return eglGetPlatformDisplay(platform, native_display, NULL);
}

VITA_GL_EXPORT EGLDisplay eglGetDisplay(EGLNativeDisplayType display_id)
{
	if (display_id != EGL_DEFAULT_DISPLAY) {
		const uint32_t *magic_p = (const uint32_t *)display_id;

		if (*magic_p == VITA_GBM_DEV_MAGIC)
			return eglGetPlatformDisplay(EGL_PLATFORM_GBM_KHR,
						     (void *)display_id, NULL);
		return eglGetPlatformDisplay(EGL_PLATFORM_X11_KHR,
					     (void *)display_id, NULL);
	}

	const char *disp_env = getenv("DISPLAY");
	const char *force_kms = getenv("VITA_GL_KMS");

	if (disp_env && disp_env[0] && (!force_kms || !force_kms[0]) &&
	    load_x11_ftbl()) {
		EGLDisplay xd = eglGetPlatformDisplay(EGL_PLATFORM_X11_KHR, NULL, NULL);

		if (xd != EGL_NO_DISPLAY)
			return xd;
	}
	return eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, NULL, NULL);
}

VITA_GL_EXPORT EGLBoolean eglInitialize(EGLDisplay dpy, EGLint *major, EGLint *minor)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;

	if (!d || d->drm_fd < 0) {
		g_egl_err = EGL_BAD_DISPLAY;
		return EGL_FALSE;
	}
	d->initialized = 1;
	if (major) *major = 1;
	if (minor) *minor = 5;
	return EGL_TRUE;
}

VITA_GL_EXPORT EGLBoolean eglTerminate(EGLDisplay dpy)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;

	if (!d)
		return EGL_FALSE;
	if (g_active_ctx_count == 0 && d->drm_fd >= 0)
		restore_gpu_clock(d->drm_fd);
	if (d->owns_x11_dpy && d->x11_dpy && g_x11.ready) {
		g_x11.XCloseDisplay(d->x11_dpy);
		d->x11_dpy = NULL;
	}
	if (d->owns_drm_fd && d->drm_fd >= 0) {
		close(d->drm_fd);
		d->drm_fd = -1;
	}
	d->initialized = 0;
	return EGL_TRUE;
}

VITA_GL_EXPORT const char *eglQueryString(EGLDisplay dpy, EGLint name)
{
	(void)dpy;
	switch (name) {
	case EGL_VENDOR:
		return "LinuxOnVita SGX543MP4+";
	case EGL_VERSION: {
		struct vita_egl_display *d = (struct vita_egl_display *)dpy;

		if (d && d->plat == VITA_PLAT_X11) {
			if (g_x11_present_mode == 1)
				return "1.5 vita-drm (PRIME)";
			if (g_x11_present_mode == 2)
				return "1.5 vita-drm (SHM)";
		}
		return "1.5 vita-drm";
	}
	case EGL_CLIENT_APIS:
		return "OpenGL_ES OpenGL";
	case EGL_EXTENSIONS:
		return "EGL_KHR_platform_gbm EGL_KHR_platform_x11 "
		       "EGL_EXT_platform_base EGL_MESA_platform_gbm "
		       "EGL_MESA_platform_surfaceless EGL_KHR_create_context "
		       "EGL_KHR_surfaceless_context EGL_KHR_image_base "
		       "EGL_KHR_image EGL_EXT_image_dma_buf_import";
	default:
		return NULL;
	}
}

VITA_GL_EXPORT EGLBoolean eglBindAPI(EGLenum api)
{
	if (api != EGL_OPENGL_ES_API && api != EGL_OPENGL_API) {
		g_egl_err = EGL_BAD_PARAMETER;
		return EGL_FALSE;
	}
	g_bound_api = api;
	return EGL_TRUE;
}

VITA_GL_EXPORT EGLenum eglQueryAPI(void)
{
	return g_bound_api;
}

VITA_GL_EXPORT EGLBoolean eglWaitClient(void)
{
	if (g_cur_ctx && g_cur_ctx->gl)
		vita_gl_ctx_flush(g_cur_ctx->gl);
	return EGL_TRUE;
}

VITA_GL_EXPORT EGLBoolean eglWaitGL(void)
{
	return eglWaitClient();
}

VITA_GL_EXPORT EGLBoolean eglWaitNative(EGLint engine)
{
	(void)engine;
	return EGL_TRUE;
}

VITA_GL_EXPORT EGLBoolean eglReleaseThread(void)
{
	return EGL_TRUE;
}

VITA_GL_EXPORT EGLBoolean eglGetConfigs(EGLDisplay dpy, EGLConfig *configs,
					EGLint config_size, EGLint *num_config)
{
	(void)dpy;
	if (!num_config) {
		g_egl_err = EGL_BAD_PARAMETER;
		return EGL_FALSE;
	}
	if (configs && config_size > 0)
		configs[0] = VITA_EGL_CFG;
	*num_config = 1;
	return EGL_TRUE;
}

VITA_GL_EXPORT EGLBoolean eglChooseConfig(EGLDisplay dpy, const EGLint *attrib_list,
					  EGLConfig *configs, EGLint config_size,
					  EGLint *num_config)
{
	(void)attrib_list;
	return eglGetConfigs(dpy, configs, config_size, num_config);
}

VITA_GL_EXPORT EGLBoolean eglGetConfigAttrib(EGLDisplay dpy, EGLConfig config,
					     EGLint attribute, EGLint *value)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;

	(void)config;
	if (!value)
		return EGL_FALSE;
	switch (attribute) {
	case EGL_BUFFER_SIZE:      *value = 32; break;
	case EGL_RED_SIZE:         *value = 8; break;
	case EGL_GREEN_SIZE:       *value = 8; break;
	case EGL_BLUE_SIZE:        *value = 8; break;
	case EGL_ALPHA_SIZE:       *value = 8; break;
	case EGL_DEPTH_SIZE:       *value = 24; break;
	case EGL_STENCIL_SIZE:     *value = 8; break;
	case EGL_CONFIG_CAVEAT:    *value = EGL_NONE; break;
	case EGL_CONFIG_ID:        *value = 1; break;
	case EGL_LEVEL:            *value = 0; break;
	case EGL_MAX_PBUFFER_WIDTH:  *value = 1920; break;
	case EGL_MAX_PBUFFER_HEIGHT: *value = 1088; break;
	case EGL_MAX_PBUFFER_PIXELS: *value = 1920 * 1088; break;
	case EGL_NATIVE_RENDERABLE:  *value = EGL_TRUE; break;
	case EGL_NATIVE_VISUAL_ID:
		if (d && d->plat == VITA_PLAT_GBM) {
			*value = (EGLint)GBM_FORMAT_XRGB8888;
		} else if (d && d->plat == VITA_PLAT_X11 && d->x11_dpy &&
			   g_x11.ready && g_x11.XDefaultScreen &&
			   g_x11.XDefaultVisual && g_x11.XVisualIDFromVisual) {
			int scr = g_x11.XDefaultScreen(d->x11_dpy);
			X11Visual vis = g_x11.XDefaultVisual(d->x11_dpy, scr);

			*value = vis ? (EGLint)g_x11.XVisualIDFromVisual(vis) : 0x21;
		} else {
			*value = 0x21;
		}
		break;
	case EGL_NATIVE_VISUAL_TYPE: *value = 0; break;
	case EGL_SAMPLES:          *value = 0; break;
	case EGL_SAMPLE_BUFFERS:   *value = 0; break;
	case EGL_SURFACE_TYPE:
		*value = EGL_WINDOW_BIT | EGL_PBUFFER_BIT;
		break;
	case EGL_TRANSPARENT_TYPE: *value = EGL_NONE; break;
	case EGL_RENDERABLE_TYPE:
		*value = EGL_OPENGL_ES_BIT | EGL_OPENGL_ES2_BIT | EGL_OPENGL_BIT;
		break;
	default:
		*value = 0;
		break;
	}
	return EGL_TRUE;
}

static int setup_standalone_kms(struct vita_egl_display *d,
				struct vita_egl_surface *s)
{
	uint32_t conn_ids[8] = {0}, crtc_ids[8] = {0}, enc_ids[4] = {0};
	struct drm_mode_card_res res;
	struct drm_mode_get_connector conn;
	struct drm_mode_modeinfo modes[8];
	int i;

	memset(&res, 0, sizeof(res));
	res.count_connectors = 8;
	res.connector_id_ptr = (uintptr_t)conn_ids;
	res.count_crtcs = 8;
	res.crtc_id_ptr = (uintptr_t)crtc_ids;
	if (egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0 ||
	    res.count_connectors == 0 || res.count_crtcs == 0)
		return -1;

	memset(&conn, 0, sizeof(conn));
	memset(modes, 0, sizeof(modes));
	conn.connector_id = conn_ids[0];
	conn.count_modes = 8;
	conn.modes_ptr = (uintptr_t)modes;
	conn.count_encoders = 4;
	conn.encoders_ptr = (uintptr_t)enc_ids;
	if (egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_GETCONNECTOR, &conn) < 0 ||
	    conn.count_modes == 0)
		return -1;

	if (egl_xioctl(d->drm_fd, DRM_IOCTL_SET_MASTER, 0) < 0)
		return -1;
	s->kms_master = 1;
	s->conn_id = conn_ids[0];
	s->crtc_id = crtc_ids[0];
	s->mode = modes[0];
	s->width = modes[0].hdisplay;
	s->height = modes[0].vdisplay;

	memset(&s->saved_crtc, 0, sizeof(s->saved_crtc));
	s->saved_crtc.crtc_id = s->crtc_id;
	egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_GETCRTC, &s->saved_crtc);

	for (i = 0; i < 2; i++) {
		struct drm_mode_create_dumb creq;
		struct drm_mode_map_dumb mreq;
		struct drm_mode_fb_cmd fbreq;

		memset(&creq, 0, sizeof(creq));
		creq.width = s->width;
		creq.height = s->height;
		creq.bpp = 32;
		if (egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq) < 0)
			return -1;

		memset(&fbreq, 0, sizeof(fbreq));
		fbreq.width = s->width;
		fbreq.height = s->height;
		fbreq.pitch = creq.pitch;
		fbreq.bpp = 32;
		fbreq.depth = 24;
		fbreq.handle = creq.handle;
		if (egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_ADDFB, &fbreq) < 0)
			return -1;

		memset(&mreq, 0, sizeof(mreq));
		mreq.handle = creq.handle;
		if (egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) < 0)
			return -1;

		s->kms_fbs[i].handle = creq.handle;
		s->kms_fbs[i].fb_id = fbreq.fb_id;
		s->kms_fbs[i].stride = creq.pitch;
		s->kms_fbs[i].size = creq.size;
		s->kms_fbs[i].map = mmap(NULL, (size_t)creq.size,
					 PROT_READ | PROT_WRITE, MAP_SHARED,
					 d->drm_fd, (off_t)mreq.offset);
		if (s->kms_fbs[i].map == MAP_FAILED) {
			s->kms_fbs[i].map = NULL;
			return -1;
		}
	}

	struct drm_mode_crtc setc;

	memset(&setc, 0, sizeof(setc));
	setc.crtc_id = s->crtc_id;
	setc.fb_id = s->kms_fbs[0].fb_id;
	setc.set_connectors_ptr = (uintptr_t)&s->conn_id;
	setc.count_connectors = 1;
	setc.mode = s->mode;
	setc.mode_valid = 1;
	egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_SETCRTC, &setc);
	s->kms_back = 1;
	return 0;
}

static void destroy_x11_image(struct vita_egl_display *d, struct vita_egl_surface *s)
{
#ifndef VITA_GL_NO_X11_DLOPEN
	if (s->use_shm) {
		if (d && d->x11_dpy && g_x11.XShmDetach) {
			g_x11.XShmDetach(d->x11_dpy, &s->shminfo);
			if (g_x11.XSync)
				g_x11.XSync(d->x11_dpy, 0);
		}
		if (s->ximg) {
			s->ximg->data = NULL;
			if (s->ximg->f.destroy_image)
				s->ximg->f.destroy_image(s->ximg);
			s->ximg = NULL;
		}
		if (s->shminfo.shmaddr && s->shminfo.shmaddr != (char *)-1)
			shmdt(s->shminfo.shmaddr);
		memset(&s->shminfo, 0, sizeof(s->shminfo));
		s->ximg_buf = NULL;
		s->use_shm = 0;
		return;
	}
#else
	(void)d;
#endif
	if (s->ximg) {
		s->ximg->data = NULL;
		if (s->ximg->f.destroy_image)
			s->ximg->f.destroy_image(s->ximg);
		s->ximg = NULL;
	}
	free(s->ximg_buf);
	s->ximg_buf = NULL;
}

static int present_read_full(int fd, void *buf, size_t len)
{
	uint8_t *p = (uint8_t *)buf;
	size_t got = 0;

	while (got < len) {
		ssize_t r = recv(fd, p + got, len - got, 0);

		if (r < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (r == 0)
			return -1;
		got += (size_t)r;
	}
	return 0;
}

static int present_send_full(int fd, const void *buf, size_t len)
{
	const uint8_t *p = (const uint8_t *)buf;
	size_t sent = 0;

	while (sent < len) {
		ssize_t w = send(fd, p + sent, len - sent, MSG_NOSIGNAL);

		if (w < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (w == 0)
			return -1;
		sent += (size_t)w;
	}
	return 0;
}

static void present_disconnect(struct vita_egl_surface *s)
{
	if (s->present_fd >= 0) {
		close(s->present_fd);
		s->present_fd = -1;
	}
	s->present_inflight = 0;
}

static int present_connect(struct vita_egl_surface *s)
{
	struct sockaddr_un sa;
	int fd;

	if (s->present_fd >= 0)
		return 0;
	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		return -1;
	fcntl(fd, F_SETFD, FD_CLOEXEC);
	memset(&sa, 0, sizeof(sa));
	sa.sun_family = AF_UNIX;
	snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", VITA_X11_PRESENT_SOCK);
	if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
		close(fd);
		return -1;
	}
	s->present_fd = fd;
	return 0;
}

static int present_drain_reply(struct vita_egl_surface *s,
			       uint32_t *win_w, uint32_t *win_h)
{
	static int g_x11_diag_logged;
	struct vita_x11_rep rep;

	if (!s->present_inflight)
		return 0;
	s->present_inflight = 0;
	if (s->present_fd < 0 || present_read_full(s->present_fd, &rep, sizeof(rep)) < 0) {
		present_disconnect(s);
		return -1;
	}
	if (win_w && rep.win_w > 0U)
		*win_w = rep.win_w;
	if (win_h && rep.win_h > 0U)
		*win_h = rep.win_h;
	s->present_frames++;
	if ((s->present_frames == 2U && !g_x11_diag_logged) ||
	    (rep.status != 0U && !g_x11_present_logged)) {
		if (s->present_frames == 2U)
			g_x11_diag_logged = 1;
		if (rep.status != 0U)
			g_x11_present_logged = 1;
		fprintf(stderr,
			"[vita-egl] PRIME diag: status=%u win=%ux%u dst=(%u,%u) is_scr=%u src_px=0x%08x dst_px=0x%08x\n",
			rep.status, rep.win_w, rep.win_h,
			rep.dbg_xy & 0x7FFFU, (rep.dbg_xy >> 16) & 0x7FFFU,
			(rep.dbg_xy >> 31) & 1U,
			s->inflight_src_px, rep.dbg_px);
	}
	if (rep.status == 0U) {
		s->present_soft_fails = 0;
	} else {
		if (rep.status == (uint32_t)-1 || rep.status >= 1000U ||
		    ++s->present_soft_fails >= 15) {
			g_x11_present_mode = 2;
			present_disconnect(s);
			return -1;
		}
	}
	return 0;
}

static int present_register_bo(struct vita_egl_surface *s, int drm_fd,
			       uint32_t buf_id, uint32_t handle,
			       uint32_t w, uint32_t h, uint32_t stride,
			       uint32_t fmt)
{
	struct vita_drm_prime_handle pexp;
	struct vita_x11_req req;
	struct vita_x11_rep rep;
	struct msghdr msg;
	struct iovec iov;
	char cbuf[CMSG_SPACE(sizeof(int))];
	struct cmsghdr *cmsg;

	if (s->present_fd < 0 || !handle)
		return -1;

	memset(&pexp, 0, sizeof(pexp));
	pexp.handle = handle;
	pexp.flags = DRM_CLOEXEC | DRM_RDWR;
	if (egl_xioctl(drm_fd, VITA_DRM_IOCTL_PRIME_HANDLE_TO_FD, &pexp) < 0 ||
	    pexp.fd < 0) {
		if (!g_x11_present_logged) {
			g_x11_present_logged = 1;
			fprintf(stderr,
				"[vita-egl] PRIME_HANDLE_TO_FD failed (errno=%d)\n",
				errno);
		}
		return -1;
	}

	memset(&req, 0, sizeof(req));
	req.op = VITA_X11_OP_REGISTER;
	req.win_id = (uint32_t)s->x11_win;
	req.buf_id = buf_id;
	req.width = w;
	req.height = h;
	req.stride = stride;
	req.fmt = fmt;
	req.seq = ++s->present_seq;

	memset(&msg, 0, sizeof(msg));
	memset(cbuf, 0, sizeof(cbuf));
	iov.iov_base = &req;
	iov.iov_len = sizeof(req);
	msg.msg_iov = &iov;
	msg.msg_iovlen = 1;
	msg.msg_control = cbuf;
	msg.msg_controllen = sizeof(cbuf);
	cmsg = CMSG_FIRSTHDR(&msg);
	cmsg->cmsg_level = SOL_SOCKET;
	cmsg->cmsg_type = SCM_RIGHTS;
	cmsg->cmsg_len = CMSG_LEN(sizeof(int));
	memcpy(CMSG_DATA(cmsg), &pexp.fd, sizeof(int));

	if (sendmsg(s->present_fd, &msg, MSG_NOSIGNAL) != (ssize_t)sizeof(req)) {
		if (!g_x11_present_logged) {
			g_x11_present_logged = 1;
			fprintf(stderr,
				"[vita-egl] present sendmsg failed (errno=%d)\n",
				errno);
		}
		close(pexp.fd);
		present_disconnect(s);
		return -1;
	}
	close(pexp.fd);

	if (present_read_full(s->present_fd, &rep, sizeof(rep)) < 0 ||
	    rep.status != 0U) {
		if (!g_x11_present_logged) {
			g_x11_present_logged = 1;
			fprintf(stderr,
				"[vita-egl] present REGISTER failed (status=%u errno=%d)\n",
				rep.status, errno);
		}
		present_disconnect(s);
		return -1;
	}
	return 0;
}

static void free_x11_render_bos(int drm_fd, struct vita_egl_surface *s)
{
	int i;

	if (s->x11_bo_handles[0] || s->x11_bo_handles[1]) {
		for (i = 0; i < 2; i++) {
			free_render_bo(drm_fd, &s->x11_bo_handles[i],
				       &s->x11_bo_sizes[i], &s->x11_bo_maps[i]);
			s->x11_bo_strides[i] = 0U;
		}
		s->bo_handle = 0U;
		s->bo_stride = 0U;
		s->bo_size = 0ULL;
		s->bo_map = NULL;
	} else {
		free_render_bo(drm_fd, &s->bo_handle, &s->bo_size, &s->bo_map);
		s->bo_stride = 0U;
	}
}

static int ensure_x11_buffers(struct vita_egl_display *d, struct vita_egl_surface *s,
			      uint32_t w, uint32_t h)
{
	int scr;

	if (w < 32U) w = 32U;
	if (h < 32U) h = 32U;
	if (s->present_fd >= 0 && s->x11_bo_handles[0] && s->x11_bo_handles[1] &&
	    s->width == w && s->height == h)
		return 0;
	if (s->present_fd < 0 && s->bo_handle && s->width == w && s->height == h &&
	    s->ximg)
		return 0;

	if (s->present_inflight)
		present_drain_reply(s, NULL, NULL);

	free_x11_render_bos(d->drm_fd, s);
	destroy_x11_image(d, s);

	if (present_connect(s) == 0) {
		int ok = 1, i;

		for (i = 0; i < 2; i++) {
			if (alloc_render_bo(d->drm_fd, w, h,
					    &s->x11_bo_handles[i],
					    &s->x11_bo_strides[i],
					    &s->x11_bo_sizes[i],
					    &s->x11_bo_maps[i]) < 0 ||
			    present_register_bo(s, d->drm_fd, (uint32_t)i,
						s->x11_bo_handles[i], w, h,
						s->x11_bo_strides[i],
						VITA_PTLA_FMT_ARGB8888) < 0) {
				ok = 0;
				break;
			}
		}
		if (ok) {
			s->x11_cur_buf = 0;
			s->present_soft_fails = 0;
			s->present_frames = 0U;
			s->inflight_src_px = 0U;
			s->bo_handle = s->x11_bo_handles[0];
			s->bo_stride = s->x11_bo_strides[0];
			s->bo_size = s->x11_bo_sizes[0];
			s->bo_map = s->x11_bo_maps[0];
			s->width = w;
			s->height = h;
			g_x11_present_mode = 1;
			return 0;
		}
		present_disconnect(s);
		free_x11_render_bos(d->drm_fd, s);
	} else if (!g_x11_present_logged) {
		g_x11_present_logged = 1;
		fprintf(stderr,
			"[vita-egl] present connect(%s) failed (errno=%d)\n",
			VITA_X11_PRESENT_SOCK, errno);
	}
	g_x11_present_mode = 2;

	if (alloc_render_bo(d->drm_fd, w, h, &s->bo_handle, &s->bo_stride,
			    &s->bo_size, &s->bo_map) < 0)
		return -1;

	scr = g_x11.XDefaultScreen(d->x11_dpy);

#ifndef VITA_GL_NO_X11_DLOPEN
	if (g_x11.has_shm && g_x11.XShmQueryExtension(d->x11_dpy)) {
		VitaXImage *shm_img;

		memset(&s->shminfo, 0, sizeof(s->shminfo));
		s->shminfo.shmid = -1;
		shm_img = g_x11.XShmCreateImage(
			d->x11_dpy,
			g_x11.XDefaultVisual(d->x11_dpy, scr),
			(unsigned int)g_x11.XDefaultDepth(d->x11_dpy, scr),
			2 /* ZPixmap */, NULL, &s->shminfo, w, h);
		if (shm_img) {
			size_t bytes = (size_t)shm_img->bytes_per_line * shm_img->height;

			s->shminfo.shmid = shmget(IPC_PRIVATE, bytes, IPC_CREAT | 0600);
			if (s->shminfo.shmid >= 0) {
				s->shminfo.shmaddr = (char *)shmat(s->shminfo.shmid, NULL, 0);
				if (s->shminfo.shmaddr != (char *)-1) {
					shm_img->data = s->shminfo.shmaddr;
					s->shminfo.readOnly = 0;
					if (g_x11.XShmAttach(d->x11_dpy, &s->shminfo)) {
						g_x11.XSync(d->x11_dpy, 0);
						shmctl(s->shminfo.shmid, IPC_RMID, NULL);
						s->ximg = shm_img;
						s->ximg_buf = (uint32_t *)s->shminfo.shmaddr;
						s->use_shm = 1;
						s->width = w;
						s->height = h;
						return 0;
					}
					shmdt(s->shminfo.shmaddr);
				}
				shmctl(s->shminfo.shmid, IPC_RMID, NULL);
			}
			shm_img->data = NULL;
			if (shm_img->f.destroy_image)
				shm_img->f.destroy_image(shm_img);
		}
		memset(&s->shminfo, 0, sizeof(s->shminfo));
	}
#endif

	s->ximg_buf = malloc((size_t)w * h * 4U);
	if (!s->ximg_buf)
		return -1;

	s->ximg = g_x11.XCreateImage(d->x11_dpy,
				     g_x11.XDefaultVisual(d->x11_dpy, scr),
				     (unsigned int)g_x11.XDefaultDepth(d->x11_dpy, scr),
				     2 /* ZPixmap */, 0, (char *)s->ximg_buf,
				     w, h, 32, (int)(w * 4U));
	if (!s->ximg)
		return -1;

	s->width = w;
	s->height = h;
	return 0;
}

VITA_GL_EXPORT EGLSurface eglCreateWindowSurface(EGLDisplay dpy, EGLConfig config,
						 EGLNativeWindowType win,
						 const EGLint *attrib_list)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;
	struct vita_egl_surface *s;

	(void)config;
	(void)attrib_list;
	if (!d) {
		g_egl_err = EGL_BAD_DISPLAY;
		return EGL_NO_SURFACE;
	}

	s = calloc(1, sizeof(*s));
	if (!s) {
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_SURFACE;
	}
	s->present_fd = -1;
	s->dpy = d;
	s->fmt = VITA_PTLA_FMT_ARGB8888;
	s->present_fd = -1;

	if (d->plat == VITA_PLAT_GBM ||
	    (d->plat != VITA_PLAT_X11 && win > 0x10000UL &&
	     *(const uint32_t *)(uintptr_t)win == VITA_GBM_SURF_MAGIC)) {
		struct gbm_surface *gs = (struct gbm_surface *)(uintptr_t)win;

		if (!gs || gs->magic != VITA_GBM_SURF_MAGIC) {
			free(s);
			g_egl_err = EGL_BAD_NATIVE_WINDOW;
			return EGL_NO_SURFACE;
		}
		s->kind = VITA_SURF_GBM;
		s->gbm_surf = gs;
		s->width = gs->width;
		s->height = gs->height;
		return (EGLSurface)s;
	}

	if (d->plat == VITA_PLAT_X11) {
		X11Window root = 0;
		int x = 0, y = 0;
		unsigned int w = 960, h = 544, bw = 0, depth = 24;

		s->kind = VITA_SURF_X11;
		s->x11_win = (X11Window)win;
		g_x11.XGetGeometry(d->x11_dpy, s->x11_win, &root, &x, &y,
				   &w, &h, &bw, &depth);
		if (ensure_x11_buffers(d, s, w, h) < 0) {
			free(s);
			g_egl_err = EGL_BAD_ALLOC;
			return EGL_NO_SURFACE;
		}
		return (EGLSurface)s;
	}

	/* Standalone KMS scanout surface (falls back to 960x544 Pbuffer if master busy) */
	s->kind = VITA_SURF_KMS;
	if (setup_standalone_kms(d, s) < 0) {
		s->kind = VITA_SURF_PBUFFER;
		s->width = 960U;
		s->height = 544U;
		if (alloc_render_bo(d->drm_fd, s->width, s->height,
				    &s->bo_handle, &s->bo_stride,
				    &s->bo_size, &s->bo_map) < 0) {
			free(s);
			g_egl_err = EGL_BAD_ALLOC;
			return EGL_NO_SURFACE;
		}
	}
	return (EGLSurface)s;
}

VITA_GL_EXPORT EGLSurface eglCreatePlatformWindowSurface(EGLDisplay dpy,
							 EGLConfig config,
							 void *native_window,
							 const EGLAttrib *attrib_list)
{
	uintptr_t win = 0;

	(void)attrib_list;
	if (native_window) {
		struct vita_egl_display *d = (struct vita_egl_display *)dpy;

		if (d && d->plat == VITA_PLAT_X11)
			win = *(const X11Window *)native_window;
		else
			win = (uintptr_t)native_window;
	}
	return eglCreateWindowSurface(dpy, config, (EGLNativeWindowType)win, NULL);
}

VITA_GL_EXPORT EGLSurface eglCreatePlatformWindowSurfaceEXT(EGLDisplay dpy,
							    EGLConfig config,
							    void *native_window,
							    const EGLint *attrib_list)
{
	(void)attrib_list;
	return eglCreatePlatformWindowSurface(dpy, config, native_window, NULL);
}

VITA_GL_EXPORT EGLSurface eglCreatePbufferSurface(EGLDisplay dpy, EGLConfig config,
						  const EGLint *attrib_list)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;
	struct vita_egl_surface *s;
	uint32_t w = 960U, h = 544U;
	int i;

	(void)config;
	if (!d) {
		g_egl_err = EGL_BAD_DISPLAY;
		return EGL_NO_SURFACE;
	}
	if (attrib_list) {
		for (i = 0; attrib_list[i] != EGL_NONE; i += 2) {
			if (attrib_list[i] == EGL_WIDTH && attrib_list[i + 1] > 0)
				w = (uint32_t)attrib_list[i + 1];
			else if (attrib_list[i] == EGL_HEIGHT && attrib_list[i + 1] > 0)
				h = (uint32_t)attrib_list[i + 1];
		}
	}
	if (w < 32U) w = 32U;
	if (h < 32U) h = 32U;

	s = calloc(1, sizeof(*s));
	if (!s) {
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_SURFACE;
	}
	s->present_fd = -1;
	s->dpy = d;
	s->kind = VITA_SURF_PBUFFER;
	s->width = w;
	s->height = h;
	s->fmt = VITA_PTLA_FMT_ARGB8888;
	if (alloc_render_bo(d->drm_fd, w, h, &s->bo_handle, &s->bo_stride,
			    &s->bo_size, &s->bo_map) < 0) {
		free(s);
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_SURFACE;
	}
	return (EGLSurface)s;
}

VITA_GL_EXPORT EGLBoolean eglDestroySurface(EGLDisplay dpy, EGLSurface surface)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;
	struct vita_egl_surface *s = (struct vita_egl_surface *)surface;
	int i;

	if (!d || !s)
		return EGL_FALSE;
	if (g_cur_surf == s)
		g_cur_surf = NULL;

	if (s->kind == VITA_SURF_KMS) {
		if (s->saved_crtc.mode_valid && s->saved_crtc.fb_id) {
			s->saved_crtc.set_connectors_ptr = (uintptr_t)&s->conn_id;
			s->saved_crtc.count_connectors = 1;
			egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_SETCRTC, &s->saved_crtc);
		}
		for (i = 0; i < 2; i++) {
			if (s->kms_fbs[i].map)
				munmap(s->kms_fbs[i].map, (size_t)s->kms_fbs[i].size);
			if (s->kms_fbs[i].fb_id)
				egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_RMFB, &s->kms_fbs[i].fb_id);
			if (s->kms_fbs[i].handle) {
				struct drm_mode_destroy_dumb dr = { s->kms_fbs[i].handle };

				egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dr);
			}
		}
		if (s->kms_master)
			egl_xioctl(d->drm_fd, DRM_IOCTL_DROP_MASTER, 0);
	}

	present_disconnect(s);
	destroy_x11_image(d, s);
	free_x11_render_bos(d->drm_fd, s);
	free(s);
	return EGL_TRUE;
}

VITA_GL_EXPORT EGLBoolean eglQuerySurface(EGLDisplay dpy, EGLSurface surface,
					  EGLint attribute, EGLint *value)
{
	struct vita_egl_surface *s = (struct vita_egl_surface *)surface;

	(void)dpy;
	if (!s || !value)
		return EGL_FALSE;
	switch (attribute) {
	case EGL_WIDTH:         *value = (EGLint)s->width; break;
	case EGL_HEIGHT:        *value = (EGLint)s->height; break;
	case EGL_RENDER_BUFFER: *value = EGL_BACK_BUFFER; break;
	default:                *value = 0; break;
	}
	return EGL_TRUE;
}

VITA_GL_EXPORT EGLContext eglCreateContext(EGLDisplay dpy, EGLConfig config,
					   EGLContext share_context,
					   const EGLint *attrib_list)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;
	struct vita_egl_ctx_wrap *cw;

	(void)config;
	(void)share_context;
	(void)attrib_list;
	if (!d) {
		g_egl_err = EGL_BAD_DISPLAY;
		return EGL_NO_CONTEXT;
	}
	cw = calloc(1, sizeof(*cw));
	if (!cw) {
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_CONTEXT;
	}
	cw->dpy = d;
	cw->gl = vita_gl_ctx_create(d->drm_fd);
	if (!cw->gl) {
		free(cw);
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_CONTEXT;
	}
	if (g_active_ctx_count++ == 0)
		boost_gpu_clock(d->drm_fd);
	return (EGLContext)cw;
}

VITA_GL_EXPORT EGLBoolean eglDestroyContext(EGLDisplay dpy, EGLContext ctx)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;
	struct vita_egl_ctx_wrap *cw = (struct vita_egl_ctx_wrap *)ctx;

	if (!d || !cw)
		return EGL_FALSE;
	if (g_cur_ctx == cw)
		g_cur_ctx = NULL;
	vita_gl_ctx_destroy(cw->gl);
	free(cw);
	if (--g_active_ctx_count <= 0) {
		g_active_ctx_count = 0;
		restore_gpu_clock(d->drm_fd);
	}
	return EGL_TRUE;
}

VITA_GL_EXPORT EGLBoolean eglMakeCurrent(EGLDisplay dpy, EGLSurface draw,
					 EGLSurface read, EGLContext ctx)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;
	struct vita_egl_surface *s = (struct vita_egl_surface *)draw;
	struct vita_egl_ctx_wrap *cw = (struct vita_egl_ctx_wrap *)ctx;

	(void)read;
	g_cur_dpy = d;
	g_cur_surf = s;
	g_cur_ctx = cw;
	if (cw)
		bind_surface_to_gl(cw, s);
	else
		vita_gl_ctx_make_current(NULL, -1, 0U, 0U, 0U, 0U, 0U, NULL);
	return EGL_TRUE;
}

VITA_GL_EXPORT EGLBoolean eglQueryContext(EGLDisplay dpy, EGLContext ctx,
					  EGLint attribute, EGLint *value)
{
	(void)dpy;
	if (!ctx || !value)
		return EGL_FALSE;
	switch (attribute) {
	case EGL_CONFIG_ID:              *value = 1; break;
	case 0x3097 /* CLIENT_TYPE */:   *value = (EGLint)g_bound_api; break;
	case 0x3098 /* CLIENT_VER */:    *value = 2; break;
	case EGL_RENDER_BUFFER:          *value = EGL_BACK_BUFFER; break;
	default:                         *value = 0; break;
	}
	return EGL_TRUE;
}

VITA_GL_EXPORT EGLContext eglGetCurrentContext(void)
{
	return (EGLContext)g_cur_ctx;
}

VITA_GL_EXPORT EGLSurface eglGetCurrentSurface(EGLint readdraw)
{
	(void)readdraw;
	return (EGLSurface)g_cur_surf;
}

VITA_GL_EXPORT EGLDisplay eglGetCurrentDisplay(void)
{
	return (EGLDisplay)g_cur_dpy;
}

VITA_GL_EXPORT EGLBoolean eglSwapInterval(EGLDisplay dpy, EGLint interval)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;

	if (!d)
		return EGL_FALSE;
	d->swap_interval = (interval > 0) ? 1 : 0;
	return EGL_TRUE;
}

static void copy_cdram_to_ximg(uint32_t *dst, uint32_t dst_stride_px,
			       const uint8_t *src, uint32_t src_stride,
			       uint32_t w, uint32_t h)
{
	uint32_t y, x;

	for (y = 0; y < h; y++) {
		const uint32_t *srow = (const uint32_t *)(src + (size_t)y * src_stride);
		uint32_t *drow = dst + (size_t)y * dst_stride_px;

		x = 0U;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
		for (; x + 16U <= w; x += 16U) {
			uint32x4_t v0 = vld1q_u32(srow + x + 0U);
			uint32x4_t v1 = vld1q_u32(srow + x + 4U);
			uint32x4_t v2 = vld1q_u32(srow + x + 8U);
			uint32x4_t v3 = vld1q_u32(srow + x + 12U);

			vst1q_u32(drow + x + 0U, v0);
			vst1q_u32(drow + x + 4U, v1);
			vst1q_u32(drow + x + 8U, v2);
			vst1q_u32(drow + x + 12U, v3);
		}
		for (; x + 4U <= w; x += 4U)
			vst1q_u32(drow + x, vld1q_u32(srow + x));
#endif
		for (; x < w; x++)
			drow[x] = srow[x];
	}
}

VITA_GL_EXPORT EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surface)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;
	struct vita_egl_surface *s = (struct vita_egl_surface *)surface;

	if (!d || !s)
		return EGL_FALSE;

	if (g_cur_ctx && g_cur_ctx->gl)
		vita_gl_ctx_flush(g_cur_ctx->gl);

	if (s->kind == VITA_SURF_GBM && s->gbm_surf) {
		struct gbm_surface *gs = s->gbm_surf;
		struct gbm_bo *next_bo;
		uint32_t fmt;

		gs->front_idx = gs->back_idx;
		gs->has_front = 1;
		gs->back_idx = (gs->back_idx + 1) % VITA_GBM_SURF_BUFFERS;
		next_bo = gs->bos[gs->back_idx];
		fmt = (next_bo->bpp == 16U) ? VITA_PTLA_FMT_RGB565 : VITA_PTLA_FMT_ARGB8888;
		if (g_cur_ctx && g_cur_ctx->gl) {
			vita_gl_ctx_update_surface(g_cur_ctx->gl,
						   next_bo->handle.u32,
						   next_bo->stride, fmt,
						   next_bo->width, next_bo->height,
						   next_bo->map);
		}
		return EGL_TRUE;
	}

	if (s->kind == VITA_SURF_X11 && d->x11_dpy && g_x11.ready) {
		if (s->present_fd >= 0 && s->x11_bo_handles[0] && s->x11_bo_handles[1]) {
			uint32_t rep_w = s->width, rep_h = s->height;
			struct vita_x11_req req;

			if (s->present_inflight &&
			    present_drain_reply(s, &rep_w, &rep_h) < 0) {
				ensure_x11_buffers(d, s, s->width, s->height);
				if (g_cur_ctx && g_cur_ctx->gl) {
					vita_gl_ctx_update_surface(
						g_cur_ctx->gl, s->bo_handle,
						s->bo_stride,
						VITA_PTLA_FMT_ARGB8888,
						s->width, s->height, s->bo_map);
				}
				return EGL_TRUE;
			}

			s->inflight_src_px = 0U;
			if (s->bo_map && s->bo_stride >= 4U && s->width > 0U && s->height > 0U) {
				size_t off = (size_t)(s->height / 2U) * (size_t)s->bo_stride +
					     (size_t)(s->width / 2U) * 4U;
				if (off + 4U <= (size_t)s->bo_size)
					s->inflight_src_px = *(volatile uint32_t *)((const uint8_t *)s->bo_map + off);
			}

			memset(&req, 0, sizeof(req));
			req.op = VITA_X11_OP_PRESENT;
			req.win_id = (uint32_t)s->x11_win;
			req.buf_id = (uint32_t)s->x11_cur_buf;
			req.width = s->width;
			req.height = s->height;
			req.stride = s->bo_stride;
			req.fmt = VITA_PTLA_FMT_ARGB8888;
			req.seq = ++s->present_seq;

			if (present_send_full(s->present_fd, &req, sizeof(req)) < 0) {
				present_disconnect(s);
				ensure_x11_buffers(d, s, s->width, s->height);
			} else {
				s->present_inflight = 1;
				s->x11_cur_buf ^= 1;
				s->bo_handle = s->x11_bo_handles[s->x11_cur_buf];
				s->bo_stride = s->x11_bo_strides[s->x11_cur_buf];
				s->bo_size = s->x11_bo_sizes[s->x11_cur_buf];
				s->bo_map = s->x11_bo_maps[s->x11_cur_buf];
			}

			if (rep_w >= 32U && rep_h >= 32U &&
			    (rep_w != s->width || rep_h != s->height)) {
				ensure_x11_buffers(d, s, rep_w, rep_h);
			}
			if (g_cur_ctx && g_cur_ctx->gl && s->bo_handle) {
				vita_gl_ctx_update_surface(g_cur_ctx->gl,
							   s->bo_handle,
							   s->bo_stride,
							   VITA_PTLA_FMT_ARGB8888,
							   s->width, s->height,
							   s->bo_map);
			}
			return EGL_TRUE;
		}

		int scr = g_x11.XDefaultScreen(d->x11_dpy);
		X11Window root = 0;
		int wx = 0, wy = 0;
		unsigned int ww = s->width, wh = s->height, bw = 0, dep = 24;

		if (s->bo_map && s->ximg && s->ximg_buf) {
			uint32_t dst_stride_px = (s->ximg->bytes_per_line > 0) ?
						 ((uint32_t)s->ximg->bytes_per_line >> 2) :
						 s->width;
			struct drm_vita_ptla_readback rdb;

			memset(&rdb, 0, sizeof(rdb));
			rdb.dst_ptr = (uint64_t)(uintptr_t)s->ximg_buf;
			rdb.src_handle = s->bo_handle;
			rdb.src_offset = 0U;
			rdb.src_stride = s->bo_stride;
			rdb.dst_stride = dst_stride_px * 4U;
			rdb.fmt = VITA_PTLA_FMT_ARGB8888;
			rdb.sx = 0U;
			rdb.sy = 0U;
			rdb.width = s->width;
			rdb.height = s->height;

			/*
			 * Use SGX543 PTLA hardware DMA readback from CDRAM into
			 * coherent system DRAM / MIT-SHM, falling back to NEON
			 * CPU copy on older kernels.
			 */
			if (egl_xioctl(d->drm_fd, DRM_IOCTL_VITA_PTLA_READBACK, &rdb) < 0) {
				copy_cdram_to_ximg(s->ximg_buf, dst_stride_px,
						   (const uint8_t *)s->bo_map,
						   s->bo_stride, s->width, s->height);
			}
#ifndef VITA_GL_NO_X11_DLOPEN
			if (s->use_shm && g_x11.XShmPutImage) {
				g_x11.XShmPutImage(d->x11_dpy, s->x11_win,
						   g_x11.XDefaultGC(d->x11_dpy, scr),
						   s->ximg, 0, 0, 0, 0,
						   s->width, s->height, 0);
				g_x11.XSync(d->x11_dpy, 0);
			} else
#endif
			{
				g_x11.XPutImage(d->x11_dpy, s->x11_win,
						g_x11.XDefaultGC(d->x11_dpy, scr),
						s->ximg, 0, 0, 0, 0,
						s->width, s->height);
				g_x11.XFlush(d->x11_dpy);
			}
		}
		if (((++s->fallback_geom_tick & 15U) == 0U) &&
		    g_x11.XGetGeometry(d->x11_dpy, s->x11_win, &root, &wx, &wy,
				       &ww, &wh, &bw, &dep) &&
		    (ww != s->width || wh != s->height)) {
			if (ensure_x11_buffers(d, s, ww, wh) == 0 &&
			    g_cur_ctx && g_cur_ctx->gl) {
				vita_gl_ctx_update_surface(g_cur_ctx->gl,
							   s->bo_handle, s->bo_stride,
							   VITA_PTLA_FMT_ARGB8888,
							   s->width, s->height,
							   s->bo_map);
			}
		}
		return EGL_TRUE;
	}

	if (s->kind == VITA_SURF_KMS) {
		struct vita_kms_fb *front_fb = &s->kms_fbs[s->kms_back];

		if (d->swap_interval > 0) {
			struct drm_mode_crtc_page_flip flip;
			struct pollfd pfd;
			uint8_t ev[256];

			memset(&flip, 0, sizeof(flip));
			flip.crtc_id = s->crtc_id;
			flip.fb_id = front_fb->fb_id;
			flip.flags = DRM_MODE_PAGE_FLIP_EVENT;
			if (egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_PAGE_FLIP, &flip) == 0) {
				pfd.fd = d->drm_fd;
				pfd.events = POLLIN;
				if (poll(&pfd, 1, 500) > 0) {
					ssize_t nr = read(d->drm_fd, ev, sizeof(ev));

					(void)nr;
				}
			}
		} else {
			struct drm_mode_crtc setc;

			memset(&setc, 0, sizeof(setc));
			setc.crtc_id = s->crtc_id;
			setc.fb_id = front_fb->fb_id;
			setc.set_connectors_ptr = (uintptr_t)&s->conn_id;
			setc.count_connectors = 1;
			setc.mode = s->mode;
			setc.mode_valid = 1;
			egl_xioctl(d->drm_fd, DRM_IOCTL_MODE_SETCRTC, &setc);
		}
		s->kms_back ^= 1;
		if (g_cur_ctx && g_cur_ctx->gl) {
			struct vita_kms_fb *next = &s->kms_fbs[s->kms_back];

			vita_gl_ctx_update_surface(g_cur_ctx->gl,
						   next->handle, next->stride,
						   VITA_PTLA_FMT_ARGB8888,
						   s->width, s->height, next->map);
		}
		return EGL_TRUE;
	}

	return EGL_TRUE;
}

#define EGL_LINUX_DMA_BUF_EXT		0x3270
#define EGL_LINUX_DRM_FOURCC_EXT	0x3271
#define EGL_DMA_BUF_PLANE0_FD_EXT	0x3272
#define EGL_DMA_BUF_PLANE0_OFFSET_EXT	0x3273
#define EGL_DMA_BUF_PLANE0_PITCH_EXT	0x3274
#define EGL_NO_IMAGE_KHR		((void *)0)

VITA_GL_EXPORT void *eglCreateImageKHR(EGLDisplay dpy, EGLContext ctx,
				       EGLenum target, void *buffer,
				       const EGLint *attrib_list)
{
	struct vita_egl_display *d = (struct vita_egl_display *)dpy;
	uint32_t width = 0U, height = 0U, fourcc = GBM_FORMAT_ARGB8888;
	uint32_t pitch = 0U, offset = 0U;
	int fd = -1;
	const EGLint *p = attrib_list;
	struct drm_prime_handle pimp;
	struct drm_vita_gem_info ginfo;
	struct vita_egl_image *img;

	(void)ctx;
	(void)buffer;
	if (!d || d->drm_fd < 0 || target != EGL_LINUX_DMA_BUF_EXT) {
		g_egl_err = EGL_BAD_PARAMETER;
		return EGL_NO_IMAGE_KHR;
	}
	while (p && *p != EGL_NONE) {
		EGLint k = p[0];
		EGLint v = p[1];

		switch (k) {
		case EGL_WIDTH:                    width = (uint32_t)v; break;
		case EGL_HEIGHT:                   height = (uint32_t)v; break;
		case EGL_LINUX_DRM_FOURCC_EXT:     fourcc = (uint32_t)v; break;
		case EGL_DMA_BUF_PLANE0_FD_EXT:    fd = (int)v; break;
		case EGL_DMA_BUF_PLANE0_OFFSET_EXT: offset = (uint32_t)v; break;
		case EGL_DMA_BUF_PLANE0_PITCH_EXT: pitch = (uint32_t)v; break;
		default: break;
		}
		p += 2;
	}
	if (fd < 0 || width == 0U || height == 0U) {
		g_egl_err = EGL_BAD_PARAMETER;
		return EGL_NO_IMAGE_KHR;
	}
	memset(&pimp, 0, sizeof(pimp));
	pimp.fd = fd;
	if (egl_xioctl(d->drm_fd, DRM_IOCTL_PRIME_FD_TO_HANDLE, &pimp) < 0 ||
	    !pimp.handle) {
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_IMAGE_KHR;
	}
	memset(&ginfo, 0, sizeof(ginfo));
	ginfo.handle = pimp.handle;
	if (egl_xioctl(d->drm_fd, DRM_IOCTL_VITA_GEM_INFO, &ginfo) < 0 ||
	    !ginfo.sgx_va) {
		struct drm_gem_close cl = { pimp.handle, 0U };

		egl_xioctl(d->drm_fd, DRM_IOCTL_GEM_CLOSE, &cl);
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_IMAGE_KHR;
	}
	img = calloc(1, sizeof(*img));
	if (!img) {
		struct drm_gem_close cl = { pimp.handle, 0U };

		egl_xioctl(d->drm_fd, DRM_IOCTL_GEM_CLOSE, &cl);
		g_egl_err = EGL_BAD_ALLOC;
		return EGL_NO_IMAGE_KHR;
	}
	img->magic = VITA_EGL_IMAGE_MAGIC;
	img->drm_fd = d->drm_fd;
	img->gem_handle = pimp.handle;
	img->sgx_va = ginfo.sgx_va + offset;
	img->width = width;
	img->height = height;
	img->stride = pitch ? pitch : (width * 4U);
	img->offset = offset;
	img->owns_handle = 1;
	if (fourcc == GBM_FORMAT_RGB565)
		img->hw_fmt = VITA_PTLA_FMT_RGB565;
	else if (fourcc == GBM_FORMAT_ABGR8888 || fourcc == GBM_FORMAT_XBGR8888)
		img->hw_fmt = VITA_TEX_FMT_ABGR8888;
	else
		img->hw_fmt = VITA_PTLA_FMT_ARGB8888;
	return (void *)img;
}

VITA_GL_EXPORT EGLBoolean eglDestroyImageKHR(EGLDisplay dpy, void *image)
{
	struct vita_egl_image *img = (struct vita_egl_image *)image;

	(void)dpy;
	if (!img || img->magic != VITA_EGL_IMAGE_MAGIC)
		return EGL_FALSE;
	if (img->owns_handle && img->drm_fd >= 0 && img->gem_handle) {
		struct drm_gem_close cl = { img->gem_handle, 0U };

		egl_xioctl(img->drm_fd, DRM_IOCTL_GEM_CLOSE, &cl);
	}
	img->magic = 0U;
	free(img);
	return EGL_TRUE;
}

VITA_GL_EXPORT void *eglCreateImage(EGLDisplay dpy, EGLContext ctx,
				    EGLenum target, void *buffer,
				    const EGLAttrib *attrib_list)
{
	EGLint small_attrs[32];
	int i = 0;

	if (attrib_list) {
		while (attrib_list[i] != EGL_NONE && i < 30) {
			small_attrs[i] = (EGLint)attrib_list[i];
			small_attrs[i + 1] = (EGLint)attrib_list[i + 1];
			i += 2;
		}
	}
	small_attrs[i] = EGL_NONE;
	return eglCreateImageKHR(dpy, ctx, target, buffer, small_attrs);
}

VITA_GL_EXPORT EGLBoolean eglDestroyImage(EGLDisplay dpy, void *image)
{
	return eglDestroyImageKHR(dpy, image);
}

struct vita_egl_proc {
	const char *name;
	void *fn;
};

#define EPROC(sym) { #sym, (void *)(uintptr_t)sym }

static const struct vita_egl_proc g_egl_procs[] = {
	EPROC(eglBindAPI),
	EPROC(eglChooseConfig),
	EPROC(eglCreateContext),
	EPROC(eglCreateImage),
	EPROC(eglCreateImageKHR),
	EPROC(eglCreatePbufferSurface),
	EPROC(eglCreatePlatformWindowSurface),
	EPROC(eglCreatePlatformWindowSurfaceEXT),
	EPROC(eglCreateWindowSurface),
	EPROC(eglDestroyContext),
	EPROC(eglDestroyImage),
	EPROC(eglDestroyImageKHR),
	EPROC(eglDestroySurface),
	EPROC(eglGetConfigAttrib),
	EPROC(eglGetConfigs),
	EPROC(eglGetCurrentContext),
	EPROC(eglGetCurrentDisplay),
	EPROC(eglGetCurrentSurface),
	EPROC(eglGetDisplay),
	EPROC(eglGetError),
	EPROC(eglGetPlatformDisplay),
	EPROC(eglGetPlatformDisplayEXT),
	EPROC(eglInitialize),
	EPROC(eglMakeCurrent),
	EPROC(eglQueryAPI),
	EPROC(eglQueryContext),
	EPROC(eglQueryString),
	EPROC(eglQuerySurface),
	EPROC(eglReleaseThread),
	EPROC(eglSwapBuffers),
	EPROC(eglSwapInterval),
	EPROC(eglTerminate),
	EPROC(eglWaitClient),
	EPROC(eglWaitGL),
	EPROC(eglWaitNative),
};

VITA_GL_EXPORT __eglMustCastToProperFunctionPointerType
eglGetProcAddress(const char *procname)
{
	size_t i;
	void *fn;

	if (!procname)
		return NULL;
	for (i = 0; i < sizeof(g_egl_procs) / sizeof(g_egl_procs[0]); i++) {
		if (strcmp(g_egl_procs[i].name, procname) == 0)
			return (__eglMustCastToProperFunctionPointerType)(uintptr_t)g_egl_procs[i].fn;
	}
	fn = vita_gl_get_proc_address(procname);
	return (__eglMustCastToProperFunctionPointerType)(uintptr_t)fn;
}
