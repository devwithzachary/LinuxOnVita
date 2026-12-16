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
#define GL_COMBINE		0x8570
#define GL_RGB_SCALE		0x8573

#define GL_TEXTURE0		0x84C0
#define GL_TEXTURE1		0x84C1
#define GL_ACTIVE_TEXTURE	0x84E0
#define GL_CLIENT_ACTIVE_TEXTURE 0x84E1
#define GL_MAX_TEXTURE_UNITS	0x84E2

#define GL_ARRAY_BUFFER		0x8892
#define GL_ELEMENT_ARRAY_BUFFER	0x8893
#define GL_ARRAY_BUFFER_BINDING	0x8894
#define GL_ELEMENT_ARRAY_BUFFER_BINDING 0x8895

#define GL_FOG			0x0B60
#define GL_FOG_DENSITY		0x0B62
#define GL_FOG_START		0x0B63
#define GL_FOG_END		0x0B64
#define GL_FOG_MODE		0x0B65
#define GL_FOG_COLOR		0x0B66
#define GL_LINEAR		0x2601
#define GL_EXP			0x0800
#define GL_EXP2			0x0801
#define GL_MODELVIEW_MATRIX	0x0BA6
#define GL_PROJECTION_MATRIX	0x0BA7
#define GL_TEXTURE_MATRIX	0x0BA8
#define GL_CURRENT_COLOR	0x0B00
#define GL_DEPTH_TEST		0x0B71
#define GL_BLEND		0x0BE2
#define GL_CULL_FACE		0x0B44
#define MAX_ATTRIB_STACK	8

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
	float u1, v1;
};

struct gl1_dlist_batch {
	GLenum mode;
	int first;
	int count;
	int lit;
	float mat_rgba[4];
};

enum gl1_dlist_op_type {
	DL_OP_BATCH = 0,
	DL_OP_ENABLE,
	DL_OP_DISABLE,
	DL_OP_BIND_TEX,
	DL_OP_PUSH_MAT,
	DL_OP_POP_MAT,
	DL_OP_LOAD_IDENT,
	DL_OP_MULT_MAT,
	DL_OP_COLOR
};

struct gl1_dlist_op {
	enum gl1_dlist_op_type type;
	GLenum target;
	GLuint id;
	float m[16];
};

struct gl1_dlist {
	int used;
	struct gl1_vtx *verts;
	int num_verts;
	int cap_verts;
	struct gl1_dlist_batch batches[MAX_DLIST_CMDS];
	int num_batches;
	struct gl1_dlist_op *ops;
	int num_ops;
	int cap_ops;
};

static struct {
	int inited;
	GLuint prog_unlit;
	GLuint prog_tex;
	GLuint prog_mtex;
	GLuint prog_mtex2x;
	GLuint prog_lit;
	GLint u_unlit_mvp;
	GLint u_tex_mvp, u_tex_smp;
	GLint u_mtex_mvp, u_mtex_s0, u_mtex_s1;
	GLint u_mtex2x_mvp, u_mtex2x_s0, u_mtex2x_s1;
	GLint u_lit_mvp, u_lit_nmat, u_lit_lpos, u_lit_mcol;

	GLenum mat_mode;
	float mv_stack[16][16];
	int mv_top;
	float pr_stack[8][16];
	int pr_top;
	float tx_stack[2][4][16];
	int tx_top[2];

	int active_tex_unit;
	int client_tex_unit;
	int tex2d_en[2];
	int lighting_en;
	GLenum tex_env_mode[2];
	float tex_rgb_scale[2];
	float cur_col[4];
	float cur_nrm[3];
	float cur_uv[2][2];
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
	int batch_tex2d0;
	int batch_tex2d1;
	int batch_mtex2x;
	float batch_mat[4];

	/* Client arrays & VBO bindings */
	GLuint bound_array_buf;
	GLuint bound_elem_buf;
	int ca_vtx_en, ca_col_en, ca_nrm_en;
	int ca_uv_en[2];
	GLint ca_vtx_sz, ca_col_sz, ca_uv_sz[2];
	GLenum ca_vtx_type, ca_col_type, ca_uv_type[2], ca_nrm_type;
	GLsizei ca_vtx_st, ca_col_st, ca_uv_st[2], ca_nrm_st;
	const void *ca_vtx_p, *ca_col_p, *ca_uv_p[2], *ca_nrm_p;
	GLuint ca_vtx_vbo, ca_col_vbo, ca_uv_vbo[2], ca_nrm_vbo;

struct gl1_attrib_frame {
	int tex2d_en[2];
	int lighting_en;
	int fog_en;
	int blend_en;
	int depth_en;
	int cull_en;
	int alpha_en;
	float cur_col[4];
	GLenum tex_env_mode[2];
	float tex_rgb_scale[2];
	GLenum fog_mode;
	float fog_density;
	float fog_start;
	float fog_end;
	float fog_color[4];
};

	/* Display lists */
	GLuint cur_list;
	GLenum list_mode;
	GLuint list_base;
	int replaying_list;
	struct gl1_dlist lists[MAX_DLISTS];

	/* Fog & Texture Matrix Identity & Attrib Stack */
	int tx_is_ident[2];
	int fog_en;
	GLenum fog_mode;
	float fog_density;
	float fog_start;
	float fog_end;
	float fog_color[4];
	struct gl1_attrib_frame attrib_stack[MAX_ATTRIB_STACK];
	int attrib_top;
} g_gl1;

static int m4_is_ident(const float m[16])
{
	static const float ident[16] = {
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f,
	};
	int i;

	for (i = 0; i < 16; i++) {
		if (fabsf(m[i] - ident[i]) > 1e-6f)
			return 0;
	}
	return 1;
}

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
	glBindAttribLocation(pr, 4, "a_uv1");
	glLinkProgram(pr);
	return pr;
}

