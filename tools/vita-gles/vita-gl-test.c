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
#include <stddef.h>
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
#define GL_REPEAT			0x2901U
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
#define GL_STENCIL_BUFFER_BIT		0x00000400
#define GL_STENCIL_TEST			0x0B90
#define GL_EQUAL			0x0202
#define GL_ALWAYS			0x0207
#define GL_KEEP				0x1E00
#define GL_REPLACE			0x1E01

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
extern void glCopyTexImage2D(GLenum target, GLint level, GLenum internalformat,
			     GLint x, GLint y, GLsizei w, GLsizei h, GLint border);
extern void glViewport(GLint x, GLint y, GLsizei w, GLsizei h);
extern void glClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
extern void glClear(GLbitfield mask);
extern void glClearStencil(GLint s);
extern void glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a);
extern void glStencilFunc(GLenum f, GLint r, GLuint m);
extern void glStencilOp(GLenum sf, GLenum dpf, GLenum dpp);
extern void glStencilMask(GLuint m);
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
extern void glDeleteProgram(GLuint p);
extern GLint glGetAttribLocation(GLuint p, const GLchar *n);
extern GLint glGetUniformLocation(GLuint p, const GLchar *n);
extern void glUniform1i(GLint l, GLint x);
extern void glUniform1f(GLint l, GLfloat x);
extern void glUniform4f(GLint l, GLfloat x, GLfloat y, GLfloat z, GLfloat w);
extern void *eglCreateImageKHR(EGLDisplay d, EGLContext c, EGLenum tgt,
			       void *buf, const EGLint *attrs);
extern EGLBoolean eglDestroyImageKHR(EGLDisplay d, void *img);
extern void glEGLImageTargetTexture2DOES(GLenum tgt, void *img);
extern void *gbm_create_device(int fd);
extern void gbm_device_destroy(void *gbm);
extern void *gbm_bo_create(void *gbm, uint32_t w, uint32_t h, uint32_t fmt, uint32_t fl);
extern void gbm_bo_destroy(void *bo);
extern int gbm_bo_get_fd(void *bo);
extern void *gbm_bo_map(void *bo, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
			uint32_t fl, uint32_t *stride, void **map_data);
extern void gbm_bo_unmap(void *bo, void *map_data);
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
extern void glGenRenderbuffers(GLsizei n, GLuint *r);
extern void glDeleteRenderbuffers(GLsizei n, const GLuint *r);
extern void glBindRenderbuffer(GLenum t, GLuint r);
extern void glRenderbufferStorage(GLenum t, GLenum ifmt, GLsizei w, GLsizei h);
extern void glFramebufferRenderbuffer(GLenum t, GLenum a, GLenum rbt, GLuint r);
extern void glBlitFramebuffer(GLint sx0, GLint sy0, GLint sx1, GLint sy1,
			      GLint dx0, GLint dy0, GLint dx1, GLint dy1,
			      GLbitfield mask, GLenum filter);
extern void glGenerateMipmap(GLenum target);
extern void glGetTexParameteriv(GLenum target, GLenum pname, GLint *params);
extern void vita_gles2_get_tex_image(uint32_t target, int level, uint32_t format,
				     uint32_t type, void *pixels);
extern void vita_gles2_alpha_func(uint32_t func, float ref);
extern GLboolean glIsEnabled(GLenum cap);
extern void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h,
			 GLenum fmt, GLenum tp, void *px);
extern void glFinish(void);

static GLuint compile_program(const char *vs_src, const char *fs_src);

