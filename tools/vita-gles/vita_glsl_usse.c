/* SPDX-License-Identifier: MIT */
/*
 * vita_glsl_usse.c - GLSL ES 1.00 to PowerVR SGX543MP4+ USSE2 Fragment Compiler
 *
 * Parses GLSL ES 1.00 fragment shaders into a constant-folded, MAD-fused scalar
 * expression DAG and lowers gl_FragColor onto SGX543 rev 216 USSE2 (PHAS,
 * LIMM, VMAD, VPCKUNPCK, SOP2).
 */

#include "vita_glsl_usse.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------------------- */
/* SGX543 rev 216 USSE2 Binary Emitter                                        */
/* -------------------------------------------------------------------------- */

enum usse_bank {
	UB_R = 0,
	UB_PA = 2,
	UB_SA = 3,
	UB_C0 = 4,
	UB_C1 = 5
};

struct usse_buf {
	uint32_t *words;
	uint32_t dwords;
	uint32_t max_dwords;
	int overflow;
};

static uint32_t f2u(float f)
{
	uint32_t u;

	memcpy(&u, &f, 4U);
	return u;
}

static void emit_inst(struct usse_buf *b, uint32_t w0, uint32_t w1)
{
	if (b->overflow || b->dwords + 2U > b->max_dwords) {
		b->overflow = 1;
		return;
	}
	b->words[b->dwords++] = w0;
	b->words[b->dwords++] = w1;
}

static void emit_limm(struct usse_buf *b, uint32_t reg_idx, uint32_t val)
{
	uint32_t w0 = ((reg_idx & 0x7FU) << 21) | (val & 0x001FFFFFU);
	uint32_t w1 = 0xFCA00000U | (((val >> 21) & 0x1FU) << 4) |
		      (((val >> 26) & 0x3FU) << 12);

	emit_inst(b, w0, w1);
}

static void emit_vmad(struct usse_buf *b, uint32_t dst_r,
		      enum usse_bank s0_b, uint32_t s0_r,
		      enum usse_bank s1_b, uint32_t s1_r,
		      enum usse_bank s2_b, uint32_t s2_r)
{
	uint32_t s0_enc = (s0_b == UB_PA) ? 1U : 0U;
	uint32_t w0 = ((dst_r >> 1) << 22) | ((s0_r & 1U) << 18) |
		      ((s0_r >> 1) << 12);
	uint32_t w1 = 0x00800000U | (((dst_r & 1U) ? 2U : 1U) << 7) |
		      (s0_enc << 2);

	if (s1_b == UB_C1) {
		w1 |= (1U << 17);
		w0 |= (1U << 30) | (3U << 6);
	} else {
		w0 |= ((uint32_t)s1_b << 30) | ((s1_r & 1U) << 20) |
		      ((s1_r >> 1) << 6);
	}

	if (s2_b == UB_C0) {
		w1 |= (1U << 16);
		w0 |= (1U << 28);
	} else {
		w0 |= ((uint32_t)s2_b << 28) | (s2_r >> 1);
		w1 |= ((s2_r & 1U) << 13);
	}

	emit_inst(b, w0, w1);
}

uint32_t vita_glsl_emit_variant(const struct vita_glsl_compiled *c,
				int blend_en, uint32_t blend_mode,
				uint32_t *dst_words, uint32_t max_dwords)
{
	static const uint32_t sop2_w1[6] = {
		0x80848ADDU, /* ALPHA: SRC_ALPHA, ONE_MINUS_SRC_ALPHA */
		0x81848805U, /* ADD: ONE, ONE */
		0x808488C5U, /* SRC_ALPHA_ADD: SRC_ALPHA, ONE */
		0x8084000DU, /* MODULATE: ZERO, SRC_COLOR */
		0x8084008DU, /* MODULATE_2X: DST_COLOR, SRC_COLOR */
		0x8084800DU, /* INV_MODULATE: ZERO, ONE_MINUS_SRC_COLOR */
	};
	uint32_t need;

	if (!c || !c->valid || !dst_words)
		return 0U;
	need = c->body_dwords + (blend_en ? 4U : 2U);
	if (need > max_dwords)
		return 0U;

	memcpy(dst_words, c->body_words, (size_t)c->body_dwords * 4U);
	if (blend_en) {
		uint32_t mode = (blend_mode < 6U) ? blend_mode : 0U;

		dst_words[c->body_dwords + 0U] = 0x001D8002U;
		dst_words[c->body_dwords + 1U] = 0x40800C3CU;
		dst_words[c->body_dwords + 2U] = 0x10000000U;
		dst_words[c->body_dwords + 3U] = sop2_w1[mode];
	} else {
		dst_words[c->body_dwords + 0U] = 0x001D8002U;
		dst_words[c->body_dwords + 1U] = 0x40840C3DU;
	}
	return need;
}

/* -------------------------------------------------------------------------- */
/* Symbolic Scalar DAG                                                        */
/* -------------------------------------------------------------------------- */

enum dag_op {
	DAG_CONST = 0,
	DAG_PA,
	DAG_UNIFORM,
	DAG_NEG,
	DAG_ADD,
	DAG_SUB,
	DAG_MUL,
	DAG_MAD /* a * b + c */
};

#define MAX_DAG_NODES 256

struct dag_node {
	enum dag_op op;
	float fval;
	uint8_t idx;
	uint8_t comp;
	char uni_name[64];
	int a, b, c;
};

struct dag_ctx {
	struct dag_node nodes[MAX_DAG_NODES];
	int count;
	int err;
};

static int dag_const(struct dag_ctx *d, float v)
{
	int i;

	for (i = 0; i < d->count; i++) {
		if (d->nodes[i].op == DAG_CONST &&
		    f2u(d->nodes[i].fval) == f2u(v))
			return i;
	}
	if (d->count >= MAX_DAG_NODES) {
		d->err = 1;
		return 0;
	}
	i = d->count++;
	memset(&d->nodes[i], 0, sizeof(d->nodes[i]));
	d->nodes[i].op = DAG_CONST;
	d->nodes[i].fval = v;
	return i;
}

static int dag_pa(struct dag_ctx *d, uint8_t idx)
{
	int i;

	for (i = 0; i < d->count; i++) {
		if (d->nodes[i].op == DAG_PA && d->nodes[i].idx == idx)
			return i;
	}
	if (d->count >= MAX_DAG_NODES) {
		d->err = 1;
		return 0;
	}
	i = d->count++;
	memset(&d->nodes[i], 0, sizeof(d->nodes[i]));
	d->nodes[i].op = DAG_PA;
	d->nodes[i].idx = idx;
	return i;
}