static void ensure_gl1_init(void)
{
	if (g_gl1.inited)
		return;
	g_gl1.inited = 1;
	g_gl1.mat_mode = GL_MODELVIEW;
	g_gl1.tex_env_mode[0] = GL_MODULATE;
	g_gl1.tex_env_mode[1] = GL_MODULATE;
	g_gl1.tex_rgb_scale[0] = 1.0f;
	g_gl1.tex_rgb_scale[1] = 1.0f;
	m4_ident(g_gl1.mv_stack[0]);
	m4_ident(g_gl1.pr_stack[0]);
	m4_ident(g_gl1.tx_stack[0][0]);
	m4_ident(g_gl1.tx_stack[1][0]);
	g_gl1.tx_is_ident[0] = 1;
	g_gl1.tx_is_ident[1] = 1;
	g_gl1.fog_en = 0;
	g_gl1.fog_mode = GL_EXP;
	g_gl1.fog_density = 1.0f;
	g_gl1.fog_start = 0.0f;
	g_gl1.fog_end = 1.0f;
	memset(g_gl1.fog_color, 0, sizeof(g_gl1.fog_color));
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

	g_gl1.prog_mtex = build_gl1_prog(
		"attribute vec3 a_pos; attribute vec4 a_col; attribute vec2 a_uv; attribute vec2 a_uv1; uniform mat4 u_mvp;"
		"varying vec4 v_col; varying vec2 v_uv0; varying vec2 v_uv1;"
		"void main(){ v_col=a_col; v_uv0=a_uv; v_uv1=a_uv1; gl_Position=u_mvp*vec4(a_pos,1.0); }",
		"uniform sampler2D u_tex0; uniform sampler2D u_tex1; varying vec4 v_col; varying vec2 v_uv0; varying vec2 v_uv1;"
		"void main(){ gl_FragColor=texture2D(u_tex0,v_uv0)*texture2D(u_tex1,v_uv1)*v_col; }");
	g_gl1.u_mtex_mvp = glGetUniformLocation(g_gl1.prog_mtex, "u_mvp");
	g_gl1.u_mtex_s0  = glGetUniformLocation(g_gl1.prog_mtex, "u_tex0");
	g_gl1.u_mtex_s1  = glGetUniformLocation(g_gl1.prog_mtex, "u_tex1");

	g_gl1.prog_mtex2x = build_gl1_prog(
		"attribute vec3 a_pos; attribute vec4 a_col; attribute vec2 a_uv; attribute vec2 a_uv1; uniform mat4 u_mvp;"
		"varying vec4 v_col; varying vec2 v_uv0; varying vec2 v_uv1;"
		"void main(){ v_col=a_col; v_uv0=a_uv; v_uv1=a_uv1; gl_Position=u_mvp*vec4(a_pos,1.0); }",
		"uniform sampler2D u_tex0; uniform sampler2D u_tex1; varying vec4 v_col; varying vec2 v_uv0; varying vec2 v_uv1;"
		"void main(){ gl_FragColor=texture2D(u_tex0,v_uv0)*texture2D(u_tex1,v_uv1)*v_col*2.0; }");
	g_gl1.u_mtex2x_mvp = glGetUniformLocation(g_gl1.prog_mtex2x, "u_mvp");
	g_gl1.u_mtex2x_s0  = glGetUniformLocation(g_gl1.prog_mtex2x, "u_tex0");
	g_gl1.u_mtex2x_s1  = glGetUniformLocation(g_gl1.prog_mtex2x, "u_tex1");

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

static int gl1_is_mtex2x(void)
{
	return (g_gl1.tex_rgb_scale[0] > 1.5f || g_gl1.tex_rgb_scale[1] > 1.5f) ? 1 : 0;
}

static void prepare_ffp_prog(int lit, int tex0, int tex1, int mtex2x, const float mat_rgba[4])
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
	} else if (tex0 && tex1) {
		if (mtex2x) {
			glUseProgram(g_gl1.prog_mtex2x);
			glUniformMatrix4fv(g_gl1.u_mtex2x_mvp, 1, 0, mvp);
			glUniform1i(g_gl1.u_mtex2x_s0, 0);
			glUniform1i(g_gl1.u_mtex2x_s1, 1);
		} else {
			glUseProgram(g_gl1.prog_mtex);
			glUniformMatrix4fv(g_gl1.u_mtex_mvp, 1, 0, mvp);
			glUniform1i(g_gl1.u_mtex_s0, 0);
			glUniform1i(g_gl1.u_mtex_s1, 1);
		}
	} else if (tex0 || tex1) {
		glUseProgram(g_gl1.prog_tex);
		glUniformMatrix4fv(g_gl1.u_tex_mvp, 1, 0, mvp);
		glUniform1i(g_gl1.u_tex_smp, tex0 ? 0 : 1);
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
			   GLenum mode, int lit, int tex0, int tex1,
			   int mtex2x, const float mat_rgba[4])
{
	const struct gl1_vtx *base = verts + first;
	GLuint saved_vbo = g_gl1.bound_array_buf;

	if (saved_vbo != 0U)
		vita_gles2_bind_buffer(GL_ARRAY_BUFFER, 0U);
	prepare_ffp_prog(lit, tex0, tex1, mtex2x, mat_rgba);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(struct gl1_vtx), &base->x);
	if (lit) {
		glDisableVertexAttribArray(1);
		glDisableVertexAttribArray(2);
		glDisableVertexAttribArray(4);
		glEnableVertexAttribArray(3);
		glVertexAttribPointer(3, 3, GL_FLOAT, 0, sizeof(struct gl1_vtx), &base->nx);
	} else {
		glDisableVertexAttribArray(3);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 4, GL_FLOAT, 0, sizeof(struct gl1_vtx), &base->r);
		if (tex0 || tex1) {
			glEnableVertexAttribArray(2);
			glVertexAttribPointer(2, 2, GL_FLOAT, 0, sizeof(struct gl1_vtx),
					      tex0 ? &base->u : &base->u1);
		} else {
			glDisableVertexAttribArray(2);
		}
		if (tex0 && tex1) {
			glEnableVertexAttribArray(4);
			glVertexAttribPointer(4, 2, GL_FLOAT, 0, sizeof(struct gl1_vtx), &base->u1);
		} else {
			glDisableVertexAttribArray(4);
		}
	}
	vita_gles2_draw_arrays(normalize_gl1_mode(mode), 0, count);
	if (saved_vbo != 0U)
		vita_gles2_bind_buffer(GL_ARRAY_BUFFER, saved_vbo);
}

static void gl1_flush_batch(void)
{
	int cnt = g_gl1.batch_cnt;

	if (cnt <= 0)
		return;
	g_gl1.batch_cnt = 0;
	draw_vtx_batch(g_gl1.batch_buf, 0, cnt, GL_TRIANGLES,
		       g_gl1.batch_lit, g_gl1.batch_tex2d0, g_gl1.batch_tex2d1,
		       g_gl1.batch_mtex2x, g_gl1.batch_mat);
}

static float *cur_mat(void)
{
	ensure_gl1_init();
	gl1_flush_batch();
	if (g_gl1.mat_mode == GL_PROJECTION)
		return g_gl1.pr_stack[g_gl1.pr_top];
	if (g_gl1.mat_mode == GL_TEXTURE) {
		int u = g_gl1.active_tex_unit;

		return g_gl1.tx_stack[u][g_gl1.tx_top[u]];
	}
	return g_gl1.mv_stack[g_gl1.mv_top];
}

/* State & Capability Wrappers */
VITA_GL_EXPORT const GLubyte *glGetString(GLenum name)
{
	if (name == GL_VERSION)
		return (const GLubyte *)"1.5 vita-sgx543 (SGX543MP4+)";
	if (name == GL_EXTENSIONS)
		return (const GLubyte *)"GL_ARB_multitexture GL_ARB_texture_env_combine GL_ARB_vertex_buffer_object GL_ARB_texture_non_power_of_two GL_EXT_texture_edge_clamp GL_EXT_framebuffer_object";
	return vita_gles2_get_string(name);
}

static void dlist_record_op(enum gl1_dlist_op_type type, GLenum target,
			    GLuint id, const float *m)
{
	struct gl1_dlist *dl;
	struct gl1_dlist_op *op;

	if (g_gl1.replaying_list || g_gl1.cur_list == 0U ||
	    g_gl1.cur_list >= MAX_DLISTS)
		return;
	dl = &g_gl1.lists[g_gl1.cur_list];
	if (dl->num_ops >= dl->cap_ops) {
		int ncap = dl->cap_ops ? dl->cap_ops * 2 : 64;
		struct gl1_dlist_op *no = realloc(dl->ops,
						  (size_t)ncap * sizeof(*no));
		if (!no)
			return;
		dl->ops = no;
		dl->cap_ops = ncap;
	}
	op = &dl->ops[dl->num_ops++];
	memset(op, 0, sizeof(*op));
	op->type = type;
	op->target = target;
	op->id = id;
	if (m)
		memcpy(op->m, m, sizeof(op->m));
}

VITA_GL_EXPORT void glEnable(GLenum cap)
{
	ensure_gl1_init();
	if (g_gl1.cur_list > 0U && !g_gl1.replaying_list) {
		dlist_record_op(DL_OP_ENABLE, cap, 0U, NULL);
		if (g_gl1.list_mode == GL_COMPILE)
			return;
	}
	gl1_flush_batch();
	if (cap == GL_TEXTURE_2D) {
		g_gl1.tex2d_en[g_gl1.active_tex_unit] = 1;
		return;
	}
	if (cap == GL_LIGHTING) {
		g_gl1.lighting_en = 1;
		return;
	}
	if (cap == GL_FOG) {
		g_gl1.fog_en = 1;
		return;
	}
	vita_gles2_enable(cap);
}

VITA_GL_EXPORT void glDisable(GLenum cap)
{
	ensure_gl1_init();
	if (g_gl1.cur_list > 0U && !g_gl1.replaying_list) {
		dlist_record_op(DL_OP_DISABLE, cap, 0U, NULL);
		if (g_gl1.list_mode == GL_COMPILE)
			return;
	}
	gl1_flush_batch();
	if (cap == GL_TEXTURE_2D) {
		g_gl1.tex2d_en[g_gl1.active_tex_unit] = 0;
		return;
	}
	if (cap == GL_LIGHTING) {
		g_gl1.lighting_en = 0;
		return;
	}
	if (cap == GL_FOG) {
		g_gl1.fog_en = 0;
		return;
	}
	vita_gles2_disable(cap);
}