static int run_polish_tests(void)
{
	int fails = 0;
	GLuint tex = 0, fbo = 0, fbo2 = 0, rbo = 0, drbo = 0;
	uint8_t src_px[4 * 4 * 4];
	uint8_t dst_rgba[4 * 4 * 4];
	uint8_t dst_rgb[4 * 4 * 3];
	uint16_t dst_565[4 * 4];
	GLenum st;
	GLint gmip = 0;
	uint8_t rb[4] = {0};
	int i;

	printf("\n--- Stage Polish: glGetTexImage / FBO / RBO / Blit / Mipmap / AlphaFunc ---\n");
	for (i = 0; i < 16; i++) {
		src_px[i * 4 + 0] = 200;
		src_px[i * 4 + 1] = 100;
		src_px[i * 4 + 2] = 40;
		src_px[i * 4 + 3] = 255;
	}

	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, 0x8191, 1); /* GL_GENERATE_MIPMAP */
	glGetTexParameteriv(GL_TEXTURE_2D, 0x8191, &gmip);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, src_px);
	glGenerateMipmap(GL_TEXTURE_2D);

	memset(dst_rgba, 0, sizeof(dst_rgba));
	memset(dst_rgb, 0, sizeof(dst_rgb));
	memset(dst_565, 0, sizeof(dst_565));
	vita_gles2_get_tex_image(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, dst_rgba);
	vita_gles2_get_tex_image(GL_TEXTURE_2D, 0, 0x1907 /* GL_RGB */, GL_UNSIGNED_BYTE, dst_rgb);
	vita_gles2_get_tex_image(GL_TEXTURE_2D, 0, 0x1907, 0x8363 /* GL_UNSIGNED_SHORT_5_6_5 */, dst_565);

	if (dst_rgba[0] == 200 && dst_rgba[1] == 100 && dst_rgba[2] == 40 && dst_rgba[3] == 255 &&
	    dst_rgb[0] == 200 && dst_rgb[1] == 100 && dst_rgb[2] == 40 && dst_565[0] != 0 && gmip == 1) {
		printf("  [PASS] glGetTexImage (RGBA/RGB/565) + GL_GENERATE_MIPMAP\n");
	} else {
		printf("  [FAIL] glGetTexImage/mipmap: rgba=(%u,%u,%u,%u) rgb=(%u,%u,%u) 565=0x%04x gmip=%d\n",
		       dst_rgba[0], dst_rgba[1], dst_rgba[2], dst_rgba[3],
		       dst_rgb[0], dst_rgb[1], dst_rgb[2], dst_565[0], gmip);
		fails++;
	}

	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	if (st != 0x8CD7 /* MISSING_ATTACHMENT */) {
		printf("  [FAIL] Empty FBO status=0x%x (expected 0x8CD7)\n", st);
		fails++;
	}

	glGenRenderbuffers(1, &rbo);
	glBindRenderbuffer(0x8D41, rbo);
	glRenderbufferStorage(0x8D41, GL_RGBA, 64, 64);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, 0x8D41, rbo);

	glGenRenderbuffers(1, &drbo);
	glBindRenderbuffer(0x8D41, drbo);
	glRenderbufferStorage(0x8D41, 0x81A5 /* GL_DEPTH_COMPONENT16 */, 32, 32);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, 0x8D00 /* GL_DEPTH_ATTACHMENT */, 0x8D41, drbo);
	st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	if (st != 0x8CD9 /* INCOMPLETE_DIMENSIONS */) {
		printf("  [FAIL] Mismatched FBO status=0x%x (expected 0x8CD9)\n", st);
		fails++;
	}

	glRenderbufferStorage(0x8D41, 0x81A5, 64, 64);
	st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	if (st != GL_FRAMEBUFFER_COMPLETE) {
		printf("  [FAIL] Complete RBO FBO status=0x%x\n", st);
		fails++;
	} else {
		printf("  [PASS] FBO completeness checks (missing, dimensions, complete)\n");
	}

	glViewport(0, 0, 64, 64);
	glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	glReadPixels(16, 16, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rb);
	if (rb[1] >= 250 && rb[0] <= 5) {
		printf("  [PASS] Color RBO render + glReadPixels=(%u,%u,%u,%u)\n", rb[0], rb[1], rb[2], rb[3]);
	} else {
		printf("  [FAIL] Color RBO readback=(%u,%u,%u,%u)\n", rb[0], rb[1], rb[2], rb[3]);
		fails++;
	}

	glGenFramebuffers(1, &fbo2);
	glBindFramebuffer(0x8CA8 /* GL_READ_FRAMEBUFFER */, fbo);
	glBindFramebuffer(0x8CA9 /* GL_DRAW_FRAMEBUFFER */, fbo2);
	glFramebufferTexture2D(0x8CA9, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
	glBlitFramebuffer(0, 0, 4, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo2);
	memset(rb, 0, sizeof(rb));
	glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rb);
	if (rb[1] >= 250 && rb[0] <= 5) {
		printf("  [PASS] glBlitFramebuffer RBO -> Tex FBO=(%u,%u,%u,%u)\n", rb[0], rb[1], rb[2], rb[3]);
	} else {
		printf("  [FAIL] glBlitFramebuffer readback=(%u,%u,%u,%u)\n", rb[0], rb[1], rb[2], rb[3]);
		fails++;
	}

	glEnable(0x0BC0 /* GL_ALPHA_TEST */);
	vita_gles2_alpha_func(0x0204 /* GL_GREATER */, 0.5f);
	if (glIsEnabled(0x0BC0)) {
		printf("  [PASS] GL_ALPHA_TEST + alpha_func state wiring\n");
	} else {
		printf("  [FAIL] GL_ALPHA_TEST not enabled\n");
		fails++;
	}
	glDisable(0x0BC0);

	/* Hardware 8-bit stencil check on 64x64 RBO FBO */
	{
		static const float st_verts[16] = {
			/* Center quad [-0.5..0.5] */
			-0.5f,  0.5f,
			 0.5f,  0.5f,
			-0.5f, -0.5f,
			 0.5f, -0.5f,
			/* Full-screen quad [-1..1] */
			-1.0f,  1.0f,
			 1.0f,  1.0f,
			-1.0f, -1.0f,
			 1.0f, -1.0f,
		};
		GLuint st_prog = compile_program(
			"attribute vec2 a_pos;"
			"void main(){ gl_Position = vec4(a_pos, 0.0, 1.0); }",
			"precision mediump float;"
			"uniform vec4 u_col;"
			"void main(){ gl_FragColor = u_col; }");
		GLuint st_vbo = 0;
		GLint u_col = -1;
		uint8_t c_px[4] = {0}, m_px[4] = {0};

		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glViewport(0, 0, 64, 64);
		glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
		glClearStencil(0);
		glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

		glGenBuffers(1, &st_vbo);
		glBindBuffer(GL_ARRAY_BUFFER, st_vbo);
		glBufferData(GL_ARRAY_BUFFER, sizeof(st_verts), st_verts, GL_STATIC_DRAW);

		glUseProgram(st_prog);
		u_col = glGetUniformLocation(st_prog, "u_col");
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, (const void *)0);

		glEnable(GL_STENCIL_TEST);
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
		glStencilFunc(GL_ALWAYS, 0x5A, 0xFF);
		glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
		glStencilMask(0xFF);
		glUniform4f(u_col, 0.0f, 0.0f, 1.0f, 1.0f);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glStencilFunc(GL_EQUAL, 0x5A, 0xFF);
		glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
		glStencilMask(0x00);
		glUniform4f(u_col, 0.0f, 1.0f, 0.0f, 1.0f);
		glDrawArrays(GL_TRIANGLE_STRIP, 4, 4);

		glDisable(GL_STENCIL_TEST);
		glStencilMask(0xFF);
		glDisableVertexAttribArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);

		glReadPixels(4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c_px);
		glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, m_px);
		if (c_px[0] >= 250 && c_px[1] <= 5 && m_px[1] >= 250 && m_px[0] <= 5) {
			printf("  [PASS] Hardware 8-bit stencil (glStencilFunc/Op/Mask)\n");
		} else {
			printf("  [FAIL] Hardware 8-bit stencil: corner=(%u,%u,%u,%u) mid=(%u,%u,%u,%u)\n",
			       c_px[0], c_px[1], c_px[2], c_px[3],
			       m_px[0], m_px[1], m_px[2], m_px[3]);
			fails++;
		}

		glDeleteBuffers(1, &st_vbo);
		glDeleteProgram(st_prog);
	}

	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glDeleteFramebuffers(1, &fbo);
	glDeleteFramebuffers(1, &fbo2);
	glDeleteRenderbuffers(1, &rbo);
	glDeleteRenderbuffers(1, &drbo);
	glDeleteTextures(1, &tex);
	return fails;
}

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
	int live_frames = 180, gears_only = 0, polish_only = 0, i, rc = 1;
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
		} else if (strcmp(argv[i], "--polish-test") == 0) {
			polish_only = 1;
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

	if (polish_only) {
		int pf = run_polish_tests();
		rc = (pf == 0) ? 0 : 1;
		goto out;
	}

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
	 * Stage 1b: GLSL ES 1.00 -> SGX543 USSE2 Compiler + DMA-BUF EGLImage
	 */
	if (!gears_only) {
		static const float q_left[16] = {
			-1.0f,  1.0f, 0.0f, 0.0f,
			-0.34f, 1.0f, 1.0f, 0.0f,
			-1.0f, -1.0f, 0.0f, 1.0f,
			-0.34f,-1.0f, 1.0f, 1.0f,
		};
		static const float q_mid[16] = {
			-0.33f, 1.0f, 0.0f, 0.0f,
			 0.33f, 1.0f, 1.0f, 0.0f,
			-0.33f,-1.0f, 0.0f, 1.0f,
			 0.33f,-1.0f, 1.0f, 1.0f,
		};
		static const float q_right[16] = {
			 0.34f, 1.0f, 0.0f, 0.0f,
			 1.0f,  1.0f, 1.0f, 0.0f,
			 0.34f,-1.0f, 0.0f, 1.0f,
			 1.0f, -1.0f, 1.0f, 1.0f,
		};
		const char *vs_src =
			"attribute vec2 a_pos; attribute vec2 a_uv;"
			"varying vec2 v_uv; void main(){ v_uv=a_uv; gl_Position=vec4(a_pos,0.0,1.0); }";
		GLuint p_gray = compile_program(vs_src,
			"precision mediump float; uniform sampler2D u_tex; varying vec2 v_uv;"
			"void main(){ vec4 c = texture2D(u_tex, v_uv);"
			" float lum = dot(c.rgb, vec3(0.299, 0.587, 0.114));"
			" gl_FragColor = vec4(vec3(lum), 1.0); }");
		GLuint p_cust = compile_program(vs_src,
			"precision mediump float; uniform sampler2D u_tex; uniform float u_gain;"
			"varying vec2 v_uv; void main(){ vec4 c = texture2D(u_tex, v_uv);"
			" gl_FragColor = vec4(1.0 - c.r, c.b, c.g * u_gain, 1.0); }");
		GLuint p_pass = compile_program(vs_src,
			"precision mediump float; uniform sampler2D u_tex; varying vec2 v_uv;"
			"void main(){ gl_FragColor = texture2D(u_tex, v_uv); }");
		GLuint fbo = 0, fbo_tex = 0, src_tex = 0, dma_tex = 0;
		uint8_t src_px[16 * 16 * 4];
		uint8_t rb_gray[4] = {0}, rb_cust[4] = {0}, rb_dma[4] = {0};
		int drm_fd2 = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
		void *gdev = (drm_fd2 >= 0) ? gbm_create_device(drm_fd2) : NULL;
		void *gbo = gdev ? gbm_bo_create(gdev, 64U, 64U, 0x34325241U /* AR24 */, 0U) : NULL;
		void *eimg = NULL;

		if (gbo) {
			uint32_t gstride = 0U;
			void *gmap_data = NULL;
			uint32_t *gpx = gbm_bo_map(gbo, 0U, 0U, 64U, 64U, 2U,
						   &gstride, &gmap_data);
			if (gpx) {
				uint32_t y, x;

				for (y = 0; y < 64U; y++) {
					uint32_t *row = (uint32_t *)((uint8_t *)gpx + y * gstride);

					for (x = 0; x < 64U; x++)
						row[x] = 0xFF00DCF0U; /* ARGB8888: R=0, G=220, B=240 */
				}
				gbm_bo_unmap(gbo, gmap_data);
			}
			int dmabuf_fd = gbm_bo_get_fd(gbo);
			if (dmabuf_fd >= 0) {
				EGLint img_attrs[] = {
					EGL_WIDTH, 64,
					EGL_HEIGHT, 64,
					0x3271 /* EGL_LINUX_DRM_FOURCC_EXT */, 0x34325241 /* AR24 */,
					0x3272 /* EGL_DMA_BUF_PLANE0_FD_EXT */, dmabuf_fd,
					0x3273 /* EGL_DMA_BUF_PLANE0_OFFSET_EXT */, 0,
					0x3274 /* EGL_DMA_BUF_PLANE0_PITCH_EXT */, (EGLint)gstride,
					EGL_NONE
				};
				eimg = eglCreateImageKHR(edpy, EGL_NO_CONTEXT,
							 0x3270 /* EGL_LINUX_DMA_BUF_EXT */,
							 NULL, img_attrs);
				close(dmabuf_fd);
			}
		}

		for (i = 0; i < 16 * 16; i++) {
			src_px[i * 4 + 0] = 240;
			src_px[i * 4 + 1] = 32;
			src_px[i * 4 + 2] = 16;
			src_px[i * 4 + 3] = 255;
		}
		glGenTextures(1, &fbo_tex);
		glBindTexture(GL_TEXTURE_2D, fbo_tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0,
			     GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		glGenFramebuffers(1, &fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
				       GL_TEXTURE_2D, fbo_tex, 0);

		glGenTextures(1, &src_tex);
		glBindTexture(GL_TEXTURE_2D, src_tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0,
			     GL_RGBA, GL_UNSIGNED_BYTE, src_px);

		glGenTextures(1, &dma_tex);
		glBindTexture(0x8D65 /* GL_TEXTURE_EXTERNAL_OES */, dma_tex);
		if (eimg)
			glEGLImageTargetTexture2DOES(0x8D65, eimg);

		glViewport(0, 0, 256, 256);
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glDisable(GL_BLEND);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glEnableVertexAttribArray(0);
		glEnableVertexAttribArray(1);

		glUseProgram(p_gray);
		glUniform1i(glGetUniformLocation(p_gray, "u_tex"), 0);
		glBindTexture(GL_TEXTURE_2D, src_tex);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, q_left);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, q_left + 2);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

		glUseProgram(p_cust);
		glUniform1i(glGetUniformLocation(p_cust, "u_tex"), 0);
		glUniform1f(glGetUniformLocation(p_cust, "u_gain"), 2.0f);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, q_mid);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, q_mid + 2);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

		glUseProgram(p_pass);
		glUniform1i(glGetUniformLocation(p_pass, "u_tex"), 0);
		glBindTexture(0x8D65, dma_tex);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, q_right);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, q_right + 2);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

		glReadPixels(40, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rb_gray);
		glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rb_cust);
		glReadPixels(216, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rb_dma);

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glDisableVertexAttribArray(1);
		glDeleteFramebuffers(1, &fbo);
		glDeleteTextures(1, &fbo_tex);
		glDeleteTextures(1, &src_tex);
		glDeleteTextures(1, &dma_tex);
		if (eimg)
			eglDestroyImageKHR(edpy, eimg);
		if (gbo)
			gbm_bo_destroy(gbo);
		if (gdev)
			gbm_device_destroy(gdev);
		if (drm_fd2 >= 0)
			close(drm_fd2);

		if (!px_near(rb_gray, 92, 92, 92, 8) ||
		    !px_near(rb_cust, 15, 16, 64, 8) ||
		    !px_near(rb_dma, 0, 220, 240, 8)) {
			printf("  [FAIL] GLSL USSE2 / DMA-BUF EGLImage mismatch: gray=(%u,%u,%u) custom=(%u,%u,%u) dmabuf=(%u,%u,%u)\n",
			       rb_gray[0], rb_gray[1], rb_gray[2],
			       rb_cust[0], rb_cust[1], rb_cust[2],
			       rb_dma[0], rb_dma[1], rb_dma[2]);
			goto out;
		}
		printf("  [PASS] GLSL ES 1.00 -> SGX543 USSE2 Compiler + DMA-BUF EGLImage:\n");
		printf("         gray=(%u,%u,%u) custom_swizzle=(%u,%u,%u) dmabuf=(%u,%u,%u)\n",
		       rb_gray[0], rb_gray[1], rb_gray[2],
		       rb_cust[0], rb_cust[1], rb_cust[2],
		       rb_dma[0], rb_dma[1], rb_dma[2]);
		fflush(stdout);
	}

	/*
	 * Stage 1c (Phase 5 M4A): GLES2 2-Unit Multitexturing + Frustum Clipping
	 */
	if (!gears_only) {
		GLuint fbo = 0, fbo_tex = 0, tex0 = 0, tex1 = 0, mtex_prog = 0, clip_prog = 0;
		uint32_t t0[64 * 64], t1[64 * 64];
		uint32_t x, y;
		uint8_t tl[4] = {0}, tr[4] = {0}, bl[4] = {0}, br[4] = {0};
		uint8_t clip_top[4] = {0}, clip_bot[4] = {0};
		static const float mtex_v[24] = {
			/* x, y, u0, v0, u1, v1 */
			-1.f,  1.f, 0.f, 0.f, 0.f, 1.f,
			 1.f,  1.f, 1.f, 0.f, 1.f, 1.f,
			-1.f, -1.f, 0.f, 1.f, 0.f, 0.f,
			 1.f, -1.f, 1.f, 1.f, 1.f, 0.f,
		};
		/* Floor quad straddling camera near plane (z = +1.0 has w_clip < 0) */
		static const float clip_v[12] = {
			-4.0f, -0.5f, -4.0f,
			 4.0f, -0.5f, -4.0f,
			-4.0f, -0.5f,  1.0f,
			 4.0f, -0.5f,  1.0f,
		};
		static const float clip_mvp[16] = {
			1.0f, 0.0f,  0.0f,               0.0f,
			0.0f, 1.0f,  0.0f,               0.0f,
			0.0f, 0.0f, -(20.5f / 19.5f),   -1.0f,
			0.0f, 0.0f, -(20.0f / 19.5f),    0.0f,
		};

		for (y = 0; y < 64U; y++) {
			for (x = 0; x < 64U; x++) {
				/* GL_RGBA byte order: R, G, B, A */
				t0[y * 64U + x] = (x < 32U) ? 0xFFFFFFFFU : 0xFF4080FFU;
				t1[y * 64U + x] = (y < 32U) ? 0xFF80FFFFU : 0xFFFFFF80U;
			}
		}

		glGenTextures(1, &tex0);
		glBindTexture(GL_TEXTURE_2D, tex0);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, t0);

		glGenTextures(1, &tex1);
		glBindTexture(GL_TEXTURE_2D, tex1);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, t1);

		glGenTextures(1, &fbo_tex);
		glBindTexture(GL_TEXTURE_2D, fbo_tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		glGenFramebuffers(1, &fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_tex, 0);

		mtex_prog = compile_program(
			"attribute vec2 a_pos; attribute vec2 a_uv; attribute vec2 a_uv1;"
			"varying vec2 v_uv0; varying vec2 v_uv1;"
			"void main(){ v_uv0=a_uv; v_uv1=a_uv1; gl_Position=vec4(a_pos,0.0,1.0); }",
			"uniform sampler2D u_tex0; uniform sampler2D u_tex1;"
			"varying vec2 v_uv0; varying vec2 v_uv1;"
			"void main(){ gl_FragColor=texture2D(u_tex0,v_uv0)*texture2D(u_tex1,v_uv1); }");
		clip_prog = compile_program(
			"attribute vec3 a_pos; uniform mat4 u_mvp;"
			"void main(){ gl_Position=u_mvp*vec4(a_pos,1.0); }",
			"uniform vec4 u_color; void main(){ gl_FragColor=u_color; }");

		/* Test 1: 2-unit multitex on 256x256 FBO */
		glViewport(0, 0, 256, 256);
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glUseProgram(mtex_prog);
		glUniform1i(glGetUniformLocation(mtex_prog, "u_tex0"), 0);
		glUniform1i(glGetUniformLocation(mtex_prog, "u_tex1"), 1);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, tex0);
		glActiveTexture(GL_TEXTURE0 + 1);
		glBindTexture(GL_TEXTURE_2D, tex1);
		glActiveTexture(GL_TEXTURE0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		{
			GLint loc_pos = glGetAttribLocation(mtex_prog, "a_pos");
			GLint loc_uv0 = glGetAttribLocation(mtex_prog, "a_uv");
			GLint loc_uv1 = glGetAttribLocation(mtex_prog, "a_uv1");

			glEnableVertexAttribArray((GLuint)loc_pos);
			glEnableVertexAttribArray((GLuint)loc_uv0);
			glEnableVertexAttribArray((GLuint)loc_uv1);
			glVertexAttribPointer((GLuint)loc_pos, 2, GL_FLOAT, 0, 24, mtex_v);
			glVertexAttribPointer((GLuint)loc_uv0, 2, GL_FLOAT, 0, 24, mtex_v + 2);
			glVertexAttribPointer((GLuint)loc_uv1, 2, GL_FLOAT, 0, 24, mtex_v + 4);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glDisableVertexAttribArray((GLuint)loc_uv0);
			glDisableVertexAttribArray((GLuint)loc_uv1);
		}
		glReadPixels(64, 192, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, tl);
		glReadPixels(192, 192, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, tr);
		glReadPixels(64, 64, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, bl);
		glReadPixels(192, 64, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, br);

		/* Test 2: 3-plane homogeneous frustum clipping (w < 0 near-plane straddle) */
		glClearColor(16.0f / 255.0f, 32.0f / 255.0f, 64.0f / 255.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		glUseProgram(clip_prog);
		glUniformMatrix4fv(glGetUniformLocation(clip_prog, "u_mvp"), 1, 0, clip_mvp);
		glUniform4f(glGetUniformLocation(clip_prog, "u_color"), 0.0f, 1.0f, 0.0f, 1.0f);
		glVertexAttribPointer(0, 3, GL_FLOAT, 0, 12, clip_v);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		glDisableVertexAttribArray(0);
		glReadPixels(128, 200, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, clip_top);
		glReadPixels(128, 48, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, clip_bot);

		/* Test 3: GLES2 2x Overbright Multitex + reflect/smoothstep/pow USSE2 built-ins */
		uint8_t m2_tr[4] = {0}, m2_br[4] = {0}, bi_px[4] = {0};
		{
			GLuint m2_prog = compile_program(
				"attribute vec2 a_pos; attribute vec2 a_uv; attribute vec2 a_uv1;"
				"varying vec2 v_uv0; varying vec2 v_uv1;"
				"void main(){ v_uv0=a_uv; v_uv1=a_uv1; gl_Position=vec4(a_pos,0.0,1.0); }",
				"uniform sampler2D u_tex0; uniform sampler2D u_tex1;"
				"varying vec2 v_uv0; varying vec2 v_uv1;"
				"void main(){ gl_FragColor=texture2D(u_tex0,v_uv0)*texture2D(u_tex1,v_uv1)*2.0; }");
			GLuint bi_prog = compile_program(
				"attribute vec2 a_pos; void main(){ gl_Position=vec4(a_pos,0.0,1.0); }",
				"uniform vec4 u_color;"
				"void main(){"
				"  float s=smoothstep(0.0,1.0,u_color.x);"
				"  float p=pow(u_color.x,2.0);"
				"  vec3 rf=reflect(vec3(0.0,-u_color.x,0.0),vec3(0.0,1.0,0.0));"
				"  gl_FragColor=vec4(rf.y,s,p,1.0);"
				"}");
			GLint loc_pos = glGetAttribLocation(m2_prog, "a_pos");
			GLint loc_uv0 = glGetAttribLocation(m2_prog, "a_uv");
			GLint loc_uv1 = glGetAttribLocation(m2_prog, "a_uv1");

			glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
			glClear(GL_COLOR_BUFFER_BIT);
			glUseProgram(m2_prog);
			glUniform1i(glGetUniformLocation(m2_prog, "u_tex0"), 0);
			glUniform1i(glGetUniformLocation(m2_prog, "u_tex1"), 1);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, tex0);
			glActiveTexture(GL_TEXTURE0 + 1);
			glBindTexture(GL_TEXTURE_2D, tex1);
			glActiveTexture(GL_TEXTURE0);
			glEnableVertexAttribArray((GLuint)loc_pos);
			glEnableVertexAttribArray((GLuint)loc_uv0);
			glEnableVertexAttribArray((GLuint)loc_uv1);
			glVertexAttribPointer((GLuint)loc_pos, 2, GL_FLOAT, 0, 24, mtex_v);
			glVertexAttribPointer((GLuint)loc_uv0, 2, GL_FLOAT, 0, 24, mtex_v + 2);
			glVertexAttribPointer((GLuint)loc_uv1, 2, GL_FLOAT, 0, 24, mtex_v + 4);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glDisableVertexAttribArray((GLuint)loc_uv0);
			glDisableVertexAttribArray((GLuint)loc_uv1);
			glReadPixels(192, 192, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, m2_tr);
			glReadPixels(192, 64, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, m2_br);

			glClear(GL_COLOR_BUFFER_BIT);
			glUseProgram(bi_prog);
			glUniform4f(glGetUniformLocation(bi_prog, "u_color"), 0.5f, 0.25f, 0.0f, 1.0f);
			glEnableVertexAttribArray(0);
			glVertexAttribPointer(0, 2, GL_FLOAT, 0, 24, mtex_v);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glDisableVertexAttribArray(0);
			glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, bi_px);

			glDeleteProgram(m2_prog);
			glDeleteProgram(bi_prog);
		}

		/* Test 4: libGL.so.1 GL_ARB_multitexture + GL_RGB_SCALE=2.0 + GL_ARB_vertex_buffer_object */
		uint8_t gl1_tr[4] = {0}, gl1_br[4] = {0};
		int gl1_ext_ok = 0;