static int dag_uniform(struct dag_ctx *d, const char *name, uint8_t comp)
{
	int i;

	for (i = 0; i < d->count; i++) {
		if (d->nodes[i].op == DAG_UNIFORM &&
		    d->nodes[i].comp == comp &&
		    strcmp(d->nodes[i].uni_name, name) == 0)
			return i;
	}
	if (d->count >= MAX_DAG_NODES) {
		d->err = 1;
		return 0;
	}
	i = d->count++;
	memset(&d->nodes[i], 0, sizeof(d->nodes[i]));
	d->nodes[i].op = DAG_UNIFORM;
	snprintf(d->nodes[i].uni_name, sizeof(d->nodes[i].uni_name), "%s", name);
	d->nodes[i].comp = comp;
	return i;
}

static int dag_neg(struct dag_ctx *d, int a)
{
	int i;

	if (d->err)
		return 0;
	if (d->nodes[a].op == DAG_CONST)
		return dag_const(d, -d->nodes[a].fval);
	if (d->nodes[a].op == DAG_NEG)
		return d->nodes[a].a;
	if (d->count >= MAX_DAG_NODES) {
		d->err = 1;
		return 0;
	}
	i = d->count++;
	memset(&d->nodes[i], 0, sizeof(d->nodes[i]));
	d->nodes[i].op = DAG_NEG;
	d->nodes[i].a = a;
	return i;
}

static int dag_mul(struct dag_ctx *d, int a, int b)
{
	int i;

	if (d->err)
		return 0;
	if (d->nodes[a].op == DAG_CONST && d->nodes[b].op == DAG_CONST)
		return dag_const(d, d->nodes[a].fval * d->nodes[b].fval);
	if (d->nodes[a].op == DAG_CONST) {
		if (d->nodes[a].fval == 0.0f) return dag_const(d, 0.0f);
		if (d->nodes[a].fval == 1.0f) return b;
		if (d->nodes[a].fval == -1.0f) return dag_neg(d, b);
	}
	if (d->nodes[b].op == DAG_CONST) {
		if (d->nodes[b].fval == 0.0f) return dag_const(d, 0.0f);
		if (d->nodes[b].fval == 1.0f) return a;
		if (d->nodes[b].fval == -1.0f) return dag_neg(d, a);
	}
	if (d->count >= MAX_DAG_NODES) {
		d->err = 1;
		return 0;
	}
	i = d->count++;
	memset(&d->nodes[i], 0, sizeof(d->nodes[i]));
	d->nodes[i].op = DAG_MUL;
	d->nodes[i].a = a;
	d->nodes[i].b = b;
	return i;
}

static int dag_mad(struct dag_ctx *d, int a, int b, int c)
{
	int i;

	if (d->err)
		return 0;
	if (d->count >= MAX_DAG_NODES) {
		d->err = 1;
		return 0;
	}
	i = d->count++;
	memset(&d->nodes[i], 0, sizeof(d->nodes[i]));
	d->nodes[i].op = DAG_MAD;
	d->nodes[i].a = a;
	d->nodes[i].b = b;
	d->nodes[i].c = c;
	return i;
}

static int dag_add(struct dag_ctx *d, int a, int b)
{
	int i;

	if (d->err)
		return 0;
	if (d->nodes[a].op == DAG_CONST && d->nodes[b].op == DAG_CONST)
		return dag_const(d, d->nodes[a].fval + d->nodes[b].fval);
	if (d->nodes[a].op == DAG_CONST && d->nodes[a].fval == 0.0f)
		return b;
	if (d->nodes[b].op == DAG_CONST && d->nodes[b].fval == 0.0f)
		return a;
	if (d->nodes[a].op == DAG_MUL)
		return dag_mad(d, d->nodes[a].a, d->nodes[a].b, b);
	if (d->nodes[b].op == DAG_MUL)
		return dag_mad(d, d->nodes[b].a, d->nodes[b].b, a);
	if (d->count >= MAX_DAG_NODES) {
		d->err = 1;
		return 0;
	}
	i = d->count++;
	memset(&d->nodes[i], 0, sizeof(d->nodes[i]));
	d->nodes[i].op = DAG_ADD;
	d->nodes[i].a = a;
	d->nodes[i].b = b;
	return i;
}

static int dag_sub(struct dag_ctx *d, int a, int b)
{
	int i;

	if (d->err)
		return 0;
	if (d->nodes[a].op == DAG_CONST && d->nodes[b].op == DAG_CONST)
		return dag_const(d, d->nodes[a].fval - d->nodes[b].fval);
	if (d->nodes[b].op == DAG_CONST)
		return dag_add(d, a, dag_const(d, -d->nodes[b].fval));
	if (d->nodes[a].op == DAG_CONST && d->nodes[a].fval == 0.0f)
		return dag_neg(d, b);
	if (d->nodes[b].op == DAG_MUL) {
		if (d->nodes[d->nodes[b].a].op == DAG_CONST)
			return dag_mad(d, d->nodes[b].b,
				       dag_const(d, -d->nodes[d->nodes[b].a].fval),
				       a);
		if (d->nodes[d->nodes[b].b].op == DAG_CONST)
			return dag_mad(d, d->nodes[b].a,
				       dag_const(d, -d->nodes[d->nodes[b].b].fval),
				       a);
	}
	if (d->count >= MAX_DAG_NODES) {
		d->err = 1;
		return 0;
	}
	i = d->count++;
	memset(&d->nodes[i], 0, sizeof(d->nodes[i]));
	d->nodes[i].op = DAG_SUB;
	d->nodes[i].a = a;
	d->nodes[i].b = b;
	return i;
}

/* -------------------------------------------------------------------------- */
/* GLSL ES 1.00 Parser                                                        */
/* -------------------------------------------------------------------------- */

struct glsl_val {
	int n;
	int id[4];
};

struct glsl_var {
	char name[64];
	int kind; /* 0=local, 1=uniform, 2=varying_color, 3=sampler */
	int n;
	int id[4];
};

#define MAX_PARSER_VARS 64

struct glsl_parser {
	const char *p;
	struct dag_ctx *dag;
	struct glsl_var vars[MAX_PARSER_VARS];
	int num_vars;
	int out_id[4];
	int has_out;
	int uses_tex0;
	int uses_tex1;
	int num_samplers;
	int uses_vtx_color;
	int err;
};

static void skip_ws(struct glsl_parser *ps)
{
	while (*ps->p) {
		if (isspace((unsigned char)*ps->p)) {
			ps->p++;
			continue;
		}
		if (ps->p[0] == '/' && ps->p[1] == '/') {
			while (*ps->p && *ps->p != '\n')
				ps->p++;
			continue;
		}
		if (ps->p[0] == '/' && ps->p[1] == '*') {
			ps->p += 2;
			while (*ps->p && !(ps->p[0] == '*' && ps->p[1] == '/'))
				ps->p++;
			if (*ps->p)
				ps->p += 2;
			continue;
		}
		if (*ps->p == '#') {
			while (*ps->p && *ps->p != '\n')
				ps->p++;
			continue;
		}
		break;
	}
}

