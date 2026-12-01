/* SPDX-License-Identifier: MIT */
/*
 * vita_gl1.c - OpenGL 1.x/2.x + GLX-over-EGL Compatibility Layer (libGL.so.1)
 *
 * Translates fixed-function OpenGL 1.x/2.x matrix stacks, immediate mode
 * (glBegin/glEnd, including GL_QUADS and GL_QUAD_STRIP), client arrays,
 * display lists (glNewList/glCallList for glxgears), and X11 GLX calls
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
typedef double GLdouble;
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
extern void glDrawArrays(GLenum mode, GLint first, GLsizei count);
extern void glEnable(GLenum cap);
extern void glDisable(GLenum cap);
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
extern unsigned int eglDestroySurface(EGLDisplay d, EGLSurface s);
extern unsigned int eglDestroyContext(EGLDisplay d, EGLContext c);
extern void *eglGetProcAddress(const char *name);

#define GL_TRIANGLES		0x0004
#define GL_TRIANGLE_STRIP	0x0005
#define GL_TRIANGLE_FAN		0x0006
#define GL_QUADS		0x0007
#define GL_QUAD_STRIP		0x0008
#define GL_POLYGON		0x0009

#define GL_TEXTURE_2D		0x0DE1
#define GL_FLOAT		0x1406
#define GL_MODELVIEW		0x1700
#define GL_PROJECTION		0x1701
#define GL_TEXTURE		0x1702
#define GL_LIGHTING		0x0B50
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

#define MAX_IMM_VERTS		16384
#define MAX_DLISTS		128
#define MAX_DLIST_CMDS		64

struct gl1_vtx {
	float x, y, z;
	float nx, ny, nz;
	float r, g, b, a;
	float u, v;
};

struct gl1_dlist_Batch {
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
	struct gl1_dlist_Batch batches[MAX_DLIST_CMDS];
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
	float cur_col[4];
	float cur_nrm[3];
	float cur_uv[2];
	float light_pos[4];
	float mat_diffuse[4];

	/* Immediate mode */
	GLenum imm_mode;
	struct gl1_vtx imm_buf[MAX_IMM_VERTS];
	int imm_cnt;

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

static float *cur_mat(void)
{
	ensure_gl1_init();
	if (g_gl1.mat_mode == GL_PROJECTION)
		return g_gl1.pr_stack[g_gl1.pr_top];
	if (g_gl1.mat_mode == GL_TEXTURE)
		return g_gl1.tx_stack[g_gl1.tx_top];
	return g_gl1.mv_stack[g_gl1.mv_top];
}

static void prepare_ffp_prog(int lit, const float mat_rgba[4])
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
	} else if (g_gl1.tex2d_en) {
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
	if (pname == GL_POSITION && params)
		memcpy(g_gl1.light_pos, params, 4 * sizeof(float));
}

VITA_GL_EXPORT void glMaterialfv(GLenum face, GLenum pname, const GLfloat *params)
{
	(void)face;
	ensure_gl1_init();
	if ((pname == GL_AMBIENT_AND_DIFFUSE || pname == GL_DIFFUSE) && params)
		memcpy(g_gl1.mat_diffuse, params, 4 * sizeof(float));
}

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