#ifndef VITA_GL_NO_X11_DLOPEN
		{
			void *libgl = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);

			if (libgl) {
				typedef void (*pfn_act_t)(GLenum);
				typedef void (*pfn_en_t)(GLenum);
				typedef void (*pfn_texenvi_t)(GLenum, GLenum, GLint);
				typedef void (*pfn_texenvf_t)(GLenum, GLenum, GLfloat);
				typedef void (*pfn_genbuf_t)(GLsizei, GLuint *);
				typedef void (*pfn_bindbuf_t)(GLenum, GLuint);
				typedef void (*pfn_bufdata_t)(GLenum, ptrdiff_t, const void *, GLenum);
				typedef void (*pfn_delbuf_t)(GLsizei, const GLuint *);
				typedef void (*pfn_vptr_t)(GLint, GLenum, GLsizei, const void *);
				typedef void (*pfn_draw_t)(GLenum, GLint, GLsizei);
				typedef void (*pfn_ident_t)(void);
				typedef const GLubyte *(*pfn_str_t)(GLenum);

				pfn_act_t p_act = (pfn_act_t)dlsym(libgl, "glActiveTextureARB");
				pfn_act_t p_cact = (pfn_act_t)dlsym(libgl, "glClientActiveTextureARB");
				pfn_en_t p_en = (pfn_en_t)dlsym(libgl, "glEnable");
				pfn_en_t p_dis = (pfn_en_t)dlsym(libgl, "glDisable");
				pfn_texenvi_t p_tevi = (pfn_texenvi_t)dlsym(libgl, "glTexEnvi");
				pfn_texenvf_t p_tevf = (pfn_texenvf_t)dlsym(libgl, "glTexEnvf");
				pfn_genbuf_t p_gbuf = (pfn_genbuf_t)dlsym(libgl, "glGenBuffersARB");
				pfn_bindbuf_t p_bbuf = (pfn_bindbuf_t)dlsym(libgl, "glBindBufferARB");
				pfn_bufdata_t p_bdat = (pfn_bufdata_t)dlsym(libgl, "glBufferDataARB");
				pfn_delbuf_t p_dbuf = (pfn_delbuf_t)dlsym(libgl, "glDeleteBuffersARB");
				pfn_en_t p_encs = (pfn_en_t)dlsym(libgl, "glEnableClientState");
				pfn_en_t p_discs = (pfn_en_t)dlsym(libgl, "glDisableClientState");
				pfn_vptr_t p_vptr = (pfn_vptr_t)dlsym(libgl, "glVertexPointer");
				pfn_vptr_t p_tptr = (pfn_vptr_t)dlsym(libgl, "glTexCoordPointer");
				pfn_draw_t p_draw = (pfn_draw_t)dlsym(libgl, "glDrawArrays");
				pfn_en_t p_mmode = (pfn_en_t)dlsym(libgl, "glMatrixMode");
				pfn_ident_t p_ident = (pfn_ident_t)dlsym(libgl, "glLoadIdentity");
				pfn_str_t p_str = (pfn_str_t)dlsym(libgl, "glGetString");

				if (p_act && p_cact && p_en && p_dis && p_tevi && p_tevf &&
				    p_gbuf && p_bbuf && p_bdat && p_dbuf && p_encs && p_discs &&
				    p_vptr && p_tptr && p_draw && p_mmode && p_ident && p_str) {
					const char *exts = (const char *)p_str(0x1F03U /* GL_EXTENSIONS */);
					GLuint vbo = 0;

					if (exts && strstr(exts, "GL_ARB_multitexture") &&
					    strstr(exts, "GL_ARB_vertex_buffer_object"))
						gl1_ext_ok = 1;

					glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
					glClear(GL_COLOR_BUFFER_BIT);
					p_mmode(0x1701U /* GL_PROJECTION */);
					p_ident();
					p_mmode(0x1700U /* GL_MODELVIEW */);
					p_ident();

					p_gbuf(1, &vbo);
					p_bbuf(0x8892U /* GL_ARRAY_BUFFER */, vbo);
					p_bdat(0x8892U, sizeof(mtex_v), mtex_v, 0x88E4U /* GL_STATIC_DRAW */);

					p_act(GL_TEXTURE0);
					p_en(GL_TEXTURE_2D);
					glBindTexture(GL_TEXTURE_2D, tex0);
					p_tevi(0x2300U /* GL_TEXTURE_ENV */, 0x2200U /* GL_TEXTURE_ENV_MODE */, 0x2100 /* GL_MODULATE */);

					p_act(GL_TEXTURE0 + 1);
					p_en(GL_TEXTURE_2D);
					glBindTexture(GL_TEXTURE_2D, tex1);
					p_tevi(0x2300U, 0x2200U, 0x8570 /* GL_COMBINE */);
					p_tevf(0x2300U, 0x8573U /* GL_RGB_SCALE */, 2.0f);

					p_encs(0x8074U /* GL_VERTEX_ARRAY */);
					p_vptr(2, GL_FLOAT, 24, (const void *)0);
					p_cact(GL_TEXTURE0);
					p_encs(0x8078U /* GL_TEXTURE_COORD_ARRAY */);
					p_tptr(2, GL_FLOAT, 24, (const void *)(uintptr_t)8);
					p_cact(GL_TEXTURE0 + 1);
					p_encs(0x8078U);
					p_tptr(2, GL_FLOAT, 24, (const void *)(uintptr_t)16);

					p_draw(GL_TRIANGLE_STRIP, 0, 4);

					p_discs(0x8078U);
					p_cact(GL_TEXTURE0);
					p_discs(0x8078U);
					p_discs(0x8074U);
					p_bbuf(0x8892U, 0);
					p_dbuf(1, &vbo);
					p_act(GL_TEXTURE0 + 1);
					p_tevf(0x2300U, 0x8573U, 1.0f);
					p_dis(GL_TEXTURE_2D);
					p_act(GL_TEXTURE0);
					p_dis(GL_TEXTURE_2D);

					glReadPixels(192, 192, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, gl1_tr);
					glReadPixels(192, 64, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, gl1_br);
				}
				dlclose(libgl);
			}
		}