static int peek_ch(struct glsl_parser *ps)
{
	skip_ws(ps);
	return (unsigned char)*ps->p;
}

static int match_ch(struct glsl_parser *ps, char ch)
{
	skip_ws(ps);
	if (*ps->p == ch) {
		ps->p++;
		return 1;
	}
	return 0;
}

static int read_ident(struct glsl_parser *ps, char *out, size_t cap)
{
	size_t n = 0;

	skip_ws(ps);
	if (!isalpha((unsigned char)*ps->p) && *ps->p != '_')
		return 0;
	while ((isalnum((unsigned char)*ps->p) || *ps->p == '_') && n + 1U < cap)
		out[n++] = *ps->p++;
	out[n] = '\0';
	while (isalnum((unsigned char)*ps->p) || *ps->p == '_')
		ps->p++;
	return 1;
}

static int type_dims(const char *t)
{
	if (strcmp(t, "float") == 0) return 1;
	if (strcmp(t, "vec2") == 0)  return 2;
	if (strcmp(t, "vec3") == 0)  return 3;
	if (strcmp(t, "vec4") == 0)  return 4;
	if (strcmp(t, "int") == 0)   return 1;
	return 0;
}

static int is_qual(const char *t)
{
	return (strcmp(t, "lowp") == 0 || strcmp(t, "mediump") == 0 ||
		strcmp(t, "highp") == 0 || strcmp(t, "const") == 0);
}

static struct glsl_var *find_var(struct glsl_parser *ps, const char *name)
{
	int i;

	for (i = ps->num_vars - 1; i >= 0; i--) {
		if (strcmp(ps->vars[i].name, name) == 0)
			return &ps->vars[i];
	}
	return NULL;
}

static struct glsl_var *add_var(struct glsl_parser *ps, const char *name,
				int kind, int n)
{
	struct glsl_var *v;

	if (ps->num_vars >= MAX_PARSER_VARS) {
		ps->err = 1;
		return NULL;
	}
	v = &ps->vars[ps->num_vars++];
	memset(v, 0, sizeof(*v));
	snprintf(v->name, sizeof(v->name), "%s", name);
	v->kind = kind;
	v->n = n;
	return v;
}

static struct glsl_val parse_expr(struct glsl_parser *ps);

static struct glsl_val make_scalar(struct dag_ctx *d, float f)
{
	struct glsl_val v;

	v.n = 1;
	v.id[0] = dag_const(d, f);
	v.id[1] = v.id[2] = v.id[3] = v.id[0];
	return v;
}

static int swiz_comp(char ch)
{
	switch (ch) {
	case 'x': case 'r': case 's': return 0;
	case 'y': case 'g': case 't': return 1;
	case 'z': case 'b': case 'p': return 2;
	case 'w': case 'a': case 'q': return 3;
	default: return -1;
	}
}

static struct glsl_val apply_swizzle(struct glsl_parser *ps,
				     struct glsl_val base, const char *sw)
{
	struct glsl_val r;
	int i, len = (int)strlen(sw);

	if (len < 1 || len > 4) {
		ps->err = 1;
		return base;
	}
	r.n = len;
	for (i = 0; i < len; i++) {
		int c = swiz_comp(sw[i]);

		if (c < 0 || c >= base.n) {
			ps->err = 1;
			return base;
		}
		r.id[i] = base.id[c];
	}
	return r;
}

static struct glsl_val parse_postfix(struct glsl_parser *ps)
{
	struct glsl_val v;
	int ch;

