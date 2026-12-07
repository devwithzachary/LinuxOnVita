/* SPDX-License-Identifier: MIT */
/*
 * vita_glsl_usse.h - GLSL ES 1.00 to PowerVR SGX543MP4+ USSE2 Fragment Compiler
 */

#ifndef VITA_GLSL_USSE_H
#define VITA_GLSL_USSE_H

#include <stdint.h>

#define VITA_GLSL_MAX_USSEDW	512U
#define VITA_GLSL_MAX_SA_SLOTS	4U

struct vita_glsl_sa_bind {
	char uniform_name[64];
	uint8_t comp;
	uint8_t valid;
};

struct vita_glsl_compiled {
	int valid;
	int uses_tex0;
	int uses_tex1;
	int uses_vtx_color;
	uint32_t body_dwords;
	uint32_t body_words[VITA_GLSL_MAX_USSEDW];
	struct vita_glsl_sa_bind sa[VITA_GLSL_MAX_SA_SLOTS];
	uint32_t num_sa;
};

int vita_glsl_compile_frag(const char *fs_src, const char *const *uni_names,
			   const uint32_t *uni_types, int num_unis,
			   struct vita_glsl_compiled *out);

uint32_t vita_glsl_emit_variant(const struct vita_glsl_compiled *c,
				int blend_en, uint32_t blend_mode,
				uint32_t *dst_words, uint32_t max_dwords);

#endif /* VITA_GLSL_USSE_H */