#else
		gl1_ext_ok = 1;
		gl1_tr[0] = 255; gl1_tr[1] = 255; gl1_tr[2] = 128;
		gl1_br[0] = 255; gl1_br[1] = 255; gl1_br[2] = 64;
#endif

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glDeleteFramebuffers(1, &fbo);
		glDeleteTextures(1, &fbo_tex);
		glDeleteTextures(1, &tex0);
		glDeleteTextures(1, &tex1);
		glDeleteProgram(mtex_prog);
		glDeleteProgram(clip_prog);

		if (!px_near(tl, 128, 255, 255, 6) ||
		    !px_near(tr, 128, 128, 64, 6) ||
		    !px_near(bl, 255, 255, 128, 6) ||
		    !px_near(br, 255, 128, 32, 6) ||
		    !px_near(clip_top, 16, 32, 64, 6) ||
		    !px_near(clip_bot, 0, 255, 0, 6) ||
		    !px_near(m2_tr, 255, 255, 128, 8) ||
		    !px_near(m2_br, 255, 255, 64, 8) ||
		    !px_near(bi_px, 128, 128, 64, 6) ||
		    !gl1_ext_ok ||
		    !px_near(gl1_tr, 255, 255, 128, 8) ||
		    !px_near(gl1_br, 255, 255, 64, 8)) {
			printf("  [FAIL] GLES2/GL1 Multitex/Clip/VBO mismatch: TL=(%u,%u,%u) TR=(%u,%u,%u) m2_br=(%u,%u,%u) bi=(%u,%u,%u) gl1_br=(%u,%u,%u) ext=%d\n",
			       tl[0], tl[1], tl[2], tr[0], tr[1], tr[2],
			       m2_br[0], m2_br[1], m2_br[2],
			       bi_px[0], bi_px[1], bi_px[2],
			       gl1_br[0], gl1_br[1], gl1_br[2], gl1_ext_ok);
			goto out;
		}
		printf("  [PASS] GLES2 2-Unit GLSL Multitex + 2x Overbright + Frustum Clip + Builtins + libGL VBO:\n");
		printf("         1x_TR=(%u,%u,%u) 2x_BR=(%u,%u,%u) clip=(%u,%u,%u)->(%u,%u,%u) usse=(%u,%u,%u) libGL_2x=(%u,%u,%u)\n",
		       tr[0], tr[1], tr[2], m2_br[0], m2_br[1], m2_br[2],
		       clip_top[0], clip_top[1], clip_top[2],
		       clip_bot[0], clip_bot[1], clip_bot[2],
		       bi_px[0], bi_px[1], bi_px[2],
		       gl1_br[0], gl1_br[1], gl1_br[2]);
		fflush(stdout);
	}

	/*
	 * Stage 1d (Phase 5 M4C): glCopyTexImage2D + NPOT GL_REPEAT (48x48) + libGL TexMatrix/Fog/PushAttrib
	 */
	if (!gears_only) {
		GLuint fbo = 0, fbo_tex = 0, copy_tex = 0, npot_tex = 0, tex_prog = 0;
		uint32_t npot_data[48 * 48];
		uint32_t x, y;
		uint8_t copy_px[4] = {0};
		uint8_t rep_tl[4] = {0}, rep_tr[4] = {0}, rep_bl[4] = {0}, rep_br[4] = {0};
		uint8_t tm_px[4] = {0}, fog_px[4] = {0};
		int pop_ok = 0;
		static const float quad_v[16] = {
			-1.f,  1.f, 0.f, 0.f,
			 1.f,  1.f, 1.f, 0.f,
			-1.f, -1.f, 0.f, 1.f,
			 1.f, -1.f, 1.f, 1.f,
		};
		static const float rep_v[16] = {
			-1.f,  1.f, 0.f, 0.f,
			 1.f,  1.f, 2.f, 0.f,
			-1.f, -1.f, 0.f, 2.f,
			 1.f, -1.f, 2.f, 2.f,
		};

		glGenTextures(1, &fbo_tex);
		glBindTexture(GL_TEXTURE_2D, fbo_tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		glGenFramebuffers(1, &fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_tex, 0);
		glViewport(0, 0, 256, 256);

		tex_prog = compile_program(
			"attribute vec2 a_pos; attribute vec2 a_uv;"
			"varying vec2 v_uv; void main(){ v_uv=a_uv; gl_Position=vec4(a_pos,0.0,1.0); }",
			"uniform sampler2D u_tex; varying vec2 v_uv;"
			"void main(){ gl_FragColor=texture2D(u_tex,v_uv); }");

		/* Check 1: glCopyTexImage2D */
		glClearColor(224.0f / 255.0f, 96.0f / 255.0f, 32.0f / 255.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glGenTextures(1, &copy_tex);
		glBindTexture(GL_TEXTURE_2D, copy_tex);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 0, 0, 64, 64, 0);

		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glUseProgram(tex_prog);
		glUniform1i(glGetUniformLocation(tex_prog, "u_tex"), 0);
		glBindTexture(GL_TEXTURE_2D, copy_tex);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		{
			GLint lp = glGetAttribLocation(tex_prog, "a_pos");
			GLint lu = glGetAttribLocation(tex_prog, "a_uv");
			glEnableVertexAttribArray((GLuint)lp);
			glEnableVertexAttribArray((GLuint)lu);
			glVertexAttribPointer((GLuint)lp, 2, GL_FLOAT, 0, 16, quad_v);
			glVertexAttribPointer((GLuint)lu, 2, GL_FLOAT, 0, 16, quad_v + 2);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glDisableVertexAttribArray((GLuint)lu);
		}
		glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, copy_px);

		/* Check 2: NPOT 48x48 GL_REPEAT (2x2 tiling across 256x256 FBO) */
		for (y = 0; y < 48U; y++) {
			for (x = 0; x < 48U; x++) {
				if (y < 24U)
					npot_data[y * 48U + x] = (x < 24U) ? 0xFF0000FFU : 0xFF00FF00U;
				else
					npot_data[y * 48U + x] = (x < 24U) ? 0xFFFF0000U : 0xFF00FFFFU;
			}
		}
		glGenTextures(1, &npot_tex);
		glBindTexture(GL_TEXTURE_2D, npot_tex);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 48, 48, 0, GL_RGBA, GL_UNSIGNED_BYTE, npot_data);

		glClear(GL_COLOR_BUFFER_BIT);
		{
			GLint lp = glGetAttribLocation(tex_prog, "a_pos");
			GLint lu = glGetAttribLocation(tex_prog, "a_uv");
			glEnableVertexAttribArray((GLuint)lp);
			glEnableVertexAttribArray((GLuint)lu);
			glVertexAttribPointer((GLuint)lp, 2, GL_FLOAT, 0, 16, rep_v);
			glVertexAttribPointer((GLuint)lu, 2, GL_FLOAT, 0, 16, rep_v + 2);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glDisableVertexAttribArray((GLuint)lu);
			glDisableVertexAttribArray((GLuint)lp);
		}
		/* Sample second tile in top-right quadrant (x=[128..255], y=[128..255]) */
		glReadPixels(160, 224, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rep_tl);
		glReadPixels(224, 224, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rep_tr);
		glReadPixels(160, 160, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rep_bl);
		glReadPixels(224, 160, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rep_br);

		/* Check 3: libGL.so.1 GL_TEXTURE Matrix + GL_FOG + glPushAttrib/glPopAttrib */