	memset(&v, 0, sizeof(v));
	ch = peek_ch(ps);
	if (ch == '(') {
		ps->p++;
		v = parse_expr(ps);
		if (!match_ch(ps, ')'))
			ps->err = 1;
	} else if (isdigit(ch) || ch == '.') {
		char *endp = NULL;
		float f = strtof(ps->p, &endp);

		if (endp == ps->p) {
			ps->err = 1;
			return make_scalar(ps->dag, 0.0f);
		}
		ps->p = endp;
		if (*ps->p == 'f' || *ps->p == 'F')
			ps->p++;
		v = make_scalar(ps->dag, f);
	} else if (isalpha(ch) || ch == '_') {
		char name[64];

		read_ident(ps, name, sizeof(name));
		if (peek_ch(ps) == '(') {
			ps->p++;
			if (strcmp(name, "vec2") == 0 ||
			    strcmp(name, "vec3") == 0 ||
			    strcmp(name, "vec4") == 0 ||
			    strcmp(name, "float") == 0) {
				int target_n = type_dims(name);
				int args[4];
				int an = 0;

				while (!ps->err && peek_ch(ps) != ')') {
					struct glsl_val a = parse_expr(ps);
					int k;

					for (k = 0; k < a.n && an < 4; k++)
						args[an++] = a.id[k];
					if (!match_ch(ps, ','))
						break;
				}
				if (!match_ch(ps, ')') || an == 0) {
					ps->err = 1;
					return make_scalar(ps->dag, 0.0f);
				}
				v.n = target_n;
				if (an == 1) {
					int k;

					for (k = 0; k < target_n; k++)
						v.id[k] = args[0];
				} else if (an >= target_n) {
					int k;

					for (k = 0; k < target_n; k++)
						v.id[k] = args[k];
				} else {
					ps->err = 1;
				}
			} else if (strcmp(name, "texture2D") == 0) {
				struct glsl_val s = parse_expr(ps);
				struct glsl_val uv;
				uint8_t base_pa = (s.id[0] == 1) ? 8U : 0U;
				int k;

				if (!match_ch(ps, ','))
					ps->err = 1;
				uv = parse_expr(ps);
				(void)uv;
				if (!match_ch(ps, ')'))
					ps->err = 1;
				if (s.id[0] == 1)
					ps->uses_tex1 = 1;
				else
					ps->uses_tex0 = 1;
				v.n = 4;
				for (k = 0; k < 4; k++)
					v.id[k] = dag_pa(ps->dag,
							 (uint8_t)(base_pa + k));
			} else if (strcmp(name, "dot") == 0) {
				struct glsl_val a = parse_expr(ps);
				struct glsl_val b;
				int acc, k;

				if (!match_ch(ps, ','))
					ps->err = 1;
				b = parse_expr(ps);
				if (!match_ch(ps, ')') || a.n != b.n || a.n < 1) {
					ps->err = 1;
					return make_scalar(ps->dag, 0.0f);
				}
				acc = dag_mul(ps->dag, a.id[0], b.id[0]);
				for (k = 1; k < a.n; k++)
					acc = dag_add(ps->dag, acc,
						      dag_mul(ps->dag, a.id[k], b.id[k]));
				v.n = 1;
				v.id[0] = acc;
			} else if (strcmp(name, "mix") == 0) {
				struct glsl_val a = parse_expr(ps);
				struct glsl_val b, t;
				int k, n;

				if (!match_ch(ps, ',')) ps->err = 1;
				b = parse_expr(ps);
				if (!match_ch(ps, ',')) ps->err = 1;
				t = parse_expr(ps);
				if (!match_ch(ps, ')')) ps->err = 1;
				n = (a.n > b.n) ? a.n : b.n;
				v.n = n;
				for (k = 0; k < n; k++) {
					int ai = a.id[k < a.n ? k : 0];
					int bi = b.id[k < b.n ? k : 0];
					int ti = t.id[k < t.n ? k : 0];
					int diff = dag_sub(ps->dag, bi, ai);

					v.id[k] = dag_add(ps->dag, ai,
							  dag_mul(ps->dag, diff, ti));
				}
			} else if (strcmp(name, "clamp") == 0) {
				struct glsl_val x = parse_expr(ps);
				struct glsl_val lo, hi;
				int k;

				if (!match_ch(ps, ',')) ps->err = 1;
				lo = parse_expr(ps);
				if (!match_ch(ps, ',')) ps->err = 1;
				hi = parse_expr(ps);
				if (!match_ch(ps, ')')) ps->err = 1;
				v.n = x.n;
				for (k = 0; k < x.n; k++) {
					int xi = x.id[k];
					int loi = lo.id[k < lo.n ? k : 0];
					int hii = hi.id[k < hi.n ? k : 0];

					if (ps->dag->nodes[xi].op == DAG_CONST &&
					    ps->dag->nodes[loi].op == DAG_CONST &&
					    ps->dag->nodes[hii].op == DAG_CONST) {
						float fx = ps->dag->nodes[xi].fval;
						float fl = ps->dag->nodes[loi].fval;
						float fh = ps->dag->nodes[hii].fval;

						if (fx < fl) fx = fl;
						if (fx > fh) fx = fh;
						v.id[k] = dag_const(ps->dag, fx);
					} else if (ps->dag->nodes[loi].op == DAG_CONST &&
						   ps->dag->nodes[hii].op == DAG_CONST &&
						   ps->dag->nodes[loi].fval == 0.0f &&
						   ps->dag->nodes[hii].fval == 1.0f) {
						v.id[k] = xi;
					} else {
						ps->err = 1;
					}
				}
			} else if (strcmp(name, "saturate") == 0) {
				struct glsl_val x = parse_expr(ps);
				int k;

				if (!match_ch(ps, ')')) ps->err = 1;
				v.n = x.n;
				for (k = 0; k < x.n; k++) {
					int xi = x.id[k];

					if (ps->dag->nodes[xi].op == DAG_CONST) {
						float fx = ps->dag->nodes[xi].fval;

						if (fx < 0.0f) fx = 0.0f;
						if (fx > 1.0f) fx = 1.0f;
						v.id[k] = dag_const(ps->dag, fx);
					} else {
						v.id[k] = xi;
					}
				}
			} else if (strcmp(name, "cross") == 0) {
				struct glsl_val a = parse_expr(ps);
				struct glsl_val b;

				if (!match_ch(ps, ',')) ps->err = 1;
				b = parse_expr(ps);
				if (!match_ch(ps, ')')) ps->err = 1;
				if (a.n != 3 || b.n != 3) {
					ps->err = 1;
					return make_scalar(ps->dag, 0.0f);
				}
				v.n = 3;
				v.id[0] = dag_sub(ps->dag,
						  dag_mul(ps->dag, a.id[1], b.id[2]),
						  dag_mul(ps->dag, a.id[2], b.id[1]));
				v.id[1] = dag_sub(ps->dag,
						  dag_mul(ps->dag, a.id[2], b.id[0]),
						  dag_mul(ps->dag, a.id[0], b.id[2]));
				v.id[2] = dag_sub(ps->dag,
						  dag_mul(ps->dag, a.id[0], b.id[1]),
						  dag_mul(ps->dag, a.id[1], b.id[0]));
			} else if (strcmp(name, "reflect") == 0) {
				struct glsl_val I = parse_expr(ps);
				struct glsl_val N;
				int acc, two_d, k, n;

				if (!match_ch(ps, ',')) ps->err = 1;
				N = parse_expr(ps);
				if (!match_ch(ps, ')')) ps->err = 1;
				n = (I.n < N.n) ? I.n : N.n;
				if (n < 1) {
					ps->err = 1;
					return make_scalar(ps->dag, 0.0f);
				}
				acc = dag_mul(ps->dag, I.id[0], N.id[0]);
				for (k = 1; k < n; k++)
					acc = dag_add(ps->dag, acc,
						      dag_mul(ps->dag, I.id[k], N.id[k]));
				two_d = dag_mul(ps->dag, dag_const(ps->dag, 2.0f), acc);
				v.n = n;
				for (k = 0; k < n; k++)
					v.id[k] = dag_sub(ps->dag, I.id[k],
							  dag_mul(ps->dag, two_d, N.id[k]));
			} else if (strcmp(name, "smoothstep") == 0) {
				struct glsl_val e0 = parse_expr(ps);
				struct glsl_val e1, x;
				int k;

				if (!match_ch(ps, ',')) ps->err = 1;
				e1 = parse_expr(ps);
				if (!match_ch(ps, ',')) ps->err = 1;
				x = parse_expr(ps);
				if (!match_ch(ps, ')')) ps->err = 1;
				v.n = x.n;
				for (k = 0; k < x.n; k++) {
					int e0i = e0.id[k < e0.n ? k : 0];
					int e1i = e1.id[k < e1.n ? k : 0];
					int xi = x.id[k];

					if (ps->dag->nodes[e0i].op == DAG_CONST &&
					    ps->dag->nodes[e1i].op == DAG_CONST &&
					    ps->dag->nodes[e1i].fval > ps->dag->nodes[e0i].fval) {
						float fe0 = ps->dag->nodes[e0i].fval;
						float fe1 = ps->dag->nodes[e1i].fval;

						if (ps->dag->nodes[xi].op == DAG_CONST) {
							float t = (ps->dag->nodes[xi].fval - fe0) / (fe1 - fe0);

							if (t < 0.0f) t = 0.0f;
							if (t > 1.0f) t = 1.0f;
							v.id[k] = dag_const(ps->dag, t * t * (3.0f - 2.0f * t));
						} else {
							int t = dag_mul(ps->dag,
									dag_sub(ps->dag, xi, e0i),
									dag_const(ps->dag, 1.0f / (fe1 - fe0)));
							int t2 = dag_mul(ps->dag, t, t);

							v.id[k] = dag_mul(ps->dag, t2,
									  dag_sub(ps->dag, dag_const(ps->dag, 3.0f),
										  dag_mul(ps->dag, dag_const(ps->dag, 2.0f), t)));
						}
					} else {
						ps->err = 1;
					}
				}
			} else if (strcmp(name, "pow") == 0) {
				struct glsl_val x = parse_expr(ps);
				struct glsl_val e;
				int k;

				if (!match_ch(ps, ',')) ps->err = 1;
				e = parse_expr(ps);
				if (!match_ch(ps, ')')) ps->err = 1;
				v.n = x.n;
				for (k = 0; k < x.n; k++) {
					int xi = x.id[k];
					int ei = e.id[k < e.n ? k : 0];

					if (ps->dag->nodes[xi].op == DAG_CONST &&
					    ps->dag->nodes[ei].op == DAG_CONST) {
						v.id[k] = dag_const(ps->dag,
								    powf(ps->dag->nodes[xi].fval,
									 ps->dag->nodes[ei].fval));
					} else if (ps->dag->nodes[ei].op == DAG_CONST) {
						float fe = ps->dag->nodes[ei].fval;

						if (fe == 0.0f) {
							v.id[k] = dag_const(ps->dag, 1.0f);
						} else if (fe == 1.0f) {
							v.id[k] = xi;
						} else if (fe == 2.0f) {
							v.id[k] = dag_mul(ps->dag, xi, xi);
						} else if (fe == 3.0f) {
							v.id[k] = dag_mul(ps->dag, xi,
									  dag_mul(ps->dag, xi, xi));
						} else if (fe == 4.0f) {
							int x2 = dag_mul(ps->dag, xi, xi);

							v.id[k] = dag_mul(ps->dag, x2, x2);
						} else {
							ps->err = 1;
						}
					} else {
						ps->err = 1;
					}
				}
			} else if (strcmp(name, "abs") == 0 ||
				   strcmp(name, "floor") == 0 ||
				   strcmp(name, "fract") == 0) {
				struct glsl_val x = parse_expr(ps);
				int k;

				if (!match_ch(ps, ')')) ps->err = 1;
				v.n = x.n;
				for (k = 0; k < x.n; k++) {
					int xi = x.id[k];

					if (ps->dag->nodes[xi].op == DAG_CONST) {
						float fx = ps->dag->nodes[xi].fval;

						if (strcmp(name, "abs") == 0)
							fx = fabsf(fx);
						else if (strcmp(name, "floor") == 0)
							fx = floorf(fx);
						else
							fx = fx - floorf(fx);
						v.id[k] = dag_const(ps->dag, fx);
					} else {
						ps->err = 1;
					}
				}
			} else if (strcmp(name, "min") == 0 ||
				   strcmp(name, "max") == 0) {
				struct glsl_val a = parse_expr(ps);
				struct glsl_val b;
				int k, n;

				if (!match_ch(ps, ',')) ps->err = 1;
				b = parse_expr(ps);
				if (!match_ch(ps, ')')) ps->err = 1;
				n = (a.n > b.n) ? a.n : b.n;
				v.n = n;
				for (k = 0; k < n; k++) {
					int ai = a.id[k < a.n ? k : 0];
					int bi = b.id[k < b.n ? k : 0];

					if (ps->dag->nodes[ai].op == DAG_CONST &&
					    ps->dag->nodes[bi].op == DAG_CONST) {
						float fa = ps->dag->nodes[ai].fval;
						float fb = ps->dag->nodes[bi].fval;

						if (strcmp(name, "min") == 0)
							v.id[k] = dag_const(ps->dag, fa < fb ? fa : fb);
						else
							v.id[k] = dag_const(ps->dag, fa > fb ? fa : fb);
					} else {
						ps->err = 1;
					}
				}
			} else if (strcmp(name, "length") == 0) {
				struct glsl_val a = parse_expr(ps);
				float sum = 0.0f;
				int k, all_const = 1;

				if (!match_ch(ps, ')')) ps->err = 1;
				for (k = 0; k < a.n; k++) {
					if (ps->dag->nodes[a.id[k]].op != DAG_CONST)
						all_const = 0;
					else
						sum += ps->dag->nodes[a.id[k]].fval *
						       ps->dag->nodes[a.id[k]].fval;
				}
				v.n = 1;
				if (all_const)
					v.id[0] = dag_const(ps->dag, sqrtf(sum));
				else
					ps->err = 1;
			} else if (strcmp(name, "distance") == 0) {
				struct glsl_val a = parse_expr(ps);
				struct glsl_val b;
				float sum = 0.0f;
				int k, n, all_const = 1;

				if (!match_ch(ps, ',')) ps->err = 1;
				b = parse_expr(ps);
				if (!match_ch(ps, ')')) ps->err = 1;
				n = (a.n < b.n) ? a.n : b.n;
				for (k = 0; k < n; k++) {
					if (ps->dag->nodes[a.id[k]].op != DAG_CONST ||
					    ps->dag->nodes[b.id[k]].op != DAG_CONST) {
						all_const = 0;
					} else {
						float d = ps->dag->nodes[a.id[k]].fval -
							  ps->dag->nodes[b.id[k]].fval;
						sum += d * d;
					}
				}
				v.n = 1;
				if (all_const)
					v.id[0] = dag_const(ps->dag, sqrtf(sum));
				else
					ps->err = 1;
			} else {
				ps->err = 1;
				return make_scalar(ps->dag, 0.0f);
			}
		} else {
			struct glsl_var *var = find_var(ps, name);

			if (!var) {
				ps->err = 1;
				return make_scalar(ps->dag, 0.0f);
			}
			if (var->kind == 2)
				ps->uses_vtx_color = 1;
			v.n = var->n;
			memcpy(v.id, var->id, sizeof(v.id));
		}
	} else {
		ps->err = 1;
		return make_scalar(ps->dag, 0.0f);
	}

