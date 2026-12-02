/* SPDX-License-Identifier: MIT */
/*
 * vita_gl1.c - OpenGL 1.x/1.5 + GLX-over-EGL Compatibility Layer (libGL.so.1)
 *
 * Translates fixed-function OpenGL 1.x matrix stacks, immediate mode
 * (glBegin/glEnd with automatic state-sorted triangle batching), client
 * vertex arrays (glVertexPointer + glDrawArrays/glDrawElements), display
 * lists (glNewList/glCallList for glxgears), and X11 GLX 1.4 / SDL2 calls
 * directly onto hardware-accelerated libEGL.so.1 + libGLESv2.so.2.
 */

#include "vita_gl_internal.h"

#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Forward declarations from libGLESv2.so.2 & libEGL.so.1 */
typedef unsigned int GLenum;
typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLubyte;
typedef unsigned int GLuint;
typedef float GLfloat;
typedef float GLclampf;
typedef double GLdouble;
typedef double GLclampd;
typedef void *EGLDisplay;
typedef void *EGLConfig;
typedef void *EGLSurface;
typedef void *EGLContext;

extern GLuint glCreateShader(GLenum type);
extern void glShaderSource(GLuint s, GLsizei c, const char *const *str, const GLint *len);
extern void glCompileShader(GLuint s);
extern GLuint glCreateProgram(void);
extern void glAttachShader(GLuint p, GLuint s);
extern void glBindAttribLocation(GLuint p, GLuint idx, const char *name);
extern void glLinkProgram(GLuint p);
extern void glUseProgram(GLuint p);
extern GLint glGetUniformLocation(GLuint p, const char *name);
extern void glUniform1i(GLint l, GLint x);
extern void glUniform4f(GLint l, GLfloat x, GLfloat y, GLfloat z, GLfloat w);
extern void glUniformMatrix3fv(GLint l, GLsizei c, GLboolean tr, const GLfloat *v);
extern void glUniformMatrix4fv(GLint l, GLsizei c, GLboolean tr, const GLfloat *v);
extern void glEnableVertexAttribArray(GLuint idx);
extern void glDisableVertexAttribArray(GLuint idx);
extern void glVertexAttribPointer(GLuint idx, GLint sz, GLenum t, GLboolean n,
				  GLsizei st, const void *ptr);
extern void glVertexAttrib4f(GLuint idx, GLfloat x, GLfloat y, GLfloat z, GLfloat w);
extern void glClearDepthf(GLfloat d);
extern void *eglGetDisplay(void *dpy);
extern unsigned int eglInitialize(EGLDisplay d, int32_t *maj, int32_t *min);
extern unsigned int eglChooseConfig(EGLDisplay d, const int32_t *attr,
				    EGLConfig *cfgs, int32_t sz, int32_t *num);
extern EGLContext eglCreateContext(EGLDisplay d, EGLConfig c, EGLContext sh,
				   const int32_t *attr);
extern EGLSurface eglCreateWindowSurface(EGLDisplay d, EGLConfig c,
					 uintptr_t win, const int32_t *attr);
extern unsigned int eglMakeCurrent(EGLDisplay d, EGLSurface dr, EGLSurface rd,
				   EGLContext ctx);
extern unsigned int eglSwapBuffers(EGLDisplay d, EGLSurface s);
extern unsigned int eglSwapInterval(EGLDisplay d, int32_t interval);
extern unsigned int eglQuerySurface(EGLDisplay d, EGLSurface s, int32_t attr, int32_t *val);
extern unsigned int eglDestroySurface(EGLDisplay d, EGLSurface s);
extern unsigned int eglDestroyContext(EGLDisplay d, EGLContext c);
extern void *eglGetProcAddress(const char *name);

#define GL_POINTS		0x0000
#define GL_LINES		0x0001
#define GL_LINE_LOOP		0x0002
#define GL_LINE_STRIP		0x0003
#define GL_TRIANGLES		0x0004
#define GL_TRIANGLE_STRIP	0x0005
#define GL_TRIANGLE_FAN		0x0006
#define GL_QUADS		0x0007
#define GL_QUAD_STRIP		0x0008
#define GL_POLYGON		0x0009

#define GL_TEXTURE_2D		0x0DE1
#define GL_UNSIGNED_BYTE	0x1401
#define GL_FLOAT		0x1406
#define GL_MODELVIEW		0x1700
#define GL_PROJECTION		0x1701
#define GL_TEXTURE		0x1702
#define GL_LIGHTING		0x0B50
#define GL_ALPHA_TEST		0x0BC0

#define GL_VENDOR		0x1F00
#define GL_RENDERER		0x1F01
#define GL_VERSION		0x1F02
#define GL_EXTENSIONS		0x1F03

#define GL_MODULATE		0x2100
#define GL_DECAL		0x2101
#define GL_REPLACE		0x1E01
#define GL_TEXTURE_ENV		0x2300
#define GL_TEXTURE_ENV_MODE	0x2200

#define GL_VERTEX_ARRAY		0x8074
#define GL_NORMAL_ARRAY		0x8075
#define GL_COLOR_ARRAY		0x8076
#define GL_TEXTURE_COORD_ARRAY	0x8078
#define GL_COMPILE		0x1300
#define GL_COMPILE_AND_EXECUTE	0x1301
#define GL_AMBIENT_AND_DIFFUSE	0x1602
#define GL_DIFFUSE		0x1201
#define GL_POSITION		0x1203

#define GL_VERTEX_SHADER	0x8B31
#define GL_FRAGMENT_SHADER	0x8B30

#define EGL_WIDTH		0x3057
#define EGL_HEIGHT		0x3056

#define MAX_IMM_VERTS		16384
#define MAX_BATCH_VERTS		32768
#define MAX_DLISTS		128
#define MAX_DLIST_CMDS		64

struct gl1_vtx {
	float x, y, z;
	float nx, ny, nz;
	float r, g, b, a;
	float u, v;
};

struct gl1_dlist_batch {
	GLenum mode;
	int first;
	int count;
	int lit;
	float mat_rgba[4];
};

struct gl1_dlist {
	int used;
	struct gl1_vtx *verts;
	int num_verts;
	int cap_verts;
	struct gl1_dlist_batch batches[MAX_DLIST_CMDS];
	int num_batches;
};

static struct {
	int inited;
	GLuint prog_unlit;
	GLuint prog_tex;
	GLuint prog_lit;
	GLint u_unlit_mvp;
	GLint u_tex_mvp, u_tex_smp;
	GLint u_lit_mvp, u_lit_nmat, u_lit_lpos, u_lit_mcol;

	GLenum mat_mode;
	float mv_stack[16][16];
	int mv_top;
	float pr_stack[8][16];
	int pr_top;
	float tx_stack[4][16];
	int tx_top;

	int tex2d_en;
	int lighting_en;
	GLenum tex_env_mode;
	float cur_col[4];
	float cur_nrm[3];
	float cur_uv[2];
	float light_pos[4];
	float mat_diffuse[4];

	/* Immediate mode */
	int in_begin;
	GLenum imm_mode;
	struct gl1_vtx imm_buf[MAX_IMM_VERTS];
	int imm_cnt;

	/* Batched immediate-mode triangles */
	struct gl1_vtx batch_buf[MAX_BATCH_VERTS];
	int batch_cnt;
	int batch_lit;
	int batch_tex2d;
	float batch_mat[4];

