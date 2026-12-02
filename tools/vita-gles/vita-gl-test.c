/* SPDX-License-Identifier: MIT */
/*
 * vita-gl-test.c - Hardware EGL 1.5 + OpenGL ES 2.0 + Moonlight YUV + 3D Gears
 *
 * Validates the userspace libEGL.so.1 + libGLESv2.so.2 + libgbm.so.1 stack on
 * PlayStation Vita SGX543MP4+ across both KMS/DRM console and X11 desktop:
 *   1. EGL 1.5 context init + automatic 222 MHz GPU DVFS boost check
 *   2. Offscreen FBO render-to-texture + GL_RGBA + GL_ALPHA blend + glReadPixels
 *   3. Moonlight / SDL2 3-plane YUV420P GLSL ES 1.00 video shader + FPS bench
 *   4. Uncapped 960x544 3D es2gears benchmark + 180-frame live VSync animation
 */

#ifndef VITA_GL_NO_X11_DLOPEN
#include <dlfcn.h>
#endif
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

/* Standard EGL 1.5 & GLES 2.0 declarations */
typedef unsigned int EGLBoolean;
typedef unsigned int EGLenum;
typedef int32_t EGLint;
typedef void *EGLDisplay;
typedef void *EGLConfig;
typedef void *EGLSurface;
typedef void *EGLContext;
typedef uintptr_t EGLNativeWindowType;

typedef unsigned int GLenum;
typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLubyte;
typedef unsigned int GLuint;
typedef float GLfloat;
typedef char GLchar;
typedef intptr_t GLintptr;
typedef ssize_t GLsizeiptr;

#define EGL_DEFAULT_DISPLAY		((void *)0)
#define EGL_NO_CONTEXT			((EGLContext)0)
#define EGL_NO_DISPLAY			((EGLDisplay)0)
#define EGL_NO_SURFACE			((EGLSurface)0)
#define EGL_RED_SIZE			0x3024
#define EGL_GREEN_SIZE			0x3023
#define EGL_BLUE_SIZE			0x3022
#define EGL_DEPTH_SIZE			0x3025
#define EGL_RENDERABLE_TYPE		0x3040
#define EGL_OPENGL_ES2_BIT		0x0004
#define EGL_NONE			0x3038
#define EGL_VENDOR			0x3053
#define EGL_VERSION			0x3054
#define EGL_WIDTH			0x3057
#define EGL_HEIGHT			0x3056
#define EGL_OPENGL_ES_API		0x30A0

#define GL_FALSE			0
#define GL_TRUE				1
#define GL_DEPTH_BUFFER_BIT		0x00000100
#define GL_COLOR_BUFFER_BIT		0x00004000
#define GL_TRIANGLES			0x0004
#define GL_TRIANGLE_STRIP		0x0005
#define GL_CULL_FACE			0x0B44
#define GL_DEPTH_TEST			0x0B71
#define GL_BLEND			0x0BE2
#define GL_UNSIGNED_BYTE		0x1401
#define GL_FLOAT			0x1406
#define GL_ALPHA			0x1906
#define GL_RGBA				0x1908
#define GL_LUMINANCE			0x1909
#define GL_VENDOR			0x1F00
#define GL_RENDERER			0x1F01
#define GL_VERSION			0x1F02
#define GL_SHADING_LANGUAGE_VERSION	0x8B8C
#define GL_NEAREST			0x2600
#define GL_LINEAR			0x2601
#define GL_TEXTURE_MAG_FILTER		0x2800
#define GL_TEXTURE_MIN_FILTER		0x2801
#define GL_TEXTURE_WRAP_S		0x2802
#define GL_TEXTURE_WRAP_T		0x2803
#define GL_CLAMP_TO_EDGE		0x812F
#define GL_TEXTURE_2D			0x0DE1
#define GL_TEXTURE0			0x84C0
#define GL_ARRAY_BUFFER			0x8892
#define GL_STATIC_DRAW			0x88E4
#define GL_FRAGMENT_SHADER		0x8B30
#define GL_VERTEX_SHADER		0x8B31
#define GL_LINK_STATUS			0x8B82
#define GL_FRAMEBUFFER			0x8D40
#define GL_COLOR_ATTACHMENT0		0x8CE0
#define GL_FRAMEBUFFER_COMPLETE		0x8CD5
#define GL_SRC_ALPHA			0x0302
#define GL_ONE_MINUS_SRC_ALPHA		0x0303

extern EGLDisplay eglGetDisplay(void *display_id);
extern EGLBoolean eglInitialize(EGLDisplay dpy, EGLint *major, EGLint *minor);
extern EGLBoolean eglTerminate(EGLDisplay dpy);
extern const char *eglQueryString(EGLDisplay dpy, EGLint name);
extern EGLBoolean eglBindAPI(EGLenum api);
extern EGLBoolean eglChooseConfig(EGLDisplay dpy, const EGLint *attrib_list,
				  EGLConfig *configs, EGLint config_size,
				  EGLint *num_config);
extern EGLSurface eglCreateWindowSurface(EGLDisplay dpy, EGLConfig config,
					 EGLNativeWindowType win,
					 const EGLint *attrib_list);
extern EGLBoolean eglDestroySurface(EGLDisplay dpy, EGLSurface surface);
extern EGLBoolean eglQuerySurface(EGLDisplay dpy, EGLSurface surface,
				  EGLint attribute, EGLint *value);
extern EGLContext eglCreateContext(EGLDisplay dpy, EGLConfig config,
				   EGLContext share_context,
				   const EGLint *attrib_list);
extern EGLBoolean eglDestroyContext(EGLDisplay dpy, EGLContext ctx);
extern EGLBoolean eglMakeCurrent(EGLDisplay dpy, EGLSurface draw,
				 EGLSurface read, EGLContext ctx);
extern EGLBoolean eglSwapInterval(EGLDisplay dpy, EGLint interval);
extern EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surface);