	while (!ps->err && peek_ch(ps) == '.') {
		char sw[16];

		ps->p++;
		if (!read_ident(ps, sw, sizeof(sw))) {
			ps->err = 1;
			break;
		}
		v = apply_swizzle(ps, v, sw);
	}
	return v;
}

static struct glsl_val parse_unary(struct glsl_parser *ps)
{
	int ch = peek_ch(ps);

	if (ch == '-') {
		struct glsl_val v;
		int k;

		ps->p++;
		v = parse_unary(ps);
		for (k = 0; k < v.n; k++)
			v.id[k] = dag_neg(ps->dag, v.id[k]);
		return v;
	}
	if (ch == '+') {
		ps->p++;
		return parse_unary(ps);
	}
	return parse_postfix(ps);
}

static struct glsl_val binop_apply(struct glsl_parser *ps, char op,
				   struct glsl_val a, struct glsl_val b)
{
	struct glsl_val r;
	int k, n;

	if (a.n != b.n && a.n != 1 && b.n != 1) {
		ps->err = 1;
		return a;
	}
	n = (a.n > b.n) ? a.n : b.n;
	r.n = n;
	for (k = 0; k < n; k++) {
		int ai = a.id[a.n == 1 ? 0 : k];
		int bi = b.id[b.n == 1 ? 0 : k];

		if (op == '*') {
			r.id[k] = dag_mul(ps->dag, ai, bi);
		} else if (op == '/') {
			if (ps->dag->nodes[bi].op != DAG_CONST ||
			    ps->dag->nodes[bi].fval == 0.0f) {
				ps->err = 1;
				return a;
			}
			r.id[k] = dag_mul(ps->dag, ai,
					  dag_const(ps->dag,
						    1.0f / ps->dag->nodes[bi].fval));
		} else if (op == '+') {
			r.id[k] = dag_add(ps->dag, ai, bi);
		} else {
			r.id[k] = dag_sub(ps->dag, ai, bi);
		}
	}
	return r;
}