	/* Client arrays */
	int ca_vtx_en, ca_col_en, ca_uv_en, ca_nrm_en;
	GLint ca_vtx_sz, ca_col_sz, ca_uv_sz;
	GLenum ca_vtx_type, ca_col_type, ca_uv_type, ca_nrm_type;
	GLsizei ca_vtx_st, ca_col_st, ca_uv_st, ca_nrm_st;
	const void *ca_vtx_p, *ca_col_p, *ca_uv_p, *ca_nrm_p;

	/* Display lists */
	GLuint cur_list;
	GLenum list_mode;
	struct gl1_dlist lists[MAX_DLISTS];
} g_gl1;

static void m4_ident(float m[16])
{
	memset(m, 0, 16 * sizeof(float));
	m[0] = m[5] = m[10] = m[15] = 1.0f;
}

/* OpenGL column-major multiply: out = a * b */
static void m4_mul_cm(float out[16], const float a[16], const float b[16])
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
	memcpy(out, t, sizeof(t));
}

static GLuint build_gl1_prog(const char *vs_s, const char *fs_s)
{
	GLuint vs = glCreateShader(GL_VERTEX_SHADER);
	GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
	GLuint pr = glCreateProgram();

	glShaderSource(vs, 1, &vs_s, NULL);
	glCompileShader(vs);
	glShaderSource(fs, 1, &fs_s, NULL);
	glCompileShader(fs);
	glAttachShader(pr, vs);
	glAttachShader(pr, fs);
	glBindAttribLocation(pr, 0, "a_pos");
	glBindAttribLocation(pr, 1, "a_col");
	glBindAttribLocation(pr, 2, "a_uv");
	glBindAttribLocation(pr, 3, "a_norm");
	glLinkProgram(pr);
	return pr;
}

static void ensure_gl1_init(void)
{
	if (g_gl1.inited)
		return;
	g_gl1.inited = 1;
	g_gl1.mat_mode = GL_MODELVIEW;
	g_gl1.tex_env_mode = GL_MODULATE;
	m4_ident(g_gl1.mv_stack[0]);
	m4_ident(g_gl1.pr_stack[0]);
	m4_ident(g_gl1.tx_stack[0]);
	g_gl1.cur_col[0] = g_gl1.cur_col[1] = g_gl1.cur_col[2] = g_gl1.cur_col[3] = 1.0f;
	g_gl1.cur_nrm[2] = 1.0f;
	g_gl1.light_pos[0] = 5.0f;
	g_gl1.light_pos[1] = 5.0f;
	g_gl1.light_pos[2] = 10.0f;
	g_gl1.mat_diffuse[0] = 0.8f;
	g_gl1.mat_diffuse[1] = 0.8f;
	g_gl1.mat_diffuse[2] = 0.8f;
	g_gl1.mat_diffuse[3] = 1.0f;

	g_gl1.prog_unlit = build_gl1_prog(
		"attribute vec3 a_pos; attribute vec4 a_col; uniform mat4 u_mvp;"
		"varying vec4 v_col; void main(){ v_col=a_col; gl_Position=u_mvp*vec4(a_pos,1.0); }",
		"varying vec4 v_col; void main(){ gl_FragColor=v_col; }");
	g_gl1.u_unlit_mvp = glGetUniformLocation(g_gl1.prog_unlit, "u_mvp");

	g_gl1.prog_tex = build_gl1_prog(
		"attribute vec3 a_pos; attribute vec4 a_col; attribute vec2 a_uv; uniform mat4 u_mvp;"
		"varying vec4 v_col; varying vec2 v_uv;"
		"void main(){ v_col=a_col; v_uv=a_uv; gl_Position=u_mvp*vec4(a_pos,1.0); }",
		"uniform sampler2D u_tex; varying vec4 v_col; varying vec2 v_uv;"
		"void main(){ gl_FragColor=texture2D(u_tex,v_uv)*v_col; }");
	g_gl1.u_tex_mvp = glGetUniformLocation(g_gl1.prog_tex, "u_mvp");
	g_gl1.u_tex_smp = glGetUniformLocation(g_gl1.prog_tex, "u_tex");

	g_gl1.prog_lit = build_gl1_prog(
		"attribute vec3 a_pos; attribute vec3 a_norm;"
		"uniform mat4 u_mvp; uniform mat3 NormalMatrix;"
		"uniform vec4 LightSourcePosition; uniform vec4 MaterialColor;"
		"varying vec4 v_col; void main(){ v_col=MaterialColor; gl_Position=u_mvp*vec4(a_pos,1.0); }",
		"varying vec4 v_col; void main(){ gl_FragColor=v_col; }");
	g_gl1.u_lit_mvp  = glGetUniformLocation(g_gl1.prog_lit, "u_mvp");
	g_gl1.u_lit_nmat = glGetUniformLocation(g_gl1.prog_lit, "NormalMatrix");
	g_gl1.u_lit_lpos = glGetUniformLocation(g_gl1.prog_lit, "LightSourcePosition");
	g_gl1.u_lit_mcol = glGetUniformLocation(g_gl1.prog_lit, "MaterialColor");
}

static void prepare_ffp_prog(int lit, int tex2d, const float mat_rgba[4])
{
	float mvp[16], nmat[9];
	const float *mv = g_gl1.mv_stack[g_gl1.mv_top];

	m4_mul_cm(mvp, g_gl1.pr_stack[g_gl1.pr_top], mv);
	if (lit) {
		nmat[0] = mv[0]; nmat[1] = mv[1]; nmat[2] = mv[2];
		nmat[3] = mv[4]; nmat[4] = mv[5]; nmat[5] = mv[6];
		nmat[6] = mv[8]; nmat[7] = mv[9]; nmat[8] = mv[10];
		glUseProgram(g_gl1.prog_lit);
		glUniformMatrix4fv(g_gl1.u_lit_mvp, 1, 0, mvp);
		glUniformMatrix3fv(g_gl1.u_lit_nmat, 1, 0, nmat);
		glUniform4f(g_gl1.u_lit_lpos, g_gl1.light_pos[0],
			    g_gl1.light_pos[1], g_gl1.light_pos[2], 1.0f);
		glUniform4f(g_gl1.u_lit_mcol, mat_rgba[0], mat_rgba[1],
			    mat_rgba[2], mat_rgba[3]);
	} else if (tex2d) {
		glUseProgram(g_gl1.prog_tex);
		glUniformMatrix4fv(g_gl1.u_tex_mvp, 1, 0, mvp);
		glUniform1i(g_gl1.u_tex_smp, 0);
	} else {
		glUseProgram(g_gl1.prog_unlit);
		glUniformMatrix4fv(g_gl1.u_unlit_mvp, 1, 0, mvp);
	}
}

static GLenum normalize_gl1_mode(GLenum mode)
{
	if (mode == GL_QUAD_STRIP)
		return GL_TRIANGLE_STRIP;
	if (mode == GL_POLYGON)
		return GL_TRIANGLE_FAN;
	return mode;
}

static void draw_vtx_batch(const struct gl1_vtx *verts, int first, int count,
			   GLenum mode, int lit, int tex2d, const float mat_rgba[4])
{
	const struct gl1_vtx *base = verts + first;

	prepare_ffp_prog(lit, tex2d, mat_rgba);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(struct gl1_vtx), &base->x);
	if (lit) {
		glDisableVertexAttribArray(1);
		glDisableVertexAttribArray(2);
		glEnableVertexAttribArray(3);
		glVertexAttribPointer(3, 3, GL_FLOAT, 0, sizeof(struct gl1_vtx), &base->nx);
	} else {
		glDisableVertexAttribArray(3);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 4, GL_FLOAT, 0, sizeof(struct gl1_vtx), &base->r);
		if (tex2d) {
			glEnableVertexAttribArray(2);
			glVertexAttribPointer(2, 2, GL_FLOAT, 0, sizeof(struct gl1_vtx), &base->u);
		} else {
			glDisableVertexAttribArray(2);
		}
	}
	vita_gles2_draw_arrays(normalize_gl1_mode(mode), 0, count);
}

