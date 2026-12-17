/* SPDX-License-Identifier: MIT */
/*
 * vita_gles2.c - Hardware-Accelerated libGLESv2.so.2 for PlayStation Vita
 * SGX543MP4+
 *
 * Implements OpenGL ES 2.0 on top of vita-drm v1.2+ (56 MB CDRAM 3D GEM Heap +
 * zero-copy multi-draw DRM_IOCTL_VITA_SUBMIT_3D + ARMv7 NEON YUV420/NV12 video
 * fusion for Moonlight / SDL2 / mpv + Gouraud normal shading for
 * es2gears/gl4es).
 */

#include "vita_gl_internal.h"
#include "vita_glsl_usse.h"

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/* OpenGL ES 2.0 core types & constants */
typedef void GLvoid;
typedef char GLchar;
typedef unsigned int GLenum;
typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
typedef signed char GLbyte;
typedef short GLshort;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLubyte;
typedef unsigned short GLushort;
typedef unsigned int GLuint;
typedef float GLfloat;
typedef float GLclampf;
typedef int32_t GLfixed;
typedef intptr_t GLintptr;
typedef ssize_t GLsizeiptr;

#define GL_FALSE 0
#define GL_TRUE 1
#define GL_NO_ERROR 0
#define GL_INVALID_ENUM 0x0500
#define GL_INVALID_VALUE 0x0501
#define GL_INVALID_OPERATION 0x0502
#define GL_OUT_OF_MEMORY 0x0505
#define GL_INVALID_FRAMEBUFFER_OPERATION 0x0506

#define GL_DEPTH_BUFFER_BIT 0x00000100
#define GL_STENCIL_BUFFER_BIT 0x00000400
#define GL_COLOR_BUFFER_BIT 0x00004000

#define GL_POINTS 0x0000
#define GL_LINES 0x0001
#define GL_LINE_LOOP 0x0002
#define GL_LINE_STRIP 0x0003
#define GL_TRIANGLES 0x0004
#define GL_TRIANGLE_STRIP 0x0005
#define GL_TRIANGLE_FAN 0x0006
#define GL_QUADS 0x0007

#define GL_NEVER 0x0200
#define GL_LESS 0x0201
#define GL_EQUAL 0x0202
#define GL_LEQUAL 0x0203
#define GL_GREATER 0x0204
#define GL_NOTEQUAL 0x0205
#define GL_GEQUAL 0x0206
#define GL_ALWAYS 0x0207

#define GL_ZERO 0x0000
#define GL_ONE 0x0001
#define GL_SRC_COLOR 0x0300
#define GL_ONE_MINUS_SRC_COLOR 0x0301
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_DST_ALPHA 0x0304
#define GL_ONE_MINUS_DST_ALPHA 0x0305
#define GL_DST_COLOR 0x0306
#define GL_ONE_MINUS_DST_COLOR 0x0307
#define GL_SRC_ALPHA_SATURATE 0x0308

#define GL_FRONT 0x0404
#define GL_BACK 0x0405
#define GL_FRONT_AND_BACK 0x0408
#define GL_CW 0x0900
#define GL_CCW 0x0901

#define GL_CULL_FACE 0x0B44
#define GL_DEPTH_TEST 0x0B71
#define GL_STENCIL_TEST 0x0B90
#define GL_VIEWPORT 0x0BA2
#define GL_ALPHA_TEST 0x0BC0
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_BOX 0x0C10
#define GL_SCISSOR_TEST 0x0C11
#define GL_UNPACK_ROW_LENGTH_EXT 0x0CF2
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_MAX_TEXTURE_SIZE 0x0D33
#define GL_MAX_VIEWPORT_DIMS 0x0D3A
#define GL_SUBPIXEL_BITS 0x0D50
#define GL_RED_BITS 0x0D52
#define GL_GREEN_BITS 0x0D53
#define GL_BLUE_BITS 0x0D54
#define GL_ALPHA_BITS 0x0D55
#define GL_DEPTH_BITS 0x0D56
#define GL_STENCIL_BITS 0x0D57
#define GL_KEEP 0x1E00
#define GL_REPLACE 0x1E01
#define GL_INCR 0x1E02
#define GL_DECR 0x1E03
#define GL_INVERT 0x150A
#define GL_INCR_WRAP 0x8507
#define GL_DECR_WRAP 0x8508
#define GL_MAX_TEXTURE_UNITS_GL1 0x84E2

#define GL_BYTE 0x1400
#define GL_UNSIGNED_BYTE 0x1401
#define GL_SHORT 0x1402
#define GL_UNSIGNED_SHORT 0x1403
#define GL_INT 0x1404
#define GL_UNSIGNED_INT 0x1405
#define GL_FLOAT 0x1406
#define GL_FIXED 0x140C
#define GL_HALF_FLOAT_OES 0x8D61

#define GL_RED_EXT 0x1903
#define GL_ALPHA 0x1906
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_LUMINANCE 0x1909
#define GL_LUMINANCE_ALPHA 0x190A
#define GL_BGRA_EXT 0x80E1
#define GL_RG_EXT 0x8227
#define GL_RGB565 0x8D62
#define GL_RGBA4 0x8056
#define GL_RGB5_A1 0x8057
#define GL_RGB8_OES 0x8051
#define GL_RGBA8_OES 0x8058
#define GL_DEPTH_COMPONENT16 0x81A5
#define GL_DEPTH_COMPONENT24_OES 0x81A6
#define GL_DEPTH24_STENCIL8_OES 0x88F0

#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define GL_UNSIGNED_INT_8_8_8_8 0x8035
#define GL_UNSIGNED_SHORT_1_5_5_5_REV 0x8036
#define GL_UNSIGNED_SHORT_5_6_5 0x8363
#define GL_UNSIGNED_SHORT_4_4_4_4_REV 0x8365
#define GL_UNSIGNED_INT_8_8_8_8_REV 0x8367

#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_EXTENSIONS 0x1F03
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C

#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_NEAREST_MIPMAP_NEAREST 0x2700
#define GL_LINEAR_MIPMAP_NEAREST 0x2701
#define GL_NEAREST_MIPMAP_LINEAR 0x2702
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_CLAMP 0x2900
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_BORDER 0x812D
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_MIRRORED_REPEAT 0x8370

#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE_EXTERNAL_OES 0x8D65
#define GL_TEXTURE0 0x84C0
#define GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS 0x8B4D
#define GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS 0x8B4C
#define GL_MAX_TEXTURE_IMAGE_UNITS 0x8872
#define GL_MAX_VERTEX_ATTRIBS 0x8869
#define GL_MAX_VERTEX_UNIFORM_VECTORS 0x8DFB
#define GL_MAX_VARYING_VECTORS 0x8DFC
#define GL_MAX_FRAGMENT_UNIFORM_VECTORS 0x8DFD
#define GL_MAX_RENDERBUFFER_SIZE 0x84E8
#define GL_NUM_SHADER_BINARY_FORMATS 0x8DF9
#define GL_SHADER_COMPILER 0x8DFA

#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_BUFFER_SIZE 0x8764
#define GL_BUFFER_USAGE 0x8765
#define GL_WRITE_ONLY_OES 0x88B9

#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_VALIDATE_STATUS 0x8B83
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_ACTIVE_UNIFORMS 0x8B86
#define GL_ACTIVE_UNIFORM_MAX_LENGTH 0x8B87
#define GL_ACTIVE_ATTRIBUTES 0x8B89
#define GL_ACTIVE_ATTRIBUTE_MAX_LENGTH 0x8B8A
#define GL_CURRENT_PROGRAM 0x8B8D

#define GL_FLOAT_VEC2 0x8B50
#define GL_FLOAT_VEC3 0x8B51
#define GL_FLOAT_VEC4 0x8B52
#define GL_INT_VEC2 0x8B53
#define GL_INT_VEC3 0x8B54
#define GL_INT_VEC4 0x8B55
#define GL_FLOAT_MAT2 0x8B5A
#define GL_FLOAT_MAT3 0x8B5B
#define GL_FLOAT_MAT4 0x8B5C
#define GL_SAMPLER_2D 0x8B5E

#define GL_FRAMEBUFFER 0x8D40
#define GL_RENDERBUFFER 0x8D41
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_STENCIL_ATTACHMENT 0x8D20
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT 0x8CD6
#define GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT 0x8CD7
#define GL_FRAMEBUFFER_INCOMPLETE_DIMENSIONS 0x8CD9
#define GL_FRAMEBUFFER_UNSUPPORTED 0x8CDD
#define GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE 0x8CD0
#define GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME 0x8CD1
#define GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL 0x8CD2
#define GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_CUBE_MAP_FACE 0x8CD3
#define GL_TEXTURE 0x1702
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define GL_RENDERBUFFER_BINDING 0x8CA7
#define GL_RENDERBUFFER_WIDTH 0x8D42
#define GL_RENDERBUFFER_HEIGHT 0x8D43
#define GL_RENDERBUFFER_INTERNAL_FORMAT 0x8D44
#define GL_GENERATE_MIPMAP 0x8191
#define GL_BGR_EXT 0x80E0
#define GL_DEPTH_COMPONENT24 0x81A6

/* Capacity limits */
#define VITA_GL_MAX_BUFFERS 512
#define VITA_GL_MAX_TEXTURES 4096
#define VITA_GL_MAX_SHADERS 128
#define VITA_GL_MAX_PROGRAMS 128
#define VITA_GL_MAX_FBOS 64
#define VITA_GL_MAX_RBOS 64
#define VITA_GL_MAX_ATTRIBS 16
#define VITA_GL_MAX_UNIFORMS 64
#define VITA_GL_MAX_TEX_UNITS 8
#define VITA_GL_MAX_SCENE_CMDS 1536
#define VITA_GL_STREAM_BYTES (8U * 1024U * 1024U)

struct vita_cdram_bo {
  uint32_t handle;
  uint32_t sgx_va;
  uint64_t size;
  void *map;
};

struct vita_gl_buffer {
  int used;
  GLenum usage;
  size_t size;
  uint8_t *sys_data;
};

struct vita_gl_texture {
  int used;
  uint32_t width;
  uint32_t height;
  uint32_t stride;
  uint32_t hw_fmt;
  GLenum gl_fmt;
  GLenum min_filter;
  GLenum mag_filter;
  GLenum wrap_s;
  GLenum wrap_t;
  struct vita_cdram_bo bo;
  uint8_t *raw_plane;
  size_t raw_plane_bytes;
  int bo_dirty;
  int external_bo;
  int generate_mipmap;
  int has_mipmaps;
  uint32_t gen;
};

struct vita_gl_shader {
  int used;
  GLenum type;
  char *source;
  int compiled;
};

struct vita_gl_var {
  char name[64];
  GLenum type;
  int size;
  int location;
  float fval[16];
  int ival[4];
};

#define VITA_YUV_NONE 0
#define VITA_YUV_I420 1
#define VITA_YUV_NV12 2

struct vita_gl_program {
  int used;
  GLuint vs_id;
  GLuint fs_id;
  int linked;
  int num_bound_attribs;
  struct {
    char name[64];
    int location;
  } bound_attribs[VITA_GL_MAX_ATTRIBS];
  int num_attribs;
  struct vita_gl_var attribs[VITA_GL_MAX_ATTRIBS];
  int attr_pos;
  int attr_col;
  int attr_uv;
  int attr_uv1;
  int attr_nrm;
  int num_uniforms;
  struct vita_gl_var uniforms[VITA_GL_MAX_UNIFORMS];
  int uni_mvp;
  int uni_proj;
  int uni_mv;
  int uni_nrm_mat;
  int uni_light_pos;
  int uni_color;
  int uni_alpha;
  int uni_screen_size;
  int num_samplers;
  int uni_samplers[4];
  int yuv_mode;
  int fs_uses_vtxcol;
  int fs_alpha_mask;
  int mtex_scale2x;
  struct vita_glsl_compiled compiled_fs;
};

struct vita_gl_attrib_state {
  int enabled;
  GLint size;
  GLenum type;
  GLboolean normalized;
  GLsizei stride;
  const void *ptr;
  GLuint vbo;
  float cur[4];
};

struct vita_gl_fbo {
  int used;
  GLuint color_tex;
  GLuint color_rbo;
  GLuint depth_tex;
  GLuint depth_rbo;
  GLuint stencil_tex;
  GLuint stencil_rbo;
  GLuint depth_stencil_tex;
  GLuint depth_stencil_rbo;
};

struct vita_gl_rbo {
  int used;
  GLenum format;
  uint32_t width;
  uint32_t height;
  uint32_t stride;
  uint32_t hw_fmt;
  int is_color;
  struct vita_cdram_bo bo;
};

struct vita_gl_context {
  int drm_fd;
  GLenum last_error;

  /* Bound default surface */
  uint32_t win_handle;
  uint32_t win_stride;
  uint32_t win_fmt;
  uint32_t win_w;
  uint32_t win_h;
  void *win_map;

  /* Viewport & scissor */
  int vp_x, vp_y, vp_w, vp_h;
  int sc_x, sc_y, sc_w, sc_h;
  int scissor_en;

  /* Pipeline state */
  int depth_test_en;
  int depth_write_en;
  GLenum depth_func;
  float depth_near;
  float depth_far;
  int cull_en;
  GLenum cull_mode;
  GLenum front_face;
  int blend_en;
  GLenum blend_src;
  GLenum blend_dst;
  int alpha_test_en;
  GLenum alpha_func;
  float alpha_ref;
  int stencil_test_en;
  GLenum stencil_func;
  int stencil_ref;
  uint8_t stencil_cmp_mask;
  uint8_t stencil_write_mask;
  GLenum stencil_sfail;
  GLenum stencil_dpfail;
  GLenum stencil_dppass;
  uint8_t clear_stencil;
  uint8_t color_mask;
  float clear_rgba[4];
  float clear_depth;

  /* Pixel unpack / pack */
  int unpack_align;
  int pack_align;
  int unpack_row_length;

  /* Bindings */
  GLuint array_buf;
  GLuint elem_buf;
  GLuint active_tex_unit;
  GLuint bound_tex[VITA_GL_MAX_TEX_UNITS];
  GLuint cur_program;
  GLuint bound_fbo;
  GLuint read_fbo;
  GLuint bound_rbo;

  /* Vertex attributes */
  struct vita_gl_attrib_state vattr[VITA_GL_MAX_ATTRIBS];

  /* Object tables (1-based IDs) */
  struct vita_gl_buffer buffers[VITA_GL_MAX_BUFFERS];
  struct vita_gl_texture textures[VITA_GL_MAX_TEXTURES];
  struct vita_gl_shader shaders[VITA_GL_MAX_SHADERS];
  struct vita_gl_program programs[VITA_GL_MAX_PROGRAMS];
  struct vita_gl_fbo fbos[VITA_GL_MAX_FBOS];
  struct vita_gl_rbo rbos[VITA_GL_MAX_RBOS];

  /* 8 MB CDRAM streaming ring + batched scene commands */
  struct vita_cdram_bo stream_bo;
  uint32_t stream_off;
  struct drm_vita_3d_cmd_ext cmds[VITA_GL_MAX_SCENE_CMDS];
  uint32_t num_cmds;
  int scene_has_clear;
  float scene_clear_rgba[4];
  float scene_clear_depth;
  uint8_t scene_clear_stencil;
  int scene_has_stencil_clear;
  uint32_t scene_target_handle;

  /* Mid-frame color & depth buffer preservation across multi-pass flushes */
  struct vita_cdram_bo preserve_bo;
  int scene_preserve_color;
  uint32_t scene_preserve_target;
  uint32_t scene_preserve_w;
  uint32_t scene_preserve_h;
  uint32_t scene_preserve_stride;
  uint32_t scene_preserve_fmt;

  struct vita_cdram_bo zls_bo;
  int scene_preserve_depth;
  int scene_preserve_stencil;
  uint32_t scene_preserve_depth_target;

  /* Per-scene compiled GLSL -> SGX543 USSE2 multi-shader pool (12 KB max) */
  uint32_t scene_usse[3072];
  uint32_t scene_usse_dwords;
  struct {
    GLuint prog_id;
    uint8_t blend_en;
    uint8_t blend_mode;
    uint16_t inst_off;
  } scene_usse_cache[64];
  uint32_t scene_usse_cache_cnt;

  /* Cached multi-plane YUV->RGBA CDRAM fusion texture */
  struct vita_cdram_bo yuv_bo;
  uint32_t yuv_w;
  uint32_t yuv_h;
  uint32_t yuv_stride;
  uint32_t yuv_gen[3];
};

static struct vita_gl_context *g_ctx;
static uint32_t g_trace_clip_drops;
static uint32_t g_trace_draw_skips;

static int vita_gl_trace_enabled(void) {
  static int cached = -1;

  if (cached < 0) {
    const char *e = getenv("VITA_GL_TRACE");

    cached = (e && e[0] == '1') ? 1 : 0;
  }
  return cached;
}

static int gl_xioctl(int fd, unsigned long req, void *arg) {
  int r;

  do {
    r = ioctl(fd, req, arg);
  } while (r == -1 && errno == EINTR);
  return r;
}

static inline uint32_t f2u32(float f) {
  uint32_t u;

  memcpy(&u, &f, sizeof(u));
  return u;
}

static int gpu_bo_alloc_flags(int fd, uint64_t size, uint32_t align,
                              uint32_t flags, struct vita_cdram_bo *bo) {
  struct drm_vita_gem_create creq;
  void *m;

  memset(bo, 0, sizeof(*bo));
  if (fd < 0 || size == 0ULL)
    return -1;

  memset(&creq, 0, sizeof(creq));
  creq.size = size;
  creq.align = align ? align : 4096U;
  creq.flags = flags;
  if (gl_xioctl(fd, DRM_IOCTL_VITA_GEM_CREATE, &creq) < 0)
    return -1;

  m = mmap(NULL, (size_t)creq.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
           (off_t)creq.mmap_offset);
  if (m == MAP_FAILED) {
    struct drm_gem_close cl = {creq.handle, 0};

    gl_xioctl(fd, DRM_IOCTL_GEM_CLOSE, &cl);
    return -1;
  }

  bo->handle = creq.handle;
  bo->sgx_va = creq.sgx_va;
  bo->size = creq.size;
  bo->map = m;
  return 0;
}

static int cdram_bo_alloc(int fd, uint64_t size, uint32_t align,
                          struct vita_cdram_bo *bo) {
  return gpu_bo_alloc_flags(fd, size, align, 0U, bo);
}

static int tex_bo_alloc(int fd, uint64_t size, uint32_t align,
                        struct vita_cdram_bo *bo) {
  static int force_dram = -1;
  static int spill_logged = 0;

  if (force_dram < 0) {
    const char *env = getenv("VITA_GL_FORCE_DRAM_TEX");

    force_dram = (env && env[0] == '1') ? 1 : 0;
  }

  if (force_dram) {
    if (gpu_bo_alloc_flags(fd, size, align, VITA_GEM_CREATE_DRAM, bo) == 0)
      return 0;
    return gpu_bo_alloc_flags(fd, size, align, 0U, bo);
  }

  if (gpu_bo_alloc_flags(fd, size, align, 0U, bo) == 0)
    return 0;

  if (gpu_bo_alloc_flags(fd, size, align, VITA_GEM_CREATE_DRAM, bo) == 0) {
    if (!spill_logged) {
      spill_logged = 1;
      fprintf(stderr, "[vita-gles] CDRAM 3D heap full, spilling textures to "
                      "virtualized BIF MMU DRAM\n");
    }
    return 0;
  }
  return -1;
}

static void cdram_bo_free(int fd, struct vita_cdram_bo *bo) {
  if (!bo)
    return;
  if (bo->map)
    munmap(bo->map, (size_t)bo->size);
  if (fd >= 0 && bo->handle) {
    struct drm_gem_close cl = {bo->handle, 0};

    gl_xioctl(fd, DRM_IOCTL_GEM_CLOSE, &cl);
  }
  memset(bo, 0, sizeof(*bo));
}

static void tex_release_bo(int fd, struct vita_gl_texture *t) {
  if (!t)
    return;
  if (t->external_bo) {
    memset(&t->bo, 0, sizeof(t->bo));
    t->external_bo = 0;
    return;
  }
  cdram_bo_free(fd, &t->bo);
}

static void active_render_target(struct vita_gl_context *ctx, uint32_t *handle,
                                 uint32_t *stride, uint32_t *fmt, uint32_t *w,
                                 uint32_t *h, void **map_out, int *is_fbo) {
  if (ctx->bound_fbo > 0U && ctx->bound_fbo < VITA_GL_MAX_FBOS &&
      ctx->fbos[ctx->bound_fbo].used) {
    struct vita_gl_fbo *f = &ctx->fbos[ctx->bound_fbo];
    GLuint tid = f->color_tex;
    GLuint rid = f->color_rbo;

    if (tid > 0U && tid < VITA_GL_MAX_TEXTURES && ctx->textures[tid].used &&
        ctx->textures[tid].bo.handle) {
      struct vita_gl_texture *t = &ctx->textures[tid];

      *handle = t->bo.handle;
      *stride = t->stride;
      *fmt = (t->hw_fmt == VITA_PTLA_FMT_RGB565) ? VITA_PTLA_FMT_RGB565
                                                 : VITA_PTLA_FMT_ARGB8888;
      *w = t->width;
      *h = t->height;
      *map_out = t->bo.map;
      *is_fbo = 1;
      return;
    }
    if (rid > 0U && rid < VITA_GL_MAX_RBOS && ctx->rbos[rid].used &&
        ctx->rbos[rid].is_color && ctx->rbos[rid].bo.handle) {
      struct vita_gl_rbo *r = &ctx->rbos[rid];

      *handle = r->bo.handle;
      *stride = r->stride;
      *fmt = (r->hw_fmt == VITA_PTLA_FMT_RGB565) ? VITA_PTLA_FMT_RGB565
                                                 : VITA_PTLA_FMT_ARGB8888;
      *w = r->width;
      *h = r->height;
      *map_out = r->bo.map;
      *is_fbo = 1;
      return;
    }
  }
  *handle = ctx->win_handle;
  *stride = ctx->win_stride;
  *fmt = ctx->win_fmt ? ctx->win_fmt : VITA_PTLA_FMT_ARGB8888;
  *w = ctx->win_w;
  *h = ctx->win_h;
  *map_out = ctx->win_map;
  *is_fbo = 0;
}

static uint32_t pack_argb8888(const float c[4]) {
  int r = (int)(c[0] * 255.0f + 0.5f);
  int g = (int)(c[1] * 255.0f + 0.5f);
  int b = (int)(c[2] * 255.0f + 0.5f);
  int a = (int)(c[3] * 255.0f + 0.5f);

  if (r < 0)
    r = 0;
  else if (r > 255)
    r = 255;
  if (g < 0)
    g = 0;
  else if (g > 255)
    g = 255;
  if (b < 0)
    b = 0;
  else if (b > 255)
    b = 255;
  if (a < 0)
    a = 0;
  else if (a > 255)
    a = 255;
  return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) |
         (uint32_t)b;
}

static int ensure_zls_bo(struct vita_gl_context *ctx, uint32_t w, uint32_t h) {
  uint64_t need = (uint64_t)((w + 31U) & ~31U) * ((h + 31U) & ~31U) * 5ULL;

  if (!ctx || ctx->drm_fd < 0 || need == 0ULL)
    return -1;
  if (!ctx->zls_bo.handle || ctx->zls_bo.size < need) {
    cdram_bo_free(ctx->drm_fd, &ctx->zls_bo);
    if (cdram_bo_alloc(ctx->drm_fd, need, 4096U, &ctx->zls_bo) < 0)
      return -1;
  }
  return 0;
}

static void vita_gl_ctx_flush_ex(struct vita_gl_context *ctx, int store_depth) {
  uint32_t rt_handle = 0, rt_stride = 0, rt_fmt = 0, rt_w = 0, rt_h = 0;
  void *rt_map = NULL;
  int is_fbo = 0;

  if (!ctx || ctx->drm_fd < 0)
    return;

  active_render_target(ctx, &rt_handle, &rt_stride, &rt_fmt, &rt_w, &rt_h,
                       &rt_map, &is_fbo);
  if (!rt_handle || rt_w < 32U || rt_h < 32U) {
    ctx->num_cmds = 0U;
    ctx->stream_off = 0U;
    ctx->scene_has_clear = 0;
    ctx->scene_preserve_depth = 0;
    ctx->scene_usse_dwords = 0U;
    ctx->scene_usse_cache_cnt = 0U;
    return;
  }

  if (ctx->num_cmds == 0U) {
    if (ctx->scene_has_clear) {
      struct drm_vita_ptla_fill pf;

      memset(&pf, 0, sizeof(pf));
      pf.dst_handle = rt_handle;
      pf.dst_stride = rt_stride;
      pf.fmt = rt_fmt;
      pf.width = rt_w;
      pf.height = rt_h;
      pf.color = pack_argb8888(ctx->scene_clear_rgba);
      gl_xioctl(ctx->drm_fd, DRM_IOCTL_VITA_PTLA_FILL, &pf);
    }
    ctx->scene_has_clear = 0;
    ctx->scene_has_stencil_clear = 0;
    ctx->stream_off = 0U;
    ctx->scene_preserve_depth = 0;
    ctx->scene_preserve_stencil = 0;
    ctx->scene_usse_dwords = 0U;
    ctx->scene_usse_cache_cnt = 0U;
    return;
  }

  struct drm_vita_submit_3d sub;
  const float *clr =
      ctx->scene_has_clear ? ctx->scene_clear_rgba : ctx->clear_rgba;
  float cdepth =
      ctx->scene_has_clear ? ctx->scene_clear_depth : ctx->clear_depth;

  memset(&sub, 0, sizeof(sub));
  sub.cmds_ptr = (uintptr_t)ctx->cmds;
  sub.num_cmds = ctx->num_cmds;
  sub.dst_handle = rt_handle;
  sub.dst_stride = rt_stride;
  sub.dst_fmt = rt_fmt;
  sub.width = rt_w;
  sub.height = rt_h;
  sub.clear_depth = f2u32(cdepth);
  sub.clear_rgba[0] = f2u32(clr[0]);
  sub.clear_rgba[1] = f2u32(clr[1]);
  sub.clear_rgba[2] = f2u32(clr[2]);
  sub.clear_rgba[3] = f2u32(clr[3]);
  sub.flags |= VITA_SUBMIT_3D_CMD_EXT;
  if (ctx->scene_has_stencil_clear) {
    sub.flags |= VITA_SUBMIT_3D_STENCIL_CLEAR |
                 (((uint32_t)ctx->scene_clear_stencil
                   << VITA_SUBMIT_3D_CLEAR_STENCIL_SHIFT) &
                  VITA_SUBMIT_3D_CLEAR_STENCIL_MASK);
  }
  if (ctx->scene_usse_dwords > 0U) {
    sub.usse_frag_ptr = (uintptr_t)ctx->scene_usse;
    sub.usse_frag_dwords = ctx->scene_usse_dwords;
  }
  sub.in_fence_fd = -1;
  sub.out_fence_fd = -1;

  static int g_zls_load_disabled = 0;

  if (!g_zls_load_disabled && ctx->scene_preserve_depth &&
      ctx->scene_preserve_depth_target == rt_handle && ctx->zls_bo.handle) {
    sub.flags |= VITA_SUBMIT_3D_DEPTH_LOAD;
    if (ctx->scene_preserve_stencil)
      sub.flags |= VITA_SUBMIT_3D_STENCIL_LOAD;
    sub.zls_handle = ctx->zls_bo.handle;
  }
  if (store_depth && ensure_zls_bo(ctx, rt_w, rt_h) == 0) {
    sub.flags |= VITA_SUBMIT_3D_DEPTH_STORE;
    if (ctx->scene_preserve_stencil || ctx->stencil_test_en ||
        ctx->scene_has_stencil_clear)
      sub.flags |= VITA_SUBMIT_3D_STENCIL_STORE;
    sub.zls_handle = ctx->zls_bo.handle;
  }

  {
    static int err_cnt;
    static int trace_cnt;
    static int submit_seq;
    int rc = gl_xioctl(ctx->drm_fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub);

    if (rc < 0 && errno == EFAULT && (sub.flags & VITA_SUBMIT_3D_DEPTH_LOAD)) {
      if (!g_zls_load_disabled) {
        g_zls_load_disabled = 1;
        fprintf(stderr, "[vita-gles] ZLS depth load faulted (EFAULT), "
                        "disabling ZLS_LOAD and retrying\n");
      }
      sub.flags &= ~(VITA_SUBMIT_3D_DEPTH_LOAD | VITA_SUBMIT_3D_STENCIL_LOAD);
      if (!(sub.flags &
            (VITA_SUBMIT_3D_DEPTH_STORE | VITA_SUBMIT_3D_STENCIL_STORE)))
        sub.zls_handle = 0U;
      rc = gl_xioctl(ctx->drm_fd, DRM_IOCTL_VITA_SUBMIT_3D, &sub);
    }

    if (rc < 0 && err_cnt < 10) {
      err_cnt++;
      fprintf(stderr,
              "[vita-gles] SUBMIT_3D failed: errno=%d cmds=%u w=%u h=%u "
              "flags=0x%x\n",
              errno, sub.num_cmds, sub.width, sub.height, sub.flags);
    }
    submit_seq++;
    if (vita_gl_trace_enabled() &&
        (trace_cnt < 8 || ((submit_seq % 60) == 0 && trace_cnt < 20))) {
      uint32_t px_mid = 0U, px_tl = 0U, px_tr = 0U;

      if (rt_map && rt_stride >= 4U) {
        px_tl = *(volatile uint32_t *)((const uint8_t *)rt_map +
                                       (size_t)(rt_h / 4U) * (size_t)rt_stride +
                                       (size_t)(rt_w / 4U) * 4U);
        px_tr = *(volatile uint32_t *)((const uint8_t *)rt_map +
                                       (size_t)(rt_h / 4U) * (size_t)rt_stride +
                                       (size_t)((rt_w * 3U) / 4U) * 4U);
        px_mid =
            *(volatile uint32_t *)((const uint8_t *)rt_map +
                                   (size_t)(rt_h / 2U) * (size_t)rt_stride +
                                   (size_t)(rt_w / 2U) * 4U);
      }
      trace_cnt++;
      fprintf(stderr,
              "[vita-gles] SUBMIT_3D #%d (seq=%d): rc=%d cmds=%u flags=0x%x "
              "clr=(%.2f,%.2f,%.2f,%.2f) z=%.2f px=(0x%08x,0x%08x,0x%08x) "
              "clip_drops=%u skips=%u\n",
              trace_cnt, submit_seq, rc, sub.num_cmds, sub.flags, clr[0],
              clr[1], clr[2], clr[3], cdepth, px_tl, px_mid, px_tr,
              g_trace_clip_drops, g_trace_draw_skips);
      if (submit_seq == 120) {
        uint32_t ci;

        for (ci = 0; ci < sub.num_cmds && ci < 32U; ci++) {
          const struct drm_vita_3d_cmd *c = &ctx->cmds[ci].base;

          fprintf(stderr,
                  "[vita-gles]   cmd[%u]: vtx=%u idx=%u flags=0x%x tex=%ux%u "
                  "vp=(%u,%u,%u,%u)\n",
                  ci, c->num_vertices, c->num_indices, c->flags, c->tex_width,
                  c->tex_height, c->vp_x, c->vp_y, c->vp_w, c->vp_h);
          if (ci < 3U || ci == 8U || ci == 17U) {
            uint32_t tpx00 = 0U, tpx = 0U;
            float fr = 0.0f, fg = 0.0f, fb = 0.0f, fa = 0.0f;

            if (c->tex_handle != 0U) {
              uint32_t tid;

              for (tid = 1U; tid < VITA_GL_MAX_TEXTURES; tid++) {
                const struct vita_gl_texture *t = &ctx->textures[tid];

                if (t->used && t->bo.handle == c->tex_handle && t->bo.map &&
                    t->width > 0U && t->height > 0U) {
                  const uint8_t *p0 = (const uint8_t *)t->bo.map;
                  const uint8_t *p =
                      (const uint8_t *)t->bo.map +
                      (size_t)(t->height / 2U) * (size_t)t->stride +
                      (size_t)(t->width / 2U) *
                          (t->hw_fmt == VITA_PTLA_FMT_RGB565 ? 2U : 4U);

                  tpx00 = (t->hw_fmt == VITA_PTLA_FMT_RGB565)
                              ? (uint32_t)(*(const uint16_t *)p0)
                              : (*(const uint32_t *)p0);
                  tpx = (t->hw_fmt == VITA_PTLA_FMT_RGB565)
                            ? (uint32_t)(*(const uint16_t *)p)
                            : (*(const uint32_t *)p);
                  break;
                }
              }
            }
            memcpy(&fr, &c->frag_rgba[0], sizeof(float));
            memcpy(&fg, &c->frag_rgba[1], sizeof(float));
            memcpy(&fb, &c->frag_rgba[2], sizeof(float));
            memcpy(&fa, &c->frag_rgba[3], sizeof(float));
            if (c->vbo_handle == ctx->stream_bo.handle && ctx->stream_bo.map &&
                (uint64_t)c->vbo_offset + sizeof(struct drm_vita_3d_vertex) <=
                    ctx->stream_bo.size) {
              const struct drm_vita_3d_vertex *v0 =
                  (const struct drm_vita_3d_vertex *)((const uint8_t *)
                                                          ctx->stream_bo.map +
                                                      c->vbo_offset);
              float m[16];
              float xc, yc, zc, wc, nx = 0.0f, ny = 0.0f, nz = 0.0f;

              memcpy(m, c->mvp, sizeof(m));
              xc = m[0] * v0->x + m[1] * v0->y + m[2] * v0->z + m[3];
              yc = m[4] * v0->x + m[5] * v0->y + m[6] * v0->z + m[7];
              zc = m[8] * v0->x + m[9] * v0->y + m[10] * v0->z + m[11];
              wc = m[12] * v0->x + m[13] * v0->y + m[14] * v0->z + m[15];
              if (fabsf(wc) > 1e-6f) {
                nx = xc / wc;
                ny = yc / wc;
                nz = zc / wc;
              }
              fprintf(
                  stderr,
                  "[vita-gles]     tpx=(0x%08x,0x%08x) "
                  "tint=(%.2f,%.2f,%.2f,%.2f) v0=(%.1f,%.1f,%.1f uv=%.2f,%.2f) "
                  "clip=(%.1f,%.1f,%.1f,%.1f) ndc=(%.2f,%.2f,%.2f)\n",
                  tpx00, tpx, fr, fg, fb, fa, v0->x, v0->y, v0->z, v0->u, v0->v,
                  xc, yc, zc, wc, nx, ny, nz);
            } else {
              fprintf(stderr,
                      "[vita-gles]     tpx=(0x%08x,0x%08x) "
                      "tint=(%.2f,%.2f,%.2f,%.2f) vbo=%u\n",
                      tpx00, tpx, fr, fg, fb, fa, c->vbo_handle);
            }
          }
        }
      }
    }
  }

  if (is_fbo && ctx->bound_fbo > 0U) {
    GLuint tid = ctx->fbos[ctx->bound_fbo].color_tex;

    if (tid > 0U && tid < VITA_GL_MAX_TEXTURES &&
        ctx->textures[tid].hw_fmt != VITA_PTLA_FMT_RGB565)
      ctx->textures[tid].hw_fmt = VITA_PTLA_FMT_ARGB8888;
  }

  ctx->num_cmds = 0U;
  ctx->stream_off = 0U;
  ctx->scene_has_clear = 0;
  ctx->scene_has_stencil_clear = 0;
  ctx->scene_preserve_color = 0;
  ctx->scene_preserve_depth = 0;
  ctx->scene_preserve_stencil = 0;
  ctx->scene_usse_dwords = 0U;
  ctx->scene_usse_cache_cnt = 0U;
}