VITA_GL_EXPORT GLboolean glIsEnabled(GLenum cap)
{
	ensure_gl1_init();
	if (cap == GL_TEXTURE_2D)
		return g_gl1.tex2d_en[g_gl1.active_tex_unit] ? 1 : 0;
	if (cap == GL_LIGHTING)
		return g_gl1.lighting_en ? 1 : 0;
	if (cap == GL_FOG)
		return g_gl1.fog_en ? 1 : 0;
	return vita_gles2_is_enabled(cap);
}

VITA_GL_EXPORT void glBindTexture(GLenum target, GLuint texture)
{
	if (g_gl1.cur_list > 0U && !g_gl1.replaying_list) {
		dlist_record_op(DL_OP_BIND_TEX, target, texture, NULL);
		if (g_gl1.list_mode == GL_COMPILE)
			return;
	}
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
	int u;

	ensure_gl1_init();
	u = g_gl1.active_tex_unit;
	if (target == GL_TEXTURE_ENV && pname == GL_TEXTURE_ENV_MODE &&
	    g_gl1.tex_env_mode[u] != (GLenum)param) {
		gl1_flush_batch();
		g_gl1.tex_env_mode[u] = (GLenum)param;
		if ((GLenum)param != GL_COMBINE)
			g_gl1.tex_rgb_scale[u] = 1.0f;
	} else if (target == GL_TEXTURE_ENV && pname == GL_RGB_SCALE) {
		float sc = (param >= 2) ? 2.0f : 1.0f;

		if (g_gl1.tex_rgb_scale[u] != sc) {
			gl1_flush_batch();
			g_gl1.tex_rgb_scale[u] = sc;
		}
	}
}

VITA_GL_EXPORT void glTexEnvf(GLenum target, GLenum pname, GLfloat param)
{
	ensure_gl1_init();
	if (target == GL_TEXTURE_ENV && pname == GL_RGB_SCALE) {
		int u = g_gl1.active_tex_unit;
		float sc = (param > 1.5f) ? 2.0f : 1.0f;

		if (g_gl1.tex_rgb_scale[u] != sc) {
			gl1_flush_batch();
			g_gl1.tex_rgb_scale[u] = sc;
		}
		return;
	}
	glTexEnvi(target, pname, (GLint)param);
}

VITA_GL_EXPORT void glTexEnvfv(GLenum target, GLenum pname, const GLfloat *params)
{
	if (params)
		glTexEnvf(target, pname, params[0]);
}

VITA_GL_EXPORT void glTexEnviv(GLenum target, GLenum pname, const GLint *params)
{
	if (params)
		glTexEnvi(target, pname, params[0]);
}

VITA_GL_EXPORT void glActiveTexture(GLenum texture)
{
	int unit = (int)texture - (int)GL_TEXTURE0;

	ensure_gl1_init();
	if (unit < 0 || unit > 1)
		unit = 0;
	g_gl1.active_tex_unit = unit;
	vita_gles2_active_texture(texture);
}

VITA_GL_EXPORT void glActiveTextureARB(GLenum texture)
{
	glActiveTexture(texture);
}

VITA_GL_EXPORT void glClientActiveTexture(GLenum texture)
{
	int unit = (int)texture - (int)GL_TEXTURE0;

	ensure_gl1_init();
	if (unit < 0 || unit > 1)
		unit = 0;
	g_gl1.client_tex_unit = unit;
}

VITA_GL_EXPORT void glClientActiveTextureARB(GLenum texture)
{
	glClientActiveTexture(texture);
}

VITA_GL_EXPORT void glMultiTexCoord2f(GLenum target, GLfloat s, GLfloat t)
{
	int unit = (int)target - (int)GL_TEXTURE0;

	ensure_gl1_init();
	if (unit < 0 || unit > 1)
		unit = 0;
	g_gl1.cur_uv[unit][0] = s;
	g_gl1.cur_uv[unit][1] = t;
}

VITA_GL_EXPORT void glMultiTexCoord2fARB(GLenum target, GLfloat s, GLfloat t)
{
	glMultiTexCoord2f(target, s, t);
}

VITA_GL_EXPORT void glMultiTexCoord2fv(GLenum target, const GLfloat *v)
{
	if (v)
		glMultiTexCoord2f(target, v[0], v[1]);
}

VITA_GL_EXPORT void glMultiTexCoord2fvARB(GLenum target, const GLfloat *v)
{
	if (v)
		glMultiTexCoord2f(target, v[0], v[1]);
}

VITA_GL_EXPORT void glMultiTexCoord2d(GLenum target, GLdouble s, GLdouble t)
{
	glMultiTexCoord2f(target, (GLfloat)s, (GLfloat)t);
}

VITA_GL_EXPORT void glMultiTexCoord2dARB(GLenum target, GLdouble s, GLdouble t)
{
	glMultiTexCoord2f(target, (GLfloat)s, (GLfloat)t);
}

VITA_GL_EXPORT void glMultiTexCoord2dv(GLenum target, const GLdouble *v)
{
	if (v)
		glMultiTexCoord2f(target, (GLfloat)v[0], (GLfloat)v[1]);
}

VITA_GL_EXPORT void glMultiTexCoord2dvARB(GLenum target, const GLdouble *v)
{
	if (v)
		glMultiTexCoord2f(target, (GLfloat)v[0], (GLfloat)v[1]);
}

VITA_GL_EXPORT void glMultiTexCoord2i(GLenum target, GLint s, GLint t)
{
	glMultiTexCoord2f(target, (GLfloat)s, (GLfloat)t);
}

VITA_GL_EXPORT void glMultiTexCoord2iARB(GLenum target, GLint s, GLint t)
{
	glMultiTexCoord2f(target, (GLfloat)s, (GLfloat)t);
}

VITA_GL_EXPORT void glMultiTexCoord2s(GLenum target, short s, short t)
{
	glMultiTexCoord2f(target, (GLfloat)s, (GLfloat)t);
}

VITA_GL_EXPORT void glMultiTexCoord2sARB(GLenum target, short s, short t)
{
	glMultiTexCoord2f(target, (GLfloat)s, (GLfloat)t);
}

VITA_GL_EXPORT void glGenBuffers(GLsizei n, GLuint *buffers)
{
	vita_gles2_gen_buffers(n, buffers);
}

VITA_GL_EXPORT void glGenBuffersARB(GLsizei n, GLuint *buffers)
{
	vita_gles2_gen_buffers(n, buffers);
}

VITA_GL_EXPORT void glDeleteBuffers(GLsizei n, const GLuint *buffers)
{
	GLsizei i;

	gl1_flush_batch();
	if (buffers) {
		for (i = 0; i < n; i++) {
			if (g_gl1.bound_array_buf == buffers[i])
				g_gl1.bound_array_buf = 0U;
			if (g_gl1.bound_elem_buf == buffers[i])
				g_gl1.bound_elem_buf = 0U;
		}
	}
	vita_gles2_delete_buffers(n, buffers);
}

VITA_GL_EXPORT void glDeleteBuffersARB(GLsizei n, const GLuint *buffers)
{
	glDeleteBuffers(n, buffers);
}

VITA_GL_EXPORT void glBindBuffer(GLenum target, GLuint buffer)
{
	ensure_gl1_init();
	gl1_flush_batch();
	if (target == GL_ARRAY_BUFFER)
		g_gl1.bound_array_buf = buffer;
	else if (target == GL_ELEMENT_ARRAY_BUFFER)
		g_gl1.bound_elem_buf = buffer;
	vita_gles2_bind_buffer(target, buffer);
}

VITA_GL_EXPORT void glBindBufferARB(GLenum target, GLuint buffer)
{
	glBindBuffer(target, buffer);
}

VITA_GL_EXPORT void glBufferData(GLenum target, ptrdiff_t size,
				 const void *data, GLenum usage)
{
	vita_gles2_buffer_data(target, size, data, usage);
}