static struct glsl_val parse_mul(struct glsl_parser *ps)
{
	struct glsl_val v = parse_unary(ps);

	while (!ps->err) {
		int ch = peek_ch(ps);

		if (ch == '*' || ch == '/') {
			struct glsl_val rhs;

			ps->p++;
			rhs = parse_unary(ps);
			v = binop_apply(ps, (char)ch, v, rhs);
		} else {
			break;
		}
	}
	return v;
}

static struct glsl_val parse_expr(struct glsl_parser *ps)
{
	struct glsl_val v = parse_mul(ps);

	while (!ps->err) {
		int ch = peek_ch(ps);

		if (ch == '+' || ch == '-') {
			struct glsl_val rhs;

			ps->p++;
			rhs = parse_mul(ps);
			v = binop_apply(ps, (char)ch, v, rhs);
		} else {
			break;
		}
	}
	return v;
}

static void parse_stmt(struct glsl_parser *ps)
{
	char kw[64];

	skip_ws(ps);
	if (*ps->p == ';') {
		ps->p++;
		return;
	}
	if (!read_ident(ps, kw, sizeof(kw))) {
		ps->err = 1;
		return;
	}
	if (strcmp(kw, "if") == 0 || strcmp(kw, "for") == 0 ||
	    strcmp(kw, "while") == 0 || strcmp(kw, "discard") == 0 ||
	    strcmp(kw, "return") == 0) {
		ps->err = 1;
		return;
	}

	if (is_qual(kw)) {
		if (!read_ident(ps, kw, sizeof(kw))) {
			ps->err = 1;
			return;
		}
	}
	if (type_dims(kw) > 0) {
		int dim = type_dims(kw);
		char vname[64];
		struct glsl_var *v;

		if (!read_ident(ps, vname, sizeof(vname))) {
			ps->err = 1;
			return;
		}
		v = add_var(ps, vname, 0, dim);
		if (!v)
			return;
		if (match_ch(ps, '=')) {
			struct glsl_val rhs = parse_expr(ps);
			int k;

			if (rhs.n == 1) {
				for (k = 0; k < dim; k++)
					v->id[k] = rhs.id[0];
			} else if (rhs.n == dim) {
				for (k = 0; k < dim; k++)
					v->id[k] = rhs.id[k];
			} else {
				ps->err = 1;
			}
		}
		if (!match_ch(ps, ';'))
			ps->err = 1;
		return;
	}

	/* Assignment to local variable or gl_FragColor */
	char sw[16] = {0};
	char op = 0;
	struct glsl_val rhs;
	int k;

	if (match_ch(ps, '.')) {
		if (!read_ident(ps, sw, sizeof(sw))) {
			ps->err = 1;
			return;
		}
	}
	skip_ws(ps);
	if ((ps->p[0] == '+' || ps->p[0] == '-' ||
	     ps->p[0] == '*' || ps->p[0] == '/') && ps->p[1] == '=') {
		op = ps->p[0];
		ps->p += 2;
	} else if (ps->p[0] == '=') {
		ps->p++;
	} else {
		ps->err = 1;
		return;
	}

	rhs = parse_expr(ps);
	if (!match_ch(ps, ';') || ps->err) {
		ps->err = 1;
		return;
	}

	if (strcmp(kw, "gl_FragColor") == 0) {
		if (!sw[0]) {
			if (rhs.n == 1) {
				for (k = 0; k < 4; k++)
					ps->out_id[k] = rhs.id[0];
			} else if (rhs.n == 4) {
				for (k = 0; k < 4; k++)
					ps->out_id[k] = rhs.id[k];
			} else {
				ps->err = 1;
			}
		} else {
			int sl = (int)strlen(sw);

			for (k = 0; k < sl; k++) {
				int c = swiz_comp(sw[k]);
				int r_id = rhs.id[(rhs.n == 1) ? 0 : k];

				if (c < 0 || c >= 4 || (rhs.n != 1 && rhs.n != sl)) {
					ps->err = 1;
					return;
				}
				if (op) {
					struct glsl_val lv, rv, res;

					lv.n = 1; lv.id[0] = ps->out_id[c];
					rv.n = 1; rv.id[0] = r_id;
					res = binop_apply(ps, op, lv, rv);
					ps->out_id[c] = res.id[0];
				} else {
					ps->out_id[c] = r_id;
				}
			}
		}
		ps->has_out = 1;
	} else {
		struct glsl_var *v = find_var(ps, kw);

		if (!v || v->kind != 0) {
			ps->err = 1;
			return;
		}
		if (!sw[0]) {
			struct glsl_val cur;

			cur.n = v->n;
			memcpy(cur.id, v->id, sizeof(cur.id));
			if (op)
				rhs = binop_apply(ps, op, cur, rhs);
			if (rhs.n == 1) {
				for (k = 0; k < v->n; k++)
					v->id[k] = rhs.id[0];
			} else if (rhs.n == v->n) {
				for (k = 0; k < v->n; k++)
					v->id[k] = rhs.id[k];
			} else {
				ps->err = 1;
			}
		} else {
			int sl = (int)strlen(sw);

			for (k = 0; k < sl; k++) {
				int c = swiz_comp(sw[k]);
				int r_id = rhs.id[(rhs.n == 1) ? 0 : k];

				if (c < 0 || c >= v->n || (rhs.n != 1 && rhs.n != sl)) {
					ps->err = 1;
					return;
				}
				if (op) {
					struct glsl_val lv, rv, res;

					lv.n = 1; lv.id[0] = v->id[c];
					rv.n = 1; rv.id[0] = r_id;
					res = binop_apply(ps, op, lv, rv);
					v->id[c] = res.id[0];
				} else {
					v->id[c] = r_id;
				}
			}
		}
	}
}