static void gl1_flush_batch(void)
{
	int cnt = g_gl1.batch_cnt;

	if (cnt <= 0)
		return;
	g_gl1.batch_cnt = 0;
	draw_vtx_batch(g_gl1.batch_buf, 0, cnt, GL_TRIANGLES,
		       g_gl1.batch_lit, g_gl1.batch_tex2d, g_gl1.batch_mat);
}

static float *cur_mat(void)
{
	ensure_gl1_init();
	gl1_flush_batch();
	if (g_gl1.mat_mode == GL_PROJECTION)
		return g_gl1.pr_stack[g_gl1.pr_top];
	if (g_gl1.mat_mode == GL_TEXTURE)
		return g_gl1.tx_stack[g_gl1.tx_top];
	return g_gl1.mv_stack[g_gl1.mv_top];
}

/* State & Capability Wrappers */
VITA_GL_EXPORT const GLubyte *glGetString(GLenum name)
{
	if (name == GL_VERSION)
		return (const GLubyte *)"1.5 vita-sgx543 (SGX543MP4+)";
	if (name == GL_EXTENSIONS)
		return (const GLubyte *)"GL_ARB_texture_non_power_of_two";
	return vita_gles2_get_string(name);
}

VITA_GL_EXPORT void glEnable(GLenum cap)
{
	ensure_gl1_init();
	gl1_flush_batch();
	if (cap == GL_TEXTURE_2D) {
		g_gl1.tex2d_en = 1;
		return;
	}
	if (cap == GL_LIGHTING) {
		g_gl1.lighting_en = 1;
		return;
	}
	vita_gles2_enable(cap);
}

VITA_GL_EXPORT void glDisable(GLenum cap)
{
	ensure_gl1_init();
	gl1_flush_batch();
	if (cap == GL_TEXTURE_2D) {
		g_gl1.tex2d_en = 0;
		return;
	}
	if (cap == GL_LIGHTING) {
		g_gl1.lighting_en = 0;
		return;
	}
	vita_gles2_disable(cap);
}

VITA_GL_EXPORT GLboolean glIsEnabled(GLenum cap)
{
	ensure_gl1_init();
	if (cap == GL_TEXTURE_2D)
		return g_gl1.tex2d_en ? 1 : 0;
	if (cap == GL_LIGHTING)
		return g_gl1.lighting_en ? 1 : 0;
	return vita_gles2_is_enabled(cap);
}

VITA_GL_EXPORT void glBindTexture(GLenum target, GLuint texture)
{
	gl1_flush_batch();
	vita_gles2_bind_texture(target, texture);
}

VITA_GL_EXPORT void glClear(GLbitfield mask)
{
	gl1_flush_batch();
	vita_gles2_clear(mask);
}

VITA_GL_EXPORT void glViewport(GLint x, GLint y, GLsizei width, GLsizei height)
{
	gl1_flush_batch();
	vita_gles2_viewport(x, y, width, height);
}

VITA_GL_EXPORT void glScissor(GLint x, GLint y, GLsizei width, GLsizei height)
{
	gl1_flush_batch();
	vita_gles2_scissor(x, y, width, height);
}

VITA_GL_EXPORT void glDepthFunc(GLenum func)
{
	gl1_flush_batch();
	vita_gles2_depth_func(func);
}

VITA_GL_EXPORT void glDepthMask(GLboolean flag)
{
	gl1_flush_batch();
	vita_gles2_depth_mask(flag);
}

VITA_GL_EXPORT void glDepthRange(GLclampd n, GLclampd f)
{
	gl1_flush_batch();
	vita_gles2_depth_rangef((float)n, (float)f);
}

VITA_GL_EXPORT void glCullFace(GLenum mode)
{
	gl1_flush_batch();
	vita_gles2_cull_face(mode);
}

VITA_GL_EXPORT void glFrontFace(GLenum mode)
{
	gl1_flush_batch();
	vita_gles2_front_face(mode);
}

VITA_GL_EXPORT void glBlendFunc(GLenum sfactor, GLenum dfactor)
{
	gl1_flush_batch();
	vita_gles2_blend_func(sfactor, dfactor);
}

VITA_GL_EXPORT void glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a)
{
	gl1_flush_batch();
	vita_gles2_color_mask(r, g, b, a);
}

VITA_GL_EXPORT void glTexImage2D(GLenum target, GLint level, GLint internalformat,
				 GLsizei width, GLsizei height, GLint border,
				 GLenum format, GLenum type, const void *pixels)
{
	gl1_flush_batch();
	vita_gles2_tex_image_2d(target, level, internalformat, width, height,
				border, format, type, pixels);
}

VITA_GL_EXPORT void glTexSubImage2D(GLenum target, GLint level,
				    GLint xoffset, GLint yoffset,
				    GLsizei width, GLsizei height,
				    GLenum format, GLenum type,
				    const void *pixels)
{
	gl1_flush_batch();
	vita_gles2_tex_sub_image_2d(target, level, xoffset, yoffset,
				    width, height, format, type, pixels);
}

VITA_GL_EXPORT void glTexParameteri(GLenum target, GLenum pname, GLint param)
{
	gl1_flush_batch();
	vita_gles2_tex_parameteri(target, pname, param);
}

VITA_GL_EXPORT void glTexParameterf(GLenum target, GLenum pname, GLfloat param)
{
	gl1_flush_batch();
	vita_gles2_tex_parameterf(target, pname, param);
}

VITA_GL_EXPORT void glFlush(void)
{
	gl1_flush_batch();
	vita_gles2_flush();
}

VITA_GL_EXPORT void glFinish(void)
{
	gl1_flush_batch();
	vita_gles2_finish();
}

VITA_GL_EXPORT void glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height,
				 GLenum format, GLenum type, void *pixels)
{
	gl1_flush_batch();
	vita_gles2_read_pixels(x, y, width, height, format, type, pixels);
}

VITA_GL_EXPORT void glGetTexImage(GLenum target, GLint level,
				  GLenum format, GLenum type, void *pixels)
{
	gl1_flush_batch();
	vita_gles2_get_tex_image(target, level, format, type, pixels);
}

VITA_GL_EXPORT void glTexEnvi(GLenum target, GLenum pname, GLint param)
{
	ensure_gl1_init();
	if (target == GL_TEXTURE_ENV && pname == GL_TEXTURE_ENV_MODE &&
	    g_gl1.tex_env_mode != (GLenum)param) {
		gl1_flush_batch();
		g_gl1.tex_env_mode = (GLenum)param;
	}
}

VITA_GL_EXPORT void glTexEnvf(GLenum target, GLenum pname, GLfloat param)
{
	glTexEnvi(target, pname, (GLint)param);
}

VITA_GL_EXPORT void glTexEnvfv(GLenum target, GLenum pname, const GLfloat *params)
{
	if (params && pname == GL_TEXTURE_ENV_MODE)
		glTexEnvi(target, pname, (GLint)params[0]);
}

VITA_GL_EXPORT void glTexEnviv(GLenum target, GLenum pname, const GLint *params)
{
	if (params && pname == GL_TEXTURE_ENV_MODE)
		glTexEnvi(target, pname, params[0]);
}

VITA_GL_EXPORT void glAlphaFunc(GLenum func, GLclampf ref)
{
	(void)func; (void)ref;
}