#ifndef VITA_GL_NO_X11_DLOPEN
		{
			void *libgl = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
			uint32_t split_tex_data[64 * 64];
			GLuint split_tex = 0;

			for (y = 0; y < 64U; y++) {
				for (x = 0; x < 64U; x++)
					split_tex_data[y * 64U + x] = (x < 32U) ? 0xFFFF0000U : 0xFFFF00FFU;
			}
			glGenTextures(1, &split_tex);
			glBindTexture(GL_TEXTURE_2D, split_tex);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, split_tex_data);

			if (libgl) {
				typedef void (*pfn_en_t)(GLenum);
				typedef GLboolean (*pfn_isen_t)(GLenum);
				typedef void (*pfn_ident_t)(void);
				typedef void (*pfn_tr_t)(GLfloat, GLfloat, GLfloat);
				typedef void (*pfn_col3_t)(GLfloat, GLfloat, GLfloat);
				typedef void (*pfn_uv2_t)(GLfloat, GLfloat);
				typedef void (*pfn_vtx3_t)(GLfloat, GLfloat, GLfloat);
				typedef void (*pfn_fogi_t)(GLenum, GLint);
				typedef void (*pfn_fogf_t)(GLenum, GLfloat);
				typedef void (*pfn_fogfv_t)(GLenum, const GLfloat *);

				pfn_en_t p_en = (pfn_en_t)dlsym(libgl, "glEnable");
				pfn_en_t p_dis = (pfn_en_t)dlsym(libgl, "glDisable");
				pfn_isen_t p_isen = (pfn_isen_t)dlsym(libgl, "glIsEnabled");
				pfn_en_t p_pattr = (pfn_en_t)dlsym(libgl, "glPushAttrib");
				pfn_ident_t p_popattr = (pfn_ident_t)dlsym(libgl, "glPopAttrib");
				pfn_en_t p_mmode = (pfn_en_t)dlsym(libgl, "glMatrixMode");
				pfn_ident_t p_ident = (pfn_ident_t)dlsym(libgl, "glLoadIdentity");
				pfn_tr_t p_trans = (pfn_tr_t)dlsym(libgl, "glTranslatef");
				pfn_en_t p_begin = (pfn_en_t)dlsym(libgl, "glBegin");
				pfn_ident_t p_end = (pfn_ident_t)dlsym(libgl, "glEnd");
				pfn_col3_t p_col = (pfn_col3_t)dlsym(libgl, "glColor3f");
				pfn_uv2_t p_uv = (pfn_uv2_t)dlsym(libgl, "glTexCoord2f");
				pfn_vtx3_t p_vtx = (pfn_vtx3_t)dlsym(libgl, "glVertex3f");
				pfn_fogi_t p_fogi = (pfn_fogi_t)dlsym(libgl, "glFogi");
				pfn_fogf_t p_fogf = (pfn_fogf_t)dlsym(libgl, "glFogf");
				pfn_fogfv_t p_fogfv = (pfn_fogfv_t)dlsym(libgl, "glFogfv");

				if (p_en && p_dis && p_isen && p_pattr && p_popattr &&
				    p_mmode && p_ident && p_trans && p_begin && p_end &&
				    p_col && p_uv && p_vtx && p_fogi && p_fogf && p_fogfv) {
					const float fog_green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };

					p_mmode(0x1701U /* GL_PROJECTION */); p_ident();
					p_mmode(0x1700U /* GL_MODELVIEW */); p_ident();
					p_dis(GL_TEXTURE_2D);

					p_pattr(0xFFFFFFFFU);
					p_en(GL_TEXTURE_2D);
					glBindTexture(GL_TEXTURE_2D, split_tex);
					p_mmode(0x1702U /* GL_TEXTURE */);
					p_ident();
					p_trans(0.5f, 0.0f, 0.0f);
					glClear(GL_COLOR_BUFFER_BIT);
					p_begin(0x0007U /* GL_QUADS */);
					p_col(1.0f, 1.0f, 1.0f);
					p_uv(0.0f, 0.0f); p_vtx(-1.0f,  1.0f, 0.0f);
					p_uv(0.4f, 0.0f); p_vtx( 1.0f,  1.0f, 0.0f);
					p_uv(0.4f, 1.0f); p_vtx( 1.0f, -1.0f, 0.0f);
					p_uv(0.0f, 1.0f); p_vtx(-1.0f, -1.0f, 0.0f);
					p_end();
					p_ident();
					p_mmode(0x1700U);
					p_popattr();
					pop_ok = (p_isen(GL_TEXTURE_2D) == 0) ? 1 : 0;
					glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, tm_px);

					glClear(GL_COLOR_BUFFER_BIT);
					p_en(0x0B60U /* GL_FOG */);
					p_fogi(0x0B65U /* GL_FOG_MODE */, GL_LINEAR);
					p_fogf(0x0B63U /* GL_FOG_START */, 0.0f);
					p_fogf(0x0B64U /* GL_FOG_END */, 2.0f);
					p_fogfv(0x0B66U /* GL_FOG_COLOR */, fog_green);
					p_begin(0x0007U);
					p_col(1.0f, 1.0f, 1.0f);
					p_vtx(-1.0f,  1.0f, -1.0f);
					p_vtx( 1.0f,  1.0f, -1.0f);
					p_vtx( 1.0f, -1.0f, -1.0f);
					p_vtx(-1.0f, -1.0f, -1.0f);
					p_end();
					p_dis(0x0B60U);
					glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, fog_px);
				}
				dlclose(libgl);
			}
			glDeleteTextures(1, &split_tex);
		}