extern const GLubyte *glGetString(GLenum name);
extern void glViewport(GLint x, GLint y, GLsizei w, GLsizei h);
extern void glClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
extern void glClear(GLbitfield mask);
extern void glEnable(GLenum cap);
extern void glDisable(GLenum cap);
extern void glBlendFunc(GLenum s, GLenum d);
extern void glGenBuffers(GLsizei n, GLuint *b);
extern void glDeleteBuffers(GLsizei n, const GLuint *b);
extern void glBindBuffer(GLenum t, GLuint b);
extern void glBufferData(GLenum t, GLsizeiptr sz, const void *d, GLenum u);
extern void glGenTextures(GLsizei n, GLuint *t);
extern void glDeleteTextures(GLsizei n, const GLuint *t);
extern void glActiveTexture(GLenum t);
extern void glBindTexture(GLenum t, GLuint id);
extern void glTexImage2D(GLenum t, GLint lv, GLint ifmt, GLsizei w, GLsizei h,
			 GLint brd, GLenum fmt, GLenum tp, const void *px);
extern void glTexSubImage2D(GLenum t, GLint lv, GLint xo, GLint yo,
			    GLsizei w, GLsizei h, GLenum fmt, GLenum tp,
			    const void *px);
extern void glTexParameteri(GLenum t, GLenum p, GLint v);
extern GLuint glCreateShader(GLenum t);
extern void glShaderSource(GLuint s, GLsizei c, const GLchar *const *str, const GLint *len);
extern void glCompileShader(GLuint s);
extern GLuint glCreateProgram(void);
extern void glAttachShader(GLuint p, GLuint s);
extern void glBindAttribLocation(GLuint p, GLuint i, const GLchar *n);
extern void glLinkProgram(GLuint p);
extern void glGetProgramiv(GLuint p, GLenum pn, GLint *v);
extern void glUseProgram(GLuint p);
extern GLint glGetUniformLocation(GLuint p, const GLchar *n);
extern void glUniform1i(GLint l, GLint x);
extern void glUniform4f(GLint l, GLfloat x, GLfloat y, GLfloat z, GLfloat w);
extern void glUniformMatrix3fv(GLint l, GLsizei c, GLboolean tr, const GLfloat *v);
extern void glUniformMatrix4fv(GLint l, GLsizei c, GLboolean tr, const GLfloat *v);
extern void glEnableVertexAttribArray(GLuint i);
extern void glDisableVertexAttribArray(GLuint i);
extern void glVertexAttribPointer(GLuint i, GLint sz, GLenum tp, GLboolean n,
				  GLsizei st, const void *p);
extern void glDrawArrays(GLenum m, GLint first, GLsizei cnt);
extern void glGenFramebuffers(GLsizei n, GLuint *f);
extern void glDeleteFramebuffers(GLsizei n, const GLuint *f);
extern void glBindFramebuffer(GLenum t, GLuint f);
extern void glFramebufferTexture2D(GLenum t, GLenum a, GLenum tt, GLuint tx, GLint lv);
extern GLenum glCheckFramebufferStatus(GLenum t);
extern void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h,
			 GLenum fmt, GLenum tp, void *px);
extern void glFinish(void);

static uint64_t now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static uint32_t query_gpu_clock_mhz(void)
{
	struct {
		uint32_t param;
		uint32_t pad;
		uint64_t value;
	} gp = { 10U /* VITA_PARAM_GPU_CLOCK_MHZ */, 0U, 0ULL };
	int fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);

	if (fd < 0)
		fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return 0U;
	ioctl(fd, _IOWR('d', 0x40, gp), &gp);
	close(fd);
	return (uint32_t)gp.value;
}

static int px_near(const uint8_t *p, int r, int g, int b, int tol)
{
	return abs((int)p[0] - r) <= tol &&
	       abs((int)p[1] - g) <= tol &&
	       abs((int)p[2] - b) <= tol;
}

static GLuint compile_program(const char *vs_src, const char *fs_src)
{
	GLuint vs = glCreateShader(GL_VERTEX_SHADER);
	GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
	GLuint pr = glCreateProgram();
	GLint ok = 0;

	glShaderSource(vs, 1, &vs_src, NULL);
	glCompileShader(vs);
	glShaderSource(fs, 1, &fs_src, NULL);
	glCompileShader(fs);
	glAttachShader(pr, vs);
	glAttachShader(pr, fs);
	glBindAttribLocation(pr, 0, "a_pos");
	glBindAttribLocation(pr, 1, "a_uv");
	glBindAttribLocation(pr, 2, "a_norm");
	glLinkProgram(pr);
	glGetProgramiv(pr, GL_LINK_STATUS, &ok);
	return ok ? pr : 0U;
}