VITA_GL_EXPORT void glFogf(GLenum pname, GLfloat param) { (void)pname; (void)param; }
VITA_GL_EXPORT void glFogi(GLenum pname, GLint param) { (void)pname; (void)param; }
VITA_GL_EXPORT void glFogfv(GLenum pname, const GLfloat *params) { (void)pname; (void)params; }
VITA_GL_EXPORT void glFogiv(GLenum pname, const GLint *params) { (void)pname; (void)params; }
VITA_GL_EXPORT void glPolygonMode(GLenum face, GLenum mode) { (void)face; (void)mode; }
VITA_GL_EXPORT void glPointSize(GLfloat size) { (void)size; }
VITA_GL_EXPORT void glDrawBuffer(GLenum mode) { (void)mode; }
VITA_GL_EXPORT void glReadBuffer(GLenum mode) { (void)mode; }

/* Matrix Stack */
VITA_GL_EXPORT void glMatrixMode(GLenum mode)
{
	ensure_gl1_init();
	g_gl1.mat_mode = mode;
}

VITA_GL_EXPORT void glLoadIdentity(void)
{
	m4_ident(cur_mat());
}

VITA_GL_EXPORT void glLoadMatrixf(const GLfloat *m)
{
	if (m)
		memcpy(cur_mat(), m, 16 * sizeof(float));
}

VITA_GL_EXPORT void glMultMatrixf(const GLfloat *m)
{
	float *c = cur_mat();

	if (m)
		m4_mul_cm(c, c, m);
}

VITA_GL_EXPORT void glPushMatrix(void)
{
	ensure_gl1_init();
	if (g_gl1.mat_mode == GL_PROJECTION && g_gl1.pr_top < 7) {
		memcpy(g_gl1.pr_stack[g_gl1.pr_top + 1],
		       g_gl1.pr_stack[g_gl1.pr_top], 64);
		g_gl1.pr_top++;
	} else if (g_gl1.mat_mode == GL_MODELVIEW && g_gl1.mv_top < 15) {
		memcpy(g_gl1.mv_stack[g_gl1.mv_top + 1],
		       g_gl1.mv_stack[g_gl1.mv_top], 64);
		g_gl1.mv_top++;
	}
}

VITA_GL_EXPORT void glPopMatrix(void)
{
	ensure_gl1_init();
	gl1_flush_batch();
	if (g_gl1.mat_mode == GL_PROJECTION && g_gl1.pr_top > 0)
		g_gl1.pr_top--;
	else if (g_gl1.mat_mode == GL_MODELVIEW && g_gl1.mv_top > 0)
		g_gl1.mv_top--;
}

VITA_GL_EXPORT void glTranslatef(GLfloat x, GLfloat y, GLfloat z)
{
	float t[16];

	m4_ident(t);
	t[12] = x; t[13] = y; t[14] = z;
	glMultMatrixf(t);
}

VITA_GL_EXPORT void glScalef(GLfloat x, GLfloat y, GLfloat z)
{
	float s[16];

	m4_ident(s);
	s[0] = x; s[5] = y; s[10] = z;
	glMultMatrixf(s);
}

VITA_GL_EXPORT void glRotatef(GLfloat angle, GLfloat x, GLfloat y, GLfloat z)
{
	float r[16], rad = angle * (3.1415926535f / 180.0f);
	float c = cosf(rad), s = sinf(rad), nc = 1.0f - c;
	float len = sqrtf(x * x + y * y + z * z);

	if (len > 1e-6f) { x /= len; y /= len; z /= len; }
	m4_ident(r);
	r[0] = x * x * nc + c;     r[4] = x * y * nc - z * s; r[8]  = x * z * nc + y * s;
	r[1] = y * x * nc + z * s; r[5] = y * y * nc + c;     r[9]  = y * z * nc - x * s;
	r[2] = z * x * nc - y * s; r[6] = z * y * nc + x * s; r[10] = z * z * nc + c;
	glMultMatrixf(r);
}

VITA_GL_EXPORT void glOrtho(GLdouble l, GLdouble r, GLdouble b, GLdouble t,
			    GLdouble n, GLdouble f)
{
	float m[16];

	m4_ident(m);
	m[0]  = (float)(2.0 / (r - l));
	m[5]  = (float)(2.0 / (t - b));
	m[10] = (float)(-2.0 / (f - n));
	m[12] = (float)(-(r + l) / (r - l));
	m[13] = (float)(-(t + b) / (t - b));
	m[14] = (float)(-(f + n) / (f - n));
	glMultMatrixf(m);
}

VITA_GL_EXPORT void glOrthof(GLfloat l, GLfloat r, GLfloat b, GLfloat t,
			     GLfloat n, GLfloat f)
{
	glOrtho(l, r, b, t, n, f);
}

VITA_GL_EXPORT void glFrustum(GLdouble l, GLdouble r, GLdouble b, GLdouble t,
			      GLdouble n, GLdouble f)
{
	float m[16];

	memset(m, 0, sizeof(m));
	m[0]  = (float)((2.0 * n) / (r - l));
	m[5]  = (float)((2.0 * n) / (t - b));
	m[8]  = (float)((r + l) / (r - l));
	m[9]  = (float)((t + b) / (t - b));
	m[10] = (float)(-(f + n) / (f - n));
	m[11] = -1.0f;
	m[14] = (float)((-2.0 * f * n) / (f - n));
	glMultMatrixf(m);
}

VITA_GL_EXPORT void glFrustumf(GLfloat l, GLfloat r, GLfloat b, GLfloat t,
			       GLfloat n, GLfloat f)
{
	glFrustum(l, r, b, t, n, f);
}

VITA_GL_EXPORT void glClearDepth(GLdouble d)
{
	glClearDepthf((GLfloat)d);
}

VITA_GL_EXPORT void glShadeModel(GLenum mode) { (void)mode; }

VITA_GL_EXPORT void glLightfv(GLenum light, GLenum pname, const GLfloat *params)
{
	(void)light;
	ensure_gl1_init();
	if (pname == GL_POSITION && params) {
		gl1_flush_batch();
		memcpy(g_gl1.light_pos, params, 4 * sizeof(float));
	}
}

VITA_GL_EXPORT void glMaterialfv(GLenum face, GLenum pname, const GLfloat *params)
{
	(void)face;
	ensure_gl1_init();
	if ((pname == GL_AMBIENT_AND_DIFFUSE || pname == GL_DIFFUSE) && params) {
		if (!g_gl1.in_begin)
			gl1_flush_batch();
		memcpy(g_gl1.mat_diffuse, params, 4 * sizeof(float));
	}
}

/* Immediate Mode Attributes & Vertices */
VITA_GL_EXPORT void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
	ensure_gl1_init();
	g_gl1.cur_col[0] = r; g_gl1.cur_col[1] = g;
	g_gl1.cur_col[2] = b; g_gl1.cur_col[3] = a;
}

VITA_GL_EXPORT void glColor3f(GLfloat r, GLfloat g, GLfloat b)
{
	glColor4f(r, g, b, 1.0f);
}

VITA_GL_EXPORT void glColor3fv(const GLfloat *v)
{
	if (v) glColor4f(v[0], v[1], v[2], 1.0f);
}

VITA_GL_EXPORT void glColor4fv(const GLfloat *v)
{
	if (v) glColor4f(v[0], v[1], v[2], v[3]);
}

VITA_GL_EXPORT void glColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a)
{
	glColor4f(r * (1.0f / 255.0f), g * (1.0f / 255.0f),
		  b * (1.0f / 255.0f), a * (1.0f / 255.0f));
}