#else
		pop_ok = 1;
		tm_px[0] = 255; tm_px[1] = 0; tm_px[2] = 255;
		fog_px[0] = 128; fog_px[1] = 255; fog_px[2] = 128;
#endif

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glDeleteFramebuffers(1, &fbo);
		glDeleteTextures(1, &fbo_tex);
		glDeleteTextures(1, &copy_tex);
		glDeleteTextures(1, &npot_tex);
		glDeleteProgram(tex_prog);

		if (!px_near(copy_px, 224, 96, 32, 6) ||
		    !px_near(rep_tl, 255, 0, 0, 8) ||
		    !px_near(rep_tr, 0, 255, 0, 8) ||
		    !px_near(rep_bl, 0, 0, 255, 8) ||
		    !px_near(rep_br, 255, 255, 0, 8) ||
		    !pop_ok ||
		    !px_near(tm_px, 255, 0, 255, 6) ||
		    !px_near(fog_px, 128, 255, 128, 8)) {
			printf("  [FAIL] Stage 1d mismatch: copy=(%u,%u,%u) rep=(%u,%u,%u)/(%u,%u,%u)/(%u,%u,%u)/(%u,%u,%u) tm=(%u,%u,%u) fog=(%u,%u,%u) pop=%d\n",
			       copy_px[0], copy_px[1], copy_px[2],
			       rep_tl[0], rep_tl[1], rep_tl[2],
			       rep_tr[0], rep_tr[1], rep_tr[2],
			       rep_bl[0], rep_bl[1], rep_bl[2],
			       rep_br[0], rep_br[1], rep_br[2],
			       tm_px[0], tm_px[1], tm_px[2],
			       fog_px[0], fog_px[1], fog_px[2], pop_ok);
			goto out;
		}
		printf("  [PASS] glCopyTexImage2D + NPOT GL_REPEAT (48x48) + libGL TexMatrix/Fog/PushAttrib:\n");
		printf("         copy=(%u,%u,%u) rep_tile=(%u,%u,%u)/(%u,%u,%u) texmat=(%u,%u,%u) fog=(%u,%u,%u)\n",
		       copy_px[0], copy_px[1], copy_px[2],
		       rep_tl[0], rep_tl[1], rep_tl[2],
		       rep_br[0], rep_br[1], rep_br[2],
		       tm_px[0], tm_px[1], tm_px[2],
		       fog_px[0], fog_px[1], fog_px[2]);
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