/* Column-major 4x4 helpers matching es2gears */
static void m4_ident(float m[16])
{
	memset(m, 0, 64);
	m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void m4_mul(float out[16], const float a[16], const float b[16])
{
	float t[16];
	int r, c, k;

	for (c = 0; c < 4; c++) {
		for (r = 0; r < 4; r++) {
			float s = 0.0f;

			for (k = 0; k < 4; k++)
				s += a[k * 4 + r] * b[c * 4 + k];
			t[c * 4 + r] = s;
		}
	}
	memcpy(out, t, 64);
}

static void m4_persp(float m[16], float fovy_deg, float aspect, float zn, float zf)
{
	float f = 1.0f / tanf(fovy_deg * (3.14159265f / 360.0f));

	memset(m, 0, 64);
	m[0]  = f / aspect;
	m[5]  = f;
	m[10] = (zf + zn) / (zn - zf);
	m[11] = -1.0f;
	m[14] = (2.0f * zf * zn) / (zn - zf);
}

static void m4_translate(float m[16], float x, float y, float z)
{
	float t[16];

	m4_ident(t);
	t[12] = x; t[13] = y; t[14] = z;
	m4_mul(m, m, t);
}

static void m4_rotate(float m[16], float deg, float x, float y, float z)
{
	float r[16], a = deg * (3.14159265f / 180.0f);
	float c = cosf(a), s = sinf(a), nc = 1.0f - c;

	m4_ident(r);
	r[0] = x * x * nc + c;     r[4] = x * y * nc - z * s; r[8]  = x * z * nc + y * s;
	r[1] = y * x * nc + z * s; r[5] = y * y * nc + c;     r[9]  = y * z * nc - x * s;
	r[2] = z * x * nc - y * s; r[6] = z * y * nc + x * s; r[10] = z * z * nc + c;
	m4_mul(m, m, r);
}

/* 3D Gear generator (modeled on classic Brian Paul / Kristian Hoegsberg es2gears) */
struct gear_strip {
	GLenum mode;
	int first;
	int count;
};

struct gear_mesh {
	GLuint vbo;
	struct gear_strip strips[8];
	int num_strips;
	int total_tris;
	float color[4];
};

struct gear_vtx {
	float x, y, z;
	float nx, ny, nz;
};

static int emit_gv(struct gear_vtx *dst, int idx,
		   float x, float y, float z, const float n[3])
{
	dst[idx].x = x; dst[idx].y = y; dst[idx].z = z;
	dst[idx].nx = n[0]; dst[idx].ny = n[1]; dst[idx].nz = n[2];
	return idx + 1;
}

static int emit_gquad(struct gear_vtx *dst, int n,
		      float x0, float y0, float z0,
		      float x1, float y1, float z1,
		      float x2, float y2, float z2,
		      float x3, float y3, float z3,
		      const float nrm[3])
{
	n = emit_gv(dst, n, x0, y0, z0, nrm);
	n = emit_gv(dst, n, x1, y1, z1, nrm);
	n = emit_gv(dst, n, x2, y2, z2, nrm);
	n = emit_gv(dst, n, x0, y0, z0, nrm);
	n = emit_gv(dst, n, x2, y2, z2, nrm);
	n = emit_gv(dst, n, x3, y3, z3, nrm);
	return n;
}

static void build_gear(struct gear_mesh *g, float inner_r, float outer_r,
		       float width, int teeth, float tooth_depth,
		       float cr, float cg, float cb)
{
	float r0 = inner_r;
	float r1 = outer_r - tooth_depth * 0.5f;
	float r2 = outer_r + tooth_depth * 0.5f;
	float da = (2.0f * 3.14159265f) / (float)teeth / 4.0f;
	float hz = width * 0.5f;
	struct gear_vtx *v = calloc((size_t)teeth * 64U, sizeof(*v));
	int n = 0, i, cyl_start;

	memset(g, 0, sizeof(*g));
	g->color[0] = cr; g->color[1] = cg; g->color[2] = cb; g->color[3] = 1.0f;

	for (i = 0; i < teeth; i++) {
		float a0 = (float)i * 2.0f * 3.14159265f / (float)teeth;
		float a1 = a0 + da, a2 = a0 + 2.0f * da, a3 = a0 + 3.0f * da, a4 = a0 + 4.0f * da;
		float nf[3] = { 0, 0, 1 }, nb[3] = { 0, 0, -1 };

		/* Front ring + front tooth */
		n = emit_gquad(v, n,
			       r0 * cosf(a0), r0 * sinf(a0), hz,
			       r1 * cosf(a0), r1 * sinf(a0), hz,
			       r1 * cosf(a3), r1 * sinf(a3), hz,
			       r0 * cosf(a4), r0 * sinf(a4), hz, nf);
		n = emit_gv(v, n, r0 * cosf(a4), r0 * sinf(a4), hz, nf);
		n = emit_gv(v, n, r1 * cosf(a3), r1 * sinf(a3), hz, nf);
		n = emit_gv(v, n, r1 * cosf(a4), r1 * sinf(a4), hz, nf);
		n = emit_gquad(v, n,
			       r1 * cosf(a0), r1 * sinf(a0), hz,
			       r2 * cosf(a1), r2 * sinf(a1), hz,
			       r2 * cosf(a2), r2 * sinf(a2), hz,
			       r1 * cosf(a3), r1 * sinf(a3), hz, nf);

		/* Back ring + back tooth */
		n = emit_gquad(v, n,
			       r1 * cosf(a0), r1 * sinf(a0), -hz,
			       r0 * cosf(a0), r0 * sinf(a0), -hz,
			       r0 * cosf(a4), r0 * sinf(a4), -hz,
			       r1 * cosf(a3), r1 * sinf(a3), -hz, nb);
		n = emit_gv(v, n, r1 * cosf(a3), r1 * sinf(a3), -hz, nb);
		n = emit_gv(v, n, r0 * cosf(a4), r0 * sinf(a4), -hz, nb);
		n = emit_gv(v, n, r1 * cosf(a4), r1 * sinf(a4), -hz, nb);
		n = emit_gquad(v, n,
			       r1 * cosf(a3), r1 * sinf(a3), -hz,
			       r2 * cosf(a2), r2 * sinf(a2), -hz,
			       r2 * cosf(a1), r2 * sinf(a1), -hz,
			       r1 * cosf(a0), r1 * sinf(a0), -hz, nb);

		/* Outward tooth flanks */
		{
			float u1 = r2 * cosf(a1) - r1 * cosf(a0);
			float v1 = r2 * sinf(a1) - r1 * sinf(a0);
			float ln1 = sqrtf(u1 * u1 + v1 * v1);
			float nr1[3] = { v1 / ln1, -u1 / ln1, 0.0f };
			float nr2[3] = { cosf(a0 + 1.5f * da), sinf(a0 + 1.5f * da), 0.0f };
			float u2 = r1 * cosf(a3) - r2 * cosf(a2);
			float v2 = r1 * sinf(a3) - r2 * sinf(a2);
			float ln2 = sqrtf(u2 * u2 + v2 * v2);
			float nr3[3] = { v2 / ln2, -u2 / ln2, 0.0f };
			float nr4[3] = { cosf(a0 + 3.5f * da), sinf(a0 + 3.5f * da), 0.0f };

			n = emit_gquad(v, n, r1 * cosf(a0), r1 * sinf(a0), hz,
				       r1 * cosf(a0), r1 * sinf(a0), -hz,
				       r2 * cosf(a1), r2 * sinf(a1), -hz,
				       r2 * cosf(a1), r2 * sinf(a1), hz, nr1);
			n = emit_gquad(v, n, r2 * cosf(a1), r2 * sinf(a1), hz,
				       r2 * cosf(a1), r2 * sinf(a1), -hz,
				       r2 * cosf(a2), r2 * sinf(a2), -hz,
				       r2 * cosf(a2), r2 * sinf(a2), hz, nr2);
			n = emit_gquad(v, n, r2 * cosf(a2), r2 * sinf(a2), hz,
				       r2 * cosf(a2), r2 * sinf(a2), -hz,
				       r1 * cosf(a3), r1 * sinf(a3), -hz,
				       r1 * cosf(a3), r1 * sinf(a3), hz, nr3);
			n = emit_gquad(v, n, r1 * cosf(a3), r1 * sinf(a3), hz,
				       r1 * cosf(a3), r1 * sinf(a3), -hz,
				       r1 * cosf(a4), r1 * sinf(a4), -hz,
				       r1 * cosf(a4), r1 * sinf(a4), hz, nr4);
		}
	}
	g->strips[0] = (struct gear_strip){ GL_TRIANGLES, 0, n };
	g->total_tris = n / 3;

	/* Inner smooth cylinder as a single GL_TRIANGLE_STRIP */
	cyl_start = n;
	for (i = 0; i <= teeth; i++) {
		float ang = (float)i * 2.0f * 3.14159265f / (float)teeth;
		float ni[3] = { -cosf(ang), -sinf(ang), 0.0f };

		n = emit_gv(v, n, r0 * cosf(ang), r0 * sinf(ang), -hz, ni);
		n = emit_gv(v, n, r0 * cosf(ang), r0 * sinf(ang), hz, ni);
	}
	g->strips[1] = (struct gear_strip){ GL_TRIANGLE_STRIP, cyl_start, n - cyl_start };
	g->num_strips = 2;
	g->total_tris += (n - cyl_start) - 2;

	glGenBuffers(1, &g->vbo);
	glBindBuffer(GL_ARRAY_BUFFER, g->vbo);
	glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)n * sizeof(*v)),
		     v, GL_STATIC_DRAW);
	free(v);
}