VITA_GL_EXPORT void glColor3ub(GLubyte r, GLubyte g, GLubyte b)
{
	glColor4ub(r, g, b, 255U);
}

VITA_GL_EXPORT void glColor3ubv(const GLubyte *v)
{
	if (v) glColor4ub(v[0], v[1], v[2], 255U);
}

VITA_GL_EXPORT void glColor4ubv(const GLubyte *v)
{
	if (v) glColor4ub(v[0], v[1], v[2], v[3]);
}

VITA_GL_EXPORT void glNormal3f(GLfloat nx, GLfloat ny, GLfloat nz)
{
	ensure_gl1_init();
	g_gl1.cur_nrm[0] = nx; g_gl1.cur_nrm[1] = ny; g_gl1.cur_nrm[2] = nz;
}

VITA_GL_EXPORT void glNormal3fv(const GLfloat *v)
{
	if (v) glNormal3f(v[0], v[1], v[2]);
}

VITA_GL_EXPORT void glTexCoord2f(GLfloat s, GLfloat t)
{
	ensure_gl1_init();
	g_gl1.cur_uv[0] = s; g_gl1.cur_uv[1] = t;
}

VITA_GL_EXPORT void glTexCoord2d(GLdouble s, GLdouble t)
{
	glTexCoord2f((GLfloat)s, (GLfloat)t);
}

VITA_GL_EXPORT void glTexCoord2fv(const GLfloat *v)
{
	if (v) glTexCoord2f(v[0], v[1]);
}

VITA_GL_EXPORT void glTexCoord3f(GLfloat s, GLfloat t, GLfloat r)
{
	(void)r;
	glTexCoord2f(s, t);
}

VITA_GL_EXPORT void glTexCoord3fv(const GLfloat *v)
{
	if (v) glTexCoord2f(v[0], v[1]);
}

VITA_GL_EXPORT void glTexCoord4f(GLfloat s, GLfloat t, GLfloat r, GLfloat q)
{
	(void)r;
	if (fabsf(q) > 1e-6f)
		glTexCoord2f(s / q, t / q);
	else
		glTexCoord2f(s, t);
}

VITA_GL_EXPORT void glBegin(GLenum mode)
{
	ensure_gl1_init();
	g_gl1.in_begin = 1;
	g_gl1.imm_mode = mode;
	g_gl1.imm_cnt = 0;
}

VITA_GL_EXPORT void glVertex3f(GLfloat x, GLfloat y, GLfloat z)
{
	struct gl1_vtx *v;

	if (g_gl1.imm_cnt >= MAX_IMM_VERTS)
		return;
	v = &g_gl1.imm_buf[g_gl1.imm_cnt++];
	v->x = x; v->y = y; v->z = z;
	v->nx = g_gl1.cur_nrm[0]; v->ny = g_gl1.cur_nrm[1]; v->nz = g_gl1.cur_nrm[2];
	if (g_gl1.tex2d_en &&
	    (g_gl1.tex_env_mode == GL_REPLACE || g_gl1.tex_env_mode == GL_DECAL)) {
		v->r = 1.0f;
		v->g = 1.0f;
		v->b = 1.0f;
		v->a = (g_gl1.tex_env_mode == GL_REPLACE) ? 1.0f : g_gl1.cur_col[3];
	} else {
		v->r = g_gl1.cur_col[0];
		v->g = g_gl1.cur_col[1];
		v->b = g_gl1.cur_col[2];
		v->a = g_gl1.cur_col[3];
	}
	v->u = g_gl1.cur_uv[0];
	v->v = g_gl1.cur_uv[1];
}

VITA_GL_EXPORT void glVertex3fv(const GLfloat *v)
{
	if (v) glVertex3f(v[0], v[1], v[2]);
}

VITA_GL_EXPORT void glVertex2f(GLfloat x, GLfloat y) { glVertex3f(x, y, 0.0f); }
VITA_GL_EXPORT void glVertex2fv(const GLfloat *v) { if (v) glVertex3f(v[0], v[1], 0.0f); }
VITA_GL_EXPORT void glVertex2i(GLint x, GLint y) { glVertex3f((float)x, (float)y, 0.0f); }

VITA_GL_EXPORT void glVertex4f(GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
	if (fabsf(w) > 1e-6f)
		glVertex3f(x / w, y / w, z / w);
	else
		glVertex3f(x, y, z);
}

VITA_GL_EXPORT void glVertex4fv(const GLfloat *v)
{
	if (v) glVertex4f(v[0], v[1], v[2], v[3]);
}

static void append_imm_to_batch(GLenum mode, const struct gl1_vtx *src, int cnt)
{
	int tri_verts = 0, i;

	switch (mode) {
	case GL_TRIANGLES:
		tri_verts = (cnt / 3) * 3;
		break;
	case GL_TRIANGLE_FAN:
	case GL_POLYGON:
		if (cnt >= 3)
			tri_verts = (cnt - 2) * 3;
		break;
	case GL_TRIANGLE_STRIP:
	case GL_QUAD_STRIP:
		if (cnt >= 3)
			tri_verts = (cnt - 2) * 3;
		break;
	case GL_QUADS:
		tri_verts = (cnt / 4) * 6;
		break;
	default:
		gl1_flush_batch();
		draw_vtx_batch(src, 0, cnt, mode, g_gl1.lighting_en,
			       g_gl1.tex2d_en, g_gl1.mat_diffuse);
		return;
	}

	if (tri_verts <= 0)
		return;

	if (g_gl1.batch_cnt > 0 &&
	    (g_gl1.batch_lit != g_gl1.lighting_en ||
	     g_gl1.batch_tex2d != g_gl1.tex2d_en ||
	     (g_gl1.lighting_en &&
	      memcmp(g_gl1.batch_mat, g_gl1.mat_diffuse, 16) != 0) ||
	     g_gl1.batch_cnt + tri_verts > MAX_BATCH_VERTS)) {
		gl1_flush_batch();
	}

	if (tri_verts > MAX_BATCH_VERTS) {
		draw_vtx_batch(src, 0, cnt, mode, g_gl1.lighting_en,
			       g_gl1.tex2d_en, g_gl1.mat_diffuse);
		return;
	}

	if (g_gl1.batch_cnt == 0) {
		g_gl1.batch_lit = g_gl1.lighting_en;
		g_gl1.batch_tex2d = g_gl1.tex2d_en;
		memcpy(g_gl1.batch_mat, g_gl1.mat_diffuse, 16);
	}

	struct gl1_vtx *dst = &g_gl1.batch_buf[g_gl1.batch_cnt];

	if (mode == GL_TRIANGLES) {
		memcpy(dst, src, (size_t)tri_verts * sizeof(*dst));
	} else if (mode == GL_TRIANGLE_FAN || mode == GL_POLYGON) {
		for (i = 0; i < cnt - 2; i++) {
			dst[i * 3 + 0] = src[0];
			dst[i * 3 + 1] = src[i + 1];
			dst[i * 3 + 2] = src[i + 2];
		}
	} else if (mode == GL_TRIANGLE_STRIP || mode == GL_QUAD_STRIP) {
		for (i = 0; i < cnt - 2; i++) {
			if ((i & 1) == 0) {
				dst[i * 3 + 0] = src[i];
				dst[i * 3 + 1] = src[i + 1];
				dst[i * 3 + 2] = src[i + 2];
			} else {
				dst[i * 3 + 0] = src[i + 1];
				dst[i * 3 + 1] = src[i];
				dst[i * 3 + 2] = src[i + 2];
			}
		}
	} else if (mode == GL_QUADS) {
		int nq = cnt / 4;

		for (i = 0; i < nq; i++) {
			dst[i * 6 + 0] = src[i * 4 + 0];
			dst[i * 6 + 1] = src[i * 4 + 1];
			dst[i * 6 + 2] = src[i * 4 + 2];
			dst[i * 6 + 3] = src[i * 4 + 0];
			dst[i * 6 + 4] = src[i * 4 + 2];
			dst[i * 6 + 5] = src[i * 4 + 3];
		}
	}
	g_gl1.batch_cnt += tri_verts;
}