VITA_GL_EXPORT void glBufferDataARB(GLenum target, ptrdiff_t size,
				    const void *data, GLenum usage)
{
	vita_gles2_buffer_data(target, size, data, usage);
}

VITA_GL_EXPORT void glBufferSubData(GLenum target, ptrdiff_t offset,
				    ptrdiff_t size, const void *data)
{
	vita_gles2_buffer_sub_data(target, offset, size, data);
}

VITA_GL_EXPORT void glBufferSubDataARB(GLenum target, ptrdiff_t offset,
				       ptrdiff_t size, const void *data)
{
	vita_gles2_buffer_sub_data(target, offset, size, data);
}

VITA_GL_EXPORT void glGetBufferParameteriv(GLenum target, GLenum pname,
					   GLint *params)
{
	vita_gles2_get_buffer_parameteriv(target, pname, params);
}

VITA_GL_EXPORT void glGetBufferParameterivARB(GLenum target, GLenum pname,
					      GLint *params)
{
	vita_gles2_get_buffer_parameteriv(target, pname, params);
}

VITA_GL_EXPORT GLboolean glIsBuffer(GLuint buffer)
{
	return vita_gles2_is_buffer(buffer);
}

VITA_GL_EXPORT GLboolean glIsBufferARB(GLuint buffer)
{
	return vita_gles2_is_buffer(buffer);
}

VITA_GL_EXPORT void glGetIntegerv(GLenum pname, GLint *params)
{
	ensure_gl1_init();
	if (!params)
		return;
	if (pname == GL_MAX_TEXTURE_UNITS) {
		*params = 2;
		return;
	}
	if (pname == GL_ACTIVE_TEXTURE) {
		*params = (GLint)(GL_TEXTURE0 + (GLenum)g_gl1.active_tex_unit);
		return;
	}
	if (pname == GL_CLIENT_ACTIVE_TEXTURE) {
		*params = (GLint)(GL_TEXTURE0 + (GLenum)g_gl1.client_tex_unit);
		return;
	}
	if (pname == GL_ARRAY_BUFFER_BINDING) {
		*params = (GLint)g_gl1.bound_array_buf;
		return;
	}
	if (pname == GL_ELEMENT_ARRAY_BUFFER_BINDING) {
		*params = (GLint)g_gl1.bound_elem_buf;
		return;
	}
	vita_gles2_get_integerv(pname, params);
}

VITA_GL_EXPORT void glGenerateMipmap(GLenum target)
{
	vita_gles2_generate_mipmap(target);
}

VITA_GL_EXPORT void glGenerateMipmapEXT(GLenum target)
{
	vita_gles2_generate_mipmap(target);
}

VITA_GL_EXPORT void glGenFramebuffers(GLsizei n, GLuint *framebuffers)
{
	vita_gles2_gen_framebuffers(n, framebuffers);
}

VITA_GL_EXPORT void glGenFramebuffersEXT(GLsizei n, GLuint *framebuffers)
{
	vita_gles2_gen_framebuffers(n, framebuffers);
}

VITA_GL_EXPORT void glGenFramebuffersARB(GLsizei n, GLuint *framebuffers)
{
	vita_gles2_gen_framebuffers(n, framebuffers);
}

VITA_GL_EXPORT void glDeleteFramebuffers(GLsizei n, const GLuint *framebuffers)
{
	gl1_flush_batch();
	vita_gles2_delete_framebuffers(n, framebuffers);
}

VITA_GL_EXPORT void glDeleteFramebuffersEXT(GLsizei n, const GLuint *framebuffers)
{
	gl1_flush_batch();
	vita_gles2_delete_framebuffers(n, framebuffers);
}

VITA_GL_EXPORT void glDeleteFramebuffersARB(GLsizei n, const GLuint *framebuffers)
{
	gl1_flush_batch();
	vita_gles2_delete_framebuffers(n, framebuffers);
}

VITA_GL_EXPORT GLboolean glIsFramebuffer(GLuint fb)
{
	return vita_gles2_is_framebuffer(fb);
}

VITA_GL_EXPORT GLboolean glIsFramebufferEXT(GLuint fb)
{
	return vita_gles2_is_framebuffer(fb);
}

VITA_GL_EXPORT GLboolean glIsFramebufferARB(GLuint fb)
{
	return vita_gles2_is_framebuffer(fb);
}

VITA_GL_EXPORT void glBindFramebuffer(GLenum target, GLuint framebuffer)
{
	gl1_flush_batch();
	vita_gles2_bind_framebuffer(target, framebuffer);
}

VITA_GL_EXPORT void glBindFramebufferEXT(GLenum target, GLuint framebuffer)
{
	gl1_flush_batch();
	vita_gles2_bind_framebuffer(target, framebuffer);
}

VITA_GL_EXPORT void glBindFramebufferARB(GLenum target, GLuint framebuffer)
{
	gl1_flush_batch();
	vita_gles2_bind_framebuffer(target, framebuffer);
}

VITA_GL_EXPORT void glFramebufferTexture2D(GLenum target, GLenum attachment,
					   GLenum textarget, GLuint texture,
					   GLint level)
{
	gl1_flush_batch();
	vita_gles2_framebuffer_texture_2d(target, attachment, textarget, texture, level);
}

VITA_GL_EXPORT void glFramebufferTexture2DEXT(GLenum target, GLenum attachment,
					      GLenum textarget, GLuint texture,
					      GLint level)
{
	gl1_flush_batch();
	vita_gles2_framebuffer_texture_2d(target, attachment, textarget, texture, level);
}

VITA_GL_EXPORT void glFramebufferTexture2DARB(GLenum target, GLenum attachment,
					      GLenum textarget, GLuint texture,
					      GLint level)
{
	gl1_flush_batch();
	vita_gles2_framebuffer_texture_2d(target, attachment, textarget, texture, level);
}

VITA_GL_EXPORT GLenum glCheckFramebufferStatus(GLenum target)
{
	gl1_flush_batch();
	return vita_gles2_check_framebuffer_status(target);
}

VITA_GL_EXPORT GLenum glCheckFramebufferStatusEXT(GLenum target)
{
	gl1_flush_batch();
	return vita_gles2_check_framebuffer_status(target);
}

VITA_GL_EXPORT GLenum glCheckFramebufferStatusARB(GLenum target)
{
	gl1_flush_batch();
	return vita_gles2_check_framebuffer_status(target);
}

VITA_GL_EXPORT void glGenRenderbuffers(GLsizei n, GLuint *renderbuffers)
{
	vita_gles2_gen_renderbuffers(n, renderbuffers);
}

VITA_GL_EXPORT void glGenRenderbuffersEXT(GLsizei n, GLuint *renderbuffers)
{
	vita_gles2_gen_renderbuffers(n, renderbuffers);
}

VITA_GL_EXPORT void glGenRenderbuffersARB(GLsizei n, GLuint *renderbuffers)
{
	vita_gles2_gen_renderbuffers(n, renderbuffers);
}

VITA_GL_EXPORT void glDeleteRenderbuffers(GLsizei n, const GLuint *renderbuffers)
{
	vita_gles2_delete_renderbuffers(n, renderbuffers);
}

VITA_GL_EXPORT void glDeleteRenderbuffersEXT(GLsizei n, const GLuint *renderbuffers)
{
	vita_gles2_delete_renderbuffers(n, renderbuffers);
}

VITA_GL_EXPORT void glDeleteRenderbuffersARB(GLsizei n, const GLuint *renderbuffers)
{
	vita_gles2_delete_renderbuffers(n, renderbuffers);
}

VITA_GL_EXPORT GLboolean glIsRenderbuffer(GLuint rb)
{
	return vita_gles2_is_renderbuffer(rb);
}

VITA_GL_EXPORT GLboolean glIsRenderbufferEXT(GLuint rb)
{
	return vita_gles2_is_renderbuffer(rb);
}

VITA_GL_EXPORT GLboolean glIsRenderbufferARB(GLuint rb)
{
	return vita_gles2_is_renderbuffer(rb);
}

VITA_GL_EXPORT void glBindRenderbuffer(GLenum target, GLuint renderbuffer)
{
	vita_gles2_bind_renderbuffer(target, renderbuffer);
}