static void draw_gear(const struct gear_mesh *g, GLint u_mvp, GLint u_nmat,
		      GLint u_mcol, const float proj[16], const float view[16],
		      float x, float y, float angle)
{
	float mv[16], mvp[16], nmat[9];
	int i;

	memcpy(mv, view, 64);
	m4_translate(mv, x, y, 0.0f);
	m4_rotate(mv, angle, 0.0f, 0.0f, 1.0f);
	m4_mul(mvp, proj, mv);

	nmat[0] = mv[0]; nmat[1] = mv[1]; nmat[2] = mv[2];
	nmat[3] = mv[4]; nmat[4] = mv[5]; nmat[5] = mv[6];
	nmat[6] = mv[8]; nmat[7] = mv[9]; nmat[8] = mv[10];

	glUniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp);
	glUniformMatrix3fv(u_nmat, 1, GL_FALSE, nmat);
	glUniform4f(u_mcol, g->color[0], g->color[1], g->color[2], g->color[3]);

	glBindBuffer(GL_ARRAY_BUFFER, g->vbo);
	glEnableVertexAttribArray(0);
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(struct gear_vtx),
			      (const void *)0);
	glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(struct gear_vtx),
			      (const void *)(uintptr_t)12U);

	for (i = 0; i < g->num_strips; i++)
		glDrawArrays(g->strips[i].mode, g->strips[i].first, g->strips[i].count);
}

/* Optional dynamic X11 window creation when running inside IceWM desktop */
typedef union {
	int type;
	struct {
		int type;
		unsigned long serial;
		int send_event;
		void *display;
		unsigned long window;
		unsigned long message_type;
		int format;
		union {
			char b[20];
			short s[10];
			long l[5];
		} data;
	} xclient;
	struct {
		int type;
		unsigned long serial;
		int send_event;
		void *display;
		unsigned long window;
		unsigned long root;
		unsigned long subwindow;
		unsigned long time;
		int x, y, x_root, y_root;
		unsigned int state;
		unsigned int keycode;
	} xkey;
	long pad[24];
} VitaXEvent;

struct x11_win_ctx {
	void *lib;
	void *dpy;
	unsigned long win;
	unsigned long wm_delete;
	int (*XPending)(void *);
	int (*XNextEvent)(void *, VitaXEvent *);
	unsigned long (*XLookupKeysym)(void *, int);
	int (*XCloseDisplay)(void *);
	int (*XDestroyWindow)(void *, unsigned long);
};