VITA_GL_EXPORT void glEnd(void)
{
	g_gl1.in_begin = 0;
	if (g_gl1.imm_cnt <= 0)
		return;

	if (g_gl1.cur_list > 0U && g_gl1.cur_list < MAX_DLISTS) {
		struct gl1_dlist *dl = &g_gl1.lists[g_gl1.cur_list];

		if (dl->num_batches < MAX_DLIST_CMDS) {
			int need = dl->num_verts + g_gl1.imm_cnt;

			if (need > dl->cap_verts) {
				int ncap = need + 256;
				struct gl1_vtx *nv = realloc(dl->verts,
							     (size_t)ncap * sizeof(*nv));
				if (nv) {
					dl->verts = nv;
					dl->cap_verts = ncap;
				}
			}
			if (dl->num_verts + g_gl1.imm_cnt <= dl->cap_verts) {
				struct gl1_dlist_batch *b = &dl->batches[dl->num_batches++];

				memcpy(dl->verts + dl->num_verts, g_gl1.imm_buf,
				       (size_t)g_gl1.imm_cnt * sizeof(struct gl1_vtx));
				b->mode = g_gl1.imm_mode;
				b->first = dl->num_verts;
				b->count = g_gl1.imm_cnt;
				b->lit = 1;
				memcpy(b->mat_rgba, g_gl1.mat_diffuse, 16);
				dl->num_verts += g_gl1.imm_cnt;
			}
		}
		if (g_gl1.list_mode == GL_COMPILE) {
			g_gl1.imm_cnt = 0;
			return;
		}
	}

	append_imm_to_batch(g_gl1.imm_mode, g_gl1.imm_buf, g_gl1.imm_cnt);
	g_gl1.imm_cnt = 0;
}

VITA_GL_EXPORT void glRectf(GLfloat x1, GLfloat y1, GLfloat x2, GLfloat y2)
{
	glBegin(GL_QUADS);
	glVertex2f(x1, y1);
	glVertex2f(x2, y1);
	glVertex2f(x2, y2);
	glVertex2f(x1, y2);
	glEnd();
}

/* Display Lists */
VITA_GL_EXPORT GLuint glGenLists(GLsizei range)
{
	GLuint i, j;

	ensure_gl1_init();
	if (range <= 0)
		return 0U;
	for (i = 1; i + (GLuint)range <= MAX_DLISTS; i++) {
		int free_run = 1;

		for (j = 0; j < (GLuint)range; j++) {
			if (g_gl1.lists[i + j].used) {
				free_run = 0;
				break;
			}
		}
		if (free_run) {
			for (j = 0; j < (GLuint)range; j++) {
				memset(&g_gl1.lists[i + j], 0, sizeof(g_gl1.lists[i + j]));
				g_gl1.lists[i + j].used = 1;
			}
			return i;
		}
	}
	return 0U;
}

VITA_GL_EXPORT void glNewList(GLuint list, GLenum mode)
{
	gl1_flush_batch();
	if (list == 0U || list >= MAX_DLISTS)
		return;
	g_gl1.lists[list].used = 1;
	g_gl1.lists[list].num_verts = 0;
	g_gl1.lists[list].num_batches = 0;
	g_gl1.cur_list = list;
	g_gl1.list_mode = mode;
}

VITA_GL_EXPORT void glEndList(void)
{
	g_gl1.cur_list = 0U;
}

VITA_GL_EXPORT void glCallList(GLuint list)
{
	struct gl1_dlist *dl;
	int i;

	gl1_flush_batch();
	if (list == 0U || list >= MAX_DLISTS || !g_gl1.lists[list].used)
		return;
	dl = &g_gl1.lists[list];
	for (i = 0; i < dl->num_batches; i++) {
		struct gl1_dlist_batch *b = &dl->batches[i];

		draw_vtx_batch(dl->verts, b->first, b->count, b->mode,
			       b->lit, 0, b->mat_rgba);
	}
}

VITA_GL_EXPORT void glDeleteLists(GLuint list, GLsizei range)
{
	GLsizei i;

	for (i = 0; i < range; i++) {
		GLuint id = list + (GLuint)i;

		if (id > 0U && id < MAX_DLISTS) {
			free(g_gl1.lists[id].verts);
			memset(&g_gl1.lists[id], 0, sizeof(g_gl1.lists[id]));
		}
	}
}

/* Client-Side Vertex Arrays */
VITA_GL_EXPORT void glEnableClientState(GLenum cap)
{
	ensure_gl1_init();
	gl1_flush_batch();
	if (cap == GL_VERTEX_ARRAY) g_gl1.ca_vtx_en = 1;
	else if (cap == GL_COLOR_ARRAY) g_gl1.ca_col_en = 1;
	else if (cap == GL_TEXTURE_COORD_ARRAY) g_gl1.ca_uv_en = 1;
	else if (cap == GL_NORMAL_ARRAY) g_gl1.ca_nrm_en = 1;
}

VITA_GL_EXPORT void glDisableClientState(GLenum cap)
{
	gl1_flush_batch();
	if (cap == GL_VERTEX_ARRAY) g_gl1.ca_vtx_en = 0;
	else if (cap == GL_COLOR_ARRAY) g_gl1.ca_col_en = 0;
	else if (cap == GL_TEXTURE_COORD_ARRAY) g_gl1.ca_uv_en = 0;
	else if (cap == GL_NORMAL_ARRAY) g_gl1.ca_nrm_en = 0;
}

VITA_GL_EXPORT void glVertexPointer(GLint sz, GLenum t, GLsizei st, const void *p)
{
	g_gl1.ca_vtx_sz = sz; g_gl1.ca_vtx_type = t; g_gl1.ca_vtx_st = st; g_gl1.ca_vtx_p = p;
}

VITA_GL_EXPORT void glColorPointer(GLint sz, GLenum t, GLsizei st, const void *p)
{
	g_gl1.ca_col_sz = sz; g_gl1.ca_col_type = t; g_gl1.ca_col_st = st; g_gl1.ca_col_p = p;
}

VITA_GL_EXPORT void glTexCoordPointer(GLint sz, GLenum t, GLsizei st, const void *p)
{
	g_gl1.ca_uv_sz = sz; g_gl1.ca_uv_type = t; g_gl1.ca_uv_st = st; g_gl1.ca_uv_p = p;
}

VITA_GL_EXPORT void glNormalPointer(GLenum t, GLsizei st, const void *p)
{
	g_gl1.ca_nrm_type = t; g_gl1.ca_nrm_st = st; g_gl1.ca_nrm_p = p;
}