/* -------------------------------------------------------------------------- */
/* SGX543 Register Lowering                                                   */
/* -------------------------------------------------------------------------- */

struct lower_ctx {
	struct dag_ctx *dag;
	struct usse_buf buf;
	struct vita_glsl_sa_bind sa[VITA_GLSL_MAX_SA_SLOTS];
	uint32_t num_sa;
	int err;
};

static int alloc_sa(struct lower_ctx *lc, const char *name, uint8_t comp)
{
	uint32_t i;

	for (i = 0; i < lc->num_sa; i++) {
		if (lc->sa[i].comp == comp &&
		    strcmp(lc->sa[i].uniform_name, name) == 0)
			return (int)i;
	}
	if (lc->num_sa >= VITA_GLSL_MAX_SA_SLOTS) {
		lc->err = 1;
		return 0;
	}
	i = lc->num_sa++;
	snprintf(lc->sa[i].uniform_name, sizeof(lc->sa[i].uniform_name),
		 "%s", name);
	lc->sa[i].comp = comp;
	lc->sa[i].valid = 1U;
	return (int)i;
}

static int alloc_scratch(uint32_t *free_mask)
{
	int r;

	for (r = 7; r >= 0; r--) {
		if (*free_mask & (1U << r)) {
			*free_mask &= ~(1U << r);
			return r;
		}
	}
	return -1;
}

static int eval_to_reg(struct lower_ctx *lc, int nid, int dst_r,
		       uint32_t *free_mask);

static void eval_operand(struct lower_ctx *lc, int nid, int allow_c0,
			 int allow_c1, int allow_sa, int allow_pa,
			 enum usse_bank *ob, uint32_t *or_, uint32_t *free_mask)
{
	const struct dag_node *n = &lc->dag->nodes[nid];
	int r;

	if (n->op == DAG_CONST) {
		if (allow_c0 && f2u(n->fval) == 0U) {
			*ob = UB_C0;
			*or_ = 0U;
			return;
		}
		if (allow_c1 && f2u(n->fval) == 0x3F800000U) {
			*ob = UB_C1;
			*or_ = 0U;
			return;
		}
	}
	if (n->op == DAG_PA && allow_pa) {
		*ob = UB_PA;
		*or_ = n->idx;
		return;
	}
	if (n->op == DAG_UNIFORM && allow_sa) {
		int sa = alloc_sa(lc, n->uni_name, n->comp);

		*ob = UB_SA;
		*or_ = (uint32_t)sa;
		return;
	}
	r = alloc_scratch(free_mask);
	if (r < 0) {
		lc->err = 1;
		*ob = UB_R;
		*or_ = 0U;
		return;
	}
	eval_to_reg(lc, nid, r, free_mask);
	*ob = UB_R;
	*or_ = (uint32_t)r;
}

static int eval_to_reg(struct lower_ctx *lc, int nid, int dst_r,
		       uint32_t *free_mask)
{
	const struct dag_node *n = &lc->dag->nodes[nid];
	uint32_t saved_mask = *free_mask;
	enum usse_bank b0, b1, b2;
	uint32_t r0, r1, r2;

	if (lc->err || lc->buf.overflow)
		return -1;

	switch (n->op) {
	case DAG_CONST:
		emit_limm(&lc->buf, (uint32_t)dst_r, f2u(n->fval));
		break;
	case DAG_PA:
		emit_vmad(&lc->buf, (uint32_t)dst_r, UB_PA, n->idx,
			  UB_C1, 0U, UB_C0, 0U);
		break;
	case DAG_UNIFORM: {
		int sa = alloc_sa(lc, n->uni_name, n->comp);

		emit_limm(&lc->buf, (uint32_t)dst_r, 0U);
		emit_vmad(&lc->buf, (uint32_t)dst_r, UB_R, (uint32_t)dst_r,
			  UB_C1, 0U, UB_SA, (uint32_t)sa);
		break;
	}
	case DAG_NEG: {
		int neg1_r = alloc_scratch(free_mask);

		if (neg1_r < 0) {
			lc->err = 1;
			break;
		}
		emit_limm(&lc->buf, (uint32_t)neg1_r, 0xBF800000U);
		eval_operand(lc, n->a, 0, 0, 0, 1, &b0, &r0, free_mask);
		emit_vmad(&lc->buf, (uint32_t)dst_r, b0, r0,
			  UB_R, (uint32_t)neg1_r, UB_C0, 0U);
		break;
	}
	case DAG_MUL:
		/* Swap if n->a cannot be s0 (e.g. uniform) and n->b can */
		if (lc->dag->nodes[n->a].op == DAG_UNIFORM &&
		    lc->dag->nodes[n->b].op != DAG_UNIFORM) {
			eval_operand(lc, n->b, 0, 0, 0, 1, &b0, &r0, free_mask);
			eval_operand(lc, n->a, 0, 1, 1, 1, &b1, &r1, free_mask);
		} else {
			eval_operand(lc, n->a, 0, 0, 0, 1, &b0, &r0, free_mask);
			eval_operand(lc, n->b, 0, 1, 1, 1, &b1, &r1, free_mask);
		}
		emit_vmad(&lc->buf, (uint32_t)dst_r, b0, r0, b1, r1, UB_C0, 0U);
		break;
	case DAG_ADD:
		eval_operand(lc, n->a, 0, 0, 0, 1, &b0, &r0, free_mask);
		eval_operand(lc, n->b, 1, 0, 1, 1, &b2, &r2, free_mask);
		emit_vmad(&lc->buf, (uint32_t)dst_r, b0, r0, UB_C1, 0U, b2, r2);
		break;
	case DAG_SUB: {
		int neg1_r = alloc_scratch(free_mask);

		if (neg1_r < 0) {
			lc->err = 1;
			break;
		}
		emit_limm(&lc->buf, (uint32_t)neg1_r, 0xBF800000U);
		eval_operand(lc, n->b, 0, 0, 0, 1, &b0, &r0, free_mask);
		eval_operand(lc, n->a, 1, 0, 1, 1, &b2, &r2, free_mask);
		emit_vmad(&lc->buf, (uint32_t)dst_r, b0, r0,
			  UB_R, (uint32_t)neg1_r, b2, r2);
		break;
	}
	case DAG_MAD:
		if (lc->dag->nodes[n->a].op == DAG_UNIFORM &&
		    lc->dag->nodes[n->b].op != DAG_UNIFORM) {
			eval_operand(lc, n->b, 0, 0, 0, 1, &b0, &r0, free_mask);
			eval_operand(lc, n->a, 0, 1, 1, 1, &b1, &r1, free_mask);
		} else {
			eval_operand(lc, n->a, 0, 0, 0, 1, &b0, &r0, free_mask);
			eval_operand(lc, n->b, 0, 1, 1, 1, &b1, &r1, free_mask);
		}
		eval_operand(lc, n->c, 1, 0, 1, 1, &b2, &r2, free_mask);
		emit_vmad(&lc->buf, (uint32_t)dst_r, b0, r0, b1, r1, b2, r2);
		break;
	}
	*free_mask = saved_mask;
	return lc->err ? -1 : 0;
}