void vita_gl_ctx_flush(struct vita_gl_context *ctx) {
  vita_gl_ctx_flush_ex(ctx, 0);
}

static int tex_is_queued_in_scene(const struct vita_gl_context *ctx,
                                  uint32_t bo_handle) {
  uint32_t i;

  if (!ctx || !bo_handle)
    return 0;
  for (i = 0U; i < ctx->num_cmds; i++) {
    if (ctx->cmds[i].base.tex_handle == bo_handle ||
        ctx->cmds[i].tex1_handle == bo_handle)
      return 1;
  }
  return 0;
}

static void vita_gl_flush_preserving_state(struct vita_gl_context *ctx,
                                           int preserve_depth) {
  uint32_t rt_handle = 0, rt_stride = 0, rt_fmt = 0, rt_w = 0, rt_h = 0;
  void *rt_map = NULL;
  int is_fbo = 0;
  uint64_t need_bytes;
  struct drm_vita_ptla_blit bl;

  if (!ctx || ctx->drm_fd < 0)
    return;
  if (ctx->num_cmds == 0U && !ctx->scene_has_clear)
    return;

  int had_stencil = ctx->stencil_test_en || ctx->scene_preserve_stencil ||
                    ctx->scene_has_stencil_clear;
  vita_gl_ctx_flush_ex(ctx, preserve_depth);
  active_render_target(ctx, &rt_handle, &rt_stride, &rt_fmt, &rt_w, &rt_h,
                       &rt_map, &is_fbo);
  if (!rt_handle || rt_w < 32U || rt_h < 32U)
    return;

  if (preserve_depth && ctx->zls_bo.handle) {
    ctx->scene_preserve_depth = 1;
    ctx->scene_preserve_stencil = had_stencil;
    ctx->scene_preserve_depth_target = rt_handle;
  } else {
    ctx->scene_preserve_depth = 0;
    ctx->scene_preserve_stencil = 0;
  }

  need_bytes = (uint64_t)rt_stride * rt_h;
  if (!ctx->preserve_bo.handle || ctx->preserve_bo.size < need_bytes) {
    cdram_bo_free(ctx->drm_fd, &ctx->preserve_bo);
    if (cdram_bo_alloc(ctx->drm_fd, need_bytes, 4096U, &ctx->preserve_bo) < 0)
      return;
  }

  memset(&bl, 0, sizeof(bl));
  bl.src_handle = rt_handle;
  bl.src_stride = rt_stride;
  bl.src_fmt = rt_fmt;
  bl.dst_handle = ctx->preserve_bo.handle;
  bl.dst_stride = rt_stride;
  bl.dst_fmt = rt_fmt;
  bl.sw = rt_w;
  bl.sh = rt_h;
  bl.dw = rt_w;
  bl.dh = rt_h;
  if (gl_xioctl(ctx->drm_fd, DRM_IOCTL_VITA_PTLA_BLIT, &bl) == 0) {
    ctx->scene_preserve_color = 1;
    ctx->scene_preserve_target = rt_handle;
    ctx->scene_preserve_w = rt_w;
    ctx->scene_preserve_h = rt_h;
    ctx->scene_preserve_stride = rt_stride;
    ctx->scene_preserve_fmt = rt_fmt;
  }
}

static void emit_preserve_quad_if_needed(struct vita_gl_context *ctx,
                                         uint32_t rt_handle, uint32_t rt_w,
                                         uint32_t rt_h) {
  uint32_t vbo_off, ibo_off, vtx_bytes, idx_bytes;
  struct drm_vita_3d_vertex *vdst;
  uint16_t *idst;
  struct drm_vita_3d_cmd_ext *ecmd;
  struct drm_vita_3d_cmd *cmd;
  float ident[16];
  int i;

  if (!ctx->scene_preserve_color || ctx->num_cmds > 0U)
    return;
  ctx->scene_preserve_color = 0;
  if (ctx->scene_preserve_target != rt_handle || !ctx->preserve_bo.handle)
    return;

  vtx_bytes = (4U * sizeof(struct drm_vita_3d_vertex) + 15U) & ~15U;
  idx_bytes = (6U * sizeof(uint16_t) + 15U) & ~15U;
  if (ctx->stream_off + vtx_bytes + idx_bytes > ctx->stream_bo.size)
    return;

  vbo_off = ctx->stream_off;
  ibo_off = vbo_off + vtx_bytes;
  ctx->stream_off = ibo_off + idx_bytes;

  vdst = (struct drm_vita_3d_vertex *)((uint8_t *)ctx->stream_bo.map + vbo_off);
  idst = (uint16_t *)((uint8_t *)ctx->stream_bo.map + ibo_off);
  vdst[0] =
      (struct drm_vita_3d_vertex){-1.0f, 1.0f, 0.0f, 1, 1, 1, 1, 0.0f, 0.0f};
  vdst[1] =
      (struct drm_vita_3d_vertex){1.0f, 1.0f, 0.0f, 1, 1, 1, 1, 1.0f, 0.0f};
  vdst[2] =
      (struct drm_vita_3d_vertex){-1.0f, -1.0f, 0.0f, 1, 1, 1, 1, 0.0f, 1.0f};
  vdst[3] =
      (struct drm_vita_3d_vertex){1.0f, -1.0f, 0.0f, 1, 1, 1, 1, 1.0f, 1.0f};
  idst[0] = 0;
  idst[1] = 2;
  idst[2] = 1;
  idst[3] = 1;
  idst[4] = 2;
  idst[5] = 3;

  ecmd = &ctx->cmds[ctx->num_cmds++];
  memset(ecmd, 0, sizeof(*ecmd));
  cmd = &ecmd->base;
  cmd->vbo_handle = ctx->stream_bo.handle;
  cmd->vbo_offset = vbo_off;
  cmd->vtx_stride = sizeof(struct drm_vita_3d_vertex);
  cmd->num_vertices = 4U;
  cmd->ibo_handle = ctx->stream_bo.handle;
  cmd->ibo_offset = ibo_off;
  cmd->num_indices = 6U;
  cmd->flags = VITA_3D_CMD_TEXTURE_EN | VITA_3D_CMD_TEX_CLAMP;
  cmd->tex_handle = ctx->preserve_bo.handle;
  cmd->tex_stride = ctx->scene_preserve_stride;
  cmd->tex_width = ctx->scene_preserve_w;
  cmd->tex_height = ctx->scene_preserve_h;
  cmd->tex_fmt = ctx->scene_preserve_fmt;
  cmd->vp_w = (uint16_t)rt_w;
  cmd->vp_h = (uint16_t)rt_h;
  cmd->frag_rgba[0] = f2u32(1.0f);
  cmd->frag_rgba[1] = f2u32(1.0f);
  cmd->frag_rgba[2] = f2u32(1.0f);
  cmd->frag_rgba[3] = f2u32(1.0f);
  memset(ident, 0, sizeof(ident));
  ident[0] = ident[5] = ident[10] = ident[15] = 1.0f;
  for (i = 0; i < 16; i++)
    cmd->mvp[i] = f2u32(ident[i]);
}

struct vita_gl_context *vita_gl_ctx_create(int drm_fd) {
  struct vita_gl_context *ctx = calloc(1, sizeof(*ctx));
  int i;

  if (!ctx)
    return NULL;
  ctx->drm_fd = drm_fd;
  ctx->vp_w = 960;
  ctx->vp_h = 544;
  ctx->sc_w = 960;
  ctx->sc_h = 544;
  ctx->depth_write_en = 1;
  ctx->depth_func = GL_LESS;
  ctx->depth_near = 0.0f;
  ctx->depth_far = 1.0f;
  ctx->cull_mode = GL_BACK;
  ctx->front_face = GL_CCW;
  ctx->alpha_func = GL_ALWAYS;
  ctx->alpha_ref = 0.0f;
  ctx->stencil_func = GL_ALWAYS;
  ctx->stencil_cmp_mask = 0xFFU;
  ctx->stencil_write_mask = 0xFFU;
  ctx->stencil_sfail = GL_KEEP;
  ctx->stencil_dpfail = GL_KEEP;
  ctx->stencil_dppass = GL_KEEP;
  ctx->blend_src = GL_ONE;
  ctx->blend_dst = GL_ZERO;
  ctx->color_mask = 0x0FU;
  ctx->clear_rgba[3] = 1.0f;
  ctx->clear_depth = 1.0f;
  ctx->unpack_align = 4;
  ctx->pack_align = 4;
  for (i = 0; i < VITA_GL_MAX_ATTRIBS; i++)
    ctx->vattr[i].cur[3] = 1.0f;

  if (drm_fd >= 0)
    cdram_bo_alloc(drm_fd, VITA_GL_STREAM_BYTES, 4096U, &ctx->stream_bo);

  /* Reserve slot 0 default texture */
  ctx->textures[0].used = 1;
  ctx->textures[0].min_filter = GL_LINEAR;
  ctx->textures[0].mag_filter = GL_LINEAR;
  ctx->textures[0].wrap_s = GL_REPEAT;
  ctx->textures[0].wrap_t = GL_REPEAT;
  return ctx;
}

void vita_gl_ctx_destroy(struct vita_gl_context *ctx) {
  int i;

  if (!ctx)
    return;
  if (g_ctx == ctx)
    g_ctx = NULL;
  for (i = 0; i < VITA_GL_MAX_BUFFERS; i++)
    free(ctx->buffers[i].sys_data);
  for (i = 0; i < VITA_GL_MAX_TEXTURES; i++) {
    cdram_bo_free(ctx->drm_fd, &ctx->textures[i].bo);
    free(ctx->textures[i].raw_plane);
  }
  for (i = 0; i < VITA_GL_MAX_SHADERS; i++)
    free(ctx->shaders[i].source);
  for (i = 0; i < VITA_GL_MAX_RBOS; i++)
    cdram_bo_free(ctx->drm_fd, &ctx->rbos[i].bo);
  cdram_bo_free(ctx->drm_fd, &ctx->zls_bo);
  cdram_bo_free(ctx->drm_fd, &ctx->preserve_bo);
  cdram_bo_free(ctx->drm_fd, &ctx->yuv_bo);
  cdram_bo_free(ctx->drm_fd, &ctx->stream_bo);
  free(ctx);
}

void vita_gl_ctx_make_current(struct vita_gl_context *ctx, int drm_fd,
                              uint32_t target_handle, uint32_t target_stride,
                              uint32_t target_fmt, uint32_t width,
                              uint32_t height, void *target_map) {
  g_ctx = ctx;
  if (!ctx)
    return;
  if (drm_fd >= 0 && ctx->drm_fd < 0) {
    ctx->drm_fd = drm_fd;
    cdram_bo_alloc(drm_fd, VITA_GL_STREAM_BYTES, 4096U, &ctx->stream_bo);
  }
  vita_gl_ctx_update_surface(ctx, target_handle, target_stride, target_fmt,
                             width, height, target_map);
}

void vita_gl_ctx_update_surface(struct vita_gl_context *ctx,
                                uint32_t target_handle, uint32_t target_stride,
                                uint32_t target_fmt, uint32_t width,
                                uint32_t height, void *target_map) {
  int first = (ctx->win_w == 0U || ctx->win_h == 0U);

  if (target_handle != ctx->win_handle) {
    ctx->scene_preserve_color = 0;
    ctx->scene_preserve_depth = 0;
  }
  ctx->win_handle = target_handle;
  ctx->win_stride = target_stride;
  ctx->win_fmt = target_fmt;
  ctx->win_w = width;
  ctx->win_h = height;
  ctx->win_map = target_map;
  if (first && width > 0U && height > 0U) {
    ctx->vp_x = 0;
    ctx->vp_y = 0;
    ctx->vp_w = (int)width;
    ctx->vp_h = (int)height;
    ctx->sc_x = 0;
    ctx->sc_y = 0;
    ctx->sc_w = (int)width;
    ctx->sc_h = (int)height;
  }
}

/* Case-insensitive substring helper */
static int str_contains_ci(const char *hay, const char *needle) {
  size_t nlen = strlen(needle);

  if (!hay || !nlen)
    return 0;
  for (; *hay; hay++) {
    if (strncasecmp(hay, needle, nlen) == 0)
      return 1;
  }
  return 0;
}

static GLenum parse_glsl_type(const char *tok) {
  if (strcmp(tok, "vec2") == 0)
    return GL_FLOAT_VEC2;
  if (strcmp(tok, "vec3") == 0)
    return GL_FLOAT_VEC3;
  if (strcmp(tok, "vec4") == 0)
    return GL_FLOAT_VEC4;
  if (strcmp(tok, "mat2") == 0)
    return GL_FLOAT_MAT2;
  if (strcmp(tok, "mat3") == 0)
    return GL_FLOAT_MAT3;
  if (strcmp(tok, "mat4") == 0)
    return GL_FLOAT_MAT4;
  if (strcmp(tok, "sampler2D") == 0)
    return GL_SAMPLER_2D;
  if (strcmp(tok, "int") == 0 || strcmp(tok, "bool") == 0)
    return GL_INT;
  return GL_FLOAT;
}