VITA_GL_EXPORT void glColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a)
{
	glColor4f(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
}

VITA_GL_EXPORT void glNormal3f(GLfloat nx, GLfloat ny, GLfloat nz)
{
	ensure_gl1_init();
	g_gl1.cur_nrm[0] = nx; g_gl1.cur_nrm[1] = ny; g_gl1.cur_nrm[2] = nz;
}

VITA_GL_EXPORT void glTexCoord2f(GLfloat s, GLfloat t)
{
	ensure_gl1_init();
	g_gl1.cur_uv[0] = s; g_gl1.cur_uv[1] = t;
}

VITA_GL_EXPORT void glBegin(GLenum mode)
{
	ensure_gl1_init();
	g_gl1.imm_mode = mode;
	g_gl1.imm_cnt = 0;
}

VITA_GL_EXPORT void glVertex3f(GLfloat x, GLfloat y, GLfloat z)
{
	if (g_gl1.imm_cnt >= MAX_IMM_VERTS)
		return;
	struct gl1_vtx *v = &g_gl1.imm_buf[g_gl1.imm_cnt++];

	v->x = x; v->y = y; v->z = z;
	v->nx = g_gl1.cur_nrm[0]; v->ny = g_gl1.cur_nrm[1]; v->nz = g_gl1.cur_nrm[2];
	v->r = g_gl1.cur_col[0]; v->g = g_gl1.cur_col[1];
	v->b = g_gl1.cur_col[2]; v->a = g_gl1.cur_col[3];
	v->u = g_gl1.cur_uv[0];  v->v = g_gl1.cur_uv[1];
}

VITA_GL_EXPORT void glVertex2f(GLfloat x, GLfloat y) { glVertex3f(x, y, 0.0f); }
VITA_GL_EXPORT void glVertex2i(GLint x, GLint y) { glVertex3f((float)x, (float)y, 0.0f); }

static void draw_vtx_batch(const struct gl1_vtx *verts, int first, int count,
			   GLenum mode, int lit, const float mat_rgba[4])
{
	const struct gl1_vtx *base = verts + first;

	prepare_ffp_prog(lit, mat_rgba);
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
		if (g_gl1.tex2d_en) {
			glEnableVertexAttribArray(2);
			glVertexAttribPointer(2, 2, GL_FLOAT, 0, sizeof(struct gl1_vtx), &base->u);
		} else {
			glDisableVertexAttribArray(2);
		}
	}
	glDrawArrays(normalize_gl1_mode(mode), 0, count);
}

VITA_GL_EXPORT void glEnd(void)
{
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
				struct gl1_dlist_Batch *b = &dl->batches[dl->num_batches++];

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

	draw_vtx_batch(g_gl1.imm_buf, 0, g_gl1.imm_cnt, g_gl1.imm_mode,
		       g_gl1.lighting_en, g_gl1.mat_diffuse);
	g_gl1.imm_cnt = 0;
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

	if (list == 0U || list >= MAX_DLISTS || !g_gl1.lists[list].used)
		return;
	dl = &g_gl1.lists[list];
	for (i = 0; i < dl->num_batches; i++) {
		struct gl1_dlist_Batch *b = &dl->batches[i];

		draw_vtx_batch(dl->verts, b->first, b->count, b->mode,
			       b->lit, b->mat_rgba);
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
	if (cap == GL_VERTEX_ARRAY) g_gl1.ca_vtx_en = 1;
	else if (cap == GL_COLOR_ARRAY) g_gl1.ca_col_en = 1;
	else if (cap == GL_TEXTURE_COORD_ARRAY) g_gl1.ca_uv_en = 1;
	else if (cap == GL_NORMAL_ARRAY) g_gl1.ca_nrm_en = 1;
}

VITA_GL_EXPORT void glDisableClientState(GLenum cap)
{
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

/* GLX-over-EGL X11 Bridge (enables glxgears & native X11 OpenGL apps) */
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

static EGLDisplay g_glx_edpy;
static EGLConfig g_glx_ecfg;
static uintptr_t g_glx_last_win;
static EGLSurface g_glx_esurf;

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
	return "GLX_ARB_get_proc_address GLX_EXT_swap_control";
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
	if (!fn_match(dpy, screen, 24, 4 /* TrueColor */, vi)) {
		free(vi);
		return NULL;
	}
	return vi;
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

VITA_GL_EXPORT void glXDestroyContext(void *dpy, void *ctx)
{
	(void)dpy;
	if (g_glx_edpy && ctx)
		eglDestroyContext(g_glx_edpy, ctx);
}

VITA_GL_EXPORT int glXMakeCurrent(void *dpy, unsigned long drawable, void *ctx)
{
	(void)dpy;
	if (!g_glx_edpy)
		return 0;
	if (!ctx) {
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
	return (int)eglMakeCurrent(g_glx_edpy, g_glx_esurf, g_glx_esurf, ctx);
}

VITA_GL_EXPORT void glXSwapBuffers(void *dpy, unsigned long drawable)
{
	(void)dpy; (void)drawable;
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