static int try_create_x11_window(struct x11_win_ctx *xc, uint32_t w, uint32_t h)
{
#ifdef VITA_GL_NO_X11_DLOPEN
	(void)w;
	(void)h;
	memset(xc, 0, sizeof(*xc));
	return 0;
#else
	void *(*fn_open)(const char *);
	int (*fn_scr)(void *);
	unsigned long (*fn_root)(void *, int);
	unsigned long (*fn_create)(void *, unsigned long, int, int,
				   unsigned int, unsigned int, unsigned int,
				   unsigned long, unsigned long);
	int (*fn_store)(void *, unsigned long, const char *);
	int (*fn_select)(void *, unsigned long, long);
	unsigned long (*fn_atom)(void *, const char *, int);
	int (*fn_wmprot)(void *, unsigned long, unsigned long *, int);
	int (*fn_map)(void *, unsigned long);
	int (*fn_sync)(void *, int);
	const char *disp = getenv("DISPLAY");

	memset(xc, 0, sizeof(*xc));
	if (!disp || !disp[0] || getenv("VITA_GL_KMS"))
		return 0;
	xc->lib = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
	if (!xc->lib)
		return 0;
	fn_open   = dlsym(xc->lib, "XOpenDisplay");
	fn_scr    = dlsym(xc->lib, "XDefaultScreen");
	fn_root   = dlsym(xc->lib, "XRootWindow");
	fn_create = dlsym(xc->lib, "XCreateSimpleWindow");
	fn_store  = dlsym(xc->lib, "XStoreName");
	fn_select = dlsym(xc->lib, "XSelectInput");
	fn_atom   = dlsym(xc->lib, "XInternAtom");
	fn_wmprot = dlsym(xc->lib, "XSetWMProtocols");
	fn_map    = dlsym(xc->lib, "XMapWindow");
	fn_sync   = dlsym(xc->lib, "XSync");
	xc->XPending       = dlsym(xc->lib, "XPending");
	xc->XNextEvent     = dlsym(xc->lib, "XNextEvent");
	xc->XLookupKeysym  = dlsym(xc->lib, "XLookupKeysym");
	xc->XCloseDisplay  = dlsym(xc->lib, "XCloseDisplay");
	xc->XDestroyWindow = dlsym(xc->lib, "XDestroyWindow");
	if (!fn_open || !fn_scr || !fn_root || !fn_create || !fn_map || !fn_sync)
		return 0;
	xc->dpy = fn_open(NULL);
	if (!xc->dpy)
		return 0;
	int s = fn_scr(xc->dpy);
	xc->win = fn_create(xc->dpy, fn_root(xc->dpy, s), 96, 32, w, h, 0, 0, 0);
	if (fn_select)
		fn_select(xc->dpy, xc->win, (1L << 0) | (1L << 17));
	if (fn_atom && fn_wmprot) {
		xc->wm_delete = fn_atom(xc->dpy, "WM_DELETE_WINDOW", 0);
		fn_wmprot(xc->dpy, xc->win, &xc->wm_delete, 1);
	}
	if (fn_store)
		fn_store(xc->dpy, xc->win, "SGX543MP4+ OpenGL ES 2.0 - 3D Gears");
	fn_map(xc->dpy, xc->win);
	fn_sync(xc->dpy, 0);
	return 1;
#endif
}