static void mat4_set_identity(float m[16]) {
  memset(m, 0, 16 * sizeof(float));
  m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void mat4_mul_rm(float out[16], const float a[16], const float b[16]) {
  float tmp[16];
  int r, c, k;

  for (r = 0; r < 4; r++) {
    for (c = 0; c < 4; c++) {
      float s = 0.0f;

      for (k = 0; k < 4; k++)
        s += a[r * 4 + k] * b[k * 4 + c];
      tmp[r * 4 + c] = s;
    }
  }
  memcpy(out, tmp, sizeof(tmp));
}

static void parse_glsl_decls(struct vita_gl_program *prog, const char *src,
                             int is_vertex) {
  const char *p = src;

  if (!p)
    return;
  while (*p) {
    /* Skip comments */
    if (p[0] == '/' && p[1] == '/') {
      while (*p && *p != '\n')
        p++;
      continue;
    }
    if (p[0] == '/' && p[1] == '*') {
      p += 2;
      while (*p && !(p[0] == '*' && p[1] == '/'))
        p++;
      if (*p)
        p += 2;
      continue;
    }
    if (!isalpha((unsigned char)*p) && *p != '_') {
      p++;
      continue;
    }

    char kw[32] = {0};
    int ki = 0;

    while ((isalnum((unsigned char)*p) || *p == '_') && ki < 31)
      kw[ki++] = *p++;

    if ((is_vertex && strcmp(kw, "attribute") == 0) ||
        (is_vertex && strcmp(kw, "in") == 0 && !strstr(src, "attribute")) ||
        strcmp(kw, "uniform") == 0) {
      int is_attr = (strcmp(kw, "uniform") != 0);
      char t1[32] = {0}, t2[32] = {0}, vname[64] = {0};
      int arr_sz = 1;

      while (*p && isspace((unsigned char)*p))
        p++;
      ki = 0;
      while ((isalnum((unsigned char)*p) || *p == '_') && ki < 31)
        t1[ki++] = *p++;

      /* Optional precision qualifier lowp / mediump / highp */
      if (strcmp(t1, "lowp") == 0 || strcmp(t1, "mediump") == 0 ||
          strcmp(t1, "highp") == 0) {
        while (*p && isspace((unsigned char)*p))
          p++;
        ki = 0;
        while ((isalnum((unsigned char)*p) || *p == '_') && ki < 31)
          t2[ki++] = *p++;
      } else {
        strcpy(t2, t1);
      }

      while (*p && isspace((unsigned char)*p))
        p++;
      ki = 0;
      while ((isalnum((unsigned char)*p) || *p == '_') && ki < 63)
        vname[ki++] = *p++;

      if (*p == '[') {
        p++;
        arr_sz = atoi(p);
        if (arr_sz < 1)
          arr_sz = 1;
        while (*p && *p != ']')
          p++;
        if (*p == ']')
          p++;
      }

      if (!vname[0])
        continue;

      if (is_attr && prog->num_attribs < VITA_GL_MAX_ATTRIBS) {
        int idx = -1, j;

        for (j = 0; j < prog->num_attribs; j++) {
          if (strcmp(prog->attribs[j].name, vname) == 0) {
            idx = j;
            break;
          }
        }
        if (idx < 0) {
          idx = prog->num_attribs++;
          snprintf(prog->attribs[idx].name, sizeof(prog->attribs[idx].name),
                   "%s", vname);
          prog->attribs[idx].location = -1;
        }
        prog->attribs[idx].type = parse_glsl_type(t2);
        prog->attribs[idx].size = arr_sz;
      } else if (!is_attr && prog->num_uniforms < VITA_GL_MAX_UNIFORMS) {
        int idx = -1, j;

        for (j = 0; j < prog->num_uniforms; j++) {
          if (strcmp(prog->uniforms[j].name, vname) == 0) {
            idx = j;
            break;
          }
        }
        if (idx < 0) {
          idx = prog->num_uniforms++;
          snprintf(prog->uniforms[idx].name, sizeof(prog->uniforms[idx].name),
                   "%s", vname);
          prog->uniforms[idx].location = idx;
          prog->uniforms[idx].type = parse_glsl_type(t2);
          prog->uniforms[idx].size = arr_sz;
          if (prog->uniforms[idx].type == GL_FLOAT_MAT4)
            mat4_set_identity(prog->uniforms[idx].fval);
          else {
            prog->uniforms[idx].fval[0] = 1.0f;
            prog->uniforms[idx].fval[1] = 1.0f;
            prog->uniforms[idx].fval[2] = 1.0f;
            prog->uniforms[idx].fval[3] = 1.0f;
          }
        }
      }
    }
  }
}

static void classify_program_semantics(struct vita_gl_program *prog,
                                       const char *vs_src, const char *fs_src) {
  int i;

  prog->attr_pos = -1;
  prog->attr_col = -1;
  prog->attr_uv = -1;
  prog->attr_uv1 = -1;
  prog->attr_nrm = -1;
  prog->uni_mvp = -1;
  prog->uni_proj = -1;
  prog->uni_mv = -1;
  prog->uni_nrm_mat = -1;
  prog->uni_light_pos = -1;
  prog->uni_color = -1;
  prog->uni_alpha = -1;
  prog->uni_screen_size = -1;
  prog->num_samplers = 0;
  prog->yuv_mode = VITA_YUV_NONE;
  prog->fs_uses_vtxcol = 0;
  prog->fs_alpha_mask = 0;

  for (i = 0; i < prog->num_attribs; i++) {
    const char *n = prog->attribs[i].name;
    int loc = prog->attribs[i].location;

    if (prog->attr_nrm < 0 &&
        (str_contains_ci(n, "norm") || strcmp(n, "a_nrm") == 0)) {
      prog->attr_nrm = loc;
    } else if (str_contains_ci(n, "tex") || str_contains_ci(n, "uv") ||
               str_contains_ci(n, "st")) {
      if (prog->attr_uv < 0)
        prog->attr_uv = loc;
      else if (prog->attr_uv1 < 0)
        prog->attr_uv1 = loc;
    } else if (prog->attr_col < 0 &&
               (str_contains_ci(n, "col") || str_contains_ci(n, "tint") ||
                str_contains_ci(n, "diff"))) {
      prog->attr_col = loc;
      prog->fs_uses_vtxcol = 1;
    } else if (prog->attr_pos < 0 &&
               (str_contains_ci(n, "pos") || str_contains_ci(n, "vert") ||
                str_contains_ci(n, "coord") || i == 0)) {
      prog->attr_pos = loc;
    }
  }
  if (prog->attr_pos < 0 && prog->num_attribs > 0)
    prog->attr_pos = prog->attribs[0].location;
  if (prog->attr_nrm >= 0)
    prog->fs_uses_vtxcol = 1;

  for (i = 0; i < prog->num_uniforms; i++) {
    const char *n = prog->uniforms[i].name;
    GLenum t = prog->uniforms[i].type;

    if (t == GL_SAMPLER_2D) {
      int s, cnt = prog->uniforms[i].size;

      for (s = 0; s < cnt && prog->num_samplers < 4; s++)
        prog->uni_samplers[prog->num_samplers++] = i;
      continue;
    }
    if (t == GL_FLOAT_MAT4) {
      if (str_contains_ci(n, "mvp") || str_contains_ci(n, "modelviewproj") ||
          str_contains_ci(n, "u_matrix") ||
          (str_contains_ci(n, "projmatrix") && prog->uni_proj < 0 &&
           !str_contains_ci(vs_src, "modelview"))) {
        if (prog->uni_mvp < 0)
          prog->uni_mvp = i;
      } else if (str_contains_ci(n, "proj")) {
        prog->uni_proj = i;
      } else if (str_contains_ci(n, "model") || str_contains_ci(n, "view")) {
        prog->uni_mv = i;
      } else if (prog->uni_mvp < 0) {
        prog->uni_mvp = i;
      }
    } else if (t == GL_FLOAT_MAT3 || t == GL_FLOAT_MAT4) {
      if (str_contains_ci(n, "normal"))
        prog->uni_nrm_mat = i;
    }
    if (t == GL_FLOAT_VEC3 || t == GL_FLOAT_VEC4) {
      if (str_contains_ci(n, "light"))
        prog->uni_light_pos = i;
      else if (prog->uni_color < 0 &&
               (str_contains_ci(n, "color") || str_contains_ci(n, "material") ||
                str_contains_ci(n, "tint") || str_contains_ci(n, "modulate"))) {
        prog->uni_color = i;
      }
    } else if (t == GL_FLOAT && str_contains_ci(n, "alpha")) {
      prog->uni_alpha = i;
    } else if (t == GL_FLOAT_VEC2 &&
               (str_contains_ci(n, "screen") ||
                str_contains_ci(n, "viewport") || str_contains_ci(n, "res"))) {
      prog->uni_screen_size = i;
    }
  }

  if (prog->uni_proj >= 0 && prog->uni_mv >= 0)
    prog->uni_mvp = -1;

  if (prog->num_samplers >= 3) {
    prog->yuv_mode = VITA_YUV_I420;
  } else if (prog->num_samplers == 2 && (str_contains_ci(fs_src, "yuv") ||
                                         str_contains_ci(fs_src, "nv12") ||
                                         str_contains_ci(fs_src, "1.164") ||
                                         str_contains_ci(fs_src, "1.402") ||
                                         str_contains_ci(fs_src, "1.5748") ||
                                         str_contains_ci(fs_src, "1.792"))) {
    prog->yuv_mode = VITA_YUV_NV12;
  }

  if (fs_src && (strstr(fs_src, ".a)") || strstr(fs_src, ".a;") ||
                 strstr(fs_src, ").a *") || strstr(fs_src, ").r *"))) {
    prog->fs_alpha_mask = 1;
  }
  if (prog->num_samplers >= 2 && prog->yuv_mode == VITA_YUV_NONE && fs_src &&
      (strstr(fs_src, "* 2.0") || strstr(fs_src, "*2.0"))) {
    prog->mtex_scale2x = 1;
  }
}

/* Fast ARMv7 NEON / C BT.709 YUV420P & NV12 -> ABGR8888 CDRAM fusion */
static uint32_t fuse_yuv_to_cdram(struct vita_gl_context *ctx,
                                  const struct vita_gl_texture *ty,
                                  const struct vita_gl_texture *tu,
                                  const struct vita_gl_texture *tv, int is_nv12,
                                  uint32_t *out_stride, uint32_t *out_w,
                                  uint32_t *out_h) {
  uint32_t w, h, stride, y, x;
  const uint8_t *yp, *up, *vp;

  if (!ty || !ty->raw_plane || !tu || !tu->raw_plane)
    return 0U;
  if (!is_nv12 && (!tv || !tv->raw_plane))
    return 0U;

  w = ty->width & ~1U;
  h = ty->height & ~1U;
  if (w < 2U || h < 2U)
    return 0U;

  stride = (w * 4U + 63U) & ~63U;
  if (!ctx->yuv_bo.handle || ctx->yuv_w != w || ctx->yuv_h != h) {
    cdram_bo_free(ctx->drm_fd, &ctx->yuv_bo);
    if (tex_bo_alloc(ctx->drm_fd, (uint64_t)stride * h, 4096U, &ctx->yuv_bo) <
        0)
      return 0U;
    ctx->yuv_w = w;
    ctx->yuv_h = h;
    ctx->yuv_stride = stride;
    ctx->yuv_gen[0] = ctx->yuv_gen[1] = ctx->yuv_gen[2] = 0U;
  }

  uint32_t g0 = ty->gen, g1 = tu->gen, g2 = tv ? tv->gen : 0U;

  if (ctx->yuv_gen[0] == g0 && ctx->yuv_gen[1] == g1 && ctx->yuv_gen[2] == g2) {
    *out_stride = ctx->yuv_stride;
    *out_w = w;
    *out_h = h;
    return ctx->yuv_bo.handle;
  }

  yp = ty->raw_plane;
  up = tu->raw_plane;
  vp = is_nv12 ? NULL : tv->raw_plane;

  for (y = 0; y < h; y++) {
    uint32_t row_buf[2048] __attribute__((aligned(16)));
    uint8_t *rb8 = (uint8_t *)row_buf;
    const uint8_t *yrow = yp + (size_t)y * ty->width;
    uint8_t *dst = (uint8_t *)ctx->yuv_bo.map + (size_t)y * stride;
    uint32_t cw = (w <= 2048U) ? w : 2048U;

    (void)rb8;

    if (!is_nv12) {
      const uint8_t *urow = up + (size_t)(y >> 1) * tu->width;
      const uint8_t *vrow = vp + (size_t)(y >> 1) * tv->width;

      x = 0U;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
      for (; x + 8U <= cw; x += 8U) {
        uint8x8_t y8 = vld1_u8(yrow + x);
        uint8x8_t u4 = vld1_u8(urow + (x >> 1));
        uint8x8_t v4 = vld1_u8(vrow + (x >> 1));
        uint8x8x2_t u_dup = vzip_u8(u4, u4);
        uint8x8x2_t v_dup = vzip_u8(v4, v4);
        int16x8_t yy = vreinterpretq_s16_u16(vsubl_u8(y8, vdup_n_u8(16)));
        int16x8_t uu =
            vreinterpretq_s16_u16(vsubl_u8(u_dup.val[0], vdup_n_u8(128)));
        int16x8_t vv =
            vreinterpretq_s16_u16(vsubl_u8(v_dup.val[0], vdup_n_u8(128)));
        yy = vmaxq_s16(yy, vdupq_n_s16(0));
        int16x8_t y_scaled = vmulq_n_s16(yy, 74);
        int16x8_t r16 = vaddq_s16(y_scaled, vmulq_n_s16(vv, 114));
        int16x8_t g16 = vsubq_s16(vsubq_s16(y_scaled, vmulq_n_s16(uu, 14)),
                                  vmulq_n_s16(vv, 34));
        int16x8_t b16 = vaddq_s16(y_scaled, vmulq_n_s16(uu, 135));
        uint8x8x4_t rgba;

        rgba.val[0] = vqshrun_n_s16(r16, 6);
        rgba.val[1] = vqshrun_n_s16(g16, 6);
        rgba.val[2] = vqshrun_n_s16(b16, 6);
        rgba.val[3] = vdup_n_u8(255);
        vst4_u8(rb8 + x * 4U, rgba);
      }
#endif
      for (; x < cw; x++) {
        int yy = (int)yrow[x] - 16;
        int uu = (int)urow[x >> 1] - 128;
        int vv = (int)vrow[x >> 1] - 128;
        int y_s = (yy > 0 ? yy : 0) * 74;
        int r = (y_s + 114 * vv) >> 6;
        int g = (y_s - 14 * uu - 34 * vv) >> 6;
        int b = (y_s + 135 * uu) >> 6;
        uint32_t rc = (uint32_t)(r < 0 ? 0 : (r > 255 ? 255 : r));
        uint32_t gc = (uint32_t)(g < 0 ? 0 : (g > 255 ? 255 : g));
        uint32_t bc = (uint32_t)(b < 0 ? 0 : (b > 255 ? 255 : b));

        row_buf[x] = 0xFF000000U | (bc << 16) | (gc << 8) | rc;
      }
    } else {
      const uint8_t *uvrow = up + (size_t)(y >> 1) * tu->width * 2U;

      for (x = 0; x < cw; x++) {
        int yy = (int)yrow[x] - 16;
        int uu = (int)uvrow[(x & ~1U) + 0U] - 128;
        int vv = (int)uvrow[(x & ~1U) + 1U] - 128;
        int y_s = (yy > 0 ? yy : 0) * 74;
        int r = (y_s + 114 * vv) >> 6;
        int g = (y_s - 14 * uu - 34 * vv) >> 6;
        int b = (y_s + 135 * uu) >> 6;
        uint32_t rc = (uint32_t)(r < 0 ? 0 : (r > 255 ? 255 : r));
        uint32_t gc = (uint32_t)(g < 0 ? 0 : (g > 255 ? 255 : g));
        uint32_t bc = (uint32_t)(b < 0 ? 0 : (b > 255 ? 255 : b));

        row_buf[x] = 0xFF000000U | (bc << 16) | (gc << 8) | rc;
      }
    }
    memcpy(dst, row_buf, (size_t)cw * 4U);
  }

  ctx->yuv_gen[0] = g0;
  ctx->yuv_gen[1] = g1;
  ctx->yuv_gen[2] = g2;
  *out_stride = ctx->yuv_stride;
  *out_w = w;
  *out_h = h;
  return ctx->yuv_bo.handle;
}

static float read_attrib_comp(GLenum type, GLboolean norm, const uint8_t *p) {
  switch (type) {
  case GL_FLOAT: {
    float v;

    memcpy(&v, p, sizeof(v));
    return v;
  }
  case GL_UNSIGNED_BYTE:
    return norm ? ((float)(*p) * (1.0f / 255.0f)) : (float)(*p);
  case GL_BYTE: {
    int8_t b = (int8_t)(*p);

    return norm ? ((float)b * (1.0f / 127.0f)) : (float)b;
  }
  case GL_SHORT: {
    int16_t s;

    memcpy(&s, p, sizeof(s));
    return norm ? ((float)s * (1.0f / 32767.0f)) : (float)s;
  }
  case GL_UNSIGNED_SHORT: {
    uint16_t s;

    memcpy(&s, p, sizeof(s));
    return norm ? ((float)s * (1.0f / 65535.0f)) : (float)s;
  }
  case GL_FIXED: {
    int32_t fx;

    memcpy(&fx, p, sizeof(fx));
    return (float)fx * (1.0f / 65536.0f);
  }
  default:
    return 0.0f;
  }
}

static size_t attrib_type_bytes(GLenum type) {
  switch (type) {
  case GL_BYTE:
  case GL_UNSIGNED_BYTE:
    return 1U;
  case GL_SHORT:
  case GL_UNSIGNED_SHORT:
  case GL_HALF_FLOAT_OES:
    return 2U;
  default:
    return 4U;
  }
}

static void fetch_attrib_vec4(const struct vita_gl_context *ctx, int loc,
                              uint32_t vtx_idx, float out[4]) {
  const struct vita_gl_attrib_state *a;
  const uint8_t *base;
  size_t tsz, stride;
  int c;

  out[0] = 0.0f;
  out[1] = 0.0f;
  out[2] = 0.0f;
  out[3] = 1.0f;
  if (loc < 0 || loc >= VITA_GL_MAX_ATTRIBS)
    return;
  a = &ctx->vattr[loc];
  if (!a->enabled) {
    memcpy(out, a->cur, 4 * sizeof(float));
    return;
  }
  tsz = attrib_type_bytes(a->type);
  stride = a->stride ? (size_t)a->stride : (tsz * (size_t)a->size);
  if (a->vbo > 0U && a->vbo < VITA_GL_MAX_BUFFERS &&
      ctx->buffers[a->vbo].used && ctx->buffers[a->vbo].sys_data) {
    size_t off = (size_t)(uintptr_t)a->ptr;
    size_t need =
        (size_t)vtx_idx * stride + (size_t)(a->size > 4 ? 4 : a->size) * tsz;

    if (off >= ctx->buffers[a->vbo].size ||
        need > ctx->buffers[a->vbo].size - off)
      return;
    base = ctx->buffers[a->vbo].sys_data + off + (size_t)vtx_idx * stride;
  } else {
    if (!a->ptr)
      return;
    base = (const uint8_t *)a->ptr + (size_t)vtx_idx * stride;
  }
  for (c = 0; c < a->size && c < 4; c++)
    out[c] = read_attrib_comp(a->type, a->normalized, base + (size_t)c * tsz);
}

static void sync_raw_plane_to_bo(struct vita_gl_texture *t) {
  uint32_t y, x;

  if (!t || !t->bo_dirty || !t->raw_plane || !t->bo.map)
    return;

  for (y = 0; y < t->height; y++) {
    uint32_t *drow = (uint32_t *)((uint8_t *)t->bo.map + (size_t)y * t->stride);

    if (t->gl_fmt == GL_ALPHA) {
      const uint8_t *srow = t->raw_plane + (size_t)y * t->width;

      for (x = 0; x < t->width; x++)
        drow[x] = ((uint32_t)srow[x] << 24) | 0x00FFFFFFU;
    } else if (t->gl_fmt == GL_LUMINANCE_ALPHA || t->gl_fmt == GL_RG_EXT) {
      const uint8_t *srow = t->raw_plane + (size_t)y * t->width * 2U;

      for (x = 0; x < t->width; x++) {
        uint32_t l = srow[x * 2U + 0U];
        uint32_t a = srow[x * 2U + 1U];

        drow[x] = (a << 24) | (l << 16) | (l << 8) | l;
      }
    } else {
      const uint8_t *srow = t->raw_plane + (size_t)y * t->width;

      for (x = 0; x < t->width; x++) {
        uint32_t l = srow[x];

        drow[x] = 0xFF000000U | (l << 16) | (l << 8) | l;
      }
    }
  }
  t->bo_dirty = 0;
}

static int clip_poly_plane(const struct drm_vita_3d_vertex_mtex *in, int n,
                           const float *dist,
                           struct drm_vita_3d_vertex_mtex *out) {
  int out_n = 0;
  int i;

  if (n < 3)
    return 0;
  for (i = 0; i < n; i++) {
    int j = (i + 1 < n) ? (i + 1) : 0;
    float d0 = dist[i];
    float d1 = dist[j];
    int in0 = (d0 >= 0.0f);
    int in1 = (d1 >= 0.0f);

    if (in0) {
      if (out_n < 10)
        out[out_n++] = in[i];
      if (!in1 && out_n < 10) {
        float t = d0 / (d0 - d1);
        const float *a = (const float *)&in[i];
        const float *b = (const float *)&in[j];
        float *dst = (float *)&out[out_n++];
        int k;

        for (k = 0; k < 11; k++)
          dst[k] = a[k] + t * (b[k] - a[k]);
      }
    } else if (in1 && out_n < 10) {
      float t = d0 / (d0 - d1);
      const float *a = (const float *)&in[i];
      const float *b = (const float *)&in[j];
      float *dst = (float *)&out[out_n++];
      int k;

      for (k = 0; k < 11; k++)
        dst[k] = a[k] + t * (b[k] - a[k]);
    }
  }
  return out_n;
}

static int clip_tri_near_plane(const float mvp[16],
                               const struct drm_vita_3d_vertex_mtex in_tri[3],
                               struct drm_vita_3d_vertex_mtex out_verts[10]) {
  struct drm_vita_3d_vertex_mtex tmp0[10], tmp1[10];
  float dist[10];
  int i, n;

  /* 1. Homogeneous w >= 1e-4f */
  for (i = 0; i < 3; i++) {
    float wc = mvp[12] * in_tri[i].x + mvp[13] * in_tri[i].y +
               mvp[14] * in_tri[i].z + mvp[15];

    dist[i] = wc - 1e-4f;
  }
  n = clip_poly_plane(in_tri, 3, dist, tmp0);
  if (n < 3)
    return 0;

  /* 2. Near plane: z + w >= 0 */
  for (i = 0; i < n; i++) {
    float zc =
        mvp[8] * tmp0[i].x + mvp[9] * tmp0[i].y + mvp[10] * tmp0[i].z + mvp[11];
    float wc = mvp[12] * tmp0[i].x + mvp[13] * tmp0[i].y + mvp[14] * tmp0[i].z +
               mvp[15];

    dist[i] = zc + wc;
  }
  n = clip_poly_plane(tmp0, n, dist, tmp1);
  if (n < 3)
    return 0;

  /* 3. Far plane: w - z >= 0 */
  for (i = 0; i < n; i++) {
    float zc =
        mvp[8] * tmp1[i].x + mvp[9] * tmp1[i].y + mvp[10] * tmp1[i].z + mvp[11];
    float wc = mvp[12] * tmp1[i].x + mvp[13] * tmp1[i].y + mvp[14] * tmp1[i].z +
               mvp[15];

    dist[i] = wc - zc;
  }
  return clip_poly_plane(tmp1, n, dist, out_verts);
}

static int is_pot_u32(uint32_t v) { return v != 0U && (v & (v - 1U)) == 0U; }

static uint32_t next_pot_u32(uint32_t v, uint32_t min_v, uint32_t max_v) {
  uint32_t p = min_v;

  while (p < v && p < max_v)
    p <<= 1;
  return p;
}

static void ensure_tex_pot_for_repeat(struct vita_gl_context *ctx, GLuint tid,
                                      struct vita_gl_texture *t) {
  uint32_t pw, ph, nstride, y, x, fi;
  struct vita_cdram_bo nbo;
  int nearest_only;

  if (!t || t->external_bo || !t->bo.map || t->width == 0U ||
      t->height == 0U || t->width > 512U || t->height > 512U)
    return;
  if (is_pot_u32(t->width) && is_pot_u32(t->height))
    return;
  if (t->wrap_s != GL_REPEAT && t->wrap_t != GL_REPEAT)
    return;
  if (t->hw_fmt != VITA_TEX_FMT_ABGR8888 && t->hw_fmt != VITA_PTLA_FMT_ARGB8888)
    return;
  for (fi = 1U; fi < VITA_GL_MAX_FBOS; fi++) {
    if (ctx->fbos[fi].used && ctx->fbos[fi].color_tex == tid)
      return;
  }

  pw = next_pot_u32(t->width, 8U, 512U);
  ph = next_pot_u32(t->height, 8U, 512U);
  nstride = (pw * 4U + 63U) & ~63U;
  if (tex_is_queued_in_scene(ctx, t->bo.handle))
    vita_gl_flush_preserving_state(ctx, 1);

  memset(&nbo, 0, sizeof(nbo));
  if (tex_bo_alloc(ctx->drm_fd, (uint64_t)nstride * (uint64_t)ph, 4096U,
                   &nbo) < 0 ||
      !nbo.map)
    return;

  nearest_only =
      (t->mag_filter == GL_NEAREST && t->min_filter == GL_NEAREST) ? 1 : 0;
  for (y = 0U; y < ph; y++) {
    uint8_t *drow = (uint8_t *)nbo.map + (size_t)y * nstride;

    if (nearest_only) {
      uint32_t sy = (y * t->height) / ph;
      const uint32_t *srow =
          (const uint32_t *)((const uint8_t *)t->bo.map + (size_t)sy * t->stride);
      uint32_t *d32 = (uint32_t *)drow;

      if (sy >= t->height)
        sy = t->height - 1U;
      for (x = 0U; x < pw; x++) {
        uint32_t sx = (x * t->width) / pw;
        if (sx >= t->width)
          sx = t->width - 1U;
        d32[x] = srow[sx];
      }
    } else {
      float fy = (((float)y + 0.5f) * (float)t->height / (float)ph) - 0.5f;
      int y0, y1;
      float wy;

      if (fy < 0.0f)
        fy = 0.0f;
      y0 = (int)fy;
      y1 = y0 + 1;
      if (y0 >= (int)t->height)
        y0 = (int)t->height - 1;
      if (y1 >= (int)t->height)
        y1 = (int)t->height - 1;
      wy = fy - (float)y0;
      const uint8_t *sr0 = (const uint8_t *)t->bo.map + (size_t)y0 * t->stride;
      const uint8_t *sr1 = (const uint8_t *)t->bo.map + (size_t)y1 * t->stride;

      for (x = 0U; x < pw; x++) {
        float fx = (((float)x + 0.5f) * (float)t->width / (float)pw) - 0.5f;
        int x0, x1;
        float wx;
        uint32_t ch;

        if (fx < 0.0f)
          fx = 0.0f;
        x0 = (int)fx;
        x1 = x0 + 1;
        if (x0 >= (int)t->width)
          x0 = (int)t->width - 1;
        if (x1 >= (int)t->width)
          x1 = (int)t->width - 1;
        wx = fx - (float)x0;
        for (ch = 0U; ch < 4U; ch++) {
          float c00 = (float)sr0[x0 * 4 + ch];
          float c10 = (float)sr0[x1 * 4 + ch];
          float c01 = (float)sr1[x0 * 4 + ch];
          float c11 = (float)sr1[x1 * 4 + ch];
          float top = c00 + (c10 - c00) * wx;
          float bot = c01 + (c11 - c01) * wx;
          float val = top + (bot - top) * wy + 0.5f;

          if (val < 0.0f)
            val = 0.0f;
          if (val > 255.0f)
            val = 255.0f;
          drow[x * 4U + ch] = (uint8_t)val;
        }
      }
    }
  }

  tex_release_bo(ctx->drm_fd, t);
  t->bo = nbo;
  t->width = pw;
  t->height = ph;
  t->stride = nstride;
  t->gen++;
}

static void emit_draw_internal(GLenum mode, GLint first, GLsizei count,
                               int indexed, GLenum idx_type,
                               const void *indices) {
  struct vita_gl_context *ctx = g_ctx;
  struct vita_gl_program *prog;
  uint32_t rt_handle = 0, rt_stride = 0, rt_fmt = 0, rt_w = 0, rt_h = 0;
  void *rt_map = NULL;
  int is_fbo = 0;
  uint32_t min_idx = 0xFFFFFFFFU, max_idx = 0U, num_vtx, num_tri_idx = 0U;
  uint32_t vbo_off, ibo_off, vtx_bytes, idx_bytes;
  struct drm_vita_3d_vertex *vdst;
  uint8_t *vdst_raw = NULL;
  uint16_t *idst;
  const uint8_t *idx_src = NULL;
  uint32_t *raw_idx = NULL;
  float mvp_clip_rm[16], mvp_rm[16];
  int is_persp, is_line_mode, use_mtex_uv1;
  uint32_t vtx_stride_bytes;
  int i;

  if (!ctx || count <= 0 || !ctx->stream_bo.map)
    return;
  if (ctx->cur_program == 0U || ctx->cur_program >= VITA_GL_MAX_PROGRAMS ||
      !ctx->programs[ctx->cur_program].used)
    return;
  prog = &ctx->programs[ctx->cur_program];

  active_render_target(ctx, &rt_handle, &rt_stride, &rt_fmt, &rt_w, &rt_h,
                       &rt_map, &is_fbo);
  if (!rt_handle || rt_w < 32U || rt_h < 32U)
    return;

  if (ctx->num_cmds > 0U && ctx->scene_target_handle != rt_handle)
    vita_gl_ctx_flush(ctx);
  if (ctx->num_cmds > 0U && prog->compiled_fs.valid &&
      (ctx->scene_usse_dwords >= 2560U || ctx->scene_usse_cache_cnt >= 60U))
    vita_gl_flush_preserving_state(ctx, 1);
  ctx->scene_target_handle = rt_handle;

  /* Compute MVP early so perspective near-plane clipping can inspect clip-space
   * w/z */
  if (prog->uni_mvp >= 0) {
    memcpy(mvp_clip_rm, prog->uniforms[prog->uni_mvp].fval,
           sizeof(mvp_clip_rm));
  } else if (prog->uni_proj >= 0 && prog->uni_mv >= 0) {
    mat4_mul_rm(mvp_clip_rm, prog->uniforms[prog->uni_proj].fval,
                prog->uniforms[prog->uni_mv].fval);
  } else if (prog->uni_proj >= 0) {
    memcpy(mvp_clip_rm, prog->uniforms[prog->uni_proj].fval,
           sizeof(mvp_clip_rm));
  } else if (prog->uni_mv >= 0) {
    memcpy(mvp_clip_rm, prog->uniforms[prog->uni_mv].fval, sizeof(mvp_clip_rm));
  } else {
    mat4_set_identity(mvp_clip_rm);
  }
  memcpy(mvp_rm, mvp_clip_rm, sizeof(mvp_rm));
  if (ctx->depth_near != 0.0f || ctx->depth_far != 1.0f) {
    float zn = ctx->depth_near;
    float zf = ctx->depth_far;
    float zs = zf - zn;
    float zb = zf + zn - 1.0f;

    for (i = 0; i < 4; i++)
      mvp_rm[8 + i] = zs * mvp_rm[8 + i] + zb * mvp_rm[12 + i];
  }
  is_persp = (mvp_clip_rm[12] != 0.0f || mvp_clip_rm[13] != 0.0f ||
              mvp_clip_rm[14] != 0.0f || mvp_clip_rm[15] != 1.0f);
  is_line_mode =
      (mode == GL_LINES || mode == GL_LINE_STRIP || mode == GL_LINE_LOOP);
  use_mtex_uv1 = (!is_line_mode && prog->num_samplers >= 2 &&
                  prog->attr_uv1 >= 0 && prog->yuv_mode == VITA_YUV_NONE);
  vtx_stride_bytes = use_mtex_uv1
                         ? (uint32_t)sizeof(struct drm_vita_3d_vertex_mtex)
                         : (uint32_t)sizeof(struct drm_vita_3d_vertex);

  raw_idx = malloc((size_t)count * sizeof(uint32_t));
  if (!raw_idx)
    return;

  if (indexed) {
    if (ctx->elem_buf > 0U && ctx->elem_buf < VITA_GL_MAX_BUFFERS &&
        ctx->buffers[ctx->elem_buf].used &&
        ctx->buffers[ctx->elem_buf].sys_data) {
      size_t off = (size_t)(uintptr_t)indices;

      if (off < ctx->buffers[ctx->elem_buf].size)
        idx_src = ctx->buffers[ctx->elem_buf].sys_data + off;
    } else {
      idx_src = (const uint8_t *)indices;
    }
    if (!idx_src) {
      free(raw_idx);
      return;
    }
    for (i = 0; i < count; i++) {
      uint32_t v = 0;

      if (idx_type == GL_UNSIGNED_BYTE)
        v = idx_src[i];
      else if (idx_type == GL_UNSIGNED_SHORT)
        memcpy(&v, idx_src + (size_t)i * 2U, 2U);
      else
        memcpy(&v, idx_src + (size_t)i * 4U, 4U);
      raw_idx[i] = v;
      if (v < min_idx)
        min_idx = v;
      if (v > max_idx)
        max_idx = v;
    }
  } else {
    min_idx = (uint32_t)first;
    max_idx = (uint32_t)(first + count - 1);
    for (i = 0; i < count; i++)
      raw_idx[i] = (uint32_t)(first + i);
  }

  num_vtx = (max_idx >= min_idx) ? (max_idx - min_idx + 1U) : 0U;
  if (num_vtx == 0U || num_vtx > 65535U) {
    free(raw_idx);
    return;
  }

  if (mode == GL_TRIANGLES) {
    num_tri_idx = ((uint32_t)count / 3U) * 3U;
  } else if (mode == GL_TRIANGLE_STRIP || mode == GL_TRIANGLE_FAN) {
    if (count >= 3)
      num_tri_idx = (uint32_t)(count - 2) * 3U;
  } else if (mode == GL_QUADS) {
    num_tri_idx = ((uint32_t)count / 4U) * 6U;
  } else if (mode == GL_LINES) {
    num_tri_idx = ((uint32_t)count / 2U) * 6U;
    num_vtx = ((uint32_t)count / 2U) * 4U;
  } else if (mode == GL_LINE_STRIP || mode == GL_LINE_LOOP) {
    int segs = (mode == GL_LINE_LOOP) ? count : (count - 1);

    if (segs > 0) {
      num_tri_idx = (uint32_t)segs * 6U;
      num_vtx = (uint32_t)segs * 4U;
    }
  }
  if (num_tri_idx < 3U || num_tri_idx > 65532U) {
    free(raw_idx);
    return;
  }

  /* Lighting / material uniform lookup (supports es2gears & gl4es) */
  int do_lighting = (prog->attr_nrm >= 0 && prog->uni_nrm_mat >= 0);
  const float *nmat =
      do_lighting ? prog->uniforms[prog->uni_nrm_mat].fval : NULL;
  float ldir[3] = {0.408f, 0.408f, 0.816f};
  float mat_col[4] = {1.0f, 1.0f, 1.0f, 1.0f};

  if (prog->uni_light_pos >= 0) {
    const float *lp = prog->uniforms[prog->uni_light_pos].fval;
    float len = sqrtf(lp[0] * lp[0] + lp[1] * lp[1] + lp[2] * lp[2]);

    if (len > 1e-5f) {
      ldir[0] = lp[0] / len;
      ldir[1] = lp[1] / len;
      ldir[2] = lp[2] / len;
    }
  }
  if (prog->uni_color >= 0) {
    const float *uc = prog->uniforms[prog->uni_color].fval;

    mat_col[0] = uc[0];
    mat_col[1] = uc[1];
    mat_col[2] = uc[2];
    if (prog->uniforms[prog->uni_color].type == GL_FLOAT_VEC4)
      mat_col[3] = uc[3];
  }
  if (prog->uni_alpha >= 0)
    mat_col[3] *= prog->uniforms[prog->uni_alpha].fval[0];

  if (is_line_mode) {
    int segs = (mode == GL_LINES)
                   ? (count / 2)
                   : ((mode == GL_LINE_LOOP) ? count : (count - 1));
    float px_x = (ctx->vp_w > 0) ? (1.5f / (float)ctx->vp_w) : 0.002f;
    float px_y = (ctx->vp_h > 0) ? (1.5f / (float)ctx->vp_h) : 0.003f;
    int s;

    vtx_bytes = (num_vtx * sizeof(struct drm_vita_3d_vertex) + 15U) & ~15U;
    idx_bytes = (num_tri_idx * sizeof(uint16_t) + 15U) & ~15U;
    if (ctx->num_cmds >= VITA_GL_MAX_SCENE_CMDS / 2U ||
        ctx->stream_off + vtx_bytes + idx_bytes > ctx->stream_bo.size) {
      vita_gl_flush_preserving_state(ctx, 1);
      emit_preserve_quad_if_needed(ctx, rt_handle, rt_w, rt_h);
    } else if (ctx->num_cmds == 0U && ctx->scene_preserve_color) {
      emit_preserve_quad_if_needed(ctx, rt_handle, rt_w, rt_h);
    }
    if (ctx->stream_off + vtx_bytes + idx_bytes > ctx->stream_bo.size) {
      free(raw_idx);
      return;
    }
    vbo_off = ctx->stream_off;
    ibo_off = vbo_off + vtx_bytes;
    ctx->stream_off = ibo_off + idx_bytes;
    vdst =
        (struct drm_vita_3d_vertex *)((uint8_t *)ctx->stream_bo.map + vbo_off);
    idst = (uint16_t *)((uint8_t *)ctx->stream_bo.map + ibo_off);

    for (s = 0; s < segs; s++) {
      uint32_t i0 = (mode == GL_LINES) ? raw_idx[s * 2] : raw_idx[s];
      uint32_t i1 =
          (mode == GL_LINES) ? raw_idx[s * 2 + 1] : raw_idx[(s + 1) % count];
      float p0[4], p1[4], c0[4] = {1, 1, 1, 1}, c1[4] = {1, 1, 1, 1};
      float dx, dy, len, nx, ny;

      fetch_attrib_vec4(ctx, prog->attr_pos, i0, p0);
      fetch_attrib_vec4(ctx, prog->attr_pos, i1, p1);
      if (prog->attr_col >= 0) {
        fetch_attrib_vec4(ctx, prog->attr_col, i0, c0);
        fetch_attrib_vec4(ctx, prog->attr_col, i1, c1);
      }
      dx = p1[0] - p0[0];
      dy = p1[1] - p0[1];
      len = sqrtf(dx * dx + dy * dy);
      nx = (len > 1e-6f) ? (-dy / len) * px_x : 0.0f;
      ny = (len > 1e-6f) ? (dx / len) * px_y : px_y;

      uint16_t b = (uint16_t)(s * 4);
      vdst[b + 0] = (struct drm_vita_3d_vertex){
          p0[0] - nx, p0[1] - ny, p0[2], c0[0], c0[1], c0[2], c0[3], 0, 0};
      vdst[b + 1] = (struct drm_vita_3d_vertex){
          p0[0] + nx, p0[1] + ny, p0[2], c0[0], c0[1], c0[2], c0[3], 0, 0};
      vdst[b + 2] = (struct drm_vita_3d_vertex){
          p1[0] + nx, p1[1] + ny, p1[2], c1[0], c1[1], c1[2], c1[3], 1, 1};
      vdst[b + 3] = (struct drm_vita_3d_vertex){
          p1[0] - nx, p1[1] - ny, p1[2], c1[0], c1[1], c1[2], c1[3], 1, 1};
      idst[s * 6 + 0] = b + 0;
      idst[s * 6 + 1] = b + 1;
      idst[s * 6 + 2] = b + 2;
      idst[s * 6 + 3] = b + 0;
      idst[s * 6 + 4] = b + 2;
      idst[s * 6 + 5] = b + 3;
    }
  } else {
    struct drm_vita_3d_vertex_mtex *src_vtx = NULL;
    uint8_t *vtx_out_flags = NULL;
    int need_clip = 0;
    uint32_t v;

    if (is_persp) {
      src_vtx = malloc((size_t)num_vtx * sizeof(*src_vtx));
      vtx_out_flags = malloc((size_t)num_vtx);
      if (!src_vtx || !vtx_out_flags) {
        free(src_vtx);
        free(vtx_out_flags);
        free(raw_idx);
        return;
      }
    } else {
      vtx_bytes = (num_vtx * vtx_stride_bytes + 15U) & ~15U;
      idx_bytes = (num_tri_idx * sizeof(uint16_t) + 15U) & ~15U;
      if (ctx->num_cmds >= VITA_GL_MAX_SCENE_CMDS / 2U ||
          ctx->stream_off + vtx_bytes + idx_bytes > ctx->stream_bo.size) {
        vita_gl_flush_preserving_state(ctx, 1);
        emit_preserve_quad_if_needed(ctx, rt_handle, rt_w, rt_h);
      } else if (ctx->num_cmds == 0U && ctx->scene_preserve_color) {
        emit_preserve_quad_if_needed(ctx, rt_handle, rt_w, rt_h);
      }
      if (ctx->stream_off + vtx_bytes + idx_bytes > ctx->stream_bo.size) {
        free(raw_idx);
        return;
      }
      vbo_off = ctx->stream_off;
      ibo_off = vbo_off + vtx_bytes;
      ctx->stream_off = ibo_off + idx_bytes;
      vdst_raw = (uint8_t *)ctx->stream_bo.map + vbo_off;
      idst = (uint16_t *)((uint8_t *)ctx->stream_bo.map + ibo_off);
    }

    for (v = 0; v < num_vtx; v++) {
      uint32_t src_v = min_idx + v;
      float pos[4], col[4] = {1.0f, 1.0f, 1.0f, 1.0f};
      float uv[4] = {0, 0, 0, 1}, uv1[4] = {0, 0, 0, 1};

      fetch_attrib_vec4(ctx, prog->attr_pos, src_v, pos);
      if (prog->attr_col >= 0)
        fetch_attrib_vec4(ctx, prog->attr_col, src_v, col);
      if (prog->attr_uv >= 0)
        fetch_attrib_vec4(ctx, prog->attr_uv, src_v, uv);
      if (use_mtex_uv1)
        fetch_attrib_vec4(ctx, prog->attr_uv1, src_v, uv1);

      if (do_lighting) {
        float nrm[4], tx, ty, tz, nlen, ndotl, shade;

        fetch_attrib_vec4(ctx, prog->attr_nrm, src_v, nrm);
        /* mat3 is stored in upper-left 3x3 of row-major 4x4 fval */
        tx = nmat[0] * nrm[0] + nmat[1] * nrm[1] + nmat[2] * nrm[2];
        ty = nmat[4] * nrm[0] + nmat[5] * nrm[1] + nmat[6] * nrm[2];
        tz = nmat[8] * nrm[0] + nmat[9] * nrm[1] + nmat[10] * nrm[2];
        nlen = sqrtf(tx * tx + ty * ty + tz * tz);
        if (nlen > 1e-5f) {
          tx /= nlen;
          ty /= nlen;
          tz /= nlen;
        }
        ndotl = tx * ldir[0] + ty * ldir[1] + tz * ldir[2];
        if (ndotl < 0.0f)
          ndotl = 0.0f;
        shade = 0.22f + 0.78f * ndotl;
        col[0] = mat_col[0] * shade;
        col[1] = mat_col[1] * shade;
        col[2] = mat_col[2] * shade;
        col[3] = mat_col[3];
      }

      if (prog->uni_screen_size >= 0) {
        const float *ss = prog->uniforms[prog->uni_screen_size].fval;

        if (ss[0] > 0.0f && ss[1] > 0.0f) {
          pos[0] = (pos[0] / ss[0]) * 2.0f - 1.0f;
          pos[1] = 1.0f - (pos[1] / ss[1]) * 2.0f;
        }
      }

      if (is_persp) {
        src_vtx[v].x = pos[0];
        src_vtx[v].y = pos[1];
        src_vtx[v].z = pos[2];
        src_vtx[v].r = col[0];
        src_vtx[v].g = col[1];
        src_vtx[v].b = col[2];
        src_vtx[v].a = col[3];
        src_vtx[v].u0 = uv[0];
        src_vtx[v].v0 = uv[1];
        src_vtx[v].u1 = uv1[0];
        src_vtx[v].v1 = uv1[1];

        float wc = mvp_clip_rm[12] * pos[0] + mvp_clip_rm[13] * pos[1] +
                   mvp_clip_rm[14] * pos[2] + mvp_clip_rm[15];
        float zc = mvp_clip_rm[8] * pos[0] + mvp_clip_rm[9] * pos[1] +
                   mvp_clip_rm[10] * pos[2] + mvp_clip_rm[11];
        uint8_t fl = 0U;

        if (wc <= 1e-4f)
          fl |= 1U;
        if ((zc + wc) < 0.0f)
          fl |= 2U;
        if ((wc - zc) < 0.0f)
          fl |= 4U;
        vtx_out_flags[v] = fl;
        if (fl)
          need_clip = 1;
      } else if (use_mtex_uv1) {
        struct drm_vita_3d_vertex_mtex *vm =
            (struct drm_vita_3d_vertex_mtex *)(vdst_raw + v * vtx_stride_bytes);

        vm->x = pos[0];
        vm->y = pos[1];
        vm->z = pos[2];
        vm->r = col[0];
        vm->g = col[1];
        vm->b = col[2];
        vm->a = col[3];
        vm->u0 = uv[0];
        vm->v0 = uv[1];
        vm->u1 = uv1[0];
        vm->v1 = uv1[1];
      } else {
        struct drm_vita_3d_vertex *v9 =
            (struct drm_vita_3d_vertex *)(vdst_raw + v * vtx_stride_bytes);

        v9->x = pos[0];
        v9->y = pos[1];
        v9->z = pos[2];
        v9->r = col[0];
        v9->g = col[1];
        v9->b = col[2];
        v9->a = col[3];
        v9->u = uv[0];
        v9->v = uv[1];
      }
    }

    if (is_persp && need_clip) {
      uint16_t *tri_idx = malloc((size_t)num_tri_idx * sizeof(uint16_t));
      uint32_t max_clip_vtx = num_vtx + num_tri_idx;
      uint32_t max_clip_idx = num_tri_idx * 3U;
      struct drm_vita_3d_vertex_mtex *clip_vtx;
      uint16_t *clip_idx;
      int32_t *remap;
      uint32_t out_nv = 0U, out_ni = 0U, t, num_tris;

      if (max_clip_vtx > 65535U)
        max_clip_vtx = 65535U;
      if (max_clip_idx > 65532U)
        max_clip_idx = 65532U;

      clip_vtx = malloc((size_t)max_clip_vtx * sizeof(*clip_vtx));
      clip_idx = malloc((size_t)max_clip_idx * sizeof(uint16_t));
      remap = malloc((size_t)num_vtx * sizeof(int32_t));
      if (!tri_idx || !clip_vtx || !clip_idx || !remap) {
        free(tri_idx);
        free(clip_vtx);
        free(clip_idx);
        free(remap);
        free(src_vtx);
        free(vtx_out_flags);
        free(raw_idx);
        return;
      }
      for (v = 0; v < num_vtx; v++)
        remap[v] = -1;

      if (mode == GL_TRIANGLES) {
        for (i = 0; (uint32_t)i < num_tri_idx; i++)
          tri_idx[i] = (uint16_t)(raw_idx[i] - min_idx);
      } else if (mode == GL_TRIANGLE_STRIP) {
        int ts, tris = count - 2;

        for (ts = 0; ts < tris; ts++) {
          uint16_t a = (uint16_t)(raw_idx[ts] - min_idx);
          uint16_t b = (uint16_t)(raw_idx[ts + 1] - min_idx);
          uint16_t c = (uint16_t)(raw_idx[ts + 2] - min_idx);

          if ((ts & 1) == 0) {
            tri_idx[ts * 3 + 0] = a;
            tri_idx[ts * 3 + 1] = b;
            tri_idx[ts * 3 + 2] = c;
          } else {
            tri_idx[ts * 3 + 0] = b;
            tri_idx[ts * 3 + 1] = a;
            tri_idx[ts * 3 + 2] = c;
          }
        }
      } else if (mode == GL_TRIANGLE_FAN) {
        int ts, tris = count - 2;
        uint16_t c0 = (uint16_t)(raw_idx[0] - min_idx);

        for (ts = 0; ts < tris; ts++) {
          tri_idx[ts * 3 + 0] = c0;
          tri_idx[ts * 3 + 1] = (uint16_t)(raw_idx[ts + 1] - min_idx);
          tri_idx[ts * 3 + 2] = (uint16_t)(raw_idx[ts + 2] - min_idx);
        }
      } else if (mode == GL_QUADS) {
        int q, quads = count / 4;

        for (q = 0; q < quads; q++) {
          uint16_t a = (uint16_t)(raw_idx[q * 4 + 0] - min_idx);
          uint16_t b = (uint16_t)(raw_idx[q * 4 + 1] - min_idx);
          uint16_t c = (uint16_t)(raw_idx[q * 4 + 2] - min_idx);
          uint16_t d = (uint16_t)(raw_idx[q * 4 + 3] - min_idx);

          tri_idx[q * 6 + 0] = a;
          tri_idx[q * 6 + 1] = b;
          tri_idx[q * 6 + 2] = c;
          tri_idx[q * 6 + 3] = a;
          tri_idx[q * 6 + 4] = c;
          tri_idx[q * 6 + 5] = d;
        }
      }

      num_tris = num_tri_idx / 3U;
      for (t = 0; t < num_tris; t++) {
        uint16_t i0 = tri_idx[t * 3U + 0U];
        uint16_t i1 = tri_idx[t * 3U + 1U];
        uint16_t i2 = tri_idx[t * 3U + 2U];
        uint8_t f0 = vtx_out_flags[i0];
        uint8_t f1 = vtx_out_flags[i1];
        uint8_t f2 = vtx_out_flags[i2];

        if ((f0 & f1 & f2) != 0U)
          continue;

        if ((f0 | f1 | f2) == 0U) {
          uint16_t ids[3] = {i0, i1, i2};
          int k;

          if (out_ni + 3U > max_clip_idx)
            break;
          for (k = 0; k < 3; k++) {
            if (remap[ids[k]] < 0) {
              if (out_nv >= max_clip_vtx)
                break;
              remap[ids[k]] = (int32_t)out_nv;
              clip_vtx[out_nv++] = src_vtx[ids[k]];
            }
          }
          if (k < 3)
            break;
          clip_idx[out_ni++] = (uint16_t)remap[i0];
          clip_idx[out_ni++] = (uint16_t)remap[i1];
          clip_idx[out_ni++] = (uint16_t)remap[i2];
        } else {
          struct drm_vita_3d_vertex_mtex in_tri[3], clipped[10];
          int n_out, k;

          in_tri[0] = src_vtx[i0];
          in_tri[1] = src_vtx[i1];
          in_tri[2] = src_vtx[i2];
          n_out = clip_tri_near_plane(mvp_clip_rm, in_tri, clipped);
          if (n_out < 3)
            continue;
          if (out_nv + (uint32_t)n_out > max_clip_vtx ||
              out_ni + (uint32_t)(n_out - 2) * 3U > max_clip_idx)
            break;
          uint16_t base = (uint16_t)out_nv;

          for (k = 0; k < n_out; k++)
            clip_vtx[out_nv++] = clipped[k];
          for (k = 1; k < n_out - 1; k++) {
            clip_idx[out_ni++] = base;
            clip_idx[out_ni++] = (uint16_t)(base + k);
            clip_idx[out_ni++] = (uint16_t)(base + k + 1);
          }
        }
      }

      free(tri_idx);
      free(remap);
      free(src_vtx);
      free(vtx_out_flags);
      if (out_ni < 3U || out_nv == 0U) {
        g_trace_clip_drops++;
        free(clip_vtx);
        free(clip_idx);
        free(raw_idx);
        return;
      }
      num_vtx = out_nv;
      num_tri_idx = out_ni;
      vtx_bytes = (num_vtx * vtx_stride_bytes + 15U) & ~15U;
      idx_bytes = (num_tri_idx * sizeof(uint16_t) + 15U) & ~15U;
      if (ctx->num_cmds >= VITA_GL_MAX_SCENE_CMDS / 2U ||
          ctx->stream_off + vtx_bytes + idx_bytes > ctx->stream_bo.size) {
        vita_gl_flush_preserving_state(ctx, 1);
        emit_preserve_quad_if_needed(ctx, rt_handle, rt_w, rt_h);
      } else if (ctx->num_cmds == 0U && ctx->scene_preserve_color) {
        emit_preserve_quad_if_needed(ctx, rt_handle, rt_w, rt_h);
      }
      if (ctx->stream_off + vtx_bytes + idx_bytes > ctx->stream_bo.size) {
        g_trace_draw_skips++;
        free(clip_vtx);
        free(clip_idx);
        free(raw_idx);
        return;
      }
      vbo_off = ctx->stream_off;
      ibo_off = vbo_off + vtx_bytes;
      ctx->stream_off = ibo_off + idx_bytes;
      vdst_raw = (uint8_t *)ctx->stream_bo.map + vbo_off;
      idst = (uint16_t *)((uint8_t *)ctx->stream_bo.map + ibo_off);
      if (use_mtex_uv1) {
        memcpy(vdst_raw, clip_vtx, (size_t)num_vtx * sizeof(*clip_vtx));
      } else {
        for (v = 0; v < num_vtx; v++)
          memcpy(vdst_raw + v * vtx_stride_bytes, &clip_vtx[v],
                 sizeof(struct drm_vita_3d_vertex));
      }
      memcpy(idst, clip_idx, (size_t)num_tri_idx * sizeof(uint16_t));
      free(clip_vtx);
      free(clip_idx);
    } else {
      if (is_persp) {
        vtx_bytes = (num_vtx * vtx_stride_bytes + 15U) & ~15U;
        idx_bytes = (num_tri_idx * sizeof(uint16_t) + 15U) & ~15U;
        if (ctx->num_cmds >= VITA_GL_MAX_SCENE_CMDS / 2U ||
            ctx->stream_off + vtx_bytes + idx_bytes > ctx->stream_bo.size) {
          vita_gl_flush_preserving_state(ctx, 1);
          emit_preserve_quad_if_needed(ctx, rt_handle, rt_w, rt_h);
        } else if (ctx->num_cmds == 0U && ctx->scene_preserve_color) {
          emit_preserve_quad_if_needed(ctx, rt_handle, rt_w, rt_h);
        }
        if (ctx->stream_off + vtx_bytes + idx_bytes > ctx->stream_bo.size) {
          free(src_vtx);
          free(vtx_out_flags);
          free(raw_idx);
          return;
        }
        vbo_off = ctx->stream_off;
        ibo_off = vbo_off + vtx_bytes;
        ctx->stream_off = ibo_off + idx_bytes;
        vdst_raw = (uint8_t *)ctx->stream_bo.map + vbo_off;
        idst = (uint16_t *)((uint8_t *)ctx->stream_bo.map + ibo_off);
        if (use_mtex_uv1) {
          memcpy(vdst_raw, src_vtx, (size_t)num_vtx * sizeof(*src_vtx));
        } else {
          for (v = 0; v < num_vtx; v++)
            memcpy(vdst_raw + v * vtx_stride_bytes, &src_vtx[v],
                   sizeof(struct drm_vita_3d_vertex));
        }
        free(src_vtx);
        free(vtx_out_flags);
      }

      if (mode == GL_TRIANGLES) {
        for (i = 0; (uint32_t)i < num_tri_idx; i++)
          idst[i] = (uint16_t)(raw_idx[i] - min_idx);
      } else if (mode == GL_TRIANGLE_STRIP) {
        int t, tris = count - 2;

        for (t = 0; t < tris; t++) {
          uint16_t a = (uint16_t)(raw_idx[t] - min_idx);
          uint16_t b = (uint16_t)(raw_idx[t + 1] - min_idx);
          uint16_t c = (uint16_t)(raw_idx[t + 2] - min_idx);

          if ((t & 1) == 0) {
            idst[t * 3 + 0] = a;
            idst[t * 3 + 1] = b;
            idst[t * 3 + 2] = c;
          } else {
            idst[t * 3 + 0] = b;
            idst[t * 3 + 1] = a;
            idst[t * 3 + 2] = c;
          }
        }
      } else if (mode == GL_TRIANGLE_FAN) {
        int t, tris = count - 2;
        uint16_t c0 = (uint16_t)(raw_idx[0] - min_idx);

        for (t = 0; t < tris; t++) {
          idst[t * 3 + 0] = c0;
          idst[t * 3 + 1] = (uint16_t)(raw_idx[t + 1] - min_idx);
          idst[t * 3 + 2] = (uint16_t)(raw_idx[t + 2] - min_idx);
        }
      } else if (mode == GL_QUADS) {
        int q, quads = count / 4;

        for (q = 0; q < quads; q++) {
          uint16_t a = (uint16_t)(raw_idx[q * 4 + 0] - min_idx);
          uint16_t b = (uint16_t)(raw_idx[q * 4 + 1] - min_idx);
          uint16_t c = (uint16_t)(raw_idx[q * 4 + 2] - min_idx);
          uint16_t d = (uint16_t)(raw_idx[q * 4 + 3] - min_idx);

          idst[q * 6 + 0] = a;
          idst[q * 6 + 1] = b;
          idst[q * 6 + 2] = c;
          idst[q * 6 + 3] = a;
          idst[q * 6 + 4] = c;
          idst[q * 6 + 5] = d;
        }
      }
    }
  }
  free(raw_idx);

  struct drm_vita_3d_cmd_ext *ecmd = &ctx->cmds[ctx->num_cmds];
  struct drm_vita_3d_cmd *cmd = &ecmd->base;

  memset(ecmd, 0, sizeof(*ecmd));
  cmd->vbo_handle = ctx->stream_bo.handle;
  cmd->vbo_offset = vbo_off;
  cmd->vtx_stride = vtx_stride_bytes;
  cmd->num_vertices = num_vtx;
  cmd->ibo_handle = ctx->stream_bo.handle;
  cmd->ibo_offset = ibo_off;
  cmd->num_indices = num_tri_idx;
  if (use_mtex_uv1)
    ecmd->ext_flags |= VITA_3D_EXT_MTEX_UV1;

  if (ctx->depth_test_en) {
    uint32_t dcmp = 3U; /* LEQUAL */

    switch (ctx->depth_func) {
    case GL_NEVER:
      dcmp = 0U;
      break;
    case GL_LESS:
      dcmp = 1U;
      break;
    case GL_EQUAL:
      dcmp = 2U;
      break;
    case GL_LEQUAL:
      dcmp = 3U;
      break;
    case GL_GREATER:
      dcmp = 4U;
      break;
    case GL_NOTEQUAL:
      dcmp = 5U;
      break;
    case GL_GEQUAL:
      dcmp = 6U;
      break;
    case GL_ALWAYS:
      dcmp = 7U;
      break;
    }
    cmd->flags |= VITA_3D_CMD_DEPTH_TEST | VITA_3D_CMD_USE_DCMP |
                  (dcmp << VITA_3D_CMD_DCMP_SHIFT);
    if (ctx->depth_write_en)
      cmd->flags |= VITA_3D_CMD_DEPTH_WRITE;
  }

  if (ctx->cull_en && ctx->cull_mode != GL_FRONT_AND_BACK) {
    int cull_ccw = ((ctx->cull_mode == GL_BACK && ctx->front_face == GL_CW) ||
                    (ctx->cull_mode == GL_FRONT && ctx->front_face == GL_CCW));
    /* OpenGL CCW (+Y up) maps to CCW on screen (+Y down) via negative vp_ys */
    cmd->flags |= cull_ccw ? VITA_3D_CMD_CULL_CCW : VITA_3D_CMD_CULL_CW;
  }

  int force_zero_alpha = 0;

  if ((ctx->color_mask & 0x07U) == 0U) {
    /* Depth/stencil-only pass (glColorMask(0, 0, 0, 0)): hardware TAGWRITEDIS
     */
    ecmd->ext_flags |= VITA_3D_EXT_COLOR_MASK_DIS;
  } else if (ctx->blend_en) {
    GLenum sf = ctx->blend_src;
    GLenum df = ctx->blend_dst;

    if (sf == GL_ONE && df == GL_ZERO) {
      /* Opaque overwrite */
    } else if (sf == GL_ZERO && df == GL_ONE) {
      cmd->flags |= VITA_3D_CMD_ALPHA_BLEND |
                    (VITA_3D_BLEND_ALPHA << VITA_3D_CMD_BLEND_MODE_SHIFT);
      force_zero_alpha = 1;
    } else if (sf == GL_ONE && df == GL_ONE) {
      cmd->flags |= VITA_3D_CMD_ALPHA_BLEND |
                    (VITA_3D_BLEND_ADD << VITA_3D_CMD_BLEND_MODE_SHIFT);
    } else if (sf == GL_SRC_ALPHA && df == GL_ONE) {
      cmd->flags |= VITA_3D_CMD_ALPHA_BLEND | (VITA_3D_BLEND_SRC_ALPHA_ADD
                                               << VITA_3D_CMD_BLEND_MODE_SHIFT);
    } else if ((sf == GL_ZERO && df == GL_SRC_COLOR) ||
               (sf == GL_DST_COLOR && df == GL_ZERO)) {
      cmd->flags |= VITA_3D_CMD_ALPHA_BLEND |
                    (VITA_3D_BLEND_MODULATE << VITA_3D_CMD_BLEND_MODE_SHIFT);
    } else if ((sf == GL_DST_COLOR && df == GL_SRC_COLOR) ||
               (sf == GL_SRC_COLOR && df == GL_DST_COLOR)) {
      cmd->flags |= VITA_3D_CMD_ALPHA_BLEND |
                    (VITA_3D_BLEND_MODULATE_2X << VITA_3D_CMD_BLEND_MODE_SHIFT);
    } else if ((sf == GL_ZERO && df == GL_ONE_MINUS_SRC_COLOR) ||
               (sf == GL_ONE_MINUS_DST_COLOR && df == GL_ZERO)) {
      cmd->flags |= VITA_3D_CMD_ALPHA_BLEND | (VITA_3D_BLEND_INV_MODULATE
                                               << VITA_3D_CMD_BLEND_MODE_SHIFT);
    } else {
      cmd->flags |= VITA_3D_CMD_ALPHA_BLEND |
                    (VITA_3D_BLEND_ALPHA << VITA_3D_CMD_BLEND_MODE_SHIFT);
    }
  } else if (ctx->alpha_test_en) {
    cmd->flags |= VITA_3D_CMD_ALPHA_BLEND |
                  (VITA_3D_BLEND_ALPHA << VITA_3D_CMD_BLEND_MODE_SHIFT);
  }

  /* Texture / Multi-plane YUV video binding */
  if (prog->yuv_mode != VITA_YUV_NONE) {
    int u0 = prog->uniforms[prog->uni_samplers[0]].ival[0];
    int u1 = prog->uniforms[prog->uni_samplers[1]].ival[0];
    int u2 = (prog->yuv_mode == VITA_YUV_I420)
                 ? prog->uniforms[prog->uni_samplers[2]].ival[0]
                 : 0;
    GLuint t0 =
        (u0 >= 0 && u0 < VITA_GL_MAX_TEX_UNITS) ? ctx->bound_tex[u0] : 0U;
    GLuint t1 =
        (u1 >= 0 && u1 < VITA_GL_MAX_TEX_UNITS) ? ctx->bound_tex[u1] : 0U;
    GLuint t2 =
        (u2 >= 0 && u2 < VITA_GL_MAX_TEX_UNITS) ? ctx->bound_tex[u2] : 0U;
    uint32_t ystride = 0, yw = 0, yh = 0;
    uint32_t yhdl = fuse_yuv_to_cdram(
        ctx, (t0 < VITA_GL_MAX_TEXTURES) ? &ctx->textures[t0] : NULL,
        (t1 < VITA_GL_MAX_TEXTURES) ? &ctx->textures[t1] : NULL,
        (t2 < VITA_GL_MAX_TEXTURES) ? &ctx->textures[t2] : NULL,
        prog->yuv_mode == VITA_YUV_NV12, &ystride, &yw, &yh);

    if (yhdl) {
      cmd->flags |= VITA_3D_CMD_TEXTURE_EN | VITA_3D_CMD_TEX_LINEAR |
                    VITA_3D_CMD_TEX_CLAMP;
      cmd->tex_handle = yhdl;
      cmd->tex_stride = ystride;
      cmd->tex_width = yw;
      cmd->tex_height = yh;
      cmd->tex_fmt = VITA_TEX_FMT_ABGR8888;
    }
  } else if (prog->num_samplers >= 1) {
    int unit = prog->uniforms[prog->uni_samplers[0]].ival[0];
    GLuint tid =
        (unit >= 0 && unit < VITA_GL_MAX_TEX_UNITS) ? ctx->bound_tex[unit] : 0U;

    if (tid < VITA_GL_MAX_TEXTURES && ctx->textures[tid].used &&
        ctx->textures[tid].bo.handle) {
      struct vita_gl_texture *t = &ctx->textures[tid];

      if (t->bo_dirty)
        sync_raw_plane_to_bo(t);
      ensure_tex_pot_for_repeat(ctx, tid, t);
      cmd->flags |= VITA_3D_CMD_TEXTURE_EN;
      if (t->mag_filter == GL_LINEAR || t->min_filter == GL_LINEAR ||
          t->min_filter == GL_LINEAR_MIPMAP_NEAREST ||
          t->min_filter == GL_LINEAR_MIPMAP_LINEAR)
        cmd->flags |= VITA_3D_CMD_TEX_LINEAR;
      if (t->wrap_s == GL_CLAMP_TO_EDGE || t->wrap_s == GL_CLAMP ||
          t->wrap_s == GL_CLAMP_TO_BORDER || t->wrap_t == GL_CLAMP_TO_EDGE ||
          t->wrap_t == GL_CLAMP || t->wrap_t == GL_CLAMP_TO_BORDER)
        cmd->flags |= VITA_3D_CMD_TEX_CLAMP;
      cmd->tex_handle = t->bo.handle;
      cmd->tex_stride = t->stride;
      cmd->tex_width = t->width;
      cmd->tex_height = t->height;
      cmd->tex_fmt = t->hw_fmt;

      if (prog->num_samplers >= 2) {
        int unit1 = prog->uniforms[prog->uni_samplers[1]].ival[0];
        GLuint tid1 = (unit1 >= 0 && unit1 < VITA_GL_MAX_TEX_UNITS)
                          ? ctx->bound_tex[unit1]
                          : 0U;

        if (tid1 < VITA_GL_MAX_TEXTURES && ctx->textures[tid1].used &&
            ctx->textures[tid1].bo.handle) {
          struct vita_gl_texture *t1 = &ctx->textures[tid1];

          if (t1->bo_dirty)
            sync_raw_plane_to_bo(t1);
          ensure_tex_pot_for_repeat(ctx, tid1, t1);
          ecmd->ext_flags |= VITA_3D_EXT_TEX1_EN;
          if (prog->mtex_scale2x)
            ecmd->ext_flags |= VITA_3D_EXT_TEX1_MOD2X;
          if (t1->mag_filter == GL_LINEAR || t1->min_filter == GL_LINEAR ||
              t1->min_filter == GL_LINEAR_MIPMAP_NEAREST ||
              t1->min_filter == GL_LINEAR_MIPMAP_LINEAR)
            ecmd->ext_flags |= VITA_3D_EXT_TEX1_LINEAR;
          if (t1->wrap_s == GL_CLAMP_TO_EDGE || t1->wrap_s == GL_CLAMP ||
              t1->wrap_s == GL_CLAMP_TO_BORDER ||
              t1->wrap_t == GL_CLAMP_TO_EDGE || t1->wrap_t == GL_CLAMP ||
              t1->wrap_t == GL_CLAMP_TO_BORDER)
            ecmd->ext_flags |= VITA_3D_EXT_TEX1_CLAMP;
          ecmd->tex1_handle = t1->bo.handle;
          ecmd->tex1_stride = t1->stride;
          ecmd->tex1_width = t1->width;
          ecmd->tex1_height = t1->height;
          ecmd->tex1_fmt = t1->hw_fmt;
        }
      }
    }
  }

  if (ctx->stencil_test_en) {
    uint8_t sfunc = 7U, sf = 0U, dpf = 0U, dpp = 0U;

    switch (ctx->stencil_func) {
    case GL_NEVER:
      sfunc = 0U;
      break;
    case GL_LESS:
      sfunc = 1U;
      break;
    case GL_EQUAL:
      sfunc = 2U;
      break;
    case GL_LEQUAL:
      sfunc = 3U;
      break;
    case GL_GREATER:
      sfunc = 4U;
      break;
    case GL_NOTEQUAL:
      sfunc = 5U;
      break;
    case GL_GEQUAL:
      sfunc = 6U;
      break;
    case GL_ALWAYS:
      sfunc = 7U;
      break;
    }
#define MAP_STENCIL_OP(glop, outvar)                                           \
  do {                                                                         \
    switch (glop) {                                                            \
    case GL_KEEP:                                                              \
      outvar = 0U;                                                             \
      break;                                                                   \
    case GL_ZERO:                                                              \
      outvar = 1U;                                                             \
      break;                                                                   \
    case GL_REPLACE:                                                           \
      outvar = 2U;                                                             \
      break;                                                                   \
    case GL_INCR:                                                              \
      outvar = 3U;                                                             \
      break;                                                                   \
    case GL_DECR:                                                              \
      outvar = 4U;                                                             \
      break;                                                                   \
    case GL_INVERT:                                                            \
      outvar = 5U;                                                             \
      break;                                                                   \
    case GL_INCR_WRAP:                                                         \
      outvar = 6U;                                                             \
      break;                                                                   \
    case GL_DECR_WRAP:                                                         \
      outvar = 7U;                                                             \
      break;                                                                   \
    }                                                                          \
  } while (0)
    MAP_STENCIL_OP(ctx->stencil_sfail, sf);
    MAP_STENCIL_OP(ctx->stencil_dpfail, dpf);
    MAP_STENCIL_OP(ctx->stencil_dppass, dpp);
#undef MAP_STENCIL_OP
    ecmd->ext_flags |= VITA_3D_EXT_STENCIL_EN;
    ecmd->stencil_ref = (uint8_t)(ctx->stencil_ref & 0xFF);
    ecmd->stencil_cmp_mask = ctx->stencil_cmp_mask;
    ecmd->stencil_write_mask = ctx->stencil_write_mask;
    ecmd->stencil_func = sfunc;
    ecmd->stencil_sfail = sf;
    ecmd->stencil_dpfail = dpf;
    ecmd->stencil_dppass = dpp;
  }

  if (ctx->alpha_test_en && ctx->alpha_func != GL_ALWAYS) {
    float ar = ctx->alpha_ref;

    if (ar < 0.0f)
      ar = 0.0f;
    else if (ar > 1.0f)
      ar = 1.0f;
    ecmd->ext_flags |= VITA_3D_EXT_PUNCHTHROUGH;
    ecmd->alpha_ref = f2u32(ar);
  }

  /* Fragment RGBA modulation & compiled GLSL USSE2 shader binding */
  if (do_lighting) {
    cmd->frag_rgba[0] = f2u32(1.0f);
    cmd->frag_rgba[1] = f2u32(1.0f);
    cmd->frag_rgba[2] = f2u32(1.0f);
    cmd->frag_rgba[3] = force_zero_alpha ? f2u32(0.0f) : f2u32(1.0f);
  } else {
    cmd->frag_rgba[0] = f2u32(mat_col[0]);
    cmd->frag_rgba[1] = f2u32(mat_col[1]);
    cmd->frag_rgba[2] = f2u32(mat_col[2]);
    cmd->frag_rgba[3] = force_zero_alpha ? f2u32(0.0f) : f2u32(mat_col[3]);
  }

  if (prog->compiled_fs.valid && !do_lighting && !force_zero_alpha &&
      prog->yuv_mode == VITA_YUV_NONE && !prog->compiled_fs.uses_tex1 &&
      prog->compiled_fs.uses_tex0 ==
          ((cmd->flags & VITA_3D_CMD_TEXTURE_EN) != 0U) &&
      prog->compiled_fs.uses_tex1 ==
          ((ecmd->ext_flags & VITA_3D_EXT_TEX1_EN) != 0U)) {
    uint8_t blend_en = (cmd->flags & VITA_3D_CMD_ALPHA_BLEND) ? 1U : 0U;
    uint8_t blend_mode = (uint8_t)((cmd->flags & VITA_3D_CMD_BLEND_MODE_MASK) >>
                                   VITA_3D_CMD_BLEND_MODE_SHIFT);
    uint32_t inst_off = 0U;
    int found_sh = 0;
    uint32_t si;

    for (si = 0U; si < ctx->scene_usse_cache_cnt; si++) {
      if (ctx->scene_usse_cache[si].prog_id == ctx->cur_program &&
          ctx->scene_usse_cache[si].blend_en == blend_en &&
          ctx->scene_usse_cache[si].blend_mode == blend_mode) {
        inst_off = ctx->scene_usse_cache[si].inst_off;
        found_sh = 1;
        break;
      }
    }
    if (!found_sh && ctx->scene_usse_cache_cnt < 64U) {
      uint32_t tmp_usse[VITA_GLSL_MAX_USSEDW];
      uint32_t dw =
          vita_glsl_emit_variant(&prog->compiled_fs, blend_en, blend_mode,
                                 tmp_usse, VITA_GLSL_MAX_USSEDW);
      if (dw >= 4U && ctx->scene_usse_dwords + dw <= 3072U) {
        inst_off = ctx->scene_usse_dwords / 2U;
        memcpy(ctx->scene_usse + ctx->scene_usse_dwords, tmp_usse,
               (size_t)dw * 4U);
        ctx->scene_usse_dwords += dw;
        ctx->scene_usse_cache[ctx->scene_usse_cache_cnt].prog_id =
            ctx->cur_program;
        ctx->scene_usse_cache[ctx->scene_usse_cache_cnt].blend_en = blend_en;
        ctx->scene_usse_cache[ctx->scene_usse_cache_cnt].blend_mode =
            blend_mode;
        ctx->scene_usse_cache[ctx->scene_usse_cache_cnt].inst_off =
            (uint16_t)inst_off;
        ctx->scene_usse_cache_cnt++;
        found_sh = 1;
      }
    }
    if (found_sh) {
      uint32_t k;

      cmd->flags |= VITA_3D_CMD_CUSTOM_FRAG |
                    ((inst_off & 0x7FFU) << VITA_3D_CMD_FRAG_OFF_SHIFT);
      for (k = 0U; k < prog->compiled_fs.num_sa && k < 4U; k++) {
        int ui;

        if (!prog->compiled_fs.sa[k].valid)
          continue;
        for (ui = 0; ui < prog->num_uniforms; ui++) {
          if (strcmp(prog->uniforms[ui].name,
                     prog->compiled_fs.sa[k].uniform_name) == 0) {
            uint8_t c = prog->compiled_fs.sa[k].comp;

            cmd->frag_rgba[k] = f2u32(prog->uniforms[ui].fval[c < 4U ? c : 0U]);
            break;
          }
        }
      }
    }
  }

  /* Viewport mapping (OpenGL bottom-left origin -> SGX top-left origin) */
  int vx = ctx->vp_x;
  int vw = (ctx->vp_w > 0) ? ctx->vp_w : (int)rt_w;
  int vh = (ctx->vp_h > 0) ? ctx->vp_h : (int)rt_h;
  int vy = (int)rt_h - (ctx->vp_y + vh);

  if (vx < 0)
    vx = 0;
  if (vy < 0)
    vy = 0;
  if (vx + vw > (int)rt_w)
    vw = (int)rt_w - vx;
  if (vy + vh > (int)rt_h)
    vh = (int)rt_h - vy;
  if (vw < 1 || vh < 1)
    return;
  cmd->vp_x = (uint16_t)vx;
  cmd->vp_y = (uint16_t)vy;
  cmd->vp_w = (uint16_t)vw;
  cmd->vp_h = (uint16_t)vh;

  /* MVP matrix (computed earlier for near-plane clipping) */
  for (i = 0; i < 16; i++)
    cmd->mvp[i] = f2u32(mvp_rm[i]);

  ctx->num_cmds++;
}

/* ========================================================================
 * Exported OpenGL ES 2.0 Entry Points
 * ======================================================================== */

VITA_GL_EXPORT GLenum glGetError(void) {
  GLenum e;

  if (!g_ctx)
    return GL_NO_ERROR;
  e = g_ctx->last_error;
  g_ctx->last_error = GL_NO_ERROR;
  return e;
}

VITA_GL_EXPORT const GLubyte *glGetString(GLenum name) {
  switch (name) {
  case GL_VENDOR:
    return (const GLubyte *)"Sony / Imagination Technologies (LinuxOnVita)";
  case GL_RENDERER:
    return (const GLubyte *)"PowerVR SGX543MP4+ (vita-drm 3D)";
  case GL_VERSION:
    return (const GLubyte *)"OpenGL ES 2.0 vita-sgx543 1.8";
  case GL_SHADING_LANGUAGE_VERSION:
    return (const GLubyte *)"OpenGL ES GLSL ES 1.00";
  case GL_EXTENSIONS:
    return (const GLubyte
                *)"GL_OES_rgb8_rgba8 GL_OES_depth24 GL_OES_depth32 "
                  "GL_OES_packed_depth_stencil GL_OES_element_index_uint "
                  "GL_OES_fbo_render_mipmap GL_OES_mapbuffer "
                  "GL_EXT_texture_format_BGRA8888 GL_EXT_read_format_bgra "
                  "GL_EXT_unpack_subimage GL_OES_EGL_image "
                  "GL_OES_EGL_image_external";
  default:
    return NULL;
  }
}

VITA_GL_EXPORT void glGetIntegerv(GLenum pname, GLint *params) {
  if (!params)
    return;
  switch (pname) {
  case GL_MAX_TEXTURE_SIZE:
  case GL_MAX_RENDERBUFFER_SIZE:
    *params = 2048;
    break;
  case GL_MAX_VIEWPORT_DIMS:
    params[0] = 1920;
    params[1] = 1088;
    break;
  case GL_MAX_VERTEX_ATTRIBS:
    *params = VITA_GL_MAX_ATTRIBS;
    break;
  case GL_MAX_TEXTURE_IMAGE_UNITS:
  case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS:
  case GL_MAX_TEXTURE_UNITS_GL1:
    *params = VITA_GL_MAX_TEX_UNITS;
    break;
  case GL_SUBPIXEL_BITS:
    *params = 4;
    break;
  case GL_RED_BITS:
  case GL_GREEN_BITS:
  case GL_BLUE_BITS:
  case GL_ALPHA_BITS:
  case GL_STENCIL_BITS:
    *params = 8;
    break;
  case GL_DEPTH_BITS:
    *params = 24;
    break;
  case GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS:
    *params = 4;
    break;
  case GL_MAX_VERTEX_UNIFORM_VECTORS:
  case GL_MAX_FRAGMENT_UNIFORM_VECTORS:
    *params = 256;
    break;
  case GL_MAX_VARYING_VECTORS:
    *params = 10;
    break;
  case GL_NUM_SHADER_BINARY_FORMATS:
    *params = 0;
    break;
  case GL_SHADER_COMPILER:
    *params = 1;
    break;
  case GL_VIEWPORT:
    if (g_ctx) {
      params[0] = g_ctx->vp_x;
      params[1] = g_ctx->vp_y;
      params[2] = g_ctx->vp_w;
      params[3] = g_ctx->vp_h;
    }
    break;
  case GL_SCISSOR_BOX:
    if (g_ctx) {
      params[0] = g_ctx->sc_x;
      params[1] = g_ctx->sc_y;
      params[2] = g_ctx->sc_w;
      params[3] = g_ctx->sc_h;
    }
    break;
  case GL_FRAMEBUFFER_BINDING:
    *params = g_ctx ? (GLint)g_ctx->bound_fbo : 0;
    break;
  case GL_READ_FRAMEBUFFER_BINDING:
    *params = g_ctx ? (GLint)g_ctx->read_fbo : 0;
    break;
  case GL_RENDERBUFFER_BINDING:
    *params = g_ctx ? (GLint)g_ctx->bound_rbo : 0;
    break;
  case GL_CURRENT_PROGRAM:
    *params = g_ctx ? (GLint)g_ctx->cur_program : 0;
    break;
  case GL_UNPACK_ALIGNMENT:
    *params = g_ctx ? g_ctx->unpack_align : 4;
    break;
  case GL_PACK_ALIGNMENT:
    *params = g_ctx ? g_ctx->pack_align : 4;
    break;
  default:
    *params = 0;
    break;
  }
}

VITA_GL_EXPORT void glGetFloatv(GLenum pname, GLfloat *params) {
  GLint iv[4] = {0};

  if (!params)
    return;
  glGetIntegerv(pname, iv);
  params[0] = (GLfloat)iv[0];
}

VITA_GL_EXPORT void glGetBooleanv(GLenum pname, GLboolean *params) {
  GLint iv[4] = {0};

  if (!params)
    return;
  glGetIntegerv(pname, iv);
  params[0] = iv[0] ? GL_TRUE : GL_FALSE;
}

VITA_GL_EXPORT void glEnable(GLenum cap) {
  if (!g_ctx)
    return;
  switch (cap) {
  case GL_DEPTH_TEST:
    g_ctx->depth_test_en = 1;
    break;
  case GL_CULL_FACE:
    g_ctx->cull_en = 1;
    break;
  case GL_BLEND:
    g_ctx->blend_en = 1;
    break;
  case GL_ALPHA_TEST:
    g_ctx->alpha_test_en = 1;
    break;
  case GL_SCISSOR_TEST:
    g_ctx->scissor_en = 1;
    break;
  case GL_STENCIL_TEST:
    g_ctx->stencil_test_en = 1;
    break;
  default:
    break;
  }
}

VITA_GL_EXPORT void glDisable(GLenum cap) {
  if (!g_ctx)
    return;
  switch (cap) {
  case GL_DEPTH_TEST:
    g_ctx->depth_test_en = 0;
    break;
  case GL_CULL_FACE:
    g_ctx->cull_en = 0;
    break;
  case GL_BLEND:
    g_ctx->blend_en = 0;
    break;
  case GL_ALPHA_TEST:
    g_ctx->alpha_test_en = 0;
    break;
  case GL_SCISSOR_TEST:
    g_ctx->scissor_en = 0;
    break;
  case GL_STENCIL_TEST:
    g_ctx->stencil_test_en = 0;
    break;
  default:
    break;
  }
}

VITA_GL_EXPORT GLboolean glIsEnabled(GLenum cap) {
  if (!g_ctx)
    return GL_FALSE;
  switch (cap) {
  case GL_DEPTH_TEST:
    return g_ctx->depth_test_en ? GL_TRUE : GL_FALSE;
  case GL_CULL_FACE:
    return g_ctx->cull_en ? GL_TRUE : GL_FALSE;
  case GL_BLEND:
    return g_ctx->blend_en ? GL_TRUE : GL_FALSE;
  case GL_ALPHA_TEST:
    return g_ctx->alpha_test_en ? GL_TRUE : GL_FALSE;
  case GL_SCISSOR_TEST:
    return g_ctx->scissor_en ? GL_TRUE : GL_FALSE;
  case GL_STENCIL_TEST:
    return g_ctx->stencil_test_en ? GL_TRUE : GL_FALSE;
  default:
    return GL_FALSE;
  }
}

VITA_GL_EXPORT void glViewport(GLint x, GLint y, GLsizei width,
                               GLsizei height) {
  if (!g_ctx)
    return;
  g_ctx->vp_x = x;
  g_ctx->vp_y = y;
  g_ctx->vp_w = width;
  g_ctx->vp_h = height;
}

VITA_GL_EXPORT void glScissor(GLint x, GLint y, GLsizei width, GLsizei height) {
  if (!g_ctx)
    return;
  g_ctx->sc_x = x;
  g_ctx->sc_y = y;
  g_ctx->sc_w = width;
  g_ctx->sc_h = height;
}

VITA_GL_EXPORT void glClearColor(GLclampf r, GLclampf g, GLclampf b,
                                 GLclampf a) {
  if (!g_ctx)
    return;
  g_ctx->clear_rgba[0] = r;
  g_ctx->clear_rgba[1] = g;
  g_ctx->clear_rgba[2] = b;
  g_ctx->clear_rgba[3] = a;
}

VITA_GL_EXPORT void glClearDepthf(GLclampf depth) {
  if (g_ctx)
    g_ctx->clear_depth = depth;
}

VITA_GL_EXPORT void glClearStencil(GLint s) {
  if (g_ctx)
    g_ctx->clear_stencil = (uint8_t)(s & 0xFF);
}
VITA_GL_EXPORT void glColorMask(GLboolean r, GLboolean g, GLboolean b,
                                GLboolean a) {
  if (!g_ctx)
    return;
  g_ctx->color_mask =
      (uint8_t)((r ? 1U : 0U) | (g ? 2U : 0U) | (b ? 4U : 0U) | (a ? 8U : 0U));
}
VITA_GL_EXPORT void glDepthRangef(GLclampf n, GLclampf f) {
  if (!g_ctx)
    return;
  g_ctx->depth_near = n;
  g_ctx->depth_far = f;
}
VITA_GL_EXPORT void glLineWidth(GLfloat w) { (void)w; }
VITA_GL_EXPORT void glPolygonOffset(GLfloat f, GLfloat u) {
  (void)f;
  (void)u;
}
VITA_GL_EXPORT void glSampleCoverage(GLclampf v, GLboolean inv) {
  (void)v;
  (void)inv;
}
VITA_GL_EXPORT void glHint(GLenum t, GLenum m) {
  (void)t;
  (void)m;
}
VITA_GL_EXPORT void glStencilFunc(GLenum f, GLint r, GLuint m) {
  if (!g_ctx)
    return;
  g_ctx->stencil_func = f;
  g_ctx->stencil_ref = r;
  g_ctx->stencil_cmp_mask = (uint8_t)(m & 0xFFU);
}
VITA_GL_EXPORT void glStencilFuncSeparate(GLenum face, GLenum f, GLint r,
                                          GLuint m) {
  (void)face;
  glStencilFunc(f, r, m);
}
VITA_GL_EXPORT void glStencilMask(GLuint m) {
  if (g_ctx)
    g_ctx->stencil_write_mask = (uint8_t)(m & 0xFFU);
}
VITA_GL_EXPORT void glStencilMaskSeparate(GLenum f, GLuint m) {
  (void)f;
  glStencilMask(m);
}
VITA_GL_EXPORT void glStencilOp(GLenum a, GLenum b, GLenum c) {
  if (!g_ctx)
    return;
  g_ctx->stencil_sfail = a;
  g_ctx->stencil_dpfail = b;
  g_ctx->stencil_dppass = c;
}
VITA_GL_EXPORT void glStencilOpSeparate(GLenum f, GLenum a, GLenum b,
                                        GLenum c) {
  (void)f;
  glStencilOp(a, b, c);
}
VITA_GL_EXPORT void glBlendEquation(GLenum m) { (void)m; }
VITA_GL_EXPORT void glBlendEquationSeparate(GLenum a, GLenum b) {
  (void)a;
  (void)b;
}
VITA_GL_EXPORT void glBlendFunc(GLenum s, GLenum d) {
  if (!g_ctx)
    return;
  g_ctx->blend_src = s;
  g_ctx->blend_dst = d;
}
VITA_GL_EXPORT void glBlendFuncSeparate(GLenum sr, GLenum dr, GLenum sa,
                                        GLenum da) {
  (void)sa;
  (void)da;
  if (!g_ctx)
    return;
  g_ctx->blend_src = sr;
  g_ctx->blend_dst = dr;
}
VITA_GL_EXPORT void glBlendColor(GLclampf r, GLclampf g, GLclampf b,
                                 GLclampf a) {
  (void)r;
  (void)g;
  (void)b;
  (void)a;
}

VITA_GL_EXPORT void glDepthFunc(GLenum func) {
  if (g_ctx)
    g_ctx->depth_func = func;
}

VITA_GL_EXPORT void glDepthMask(GLboolean flag) {
  if (g_ctx)
    g_ctx->depth_write_en = flag ? 1 : 0;
}

VITA_GL_EXPORT void glCullFace(GLenum mode) {
  if (g_ctx)
    g_ctx->cull_mode = mode;
}

VITA_GL_EXPORT void glFrontFace(GLenum mode) {
  if (g_ctx)
    g_ctx->front_face = mode;
}

VITA_GL_EXPORT void glClear(GLbitfield mask) {
  if (!g_ctx)
    return;
  if (mask & GL_COLOR_BUFFER_BIT) {
    /* Full color clear discards any prior commands targeting this scene */
    g_ctx->num_cmds = 0U;
    g_ctx->stream_off = 0U;
    g_ctx->scene_preserve_color = 0;
    if (mask & GL_DEPTH_BUFFER_BIT)
      g_ctx->scene_preserve_depth = 0;
    if (mask & GL_STENCIL_BUFFER_BIT) {
      g_ctx->scene_preserve_stencil = 0;
      g_ctx->scene_has_stencil_clear = 1;
      g_ctx->scene_clear_stencil = g_ctx->clear_stencil;
    }
    g_ctx->scene_has_clear = 1;
    memcpy(g_ctx->scene_clear_rgba, g_ctx->clear_rgba,
           sizeof(g_ctx->clear_rgba));
    g_ctx->scene_clear_depth =
        (mask & GL_DEPTH_BUFFER_BIT) ? g_ctx->clear_depth : 1.0f;
  } else if (mask & (GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT)) {
    if (g_ctx->num_cmds > 0U) {
      /* Mid-frame depth/stencil clear: flush and preserve rendered color */
      vita_gl_flush_preserving_state(g_ctx, 0);
    }
    if (mask & GL_DEPTH_BUFFER_BIT) {
      g_ctx->scene_preserve_depth = 0;
      g_ctx->scene_has_clear = 1;
      g_ctx->scene_clear_depth = g_ctx->clear_depth;
    }
    if (mask & GL_STENCIL_BUFFER_BIT) {
      g_ctx->scene_preserve_stencil = 0;
      g_ctx->scene_has_stencil_clear = 1;
      g_ctx->scene_clear_stencil = g_ctx->clear_stencil;
    }
  }
}

VITA_GL_EXPORT void glFlush(void) {
  if (g_ctx)
    vita_gl_ctx_flush(g_ctx);
}

VITA_GL_EXPORT void glFinish(void) {
  if (g_ctx)
    vita_gl_ctx_flush(g_ctx);
}

VITA_GL_EXPORT void glPixelStorei(GLenum pname, GLint param) {
  if (!g_ctx)
    return;
  if (pname == GL_UNPACK_ALIGNMENT && param > 0)
    g_ctx->unpack_align = param;
  else if (pname == GL_PACK_ALIGNMENT && param > 0)
    g_ctx->pack_align = param;
  else if (pname == GL_UNPACK_ROW_LENGTH_EXT && param >= 0)
    g_ctx->unpack_row_length = param;
}

/* Buffers */
VITA_GL_EXPORT void glGenBuffers(GLsizei n, GLuint *buffers) {
  GLsizei count = 0;
  GLuint id;

  if (!g_ctx || !buffers || n <= 0)
    return;
  for (id = 1; id < VITA_GL_MAX_BUFFERS && count < n; id++) {
    if (!g_ctx->buffers[id].used) {
      memset(&g_ctx->buffers[id], 0, sizeof(g_ctx->buffers[id]));
      g_ctx->buffers[id].used = 1;
      buffers[count++] = id;
    }
  }
}

VITA_GL_EXPORT void glDeleteBuffers(GLsizei n, const GLuint *buffers) {
  GLsizei i;

  if (!g_ctx || !buffers)
    return;
  for (i = 0; i < n; i++) {
    GLuint id = buffers[i];

    if (id > 0U && id < VITA_GL_MAX_BUFFERS && g_ctx->buffers[id].used) {
      free(g_ctx->buffers[id].sys_data);
      memset(&g_ctx->buffers[id], 0, sizeof(g_ctx->buffers[id]));
      if (g_ctx->array_buf == id)
        g_ctx->array_buf = 0U;
      if (g_ctx->elem_buf == id)
        g_ctx->elem_buf = 0U;
    }
  }
}

VITA_GL_EXPORT GLboolean glIsBuffer(GLuint buffer) {
  return (g_ctx && buffer > 0U && buffer < VITA_GL_MAX_BUFFERS &&
          g_ctx->buffers[buffer].used)
             ? GL_TRUE
             : GL_FALSE;
}

VITA_GL_EXPORT void glBindBuffer(GLenum target, GLuint buffer) {
  if (!g_ctx)
    return;
  if (buffer > 0U && buffer < VITA_GL_MAX_BUFFERS &&
      !g_ctx->buffers[buffer].used)
    g_ctx->buffers[buffer].used = 1;
  if (target == GL_ARRAY_BUFFER)
    g_ctx->array_buf = buffer;
  else if (target == GL_ELEMENT_ARRAY_BUFFER)
    g_ctx->elem_buf = buffer;
}

VITA_GL_EXPORT void glBufferData(GLenum target, GLsizeiptr size,
                                 const GLvoid *data, GLenum usage) {
  GLuint id;
  struct vita_gl_buffer *b;

  if (!g_ctx || size < 0)
    return;
  id = (target == GL_ELEMENT_ARRAY_BUFFER) ? g_ctx->elem_buf : g_ctx->array_buf;
  if (id == 0U || id >= VITA_GL_MAX_BUFFERS)
    return;
  b = &g_ctx->buffers[id];
  free(b->sys_data);
  b->sys_data = (size > 0) ? malloc((size_t)size) : NULL;
  b->size = (size > 0 && b->sys_data) ? (size_t)size : 0U;
  b->usage = usage;
  if (data && b->sys_data)
    memcpy(b->sys_data, data, (size_t)size);
}

VITA_GL_EXPORT void glBufferSubData(GLenum target, GLintptr offset,
                                    GLsizeiptr size, const GLvoid *data) {
  GLuint id;
  struct vita_gl_buffer *b;

  if (!g_ctx || !data || offset < 0 || size <= 0)
    return;
  id = (target == GL_ELEMENT_ARRAY_BUFFER) ? g_ctx->elem_buf : g_ctx->array_buf;
  if (id == 0U || id >= VITA_GL_MAX_BUFFERS)
    return;
  b = &g_ctx->buffers[id];
  if (b->sys_data && (size_t)offset + (size_t)size <= b->size)
    memcpy(b->sys_data + offset, data, (size_t)size);
}

VITA_GL_EXPORT void glGetBufferParameteriv(GLenum target, GLenum pname,
                                           GLint *params) {
  GLuint id;

  if (!g_ctx || !params)
    return;
  id = (target == GL_ELEMENT_ARRAY_BUFFER) ? g_ctx->elem_buf : g_ctx->array_buf;
  if (id == 0U || id >= VITA_GL_MAX_BUFFERS)
    return;
  if (pname == GL_BUFFER_SIZE)
    *params = (GLint)g_ctx->buffers[id].size;
  else if (pname == GL_BUFFER_USAGE)
    *params = (GLint)g_ctx->buffers[id].usage;
}

VITA_GL_EXPORT void *glMapBufferOES(GLenum target, GLenum access) {
  GLuint id;

  (void)access;
  if (!g_ctx)
    return NULL;
  id = (target == GL_ELEMENT_ARRAY_BUFFER) ? g_ctx->elem_buf : g_ctx->array_buf;
  if (id == 0U || id >= VITA_GL_MAX_BUFFERS)
    return NULL;
  return g_ctx->buffers[id].sys_data;
}

VITA_GL_EXPORT GLboolean glUnmapBufferOES(GLenum target) {
  (void)target;
  return GL_TRUE;
}

/* Textures */
VITA_GL_EXPORT void glGenTextures(GLsizei n, GLuint *textures) {
  GLsizei count = 0;
  GLuint id;

  if (!g_ctx || !textures || n <= 0)
    return;
  for (id = 1; id < VITA_GL_MAX_TEXTURES && count < n; id++) {
    if (!g_ctx->textures[id].used) {
      struct vita_gl_texture *t = &g_ctx->textures[id];

      memset(t, 0, sizeof(*t));
      t->used = 1;
      t->min_filter = GL_LINEAR;
      t->mag_filter = GL_LINEAR;
      t->wrap_s = GL_REPEAT;
      t->wrap_t = GL_REPEAT;
      textures[count++] = id;
    }
  }
}

VITA_GL_EXPORT void glDeleteTextures(GLsizei n, const GLuint *textures) {
  GLsizei i;

  if (!g_ctx || !textures)
    return;
  for (i = 0; i < n; i++) {
    GLuint id = textures[i];

    if (id > 0U && id < VITA_GL_MAX_TEXTURES && g_ctx->textures[id].used) {
      uint32_t fi;

      if (tex_is_queued_in_scene(g_ctx, g_ctx->textures[id].bo.handle))
        vita_gl_flush_preserving_state(g_ctx, 1);
      for (fi = 1U; fi < VITA_GL_MAX_FBOS; fi++) {
        if (!g_ctx->fbos[fi].used)
          continue;
        if (g_ctx->fbos[fi].color_tex == id)
          g_ctx->fbos[fi].color_tex = 0U;
        if (g_ctx->fbos[fi].depth_tex == id)
          g_ctx->fbos[fi].depth_tex = 0U;
        if (g_ctx->fbos[fi].stencil_tex == id)
          g_ctx->fbos[fi].stencil_tex = 0U;
        if (g_ctx->fbos[fi].depth_stencil_tex == id)
          g_ctx->fbos[fi].depth_stencil_tex = 0U;
      }
      tex_release_bo(g_ctx->drm_fd, &g_ctx->textures[id]);
      free(g_ctx->textures[id].raw_plane);
      memset(&g_ctx->textures[id], 0, sizeof(g_ctx->textures[id]));
    }
  }
}

VITA_GL_EXPORT GLboolean glIsTexture(GLuint texture) {
  return (g_ctx && texture > 0U && texture < VITA_GL_MAX_TEXTURES &&
          g_ctx->textures[texture].used)
             ? GL_TRUE
             : GL_FALSE;
}

VITA_GL_EXPORT void glActiveTexture(GLenum texture) {
  if (!g_ctx)
    return;
  if (texture >= GL_TEXTURE0 && texture < GL_TEXTURE0 + VITA_GL_MAX_TEX_UNITS)
    g_ctx->active_tex_unit = texture - GL_TEXTURE0;
}

VITA_GL_EXPORT void glBindTexture(GLenum target, GLuint texture) {
  if (!g_ctx ||
      (target != GL_TEXTURE_2D && target != GL_TEXTURE_EXTERNAL_OES) ||
      texture >= VITA_GL_MAX_TEXTURES)
    return;
  if (texture > 0U && !g_ctx->textures[texture].used) {
    g_ctx->textures[texture].used = 1;
    g_ctx->textures[texture].min_filter = GL_LINEAR;
    g_ctx->textures[texture].mag_filter = GL_LINEAR;
    g_ctx->textures[texture].wrap_s = GL_REPEAT;
    g_ctx->textures[texture].wrap_t = GL_REPEAT;
  }
  g_ctx->bound_tex[g_ctx->active_tex_unit] = texture;
}

static size_t src_row_pitch(const struct vita_gl_context *ctx, uint32_t w,
                            size_t bpp_bytes) {
  uint32_t row_px =
      (ctx->unpack_row_length > 0) ? (uint32_t)ctx->unpack_row_length : w;
  size_t raw = (size_t)row_px * bpp_bytes;
  size_t a = (size_t)ctx->unpack_align;

  return (raw + a - 1U) & ~(a - 1U);
}

static void upload_tex_region(struct vita_gl_context *ctx,
                              struct vita_gl_texture *t, uint32_t xoff,
                              uint32_t yoff, uint32_t w, uint32_t h,
                              GLenum format, GLenum type, const void *pixels) {
  const uint8_t *src = (const uint8_t *)pixels;
  uint32_t y, x;

  if (!src || !t->bo.map)
    return;

  /*
   * Fast cached planar storage for GL_LUMINANCE / GL_ALPHA / GL_RG:
   * Multi-plane YUV420P / NV12 shaders read raw_plane directly and never
   * touch t->bo.map, so defer RGBA CDRAM expansion until a single-sampler
   * draw actually binds this texture.
   */
  if ((format == GL_LUMINANCE || format == GL_RED_EXT || format == GL_ALPHA) &&
      type == GL_UNSIGNED_BYTE) {
    size_t need = (size_t)t->width * t->height;
    size_t spitch = src_row_pitch(ctx, w, 1U);

    if (t->raw_plane_bytes < need) {
      free(t->raw_plane);
      t->raw_plane = malloc(need);
      t->raw_plane_bytes = t->raw_plane ? need : 0U;
    }
    if (t->raw_plane) {
      for (y = 0; y < h; y++) {
        memcpy(t->raw_plane + (size_t)(yoff + y) * t->width + xoff,
               src + (size_t)y * spitch, w);
      }
      t->gl_fmt = format;
      t->bo_dirty = 1;
      t->gen++;
      return;
    }
  } else if ((format == GL_LUMINANCE_ALPHA || format == GL_RG_EXT) &&
             type == GL_UNSIGNED_BYTE) {
    size_t need = (size_t)t->width * t->height * 2U;
    size_t spitch = src_row_pitch(ctx, w, 2U);

    if (t->raw_plane_bytes < need) {
      free(t->raw_plane);
      t->raw_plane = malloc(need);
      t->raw_plane_bytes = t->raw_plane ? need : 0U;
    }
    if (t->raw_plane) {
      for (y = 0; y < h; y++) {
        memcpy(t->raw_plane + ((size_t)(yoff + y) * t->width + xoff) * 2U,
               src + (size_t)y * spitch, (size_t)w * 2U);
      }
      t->gl_fmt = format;
      t->bo_dirty = 1;
      t->gen++;
      return;
    }
  }
  t->bo_dirty = 0;

  if (t->hw_fmt == VITA_PTLA_FMT_RGB565 && type == GL_UNSIGNED_SHORT_5_6_5) {
    size_t spitch = src_row_pitch(ctx, w, 2U);

    for (y = 0; y < h; y++) {
      uint8_t *dst =
          (uint8_t *)t->bo.map + (size_t)(yoff + y) * t->stride + xoff * 2U;
      memcpy(dst, src + (size_t)y * spitch, (size_t)w * 2U);
    }
  } else if ((format == GL_RGBA || format == GL_BGRA_EXT) &&
             (type == GL_UNSIGNED_BYTE ||
              type == GL_UNSIGNED_INT_8_8_8_8_REV)) {
    size_t spitch = src_row_pitch(ctx, w, 4U);
    int swap_rb =
        ((format == GL_BGRA_EXT) != (t->hw_fmt == VITA_PTLA_FMT_ARGB8888));

    for (y = 0; y < h; y++) {
      const uint8_t *srow = src + (size_t)y * spitch;
      uint8_t *drow =
          (uint8_t *)t->bo.map + (size_t)(yoff + y) * t->stride + xoff * 4U;

      if (!swap_rb) {
        memcpy(drow, srow, (size_t)w * 4U);
      } else {
        for (x = 0; x < w; x++) {
          drow[x * 4U + 0U] = srow[x * 4U + 2U];
          drow[x * 4U + 1U] = srow[x * 4U + 1U];
          drow[x * 4U + 2U] = srow[x * 4U + 0U];
          drow[x * 4U + 3U] = srow[x * 4U + 3U];
        }
      }
    }
  } else if ((format == GL_RGBA || format == GL_BGRA_EXT) &&
             type == GL_UNSIGNED_INT_8_8_8_8) {
    size_t spitch = src_row_pitch(ctx, w, 4U);
    int swap_rb =
        ((format == GL_BGRA_EXT) != (t->hw_fmt == VITA_PTLA_FMT_ARGB8888));

    for (y = 0; y < h; y++) {
      const uint32_t *srow = (const uint32_t *)(src + (size_t)y * spitch);
      uint8_t *drow =
          (uint8_t *)t->bo.map + (size_t)(yoff + y) * t->stride + xoff * 4U;

      for (x = 0; x < w; x++) {
        uint32_t p = srow[x];
        uint8_t c0 = (uint8_t)(p >> 24);
        uint8_t c1 = (uint8_t)(p >> 16);
        uint8_t c2 = (uint8_t)(p >> 8);
        uint8_t c3 = (uint8_t)(p & 0xFFU);

        drow[x * 4U + 0U] = swap_rb ? c2 : c0;
        drow[x * 4U + 1U] = c1;
        drow[x * 4U + 2U] = swap_rb ? c0 : c2;
        drow[x * 4U + 3U] = c3;
      }
    }
  } else if ((format == GL_RGBA || format == GL_BGRA_EXT) &&
             type == GL_UNSIGNED_SHORT_1_5_5_5_REV) {
    size_t spitch = src_row_pitch(ctx, w, 2U);
    int swap_rb =
        ((format == GL_BGRA_EXT) != (t->hw_fmt == VITA_PTLA_FMT_ARGB8888));

    for (y = 0; y < h; y++) {
      const uint16_t *srow = (const uint16_t *)(src + (size_t)y * spitch);
      uint8_t *drow =
          (uint8_t *)t->bo.map + (size_t)(yoff + y) * t->stride + xoff * 4U;

      for (x = 0; x < w; x++) {
        uint16_t p = srow[x];
        uint8_t c0 = (uint8_t)((((p >> 0) & 0x1FU) * 255U) / 31U);
        uint8_t c1 = (uint8_t)((((p >> 5) & 0x1FU) * 255U) / 31U);
        uint8_t c2 = (uint8_t)((((p >> 10) & 0x1FU) * 255U) / 31U);
        uint8_t c3 = (p & 0x8000U) ? 255U : 0U;

        drow[x * 4U + 0U] = swap_rb ? c2 : c0;
        drow[x * 4U + 1U] = c1;
        drow[x * 4U + 2U] = swap_rb ? c0 : c2;
        drow[x * 4U + 3U] = c3;
      }
    }
  } else if ((format == GL_RGBA || format == GL_BGRA_EXT) &&
             type == GL_UNSIGNED_SHORT_4_4_4_4_REV) {
    size_t spitch = src_row_pitch(ctx, w, 2U);
    int swap_rb =
        ((format == GL_BGRA_EXT) != (t->hw_fmt == VITA_PTLA_FMT_ARGB8888));

    for (y = 0; y < h; y++) {
      const uint16_t *srow = (const uint16_t *)(src + (size_t)y * spitch);
      uint8_t *drow =
          (uint8_t *)t->bo.map + (size_t)(yoff + y) * t->stride + xoff * 4U;

      for (x = 0; x < w; x++) {
        uint16_t p = srow[x];
        uint8_t c0 = (uint8_t)(((p >> 0) & 0xFU) * 17U);
        uint8_t c1 = (uint8_t)(((p >> 4) & 0xFU) * 17U);
        uint8_t c2 = (uint8_t)(((p >> 8) & 0xFU) * 17U);
        uint8_t c3 = (uint8_t)(((p >> 12) & 0xFU) * 17U);

        drow[x * 4U + 0U] = swap_rb ? c2 : c0;
        drow[x * 4U + 1U] = c1;
        drow[x * 4U + 2U] = swap_rb ? c0 : c2;
        drow[x * 4U + 3U] = c3;
      }
    }
  } else if (format == GL_RGB && type == GL_UNSIGNED_BYTE) {
    size_t spitch = src_row_pitch(ctx, w, 3U);

    for (y = 0; y < h; y++) {
      const uint8_t *srow = src + (size_t)y * spitch;
      uint8_t *drow =
          (uint8_t *)t->bo.map + (size_t)(yoff + y) * t->stride + xoff * 4U;

      for (x = 0; x < w; x++) {
        drow[x * 4U + 0U] = srow[x * 3U + 0U];
        drow[x * 4U + 1U] = srow[x * 3U + 1U];
        drow[x * 4U + 2U] = srow[x * 3U + 2U];
        drow[x * 4U + 3U] = 255U;
      }
    }
  } else if ((format == GL_LUMINANCE || format == GL_RED_EXT) &&
             type == GL_UNSIGNED_BYTE) {
    size_t spitch = src_row_pitch(ctx, w, 1U);

    for (y = 0; y < h; y++) {
      const uint8_t *srow = src + (size_t)y * spitch;
      uint8_t *drow =
          (uint8_t *)t->bo.map + (size_t)(yoff + y) * t->stride + xoff * 4U;

      for (x = 0; x < w; x++) {
        uint8_t l = srow[x];

        drow[x * 4U + 0U] = l;
        drow[x * 4U + 1U] = l;
        drow[x * 4U + 2U] = l;
        drow[x * 4U + 3U] = 255U;
      }
    }
  } else if (format == GL_ALPHA && type == GL_UNSIGNED_BYTE) {
    size_t spitch = src_row_pitch(ctx, w, 1U);

    for (y = 0; y < h; y++) {
      const uint8_t *srow = src + (size_t)y * spitch;
      uint8_t *drow =
          (uint8_t *)t->bo.map + (size_t)(yoff + y) * t->stride + xoff * 4U;

      for (x = 0; x < w; x++) {
        drow[x * 4U + 0U] = 255U;
        drow[x * 4U + 1U] = 255U;
        drow[x * 4U + 2U] = 255U;
        drow[x * 4U + 3U] = srow[x];
      }
    }
  } else if ((format == GL_LUMINANCE_ALPHA || format == GL_RG_EXT) &&
             type == GL_UNSIGNED_BYTE) {
    size_t spitch = src_row_pitch(ctx, w, 2U);

    for (y = 0; y < h; y++) {
      const uint8_t *srow = src + (size_t)y * spitch;
      uint8_t *drow =
          (uint8_t *)t->bo.map + (size_t)(yoff + y) * t->stride + xoff * 4U;

      for (x = 0; x < w; x++) {
        uint8_t l = srow[x * 2U + 0U];
        uint8_t a = srow[x * 2U + 1U];

        drow[x * 4U + 0U] = l;
        drow[x * 4U + 1U] = l;
        drow[x * 4U + 2U] = l;
        drow[x * 4U + 3U] = a;
      }
    }
  } else if (format == GL_RGBA && type == GL_UNSIGNED_SHORT_4_4_4_4) {
    size_t spitch = src_row_pitch(ctx, w, 2U);

    for (y = 0; y < h; y++) {
      const uint16_t *srow = (const uint16_t *)(src + (size_t)y * spitch);
      uint8_t *drow =
          (uint8_t *)t->bo.map + (size_t)(yoff + y) * t->stride + xoff * 4U;

      for (x = 0; x < w; x++) {
        uint16_t p = srow[x];

        drow[x * 4U + 0U] = (uint8_t)(((p >> 12) & 0xFU) * 17U);
        drow[x * 4U + 1U] = (uint8_t)(((p >> 8) & 0xFU) * 17U);
        drow[x * 4U + 2U] = (uint8_t)(((p >> 4) & 0xFU) * 17U);
        drow[x * 4U + 3U] = (uint8_t)((p & 0xFU) * 17U);
      }
    }
  } else if (format == GL_RGBA && type == GL_UNSIGNED_SHORT_5_5_5_1) {
    size_t spitch = src_row_pitch(ctx, w, 2U);

    for (y = 0; y < h; y++) {
      const uint16_t *srow = (const uint16_t *)(src + (size_t)y * spitch);
      uint8_t *drow =
          (uint8_t *)t->bo.map + (size_t)(yoff + y) * t->stride + xoff * 4U;

      for (x = 0; x < w; x++) {
        uint16_t p = srow[x];

        drow[x * 4U + 0U] = (uint8_t)((((p >> 11) & 0x1FU) * 255U) / 31U);
        drow[x * 4U + 1U] = (uint8_t)((((p >> 6) & 0x1FU) * 255U) / 31U);
        drow[x * 4U + 2U] = (uint8_t)((((p >> 1) & 0x1FU) * 255U) / 31U);
        drow[x * 4U + 3U] = (p & 1U) ? 255U : 0U;
      }
    }
  }
  t->gen++;
}

VITA_GL_EXPORT void glTexImage2D(GLenum target, GLint level,
                                 GLint internalformat, GLsizei width,
                                 GLsizei height, GLint border, GLenum format,
                                 GLenum type, const GLvoid *pixels) {
  GLuint tid;
  struct vita_gl_texture *t;
  uint32_t hw_fmt, bpp, stride;

  (void)internalformat;
  (void)border;
  if (!g_ctx || target != GL_TEXTURE_2D || level < 0 || width <= 0 ||
      height <= 0)
    return;
  tid = g_ctx->bound_tex[g_ctx->active_tex_unit];
  if (tid >= VITA_GL_MAX_TEXTURES)
    return;
  t = &g_ctx->textures[tid];
  if (level > 0) {
    t->has_mipmaps = 1;
    return;
  }

  if (tex_is_queued_in_scene(g_ctx, t->bo.handle))
    vita_gl_flush_preserving_state(g_ctx, 1);

  if (type == GL_UNSIGNED_SHORT_5_6_5) {
    hw_fmt = VITA_PTLA_FMT_RGB565;
    bpp = 2U;
  } else if (format == GL_BGRA_EXT) {
    hw_fmt = VITA_PTLA_FMT_ARGB8888;
    bpp = 4U;
  } else {
    hw_fmt = VITA_TEX_FMT_ABGR8888;
    bpp = 4U;
  }
  /* 64B stride alignment so every texture can also serve as an FBO render
   * target */
  stride = ((uint32_t)width * bpp + 63U) & ~63U;

  if (!t->bo.handle || t->external_bo || t->width != (uint32_t)width ||
      t->height != (uint32_t)height || t->hw_fmt != hw_fmt) {
    tex_release_bo(g_ctx->drm_fd, t);
    if (tex_bo_alloc(g_ctx->drm_fd, (uint64_t)stride * (uint32_t)height, 4096U,
                     &t->bo) < 0)
      return;
    t->width = (uint32_t)width;
    t->height = (uint32_t)height;
    t->stride = stride;
    t->hw_fmt = hw_fmt;
  }
  t->gl_fmt = format;
  t->bo_dirty = 0;
  if (t->generate_mipmap)
    t->has_mipmaps = 1;
  t->gen++;
  if (pixels)
    upload_tex_region(g_ctx, t, 0U, 0U, (uint32_t)width, (uint32_t)height,
                      format, type, pixels);
}

VITA_GL_EXPORT void glTexSubImage2D(GLenum target, GLint level, GLint xoffset,
                                    GLint yoffset, GLsizei width,
                                    GLsizei height, GLenum format, GLenum type,
                                    const GLvoid *pixels) {
  GLuint tid;
  struct vita_gl_texture *t;

  if (!g_ctx || target != GL_TEXTURE_2D || level < 0 || !pixels ||
      xoffset < 0 || yoffset < 0 || width <= 0 || height <= 0)
    return;
  tid = g_ctx->bound_tex[g_ctx->active_tex_unit];
  if (tid >= VITA_GL_MAX_TEXTURES)
    return;
  t = &g_ctx->textures[tid];
  if (level > 0) {
    t->has_mipmaps = 1;
    return;
  }
  if (!t->bo.handle || (uint32_t)(xoffset + width) > t->width ||
      (uint32_t)(yoffset + height) > t->height)
    return;
  if (tex_is_queued_in_scene(g_ctx, t->bo.handle))
    vita_gl_flush_preserving_state(g_ctx, 1);
  if (t->generate_mipmap)
    t->has_mipmaps = 1;
  upload_tex_region(g_ctx, t, (uint32_t)xoffset, (uint32_t)yoffset,
                    (uint32_t)width, (uint32_t)height, format, type, pixels);
}

VITA_GL_EXPORT void glCompressedTexImage2D(GLenum target, GLint level,
                                           GLenum internalformat, GLsizei width,
                                           GLsizei height, GLint border,
                                           GLsizei imageSize,
                                           const GLvoid *data) {
  (void)target;
  (void)level;
  (void)internalformat;
  (void)width;
  (void)height;
  (void)border;
  (void)imageSize;
  (void)data;
  if (g_ctx)
    g_ctx->last_error = GL_INVALID_ENUM;
}

VITA_GL_EXPORT void glCompressedTexSubImage2D(GLenum target, GLint level,
                                              GLint xoffset, GLint yoffset,
                                              GLsizei width, GLsizei height,
                                              GLenum format, GLsizei imageSize,
                                              const GLvoid *data) {
  (void)target;
  (void)level;
  (void)xoffset;
  (void)yoffset;
  (void)width;
  (void)height;
  (void)format;
  (void)imageSize;
  (void)data;
  if (g_ctx)
    g_ctx->last_error = GL_INVALID_ENUM;
}

VITA_GL_EXPORT void glReadPixels(GLint x, GLint y, GLsizei width,
                                 GLsizei height, GLenum format, GLenum type,
                                 GLvoid *pixels);

VITA_GL_EXPORT void glCopyTexImage2D(GLenum target, GLint level,
                                     GLenum internalformat, GLint x, GLint y,
                                     GLsizei width, GLsizei height,
                                     GLint border) {
  uint8_t *tmp;

  if (!g_ctx || target != GL_TEXTURE_2D || level != 0 || width <= 0 ||
      height <= 0 || width > 2048 || height > 2048)
    return;
  tmp = malloc((size_t)width * (size_t)height * 4U);
  if (!tmp)
    return;
  glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
  glTexImage2D(target, 0, (GLint)internalformat, width, height, border, GL_RGBA,
               GL_UNSIGNED_BYTE, tmp);
  free(tmp);
}

VITA_GL_EXPORT void glCopyTexSubImage2D(GLenum target, GLint level,
                                        GLint xoffset, GLint yoffset, GLint x,
                                        GLint y, GLsizei width,
                                        GLsizei height) {
  uint8_t *tmp;

  if (!g_ctx || target != GL_TEXTURE_2D || level != 0 || xoffset < 0 ||
      yoffset < 0 || width <= 0 || height <= 0 || width > 2048 ||
      height > 2048)
    return;
  tmp = malloc((size_t)width * (size_t)height * 4U);
  if (!tmp)
    return;
  glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
  glTexSubImage2D(target, 0, xoffset, yoffset, width, height, GL_RGBA,
                  GL_UNSIGNED_BYTE, tmp);
  free(tmp);
}

VITA_GL_EXPORT void glTexParameteri(GLenum target, GLenum pname, GLint param) {
  GLuint tid;
  struct vita_gl_texture *t;

  if (!g_ctx || (target != GL_TEXTURE_2D && target != GL_TEXTURE_EXTERNAL_OES))
    return;
  tid = g_ctx->bound_tex[g_ctx->active_tex_unit];
  if (tid >= VITA_GL_MAX_TEXTURES)
    return;
  t = &g_ctx->textures[tid];
  switch (pname) {
  case GL_TEXTURE_MIN_FILTER:
    t->min_filter = (GLenum)param;
    break;
  case GL_TEXTURE_MAG_FILTER:
    t->mag_filter = (GLenum)param;
    break;
  case GL_TEXTURE_WRAP_S:
    t->wrap_s = (GLenum)param;
    break;
  case GL_TEXTURE_WRAP_T:
    t->wrap_t = (GLenum)param;
    break;
  case GL_GENERATE_MIPMAP:
    t->generate_mipmap = param ? 1 : 0;
    if (t->generate_mipmap && t->width > 0U && t->height > 0U)
      t->has_mipmaps = 1;
    break;
  default:
    break;
  }
}

VITA_GL_EXPORT void glTexParameterf(GLenum target, GLenum pname,
                                    GLfloat param) {
  glTexParameteri(target, pname, (GLint)param);
}

VITA_GL_EXPORT void glTexParameteriv(GLenum target, GLenum pname,
                                     const GLint *params) {
  if (params)
    glTexParameteri(target, pname, params[0]);
}

VITA_GL_EXPORT void glTexParameterfv(GLenum target, GLenum pname,
                                     const GLfloat *params) {
  if (params)
    glTexParameteri(target, pname, (GLint)params[0]);
}

VITA_GL_EXPORT void glGetTexParameteriv(GLenum target, GLenum pname,
                                        GLint *params) {
  GLuint tid;

  if (!g_ctx || !params ||
      (target != GL_TEXTURE_2D && target != GL_TEXTURE_EXTERNAL_OES))
    return;
  tid = g_ctx->bound_tex[g_ctx->active_tex_unit];
  if (tid >= VITA_GL_MAX_TEXTURES)
    return;
  switch (pname) {
  case GL_TEXTURE_MIN_FILTER:
    *params = (GLint)g_ctx->textures[tid].min_filter;
    break;
  case GL_TEXTURE_MAG_FILTER:
    *params = (GLint)g_ctx->textures[tid].mag_filter;
    break;
  case GL_TEXTURE_WRAP_S:
    *params = (GLint)g_ctx->textures[tid].wrap_s;
    break;
  case GL_TEXTURE_WRAP_T:
    *params = (GLint)g_ctx->textures[tid].wrap_t;
    break;
  case GL_GENERATE_MIPMAP:
    *params = g_ctx->textures[tid].generate_mipmap ? 1 : 0;
    break;
  }
}

VITA_GL_EXPORT void glGetTexParameterfv(GLenum target, GLenum pname,
                                        GLfloat *params) {
  GLint iv = 0;

  if (!params)
    return;
  glGetTexParameteriv(target, pname, &iv);
  *params = (GLfloat)iv;
}

VITA_GL_EXPORT void glGenerateMipmap(GLenum target) {
  GLuint tid;
  struct vita_gl_texture *t;

  if (!g_ctx || target != GL_TEXTURE_2D)
    return;
  tid = g_ctx->bound_tex[g_ctx->active_tex_unit];
  if (tid >= VITA_GL_MAX_TEXTURES)
    return;
  t = &g_ctx->textures[tid];
  if (!t->used || t->width == 0U || t->height == 0U)
    return;
  t->has_mipmaps = 1;
}

/* Shaders & Programs */
VITA_GL_EXPORT GLuint glCreateShader(GLenum type) {
  GLuint id;

  if (!g_ctx)
    return 0U;
  for (id = 1; id < VITA_GL_MAX_SHADERS; id++) {
    if (!g_ctx->shaders[id].used) {
      memset(&g_ctx->shaders[id], 0, sizeof(g_ctx->shaders[id]));
      g_ctx->shaders[id].used = 1;
      g_ctx->shaders[id].type = type;
      return id;
    }
  }
  return 0U;
}

VITA_GL_EXPORT void glDeleteShader(GLuint shader) {
  if (!g_ctx || shader == 0U || shader >= VITA_GL_MAX_SHADERS)
    return;
  free(g_ctx->shaders[shader].source);
  memset(&g_ctx->shaders[shader], 0, sizeof(g_ctx->shaders[shader]));
}

VITA_GL_EXPORT GLboolean glIsShader(GLuint shader) {
  return (g_ctx && shader > 0U && shader < VITA_GL_MAX_SHADERS &&
          g_ctx->shaders[shader].used)
             ? GL_TRUE
             : GL_FALSE;
}

VITA_GL_EXPORT void glShaderSource(GLuint shader, GLsizei count,
                                   const GLchar *const *string,
                                   const GLint *length) {
  size_t total = 0, pos = 0;
  GLsizei i;
  char *buf;

  if (!g_ctx || shader == 0U || shader >= VITA_GL_MAX_SHADERS ||
      !g_ctx->shaders[shader].used || !string || count <= 0)
    return;

  for (i = 0; i < count; i++) {
    if (!string[i])
      continue;
    total += (length && length[i] >= 0) ? (size_t)length[i] : strlen(string[i]);
  }
  buf = malloc(total + 1U);
  if (!buf)
    return;
  for (i = 0; i < count; i++) {
    size_t len;

    if (!string[i])
      continue;
    len = (length && length[i] >= 0) ? (size_t)length[i] : strlen(string[i]);
    memcpy(buf + pos, string[i], len);
    pos += len;
  }
  buf[pos] = '\0';
  free(g_ctx->shaders[shader].source);
  g_ctx->shaders[shader].source = buf;
}

VITA_GL_EXPORT void glCompileShader(GLuint shader) {
  if (!g_ctx || shader == 0U || shader >= VITA_GL_MAX_SHADERS ||
      !g_ctx->shaders[shader].used)
    return;
  g_ctx->shaders[shader].compiled = 1;
}

VITA_GL_EXPORT void glGetShaderiv(GLuint shader, GLenum pname, GLint *params) {
  if (!g_ctx || !params || shader == 0U || shader >= VITA_GL_MAX_SHADERS)
    return;
  switch (pname) {
  case GL_COMPILE_STATUS:
    *params = g_ctx->shaders[shader].compiled ? GL_TRUE : GL_FALSE;
    break;
  case GL_INFO_LOG_LENGTH:
    *params = 0;
    break;
  default:
    *params = 0;
    break;
  }
}

VITA_GL_EXPORT void glGetShaderInfoLog(GLuint shader, GLsizei bufSize,
                                       GLsizei *length, GLchar *infoLog) {
  (void)shader;
  if (length)
    *length = 0;
  if (infoLog && bufSize > 0)
    infoLog[0] = '\0';
}

VITA_GL_EXPORT void glGetShaderSource(GLuint shader, GLsizei bufSize,
                                      GLsizei *length, GLchar *source) {
  const char *src = "";
  size_t slen = 0;

  if (g_ctx && shader > 0U && shader < VITA_GL_MAX_SHADERS &&
      g_ctx->shaders[shader].used && g_ctx->shaders[shader].source) {
    src = g_ctx->shaders[shader].source;
    slen = strlen(src);
  }
  if (source && bufSize > 0) {
    size_t copy_len = slen < (size_t)(bufSize - 1) ? slen : (size_t)(bufSize - 1);
    if (copy_len > 0)
      memcpy(source, src, copy_len);
    source[copy_len] = '\0';
    if (length)
      *length = (GLsizei)copy_len;
  } else if (length) {
    *length = 0;
  }
}

VITA_GL_EXPORT void glReleaseShaderCompiler(void) {}
VITA_GL_EXPORT void glShaderBinary(GLsizei n, const GLuint *s, GLenum f,
                                   const GLvoid *b, GLsizei l) {
  (void)n;
  (void)s;
  (void)f;
  (void)b;
  (void)l;
}
VITA_GL_EXPORT void glGetShaderPrecisionFormat(GLenum st, GLenum pt,
                                               GLint *range, GLint *precision) {
  (void)st;
  (void)pt;
  if (range) {
    range[0] = 127;
    range[1] = 127;
  }
  if (precision)
    *precision = 23;
}

VITA_GL_EXPORT GLuint glCreateProgram(void) {
  GLuint id;

  if (!g_ctx)
    return 0U;
  for (id = 1; id < VITA_GL_MAX_PROGRAMS; id++) {
    if (!g_ctx->programs[id].used) {
      memset(&g_ctx->programs[id], 0, sizeof(g_ctx->programs[id]));
      g_ctx->programs[id].used = 1;
      return id;
    }
  }
  return 0U;
}

VITA_GL_EXPORT void glDeleteProgram(GLuint program) {
  if (!g_ctx || program == 0U || program >= VITA_GL_MAX_PROGRAMS)
    return;
  if (g_ctx->cur_program == program)
    g_ctx->cur_program = 0U;
  memset(&g_ctx->programs[program], 0, sizeof(g_ctx->programs[program]));
}

VITA_GL_EXPORT GLboolean glIsProgram(GLuint program) {
  return (g_ctx && program > 0U && program < VITA_GL_MAX_PROGRAMS &&
          g_ctx->programs[program].used)
             ? GL_TRUE
             : GL_FALSE;
}

VITA_GL_EXPORT void glAttachShader(GLuint program, GLuint shader) {
  if (!g_ctx || program == 0U || program >= VITA_GL_MAX_PROGRAMS ||
      shader == 0U || shader >= VITA_GL_MAX_SHADERS)
    return;
  if (g_ctx->shaders[shader].type == GL_VERTEX_SHADER)
    g_ctx->programs[program].vs_id = shader;
  else
    g_ctx->programs[program].fs_id = shader;
}

VITA_GL_EXPORT void glDetachShader(GLuint program, GLuint shader) {
  (void)program;
  (void)shader;
}

VITA_GL_EXPORT void glGetAttachedShaders(GLuint program, GLsizei maxCount,
                                         GLsizei *count, GLuint *shaders) {
  GLsizei n = 0;

  if (g_ctx && program > 0U && program < VITA_GL_MAX_PROGRAMS &&
      g_ctx->programs[program].used && maxCount > 0 && shaders) {
    if (g_ctx->programs[program].vs_id && n < maxCount)
      shaders[n++] = g_ctx->programs[program].vs_id;
    if (g_ctx->programs[program].fs_id && n < maxCount)
      shaders[n++] = g_ctx->programs[program].fs_id;
  }
  if (count)
    *count = n;
}

VITA_GL_EXPORT void glBindAttribLocation(GLuint program, GLuint index,
                                         const GLchar *name) {
  struct vita_gl_program *p;
  int i;

  if (!g_ctx || !name || program == 0U || program >= VITA_GL_MAX_PROGRAMS ||
      index >= VITA_GL_MAX_ATTRIBS)
    return;
  p = &g_ctx->programs[program];
  for (i = 0; i < p->num_bound_attribs; i++) {
    if (strcmp(p->bound_attribs[i].name, name) == 0) {
      p->bound_attribs[i].location = (int)index;
      return;
    }
  }
  if (p->num_bound_attribs < VITA_GL_MAX_ATTRIBS) {
    i = p->num_bound_attribs++;
    snprintf(p->bound_attribs[i].name, sizeof(p->bound_attribs[i].name), "%s",
             name);
    p->bound_attribs[i].location = (int)index;
  }
}

VITA_GL_EXPORT void glLinkProgram(GLuint program) {
  struct vita_gl_program *p;
  const char *vs = NULL, *fs = NULL;
  uint32_t used_locs = 0U;
  int i, j;

  if (!g_ctx || program == 0U || program >= VITA_GL_MAX_PROGRAMS ||
      !g_ctx->programs[program].used)
    return;
  p = &g_ctx->programs[program];
  p->num_attribs = 0;
  p->num_uniforms = 0;
  if (p->vs_id > 0U && p->vs_id < VITA_GL_MAX_SHADERS)
    vs = g_ctx->shaders[p->vs_id].source;
  if (p->fs_id > 0U && p->fs_id < VITA_GL_MAX_SHADERS)
    fs = g_ctx->shaders[p->fs_id].source;

  parse_glsl_decls(p, vs, 1);
  parse_glsl_decls(p, fs, 0);

  /* Apply pre-link glBindAttribLocation bindings only to declared attribs */
  for (i = 0; i < p->num_attribs; i++) {
    for (j = 0; j < p->num_bound_attribs; j++) {
      if (strcmp(p->attribs[i].name, p->bound_attribs[j].name) == 0) {
        int loc = p->bound_attribs[j].location;

        p->attribs[i].location = loc;
        used_locs |= (1U << loc);
        break;
      }
    }
  }
  for (i = 0; i < p->num_attribs; i++) {
    if (p->attribs[i].location < 0) {
      for (j = 0; j < VITA_GL_MAX_ATTRIBS; j++) {
        if (!(used_locs & (1U << j))) {
          p->attribs[i].location = j;
          used_locs |= (1U << j);
          break;
        }
      }
    }
  }

  classify_program_semantics(p, vs ? vs : "", fs ? fs : "");
  memset(&p->compiled_fs, 0, sizeof(p->compiled_fs));
  if (fs && p->yuv_mode == VITA_YUV_NONE) {
    const char *unames[VITA_GL_MAX_UNIFORMS];
    uint32_t utypes[VITA_GL_MAX_UNIFORMS];

    for (i = 0; i < p->num_uniforms; i++) {
      unames[i] = p->uniforms[i].name;
      utypes[i] = p->uniforms[i].type;
    }
    vita_glsl_compile_frag(fs, unames, utypes, p->num_uniforms,
                           &p->compiled_fs);
  }
  p->linked = 1;
}

VITA_GL_EXPORT void glValidateProgram(GLuint program) { (void)program; }

VITA_GL_EXPORT void glUseProgram(GLuint program) {
  if (g_ctx && program < VITA_GL_MAX_PROGRAMS)
    g_ctx->cur_program = program;
}

VITA_GL_EXPORT void glGetProgramiv(GLuint program, GLenum pname,
                                   GLint *params) {
  struct vita_gl_program *p;

  if (!g_ctx || !params || program == 0U || program >= VITA_GL_MAX_PROGRAMS)
    return;
  p = &g_ctx->programs[program];
  switch (pname) {
  case GL_LINK_STATUS:
  case GL_VALIDATE_STATUS:
    *params = p->linked ? GL_TRUE : GL_FALSE;
    break;
  case GL_INFO_LOG_LENGTH:
    *params = 0;
    break;
  case GL_ACTIVE_ATTRIBUTES:
    *params = p->num_attribs;
    break;
  case GL_ACTIVE_ATTRIBUTE_MAX_LENGTH:
    *params = 64;
    break;
  case GL_ACTIVE_UNIFORMS:
    *params = p->num_uniforms;
    break;
  case GL_ACTIVE_UNIFORM_MAX_LENGTH:
    *params = 64;
    break;
  default:
    *params = 0;
    break;
  }
}

VITA_GL_EXPORT void glGetProgramInfoLog(GLuint program, GLsizei bufSize,
                                        GLsizei *length, GLchar *infoLog) {
  (void)program;
  if (length)
    *length = 0;
  if (infoLog && bufSize > 0)
    infoLog[0] = '\0';
}

VITA_GL_EXPORT void glGetActiveAttrib(GLuint program, GLuint index,
                                      GLsizei bufSize, GLsizei *length,
                                      GLint *size, GLenum *type, GLchar *name) {
  struct vita_gl_program *p;

  if (!g_ctx || program == 0U || program >= VITA_GL_MAX_PROGRAMS)
    return;
  p = &g_ctx->programs[program];
  if ((int)index >= p->num_attribs)
    return;
  if (size)
    *size = p->attribs[index].size;
  if (type)
    *type = p->attribs[index].type;
  if (name && bufSize > 0) {
    strncpy(name, p->attribs[index].name, (size_t)(bufSize - 1));
    name[bufSize - 1] = '\0';
    if (length)
      *length = (GLsizei)strlen(name);
  }
}

VITA_GL_EXPORT void glGetActiveUniform(GLuint program, GLuint index,
                                       GLsizei bufSize, GLsizei *length,
                                       GLint *size, GLenum *type,
                                       GLchar *name) {
  struct vita_gl_program *p;

  if (!g_ctx || program == 0U || program >= VITA_GL_MAX_PROGRAMS)
    return;
  p = &g_ctx->programs[program];
  if ((int)index >= p->num_uniforms)
    return;
  if (size)
    *size = p->uniforms[index].size;
  if (type)
    *type = p->uniforms[index].type;
  if (name && bufSize > 0) {
    strncpy(name, p->uniforms[index].name, (size_t)(bufSize - 1));
    name[bufSize - 1] = '\0';
    if (length)
      *length = (GLsizei)strlen(name);
  }
}

VITA_GL_EXPORT GLint glGetAttribLocation(GLuint program, const GLchar *name) {
  struct vita_gl_program *p;
  int i;

  if (!g_ctx || !name || program == 0U || program >= VITA_GL_MAX_PROGRAMS)
    return -1;
  p = &g_ctx->programs[program];
  for (i = 0; i < p->num_attribs; i++) {
    if (strcmp(p->attribs[i].name, name) == 0)
      return p->attribs[i].location;
  }
  return -1;
}

VITA_GL_EXPORT GLint glGetUniformLocation(GLuint program, const GLchar *name) {
  struct vita_gl_program *p;
  char base[64] = {0};
  const char *br;
  int i;

  if (!g_ctx || !name || program == 0U || program >= VITA_GL_MAX_PROGRAMS)
    return -1;
  p = &g_ctx->programs[program];
  br = strchr(name, '[');
  if (br) {
    size_t blen = (size_t)(br - name);

    if (blen > 63U)
      blen = 63U;
    memcpy(base, name, blen);
  } else {
    strncpy(base, name, 63);
  }

  for (i = 0; i < p->num_uniforms; i++) {
    if (strcmp(p->uniforms[i].name, base) == 0)
      return i;
  }
  /* Dynamically register undeclared uniform so apps never fail lookup */
  if (p->num_uniforms < VITA_GL_MAX_UNIFORMS) {
    i = p->num_uniforms++;
    snprintf(p->uniforms[i].name, sizeof(p->uniforms[i].name), "%s", base);
    p->uniforms[i].location = i;
    p->uniforms[i].type = GL_FLOAT_VEC4;
    p->uniforms[i].size = 1;
    p->uniforms[i].fval[3] = 1.0f;
    return i;
  }
  return -1;
}

static struct vita_gl_var *cur_uni(GLint loc) {
  struct vita_gl_program *p;

  if (!g_ctx || loc < 0 || g_ctx->cur_program == 0U ||
      g_ctx->cur_program >= VITA_GL_MAX_PROGRAMS)
    return NULL;
  p = &g_ctx->programs[g_ctx->cur_program];
  if (loc >= p->num_uniforms)
    return NULL;
  return &p->uniforms[loc];
}

VITA_GL_EXPORT void glUniform1f(GLint l, GLfloat x) {
  struct vita_gl_var *u = cur_uni(l);

  if (u)
    u->fval[0] = x;
}

VITA_GL_EXPORT void glUniform2f(GLint l, GLfloat x, GLfloat y) {
  struct vita_gl_var *u = cur_uni(l);

  if (u) {
    u->fval[0] = x;
    u->fval[1] = y;
  }
}

VITA_GL_EXPORT void glUniform3f(GLint l, GLfloat x, GLfloat y, GLfloat z) {
  struct vita_gl_var *u = cur_uni(l);

  if (u) {
    u->fval[0] = x;
    u->fval[1] = y;
    u->fval[2] = z;
  }
}

VITA_GL_EXPORT void glUniform4f(GLint l, GLfloat x, GLfloat y, GLfloat z,
                                GLfloat w) {
  struct vita_gl_var *u = cur_uni(l);

  if (u) {
    u->fval[0] = x;
    u->fval[1] = y;
    u->fval[2] = z;
    u->fval[3] = w;
  }
}

VITA_GL_EXPORT void glUniform1i(GLint l, GLint x) {
  struct vita_gl_var *u = cur_uni(l);

  if (u) {
    u->ival[0] = x;
    u->fval[0] = (float)x;
  }
}

VITA_GL_EXPORT void glUniform2i(GLint l, GLint x, GLint y) {
  struct vita_gl_var *u = cur_uni(l);

  if (u) {
    u->ival[0] = x;
    u->ival[1] = y;
  }
}

VITA_GL_EXPORT void glUniform3i(GLint l, GLint x, GLint y, GLint z) {
  struct vita_gl_var *u = cur_uni(l);

  if (u) {
    u->ival[0] = x;
    u->ival[1] = y;
    u->ival[2] = z;
  }
}

VITA_GL_EXPORT void glUniform4i(GLint l, GLint x, GLint y, GLint z, GLint w) {
  struct vita_gl_var *u = cur_uni(l);

  if (u) {
    u->ival[0] = x;
    u->ival[1] = y;
    u->ival[2] = z;
    u->ival[3] = w;
  }
}

VITA_GL_EXPORT void glUniform1fv(GLint l, GLsizei c, const GLfloat *v) {
  if (c > 0 && v)
    glUniform1f(l, v[0]);
}

VITA_GL_EXPORT void glUniform2fv(GLint l, GLsizei c, const GLfloat *v) {
  if (c > 0 && v)
    glUniform2f(l, v[0], v[1]);
}

VITA_GL_EXPORT void glUniform3fv(GLint l, GLsizei c, const GLfloat *v) {
  if (c > 0 && v)
    glUniform3f(l, v[0], v[1], v[2]);
}

VITA_GL_EXPORT void glUniform4fv(GLint l, GLsizei c, const GLfloat *v) {
  if (c > 0 && v)
    glUniform4f(l, v[0], v[1], v[2], v[3]);
}

VITA_GL_EXPORT void glUniform1iv(GLint l, GLsizei c, const GLint *v) {
  struct vita_gl_program *p;
  GLsizei i;

  if (!g_ctx || !v || c <= 0 || l < 0 || g_ctx->cur_program == 0U)
    return;
  p = &g_ctx->programs[g_ctx->cur_program];
  for (i = 0; i < c && (l + i) < p->num_uniforms; i++)
    p->uniforms[l + i].ival[0] = v[i];
}

VITA_GL_EXPORT void glUniform2iv(GLint l, GLsizei c, const GLint *v) {
  if (c > 0 && v)
    glUniform2i(l, v[0], v[1]);
}

VITA_GL_EXPORT void glUniform3iv(GLint l, GLsizei c, const GLint *v) {
  if (c > 0 && v)
    glUniform3i(l, v[0], v[1], v[2]);
}

VITA_GL_EXPORT void glUniform4iv(GLint l, GLsizei c, const GLint *v) {
  if (c > 0 && v)
    glUniform4i(l, v[0], v[1], v[2], v[3]);
}

/* Convert OpenGL column-major matrices into internal row-major 4x4 */
VITA_GL_EXPORT void glUniformMatrix2fv(GLint l, GLsizei count,
                                       GLboolean transpose,
                                       const GLfloat *value) {
  struct vita_gl_var *u = cur_uni(l);

  if (!u || count <= 0 || !value)
    return;
  mat4_set_identity(u->fval);
  if (!transpose) {
    u->fval[0] = value[0];
    u->fval[1] = value[2];
    u->fval[4] = value[1];
    u->fval[5] = value[3];
  } else {
    u->fval[0] = value[0];
    u->fval[1] = value[1];
    u->fval[4] = value[2];
    u->fval[5] = value[3];
  }
}

VITA_GL_EXPORT void glUniformMatrix3fv(GLint l, GLsizei count,
                                       GLboolean transpose,
                                       const GLfloat *value) {
  struct vita_gl_var *u = cur_uni(l);
  int r, c;

  if (!u || count <= 0 || !value)
    return;
  mat4_set_identity(u->fval);
  for (r = 0; r < 3; r++)
    for (c = 0; c < 3; c++)
      u->fval[r * 4 + c] = transpose ? value[r * 3 + c] : value[c * 3 + r];
}

VITA_GL_EXPORT void glUniformMatrix4fv(GLint l, GLsizei count,
                                       GLboolean transpose,
                                       const GLfloat *value) {
  struct vita_gl_var *u = cur_uni(l);
  int r, c;

  if (!u || count <= 0 || !value)
    return;
  if (transpose) {
    memcpy(u->fval, value, 16 * sizeof(float));
  } else {
    for (r = 0; r < 4; r++)
      for (c = 0; c < 4; c++)
        u->fval[r * 4 + c] = value[c * 4 + r];
  }
}

VITA_GL_EXPORT void glGetUniformfv(GLuint program, GLint location,
                                   GLfloat *params) {
  if (!g_ctx || !params || program == 0U || program >= VITA_GL_MAX_PROGRAMS ||
      location < 0 || location >= g_ctx->programs[program].num_uniforms)
    return;
  memcpy(params, g_ctx->programs[program].uniforms[location].fval,
         4 * sizeof(float));
}

VITA_GL_EXPORT void glGetUniformiv(GLuint program, GLint location,
                                   GLint *params) {
  if (!g_ctx || !params || program == 0U || program >= VITA_GL_MAX_PROGRAMS ||
      location < 0 || location >= g_ctx->programs[program].num_uniforms)
    return;
  params[0] = g_ctx->programs[program].uniforms[location].ival[0];
}

/* Vertex Attributes & Draw Calls */
VITA_GL_EXPORT void glEnableVertexAttribArray(GLuint index) {
  if (g_ctx && index < VITA_GL_MAX_ATTRIBS)
    g_ctx->vattr[index].enabled = 1;
}

VITA_GL_EXPORT void glDisableVertexAttribArray(GLuint index) {
  if (g_ctx && index < VITA_GL_MAX_ATTRIBS)
    g_ctx->vattr[index].enabled = 0;
}

VITA_GL_EXPORT void glVertexAttribPointer(GLuint index, GLint size, GLenum type,
                                          GLboolean normalized, GLsizei stride,
                                          const GLvoid *pointer) {
  struct vita_gl_attrib_state *a;

  if (!g_ctx || index >= VITA_GL_MAX_ATTRIBS)
    return;
  a = &g_ctx->vattr[index];
  a->size = size;
  a->type = type;
  a->normalized = normalized;
  a->stride = stride;
  a->ptr = pointer;
  a->vbo = g_ctx->array_buf;
}

VITA_GL_EXPORT void glVertexAttrib1f(GLuint i, GLfloat x) {
  if (g_ctx && i < VITA_GL_MAX_ATTRIBS) {
    g_ctx->vattr[i].cur[0] = x;
    g_ctx->vattr[i].cur[1] = 0.0f;
    g_ctx->vattr[i].cur[2] = 0.0f;
    g_ctx->vattr[i].cur[3] = 1.0f;
  }
}

VITA_GL_EXPORT void glVertexAttrib2f(GLuint i, GLfloat x, GLfloat y) {
  if (g_ctx && i < VITA_GL_MAX_ATTRIBS) {
    g_ctx->vattr[i].cur[0] = x;
    g_ctx->vattr[i].cur[1] = y;
    g_ctx->vattr[i].cur[2] = 0.0f;
    g_ctx->vattr[i].cur[3] = 1.0f;
  }
}

VITA_GL_EXPORT void glVertexAttrib3f(GLuint i, GLfloat x, GLfloat y,
                                     GLfloat z) {
  if (g_ctx && i < VITA_GL_MAX_ATTRIBS) {
    g_ctx->vattr[i].cur[0] = x;
    g_ctx->vattr[i].cur[1] = y;
    g_ctx->vattr[i].cur[2] = z;
    g_ctx->vattr[i].cur[3] = 1.0f;
  }
}

VITA_GL_EXPORT void glVertexAttrib4f(GLuint i, GLfloat x, GLfloat y, GLfloat z,
                                     GLfloat w) {
  if (g_ctx && i < VITA_GL_MAX_ATTRIBS) {
    g_ctx->vattr[i].cur[0] = x;
    g_ctx->vattr[i].cur[1] = y;
    g_ctx->vattr[i].cur[2] = z;
    g_ctx->vattr[i].cur[3] = w;
  }
}

VITA_GL_EXPORT void glVertexAttrib1fv(GLuint i, const GLfloat *v) {
  if (v)
    glVertexAttrib1f(i, v[0]);
}

VITA_GL_EXPORT void glVertexAttrib2fv(GLuint i, const GLfloat *v) {
  if (v)
    glVertexAttrib2f(i, v[0], v[1]);
}

VITA_GL_EXPORT void glVertexAttrib3fv(GLuint i, const GLfloat *v) {
  if (v)
    glVertexAttrib3f(i, v[0], v[1], v[2]);
}

VITA_GL_EXPORT void glVertexAttrib4fv(GLuint i, const GLfloat *v) {
  if (v)
    glVertexAttrib4f(i, v[0], v[1], v[2], v[3]);
}

VITA_GL_EXPORT void glGetVertexAttribfv(GLuint i, GLenum pname,
                                        GLfloat *params) {
  (void)pname;
  if (g_ctx && params && i < VITA_GL_MAX_ATTRIBS)
    memcpy(params, g_ctx->vattr[i].cur, 4 * sizeof(float));
}

VITA_GL_EXPORT void glGetVertexAttribiv(GLuint i, GLenum pname, GLint *params) {
  (void)pname;
  if (g_ctx && params && i < VITA_GL_MAX_ATTRIBS)
    *params = g_ctx->vattr[i].enabled;
}

VITA_GL_EXPORT void glGetVertexAttribPointerv(GLuint i, GLenum pname,
                                              GLvoid **pointer) {
  (void)pname;
  if (g_ctx && pointer && i < VITA_GL_MAX_ATTRIBS)
    *pointer = (GLvoid *)g_ctx->vattr[i].ptr;
}

VITA_GL_EXPORT void glDrawArrays(GLenum mode, GLint first, GLsizei count) {
  emit_draw_internal(mode, first, count, 0, 0, NULL);
}

VITA_GL_EXPORT void glDrawElements(GLenum mode, GLsizei count, GLenum type,
                                   const GLvoid *indices) {
  emit_draw_internal(mode, 0, count, 1, type, indices);
}

/* Framebuffers & Renderbuffers */
VITA_GL_EXPORT void glGenFramebuffers(GLsizei n, GLuint *framebuffers) {
  GLsizei c = 0;
  GLuint id;

  if (!g_ctx || !framebuffers || n <= 0)
    return;
  for (id = 1; id < VITA_GL_MAX_FBOS && c < n; id++) {
    if (!g_ctx->fbos[id].used) {
      memset(&g_ctx->fbos[id], 0, sizeof(g_ctx->fbos[id]));
      g_ctx->fbos[id].used = 1;
      framebuffers[c++] = id;
    }
  }
}

VITA_GL_EXPORT void glDeleteFramebuffers(GLsizei n,
                                         const GLuint *framebuffers) {
  GLsizei i;

  if (!g_ctx || !framebuffers)
    return;
  for (i = 0; i < n; i++) {
    GLuint id = framebuffers[i];

    if (id > 0U && id < VITA_GL_MAX_FBOS) {
      if (g_ctx->bound_fbo == id) {
        vita_gl_ctx_flush(g_ctx);
        g_ctx->bound_fbo = 0U;
      }
      if (g_ctx->read_fbo == id)
        g_ctx->read_fbo = 0U;
      memset(&g_ctx->fbos[id], 0, sizeof(g_ctx->fbos[id]));
    }
  }
}

VITA_GL_EXPORT GLboolean glIsFramebuffer(GLuint fb) {
  return (g_ctx && fb > 0U && fb < VITA_GL_MAX_FBOS && g_ctx->fbos[fb].used)
             ? GL_TRUE
             : GL_FALSE;
}

VITA_GL_EXPORT void glBindFramebuffer(GLenum target, GLuint framebuffer) {
  if (!g_ctx || framebuffer >= VITA_GL_MAX_FBOS)
    return;
  if (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER) {
    if (g_ctx->bound_fbo != framebuffer) {
      vita_gl_ctx_flush(g_ctx);
      g_ctx->bound_fbo = framebuffer;
    }
  }
  if (target == GL_FRAMEBUFFER || target == GL_READ_FRAMEBUFFER)
    g_ctx->read_fbo = framebuffer;
}

static GLuint fbo_for_target(GLenum target) {
  if (!g_ctx)
    return 0U;
  if (target == GL_READ_FRAMEBUFFER)
    return g_ctx->read_fbo;
  if (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER)
    return g_ctx->bound_fbo;
  return 0U;
}

VITA_GL_EXPORT void glFramebufferTexture2D(GLenum target, GLenum attachment,
                                           GLenum textarget, GLuint texture,
                                           GLint level) {
  GLuint fbo_id;
  struct vita_gl_fbo *f;

  (void)textarget;
  (void)level;
  if (!g_ctx)
    return;
  fbo_id = fbo_for_target(target);
  if (fbo_id == 0U || fbo_id >= VITA_GL_MAX_FBOS || !g_ctx->fbos[fbo_id].used)
    return;
  f = &g_ctx->fbos[fbo_id];
  if (fbo_id == g_ctx->bound_fbo)
    vita_gl_ctx_flush(g_ctx);

  if (texture > 0U && texture < VITA_GL_MAX_TEXTURES &&
      g_ctx->textures[texture].used && g_ctx->textures[texture].bo.handle &&
      g_ctx->textures[texture].bo.sgx_va >= 0x60000000U) {
    struct vita_gl_texture *t = &g_ctx->textures[texture];
    struct vita_cdram_bo new_bo;
    uint64_t bytes = (uint64_t)t->stride * t->height;

    if (cdram_bo_alloc(g_ctx->drm_fd, bytes, 4096U, &new_bo) == 0) {
      if (t->bo.map && new_bo.map)
        memcpy(new_bo.map, t->bo.map, (size_t)bytes);
      cdram_bo_free(g_ctx->drm_fd, &t->bo);
      t->bo = new_bo;
    }
  }

  if (attachment == GL_COLOR_ATTACHMENT0) {
    f->color_tex = texture;
    if (texture)
      f->color_rbo = 0U;
  } else if (attachment == GL_DEPTH_ATTACHMENT) {
    f->depth_tex = texture;
    if (texture)
      f->depth_rbo = 0U;
  } else if (attachment == GL_STENCIL_ATTACHMENT) {
    f->stencil_tex = texture;
    if (texture)
      f->stencil_rbo = 0U;
  } else if (attachment == GL_DEPTH_STENCIL_ATTACHMENT) {
    f->depth_stencil_tex = texture;
    if (texture)
      f->depth_stencil_rbo = 0U;
  }
}

static int fbo_attach_dims(const struct vita_gl_context *ctx, GLuint tex,
                           GLuint rbo, uint32_t *w, uint32_t *h) {
  if (tex > 0U) {
    if (tex >= VITA_GL_MAX_TEXTURES || !ctx->textures[tex].used ||
        ctx->textures[tex].width == 0U || ctx->textures[tex].height == 0U)
      return -1;
    *w = ctx->textures[tex].width;
    *h = ctx->textures[tex].height;
    return 1;
  }
  if (rbo > 0U) {
    if (rbo >= VITA_GL_MAX_RBOS || !ctx->rbos[rbo].used ||
        ctx->rbos[rbo].width == 0U || ctx->rbos[rbo].height == 0U)
      return -1;
    *w = ctx->rbos[rbo].width;
    *h = ctx->rbos[rbo].height;
    return 1;
  }
  return 0;
}

VITA_GL_EXPORT GLenum glCheckFramebufferStatus(GLenum target) {
  GLuint fbo_id;
  const struct vita_gl_fbo *f;
  uint32_t ref_w = 0U, ref_h = 0U, aw = 0U, ah = 0U;
  int has_any = 0, st;

  if (!g_ctx)
    return GL_FRAMEBUFFER_UNSUPPORTED;
  if (target != GL_FRAMEBUFFER && target != GL_DRAW_FRAMEBUFFER &&
      target != GL_READ_FRAMEBUFFER)
    return GL_FRAMEBUFFER_UNSUPPORTED;
  fbo_id = fbo_for_target(target);
  if (fbo_id == 0U)
    return GL_FRAMEBUFFER_COMPLETE;
  if (fbo_id >= VITA_GL_MAX_FBOS || !g_ctx->fbos[fbo_id].used)
    return GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT;

  f = &g_ctx->fbos[fbo_id];
  st = fbo_attach_dims(g_ctx, f->color_tex, f->color_rbo, &aw, &ah);
  if (st < 0)
    return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
  if (st > 0) {
    ref_w = aw;
    ref_h = ah;
    has_any = 1;
  }

  st = fbo_attach_dims(g_ctx, f->depth_tex, f->depth_rbo, &aw, &ah);
  if (st < 0)
    return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
  if (st > 0) {
    if (has_any && (aw != ref_w || ah != ref_h))
      return GL_FRAMEBUFFER_INCOMPLETE_DIMENSIONS;
    ref_w = aw;
    ref_h = ah;
    has_any = 1;
  }

  st = fbo_attach_dims(g_ctx, f->stencil_tex, f->stencil_rbo, &aw, &ah);
  if (st < 0)
    return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
  if (st > 0) {
    if (has_any && (aw != ref_w || ah != ref_h))
      return GL_FRAMEBUFFER_INCOMPLETE_DIMENSIONS;
    ref_w = aw;
    ref_h = ah;
    has_any = 1;
  }

  st = fbo_attach_dims(g_ctx, f->depth_stencil_tex, f->depth_stencil_rbo, &aw,
                       &ah);
  if (st < 0)
    return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
  if (st > 0) {
    if (has_any && (aw != ref_w || ah != ref_h))
      return GL_FRAMEBUFFER_INCOMPLETE_DIMENSIONS;
    has_any = 1;
  }

  return has_any ? GL_FRAMEBUFFER_COMPLETE
                 : GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT;
}

VITA_GL_EXPORT void glGenRenderbuffers(GLsizei n, GLuint *renderbuffers) {
  GLsizei c = 0;
  GLuint id;

  if (!g_ctx || !renderbuffers || n <= 0)
    return;
  for (id = 1; id < VITA_GL_MAX_RBOS && c < n; id++) {
    if (!g_ctx->rbos[id].used) {
      memset(&g_ctx->rbos[id], 0, sizeof(g_ctx->rbos[id]));
      g_ctx->rbos[id].used = 1;
      renderbuffers[c++] = id;
    }
  }
}

VITA_GL_EXPORT void glDeleteRenderbuffers(GLsizei n,
                                          const GLuint *renderbuffers) {
  GLsizei i;

  if (!g_ctx || !renderbuffers)
    return;
  for (i = 0; i < n; i++) {
    GLuint id = renderbuffers[i];

    if (id > 0U && id < VITA_GL_MAX_RBOS) {
      uint32_t fi;

      if (g_ctx->rbos[id].bo.handle &&
          tex_is_queued_in_scene(g_ctx, g_ctx->rbos[id].bo.handle))
        vita_gl_flush_preserving_state(g_ctx, 1);
      for (fi = 1U; fi < VITA_GL_MAX_FBOS; fi++) {
        if (!g_ctx->fbos[fi].used)
          continue;
        if (g_ctx->fbos[fi].color_rbo == id)
          g_ctx->fbos[fi].color_rbo = 0U;
        if (g_ctx->fbos[fi].depth_rbo == id)
          g_ctx->fbos[fi].depth_rbo = 0U;
        if (g_ctx->fbos[fi].stencil_rbo == id)
          g_ctx->fbos[fi].stencil_rbo = 0U;
        if (g_ctx->fbos[fi].depth_stencil_rbo == id)
          g_ctx->fbos[fi].depth_stencil_rbo = 0U;
      }
      if (g_ctx->bound_rbo == id)
        g_ctx->bound_rbo = 0U;
      cdram_bo_free(g_ctx->drm_fd, &g_ctx->rbos[id].bo);
      memset(&g_ctx->rbos[id], 0, sizeof(g_ctx->rbos[id]));
    }
  }
}

VITA_GL_EXPORT GLboolean glIsRenderbuffer(GLuint rb) {
  return (g_ctx && rb > 0U && rb < VITA_GL_MAX_RBOS && g_ctx->rbos[rb].used)
             ? GL_TRUE
             : GL_FALSE;
}

VITA_GL_EXPORT void glBindRenderbuffer(GLenum target, GLuint renderbuffer) {
  if (g_ctx && target == GL_RENDERBUFFER && renderbuffer < VITA_GL_MAX_RBOS)
    g_ctx->bound_rbo = renderbuffer;
}

VITA_GL_EXPORT void glRenderbufferStorage(GLenum target, GLenum internalformat,
                                          GLsizei width, GLsizei height) {
  struct vita_gl_rbo *r;
  int is_color;

  if (!g_ctx || target != GL_RENDERBUFFER || g_ctx->bound_rbo == 0U ||
      width <= 0 || height <= 0)
    return;
  r = &g_ctx->rbos[g_ctx->bound_rbo];
  if (r->bo.handle && tex_is_queued_in_scene(g_ctx, r->bo.handle))
    vita_gl_flush_preserving_state(g_ctx, 1);
  cdram_bo_free(g_ctx->drm_fd, &r->bo);

  r->format = internalformat;
  r->width = (uint32_t)width;
  r->height = (uint32_t)height;

  is_color = (internalformat == GL_RGBA || internalformat == GL_RGB ||
              internalformat == GL_RGBA4 || internalformat == GL_RGB5_A1 ||
              internalformat == GL_RGB565 || internalformat == GL_RGBA8_OES ||
              internalformat == GL_RGB8_OES);
  r->is_color = is_color;
  if (is_color) {
    uint32_t bpp = (internalformat == GL_RGB565) ? 2U : 4U;

    r->hw_fmt = (internalformat == GL_RGB565) ? VITA_PTLA_FMT_RGB565
                                              : VITA_PTLA_FMT_ARGB8888;
    r->stride = ((uint32_t)width * bpp + 63U) & ~63U;
    cdram_bo_alloc(g_ctx->drm_fd, (uint64_t)r->stride * (uint32_t)height, 4096U,
                   &r->bo);
  } else {
    r->hw_fmt = 0U;
    r->stride = 0U;
  }
}

VITA_GL_EXPORT void glFramebufferRenderbuffer(GLenum target, GLenum attachment,
                                              GLenum rbtarget,
                                              GLuint renderbuffer) {
  GLuint fbo_id;
  struct vita_gl_fbo *f;

  (void)rbtarget;
  if (!g_ctx)
    return;
  fbo_id = fbo_for_target(target);
  if (fbo_id == 0U || fbo_id >= VITA_GL_MAX_FBOS || !g_ctx->fbos[fbo_id].used)
    return;
  f = &g_ctx->fbos[fbo_id];
  if (fbo_id == g_ctx->bound_fbo)
    vita_gl_ctx_flush(g_ctx);

  if (attachment == GL_COLOR_ATTACHMENT0) {
    f->color_rbo = renderbuffer;
    if (renderbuffer)
      f->color_tex = 0U;
  } else if (attachment == GL_DEPTH_ATTACHMENT) {
    f->depth_rbo = renderbuffer;
    if (renderbuffer)
      f->depth_tex = 0U;
  } else if (attachment == GL_STENCIL_ATTACHMENT) {
    f->stencil_rbo = renderbuffer;
    if (renderbuffer)
      f->stencil_tex = 0U;
  } else if (attachment == GL_DEPTH_STENCIL_ATTACHMENT) {
    f->depth_stencil_rbo = renderbuffer;
    if (renderbuffer)
      f->depth_stencil_tex = 0U;
  }
}

VITA_GL_EXPORT void glGetFramebufferAttachmentParameteriv(GLenum t, GLenum a,
                                                          GLenum p,
                                                          GLint *params) {
  GLuint fbo_id, tex = 0U, rbo = 0U;
  const struct vita_gl_fbo *f;

  if (!g_ctx || !params)
    return;
  fbo_id = fbo_for_target(t);
  if (fbo_id == 0U || fbo_id >= VITA_GL_MAX_FBOS || !g_ctx->fbos[fbo_id].used) {
    *params = 0;
    return;
  }
  f = &g_ctx->fbos[fbo_id];
  if (a == GL_COLOR_ATTACHMENT0) {
    tex = f->color_tex;
    rbo = f->color_rbo;
  } else if (a == GL_DEPTH_ATTACHMENT) {
    tex = f->depth_tex;
    rbo = f->depth_rbo;
  } else if (a == GL_STENCIL_ATTACHMENT) {
    tex = f->stencil_tex;
    rbo = f->stencil_rbo;
  } else if (a == GL_DEPTH_STENCIL_ATTACHMENT) {
    tex = f->depth_stencil_tex;
    rbo = f->depth_stencil_rbo;
  }

  if (p == GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE) {
    *params = tex ? GL_TEXTURE : (rbo ? GL_RENDERBUFFER : 0);
  } else if (p == GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME) {
    *params = tex ? (GLint)tex : (GLint)rbo;
  } else if (p == GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL ||
             p == GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_CUBE_MAP_FACE) {
    *params = 0;
  } else {
    *params = 0;
  }
}

VITA_GL_EXPORT void glBlitFramebuffer(GLint srcX0, GLint srcY0, GLint srcX1,
                                      GLint srcY1, GLint dstX0, GLint dstY0,
                                      GLint dstX1, GLint dstY1, GLbitfield mask,
                                      GLenum filter) {
  uint32_t sh = 0U, sstride = 0U, sfmt = 0U, sw = 0U, smap_h = 0U;
  uint32_t dh = 0U, dstride = 0U, dfmt = 0U, dw = 0U, dmap_h = 0U;
  void *smap = NULL, *dmap = NULL;
  int sis_fbo = 0, dis_fbo = 0;
  GLuint saved_fbo;
  int sx, sy, dx, dy, cw, ch, y, x;

  (void)filter;
  if (!g_ctx || !(mask & GL_COLOR_BUFFER_BIT))
    return;
  vita_gl_ctx_flush(g_ctx);

  saved_fbo = g_ctx->bound_fbo;
  g_ctx->bound_fbo = g_ctx->read_fbo;
  active_render_target(g_ctx, &sh, &sstride, &sfmt, &sw, &smap_h, &smap,
                       &sis_fbo);
  g_ctx->bound_fbo = saved_fbo;
  active_render_target(g_ctx, &dh, &dstride, &dfmt, &dw, &dmap_h, &dmap,
                       &dis_fbo);
  if (!smap || !dmap || sw == 0U || smap_h == 0U || dw == 0U || dmap_h == 0U)
    return;

  sx = (srcX0 < srcX1) ? srcX0 : srcX1;
  sy = (srcY0 < srcY1) ? srcY0 : srcY1;
  dx = (dstX0 < dstX1) ? dstX0 : dstX1;
  dy = (dstY0 < dstY1) ? dstY0 : dstY1;
  cw = (srcX1 > srcX0) ? (srcX1 - srcX0) : (srcX0 - srcX1);
  ch = (srcY1 > srcY0) ? (srcY1 - srcY0) : (srcY0 - srcY1);
  if (cw <= 0 || ch <= 0)
    return;
  if (sx < 0)
    sx = 0;
  if (sy < 0)
    sy = 0;
  if (dx < 0)
    dx = 0;
  if (dy < 0)
    dy = 0;
  if (sx + cw > (int)sw)
    cw = (int)sw - sx;
  if (dx + cw > (int)dw)
    cw = (int)dw - dx;
  if (sy + ch > (int)smap_h)
    ch = (int)smap_h - sy;
  if (dy + ch > (int)dmap_h)
    ch = (int)dmap_h - dy;
  if (cw <= 0 || ch <= 0)
    return;

  __sync_synchronize();
  for (y = 0; y < ch; y++) {
    int ry = sis_fbo ? (sy + y) : ((int)smap_h - 1 - (sy + y));
    int wy = dis_fbo ? (dy + y) : ((int)dmap_h - 1 - (dy + y));
    const uint8_t *srow = (const uint8_t *)smap + (size_t)ry * sstride;
    uint8_t *drow = (uint8_t *)dmap + (size_t)wy * dstride;

    for (x = 0; x < cw; x++) {
      uint32_t argb;

      if (sfmt == VITA_PTLA_FMT_RGB565) {
        uint16_t p = ((const uint16_t *)srow)[sx + x];
        uint32_t r = ((p >> 11) & 0x1FU) * 255U / 31U;
        uint32_t g = ((p >> 5) & 0x3FU) * 255U / 63U;
        uint32_t b = (p & 0x1FU) * 255U / 31U;

        argb = 0xFF000000U | (r << 16) | (g << 8) | b;
      } else {
        argb = ((const uint32_t *)srow)[sx + x];
      }

      if (dfmt == VITA_PTLA_FMT_RGB565) {
        uint32_t r = (argb >> 16) & 0xFFU;
        uint32_t g = (argb >> 8) & 0xFFU;
        uint32_t b = argb & 0xFFU;

        ((uint16_t *)drow)[dx + x] =
            (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
      } else {
        ((uint32_t *)drow)[dx + x] = argb;
      }
    }
  }
  __sync_synchronize();
}

VITA_GL_EXPORT void glGetRenderbufferParameteriv(GLenum t, GLenum p,
                                                 GLint *params) {
  if (!g_ctx || !params || t != GL_RENDERBUFFER || g_ctx->bound_rbo == 0U)
    return;
  if (p == GL_RENDERBUFFER_WIDTH)
    *params = (GLint)g_ctx->rbos[g_ctx->bound_rbo].width;
  else if (p == GL_RENDERBUFFER_HEIGHT)
    *params = (GLint)g_ctx->rbos[g_ctx->bound_rbo].height;
  else if (p == GL_RENDERBUFFER_INTERNAL_FORMAT)
    *params = (GLint)g_ctx->rbos[g_ctx->bound_rbo].format;
}

VITA_GL_EXPORT void glReadPixels(GLint x, GLint y, GLsizei width,
                                 GLsizei height, GLenum format, GLenum type,
                                 GLvoid *pixels) {
  uint32_t rt_handle = 0, rt_stride = 0, rt_fmt = 0, rt_w = 0, rt_h = 0;
  void *rt_map = NULL;
  int is_fbo = 0, row, col;
  uint8_t *dst = (uint8_t *)pixels;

  (void)type;
  if (!g_ctx || !pixels || width <= 0 || height <= 0)
    return;

  vita_gl_ctx_flush(g_ctx);
  active_render_target(g_ctx, &rt_handle, &rt_stride, &rt_fmt, &rt_w, &rt_h,
                       &rt_map, &is_fbo);
  if (!rt_map)
    return;

  for (row = 0; row < height; row++) {
    int sy = (int)rt_h - 1 - (y + row);
    uint8_t *drow = dst + (size_t)row * (size_t)width * 4U;

    if (sy < 0 || sy >= (int)rt_h) {
      memset(drow, 0, (size_t)width * 4U);
      continue;
    }
    const uint32_t *srow =
        (const uint32_t *)((const uint8_t *)rt_map + (size_t)sy * rt_stride);
    for (col = 0; col < width; col++) {
      int sx = x + col;
      uint32_t p = (sx >= 0 && sx < (int)rt_w) ? srow[sx] : 0U;

      /* PBE writes ARGB8888 (B=p[7:0], G=p[15:8], R=p[23:16], A=p[31:24]) */
      if (format == GL_BGRA_EXT) {
        memcpy(drow + (size_t)col * 4U, &p, 4U);
      } else {
        drow[col * 4 + 0] = (uint8_t)((p >> 16) & 0xFFU);
        drow[col * 4 + 1] = (uint8_t)((p >> 8) & 0xFFU);
        drow[col * 4 + 2] = (uint8_t)(p & 0xFFU);
        drow[col * 4 + 3] = (uint8_t)((p >> 24) & 0xFFU);
      }
    }
  }

  /* If an FBO texture was rendered as ARGB8888, update its hw_fmt so TCU
   * samples R,G,B,A */
  if (is_fbo && g_ctx->bound_fbo > 0U) {
    GLuint tid = g_ctx->fbos[g_ctx->bound_fbo].color_tex;

    if (tid > 0U && tid < VITA_GL_MAX_TEXTURES)
      g_ctx->textures[tid].hw_fmt = VITA_PTLA_FMT_ARGB8888;
  }
}

VITA_GL_EXPORT void glEGLImageTargetTexture2DOES(uint32_t target, void *image) {
  struct vita_egl_image *img = (struct vita_egl_image *)image;
  GLuint tid;
  struct vita_gl_texture *t;

  if (!g_ctx || (target != GL_TEXTURE_2D && target != GL_TEXTURE_EXTERNAL_OES))
    return;
  if (!img || img->magic != VITA_EGL_IMAGE_MAGIC || !img->gem_handle ||
      img->width == 0U || img->height == 0U)
    return;
  tid = g_ctx->bound_tex[g_ctx->active_tex_unit];
  if (tid >= VITA_GL_MAX_TEXTURES)
    return;
  t = &g_ctx->textures[tid];
  if (tex_is_queued_in_scene(g_ctx, t->bo.handle))
    vita_gl_flush_preserving_state(g_ctx, 1);
  tex_release_bo(g_ctx->drm_fd, t);
  free(t->raw_plane);
  t->raw_plane = NULL;
  t->raw_plane_bytes = 0U;
  t->bo.handle = img->gem_handle;
  t->bo.sgx_va = img->sgx_va;
  t->bo.size = (uint64_t)img->stride * img->height;
  t->bo.map = NULL;
  t->external_bo = 1;
  t->width = img->width;
  t->height = img->height;
  t->stride = img->stride;
  t->hw_fmt = img->hw_fmt ? img->hw_fmt : VITA_PTLA_FMT_ARGB8888;
  t->gl_fmt = GL_BGRA_EXT;
  t->bo_dirty = 0;
  t->gen++;
}

struct vita_gl_proc_entry {
  const char *name;
  void *fn;
};

#define PROC_ENTRY(sym) {#sym, (void *)(uintptr_t)sym}

static const struct vita_gl_proc_entry g_gl_procs[] = {
    PROC_ENTRY(glActiveTexture),
    PROC_ENTRY(glAttachShader),
    PROC_ENTRY(glBindAttribLocation),
    PROC_ENTRY(glBindBuffer),
    PROC_ENTRY(glBindFramebuffer),
    PROC_ENTRY(glBindRenderbuffer),
    PROC_ENTRY(glBlitFramebuffer),
    PROC_ENTRY(glBindTexture),
    PROC_ENTRY(glBlendColor),
    PROC_ENTRY(glBlendEquation),
    PROC_ENTRY(glBlendEquationSeparate),
    PROC_ENTRY(glBlendFunc),
    PROC_ENTRY(glBlendFuncSeparate),
    PROC_ENTRY(glBufferData),
    PROC_ENTRY(glBufferSubData),
    PROC_ENTRY(glCheckFramebufferStatus),
    PROC_ENTRY(glClear),
    PROC_ENTRY(glClearColor),
    PROC_ENTRY(glClearDepthf),
    PROC_ENTRY(glClearStencil),
    PROC_ENTRY(glColorMask),
    PROC_ENTRY(glCompileShader),
    PROC_ENTRY(glCompressedTexImage2D),
    PROC_ENTRY(glCompressedTexSubImage2D),
    PROC_ENTRY(glCopyTexImage2D),
    PROC_ENTRY(glCopyTexSubImage2D),
    PROC_ENTRY(glCreateProgram),
    PROC_ENTRY(glCreateShader),
    PROC_ENTRY(glCullFace),
    PROC_ENTRY(glDeleteBuffers),
    PROC_ENTRY(glDeleteFramebuffers),
    PROC_ENTRY(glDeleteProgram),
    PROC_ENTRY(glDeleteRenderbuffers),
    PROC_ENTRY(glDeleteShader),
    PROC_ENTRY(glDeleteTextures),
    PROC_ENTRY(glDepthFunc),
    PROC_ENTRY(glDepthMask),
    PROC_ENTRY(glDepthRangef),
    PROC_ENTRY(glDetachShader),
    PROC_ENTRY(glDisable),
    PROC_ENTRY(glDisableVertexAttribArray),
    PROC_ENTRY(glDrawArrays),
    PROC_ENTRY(glDrawElements),
    PROC_ENTRY(glEGLImageTargetTexture2DOES),
    PROC_ENTRY(glEnable),
    PROC_ENTRY(glEnableVertexAttribArray),
    PROC_ENTRY(glFinish),
    PROC_ENTRY(glFlush),
    PROC_ENTRY(glFramebufferRenderbuffer),
    PROC_ENTRY(glFramebufferTexture2D),
    PROC_ENTRY(glFrontFace),
    PROC_ENTRY(glGenBuffers),
    PROC_ENTRY(glGenerateMipmap),
    PROC_ENTRY(glGenFramebuffers),
    PROC_ENTRY(glGenRenderbuffers),
    PROC_ENTRY(glGenTextures),
    PROC_ENTRY(glGetActiveAttrib),
    PROC_ENTRY(glGetActiveUniform),
    PROC_ENTRY(glGetAttachedShaders),
    PROC_ENTRY(glGetAttribLocation),
    PROC_ENTRY(glGetBooleanv),
    PROC_ENTRY(glGetBufferParameteriv),
    PROC_ENTRY(glGetError),
    PROC_ENTRY(glGetFloatv),
    PROC_ENTRY(glGetFramebufferAttachmentParameteriv),
    PROC_ENTRY(glGetIntegerv),
    PROC_ENTRY(glGetProgramInfoLog),
    PROC_ENTRY(glGetProgramiv),
    PROC_ENTRY(glGetRenderbufferParameteriv),
    PROC_ENTRY(glGetShaderInfoLog),
    PROC_ENTRY(glGetShaderiv),
    PROC_ENTRY(glGetShaderPrecisionFormat),
    PROC_ENTRY(glGetShaderSource),
    PROC_ENTRY(glGetString),
    PROC_ENTRY(glGetTexParameterfv),
    PROC_ENTRY(glGetTexParameteriv),
    PROC_ENTRY(glGetUniformfv),
    PROC_ENTRY(glGetUniformiv),
    PROC_ENTRY(glGetUniformLocation),
    PROC_ENTRY(glGetVertexAttribfv),
    PROC_ENTRY(glGetVertexAttribiv),
    PROC_ENTRY(glGetVertexAttribPointerv),
    PROC_ENTRY(glHint),
    PROC_ENTRY(glIsBuffer),
    PROC_ENTRY(glIsEnabled),
    PROC_ENTRY(glIsFramebuffer),
    PROC_ENTRY(glIsProgram),
    PROC_ENTRY(glIsRenderbuffer),
    PROC_ENTRY(glIsShader),
    PROC_ENTRY(glIsTexture),
    PROC_ENTRY(glLineWidth),
    PROC_ENTRY(glLinkProgram),
    PROC_ENTRY(glMapBufferOES),
    PROC_ENTRY(glPixelStorei),
    PROC_ENTRY(glPolygonOffset),
    PROC_ENTRY(glReadPixels),
    PROC_ENTRY(glReleaseShaderCompiler),
    PROC_ENTRY(glRenderbufferStorage),
    PROC_ENTRY(glSampleCoverage),
    PROC_ENTRY(glScissor),
    PROC_ENTRY(glShaderBinary),
    PROC_ENTRY(glShaderSource),
    PROC_ENTRY(glStencilFunc),
    PROC_ENTRY(glStencilFuncSeparate),
    PROC_ENTRY(glStencilMask),
    PROC_ENTRY(glStencilMaskSeparate),
    PROC_ENTRY(glStencilOp),
    PROC_ENTRY(glStencilOpSeparate),
    PROC_ENTRY(glTexImage2D),
    PROC_ENTRY(glTexParameterf),
    PROC_ENTRY(glTexParameterfv),
    PROC_ENTRY(glTexParameteri),
    PROC_ENTRY(glTexParameteriv),
    PROC_ENTRY(glTexSubImage2D),
    PROC_ENTRY(glUniform1f),
    PROC_ENTRY(glUniform1fv),
    PROC_ENTRY(glUniform1i),
    PROC_ENTRY(glUniform1iv),
    PROC_ENTRY(glUniform2f),
    PROC_ENTRY(glUniform2fv),
    PROC_ENTRY(glUniform2i),
    PROC_ENTRY(glUniform2iv),
    PROC_ENTRY(glUniform3f),
    PROC_ENTRY(glUniform3fv),
    PROC_ENTRY(glUniform3i),
    PROC_ENTRY(glUniform3iv),
    PROC_ENTRY(glUniform4f),
    PROC_ENTRY(glUniform4fv),
    PROC_ENTRY(glUniform4i),
    PROC_ENTRY(glUniform4iv),
    PROC_ENTRY(glUniformMatrix2fv),
    PROC_ENTRY(glUniformMatrix3fv),
    PROC_ENTRY(glUniformMatrix4fv),
    PROC_ENTRY(glUnmapBufferOES),
    PROC_ENTRY(glUseProgram),
    PROC_ENTRY(glValidateProgram),
    PROC_ENTRY(glVertexAttrib1f),
    PROC_ENTRY(glVertexAttrib1fv),
    PROC_ENTRY(glVertexAttrib2f),
    PROC_ENTRY(glVertexAttrib2fv),
    PROC_ENTRY(glVertexAttrib3f),
    PROC_ENTRY(glVertexAttrib3fv),
    PROC_ENTRY(glVertexAttrib4f),
    PROC_ENTRY(glVertexAttrib4fv),
    PROC_ENTRY(glVertexAttribPointer),
    PROC_ENTRY(glViewport),
};

void *vita_gl_get_proc_address(const char *name) {
  size_t i;

  if (!name)
    return NULL;
  for (i = 0; i < sizeof(g_gl_procs) / sizeof(g_gl_procs[0]); i++) {
    if (strcmp(g_gl_procs[i].name, name) == 0)
      return g_gl_procs[i].fn;
  }
  return NULL;
}

/* Direct internal entry points for libGL.so.1 */
void vita_gles2_enable(uint32_t cap) { glEnable(cap); }
void vita_gles2_disable(uint32_t cap) { glDisable(cap); }
unsigned char vita_gles2_is_enabled(uint32_t cap) { return glIsEnabled(cap); }
const unsigned char *vita_gles2_get_string(uint32_t name) {
  return glGetString(name);
}
void vita_gles2_bind_texture(uint32_t target, uint32_t tex) {
  glBindTexture(target, tex);
}
void vita_gles2_clear(uint32_t mask) { glClear(mask); }
void vita_gles2_viewport(int x, int y, int w, int h) { glViewport(x, y, w, h); }
void vita_gles2_scissor(int x, int y, int w, int h) { glScissor(x, y, w, h); }
void vita_gles2_depth_func(uint32_t func) { glDepthFunc(func); }
void vita_gles2_depth_mask(unsigned char flag) { glDepthMask(flag); }
void vita_gles2_depth_rangef(float n, float f) { glDepthRangef(n, f); }
void vita_gles2_cull_face(uint32_t mode) { glCullFace(mode); }
void vita_gles2_front_face(uint32_t mode) { glFrontFace(mode); }
void vita_gles2_blend_func(uint32_t sfactor, uint32_t dfactor) {
  glBlendFunc(sfactor, dfactor);
}
void vita_gles2_color_mask(unsigned char r, unsigned char g, unsigned char b,
                           unsigned char a) {
  glColorMask(r, g, b, a);
}
void vita_gles2_tex_image_2d(uint32_t target, int level, int internalformat,
                             int width, int height, int border, uint32_t format,
                             uint32_t type, const void *pixels) {
  glTexImage2D(target, level, internalformat, width, height, border, format,
               type, pixels);
}
void vita_gles2_tex_sub_image_2d(uint32_t target, int level, int xoffset,
                                 int yoffset, int width, int height,
                                 uint32_t format, uint32_t type,
                                 const void *pixels) {
  glTexSubImage2D(target, level, xoffset, yoffset, width, height, format, type,
                  pixels);
}
void vita_gles2_tex_parameteri(uint32_t target, uint32_t pname, int param) {
  glTexParameteri(target, pname, param);
}
void vita_gles2_tex_parameterf(uint32_t target, uint32_t pname, float param) {
  glTexParameterf(target, pname, param);
}
void vita_gles2_flush(void) { glFlush(); }
void vita_gles2_finish(void) { glFinish(); }
void vita_gles2_draw_arrays(uint32_t mode, int first, int count) {
  glDrawArrays(mode, first, count);
}
void vita_gles2_draw_elements(uint32_t mode, int count, uint32_t type,
                              const void *indices) {
  glDrawElements(mode, count, type, indices);
}
void vita_gles2_read_pixels(int x, int y, int width, int height,
                            uint32_t format, uint32_t type, void *pixels) {
  glReadPixels(x, y, width, height, format, type, pixels);
}
void vita_gles2_get_tex_image(uint32_t target, int level, uint32_t format,
                              uint32_t type, void *pixels) {
  GLuint tid;
  struct vita_gl_texture *t;
  uint32_t y, x;
  uint32_t dst_bpp, dst_stride;

  if (!g_ctx || !pixels || target != GL_TEXTURE_2D || level > 0)
    return;
  tid = g_ctx->bound_tex[g_ctx->active_tex_unit];
  if (tid >= VITA_GL_MAX_TEXTURES)
    return;
  t = &g_ctx->textures[tid];
  if (!t->used || !t->bo.map || t->width == 0U || t->height == 0U)
    return;
  if (tex_is_queued_in_scene(g_ctx, t->bo.handle))
    vita_gl_flush_preserving_state(g_ctx, 1);
  if (t->bo_dirty)
    sync_raw_plane_to_bo(t);

  if (type == GL_UNSIGNED_SHORT_5_6_5 || type == GL_UNSIGNED_SHORT_4_4_4_4 ||
      type == GL_UNSIGNED_SHORT_5_5_5_1) {
    dst_bpp = 2U;
  } else if (format == GL_RGB || format == GL_BGR_EXT) {
    dst_bpp = 3U;
  } else if (format == GL_ALPHA || format == GL_LUMINANCE) {
    dst_bpp = 1U;
  } else if (format == GL_LUMINANCE_ALPHA) {
    dst_bpp = 2U;
  } else {
    dst_bpp = 4U;
  }
  dst_stride = t->width * dst_bpp;
  if (g_ctx->pack_align > 1) {
    uint32_t a = (uint32_t)g_ctx->pack_align;
    dst_stride = (dst_stride + a - 1U) & ~(a - 1U);
  }

  __sync_synchronize();
  for (y = 0U; y < t->height; y++) {
    const uint8_t *srow = (const uint8_t *)t->bo.map + (size_t)y * t->stride;
    uint8_t *drow = (uint8_t *)pixels + (size_t)y * dst_stride;

    for (x = 0U; x < t->width; x++) {
      uint8_t r = 0U, g = 0U, b = 0U, a = 255U;

      if (t->hw_fmt == VITA_TEX_FMT_ABGR8888) {
        uint32_t p = ((const uint32_t *)srow)[x];

        a = (uint8_t)(p >> 24);
        b = (uint8_t)(p >> 16);
        g = (uint8_t)(p >> 8);
        r = (uint8_t)p;
      } else if (t->hw_fmt == VITA_PTLA_FMT_ARGB8888) {
        uint32_t p = ((const uint32_t *)srow)[x];

        a = (uint8_t)(p >> 24);
        r = (uint8_t)(p >> 16);
        g = (uint8_t)(p >> 8);
        b = (uint8_t)p;
      } else if (t->hw_fmt == VITA_PTLA_FMT_RGB565) {
        uint16_t p = ((const uint16_t *)srow)[x];

        r = (uint8_t)((((p >> 11) & 0x1FU) * 255U) / 31U);
        g = (uint8_t)((((p >> 5) & 0x3FU) * 255U) / 63U);
        b = (uint8_t)(((p & 0x1FU) * 255U) / 31U);
      }

      if (type == GL_UNSIGNED_SHORT_5_6_5) {
        ((uint16_t *)drow)[x] =
            (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
      } else if (type == GL_UNSIGNED_SHORT_4_4_4_4) {
        ((uint16_t *)drow)[x] = (uint16_t)(((r >> 4) << 12) | ((g >> 4) << 8) |
                                           ((b >> 4) << 4) | (a >> 4));
      } else if (type == GL_UNSIGNED_SHORT_5_5_5_1) {
        ((uint16_t *)drow)[x] = (uint16_t)(((r >> 3) << 11) | ((g >> 3) << 6) |
                                           ((b >> 3) << 1) | ((a >= 128U) ? 1U : 0U));
      } else if (format == GL_RGB) {
        drow[x * 3U + 0U] = r;
        drow[x * 3U + 1U] = g;
        drow[x * 3U + 2U] = b;
      } else if (format == GL_BGR_EXT) {
        drow[x * 3U + 0U] = b;
        drow[x * 3U + 1U] = g;
        drow[x * 3U + 2U] = r;
      } else if (format == GL_BGRA_EXT) {
        drow[x * 4U + 0U] = b;
        drow[x * 4U + 1U] = g;
        drow[x * 4U + 2U] = r;
        drow[x * 4U + 3U] = a;
      } else if (format == GL_ALPHA) {
        drow[x] = a;
      } else if (format == GL_LUMINANCE) {
        drow[x] = r;
      } else if (format == GL_LUMINANCE_ALPHA) {
        drow[x * 2U + 0U] = r;
        drow[x * 2U + 1U] = a;
      } else {
        drow[x * 4U + 0U] = r;
        drow[x * 4U + 1U] = g;
        drow[x * 4U + 2U] = b;
        drow[x * 4U + 3U] = a;
      }
    }
  }
}

void vita_gles2_alpha_func(uint32_t func, float ref) {
  if (!g_ctx)
    return;
  g_ctx->alpha_func = func;
  g_ctx->alpha_ref = ref;
}

void vita_gles2_blit_framebuffer(int srcX0, int srcY0, int srcX1, int srcY1,
                                 int dstX0, int dstY0, int dstX1, int dstY1,
                                 uint32_t mask, uint32_t filter) {
  glBlitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1,
                    mask, filter);
}
void vita_gles2_active_texture(uint32_t texture) { glActiveTexture(texture); }
void vita_gles2_gen_buffers(int n, uint32_t *buffers) {
  glGenBuffers(n, buffers);
}
void vita_gles2_delete_buffers(int n, const uint32_t *buffers) {
  glDeleteBuffers(n, buffers);
}
void vita_gles2_bind_buffer(uint32_t target, uint32_t buffer) {
  glBindBuffer(target, buffer);
}
void vita_gles2_buffer_data(uint32_t target, ptrdiff_t size, const void *data,
                            uint32_t usage) {
  glBufferData(target, size, data, usage);
}
void vita_gles2_buffer_sub_data(uint32_t target, ptrdiff_t offset,
                                ptrdiff_t size, const void *data) {
  glBufferSubData(target, offset, size, data);
}
void vita_gles2_get_buffer_parameteriv(uint32_t target, uint32_t pname,
                                       int *params) {
  glGetBufferParameteriv(target, pname, params);
}
unsigned char vita_gles2_is_buffer(uint32_t buffer) {
  return glIsBuffer(buffer);
}
void vita_gles2_get_integerv(uint32_t pname, int *params) {
  glGetIntegerv(pname, params);
}
void vita_gles2_get_floatv(uint32_t pname, float *params) {
  glGetFloatv(pname, params);
}
void vita_gles2_generate_mipmap(uint32_t target) { glGenerateMipmap(target); }
void vita_gles2_copy_tex_image_2d(uint32_t target, int level,
                                  uint32_t internalformat, int x, int y,
                                  int width, int height, int border) {
  glCopyTexImage2D(target, level, internalformat, x, y, width, height, border);
}
void vita_gles2_copy_tex_sub_image_2d(uint32_t target, int level, int xoffset,
                                      int yoffset, int x, int y, int width,
                                      int height) {
  glCopyTexSubImage2D(target, level, xoffset, yoffset, x, y, width, height);
}
void vita_gles2_polygon_offset(float factor, float units) {
  glPolygonOffset(factor, units);
}
void vita_gles2_gen_framebuffers(int n, unsigned int *framebuffers) {
  glGenFramebuffers(n, framebuffers);
}
void vita_gles2_delete_framebuffers(int n, const unsigned int *framebuffers) {
  glDeleteFramebuffers(n, framebuffers);
}
unsigned char vita_gles2_is_framebuffer(unsigned int fb) {
  return glIsFramebuffer(fb);
}
void vita_gles2_bind_framebuffer(uint32_t target, unsigned int framebuffer) {
  glBindFramebuffer(target, framebuffer);
}
void vita_gles2_framebuffer_texture_2d(uint32_t target, uint32_t attachment,
                                       uint32_t textarget, unsigned int texture,
                                       int level) {
  glFramebufferTexture2D(target, attachment, textarget, texture, level);
}
uint32_t vita_gles2_check_framebuffer_status(uint32_t target) {
  return glCheckFramebufferStatus(target);
}
void vita_gles2_gen_renderbuffers(int n, unsigned int *renderbuffers) {
  glGenRenderbuffers(n, renderbuffers);
}
void vita_gles2_delete_renderbuffers(int n, const unsigned int *renderbuffers) {
  glDeleteRenderbuffers(n, renderbuffers);
}
unsigned char vita_gles2_is_renderbuffer(unsigned int rb) {
  return glIsRenderbuffer(rb);
}
void vita_gles2_bind_renderbuffer(uint32_t target, unsigned int renderbuffer) {
  glBindRenderbuffer(target, renderbuffer);
}
void vita_gles2_renderbuffer_storage(uint32_t target, uint32_t internalformat,
                                     int width, int height) {
  glRenderbufferStorage(target, internalformat, width, height);
}
void vita_gles2_framebuffer_renderbuffer(uint32_t target, uint32_t attachment,
                                         uint32_t renderbuffertarget,
                                         unsigned int renderbuffer) {
  glFramebufferRenderbuffer(target, attachment, renderbuffertarget,
                            renderbuffer);
}