static void setup_client_arrays(void)
{
	int lit = (g_gl1.lighting_en && g_gl1.ca_nrm_en);

	prepare_ffp_prog(lit, g_gl1.tex2d_en, g_gl1.mat_diffuse);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, g_gl1.ca_vtx_sz ? g_gl1.ca_vtx_sz : 3,
			      g_gl1.ca_vtx_type ? g_gl1.ca_vtx_type : GL_FLOAT,
			      0, g_gl1.ca_vtx_st, g_gl1.ca_vtx_p);
	if (lit) {
		glDisableVertexAttribArray(1);
		glDisableVertexAttribArray(2);
		glEnableVertexAttribArray(3);
		glVertexAttribPointer(3, 3,
				      g_gl1.ca_nrm_type ? g_gl1.ca_nrm_type : GL_FLOAT,
				      1, g_gl1.ca_nrm_st, g_gl1.ca_nrm_p);
	} else {
		glDisableVertexAttribArray(3);
		if (g_gl1.ca_col_en && g_gl1.ca_col_p) {
			GLboolean norm = (g_gl1.ca_col_type == GL_UNSIGNED_BYTE) ? 1 : 0;

			glEnableVertexAttribArray(1);
			glVertexAttribPointer(1, g_gl1.ca_col_sz ? g_gl1.ca_col_sz : 4,
					      g_gl1.ca_col_type ? g_gl1.ca_col_type : GL_FLOAT,
					      norm, g_gl1.ca_col_st, g_gl1.ca_col_p);
		} else {
			glDisableVertexAttribArray(1);
			if (g_gl1.tex2d_en &&
			    (g_gl1.tex_env_mode == GL_REPLACE || g_gl1.tex_env_mode == GL_DECAL))
				glVertexAttrib4f(1, 1.0f, 1.0f, 1.0f, 1.0f);
			else
				glVertexAttrib4f(1, g_gl1.cur_col[0], g_gl1.cur_col[1],
						 g_gl1.cur_col[2], g_gl1.cur_col[3]);
		}
		if (g_gl1.tex2d_en && g_gl1.ca_uv_en && g_gl1.ca_uv_p) {
			glEnableVertexAttribArray(2);
			glVertexAttribPointer(2, g_gl1.ca_uv_sz ? g_gl1.ca_uv_sz : 2,
					      g_gl1.ca_uv_type ? g_gl1.ca_uv_type : GL_FLOAT,
					      0, g_gl1.ca_uv_st, g_gl1.ca_uv_p);
		} else {
			glDisableVertexAttribArray(2);
		}
	}
}

VITA_GL_EXPORT void glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
	gl1_flush_batch();
	if (g_gl1.ca_vtx_en && g_gl1.ca_vtx_p) {
		setup_client_arrays();
		vita_gles2_draw_arrays(normalize_gl1_mode(mode), first, count);
		return;
	}
	vita_gles2_draw_arrays(mode, first, count);
}

VITA_GL_EXPORT void glDrawElements(GLenum mode, GLsizei count, GLenum type,
				   const void *indices)
{
	gl1_flush_batch();
	if (g_gl1.ca_vtx_en && g_gl1.ca_vtx_p) {
		setup_client_arrays();
		vita_gles2_draw_elements(normalize_gl1_mode(mode), count, type, indices);
		return;
	}
	vita_gles2_draw_elements(mode, count, type, indices);
}

/* GLX-over-EGL X11 Bridge (enables glxgears, SDL2 X11 OpenGL & native X11 apps) */
typedef struct {
	void *visual;
	unsigned long visualid;
	int screen;
	int depth;
	int c_class;
	unsigned long red_mask, green_mask, blue_mask;
	int colormap_size;
	int bits_per_rgb;
} VitaXVisualInfo;

#define GLX_USE_GL			1
#define GLX_BUFFER_SIZE			2
#define GLX_RGBA			4
#define GLX_DOUBLEBUFFER		5
#define GLX_RED_SIZE			8
#define GLX_GREEN_SIZE			9
#define GLX_BLUE_SIZE			10
#define GLX_ALPHA_SIZE			11
#define GLX_DEPTH_SIZE			12
#define GLX_STENCIL_SIZE		13
#define GLX_WIDTH			0x801D
#define GLX_HEIGHT			0x801E
#define GLX_SWAP_INTERVAL_EXT		0x20F1
#define GLX_MAX_SWAP_INTERVAL_EXT	0x20F2
#define GLX_CONTEXT_MAJOR_VERSION_ARB	0x2091

static EGLDisplay g_glx_edpy;
static EGLConfig g_glx_ecfg;
static uintptr_t g_glx_last_win;
static EGLSurface g_glx_esurf;
static void *g_glx_cur_ctx;
static unsigned long g_glx_cur_draw;
static int g_glx_swap_interval = 1;

VITA_GL_EXPORT int glXQueryExtension(void *dpy, int *errb, int *evb)
{
	(void)dpy;
	if (errb) *errb = 0;
	if (evb) *evb = 0;
	return 1;
}

VITA_GL_EXPORT int glXQueryVersion(void *dpy, int *maj, int *min)
{
	(void)dpy;
	if (maj) *maj = 1;
	if (min) *min = 4;
	return 1;
}

VITA_GL_EXPORT const char *glXQueryExtensionsString(void *dpy, int screen)
{
	(void)dpy; (void)screen;
	return "GLX_ARB_get_proc_address GLX_EXT_swap_control GLX_MESA_swap_control GLX_SGI_swap_control";
}

VITA_GL_EXPORT const char *glXQueryServerString(void *dpy, int screen, int name)
{
	(void)dpy; (void)screen;
	switch (name) {
	case 1 /* GLX_VENDOR */:     return "LinuxOnVita SGX543MP4+";
	case 2 /* GLX_VERSION */:    return "1.4";
	case 3 /* GLX_EXTENSIONS */: return "GLX_ARB_get_proc_address GLX_EXT_swap_control";
	default:                     return "";
	}
}

VITA_GL_EXPORT const char *glXGetClientString(void *dpy, int name)
{
	return glXQueryServerString(dpy, 0, name);
}

VITA_GL_EXPORT VitaXVisualInfo *glXChooseVisual(void *dpy, int screen, int *attr)
{
	void *xh = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
	int (*fn_match)(void *, int, int, int, VitaXVisualInfo *) = NULL;
	VitaXVisualInfo *vi;

	(void)attr;
	if (!xh)
		return NULL;
	fn_match = dlsym(xh, "XMatchVisualInfo");
	if (!fn_match)
		return NULL;
	vi = calloc(1, sizeof(*vi));
	if (!vi)
		return NULL;
	if (!fn_match(dpy, screen, 24, 4 /* TrueColor */, vi) &&
	    !fn_match(dpy, screen, 32, 4 /* TrueColor */, vi)) {
		free(vi);
		return NULL;
	}
	return vi;
}

VITA_GL_EXPORT void **glXChooseFBConfig(void *dpy, int screen, const int *attrib_list,
					int *nelements)
{
	void **list;

	(void)dpy; (void)screen; (void)attrib_list;
	list = malloc(sizeof(void *) * 2U);
	if (!list) {
		if (nelements) *nelements = 0;
		return NULL;
	}
	list[0] = (void *)(uintptr_t)0x1UL;
	list[1] = NULL;
	if (nelements)
		*nelements = 1;
	return list;
}

VITA_GL_EXPORT void **glXGetFBConfigs(void *dpy, int screen, int *nelements)
{
	return glXChooseFBConfig(dpy, screen, NULL, nelements);
}

VITA_GL_EXPORT int glXGetFBConfigAttrib(void *dpy, void *config, int attribute, int *value)
{
	(void)config;
	if (!value)
		return 0;
	switch (attribute) {
	case 0x8010 /* GLX_DRAWABLE_TYPE */: *value = 0x0001 /* GLX_WINDOW_BIT */; return 0;
	case 0x8011 /* GLX_RENDER_TYPE */:   *value = 0x0001 /* GLX_RGBA_BIT */; return 0;
	case 0x8012 /* GLX_X_RENDERABLE */:  *value = 1; return 0;
	case 0x8013 /* GLX_FBCONFIG_ID */:   *value = 1; return 0;
	default: return glXGetConfig(dpy, NULL, attribute, value);
	}
}