VITA_GL_EXPORT void glBindRenderbufferEXT(GLenum target, GLuint renderbuffer)
{
	vita_gles2_bind_renderbuffer(target, renderbuffer);
}

VITA_GL_EXPORT void glBindRenderbufferARB(GLenum target, GLuint renderbuffer)
{
	vita_gles2_bind_renderbuffer(target, renderbuffer);
}

VITA_GL_EXPORT void glRenderbufferStorage(GLenum target, GLenum internalformat,
					  GLsizei width, GLsizei height)
{
	vita_gles2_renderbuffer_storage(target, internalformat, width, height);
}

VITA_GL_EXPORT void glRenderbufferStorageEXT(GLenum target, GLenum internalformat,
					     GLsizei width, GLsizei height)
{
	vita_gles2_renderbuffer_storage(target, internalformat, width, height);
}

VITA_GL_EXPORT void glRenderbufferStorageARB(GLenum target, GLenum internalformat,
					     GLsizei width, GLsizei height)
{
	vita_gles2_renderbuffer_storage(target, internalformat, width, height);
}

VITA_GL_EXPORT void glFramebufferRenderbuffer(GLenum target, GLenum attachment,
					      GLenum renderbuffertarget,
					      GLuint renderbuffer)
{
	gl1_flush_batch();
	vita_gles2_framebuffer_renderbuffer(target, attachment, renderbuffertarget, renderbuffer);
}

VITA_GL_EXPORT void glFramebufferRenderbufferEXT(GLenum target, GLenum attachment,
						 GLenum renderbuffertarget,
						 GLuint renderbuffer)
{
	gl1_flush_batch();
	vita_gles2_framebuffer_renderbuffer(target, attachment, renderbuffertarget, renderbuffer);
}

VITA_GL_EXPORT void glFramebufferRenderbufferARB(GLenum target, GLenum attachment,
						 GLenum renderbuffertarget,
						 GLuint renderbuffer)
{
	gl1_flush_batch();
	vita_gles2_framebuffer_renderbuffer(target, attachment, renderbuffertarget, renderbuffer);
}

VITA_GL_EXPORT void glAlphaFunc(GLenum func, GLclampf ref)
{
	ensure_gl1_init();
	gl1_flush_batch();
	vita_gles2_alpha_func(func, ref);
}

VITA_GL_EXPORT void glBlitFramebuffer(GLint srcX0, GLint srcY0, GLint srcX1,
				      GLint srcY1, GLint dstX0, GLint dstY0,
				      GLint dstX1, GLint dstY1,
				      GLbitfield mask, GLenum filter)
{
	gl1_flush_batch();
	vita_gles2_blit_framebuffer(srcX0, srcY0, srcX1, srcY1,
				    dstX0, dstY0, dstX1, dstY1, mask, filter);
}

VITA_GL_EXPORT void glBlitFramebufferEXT(GLint srcX0, GLint srcY0, GLint srcX1,
					 GLint srcY1, GLint dstX0, GLint dstY0,
					 GLint dstX1, GLint dstY1,
					 GLbitfield mask, GLenum filter)
{
	glBlitFramebuffer(srcX0, srcY0, srcX1, srcY1,
			  dstX0, dstY0, dstX1, dstY1, mask, filter);
}

VITA_GL_EXPORT void glFogf(GLenum pname, GLfloat param)
{
	ensure_gl1_init();
	if (g_gl1.fog_en)
		gl1_flush_batch();
	switch (pname) {
	case GL_FOG_MODE:    g_gl1.fog_mode = (GLenum)(GLint)param; break;
	case GL_FOG_DENSITY: g_gl1.fog_density = param; break;
	case GL_FOG_START:   g_gl1.fog_start = param; break;
	case GL_FOG_END:     g_gl1.fog_end = param; break;
	default: break;
	}
}

VITA_GL_EXPORT void glFogi(GLenum pname, GLint param)
{
	glFogf(pname, (GLfloat)param);
}

VITA_GL_EXPORT void glFogfv(GLenum pname, const GLfloat *params)
{
	if (!params)
		return;
	ensure_gl1_init();
	if (pname == GL_FOG_COLOR) {
		if (g_gl1.fog_en)
			gl1_flush_batch();
		memcpy(g_gl1.fog_color, params, 4 * sizeof(float));
		return;
	}
	glFogf(pname, params[0]);
}

VITA_GL_EXPORT void glFogiv(GLenum pname, const GLint *params)
{
	if (!params)
		return;
	ensure_gl1_init();
	if (pname == GL_FOG_COLOR) {
		float c[4] = {
			(float)params[0] / 2147483647.0f,
			(float)params[1] / 2147483647.0f,
			(float)params[2] / 2147483647.0f,
			(float)params[3] / 2147483647.0f,
		};
		glFogfv(GL_FOG_COLOR, c);
		return;
	}
	glFogf(pname, (GLfloat)params[0]);
}

VITA_GL_EXPORT void glPushAttrib(GLbitfield mask)
{
	struct gl1_attrib_frame *f;

	(void)mask;
	ensure_gl1_init();
	gl1_flush_batch();
	if (g_gl1.attrib_top >= MAX_ATTRIB_STACK)
		return;
	f = &g_gl1.attrib_stack[g_gl1.attrib_top++];
	f->tex2d_en[0] = g_gl1.tex2d_en[0];
	f->tex2d_en[1] = g_gl1.tex2d_en[1];
	f->lighting_en = g_gl1.lighting_en;
	f->fog_en = g_gl1.fog_en;
	f->blend_en = vita_gles2_is_enabled(GL_BLEND) ? 1 : 0;
	f->depth_en = vita_gles2_is_enabled(GL_DEPTH_TEST) ? 1 : 0;
	f->cull_en = vita_gles2_is_enabled(GL_CULL_FACE) ? 1 : 0;
	f->alpha_en = vita_gles2_is_enabled(GL_ALPHA_TEST) ? 1 : 0;
	memcpy(f->cur_col, g_gl1.cur_col, sizeof(f->cur_col));
	f->tex_env_mode[0] = g_gl1.tex_env_mode[0];
	f->tex_env_mode[1] = g_gl1.tex_env_mode[1];
	f->tex_rgb_scale[0] = g_gl1.tex_rgb_scale[0];
	f->tex_rgb_scale[1] = g_gl1.tex_rgb_scale[1];
	f->fog_mode = g_gl1.fog_mode;
	f->fog_density = g_gl1.fog_density;
	f->fog_start = g_gl1.fog_start;
	f->fog_end = g_gl1.fog_end;
	memcpy(f->fog_color, g_gl1.fog_color, sizeof(f->fog_color));
}

VITA_GL_EXPORT void glPopAttrib(void)
{
	const struct gl1_attrib_frame *f;

	ensure_gl1_init();
	gl1_flush_batch();
	if (g_gl1.attrib_top <= 0)
		return;
	f = &g_gl1.attrib_stack[--g_gl1.attrib_top];
	g_gl1.tex2d_en[0] = f->tex2d_en[0];
	g_gl1.tex2d_en[1] = f->tex2d_en[1];
	g_gl1.lighting_en = f->lighting_en;
	g_gl1.fog_en = f->fog_en;
	if (f->blend_en) vita_gles2_enable(GL_BLEND); else vita_gles2_disable(GL_BLEND);
	if (f->depth_en) vita_gles2_enable(GL_DEPTH_TEST); else vita_gles2_disable(GL_DEPTH_TEST);
	if (f->cull_en) vita_gles2_enable(GL_CULL_FACE); else vita_gles2_disable(GL_CULL_FACE);
	if (f->alpha_en) vita_gles2_enable(GL_ALPHA_TEST); else vita_gles2_disable(GL_ALPHA_TEST);
	memcpy(g_gl1.cur_col, f->cur_col, sizeof(g_gl1.cur_col));
	g_gl1.tex_env_mode[0] = f->tex_env_mode[0];
	g_gl1.tex_env_mode[1] = f->tex_env_mode[1];
	g_gl1.tex_rgb_scale[0] = f->tex_rgb_scale[0];
	g_gl1.tex_rgb_scale[1] = f->tex_rgb_scale[1];
	g_gl1.fog_mode = f->fog_mode;
	g_gl1.fog_density = f->fog_density;
	g_gl1.fog_start = f->fog_start;
	g_gl1.fog_end = f->fog_end;
	memcpy(g_gl1.fog_color, f->fog_color, sizeof(g_gl1.fog_color));
}