int vita_glsl_compile_frag(const char *fs_src, const char *const *uni_names,
			   const uint32_t *uni_types, int num_unis,
			   struct vita_glsl_compiled *out)
{
	struct dag_ctx dag;
	struct glsl_parser ps;
	struct lower_ctx lc;
	int pre_tex0 = 0;
	int c;

	if (!out)
		return 0;
	memset(out, 0, sizeof(*out));
	if (!fs_src || !fs_src[0])
		return 0;

	(void)uni_names;
	(void)uni_types;
	(void)num_unis;

	if (strstr(fs_src, "texture2D") != NULL)
		pre_tex0 = 1;

	memset(&dag, 0, sizeof(dag));
	memset(&ps, 0, sizeof(ps));
	ps.p = fs_src;
	ps.dag = &dag;

	/* Parse top-level declarations until main() */
	while (*ps.p && !ps.err) {
		char kw[64];

		skip_ws(&ps);
		if (!*ps.p)
			break;
		if (!read_ident(&ps, kw, sizeof(kw))) {
			ps.err = 1;
			break;
		}
		if (strcmp(kw, "precision") == 0) {
			while (*ps.p && *ps.p != ';')
				ps.p++;
			if (*ps.p == ';')
				ps.p++;
			continue;
		}
		if (strcmp(kw, "void") == 0) {
			char fn[64];

			if (!read_ident(&ps, fn, sizeof(fn)) ||
			    strcmp(fn, "main") != 0 ||
			    !match_ch(&ps, '(')) {
				ps.err = 1;
				break;
			}
			skip_ws(&ps);
			if (strncmp(ps.p, "void", 4) == 0 &&
			    !isalnum((unsigned char)ps.p[4]))
				ps.p += 4;
			if (!match_ch(&ps, ')') || !match_ch(&ps, '{')) {
				ps.err = 1;
				break;
			}
			while (!ps.err && peek_ch(&ps) != '}' && *ps.p)
				parse_stmt(&ps);
			if (!match_ch(&ps, '}'))
				ps.err = 1;
			break;
		}
		if (strcmp(kw, "uniform") == 0 || strcmp(kw, "varying") == 0) {
			int is_uni = (strcmp(kw, "uniform") == 0);
			char ty[64], vname[64];
			int dim, k;

			if (!read_ident(&ps, ty, sizeof(ty))) {
				ps.err = 1;
				break;
			}
			if (is_qual(ty)) {
				if (!read_ident(&ps, ty, sizeof(ty))) {
					ps.err = 1;
					break;
				}
			}
			if (!read_ident(&ps, vname, sizeof(vname))) {
				ps.err = 1;
				break;
			}
			if (strcmp(ty, "sampler2D") == 0) {
				struct glsl_var *sv = add_var(&ps, vname, 3, 1);

				if (sv)
					sv->id[0] = (ps.num_samplers < 2) ?
							    ps.num_samplers++ :
							    1;
			} else if ((dim = type_dims(ty)) > 0) {
				struct glsl_var *v =
					add_var(&ps, vname, is_uni ? 1 : 2, dim);
				if (!v)
					break;
				if (is_uni) {
					for (k = 0; k < dim; k++)
						v->id[k] = dag_uniform(&dag, vname,
								       (uint8_t)k);
				} else {
					/* Varying color: PA[4..7] if texture2D present, else PA[0..3] */
					uint8_t base_pa = pre_tex0 ? 4U : 0U;

					for (k = 0; k < dim; k++)
						v->id[k] = dag_pa(&dag,
								  (uint8_t)(base_pa + k));
				}
			} else {
				ps.err = 1;
				break;
			}
			if (!match_ch(&ps, ';'))
				ps.err = 1;
			continue;
		}
		if (strcmp(kw, "const") == 0) {
			char ty[64], vname[64];
			int dim;

			if (!read_ident(&ps, ty, sizeof(ty)) ||
			    (dim = type_dims(ty)) <= 0 ||
			    !read_ident(&ps, vname, sizeof(vname)) ||
			    !match_ch(&ps, '=')) {
				ps.err = 1;
				break;
			}
			struct glsl_var *v = add_var(&ps, vname, 0, dim);
			struct glsl_val rhs = parse_expr(&ps);
			int k;

			if (!v || !match_ch(&ps, ';')) {
				ps.err = 1;
				break;
			}
			for (k = 0; k < dim; k++)
				v->id[k] = rhs.id[rhs.n == 1 ? 0 : k];
			continue;
		}
		ps.err = 1;
		break;
	}

	if (ps.err || dag.err || !ps.has_out)
		return 0;

	memset(&lc, 0, sizeof(lc));
	lc.dag = &dag;
	lc.buf.words = out->body_words;
	lc.buf.max_dwords = VITA_GLSL_MAX_USSEDW - 4U;

	/* PHAS LastPhase */
	emit_inst(&lc.buf, 0x00000000U, 0xFA440700U);

	for (c = 0; c < 4; c++) {
		int p;
		int reused = -1;

		for (p = 0; p < c; p++) {
			if (ps.out_id[c] == ps.out_id[p]) {
				reused = p;
				break;
			}
		}
		if (reused >= 0) {
			emit_vmad(&lc.buf, (uint32_t)c, UB_R, (uint32_t)reused,
				  UB_C1, 0U, UB_C0, 0U);
		} else {
			uint32_t free_mask = 0xFFU & ~((1U << (c + 1)) - 1U);

			eval_to_reg(&lc, ps.out_id[c], c, &free_mask);
		}
	}

	if (lc.err || lc.buf.overflow)
		return 0;

	out->valid = 1;
	out->uses_tex0 = ps.uses_tex0;
	out->uses_tex1 = ps.uses_tex1;
	out->uses_vtx_color = ps.uses_vtx_color;
	out->body_dwords = lc.buf.dwords;
	out->num_sa = lc.num_sa;
	memcpy(out->sa, lc.sa, sizeof(out->sa));
	return 1;
}