VITA_GL_EXPORT int glXQueryContext(void *dpy, void *ctx, int attribute, int *value)
{
	(void)dpy; (void)ctx;
	if (!value)
		return 0;
	switch (attribute) {
	case 0x8013 /* GLX_FBCONFIG_ID */: *value = 1; break;
	case 0x8011 /* GLX_RENDER_TYPE */: *value = 0x8014 /* GLX_RGBA_TYPE */; break;
	case 0x800C /* GLX_SCREEN */:      *value = 0; break;
	default:                           *value = 0; break;
	}
	return 0;
}

VITA_GL_EXPORT VitaXVisualInfo *glXGetVisualFromFBConfig(void *dpy, void *config)
{
	(void)config;
	return glXChooseVisual(dpy, 0, NULL);
}

VITA_GL_EXPORT int glXGetConfig(void *dpy, VitaXVisualInfo *vis, int attrib, int *value)
{
	(void)dpy; (void)vis;
	if (!value)
		return 0;
	switch (attrib) {
	case GLX_USE_GL:
	case GLX_RGBA:
	case GLX_DOUBLEBUFFER:
		*value = 1;
		break;
	case GLX_BUFFER_SIZE:
		*value = 32;
		break;
	case GLX_RED_SIZE:
	case GLX_GREEN_SIZE:
	case GLX_BLUE_SIZE:
	case GLX_ALPHA_SIZE:
	case GLX_STENCIL_SIZE:
		*value = 8;
		break;
	case GLX_DEPTH_SIZE:
		*value = 24;
		break;
	default:
		*value = 0;
		break;
	}
	return 0;
}

VITA_GL_EXPORT void *glXCreateContext(void *dpy, VitaXVisualInfo *vis,
				      void *share, int direct)
{
	int32_t maj = 0, min = 0, ncfg = 0;

	(void)vis; (void)share; (void)direct;
	if (!g_glx_edpy) {
		g_glx_edpy = eglGetDisplay(dpy);
		if (!g_glx_edpy)
			return NULL;
		eglInitialize(g_glx_edpy, &maj, &min);
		eglChooseConfig(g_glx_edpy, NULL, &g_glx_ecfg, 1, &ncfg);
	}
	return eglCreateContext(g_glx_edpy, g_glx_ecfg, NULL, NULL);
}

VITA_GL_EXPORT void *glXCreateContextAttribsARB(void *dpy, void *fbc, void *share,
						int direct, const int *attribs)
{
	int i;

	if (attribs) {
		for (i = 0; attribs[i] != 0; i += 2) {
			if (attribs[i] == GLX_CONTEXT_MAJOR_VERSION_ARB && attribs[i + 1] >= 3)
				return NULL;
		}
	}
	return glXCreateContext(dpy, (VitaXVisualInfo *)fbc, share, direct);
}

VITA_GL_EXPORT void glXDestroyContext(void *dpy, void *ctx)
{
	(void)dpy;
	gl1_flush_batch();
	if (g_glx_cur_ctx == ctx)
		g_glx_cur_ctx = NULL;
	if (g_glx_edpy && ctx)
		eglDestroyContext(g_glx_edpy, ctx);
}

VITA_GL_EXPORT int glXMakeCurrent(void *dpy, unsigned long drawable, void *ctx)
{
	(void)dpy;
	gl1_flush_batch();
	if (!g_glx_edpy)
		return 0;
	if (!ctx) {
		g_glx_cur_ctx = NULL;
		g_glx_cur_draw = 0UL;
		eglMakeCurrent(g_glx_edpy, NULL, NULL, NULL);
		return 1;
	}
	if (drawable != g_glx_last_win || !g_glx_esurf) {
		if (g_glx_esurf)
			eglDestroySurface(g_glx_edpy, g_glx_esurf);
		g_glx_esurf = eglCreateWindowSurface(g_glx_edpy, g_glx_ecfg,
						     (uintptr_t)drawable, NULL);
		g_glx_last_win = drawable;
	}
	g_glx_cur_ctx = ctx;
	g_glx_cur_draw = drawable;
	return (int)eglMakeCurrent(g_glx_edpy, g_glx_esurf, g_glx_esurf, ctx);
}

VITA_GL_EXPORT void *glXGetCurrentContext(void)
{
	return g_glx_cur_ctx;
}

VITA_GL_EXPORT unsigned long glXGetCurrentDrawable(void)
{
	return g_glx_cur_draw;
}

VITA_GL_EXPORT void glXQueryDrawable(void *dpy, unsigned long draw,
				     int attribute, unsigned int *value)
{
	int32_t v = 0;

	(void)dpy; (void)draw;
	if (!value)
		return;
	switch (attribute) {
	case GLX_SWAP_INTERVAL_EXT:
		*value = (unsigned int)g_glx_swap_interval;
		break;
	case GLX_MAX_SWAP_INTERVAL_EXT:
		*value = 1U;
		break;
	case GLX_WIDTH:
		if (g_glx_edpy && g_glx_esurf &&
		    eglQuerySurface(g_glx_edpy, g_glx_esurf, EGL_WIDTH, &v))
			*value = (unsigned int)v;
		break;
	case GLX_HEIGHT:
		if (g_glx_edpy && g_glx_esurf &&
		    eglQuerySurface(g_glx_edpy, g_glx_esurf, EGL_HEIGHT, &v))
			*value = (unsigned int)v;
		break;
	default:
		*value = 0U;
		break;
	}
}

VITA_GL_EXPORT void glXSwapIntervalEXT(void *dpy, unsigned long drawable, int interval)
{
	(void)dpy; (void)drawable;
	g_glx_swap_interval = (interval > 0) ? 1 : 0;
	if (g_glx_edpy)
		eglSwapInterval(g_glx_edpy, g_glx_swap_interval);
}

VITA_GL_EXPORT int glXSwapIntervalMESA(unsigned int interval)
{
	g_glx_swap_interval = (interval > 0U) ? 1 : 0;
	if (g_glx_edpy)
		eglSwapInterval(g_glx_edpy, g_glx_swap_interval);
	return 0;
}

VITA_GL_EXPORT int glXGetSwapIntervalMESA(void)
{
	return g_glx_swap_interval;
}

VITA_GL_EXPORT int glXSwapIntervalSGI(int interval)
{
	return glXSwapIntervalMESA((unsigned int)(interval > 0 ? interval : 0));
}

VITA_GL_EXPORT void glXSwapBuffers(void *dpy, unsigned long drawable)
{
	(void)dpy; (void)drawable;
	gl1_flush_batch();
	if (g_glx_edpy && g_glx_esurf)
		eglSwapBuffers(g_glx_edpy, g_glx_esurf);
}

VITA_GL_EXPORT int glXIsDirect(void *dpy, void *ctx)
{
	(void)dpy; (void)ctx;
	return 1;
}

VITA_GL_EXPORT void *glXGetProcAddressARB(const GLubyte *name)
{
	void *p;

	if (!name)
		return NULL;
	p = dlsym(RTLD_DEFAULT, (const char *)name);
	if (p)
		return p;
	return eglGetProcAddress((const char *)name);
}

VITA_GL_EXPORT void *glXGetProcAddress(const GLubyte *name)
{
	return glXGetProcAddressARB(name);
}