VITA_GL_EXPORT void glGetFloatv(GLenum pname, GLfloat *params)
{
	ensure_gl1_init();
	if (!params)
		return;
	if (pname == GL_MODELVIEW_MATRIX) {
		memcpy(params, g_gl1.mv_stack[g_gl1.mv_top], 16 * sizeof(float));
		return;
	}
	if (pname == GL_PROJECTION_MATRIX) {
		memcpy(params, g_gl1.pr_stack[g_gl1.pr_top], 16 * sizeof(float));
		return;
	}
	if (pname == GL_TEXTURE_MATRIX) {
		int u = g_gl1.active_tex_unit;
		memcpy(params, g_gl1.tx_stack[u][g_gl1.tx_top[u]], 16 * sizeof(float));
		return;
	}
	if (pname == GL_CURRENT_COLOR) {
		memcpy(params, g_gl1.cur_col, 4 * sizeof(float));
		return;
	}
	if (pname == GL_FOG_COLOR) {
		memcpy(params, g_gl1.fog_color, 4 * sizeof(float));
		return;
	}
	vita_gles2_get_floatv(pname, params);
}

VITA_GL_EXPORT void glCopyTexImage2D(GLenum target, GLint level,
				     GLenum internalformat, GLint x, GLint y,
				     GLsizei width, GLsizei height, GLint border)
{
	gl1_flush_batch();
	vita_gles2_copy_tex_image_2d(target, level, internalformat, x, y,
				     width, height, border);
}

VITA_GL_EXPORT void glCopyTexSubImage2D(GLenum target, GLint level,
					GLint xoffset, GLint yoffset, GLint x,
					GLint y, GLsizei width, GLsizei height)
{
	gl1_flush_batch();
	vita_gles2_copy_tex_sub_image_2d(target, level, xoffset, yoffset, x, y,
					 width, height);
}

VITA_GL_EXPORT void glPolygonOffset(GLfloat factor, GLfloat units)
{
	gl1_flush_batch();
	vita_gles2_polygon_offset(factor, units);
}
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
	float *m = cur_mat();

	if (g_gl1.cur_list > 0U && !g_gl1.replaying_list) {
		dlist_record_op(DL_OP_LOAD_IDENT, 0U, 0U, NULL);
		if (g_gl1.list_mode == GL_COMPILE)
			return;
	}
	m4_ident(m);
	if (g_gl1.mat_mode == GL_TEXTURE)
		g_gl1.tx_is_ident[g_gl1.active_tex_unit] = 1;
}

VITA_GL_EXPORT void glLoadMatrixf(const GLfloat *m)
{
	float *c = cur_mat();

	if (m) {
		memcpy(c, m, 16 * sizeof(float));
		if (g_gl1.mat_mode == GL_TEXTURE)
			g_gl1.tx_is_ident[g_gl1.active_tex_unit] = m4_is_ident(c);
	}
}

VITA_GL_EXPORT void glMultMatrixf(const GLfloat *m)
{
	float *c = cur_mat();

	if (!m)
		return;
	if (g_gl1.cur_list > 0U && !g_gl1.replaying_list) {
		dlist_record_op(DL_OP_MULT_MAT, 0U, 0U, m);
		if (g_gl1.list_mode == GL_COMPILE)
			return;
	}
	m4_mul_cm(c, c, m);
	if (g_gl1.mat_mode == GL_TEXTURE)
		g_gl1.tx_is_ident[g_gl1.active_tex_unit] = m4_is_ident(c);
}

VITA_GL_EXPORT void glPushMatrix(void)
{
	ensure_gl1_init();
	if (g_gl1.cur_list > 0U && !g_gl1.replaying_list) {
		dlist_record_op(DL_OP_PUSH_MAT, 0U, 0U, NULL);
		if (g_gl1.list_mode == GL_COMPILE)
			return;
	}
	if (g_gl1.mat_mode == GL_PROJECTION && g_gl1.pr_top < 7) {
		memcpy(g_gl1.pr_stack[g_gl1.pr_top + 1],
		       g_gl1.pr_stack[g_gl1.pr_top], 64);
		g_gl1.pr_top++;
	} else if (g_gl1.mat_mode == GL_MODELVIEW && g_gl1.mv_top < 15) {
		memcpy(g_gl1.mv_stack[g_gl1.mv_top + 1],
		       g_gl1.mv_stack[g_gl1.mv_top], 64);
		g_gl1.mv_top++;
	} else if (g_gl1.mat_mode == GL_TEXTURE) {
		int u = g_gl1.active_tex_unit;

		if (g_gl1.tx_top[u] < 3) {
			memcpy(g_gl1.tx_stack[u][g_gl1.tx_top[u] + 1],
			       g_gl1.tx_stack[u][g_gl1.tx_top[u]], 64);
			g_gl1.tx_top[u]++;
		}
	}
}