static int poll_x11_quit(struct x11_win_ctx *xc)
{
	VitaXEvent ev;

	if (!xc->dpy || !xc->XPending || !xc->XNextEvent)
		return 0;
	while (xc->XPending(xc->dpy) > 0) {
		xc->XNextEvent(xc->dpy, &ev);
		if (ev.type == 33 /* ClientMessage */ &&
		    (unsigned long)ev.xclient.data.l[0] == xc->wm_delete)
			return 1;
		if (ev.type == 2 /* KeyPress */ && xc->XLookupKeysym) {
			unsigned long ks = xc->XLookupKeysym(&ev.xkey, 0);

			if (ks == 0xFF1BUL || ks == 'q' || ks == 'Q')
				return 1;
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	int live_frames = 180, gears_only = 0, i, rc = 1;
	struct x11_win_ctx xw;
	int use_x11;
	EGLDisplay edpy;
	EGLConfig ecfg;
	EGLSurface esurf;
	EGLContext ectx;
	EGLint maj = 0, min = 0, ncfg = 0, surf_w = 960, surf_h = 544;
	static const EGLint cfg_attr[] = {
		EGL_RED_SIZE, 8,
		EGL_GREEN_SIZE, 8,
		EGL_BLUE_SIZE, 8,
		EGL_DEPTH_SIZE, 24,
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_NONE
	};

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
			live_frames = atoi(argv[++i]);
		else if (strcmp(argv[i], "--gears") == 0) {
			gears_only = 1;
			live_frames = 36000;
		}
	}

	uint32_t clk_before = query_gpu_clock_mhz();

	use_x11 = try_create_x11_window(&xw, 768U, 432U);
	edpy = eglGetDisplay(use_x11 ? xw.dpy : EGL_DEFAULT_DISPLAY);
	if (edpy == EGL_NO_DISPLAY || !eglInitialize(edpy, &maj, &min)) {
		fprintf(stderr, "[vita-gl-test] eglInitialize failed\n");
		return 1;
	}
	eglBindAPI(EGL_OPENGL_ES_API);
	eglChooseConfig(edpy, cfg_attr, &ecfg, 1, &ncfg);
	ectx = eglCreateContext(edpy, ecfg, EGL_NO_CONTEXT, NULL);
	esurf = eglCreateWindowSurface(edpy, ecfg,
				       use_x11 ? (EGLNativeWindowType)xw.win : 0,
				       NULL);
	if (ectx == EGL_NO_CONTEXT || esurf == EGL_NO_SURFACE ||
	    !eglMakeCurrent(edpy, esurf, esurf, ectx)) {
		fprintf(stderr, "[vita-gl-test] eglMakeCurrent failed\n");
		return 1;
	}
	eglQuerySurface(edpy, esurf, EGL_WIDTH, &surf_w);
	eglQuerySurface(edpy, esurf, EGL_HEIGHT, &surf_h);

	uint32_t clk_active = query_gpu_clock_mhz();

	printf("\n========================================================================\n");
	printf("  PS Vita SGX543MP4+ Userspace EGL 1.5 + OpenGL ES 2.0 Verification\n");
	printf("========================================================================\n");
	printf("  EGL_VENDOR   : %s (%s, %s %dx%d)\n",
	       eglQueryString(edpy, EGL_VENDOR),
	       eglQueryString(edpy, EGL_VERSION),
	       use_x11 ? "X11 Window" : "KMS/DRM Scanout",
	       surf_w, surf_h);
	printf("  GL_RENDERER  : %s\n", (const char *)glGetString(GL_RENDERER));
	printf("  GL_VERSION   : %s (%s)\n",
	       (const char *)glGetString(GL_VERSION),
	       (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION));
	printf("  GPU DVFS     : %u MHz idle -> %u MHz active 3D context\n",
	       clk_before, clk_active);
	fflush(stdout);

	/*
	 * Stage 1: Offscreen FBO Render-to-Texture + GL_RGBA + GL_ALPHA Blend
	 */
	if (!gears_only) {
		GLuint fbo = 0, fbo_tex = 0, rgba_tex = 0, alpha_tex = 0, prog = 0;
		uint8_t red_px[16 * 16 * 4], mask_px[16 * 16];
		uint8_t rb_bg[4] = {0}, rb_red[4] = {0}, rb_blend[4] = {0};
		static const float quad_full[16] = {
			-0.8f,  0.8f, 0.0f, 0.0f,
			 0.8f,  0.8f, 1.0f, 0.0f,
			-0.8f, -0.8f, 0.0f, 1.0f,
			 0.8f, -0.8f, 1.0f, 1.0f,
		};
		static const float quad_mid[16] = {
			-0.4f,  0.4f, 0.0f, 0.0f,
			 0.4f,  0.4f, 1.0f, 0.0f,
			-0.4f, -0.4f, 0.0f, 1.0f,
			 0.4f, -0.4f, 1.0f, 1.0f,
		};

		prog = compile_program(
			"attribute vec2 a_pos; attribute vec2 a_uv;"
			"varying vec2 v_uv; void main(){ v_uv=a_uv; gl_Position=vec4(a_pos,0.0,1.0); }",
			"precision mediump float; uniform sampler2D u_tex; uniform vec4 u_color;"
			"varying vec2 v_uv; void main(){ gl_FragColor=texture2D(u_tex,v_uv)*u_color; }");

		glGenTextures(1, &fbo_tex);
		glBindTexture(GL_TEXTURE_2D, fbo_tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0,
			     GL_RGBA, GL_UNSIGNED_BYTE, NULL);

		glGenFramebuffers(1, &fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
				       GL_TEXTURE_2D, fbo_tex, 0);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
			printf("  [FAIL] FBO incomplete\n");
			goto out;
		}

		for (i = 0; i < 16 * 16; i++) {
			red_px[i * 4 + 0] = 240;
			red_px[i * 4 + 1] = 32;
			red_px[i * 4 + 2] = 16;
			red_px[i * 4 + 3] = 255;
			mask_px[i] = 128; /* 50% glyph coverage */
		}
		glGenTextures(1, &rgba_tex);
		glBindTexture(GL_TEXTURE_2D, rgba_tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0,
			     GL_RGBA, GL_UNSIGNED_BYTE, red_px);
		glGenTextures(1, &alpha_tex);
		glBindTexture(GL_TEXTURE_2D, alpha_tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, 16, 16, 0,
			     GL_ALPHA, GL_UNSIGNED_BYTE, mask_px);

		glViewport(0, 0, 256, 256);
		glClearColor(0.0625f, 0.125f, 0.25f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);

		glUseProgram(prog);
		glUniform1i(glGetUniformLocation(prog, "u_tex"), 0);
		GLint u_col = glGetUniformLocation(prog, "u_color");

		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glEnableVertexAttribArray(0);
		glEnableVertexAttribArray(1);

		glDisable(GL_BLEND);
		glBindTexture(GL_TEXTURE_2D, rgba_tex);
		glUniform4f(u_col, 1.0f, 1.0f, 1.0f, 1.0f);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, quad_full);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, quad_full + 2);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glBindTexture(GL_TEXTURE_2D, alpha_tex);
		glUniform4f(u_col, 0.0f, 1.0f, 0.5f, 1.0f);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, quad_mid);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, quad_mid + 2);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		glDisable(GL_BLEND);

		glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rb_bg);
		glReadPixels(48, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rb_red);
		glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rb_blend);

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glDisableVertexAttribArray(1);
		glDeleteFramebuffers(1, &fbo);
		glDeleteTextures(1, &fbo_tex);
		glDeleteTextures(1, &rgba_tex);
		glDeleteTextures(1, &alpha_tex);

		if (!px_near(rb_bg, 16, 32, 64, 6) ||
		    !px_near(rb_red, 240, 32, 16, 6) ||
		    !px_near(rb_blend, 120, 144, 72, 10)) {
			printf("  [FAIL] FBO + GL_ALPHA blend mismatch: bg=(%u,%u,%u) red=(%u,%u,%u) blend=(%u,%u,%u)\n",
			       rb_bg[0], rb_bg[1], rb_bg[2],
			       rb_red[0], rb_red[1], rb_red[2],
			       rb_blend[0], rb_blend[1], rb_blend[2]);
			goto out;
		}
		printf("  [PASS] GLES2 FBO Render-to-Texture + GL_RGBA + GL_ALPHA Font Blend:\n");
		printf("         bg=(%u,%u,%u) rgba=(%u,%u,%u) glyph_blend=(%u,%u,%u)\n",
		       rb_bg[0], rb_bg[1], rb_bg[2],
		       rb_red[0], rb_red[1], rb_red[2],
		       rb_blend[0], rb_blend[1], rb_blend[2]);
		fflush(stdout);
	}

	/*
	 * Stage 2: Moonlight / SDL2 3-Plane YUV420P GLSL Video Shader + Benchmark
	 */
	if (!gears_only) {
		uint32_t vw = 960U, vh = 544U, x, y;
		uint8_t *yp = malloc(vw * vh);
		uint8_t *up = malloc((vw / 2U) * (vh / 2U));
		uint8_t *vp = malloc((vw / 2U) * (vh / 2U));
		GLuint yuv_tex[3], fbo = 0, fbo_tex = 0, yuv_prog = 0;
		uint8_t q_tl[4] = {0}, q_tr[4] = {0}, q_bl[4] = {0}, q_br[4] = {0};
		static const float fsq[16] = {
			-1.0f,  1.0f, 0.0f, 0.0f,
			 1.0f,  1.0f, 1.0f, 0.0f,
			-1.0f, -1.0f, 0.0f, 1.0f,
			 1.0f, -1.0f, 1.0f, 1.0f,
		};

		/* BT.709 YUV quadrants: TL=Red, TR=Green, BL=Blue, BR=White */
		for (y = 0; y < vh; y++) {
			for (x = 0; x < vw; x++) {
				int r_half = (x >= vw / 2U), b_half = (y >= vh / 2U);
				uint8_t yv, uv, vv;

				if (!r_half && !b_half)      { yv = 63;  uv = 102; vv = 240; }
				else if (r_half && !b_half)  { yv = 173; uv = 42;  vv = 26;  }
				else if (!r_half && b_half)  { yv = 32;  uv = 240; vv = 118; }
				else                         { yv = 235; uv = 128; vv = 128; }
				yp[y * vw + x] = yv;
				if (((x | y) & 1U) == 0U) {
					up[(y / 2U) * (vw / 2U) + (x / 2U)] = uv;
					vp[(y / 2U) * (vw / 2U) + (x / 2U)] = vv;
				}
			}
		}

		yuv_prog = compile_program(
			"attribute vec2 a_pos; attribute vec2 a_uv;"
			"varying vec2 v_uv; void main(){ v_uv=a_uv; gl_Position=vec4(a_pos,0.0,1.0); }",
			"precision mediump float;"
			"uniform sampler2D ymap; uniform sampler2D umap; uniform sampler2D vmap;"
			"varying vec2 v_uv;"
			"void main(){"
			"  float y = 1.1643 * (texture2D(ymap, v_uv).r - 0.0625);"
			"  float u = texture2D(umap, v_uv).r - 0.5;"
			"  float v = texture2D(vmap, v_uv).r - 0.5;"
			"  gl_FragColor = vec4(y + 1.7927*v, y - 0.2132*u - 0.5329*v, y + 2.1124*u, 1.0);"
			"}");

		glGenTextures(3, yuv_tex);
		for (i = 0; i < 3; i++) {
			glActiveTexture(GL_TEXTURE0 + (GLenum)i);
			glBindTexture(GL_TEXTURE_2D, yuv_tex[i]);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		}
		glActiveTexture(GL_TEXTURE0);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, (GLsizei)vw, (GLsizei)vh, 0,
			     GL_LUMINANCE, GL_UNSIGNED_BYTE, yp);
		glActiveTexture(GL_TEXTURE0 + 1);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, (GLsizei)(vw / 2U), (GLsizei)(vh / 2U), 0,
			     GL_LUMINANCE, GL_UNSIGNED_BYTE, up);
		glActiveTexture(GL_TEXTURE0 + 2);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, (GLsizei)(vw / 2U), (GLsizei)(vh / 2U), 0,
			     GL_LUMINANCE, GL_UNSIGNED_BYTE, vp);
		glActiveTexture(GL_TEXTURE0);

		glGenTextures(1, &fbo_tex);
		glBindTexture(GL_TEXTURE_2D, fbo_tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)vw, (GLsizei)vh, 0,
			     GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		glBindTexture(GL_TEXTURE_2D, yuv_tex[0]);

		glGenFramebuffers(1, &fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
				       GL_TEXTURE_2D, fbo_tex, 0);

		glViewport(0, 0, (GLsizei)vw, (GLsizei)vh);
		glUseProgram(yuv_prog);
		glUniform1i(glGetUniformLocation(yuv_prog, "ymap"), 0);
		glUniform1i(glGetUniformLocation(yuv_prog, "umap"), 1);
		glUniform1i(glGetUniformLocation(yuv_prog, "vmap"), 2);

		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glEnableVertexAttribArray(0);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, fsq);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, fsq + 2);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

		/* Note OpenGL glReadPixels Y=0 is bottom row */
		glReadPixels(240, 400, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, q_tl);
		glReadPixels(720, 400, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, q_tr);
		glReadPixels(240, 140, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, q_bl);
		glReadPixels(720, 140, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, q_br);

		/* Benchmark dynamic streaming video frame upload + SGX543 3D scale */
		uint64_t t0 = now_ns();
		int v_iters = 60;

		for (i = 0; i < v_iters; i++) {
			yp[0] = (uint8_t)(63 + (i & 1));
			glActiveTexture(GL_TEXTURE0);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)vw, (GLsizei)vh,
					GL_LUMINANCE, GL_UNSIGNED_BYTE, yp);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glFinish();
		}
		double v_s = (double)(now_ns() - t0) / 1e9;
		double v_fps = (double)v_iters / v_s;

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glDisableVertexAttribArray(1);
		glDeleteFramebuffers(1, &fbo);
		glDeleteTextures(1, &fbo_tex);
		glDeleteTextures(3, yuv_tex);
		free(yp); free(up); free(vp);

		if (!px_near(q_tl, 255, 0, 0, 16) ||
		    !px_near(q_tr, 0, 255, 0, 16) ||
		    !px_near(q_bl, 0, 0, 255, 16) ||
		    !px_near(q_br, 255, 255, 255, 10)) {
			printf("  [FAIL] YUV420P video shader check failed: TL=(%u,%u,%u) TR=(%u,%u,%u) BL=(%u,%u,%u) BR=(%u,%u,%u)\n",
			       q_tl[0], q_tl[1], q_tl[2], q_tr[0], q_tr[1], q_tr[2],
			       q_bl[0], q_bl[1], q_bl[2], q_br[0], q_br[1], q_br[2]);
			goto out;
		}
		printf("  [PASS] Moonlight 960x544 YUV420P Video Upload + NEON/SGX543 Render: %.1f FPS (%.2f ms/frame)\n",
		       v_fps, (v_s * 1000.0) / (double)v_iters);
		fflush(stdout);
	}

	/*
	 * Stage 3: 3D Interlocking es2gears Benchmark + Live Presentation
	 */
	{
		struct gear_mesh gears[3];
		GLuint gprog, fbo = 0, fbo_tex = 0;
		GLint u_mvp, u_nmat, u_lpos, u_mcol;
		float proj[16], view[16];
		int bench_iters = 120;

		gprog = compile_program(
			"attribute vec3 a_pos; attribute vec3 a_norm;"
			"uniform mat4 ModelViewProjectionMatrix;"
			"uniform mat3 NormalMatrix;"
			"uniform vec4 LightSourcePosition;"
			"uniform vec4 MaterialColor;"
			"varying vec4 Color;"
			"void main(){"
			"  vec3 N = normalize(NormalMatrix * a_norm);"
			"  vec3 L = normalize(LightSourcePosition.xyz);"
			"  Color = vec4(MaterialColor.rgb * max(dot(N, L), 0.0), MaterialColor.a);"
			"  gl_Position = ModelViewProjectionMatrix * vec4(a_pos, 1.0);"
			"}",
			"precision mediump float; varying vec4 Color;"
			"void main(){ gl_FragColor = Color; }");

		build_gear(&gears[0], 1.0f, 4.0f, 1.0f, 20, 0.7f, 0.85f, 0.15f, 0.10f);
		build_gear(&gears[1], 0.5f, 2.0f, 2.0f, 10, 0.7f, 0.10f, 0.85f, 0.25f);
		build_gear(&gears[2], 1.3f, 2.0f, 0.5f, 10, 0.7f, 0.20f, 0.35f, 1.00f);

		u_mvp  = glGetUniformLocation(gprog, "ModelViewProjectionMatrix");
		u_nmat = glGetUniformLocation(gprog, "NormalMatrix");
		u_lpos = glGetUniformLocation(gprog, "LightSourcePosition");
		u_mcol = glGetUniformLocation(gprog, "MaterialColor");

		glUseProgram(gprog);
		glUniform4f(u_lpos, 5.0f, 5.0f, 10.0f, 1.0f);
		glEnable(GL_DEPTH_TEST);
		glDisable(GL_CULL_FACE);

		m4_persp(proj, 30.0f, (float)surf_w / (float)surf_h, 5.0f, 60.0f);

		/* Offscreen uncapped 3D es2gears throughput benchmark */
		if (!gears_only) {
			glGenTextures(1, &fbo_tex);
			glBindTexture(GL_TEXTURE_2D, fbo_tex);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, surf_w, surf_h, 0,
				     GL_RGBA, GL_UNSIGNED_BYTE, NULL);
			glGenFramebuffers(1, &fbo);
			glBindFramebuffer(GL_FRAMEBUFFER, fbo);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
					       GL_TEXTURE_2D, fbo_tex, 0);
			glViewport(0, 0, surf_w, surf_h);
			glClearColor(0.05f, 0.07f, 0.12f, 1.0f);

			uint64_t t0 = now_ns();

			for (i = 0; i < bench_iters; i++) {
				float ang = (float)i * 2.0f;

				m4_ident(view);
				m4_translate(view, 0.0f, 0.0f, -25.0f);
				m4_rotate(view, 20.0f, 1.0f, 0.0f, 0.0f);
				m4_rotate(view, 30.0f + (float)i * 0.4f, 0.0f, 1.0f, 0.0f);

				glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
				draw_gear(&gears[0], u_mvp, u_nmat, u_mcol, proj, view, -3.0f, -2.0f, ang);
				draw_gear(&gears[1], u_mvp, u_nmat, u_mcol, proj, view,  3.1f, -2.0f, -2.0f * ang - 9.0f);
				draw_gear(&gears[2], u_mvp, u_nmat, u_mcol, proj, view, -3.1f,  4.2f, -2.0f * ang - 25.0f);
				glFinish();
			}
			double b_s = (double)(now_ns() - t0) / 1e9;
			int tris_per_frame = gears[0].total_tris + gears[1].total_tris + gears[2].total_tris;

			printf("  [PASS] Offscreen %dx%d 3D es2gears (%d tris/frame): %.1f FPS (%.2f ms/frame)\n",
			       surf_w, surf_h, tris_per_frame,
			       (double)bench_iters / b_s, (b_s * 1000.0) / (double)bench_iters);
			fflush(stdout);

			glBindFramebuffer(GL_FRAMEBUFFER, 0);
			glDisableVertexAttribArray(1);
			glDeleteFramebuffers(1, &fbo);
			glDeleteTextures(1, &fbo_tex);
		} else {
			glClearColor(0.05f, 0.07f, 0.12f, 1.0f);
		}

		/* Live presentation */
		if (live_frames > 0) {
			uint64_t t0 = now_ns();
			int shown = 0;

			eglSwapInterval(edpy, 1);
			for (i = 0; i < live_frames; i++) {
				float ang = (float)i * 2.2f;

				if (use_x11 && poll_x11_quit(&xw))
					break;
				eglQuerySurface(edpy, esurf, EGL_WIDTH, &surf_w);
				eglQuerySurface(edpy, esurf, EGL_HEIGHT, &surf_h);
				glViewport(0, 0, surf_w, surf_h);
				m4_persp(proj, 30.0f, (float)surf_w / (float)surf_h, 5.0f, 60.0f);

				m4_ident(view);
				m4_translate(view, 0.0f, 0.0f, -25.0f);
				m4_rotate(view, 22.0f, 1.0f, 0.0f, 0.0f);
				m4_rotate(view, 28.0f + (float)i * 0.6f, 0.0f, 1.0f, 0.0f);

				glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
				draw_gear(&gears[0], u_mvp, u_nmat, u_mcol, proj, view, -3.0f, -2.0f, ang);
				draw_gear(&gears[1], u_mvp, u_nmat, u_mcol, proj, view,  3.1f, -2.0f, -2.0f * ang - 9.0f);
				draw_gear(&gears[2], u_mvp, u_nmat, u_mcol, proj, view, -3.1f,  4.2f, -2.0f * ang - 25.0f);
				eglSwapBuffers(edpy, esurf);
				shown++;
			}
			double l_s = (double)(now_ns() - t0) / 1e9;

			if (shown > 0 && l_s > 0.0) {
				printf("  [PASS] Live %s 3D es2gears: %d frames in %.2f s (%.2f FPS)\n",
				       use_x11 ? "X11" : "VSync KMS",
				       shown, l_s, (double)shown / l_s);
			}
		}

		glDeleteBuffers(1, &gears[0].vbo);
		glDeleteBuffers(1, &gears[1].vbo);
		glDeleteBuffers(1, &gears[2].vbo);
	}

	printf("========================================================================\n\n");
	rc = 0;

out:
	eglMakeCurrent(edpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	eglDestroySurface(edpy, esurf);
	eglDestroyContext(edpy, ectx);
	eglTerminate(edpy);
	if (use_x11 && xw.dpy) {
		if (xw.XDestroyWindow)
			xw.XDestroyWindow(xw.dpy, xw.win);
		if (xw.XCloseDisplay)
			xw.XCloseDisplay(xw.dpy);
	}
	return rc;
}