VITA_GL_EXPORT void glPopMatrix(void)
{
	ensure_gl1_init();
	if (g_gl1.cur_list > 0U && !g_gl1.replaying_list) {
		dlist_record_op(DL_OP_POP_MAT, 0U, 0U, NULL);
		if (g_gl1.list_mode == GL_COMPILE)
			return;
	}
	gl1_flush_batch();
	if (g_gl1.mat_mode == GL_PROJECTION && g_gl1.pr_top > 0) {
		g_gl1.pr_top--;
	} else if (g_gl1.mat_mode == GL_MODELVIEW && g_gl1.mv_top > 0) {
		g_gl1.mv_top--;
	} else if (g_gl1.mat_mode == GL_TEXTURE) {
		int u = g_gl1.active_tex_unit;

		if (g_gl1.tx_top[u] > 0)
			g_gl1.tx_top[u]--;
		g_gl1.tx_is_ident[u] = m4_is_ident(g_gl1.tx_stack[u][g_gl1.tx_top[u]]);
	}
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

VITA_GL_EXPORT void glLightf(GLenum light, GLenum pname, GLfloat param)
{
	(void)light; (void)pname; (void)param;
}

VITA_GL_EXPORT void glMaterialf(GLenum face, GLenum pname, GLfloat param)
{
	(void)face; (void)pname; (void)param;
}

VITA_GL_EXPORT void glLightModelf(GLenum pname, GLfloat param)
{
	(void)pname; (void)param;
}

VITA_GL_EXPORT void glLightModelfv(GLenum pname, const GLfloat *params)
{
	(void)pname; (void)params;
}

VITA_GL_EXPORT void glClipPlanef(GLenum plane, const GLfloat *equation)
{
	(void)plane; (void)equation;
}

/* Immediate Mode Attributes & Vertices */
VITA_GL_EXPORT void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
	ensure_gl1_init();
	if (g_gl1.cur_list > 0U && !g_gl1.replaying_list) {
		float c[4] = {r, g, b, a};
		dlist_record_op(DL_OP_COLOR, 0U, 0U, c);
		if (g_gl1.list_mode == GL_COMPILE)
			return;
	}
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
	g_gl1.cur_uv[0][0] = s;
	g_gl1.cur_uv[0][1] = t;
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
	if (g_gl1.tex2d_en[0] &&
	    (g_gl1.tex_env_mode[0] == GL_REPLACE || g_gl1.tex_env_mode[0] == GL_DECAL)) {
		v->r = 1.0f;
		v->g = 1.0f;
		v->b = 1.0f;
		v->a = (g_gl1.tex_env_mode[0] == GL_REPLACE) ? 1.0f : g_gl1.cur_col[3];
	} else {
		v->r = g_gl1.cur_col[0];
		v->g = g_gl1.cur_col[1];
		v->b = g_gl1.cur_col[2];
		v->a = g_gl1.cur_col[3];
	}
	v->u = g_gl1.cur_uv[0][0];
	v->v = g_gl1.cur_uv[0][1];
	v->u1 = g_gl1.cur_uv[1][0];
	v->v1 = g_gl1.cur_uv[1][1];
	if (!g_gl1.tx_is_ident[0]) {
		const float *m = g_gl1.tx_stack[0][g_gl1.tx_top[0]];
		float u0 = v->u, v0 = v->v;

		v->u = m[0] * u0 + m[4] * v0 + m[12];
		v->v = m[1] * u0 + m[5] * v0 + m[13];
	}
	if (!g_gl1.tx_is_ident[1]) {
		const float *m = g_gl1.tx_stack[1][g_gl1.tx_top[1]];
		float u1 = v->u1, v1 = v->v1;

		v->u1 = m[0] * u1 + m[4] * v1 + m[12];
		v->v1 = m[1] * u1 + m[5] * v1 + m[13];
	}
	if (g_gl1.fog_en) {
		const float *mv = g_gl1.mv_stack[g_gl1.mv_top];
		float ez = fabsf(mv[2] * x + mv[6] * y + mv[10] * z + mv[14]);
		float f = 1.0f;

		if (g_gl1.fog_mode == GL_LINEAR) {
			float denom = g_gl1.fog_end - g_gl1.fog_start;

			f = (fabsf(denom) > 1e-6f) ? ((g_gl1.fog_end - ez) / denom) : 1.0f;
		} else if (g_gl1.fog_mode == GL_EXP2) {
			float d = g_gl1.fog_density * ez;

			f = expf(-(d * d));
		} else {
			f = expf(-(g_gl1.fog_density * ez));
		}
		if (f < 0.0f) f = 0.0f;
		if (f > 1.0f) f = 1.0f;
		v->r = v->r * f + g_gl1.fog_color[0] * (1.0f - f);
		v->g = v->g * f + g_gl1.fog_color[1] * (1.0f - f);
		v->b = v->b * f + g_gl1.fog_color[2] * (1.0f - f);
	}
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
			       g_gl1.tex2d_en[0], g_gl1.tex2d_en[1],
			       gl1_is_mtex2x(), g_gl1.mat_diffuse);
		return;
	}

	if (tri_verts <= 0)
		return;

	if (g_gl1.batch_cnt > 0 &&
	    (g_gl1.batch_lit != g_gl1.lighting_en ||
	     g_gl1.batch_tex2d0 != g_gl1.tex2d_en[0] ||
	     g_gl1.batch_tex2d1 != g_gl1.tex2d_en[1] ||
	     g_gl1.batch_mtex2x != gl1_is_mtex2x() ||
	     (g_gl1.lighting_en &&
	      memcmp(g_gl1.batch_mat, g_gl1.mat_diffuse, 16) != 0) ||
	     g_gl1.batch_cnt + tri_verts > MAX_BATCH_VERTS)) {
		gl1_flush_batch();
	}

	if (tri_verts > MAX_BATCH_VERTS) {
		draw_vtx_batch(src, 0, cnt, mode, g_gl1.lighting_en,
			       g_gl1.tex2d_en[0], g_gl1.tex2d_en[1],
			       gl1_is_mtex2x(), g_gl1.mat_diffuse);
		return;
	}

	if (g_gl1.batch_cnt == 0) {
		g_gl1.batch_lit = g_gl1.lighting_en;
		g_gl1.batch_tex2d0 = g_gl1.tex2d_en[0];
		g_gl1.batch_tex2d1 = g_gl1.tex2d_en[1];
		g_gl1.batch_mtex2x = gl1_is_mtex2x();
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
				int bidx = dl->num_batches++;
				struct gl1_dlist_batch *b = &dl->batches[bidx];

				memcpy(dl->verts + dl->num_verts, g_gl1.imm_buf,
				       (size_t)g_gl1.imm_cnt * sizeof(struct gl1_vtx));
				b->mode = g_gl1.imm_mode;
				b->first = dl->num_verts;
				b->count = g_gl1.imm_cnt;
				b->lit = 1;
				memcpy(b->mat_rgba, g_gl1.mat_diffuse, 16);
				dl->num_verts += g_gl1.imm_cnt;
				dlist_record_op(DL_OP_BATCH, 0U, (GLuint)bidx, NULL);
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
	g_gl1.lists[list].num_ops = 0;
	g_gl1.cur_list = list;
	g_gl1.list_mode = mode;
}

VITA_GL_EXPORT void glEndList(void)
{
	g_gl1.cur_list = 0U;
}

VITA_GL_EXPORT GLboolean glIsList(GLuint list)
{
	return (list > 0U && list < MAX_DLISTS && g_gl1.lists[list].used)
		   ? 1 : 0;
}

VITA_GL_EXPORT void glListBase(GLuint base)
{
	g_gl1.list_base = base;
}

VITA_GL_EXPORT void glCallList(GLuint list)
{
	struct gl1_dlist *dl;
	int i;

	gl1_flush_batch();
	if (list == 0U || list >= MAX_DLISTS || !g_gl1.lists[list].used)
		return;
	dl = &g_gl1.lists[list];
	g_gl1.replaying_list++;
	if (dl->num_ops > 0) {
		for (i = 0; i < dl->num_ops; i++) {
			const struct gl1_dlist_op *op = &dl->ops[i];

			switch (op->type) {
			case DL_OP_BATCH:
				if ((int)op->id < dl->num_batches) {
					struct gl1_dlist_batch *b = &dl->batches[op->id];
					draw_vtx_batch(dl->verts, b->first, b->count,
						       b->mode, b->lit, 0, 0, 0,
						       b->mat_rgba);
				}
				break;
			case DL_OP_ENABLE:
				glEnable(op->target);
				break;
			case DL_OP_DISABLE:
				glDisable(op->target);
				break;
			case DL_OP_BIND_TEX:
				glBindTexture(op->target, op->id);
				break;
			case DL_OP_PUSH_MAT:
				glPushMatrix();
				break;
			case DL_OP_POP_MAT:
				glPopMatrix();
				break;
			case DL_OP_LOAD_IDENT:
				glLoadIdentity();
				break;
			case DL_OP_MULT_MAT:
				glMultMatrixf(op->m);
				break;
			case DL_OP_COLOR:
				glColor4f(op->m[0], op->m[1], op->m[2], op->m[3]);
				break;
			}
		}
	} else {
		for (i = 0; i < dl->num_batches; i++) {
			struct gl1_dlist_batch *b = &dl->batches[i];

			draw_vtx_batch(dl->verts, b->first, b->count, b->mode,
				       b->lit, 0, 0, 0, b->mat_rgba);
		}
	}
	g_gl1.replaying_list--;
}

VITA_GL_EXPORT void glCallLists(GLsizei n, GLenum type, const void *lists)
{
	GLsizei i;

	if (!lists || n <= 0)
		return;
	for (i = 0; i < n; i++) {
		GLuint off = 0U;

		switch (type) {
		case 0x1401: /* GL_UNSIGNED_BYTE */
			off = ((const uint8_t *)lists)[i];
			break;
		case 0x1400: /* GL_BYTE */
			off = (GLuint)((const int8_t *)lists)[i];
			break;
		case 0x1403: /* GL_UNSIGNED_SHORT */
			off = ((const uint16_t *)lists)[i];
			break;
		case 0x1402: /* GL_SHORT */
			off = (GLuint)((const int16_t *)lists)[i];
			break;
		case 0x1405: /* GL_UNSIGNED_INT */
			off = ((const uint32_t *)lists)[i];
			break;
		case 0x1404: /* GL_INT */
			off = (GLuint)((const int32_t *)lists)[i];
			break;
		default:
			off = ((const uint8_t *)lists)[i];
			break;
		}
		glCallList(g_gl1.list_base + off);
	}
}

VITA_GL_EXPORT void glDeleteLists(GLuint list, GLsizei range)
{
	GLsizei i;

	for (i = 0; i < range; i++) {
		GLuint id = list + (GLuint)i;

		if (id > 0U && id < MAX_DLISTS) {
			free(g_gl1.lists[id].verts);
			free(g_gl1.lists[id].ops);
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
	else if (cap == GL_TEXTURE_COORD_ARRAY) g_gl1.ca_uv_en[g_gl1.client_tex_unit] = 1;
	else if (cap == GL_NORMAL_ARRAY) g_gl1.ca_nrm_en = 1;
}

VITA_GL_EXPORT void glDisableClientState(GLenum cap)
{
	gl1_flush_batch();
	if (cap == GL_VERTEX_ARRAY) g_gl1.ca_vtx_en = 0;
	else if (cap == GL_COLOR_ARRAY) g_gl1.ca_col_en = 0;
	else if (cap == GL_TEXTURE_COORD_ARRAY) g_gl1.ca_uv_en[g_gl1.client_tex_unit] = 0;
	else if (cap == GL_NORMAL_ARRAY) g_gl1.ca_nrm_en = 0;
}

VITA_GL_EXPORT void glVertexPointer(GLint sz, GLenum t, GLsizei st, const void *p)
{
	g_gl1.ca_vtx_sz = sz; g_gl1.ca_vtx_type = t; g_gl1.ca_vtx_st = st; g_gl1.ca_vtx_p = p;
	g_gl1.ca_vtx_vbo = g_gl1.bound_array_buf;
}

VITA_GL_EXPORT void glColorPointer(GLint sz, GLenum t, GLsizei st, const void *p)
{
	g_gl1.ca_col_sz = sz; g_gl1.ca_col_type = t; g_gl1.ca_col_st = st; g_gl1.ca_col_p = p;
	g_gl1.ca_col_vbo = g_gl1.bound_array_buf;
}

VITA_GL_EXPORT void glTexCoordPointer(GLint sz, GLenum t, GLsizei st, const void *p)
{
	int u = g_gl1.client_tex_unit;

	g_gl1.ca_uv_sz[u] = sz; g_gl1.ca_uv_type[u] = t; g_gl1.ca_uv_st[u] = st; g_gl1.ca_uv_p[u] = p;
	g_gl1.ca_uv_vbo[u] = g_gl1.bound_array_buf;
}

VITA_GL_EXPORT void glNormalPointer(GLenum t, GLsizei st, const void *p)
{
	g_gl1.ca_nrm_type = t; g_gl1.ca_nrm_st = st; g_gl1.ca_nrm_p = p;
	g_gl1.ca_nrm_vbo = g_gl1.bound_array_buf;
}

static void setup_client_arrays(void)
{
	int lit = (g_gl1.lighting_en && g_gl1.ca_nrm_en);
	int tex0 = g_gl1.tex2d_en[0];
	int tex1 = g_gl1.tex2d_en[1];
	GLuint cur_vbo = g_gl1.bound_array_buf;

	prepare_ffp_prog(lit, tex0, tex1, gl1_is_mtex2x(), g_gl1.mat_diffuse);
	if (cur_vbo != g_gl1.ca_vtx_vbo) {
		vita_gles2_bind_buffer(GL_ARRAY_BUFFER, g_gl1.ca_vtx_vbo);
		cur_vbo = g_gl1.ca_vtx_vbo;
	}
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, g_gl1.ca_vtx_sz ? g_gl1.ca_vtx_sz : 3,
			      g_gl1.ca_vtx_type ? g_gl1.ca_vtx_type : GL_FLOAT,
			      0, g_gl1.ca_vtx_st, g_gl1.ca_vtx_p);
	if (lit) {
		glDisableVertexAttribArray(1);
		glDisableVertexAttribArray(2);
		glDisableVertexAttribArray(4);
		if (cur_vbo != g_gl1.ca_nrm_vbo) {
			vita_gles2_bind_buffer(GL_ARRAY_BUFFER, g_gl1.ca_nrm_vbo);
			cur_vbo = g_gl1.ca_nrm_vbo;
		}
		glEnableVertexAttribArray(3);
		glVertexAttribPointer(3, 3,
				      g_gl1.ca_nrm_type ? g_gl1.ca_nrm_type : GL_FLOAT,
				      1, g_gl1.ca_nrm_st, g_gl1.ca_nrm_p);
	} else {
		glDisableVertexAttribArray(3);
		if (g_gl1.ca_col_en && (g_gl1.ca_col_p || g_gl1.ca_col_vbo != 0U)) {
			GLboolean norm = (g_gl1.ca_col_type == GL_UNSIGNED_BYTE) ? 1 : 0;

			if (cur_vbo != g_gl1.ca_col_vbo) {
				vita_gles2_bind_buffer(GL_ARRAY_BUFFER, g_gl1.ca_col_vbo);
				cur_vbo = g_gl1.ca_col_vbo;
			}
			glEnableVertexAttribArray(1);
			glVertexAttribPointer(1, g_gl1.ca_col_sz ? g_gl1.ca_col_sz : 4,
					      g_gl1.ca_col_type ? g_gl1.ca_col_type : GL_FLOAT,
					      norm, g_gl1.ca_col_st, g_gl1.ca_col_p);
		} else {
			glDisableVertexAttribArray(1);
			if (tex0 &&
			    (g_gl1.tex_env_mode[0] == GL_REPLACE || g_gl1.tex_env_mode[0] == GL_DECAL))
				glVertexAttrib4f(1, 1.0f, 1.0f, 1.0f, 1.0f);
			else
				glVertexAttrib4f(1, g_gl1.cur_col[0], g_gl1.cur_col[1],
						 g_gl1.cur_col[2], g_gl1.cur_col[3]);
		}
		if ((tex0 || tex1)) {
			int u_main = tex0 ? 0 : 1;

			if (g_gl1.ca_uv_en[u_main] &&
			    (g_gl1.ca_uv_p[u_main] || g_gl1.ca_uv_vbo[u_main] != 0U)) {
				if (cur_vbo != g_gl1.ca_uv_vbo[u_main]) {
					vita_gles2_bind_buffer(GL_ARRAY_BUFFER, g_gl1.ca_uv_vbo[u_main]);
					cur_vbo = g_gl1.ca_uv_vbo[u_main];
				}
				glEnableVertexAttribArray(2);
				glVertexAttribPointer(2, g_gl1.ca_uv_sz[u_main] ? g_gl1.ca_uv_sz[u_main] : 2,
						      g_gl1.ca_uv_type[u_main] ? g_gl1.ca_uv_type[u_main] : GL_FLOAT,
						      0, g_gl1.ca_uv_st[u_main], g_gl1.ca_uv_p[u_main]);
			} else {
				glDisableVertexAttribArray(2);
			}
			if (tex0 && tex1 && g_gl1.ca_uv_en[1] &&
			    (g_gl1.ca_uv_p[1] || g_gl1.ca_uv_vbo[1] != 0U)) {
				if (cur_vbo != g_gl1.ca_uv_vbo[1]) {
					vita_gles2_bind_buffer(GL_ARRAY_BUFFER, g_gl1.ca_uv_vbo[1]);
					cur_vbo = g_gl1.ca_uv_vbo[1];
				}
				glEnableVertexAttribArray(4);
				glVertexAttribPointer(4, g_gl1.ca_uv_sz[1] ? g_gl1.ca_uv_sz[1] : 2,
						      g_gl1.ca_uv_type[1] ? g_gl1.ca_uv_type[1] : GL_FLOAT,
						      0, g_gl1.ca_uv_st[1], g_gl1.ca_uv_p[1]);
			} else {
				glDisableVertexAttribArray(4);
			}
		} else {
			glDisableVertexAttribArray(2);
			glDisableVertexAttribArray(4);
		}
	}
	if (cur_vbo != g_gl1.bound_array_buf)
		vita_gles2_bind_buffer(GL_ARRAY_BUFFER, g_gl1.bound_array_buf);
}

VITA_GL_EXPORT void glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
	gl1_flush_batch();
	if (g_gl1.ca_vtx_en && (g_gl1.ca_vtx_p || g_gl1.ca_vtx_vbo != 0U)) {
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
	if (g_gl1.ca_vtx_en && (g_gl1.ca_vtx_p || g_gl1.ca_vtx_vbo != 0U)) {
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
