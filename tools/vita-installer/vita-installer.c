/*
 * vita-installer.c
 * Material Design 3 Direct-Framebuffer First-Launch Installer & Session Menu
 * for LinuxOnVita (PlayStation Vita 1000, 2000, and PlayStation TV).
 */

#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../../app/md3_fonts.h"
#include "../../design/md3_tokens.h"

#define SCREEN_W 960
#define SCREEN_H 544

typedef struct {
  int x, y, w, h;
} UiRect;

typedef enum {
  BTN_STYLE_FILLED_PRIMARY = 0,
  BTN_STYLE_FILLED_WARNING,
  BTN_STYLE_TONAL,
  BTN_STYLE_OUTLINED,
  BTN_STYLE_COMPACT_TONAL
} UiBtnStyle;

typedef enum {
  ICON_CHECK = 0,
  ICON_WARNING,
  ICON_ERROR,
  ICON_INFO
} UiIconType;

typedef enum {
  INP_NONE = 0,
  INP_UP,
  INP_DOWN,
  INP_LEFT,
  INP_RIGHT,
  INP_CROSS,
  INP_CIRCLE,
  INP_SQUARE,
  INP_TRIANGLE,
  INP_START,
  INP_SELECT
} UiButton;

/* =========================================================================
 * Framebuffer State & MD3 Drawing Primitives
 * ========================================================================= */
static int g_fb_fd = -1;
static uint8_t *g_fb_mem = NULL;
static long g_fb_map_size = 0;
static struct fb_var_screeninfo g_vinfo;
static struct fb_fix_screeninfo g_finfo;
static uint32_t g_backbuf[SCREEN_W * SCREEN_H];
static int g_tty_fd = -1;

static int fb_init(void) {
  g_fb_fd = open("/dev/fb0", O_RDWR);
  if (g_fb_fd < 0) {
    perror("vita-installer: open /dev/fb0");
    return -1;
  }
  if (ioctl(g_fb_fd, FBIOGET_VSCREENINFO, &g_vinfo) < 0 ||
      ioctl(g_fb_fd, FBIOGET_FSCREENINFO, &g_finfo) < 0) {
    perror("vita-installer: fb ioctl");
    close(g_fb_fd);
    g_fb_fd = -1;
    return -1;
  }
  g_fb_map_size = (long)g_finfo.line_length * (long)g_vinfo.yres_virtual;
  if (g_fb_map_size <= 0) {
    g_fb_map_size = (long)g_finfo.line_length * (long)g_vinfo.yres;
  }
  g_fb_mem = (uint8_t *)mmap(NULL, (size_t)g_fb_map_size, PROT_READ | PROT_WRITE,
                             MAP_SHARED, g_fb_fd, 0);
  if (g_fb_mem == MAP_FAILED) {
    perror("vita-installer: mmap /dev/fb0");
    g_fb_mem = NULL;
    close(g_fb_fd);
    g_fb_fd = -1;
    return -1;
  }

  {
    int fast_abgr = (g_vinfo.bits_per_pixel == 32 && g_vinfo.red.offset == 0 &&
                     g_vinfo.green.offset == 8 && g_vinfo.blue.offset == 16);
    uint32_t r_off = g_vinfo.red.offset;
    uint32_t g_off = g_vinfo.green.offset;
    uint32_t b_off = g_vinfo.blue.offset;
    uint32_t a_off = g_vinfo.transp.length ? g_vinfo.transp.offset : 24u;
    uint32_t p = MD3_DARK_SURFACE;
    uint32_t px = fast_abgr ? (p | 0xFF000000u) :
                  (((p & 0xFFu) << r_off) | (((p >> 8) & 0xFFu) << g_off) |
                   (((p >> 16) & 0xFFu) << b_off) | (0xFFu << a_off));
    for (uint32_t y = 0; y < g_vinfo.yres; y++) {
      uint32_t *dst = (uint32_t *)(g_fb_mem + (size_t)y * g_finfo.line_length);
      for (uint32_t x = 0; x < g_vinfo.xres; x++) dst[x] = px;
    }
  }

  g_tty_fd = open("/dev/tty1", O_WRONLY);
  if (g_tty_fd >= 0) {
    ioctl(g_tty_fd, KDSETMODE, KD_GRAPHICS);
    const char *hide_cur = "\033[?25l";
    if (write(g_tty_fd, hide_cur, strlen(hide_cur)) < 0) {
    }
  }
  return 0;
}

static void fb_cleanup(void) {
  if (g_tty_fd >= 0) {
    const char *show_cur = "\033[?25h";
    if (write(g_tty_fd, show_cur, strlen(show_cur)) < 0) {
    }
    ioctl(g_tty_fd, KDSETMODE, KD_TEXT);
    close(g_tty_fd);
    g_tty_fd = -1;
  }
  if (g_fb_mem) {
    munmap(g_fb_mem, (size_t)g_fb_map_size);
    g_fb_mem = NULL;
  }
  if (g_fb_fd >= 0) {
    close(g_fb_fd);
    g_fb_fd = -1;
  }
}

static int g_mouse_x = SCREEN_W / 2;
static int g_mouse_y = SCREEN_H / 2;
static int g_mouse_visible = 0;

static void fb_present(void) {
  if (!g_fb_mem) return;
  int copy_w = (int)g_vinfo.xres < SCREEN_W ? (int)g_vinfo.xres : SCREEN_W;
  int copy_h = (int)g_vinfo.yres < SCREEN_H ? (int)g_vinfo.yres : SCREEN_H;
  int off_x = ((int)g_vinfo.xres > SCREEN_W) ? ((int)g_vinfo.xres - SCREEN_W) / 2 : 0;
  int off_y = ((int)g_vinfo.yres > SCREEN_H) ? ((int)g_vinfo.yres - SCREEN_H) / 2 : 0;
  int fast_abgr = (g_vinfo.bits_per_pixel == 32 && g_vinfo.red.offset == 0 &&
                   g_vinfo.green.offset == 8 && g_vinfo.blue.offset == 16);
  uint32_t r_off = g_vinfo.red.offset;
  uint32_t g_off = g_vinfo.green.offset;
  uint32_t b_off = g_vinfo.blue.offset;
  uint32_t a_off = g_vinfo.transp.length ? g_vinfo.transp.offset : 24u;

  for (int y = 0; y < copy_h; y++) {
    uint32_t *dst = (uint32_t *)(g_fb_mem + (size_t)(y + off_y) * g_finfo.line_length) + off_x;
    const uint32_t *src = &g_backbuf[y * SCREEN_W];
    if (fast_abgr) {
      memcpy(dst, src, (size_t)copy_w * 4u);
    } else {
      for (int x = 0; x < copy_w; x++) {
        uint32_t p = src[x];
        uint32_t r = p & 0xFFu;
        uint32_t g = (p >> 8) & 0xFFu;
        uint32_t b = (p >> 16) & 0xFFu;
        dst[x] = (r << r_off) | (g << g_off) | (b << b_off) | (0xFFu << a_off);
      }
    }
  }

  if (g_mouse_visible) {
    static const char *cursor_bmp[16] = {
      "#...........",
      "##..........",
      "#X#.........",
      "#XX#........",
      "#XXX#.......",
      "#XXXX#......",
      "#XXXXX#.....",
      "#XXXXXX#....",
      "#XXXXXXX#...",
      "#XXXXXXXX#..",
      "#XXXXX#####.",
      "#XX#XX#.....",
      "#X#.#XX#....",
      "##..#XX#....",
      ".....#XX#...",
      ".....###...."
    };
    uint32_t blk_px = fast_abgr ? 0xFF000000u : (0xFFu << a_off);
    uint32_t wht_px = fast_abgr ? 0xFFFFFFFFu :
                      ((0xFFu << r_off) | (0xFFu << g_off) | (0xFFu << b_off) | (0xFFu << a_off));
    for (int cy = 0; cy < 16; cy++) {
      int py = off_y + g_mouse_y + cy;
      if (py < 0 || py >= (int)g_vinfo.yres) continue;
      uint32_t *row = (uint32_t *)(g_fb_mem + (size_t)py * g_finfo.line_length);
      for (int cx = 0; cx < 12; cx++) {
        char ch = cursor_bmp[cy][cx];
        if (ch == '.') continue;
        int px = off_x + g_mouse_x + cx;
        if (px < 0 || px >= (int)g_vinfo.xres) continue;
        row[px] = (ch == '#') ? blk_px : wht_px;
      }
    }
  }
}

static inline uint32_t blend_pixel(uint32_t dst, uint32_t src, uint8_t alpha) {
  if (alpha == 0) return dst;
  if (alpha == 255) return src | 0xFF000000u;
  uint32_t a = (uint32_t)alpha;
  uint32_t inv = 255u - a;
  uint32_t dr = dst & 0xFFu, dg = (dst >> 8) & 0xFFu, db = (dst >> 16) & 0xFFu;
  uint32_t sr = src & 0xFFu, sg = (src >> 8) & 0xFFu, sb = (src >> 16) & 0xFFu;
  uint32_t r = (sr * a + dr * inv + 127u) / 255u;
  uint32_t g = (sg * a + dg * inv + 127u) / 255u;
  uint32_t b = (sb * a + db * inv + 127u) / 255u;
  return 0xFF000000u | (b << 16) | (g << 8) | r;
}

static inline void put_pixel_alpha(int x, int y, uint32_t color, uint8_t cov) {
  if (x < 0 || x >= SCREEN_W || y < 0 || y >= SCREEN_H || cov == 0) return;
  uint8_t src_a = (uint8_t)((color >> 24) & 0xFFu);
  uint8_t eff_a = (uint8_t)(((uint32_t)src_a * (uint32_t)cov + 127u) / 255u);
  if (eff_a == 0) return;
  uint32_t *p = &g_backbuf[y * SCREEN_W + x];
  *p = blend_pixel(*p, color, eff_a);
}

static void clear_screen(void) {
  for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
    g_backbuf[i] = MD3_DARK_SURFACE;
  }
}

static void draw_rect(int x, int y, int w, int h, uint32_t color) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > SCREEN_W) w = SCREEN_W - x;
  if (y + h > SCREEN_H) h = SCREEN_H - y;
  if (w <= 0 || h <= 0) return;

  uint8_t a = (uint8_t)((color >> 24) & 0xFFu);
  if (a == 0) return;
  if (a == 255) {
    uint32_t opaque = color | 0xFF000000u;
    for (int j = y; j < y + h; j++) {
      uint32_t *row = &g_backbuf[j * SCREEN_W];
      for (int i = x; i < x + w; i++) row[i] = opaque;
    }
  } else {
    for (int j = y; j < y + h; j++) {
      uint32_t *row = &g_backbuf[j * SCREEN_W];
      for (int i = x; i < x + w; i++) row[i] = blend_pixel(row[i], color, a);
    }
  }
}

static void draw_rounded_rect(int x, int y, int w, int h, int radius, uint32_t color) {
  if (w <= 0 || h <= 0) return;
  if (((color >> 24) & 0xFFu) == 0) return;
  int max_r = (w < h ? w : h) / 2;
  if (radius > max_r) radius = max_r;
  if (radius <= 0) {
    draw_rect(x, y, w, h, color);
    return;
  }
  draw_rect(x, y + radius, w, h - radius * 2, color);
  draw_rect(x + radius, y, w - radius * 2, radius, color);
  draw_rect(x + radius, y + h - radius, w - radius * 2, radius, color);

  float fr = (float)radius;
  for (int cy = 0; cy < radius; cy++) {
    float dy = (float)(radius - 1 - cy) + 0.5f;
    for (int cx = 0; cx < radius; cx++) {
      float dx = (float)(radius - 1 - cx) + 0.5f;
      float cov_f = fr - sqrtf(dx * dx + dy * dy) + 0.5f;
      if (cov_f <= 0.0f) continue;
      if (cov_f > 1.0f) cov_f = 1.0f;
      uint8_t cov = (uint8_t)(cov_f * 255.0f + 0.5f);
      put_pixel_alpha(x + cx, y + cy, color, cov);
      put_pixel_alpha(x + w - 1 - cx, y + cy, color, cov);
      put_pixel_alpha(x + cx, y + h - 1 - cy, color, cov);
      put_pixel_alpha(x + w - 1 - cx, y + h - 1 - cy, color, cov);
    }
  }
}

static void draw_rounded_outline(int x, int y, int w, int h, int radius, int thickness, uint32_t color) {
  if (w <= 0 || h <= 0 || thickness <= 0) return;
  if (((color >> 24) & 0xFFu) == 0) return;
  int max_r = (w < h ? w : h) / 2;
  if (radius > max_r) radius = max_r;
  if (radius <= 0) {
    draw_rect(x, y, w, thickness, color);
    draw_rect(x, y + h - thickness, w, thickness, color);
    draw_rect(x, y + thickness, thickness, h - thickness * 2, color);
    draw_rect(x + w - thickness, y + thickness, thickness, h - thickness * 2, color);
    return;
  }
  draw_rect(x + radius, y, w - radius * 2, thickness, color);
  draw_rect(x + radius, y + h - thickness, w - radius * 2, thickness, color);
  draw_rect(x, y + radius, thickness, h - radius * 2, color);
  draw_rect(x + w - thickness, y + radius, thickness, h - radius * 2, color);

  float r_out = (float)radius;
  float r_in = (float)(radius - thickness);
  for (int cy = 0; cy < radius; cy++) {
    float dy = (float)(radius - 1 - cy) + 0.5f;
    for (int cx = 0; cx < radius; cx++) {
      float dx = (float)(radius - 1 - cx) + 0.5f;
      float dist = sqrtf(dx * dx + dy * dy);
      float outer_cov = r_out - dist + 0.5f;
      float inner_cov = dist - r_in + 0.5f;
      float cov_f = outer_cov < inner_cov ? outer_cov : inner_cov;
      if (cov_f <= 0.0f) continue;
      if (cov_f > 1.0f) cov_f = 1.0f;
      uint8_t cov = (uint8_t)(cov_f * 255.0f + 0.5f);
      put_pixel_alpha(x + cx, y + cy, color, cov);
      put_pixel_alpha(x + w - 1 - cx, y + cy, color, cov);
      put_pixel_alpha(x + cx, y + h - 1 - cy, color, cov);
      put_pixel_alpha(x + w - 1 - cx, y + h - 1 - cy, color, cov);
    }
  }
}

static void draw_circle(int cx, int cy, int r, uint32_t color) {
  float fr = (float)r;
  for (int dy = -r; dy <= r; dy++) {
    for (int dx = -r; dx <= r; dx++) {
      float cov_f = fr - sqrtf((float)(dx * dx + dy * dy)) + 0.5f;
      if (cov_f <= 0.0f) continue;
      if (cov_f > 1.0f) cov_f = 1.0f;
      put_pixel_alpha(cx + dx, cy + dy, color, (uint8_t)(cov_f * 255.0f + 0.5f));
    }
  }
}

static void draw_aa_ring(int cx, int cy, float r_out, float r_in, uint32_t color) {
  int bound = (int)(r_out + 1.0f);
  for (int dy = -bound; dy <= bound; dy++) {
    for (int dx = -bound; dx <= bound; dx++) {
      float dist = sqrtf((float)(dx * dx + dy * dy));
      float outer_cov = r_out - dist + 0.5f;
      float inner_cov = dist - r_in + 0.5f;
      float cov_f = outer_cov < inner_cov ? outer_cov : inner_cov;
      if (cov_f <= 0.0f) continue;
      if (cov_f > 1.0f) cov_f = 1.0f;
      put_pixel_alpha(cx + dx, cy + dy, color, (uint8_t)(cov_f * 255.0f + 0.5f));
    }
  }
}

static void draw_aa_segment(int x0, int y0, int x1, int y1, float half_w, uint32_t color) {
  int min_x = (x0 < x1 ? x0 : x1) - (int)(half_w + 2.0f);
  int max_x = (x0 > x1 ? x0 : x1) + (int)(half_w + 2.0f);
  int min_y = (y0 < y1 ? y0 : y1) - (int)(half_w + 2.0f);
  int max_y = (y0 > y1 ? y0 : y1) + (int)(half_w + 2.0f);
  float vx = (float)(x1 - x0), vy = (float)(y1 - y0);
  float len2 = vx * vx + vy * vy;
  if (len2 < 0.001f) return;
  for (int py = min_y; py <= max_y; py++) {
    for (int px = min_x; px <= max_x; px++) {
      float wx = (float)(px - x0), wy = (float)(py - y0);
      float t = (wx * vx + wy * vy) / len2;
      if (t < 0.0f) t = 0.0f;
      if (t > 1.0f) t = 1.0f;
      float dx = wx - t * vx, dy = wy - t * vy;
      float cov_f = half_w - sqrtf(dx * dx + dy * dy) + 0.5f;
      if (cov_f <= 0.0f) continue;
      if (cov_f > 1.0f) cov_f = 1.0f;
      put_pixel_alpha(px, py, color, (uint8_t)(cov_f * 255.0f + 0.5f));
    }
  }
}

static void draw_icon_status(int cx, int cy, UiIconType type, uint32_t bg, uint32_t fg) {
  draw_circle(cx, cy, 13, bg);
  if (type == ICON_CHECK) {
    draw_aa_segment(cx - 5, cy, cx - 1, cy + 4, 1.3f, fg);
    draw_aa_segment(cx - 1, cy + 4, cx + 6, cy - 4, 1.3f, fg);
  } else if (type == ICON_WARNING) {
    draw_aa_segment(cx, cy - 6, cx, cy + 1, 1.4f, fg);
    draw_circle(cx, cy + 5, 2, fg);
  } else if (type == ICON_ERROR) {
    draw_aa_segment(cx - 4, cy - 4, cx + 4, cy + 4, 1.3f, fg);
    draw_aa_segment(cx + 4, cy - 4, cx - 4, cy + 4, 1.3f, fg);
  } else {
    draw_aa_segment(cx, cy - 1, cx, cy + 5, 1.3f, fg);
    draw_circle(cx, cy - 5, 2, fg);
  }
}

static int get_lh(Md3FontId fid) {
  const Md3Font *f = md3_get_font(fid);
  return f ? f->line_height : 16;
}

static int measure_text(Md3FontId fid, const char *str) {
  if (!str) return 0;
  const Md3Font *f = md3_get_font(fid);
  if (!f) return 0;
  int w = 0;
  while (*str) {
    unsigned char c = (unsigned char)*str++;
    if (c < f->first_char || c > f->last_char) c = '?';
    w += f->glyphs[c - f->first_char].xadvance;
  }
  return w;
}

static void draw_glyph(const Md3Font *f, int pen_x, int baseline_y, unsigned char c, uint32_t color) {
  if (c < f->first_char || c > f->last_char) c = '?';
  const Md3Glyph *g = &f->glyphs[c - f->first_char];
  if (g->w == 0 || g->h == 0) return;
  int gx0 = pen_x + g->xoff;
  int gy0 = baseline_y + g->yoff;
  const uint8_t *bmp = &f->bitmap[g->offset];
  uint8_t col_a = (uint8_t)((color >> 24) & 0xFFu);

  for (int row = 0; row < g->h; row++) {
    int py = gy0 + row;
    if (py < 0 || py >= SCREEN_H) continue;
    uint32_t *fb_row = &g_backbuf[py * SCREEN_W];
    const uint8_t *src_row = &bmp[row * g->w];
    for (int col = 0; col < g->w; col++) {
      uint8_t cov = src_row[col];
      if (cov == 0) continue;
      int px = gx0 + col;
      if (px < 0 || px >= SCREEN_W) continue;
      uint8_t eff_a = (col_a == 255) ? cov : (uint8_t)(((uint32_t)cov * col_a + 127u) / 255u);
      fb_row[px] = blend_pixel(fb_row[px], color, eff_a);
    }
  }
}

static void draw_text(int x, int y, const char *str, uint32_t color, Md3FontId fid) {
  if (!str) return;
  const Md3Font *f = md3_get_font(fid);
  if (!f) return;
  int pen_x = x, baseline_y = y + f->ascent;
  while (*str) {
    unsigned char c = (unsigned char)*str++;
    if (c < f->first_char || c > f->last_char) c = '?';
    draw_glyph(f, pen_x, baseline_y, c, color);
    pen_x += f->glyphs[c - f->first_char].xadvance;
  }
}

static void draw_text_clipped(int x, int y, int max_w, const char *str, uint32_t color, Md3FontId fid) {
  if (!str || max_w <= 0) return;
  if (measure_text(fid, str) <= max_w) {
    draw_text(x, y, str, color, fid);
    return;
  }
  const Md3Font *f = md3_get_font(fid);
  if (!f) return;
  int ell_w = measure_text(fid, "...");
  int pen_x = x, baseline_y = y + f->ascent, limit_x = x + max_w - ell_w;
  while (*str) {
    unsigned char c = (unsigned char)*str++;
    if (c < f->first_char || c > f->last_char) c = '?';
    int adv = f->glyphs[c - f->first_char].xadvance;
    if (pen_x + adv > limit_x) break;
    draw_glyph(f, pen_x, baseline_y, c, color);
    pen_x += adv;
  }
  if (ell_w <= max_w) draw_text(pen_x, y, "...", color, fid);
}

static void draw_text_centered(int cx, int y, const char *str, uint32_t color, Md3FontId fid) {
  draw_text(cx - measure_text(fid, str) / 2, y, str, color, fid);
}

static void draw_text_right(int rx, int y, const char *str, uint32_t color, Md3FontId fid) {
  draw_text(rx - measure_text(fid, str), y, str, color, fid);
}

static void draw_card(const UiRect *r, int radius, uint32_t bg, uint32_t border, int border_w) {
  if (!r) return;
  draw_rounded_rect(r->x, r->y, r->w, r->h, radius, bg);
  if (border_w > 0 && ((border >> 24) & 0xFFu) > 0) {
    draw_rounded_outline(r->x, r->y, r->w, r->h, radius, border_w, border);
  }
}

static int draw_chip(int x, int y, const char *text, uint32_t bg, uint32_t fg) {
  if (!text) return 0;
  int cw = measure_text(MD3_FONT_LABEL_SM, text) + 18;
  int ch = 22;
  draw_rounded_rect(x, y, cw, ch, ch / 2, bg);
  int lh = get_lh(MD3_FONT_LABEL_SM);
  draw_text(x + 9, y + (ch - lh) / 2, text, fg, MD3_FONT_LABEL_SM);
  return cw;
}

static int draw_chip_right(int rx, int y, const char *text, uint32_t bg, uint32_t fg) {
  if (!text) return 0;
  int cw = measure_text(MD3_FONT_LABEL_SM, text) + 18;
  return draw_chip(rx - cw, y, text, bg, fg);
}

static int is_ps_glyph_keycap(const char *k) {
  return k && (strcmp(k, "X") == 0 || strcmp(k, "O") == 0 ||
               strcmp(k, "[]") == 0 || strcmp(k, "/\\") == 0);
}

static int keycap_width(const char *k) {
  if (!k || !k[0]) return 0;
  return is_ps_glyph_keycap(k) ? 24 : (measure_text(MD3_FONT_LABEL_SM, k) + 12);
}

static void draw_ps_glyph(int cx, int cy, const char *k, uint32_t fg) {
  if (strcmp(k, "X") == 0) {
    draw_aa_segment(cx - 4, cy - 4, cx + 4, cy + 4, 1.15f, fg);
    draw_aa_segment(cx + 4, cy - 4, cx - 4, cy + 4, 1.15f, fg);
  } else if (strcmp(k, "O") == 0) {
    draw_aa_ring(cx, cy, 5.2f, 3.3f, fg);
  } else if (strcmp(k, "[]") == 0) {
    draw_aa_segment(cx - 4, cy - 4, cx + 4, cy - 4, 0.95f, fg);
    draw_aa_segment(cx + 4, cy - 4, cx + 4, cy + 4, 0.95f, fg);
    draw_aa_segment(cx + 4, cy + 4, cx - 4, cy + 4, 0.95f, fg);
    draw_aa_segment(cx - 4, cy + 4, cx - 4, cy - 4, 0.95f, fg);
  } else if (strcmp(k, "/\\") == 0) {
    draw_aa_segment(cx, cy - 5, cx + 5, cy + 4, 1.0f, fg);
    draw_aa_segment(cx + 5, cy + 4, cx - 5, cy + 4, 1.0f, fg);
    draw_aa_segment(cx - 5, cy + 4, cx, cy - 5, 1.0f, fg);
  }
}

static void draw_keycap_right(int rx, int y, const char *k, uint32_t bg, uint32_t fg) {
  if (!k || !k[0]) return;
  int kw = keycap_width(k), kh = 22, kx = rx - kw;
  draw_rounded_rect(kx, y, kw, kh, MD3_RADIUS_SM, bg);
  if (is_ps_glyph_keycap(k)) {
    draw_ps_glyph(kx + kw / 2, y + kh / 2, k, fg);
  } else {
    int lh = get_lh(MD3_FONT_LABEL_SM);
    draw_text(kx + 6, y + (kh - lh) / 2, k, fg, MD3_FONT_LABEL_SM);
  }
}

static void draw_button(const UiRect *r, const char *title, const char *subtext,
                        const char *keycap, UiBtnStyle style, int focused) {
  if (!r) return;
  uint32_t bg = MD3_DARK_SURFACE_CONTAINER_HIGH, fg = MD3_DARK_ON_SURFACE;
  uint32_t sub_fg = MD3_DARK_ON_SURFACE_VARIANT, border = MD3_DARK_OUTLINE_VARIANT;
  uint32_t key_bg = MD3_DARK_SURFACE_CONTAINER_HIGHEST, key_fg = MD3_DARK_PRIMARY;
  int border_w = 0;

  switch (style) {
  case BTN_STYLE_FILLED_PRIMARY:
    bg = MD3_DARK_PRIMARY;
    fg = MD3_DARK_ON_PRIMARY;
    sub_fg = MD3_RGBA(0, 47, 108, 210);
    key_bg = MD3_RGBA(0, 47, 108, 45);
    key_fg = MD3_DARK_ON_PRIMARY;
    break;
  case BTN_STYLE_FILLED_WARNING:
    bg = MD3_DARK_WARNING_CONTAINER;
    fg = MD3_DARK_ON_WARNING_CONTAINER;
    sub_fg = MD3_RGBA(255, 222, 168, 210);
    key_bg = MD3_DARK_WARNING;
    key_fg = MD3_DARK_ON_WARNING;
    break;
  case BTN_STYLE_TONAL:
  case BTN_STYLE_COMPACT_TONAL:
    border_w = 1;
    break;
  case BTN_STYLE_OUTLINED:
    bg = MD3_DARK_SURFACE_CONTAINER_LOW;
    fg = MD3_DARK_PRIMARY;
    border_w = 1;
    break;
  }

  if (focused) {
    border = (style == BTN_STYLE_FILLED_PRIMARY) ? MD3_DARK_ON_SURFACE : MD3_DARK_PRIMARY;
    border_w = 2;
  }

  int radius = (r->h <= 42) ? (r->h / 2) : MD3_RADIUS_XL;
  draw_rounded_rect(r->x, r->y, r->w, r->h, radius, bg);
  if (border_w > 0) draw_rounded_outline(r->x, r->y, r->w, r->h, radius, border_w, border);

  if (r->h >= 58) {
    int th = get_lh(MD3_FONT_TITLE_MD);
    int sh = (subtext && subtext[0]) ? get_lh(MD3_FONT_BODY_MD) : 0;
    int gap = sh > 0 ? 4 : 0;
    int top_y = r->y + (r->h - (th + gap + sh)) / 2;
    if (keycap && keycap[0]) {
      draw_keycap_right(r->x + r->w - 14, top_y + (th - 22) / 2, keycap, key_bg, key_fg);
    }
    if (title) {
      int max_tw = (keycap && keycap[0]) ? (r->w - keycap_width(keycap) - 38) : (r->w - 32);
      draw_text_clipped(r->x + 16, top_y, max_tw, title, fg, MD3_FONT_TITLE_MD);
    }
    if (subtext && subtext[0]) {
      draw_text_clipped(r->x + 16, top_y + th + gap, r->w - 32, subtext, sub_fg, MD3_FONT_BODY_MD);
    }
  } else {
    int right_lim = r->x + r->w - 12;
    if (keycap && keycap[0]) {
      int kw = keycap_width(keycap);
      draw_keycap_right(r->x + r->w - 10, r->y + (r->h - 22) / 2, keycap, key_bg, key_fg);
      right_lim = r->x + r->w - kw - 18;
    }
    if (title) {
      int lh = get_lh(MD3_FONT_LABEL_LG);
      int ty = r->y + (r->h - lh) / 2;
      if (!keycap || !keycap[0]) {
        draw_text_centered(r->x + r->w / 2, ty, title, fg, MD3_FONT_LABEL_LG);
      } else {
        draw_text_clipped(r->x + 14, ty, right_lim - (r->x + 14), title, fg, MD3_FONT_LABEL_LG);
      }
    }
  }
}

static void draw_progress_bar(int x, int y, int w, int h, float progress, uint32_t track, uint32_t fill) {
  if (progress < 0.0f) progress = 0.0f;
  if (progress > 1.0f) progress = 1.0f;
  draw_rounded_rect(x, y, w, h, h / 2, track);
  int fw = (int)((float)w * progress + 0.5f);
  if (fw > 0) {
    if (fw < h && fw > 2) fw = h;
    draw_rounded_rect(x, y, fw, h, h / 2, fill);
  }
}

static void draw_stepper(int y, const char *const *labels, int count, int active) {
  int start_x = 68, end_x = SCREEN_W - 68, cy = y + 13;
  int span = (count > 1) ? (end_x - start_x) / (count - 1) : 0;
  for (int s = 0; s < count - 1; s++) {
    int x0 = start_x + s * span + 18;
    int x1 = start_x + (s + 1) * span - 18;
    if (x1 > x0) {
      draw_rect(x0, cy - 1, x1 - x0, 2, (s < active) ? MD3_DARK_TERTIARY : MD3_DARK_OUTLINE_VARIANT);
    }
  }
  int lh = get_lh(MD3_FONT_LABEL_SM);
  for (int s = 0; s < count; s++) {
    int cx = start_x + s * span;
    if (s < active) {
      draw_circle(cx, cy, 12, MD3_DARK_TERTIARY);
      draw_aa_segment(cx - 4, cy, cx - 1, cy + 4, 1.3f, MD3_DARK_ON_TERTIARY);
      draw_aa_segment(cx - 1, cy + 4, cx + 5, cy - 4, 1.3f, MD3_DARK_ON_TERTIARY);
    } else if (s == active) {
      draw_circle(cx, cy, 15, MD3_RGBA(168, 199, 250, 70));
      draw_circle(cx, cy, 12, MD3_DARK_PRIMARY);
      char n[16];
      snprintf(n, sizeof(n), "%d", s + 1);
      draw_text_centered(cx, cy - lh / 2, n, MD3_DARK_ON_PRIMARY, MD3_FONT_LABEL_SM);
    } else {
      draw_circle(cx, cy, 12, MD3_DARK_SURFACE_CONTAINER_HIGH);
      draw_rounded_outline(cx - 12, cy - 12, 24, 24, 12, 1, MD3_DARK_OUTLINE_VARIANT);
      char n[16];
      snprintf(n, sizeof(n), "%d", s + 1);
      draw_text_centered(cx, cy - lh / 2, n, MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
    }
    draw_text_centered(cx, y + 30, labels[s],
                       (s <= active) ? MD3_DARK_ON_SURFACE : MD3_DARK_ON_SURFACE_VARIANT,
                       MD3_FONT_LABEL_SM);
  }
}

static int hit_test(const UiRect *r, int x, int y) {
  return r && x >= r->x && x < (r->x + r->w) && y >= r->y && y < (r->y + r->h);
}

/* =========================================================================
 * Multi-Evdev Input (Touchscreens + Mouse/Trackpad + Gamepad / Keyboard)
 * ========================================================================= */
#define EVDEV_TEST_BIT(bit, arr) (((arr)[(bit) / 8] >> ((bit) % 8)) & 1)

#define MAX_TOUCH_FDS 4
typedef struct {
  int fd;
  int ev_idx;
  int min_x;
  int max_x;
  int min_y;
  int max_y;
  int cur_x;
  int cur_y;
  int down;
  int slot;
} TouchDev;

static TouchDev g_touches[MAX_TOUCH_FDS];
static int g_touch_count = 0;

#define MAX_BTN_FDS 24
static int g_btn_fds[MAX_BTN_FDS];
static int g_btn_ev_idx[MAX_BTN_FDS];
static int g_btn_fd_count = 0;
static int g_hat_x = 0;
static int g_hat_y = 0;

static int g_osk_active = 0;
static int g_kbd_shift = 0;
static int g_kbd_caps = 0;
static char g_osk_chars[32];
static int g_osk_char_len = 0;
static int g_osk_special = 0; /* 1=backspace, 2=submit, 3=cancel */

static int event_idx_open(int idx) {
  for (int i = 0; i < g_touch_count; i++) {
    if (g_touches[i].ev_idx == idx) return 1;
  }
  for (int i = 0; i < g_btn_fd_count; i++) {
    if (g_btn_ev_idx[i] == idx) return 1;
  }
  return 0;
}

static void input_rescan(void) {
  char path[64], name[128];
  for (int i = 0; i < 32; i++) {
    if (event_idx_open(i)) continue;
    snprintf(path, sizeof(path), "/dev/input/event%d", i);
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) continue;

    memset(name, 0, sizeof(name));
    if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) < 0) {
      close(fd);
      continue;
    }
    if (strcasestr(name, "uinput") || strcasestr(name, "InputMapper") ||
        strcasestr(name, "fbkeyboard")) {
      close(fd);
      continue;
    }

    uint8_t evbits[(EV_MAX + 7) / 8] = {0};
    uint8_t keybits[(KEY_MAX + 7) / 8] = {0};
    uint8_t absbits[(ABS_MAX + 7) / 8] = {0};
    uint8_t relbits[(REL_MAX + 7) / 8] = {0};
    ioctl(fd, EVIOCGBIT(0, sizeof(evbits)), evbits);
    if (EVDEV_TEST_BIT(EV_KEY, evbits))
      ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybits)), keybits);
    if (EVDEV_TEST_BIT(EV_ABS, evbits))
      ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(absbits)), absbits);
    if (EVDEV_TEST_BIT(EV_REL, evbits))
      ioctl(fd, EVIOCGBIT(EV_REL, sizeof(relbits)), relbits);

    int is_touch = EVDEV_TEST_BIT(BTN_TOUCH, keybits) &&
                   (EVDEV_TEST_BIT(ABS_MT_POSITION_X, absbits) ||
                    EVDEV_TEST_BIT(ABS_X, absbits)) &&
                   !strcasestr(name, "rear") && !strcasestr(name, "back");
    if (is_touch && g_touch_count < MAX_TOUCH_FDS) {
      TouchDev *t = &g_touches[g_touch_count];
      memset(t, 0, sizeof(*t));
      t->fd = fd;
      t->ev_idx = i;
      t->min_x = 0;
      t->max_x = 1920;
      t->min_y = 0;
      t->max_y = 1080;

      struct input_absinfo abs_x, abs_y;
      memset(&abs_x, 0, sizeof(abs_x));
      memset(&abs_y, 0, sizeof(abs_y));
      if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &abs_x) == 0 && abs_x.maximum > abs_x.minimum) {
        t->min_x = abs_x.minimum;
        t->max_x = abs_x.maximum + 1;
      } else if (ioctl(fd, EVIOCGABS(ABS_X), &abs_x) == 0 && abs_x.maximum > abs_x.minimum) {
        t->min_x = abs_x.minimum;
        t->max_x = abs_x.maximum + 1;
      }
      if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &abs_y) == 0 && abs_y.maximum > abs_y.minimum) {
        t->min_y = abs_y.minimum;
        t->max_y = abs_y.maximum + 1;
      } else if (ioctl(fd, EVIOCGABS(ABS_Y), &abs_y) == 0 && abs_y.maximum > abs_y.minimum) {
        t->min_y = abs_y.minimum;
        t->max_y = abs_y.maximum + 1;
      }
      g_touch_count++;
      continue;
    }

    int is_mouse = EVDEV_TEST_BIT(EV_REL, evbits) &&
                   EVDEV_TEST_BIT(REL_X, relbits) &&
                   EVDEV_TEST_BIT(REL_Y, relbits) &&
                   EVDEV_TEST_BIT(BTN_LEFT, keybits);
    int is_key_or_pad =
        EVDEV_TEST_BIT(KEY_ENTER, keybits) || EVDEV_TEST_BIT(KEY_UP, keybits) ||
        EVDEV_TEST_BIT(BTN_SOUTH, keybits) || EVDEV_TEST_BIT(BTN_DPAD_UP, keybits) ||
        EVDEV_TEST_BIT(BTN_GAMEPAD, keybits) || EVDEV_TEST_BIT(BTN_TRIGGER, keybits) ||
        strcasestr(name, "buttons") || strcasestr(name, "keyboard") ||
        strcasestr(name, "gamepad") || strcasestr(name, "controller") ||
        strcasestr(name, "sony") || strcasestr(name, "playstation") ||
        strcasestr(name, "dualshock");
    if ((is_key_or_pad || is_mouse) && g_btn_fd_count < MAX_BTN_FDS) {
      g_btn_fds[g_btn_fd_count] = fd;
      g_btn_ev_idx[g_btn_fd_count] = i;
      g_btn_fd_count++;
      continue;
    }
    close(fd);
  }
}

static void input_init(void) {
  input_rescan();
}

static void input_cleanup(void) {
  for (int i = 0; i < g_touch_count; i++) {
    close(g_touches[i].fd);
  }
  g_touch_count = 0;
  for (int i = 0; i < g_btn_fd_count; i++) {
    close(g_btn_fds[i]);
    g_btn_ev_idx[i] = -1;
  }
  g_btn_fd_count = 0;
}

static char map_evdev_ascii(uint16_t code, int shift, int caps) {
  int upper = (shift ^ caps) ? 1 : 0;
  switch (code) {
  case KEY_A: return upper ? 'A' : 'a';
  case KEY_B: return upper ? 'B' : 'b';
  case KEY_C: return upper ? 'C' : 'c';
  case KEY_D: return upper ? 'D' : 'd';
  case KEY_E: return upper ? 'E' : 'e';
  case KEY_F: return upper ? 'F' : 'f';
  case KEY_G: return upper ? 'G' : 'g';
  case KEY_H: return upper ? 'H' : 'h';
  case KEY_I: return upper ? 'I' : 'i';
  case KEY_J: return upper ? 'J' : 'j';
  case KEY_K: return upper ? 'K' : 'k';
  case KEY_L: return upper ? 'L' : 'l';
  case KEY_M: return upper ? 'M' : 'm';
  case KEY_N: return upper ? 'N' : 'n';
  case KEY_O: return upper ? 'O' : 'o';
  case KEY_P: return upper ? 'P' : 'p';
  case KEY_Q: return upper ? 'Q' : 'q';
  case KEY_R: return upper ? 'R' : 'r';
  case KEY_S: return upper ? 'S' : 's';
  case KEY_T: return upper ? 'T' : 't';
  case KEY_U: return upper ? 'U' : 'u';
  case KEY_V: return upper ? 'V' : 'v';
  case KEY_W: return upper ? 'W' : 'w';
  case KEY_X: return upper ? 'X' : 'x';
  case KEY_Y: return upper ? 'Y' : 'y';
  case KEY_Z: return upper ? 'Z' : 'z';
  case KEY_1: return shift ? '!' : '1';
  case KEY_2: return shift ? '@' : '2';
  case KEY_3: return shift ? '#' : '3';
  case KEY_4: return shift ? '$' : '4';
  case KEY_5: return shift ? '%' : '5';
  case KEY_6: return shift ? '^' : '6';
  case KEY_7: return shift ? '&' : '7';
  case KEY_8: return shift ? '*' : '8';
  case KEY_9: return shift ? '(' : '9';
  case KEY_0: return shift ? ')' : '0';
  case KEY_SPACE:      return ' ';
  case KEY_MINUS:      return shift ? '_' : '-';
  case KEY_EQUAL:      return shift ? '+' : '=';
  case KEY_LEFTBRACE:  return shift ? '{' : '[';
  case KEY_RIGHTBRACE: return shift ? '}' : ']';
  case KEY_BACKSLASH:  return shift ? '|' : '\\';
  case KEY_SEMICOLON:  return shift ? ':' : ';';
  case KEY_APOSTROPHE: return shift ? '"' : '\'';
  case KEY_GRAVE:      return shift ? '~' : '`';
  case KEY_COMMA:      return shift ? '<' : ',';
  case KEY_DOT:        return shift ? '>' : '.';
  case KEY_SLASH:      return shift ? '?' : '/';
  case KEY_KP0:        return '0';
  case KEY_KP1:        return '1';
  case KEY_KP2:        return '2';
  case KEY_KP3:        return '3';
  case KEY_KP4:        return '4';
  case KEY_KP5:        return '5';
  case KEY_KP6:        return '6';
  case KEY_KP7:        return '7';
  case KEY_KP8:        return '8';
  case KEY_KP9:        return '9';
  case KEY_KPDOT:      return '.';
  case KEY_KPMINUS:    return '-';
  case KEY_KPPLUS:     return '+';
  case KEY_KPSLASH:    return '/';
  case KEY_KPASTERISK: return '*';
  default:             return 0;
  }
}

static UiButton map_key_event(uint16_t code) {
  switch (code) {
  case BTN_DPAD_UP:
  case KEY_UP:       return INP_UP;
  case BTN_DPAD_DOWN:
  case KEY_DOWN:     return INP_DOWN;
  case BTN_DPAD_LEFT:
  case KEY_LEFT:     return INP_LEFT;
  case BTN_DPAD_RIGHT:
  case KEY_RIGHT:    return INP_RIGHT;
  case BTN_SOUTH:
  case KEY_ENTER:
  case KEY_KPENTER:
  case KEY_SPACE:    return INP_CROSS;
  case BTN_EAST:
  case KEY_ESC:
  case KEY_BACKSPACE: return INP_CIRCLE;
  case BTN_WEST:     return INP_SQUARE;
  case BTN_NORTH:    return INP_TRIANGLE;
  case BTN_START:    return INP_START;
  case BTN_SELECT:   return INP_SELECT;
  default:           return INP_NONE;
  }
}

static void poll_input(int timeout_ms, int *out_tap, int *out_tx, int *out_ty, UiButton *out_btn) {
  static int scan_ticks = 0;
  *out_tap = 0;
  *out_tx = 0;
  *out_ty = 0;
  *out_btn = INP_NONE;
  g_osk_char_len = 0;
  g_osk_special = 0;

  if (++scan_ticks >= 15) {
    scan_ticks = 0;
    input_rescan();
  }

  struct pollfd pfds[MAX_TOUCH_FDS + MAX_BTN_FDS];
  int nfds = 0;
  int touch_pfd_idx[MAX_TOUCH_FDS];
  for (int i = 0; i < g_touch_count; i++) {
    touch_pfd_idx[i] = nfds;
    pfds[nfds].fd = g_touches[i].fd;
    pfds[nfds].events = POLLIN;
    nfds++;
  }
  int btn_start = nfds;
  for (int i = 0; i < g_btn_fd_count; i++) {
    pfds[nfds].fd = g_btn_fds[i];
    pfds[nfds].events = POLLIN;
    nfds++;
  }
  if (nfds == 0) {
    usleep((useconds_t)timeout_ms * 1000u);
    return;
  }

  int ret = poll(pfds, (nfds_t)nfds, timeout_ms);
  if (ret <= 0) return;

  int fb_w = (g_vinfo.xres > 0) ? (int)g_vinfo.xres : SCREEN_W;
  int fb_h = (g_vinfo.yres > 0) ? (int)g_vinfo.yres : SCREEN_H;
  int off_x = (fb_w > SCREEN_W) ? (fb_w - SCREEN_W) / 2 : 0;
  int off_y = (fb_h > SCREEN_H) ? (fb_h - SCREEN_H) / 2 : 0;

  for (int i = g_touch_count - 1; i >= 0; i--) {
    int pfd_i = touch_pfd_idx[i];
    if (pfds[pfd_i].revents & (POLLERR | POLLHUP)) {
      close(g_touches[i].fd);
      g_touches[i] = g_touches[g_touch_count - 1];
      g_touch_count--;
      continue;
    }
    if (!(pfds[pfd_i].revents & POLLIN)) continue;

    TouchDev *t = &g_touches[i];
    struct input_event ev;
    int was_down = t->down;
    int span_x = (t->max_x > t->min_x) ? (t->max_x - t->min_x) : 1;
    int span_y = (t->max_y > t->min_y) ? (t->max_y - t->min_y) : 1;
    ssize_t rd;
    while ((rd = read(t->fd, &ev, sizeof(ev))) == (ssize_t)sizeof(ev)) {
      if (ev.type == EV_ABS) {
        if (ev.code == ABS_MT_SLOT) {
          t->slot = ev.value;
        } else if ((ev.code == ABS_MT_POSITION_X && t->slot == 0) || ev.code == ABS_X) {
          int sx = ((ev.value - t->min_x) * fb_w) / span_x;
          t->cur_x = sx - off_x;
          if (t->cur_x < 0) t->cur_x = 0;
          if (t->cur_x >= SCREEN_W) t->cur_x = SCREEN_W - 1;
        } else if ((ev.code == ABS_MT_POSITION_Y && t->slot == 0) || ev.code == ABS_Y) {
          int sy = ((ev.value - t->min_y) * fb_h) / span_y;
          t->cur_y = sy - off_y;
          if (t->cur_y < 0) t->cur_y = 0;
          if (t->cur_y >= SCREEN_H) t->cur_y = SCREEN_H - 1;
        } else if (ev.code == ABS_MT_TRACKING_ID && t->slot == 0) {
          t->down = (ev.value >= 0);
        }
      } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
        t->down = (ev.value != 0);
      } else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
        if (t->down && !was_down && !*out_tap) {
          *out_tap = 1;
          *out_tx = t->cur_x;
          *out_ty = t->cur_y;
          g_mouse_visible = 0;
        }
        was_down = t->down;
      }
    }
    if (rd < 0 && errno == ENODEV) {
      close(g_touches[i].fd);
      g_touches[i] = g_touches[g_touch_count - 1];
      g_touch_count--;
    }
  }

  for (int i = g_btn_fd_count - 1; i >= 0; i--) {
    if (pfds[btn_start + i].revents & (POLLERR | POLLHUP)) {
      close(g_btn_fds[i]);
      g_btn_fds[i] = g_btn_fds[g_btn_fd_count - 1];
      g_btn_ev_idx[i] = g_btn_ev_idx[g_btn_fd_count - 1];
      g_btn_fd_count--;
      continue;
    }
    if (!(pfds[btn_start + i].revents & POLLIN)) continue;
    struct input_event ev;
    ssize_t rd;
    while ((rd = read(g_btn_fds[i], &ev, sizeof(ev))) == (ssize_t)sizeof(ev)) {
      if (ev.type == EV_REL) {
        if (ev.code == REL_X) {
          g_mouse_x += ev.value;
          if (g_mouse_x < 0) g_mouse_x = 0;
          if (g_mouse_x >= SCREEN_W) g_mouse_x = SCREEN_W - 1;
          g_mouse_visible = 1;
        } else if (ev.code == REL_Y) {
          g_mouse_y += ev.value;
          if (g_mouse_y < 0) g_mouse_y = 0;
          if (g_mouse_y >= SCREEN_H) g_mouse_y = SCREEN_H - 1;
          g_mouse_visible = 1;
        }
      } else if (ev.type == EV_KEY) {
        if (ev.code == KEY_LEFTSHIFT || ev.code == KEY_RIGHTSHIFT) {
          g_kbd_shift = (ev.value != 0);
          continue;
        }
        if (ev.code == KEY_CAPSLOCK) {
          if (ev.value == 1) g_kbd_caps = !g_kbd_caps;
          continue;
        }
        if (ev.code == BTN_LEFT) {
          if (ev.value == 1) {
            g_mouse_visible = 1;
            if (!*out_tap) {
              *out_tap = 1;
              *out_tx = g_mouse_x;
              *out_ty = g_mouse_y;
            }
          }
          continue;
        }
        if (g_osk_active && (ev.value == 1 || ev.value == 2)) {
          if (ev.code == KEY_BACKSPACE) {
            g_osk_special = 1;
            continue;
          }
          if ((ev.code == KEY_ENTER || ev.code == KEY_KPENTER) && ev.value == 1) {
            g_osk_special = 2;
            continue;
          }
          if (ev.code == KEY_ESC && ev.value == 1) {
            g_osk_special = 3;
            continue;
          }
          char ch = map_evdev_ascii(ev.code, g_kbd_shift, g_kbd_caps);
          if (ch != 0) {
            if (g_osk_char_len < (int)sizeof(g_osk_chars)) {
              g_osk_chars[g_osk_char_len++] = ch;
            }
            continue;
          }
        }
        if (ev.value == 1) {
          UiButton b = map_key_event(ev.code);
          if (b != INP_NONE && *out_btn == INP_NONE) {
            *out_btn = b;
          }
        }
      } else if (ev.type == EV_ABS) {
        if (ev.code == ABS_HAT0X) {
          if (ev.value < 0 && g_hat_x >= 0 && *out_btn == INP_NONE) *out_btn = INP_LEFT;
          else if (ev.value > 0 && g_hat_x <= 0 && *out_btn == INP_NONE) *out_btn = INP_RIGHT;
          g_hat_x = ev.value;
        } else if (ev.code == ABS_HAT0Y) {
          if (ev.value < 0 && g_hat_y >= 0 && *out_btn == INP_NONE) *out_btn = INP_UP;
          else if (ev.value > 0 && g_hat_y <= 0 && *out_btn == INP_NONE) *out_btn = INP_DOWN;
          g_hat_y = ev.value;
        }
      }
    }
    if (rd < 0 && errno == ENODEV) {
      close(g_btn_fds[i]);
      g_btn_fds[i] = g_btn_fds[g_btn_fd_count - 1];
      g_btn_ev_idx[i] = g_btn_ev_idx[g_btn_fd_count - 1];
      g_btn_fd_count--;
    }
  }
}

/* =========================================================================
 * Built-In MD3 Touch + D-Pad On-Screen Keyboard Modal
 * ========================================================================= */
static void run_osk_modal(const char *title, const char *initial,
                          char *out_buf, size_t max_len, int is_password) {
  static const char *rows_abc[3][10] = {
    {"q","w","e","r","t","y","u","i","o","p"},
    {"a","s","d","f","g","h","j","k","l","-"},
    {"SH","z","x","c","v","b","n","m",".","BS"}
  };
  static const char *rows_shift[3][10] = {
    {"Q","W","E","R","T","Y","U","I","O","P"},
    {"A","S","D","F","G","H","J","K","L","_"},
    {"SH","Z","X","C","V","B","N","M","@","BS"}
  };
  static const char *rows_sym[3][10] = {
    {"1","2","3","4","5","6","7","8","9","0"},
    {"!","@","#","$","%","&","*","(",")","-"},
    {"ABC","+","=","/",":",";",",",".","?","BS"}
  };

  char buf[256];
  snprintf(buf, sizeof(buf), "%s", initial ? initial : "");
  size_t len = strlen(buf);
  int sym_mode = 0, shift_mode = 0, show_pass = 0;
  int sel_row = 0, sel_col = 0;

  UiRect r_modal = {80, 48, 800, 448};
  UiRect r_clear = {680, 114, 78, 36};
  UiRect r_eye   = {768, 114, 84, 36};
  UiRect r_mode  = {108, 356, 110, 44};
  UiRect r_space = {228, 356, 360, 44};
  UiRect r_cancel = {598, 356, 118, 44};
  UiRect r_done  = {726, 356, 126, 44};

  g_osk_active = 1;
  while (1) {
    draw_rect(0, 0, SCREEN_W, SCREEN_H, MD3_DARK_SCRIM);
    draw_card(&r_modal, MD3_RADIUS_XXL, MD3_DARK_SURFACE_CONTAINER_HIGH, MD3_DARK_OUTLINE_VARIANT, 1);

    draw_text(108, 70, title ? title : "Enter Text", MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_LG);

    int field_w = is_password ? 560 : 650;
    UiRect r_field = {108, 112, field_w, 40};
    draw_card(&r_field, MD3_RADIUS_MD, MD3_DARK_SURFACE_CONTAINER_LOWEST, MD3_DARK_PRIMARY, 1);

    char disp[256];
    if (is_password && !show_pass) {
      size_t n = len < sizeof(disp) - 1 ? len : sizeof(disp) - 1;
      memset(disp, '*', n);
      disp[n] = '\0';
    } else {
      snprintf(disp, sizeof(disp), "%s", buf);
    }
    draw_text_clipped(122, 122, field_w - 28, disp[0] ? disp : "(empty)",
                      disp[0] ? MD3_DARK_ON_SURFACE : MD3_DARK_OUTLINE, MD3_FONT_MONO_SM);

    draw_button(&r_clear, "Clear", NULL, NULL, BTN_STYLE_COMPACT_TONAL, 0);
    if (is_password) {
      draw_button(&r_eye, show_pass ? "Hide" : "Show", NULL, NULL, BTN_STYLE_COMPACT_TONAL, 0);
    }

    const char *(*grid)[10] = sym_mode ? rows_sym : (shift_mode ? rows_shift : rows_abc);
    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 10; c++) {
        UiRect rk = {108 + c * 75, 174 + r * 58, 69, 48};
        int is_sel = (r == sel_row && c == sel_col);
        int is_spec = (strcmp(grid[r][c], "SH") == 0 || strcmp(grid[r][c], "ABC") == 0 || strcmp(grid[r][c], "BS") == 0);
        uint32_t kbg = is_spec ? MD3_DARK_SECONDARY_CONTAINER : MD3_DARK_SURFACE_CONTAINER;
        if (strcmp(grid[r][c], "SH") == 0 && shift_mode) kbg = MD3_DARK_PRIMARY_CONTAINER;
        draw_card(&rk, MD3_RADIUS_MD, kbg, is_sel ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT, is_sel ? 2 : 1);
        const char *lbl = (strcmp(grid[r][c], "SH") == 0) ? "Shift" : (strcmp(grid[r][c], "BS") == 0 ? "Del" : grid[r][c]);
        draw_text_centered(rk.x + rk.w / 2, rk.y + 15, lbl, MD3_DARK_ON_SURFACE, MD3_FONT_LABEL_LG);
      }
    }

    draw_button(&r_mode, sym_mode ? "ABC" : "?123", NULL, NULL, BTN_STYLE_TONAL, sel_row == 3 && sel_col == 0);
    draw_button(&r_space, "Space", NULL, "[]", BTN_STYLE_TONAL, sel_row == 3 && sel_col == 1);
    draw_button(&r_cancel, "Cancel", NULL, NULL, BTN_STYLE_OUTLINED, sel_row == 3 && sel_col == 2);
    draw_button(&r_done, "Done", NULL, "START", BTN_STYLE_FILLED_PRIMARY, sel_row == 3 && sel_col == 3);

    draw_text_centered(SCREEN_W / 2, 424, "Type with USB keyboard, click/tap keys, or D-Pad + X  |  Enter/START: Done",
                       MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
    fb_present();

    int tap = 0, tx = 0, ty = 0;
    UiButton btn = INP_NONE;
    poll_input(40, &tap, &tx, &ty, &btn);

    for (int k = 0; k < g_osk_char_len; k++) {
      if (len + 1 < max_len && len + 1 < sizeof(buf)) {
        buf[len++] = g_osk_chars[k];
        buf[len] = '\0';
      }
    }
    if (g_osk_special == 1) {
      if (len > 0) buf[--len] = '\0';
    } else if (g_osk_special == 2) {
      snprintf(out_buf, max_len, "%s", buf);
      goto osk_exit;
    } else if (g_osk_special == 3) {
      goto osk_exit;
    }

    const char *act = NULL;
    if (tap) {
      if (hit_test(&r_clear, tx, ty)) {
        len = 0; buf[0] = '\0';
      } else if (is_password && hit_test(&r_eye, tx, ty)) {
        show_pass = !show_pass;
      } else if (hit_test(&r_mode, tx, ty)) {
        sym_mode = !sym_mode;
      } else if (hit_test(&r_space, tx, ty)) {
        act = " ";
      } else if (hit_test(&r_cancel, tx, ty)) {
        goto osk_exit;
      } else if (hit_test(&r_done, tx, ty)) {
        snprintf(out_buf, max_len, "%s", buf);
        goto osk_exit;
      } else {
        for (int r = 0; r < 3; r++) {
          for (int c = 0; c < 10; c++) {
            UiRect rk = {108 + c * 75, 174 + r * 58, 69, 48};
            if (hit_test(&rk, tx, ty)) {
              sel_row = r; sel_col = c;
              act = grid[r][c];
              break;
            }
          }
        }
      }
    } else if (btn != INP_NONE) {
      if (btn == INP_START) {
        snprintf(out_buf, max_len, "%s", buf);
        goto osk_exit;
      } else if (btn == INP_SQUARE) {
        act = " ";
      } else if (btn == INP_CIRCLE) {
        act = "BS";
      } else if (btn == INP_UP) {
        sel_row = (sel_row + 3) % 4;
        if (sel_row == 3 && sel_col > 3) sel_col = 3;
      } else if (btn == INP_DOWN) {
        sel_row = (sel_row + 1) % 4;
        if (sel_row == 3 && sel_col > 3) sel_col = 3;
      } else if (btn == INP_LEFT) {
        int maxc = (sel_row == 3) ? 4 : 10;
        sel_col = (sel_col + maxc - 1) % maxc;
      } else if (btn == INP_RIGHT) {
        int maxc = (sel_row == 3) ? 4 : 10;
        sel_col = (sel_col + 1) % maxc;
      } else if (btn == INP_CROSS) {
        if (sel_row < 3) {
          act = grid[sel_row][sel_col];
        } else if (sel_col == 0) {
          sym_mode = !sym_mode;
        } else if (sel_col == 1) {
          act = " ";
        } else if (sel_col == 2) {
          goto osk_exit;
        } else if (sel_col == 3) {
          snprintf(out_buf, max_len, "%s", buf);
          goto osk_exit;
        }
      }
    }

    if (act) {
      if (strcmp(act, "SH") == 0) {
        shift_mode = !shift_mode;
      } else if (strcmp(act, "ABC") == 0) {
        sym_mode = 0;
      } else if (strcmp(act, "BS") == 0) {
        if (len > 0) buf[--len] = '\0';
      } else if (len + 1 < max_len && len + 1 < sizeof(buf)) {
        buf[len++] = act[0];
        buf[len] = '\0';
      }
    }
  }
osk_exit:
  g_osk_active = 0;
}

/* =========================================================================
 * System Inspection & Wi-Fi / Storage Helpers
 * ========================================================================= */
typedef struct {
  char ssid[96];
  int rssi;
  char sec[24];
} WifiNet;

static void trim_nl(char *s) {
  size_t n = strlen(s);
  while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ')) {
    s[--n] = '\0';
  }
}

static void shell_quote(const char *in, char *out, size_t out_len) {
  size_t pos = 0;
  if (out_len < 3) return;
  out[pos++] = '\'';
  for (size_t i = 0; in[i] && pos + 5 < out_len; i++) {
    if (in[i] == '\'') {
      memcpy(out + pos, "'\\''", 4);
      pos += 4;
    } else {
      out[pos++] = in[i];
    }
  }
  out[pos++] = '\'';
  out[pos] = '\0';
}

static void read_hw_info(char *model, size_t mlen, char *cpu, size_t clen,
                         char *ram, size_t rlen, int *gpu_ok, int *wifi_ok) {
  snprintf(model, mlen, "Sony PlayStation Vita");
  FILE *f = fopen("/proc/device-tree/model", "r");
  if (f) {
    if (fgets(model, (int)mlen, f)) trim_nl(model);
    fclose(f);
  }

  int cores = 0;
  f = fopen("/proc/cpuinfo", "r");
  if (f) {
    char line[128];
    while (fgets(line, sizeof(line), f)) {
      if (strncmp(line, "processor", 9) == 0) cores++;
    }
    fclose(f);
  }
  snprintf(cpu, clen, "%d-Core ARM Cortex-A9 SMP", cores > 0 ? cores : 4);

  unsigned long mem_kb = 0;
  f = fopen("/proc/meminfo", "r");
  if (f) {
    char line[128];
    while (fgets(line, sizeof(line), f)) {
      if (sscanf(line, "MemTotal: %lu kB", &mem_kb) == 1) break;
    }
    fclose(f);
  }
  snprintf(ram, rlen, "%lu MB System RAM (+ ZRAM)", mem_kb / 1024ul);

  *gpu_ok = (access("/dev/dri/card0", F_OK) == 0);
  *wifi_ok = (access("/sys/class/net/mlan0", F_OK) == 0 ||
              access("/sys/class/net/wlan0", F_OK) == 0 ||
              access("/sys/class/net/eth0", F_OK) == 0);
}

static void query_eth_status(int *connected, char *ip, size_t ilen) {
  *connected = 0;
  snprintf(ip, ilen, "No IP");
  if (access("/sys/class/net/eth0", F_OK) == 0) {
    FILE *p = popen("ip -4 -o addr show dev eth0 2>/dev/null | awk '{print $4}' | cut -d/ -f1", "r");
    if (p) {
      char buf[64];
      if (fgets(buf, sizeof(buf), p)) {
        trim_nl(buf);
        if (buf[0]) {
          snprintf(ip, ilen, "%s", buf);
          *connected = 1;
        }
      }
      pclose(p);
    }
  }
}

static void query_wifi_status(int *connected, char *ssid, size_t slen, char *ip, size_t ilen) {
  *connected = 0;
  snprintf(ssid, slen, "Not connected");
  snprintf(ip, ilen, "No IP");

  FILE *p = popen("wpa_cli status 2>/dev/null", "r");
  if (p) {
    char line[256];
    int state_ok = 0;
    while (fgets(line, sizeof(line), p)) {
      trim_nl(line);
      if (strncmp(line, "wpa_state=COMPLETED", 19) == 0) state_ok = 1;
      else if (strncmp(line, "ssid=", 5) == 0) snprintf(ssid, slen, "%s", line + 5);
      else if (strncmp(line, "ip_address=", 11) == 0) snprintf(ip, ilen, "%s", line + 11);
    }
    pclose(p);
    if (state_ok) *connected = 1;
  }

  if (strcmp(ip, "No IP") == 0) {
    p = popen("ip -4 -o addr show dev mlan0 2>/dev/null | awk '{print $4}' | cut -d/ -f1", "r");
    if (p) {
      char buf[64];
      if (fgets(buf, sizeof(buf), p)) {
        trim_nl(buf);
        if (buf[0]) {
          snprintf(ip, ilen, "%s", buf);
          *connected = 1;
        }
      }
      pclose(p);
    }
  }
}

static int scan_wifi_networks(WifiNet *nets, int max_nets) {
  if (system("wpa_cli scan >/dev/null 2>&1") == 0) {
    sleep(2);
  }
  FILE *p = popen("wpa_cli scan_results 2>/dev/null", "r");
  if (!p) return 0;

  char line[512];
  int count = 0;
  while (fgets(line, sizeof(line), p) && count < max_nets) {
    trim_nl(line);
    if (strncmp(line, "bssid", 5) == 0 || strncmp(line, "Selected", 8) == 0) continue;
    char *t1 = strchr(line, '\t'); if (!t1) continue;
    char *t2 = strchr(t1 + 1, '\t'); if (!t2) continue;
    char *t3 = strchr(t2 + 1, '\t'); if (!t3) continue;
    char *t4 = strchr(t3 + 1, '\t'); if (!t4) continue;

    *t1 = *t2 = *t3 = *t4 = '\0';
    int rssi = atoi(t2 + 1);
    const char *flags = t3 + 1;
    const char *ssid = t4 + 1;
    if (!ssid[0] || strncmp(ssid, "\\x00", 4) == 0) continue;

    int dup = 0;
    for (int i = 0; i < count; i++) {
      if (strcmp(nets[i].ssid, ssid) == 0) {
        if (rssi > nets[i].rssi) nets[i].rssi = rssi;
        dup = 1;
        break;
      }
    }
    if (dup) continue;

    snprintf(nets[count].ssid, sizeof(nets[count].ssid), "%s", ssid);
    nets[count].rssi = rssi;
    if (strstr(flags, "WPA3")) snprintf(nets[count].sec, sizeof(nets[count].sec), "WPA3");
    else if (strstr(flags, "WPA2") || strstr(flags, "RSN")) snprintf(nets[count].sec, sizeof(nets[count].sec), "WPA2");
    else if (strstr(flags, "WPA")) snprintf(nets[count].sec, sizeof(nets[count].sec), "WPA");
    else snprintf(nets[count].sec, sizeof(nets[count].sec), "Open");
    count++;
  }
  pclose(p);

  for (int i = 0; i < count - 1; i++) {
    for (int j = i + 1; j < count; j++) {
      if (nets[j].rssi > nets[i].rssi) {
        WifiNet tmp = nets[i];
        nets[i] = nets[j];
        nets[j] = tmp;
      }
    }
  }
  return count;
}

typedef struct {
  const char *path;
  const char *label;
  int mounted;
  uint64_t total_mb;
  uint64_t free_mb;
  uint64_t img_mb;
  int has_img;
} StorageOpt;

static void refresh_storage(StorageOpt opts[2]) {
  memset(opts, 0, sizeof(StorageOpt) * 2);
  opts[0].path = "/mnt/ux0";
  opts[0].label = "SD2Vita / Primary Storage (ux0)";
  opts[1].path = "/mnt/ur0";
  opts[1].label = "Internal eMMC Storage (ur0)";

  for (int i = 0; i < 2; i++) {
    FILE *f = fopen("/proc/mounts", "r");
    if (f) {
      char line[256], pat[64];
      snprintf(pat, sizeof(pat), " %s ", opts[i].path);
      while (fgets(line, sizeof(line), f)) {
        if (strstr(line, pat)) { opts[i].mounted = 1; break; }
      }
      fclose(f);
    }
    if (opts[i].mounted) {
      struct statvfs sv;
      if (statvfs(opts[i].path, &sv) == 0) {
        opts[i].total_mb = ((uint64_t)sv.f_blocks * (uint64_t)sv.f_frsize) / (1024ULL * 1024ULL);
        opts[i].free_mb = ((uint64_t)sv.f_bavail * (uint64_t)sv.f_frsize) / (1024ULL * 1024ULL);
      }
      char img[128];
      struct stat st;
      snprintf(img, sizeof(img), "%s/alpine.img", opts[i].path);
      if (stat(img, &st) == 0) {
        opts[i].has_img = 1;
        opts[i].img_mb = (uint64_t)st.st_size / (1024ULL * 1024ULL);
      }
    }
  }
}

static uint64_t storage_avail_mb(const StorageOpt *s) {
  if (!s || !s->mounted) return 0;
  return s->free_mb + (s->has_img ? s->img_mb : 0);
}

static int get_fitting_sizes(const StorageOpt *s, const int *all_sizes, int all_count, int *out_idx) {
  uint64_t avail = storage_avail_mb(s);
  int count = 0;
  for (int i = 0; i < all_count; i++) {
    if (avail >= (uint64_t)(all_sizes[i] + 32)) {
      out_idx[count++] = i;
    }
  }
  return count;
}

static void ensure_valid_size_idx(const StorageOpt *s, const int *all_sizes, int all_count, int *size_idx) {
  int fit[4];
  int count = get_fitting_sizes(s, all_sizes, all_count, fit);
  if (count == 0) {
    *size_idx = -1;
    return;
  }
  for (int k = 0; k < count; k++) {
    if (fit[k] == *size_idx) return;
  }
  for (int k = 0; k < count; k++) {
    if (fit[k] == 1) {
      *size_idx = 1;
      return;
    }
  }
  *size_idx = fit[count - 1];
}

static uint64_t storage_swap_avail_mb(const StorageOpt *s, int migrate_is_fresh, int container_mb) {
  if (!s || !s->mounted) return 0;
  if (migrate_is_fresh) {
    uint64_t avail = storage_avail_mb(s);
    return (avail > (uint64_t)container_mb + 64ULL) ? (avail - (uint64_t)container_mb - 64ULL) : 0;
  }
  return (s->free_mb > 64ULL) ? (s->free_mb - 64ULL) : 0;
}

static int recommended_zram_mb(void) {
  return 256;
}

static int recommended_swap_mb(int mode_desktop, uint64_t swap_avail_mb) {
  if (!mode_desktop) return 0;
  if (swap_avail_mb >= 512ULL) return 512;
  if (swap_avail_mb >= 256ULL) return 256;
  return 0;
}

static int get_fitting_swaps(uint64_t swap_avail_mb, const int *all_swaps, int all_count, int *out_idx) {
  int count = 0;
  for (int i = 0; i < all_count; i++) {
    if (all_swaps[i] == 0 || swap_avail_mb >= (uint64_t)all_swaps[i]) {
      out_idx[count++] = i;
    }
  }
  return count;
}

static void ensure_valid_swap_idx(uint64_t swap_avail_mb, const int *all_swaps, int all_count, int *swap_idx) {
  int fit[4];
  int count = get_fitting_swaps(swap_avail_mb, all_swaps, all_count, fit);
  for (int k = 0; k < count; k++) {
    if (fit[k] == *swap_idx) return;
  }
  *swap_idx = 0;
}

/* =========================================================================
 * Wizard Chrome & Step Screens
 * ========================================================================= */
static void draw_wizard_chrome(int step, const char *subtitle) {
  static const char *const labels[8] = {"Welcome", "Wi-Fi", "Edition", "Storage", "Memory", "Account", "Extras", "Install"};
  clear_screen();
  draw_rect(0, 0, SCREEN_W, 64, MD3_DARK_SURFACE_CONTAINER_LOW);
  draw_rect(0, 64, SCREEN_W, 1, MD3_DARK_OUTLINE_VARIANT);
  draw_rounded_rect(20, 18, 6, 28, 3, MD3_DARK_PRIMARY);
  draw_text(36, 9, "LinuxOnVita Setup", MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_LG);
  int tw = measure_text(MD3_FONT_TITLE_LG, "LinuxOnVita Setup");
  draw_chip(36 + tw + 12, 13, "v2.0.0", MD3_DARK_PRIMARY_CONTAINER, MD3_DARK_ON_PRIMARY_CONTAINER);

  char sub[128];
  snprintf(sub, sizeof(sub), "Step %d of 8 - %s", step + 1, subtitle);
  draw_text(36, 41, sub, MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
  draw_stepper(76, labels, 8, step);
}

static int run_session_menu(void) {
  static const char *const titles[5] = {
    "Start Alpine Desktop",
    "Open Alpine CLI",
    "Run Setup Installer",
    "Reboot to VitaOS",
    "Power Off"
  };
  static const char *const subs[5] = {
    "Launch graphical desktop with GPU acceleration",
    "Drop directly into persistent Alpine Linux terminal",
    "Reconfigure edition, Wi-Fi, or Alpine storage container",
    "Exit Linux and return to PlayStation Vita LiveArea",
    "Safely sync filesystems and shut down console"
  };
  static const int exit_codes[5] = {10, 11, 12, 13, 14};
  int sel = 0;

  g_osk_active = 1;
  while (1) {
    clear_screen();
    draw_rect(0, 0, SCREEN_W, 64, MD3_DARK_SURFACE_CONTAINER_LOW);
    draw_rect(0, 64, SCREEN_W, 1, MD3_DARK_OUTLINE_VARIANT);
    draw_rounded_rect(20, 18, 6, 28, 3, MD3_DARK_PRIMARY);
    draw_text(36, 9, "LinuxOnVita Session", MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_LG);
    draw_text(36, 41, "Choose where to go next", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);

    for (int i = 0; i < 5; i++) {
      UiRect r = {140, 92 + i * 82, 680, 72};
      int is_sel = (i == sel);
      draw_card(&r, MD3_RADIUS_LG,
                is_sel ? MD3_DARK_SURFACE_CONTAINER_HIGH : MD3_DARK_SURFACE_CONTAINER,
                is_sel ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT,
                is_sel ? 2 : 1);
      if (is_sel) {
        draw_rounded_rect(r.x + 8, r.y + 14, 4, r.h - 28, 2, MD3_DARK_PRIMARY);
      }
      draw_text(r.x + 24, r.y + 13, titles[i], is_sel ? MD3_DARK_PRIMARY : MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_MD);
      draw_text(r.x + 24, r.y + 40, subs[i], MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      if (is_sel) {
        draw_keycap_right(r.x + r.w - 18, r.y + 25, "X", MD3_DARK_PRIMARY_CONTAINER, MD3_DARK_ON_PRIMARY_CONTAINER);
      }
    }

    draw_text_centered(SCREEN_W / 2, 512, "Use D-Pad or Touch to choose  |  Press X to launch",
                       MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
    fb_present();

    int tap = 0, tx = 0, ty = 0;
    UiButton btn = INP_NONE;
    poll_input(40, &tap, &tx, &ty, &btn);

    if (tap) {
      for (int i = 0; i < 5; i++) {
        UiRect r = {140, 92 + i * 82, 680, 72};
        if (hit_test(&r, tx, ty)) return exit_codes[i];
      }
    } else if (btn == INP_UP) {
      sel = (sel + 4) % 5;
    } else if (btn == INP_DOWN) {
      sel = (sel + 1) % 5;
    } else if (btn == INP_CROSS || btn == INP_START) {
      return exit_codes[sel];
    }
  }
}

typedef enum {
  MIGRATE_KEEP = 0,
  MIGRATE_UPGRADE = 1,
  MIGRATE_FRESH = 2
} MigrateMode;

typedef struct {
  const char *id;
  const char *title;
  const char *pkgs;
  int est_mb;
} ExtraBundle;

static void sanitize_username(char *s) {
  char out[64];
  size_t pos = 0;
  for (size_t i = 0; s[i] && pos + 1 < sizeof(out); i++) {
    unsigned char c = (unsigned char)s[i];
    if (isalnum(c) || c == '_' || c == '-') {
      out[pos++] = (char)tolower(c);
    }
  }
  out[pos] = '\0';
  if (!out[0] || strcmp(out, "root") == 0) {
    snprintf(s, 64, "vita");
  } else {
    snprintf(s, 64, "%s", out);
  }
}

static void fb_unblank_now(void) {
  int bfd = open("/sys/class/graphics/fb0/blank", O_WRONLY | O_NONBLOCK);
  if (bfd >= 0) {
    ssize_t w = write(bfd, "0\n", 2);
    (void)w;
    close(bfd);
  }
}

static void process_install_line(const char *line_in, int overwrite_last, int *install_pct,
                                 char *install_stage, size_t stage_sz,
                                 char *install_msg, size_t msg_sz,
                                 char log_lines[6][120]) {
  if (!line_in || !line_in[0]) return;
  if (strncmp(line_in, "PROGRESS ", 9) == 0) {
    int p = 0;
    char stg[32] = "";
    const char *msg_ptr = "";
    if (sscanf(line_in + 9, "%d %31s", &p, stg) >= 2) {
      const char *sp1 = strchr(line_in + 9, ' ');
      const char *sp2 = sp1 ? strchr(sp1 + 1, ' ') : NULL;
      if (sp2) msg_ptr = sp2 + 1;
      *install_pct = p;
      snprintf(install_stage, stage_sz, "%s", stg);
      snprintf(install_msg, msg_sz, "%s", msg_ptr);
    }
  } else {
    if (!overwrite_last || log_lines[5][0] == '\0') {
      for (int l = 0; l < 5; l++) memcpy(log_lines[l], log_lines[l + 1], sizeof(log_lines[l]));
    }
    snprintf(log_lines[5], sizeof(log_lines[5]), "%s", line_in);
  }
}

static void render_install_progress(const char *install_msg, const char *install_stage, int install_pct,
                                    int anim_tick, int elapsed_secs, char log_lines[6][120]) {
  draw_wizard_chrome(7, "Installing Alpine Linux");
  UiRect r_p = {24, 136, 912, 108};
  draw_card(&r_p, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);
  draw_text_clipped(44, 150, 790, install_msg, MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_MD);
  char pbuf[16];
  snprintf(pbuf, sizeof(pbuf), "%d%%", install_pct);
  draw_text_right(916, 150, pbuf, MD3_DARK_PRIMARY, MD3_FONT_TITLE_MD);

  draw_progress_bar(44, 190, 872, 10, (float)install_pct / 100.0f, MD3_DARK_SURFACE_CONTAINER_LOWEST, MD3_DARK_PRIMARY);
  int pulse_w = 96;
  int pulse_x = 44 + ((anim_tick * 14) % (872 + pulse_w)) - pulse_w;
  int vis_x0 = (pulse_x < 44) ? 44 : pulse_x;
  int vis_x1 = (pulse_x + pulse_w > 916) ? 916 : (pulse_x + pulse_w);
  if (vis_x1 > vis_x0) {
    draw_rounded_rect(vis_x0, 190, vis_x1 - vis_x0, 10, 5, MD3_RGBA(186, 214, 255, 95));
  }

  draw_text(44, 212, install_stage, MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
  char ebuf[48];
  snprintf(ebuf, sizeof(ebuf), "Elapsed %02d:%02d  |  Display awake", elapsed_secs / 60, elapsed_secs % 60);
  draw_text_right(916, 212, ebuf, MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);

  UiRect r_log = {24, 256, 912, 180};
  draw_card(&r_log, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER_LOWEST, MD3_DARK_OUTLINE_VARIANT, 1);
  draw_text(44, 268, "INSTALLER LOG", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
  for (int l = 0; l < 6; l++) {
    if (log_lines[l][0]) {
      draw_text_clipped(44, 294 + l * 22, 872, log_lines[l], MD3_DARK_ON_SURFACE, MD3_FONT_MONO_SM);
    }
  }
}

static int run_installer_wizard(void) {
  static const ExtraBundle desktop_bundles[8] = {
    {"games",     "3D & Handheld Games",      "quakespasm, supertux, luanti, sdl2",    350},
    {"emulators", "Emulation",                "retroarch, dosbox-staging",             350},
    {"browsers",  "Web Browsers",             "badwolf, dillo",                        320},
    {"ide",       "IDE & Dev Suite",          "geany, git, gcc, g++, cmake, python3",  420},
    {"creative",  "Creative & Media",         "gimp, mpv, ffmpeg",                     320},
    {"remote",    "Remote & System Monitor",  "remmina, htop, btop, fastfetch, ncdu",  120},
    {"webui",     "Web Management Portal",    "vita-webui (:8080 file transfer)",        1},
    {"gputools",  "GPU & VPN Diagnostics",    "vita-gpu-gui, vita-drm-test, vita-gl-test", 1}
  };
  static const ExtraBundle cli_bundles[8] = {
    {"dev",     "Developer Toolchain",    "git, gcc, g++, make, python3, musl-dev", 170},
    {"editors", "Multiplexer & Editors",  "tmux, neovim, micro, vim",                70},
    {"net",     "Network & Sysadmin",     "nmap, tcpdump, iperf3, bind-tools, jq",   25},
    {"monitor", "System Telemetry",       "htop, btop, fastfetch, ncdu, lsof",       10},
    {"vpn",     "VPN & Mesh",             "wireguard-tools, openssh, vita-tun",       5},
    {"docs",    "Terminal Web & Docs",    "links, w3m, mandoc, man-pages",           10},
    {"webui",   "Web Management Portal",  "vita-webui (:8080 file transfer)",         1},
    {"gputools","GPU & Display Diagnostics","vita-drm-test, vita-gl-test",            1}
  };

  char hw_model[128], hw_cpu[64], hw_ram[64];
  int gpu_ok = 0, wifi_hw_ok = 0;
  read_hw_info(hw_model, sizeof(hw_model), hw_cpu, sizeof(hw_cpu), hw_ram, sizeof(hw_ram), &gpu_ok, &wifi_hw_ok);

  int wifi_conn = 0, eth_conn = 0;
  char wifi_ssid[96], wifi_ip[64], eth_ip[64];
  query_wifi_status(&wifi_conn, wifi_ssid, sizeof(wifi_ssid), wifi_ip, sizeof(wifi_ip));
  query_eth_status(&eth_conn, eth_ip, sizeof(eth_ip));

  WifiNet nets[12];
  int net_count = 0, net_sel = 0, scanned_once = 0;
  int wifi_focus_continue = 0;
  char wifi_status_note[128] = "";

  int mode_desktop = 1; /* 1 = Desktop, 0 = CLI */
  StorageOpt stor[2];
  refresh_storage(stor);
  int stor_sel = stor[0].mounted ? 0 : (stor[1].mounted ? 1 : 0);

  static const int size_opts[4] = {1024, 2048, 4096, 8192};
  int size_idx = 1; /* 2 GB default */
  ensure_valid_size_idx(&stor[stor_sel], size_opts, 4, &size_idx);
  MigrateMode migrate_mode = MIGRATE_UPGRADE;

  static const int zram_opts[5] = {0, 128, 256, 384, 512};
  static const int swap_opts[4] = {0, 256, 512, 1024};
  int mem_custom = 0;
  int zram_idx = 2; /* 256 MB default */
  int swap_idx = 2; /* 512 MB default */
  int mem_row = 0;  /* 0 = ZRAM, 1 = Swapfile */

  char user_buf[64] = "vita";
  char user_pass_buf[64] = "vita";
  char host_buf[64] = "vita";
  int enable_sudo = 1;

  int extra_sel[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  int extra_cursor = 0;

  int install_started = 0, install_done = 0, install_ok = 0, install_pct = 0;
  char install_stage[32] = "storage";
  char install_msg[160] = "Preparing installation...";
  char log_lines[6][120];
  memset(log_lines, 0, sizeof(log_lines));

  int step = 0;
  UiRect r_prev = {24, 452, 232, 70};
  UiRect r_next = {656, 452, 280, 70};
  UiRect r_rescan = {780, 146, 136, 36};

  g_osk_active = 1;
  while (1) {
    if (step == 1 && !scanned_once) {
      query_wifi_status(&wifi_conn, wifi_ssid, sizeof(wifi_ssid), wifi_ip, sizeof(wifi_ip));
      query_eth_status(&eth_conn, eth_ip, sizeof(eth_ip));
      draw_wizard_chrome(1, "Wi-Fi Connection");
      UiRect r_wait = {24, 136, 912, 300};
      draw_card(&r_wait, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);
      draw_text_centered(SCREEN_W / 2, 268, "Scanning nearby Wi-Fi networks...", MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_MD);
      fb_present();
      net_count = scan_wifi_networks(nets, 12);
      scanned_once = 1;
      net_sel = 0;
      wifi_focus_continue = (wifi_conn || eth_conn || net_count == 0) ? 1 : 0;
    }
    int net_online = wifi_conn || eth_conn;

    if (step == 7 && !install_started) {
      install_started = 1;
      const char *act_str = "fresh";
      if (stor[stor_sel].has_img) {
        act_str = (migrate_mode == MIGRATE_KEEP) ? "keep"
                : (migrate_mode == MIGRATE_UPGRADE ? "upgrade" : "fresh");
      }

      int is_fresh = (!stor[stor_sel].has_img || migrate_mode == MIGRATE_FRESH);
      int cont_mb = (size_idx >= 0 && size_idx < 4) ? size_opts[size_idx] : 2048;
      uint64_t sw_avail = storage_swap_avail_mb(&stor[stor_sel], is_fresh, cont_mb);
      ensure_valid_swap_idx(sw_avail, swap_opts, 4, &swap_idx);
      int final_zram_mb = mem_custom ? zram_opts[zram_idx] : recommended_zram_mb();
      int final_swap_mb = mem_custom ? swap_opts[swap_idx] : recommended_swap_mb(mode_desktop, sw_avail);

      char extras_csv[128] = "";
      const ExtraBundle *bundles = mode_desktop ? desktop_bundles : cli_bundles;
      for (int i = 0; i < 8; i++) {
        if (extra_sel[i]) {
          if (extras_csv[0]) strncat(extras_csv, ",", sizeof(extras_csv) - strlen(extras_csv) - 1);
          strncat(extras_csv, bundles[i].id, sizeof(extras_csv) - strlen(extras_csv) - 1);
        }
      }

      char hq[160], uq[160], pq[160], eq[256], cmd[1024];
      shell_quote(host_buf, hq, sizeof(hq));
      shell_quote(user_buf, uq, sizeof(uq));
      shell_quote(user_pass_buf, pq, sizeof(pq));
      shell_quote(extras_csv, eq, sizeof(eq));
      snprintf(cmd, sizeof(cmd),
               "/usr/bin/vita-alpine-install --action %s --mode %s --dir %s --size %d --zram %d --swap %d --hostname %s --user %s --user-pass %s --sudo %d --extras %s 2>&1",
               act_str,
               mode_desktop ? "desktop" : "cli",
               stor[stor_sel].path,
               cont_mb,
               final_zram_mb,
               final_swap_mb,
               hq, uq, pq, enable_sudo ? 1 : 0, eq);

      FILE *fp = popen(cmd, "r");
      if (!fp) {
        install_done = 1;
        install_ok = 0;
        snprintf(install_msg, sizeof(install_msg), "Failed to launch vita-alpine-install.");
      } else {
        int fd = fileno(fp);
        int fl = fcntl(fd, F_GETFL, 0);
        if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);

        time_t start_ts = time(NULL);
        time_t last_unblank = start_ts;
        int anim_tick = 0;
        char line[512];
        int line_len = 0;
        int last_was_cr = 0;
        int eof = 0;

        render_install_progress(install_msg, install_stage, install_pct, anim_tick, 0, log_lines);
        fb_present();

        while (!eof) {
          struct pollfd pfd;
          pfd.fd = fd;
          pfd.events = POLLIN;
          pfd.revents = 0;
          int pr = poll(&pfd, 1, 100);
          if (pr > 0 && (pfd.revents & (POLLIN | POLLHUP | POLLERR))) {
            char rbuf[512];
            for (;;) {
              ssize_t nr = read(fd, rbuf, sizeof(rbuf));
              if (nr > 0) {
                for (ssize_t idx = 0; idx < nr; idx++) {
                  char ch = rbuf[idx];
                  if (ch == '\n' || ch == '\r') {
                    line[line_len] = '\0';
                    process_install_line(line, last_was_cr, &install_pct, install_stage, sizeof(install_stage),
                                         install_msg, sizeof(install_msg), log_lines);
                    last_was_cr = (ch == '\r') ? 1 : 0;
                    line_len = 0;
                  } else if (ch == '\b') {
                    if (line_len > 0) line_len--;
                  } else if (ch == '\t') {
                    for (int sp = 0; sp < 2 && line_len < (int)sizeof(line) - 1; sp++) {
                      line[line_len++] = ' ';
                    }
                  } else if ((unsigned char)ch >= 32 && line_len < (int)sizeof(line) - 1) {
                    line[line_len++] = ch;
                  }
                }
              } else if (nr == 0) {
                eof = 1;
                break;
              } else {
                if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                eof = 1;
                break;
              }
            }
          }

          if (eof && line_len > 0) {
            line[line_len] = '\0';
            process_install_line(line, last_was_cr, &install_pct, install_stage, sizeof(install_stage),
                                 install_msg, sizeof(install_msg), log_lines);
            line_len = 0;
          }

          time_t now = time(NULL);
          if (now - last_unblank >= 15) {
            fb_unblank_now();
            last_unblank = now;
          }
          anim_tick++;
          render_install_progress(install_msg, install_stage, install_pct, anim_tick, (int)(now - start_ts), log_lines);
          fb_present();
        }

        int rc = pclose(fp);
        install_done = 1;
        install_ok = (WIFEXITED(rc) && WEXITSTATUS(rc) == 0);
        if (install_ok) install_pct = 100;
      }
    }

    /* Render current step */
    if (step == 0) {
      draw_wizard_chrome(0, "Welcome & Hardware Check");
      UiRect r_l = {24, 136, 444, 300};
      draw_card(&r_l, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);
      draw_text(44, 154, "Welcome to LinuxOnVita", MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_MD);
      draw_text(44, 188, "Set up Alpine Linux directly on your PlayStation Vita.", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      draw_text(44, 212, "Once setup completes, your console boots straight into", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      draw_text(44, 234, "your Alpine Desktop or CLI environment.", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);

      UiRect r_box = {44, 272, 404, 144};
      draw_card(&r_box, MD3_RADIUS_MD, MD3_DARK_SURFACE_CONTAINER_HIGH, MD3_DARK_OUTLINE_VARIANT, 1);
      draw_text(60, 286, "Guided First-Launch Setup", MD3_DARK_PRIMARY, MD3_FONT_LABEL_LG);
      draw_text(60, 312, "1. Connect Wi-Fi (needed for Desktop packages)", MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(60, 336, "2. Choose Alpine Desktop or Alpine CLI", MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(60, 360, "3. Pick storage, container size, and hostname", MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(60, 384, "4. Provision Alpine and launch automatically", MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);

      UiRect r_r = {484, 136, 452, 300};
      draw_card(&r_r, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);
      draw_text(504, 154, "HARDWARE CHECK", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
      struct {
        const char *k, *v, *c;
        uint32_t bg, fg;
      } rows[4] = {
        {"Console", hw_model, "Detected", MD3_DARK_TERTIARY_CONTAINER, MD3_DARK_ON_TERTIARY_CONTAINER},
        {"Processor & Memory", hw_ram, hw_cpu, MD3_DARK_PRIMARY_CONTAINER, MD3_DARK_ON_PRIMARY_CONTAINER},
        {"SGX543 GPU & KMS", gpu_ok ? "vita-drm online" : "framebuffer fallback", gpu_ok ? "Ready" : "Basic",
          gpu_ok ? MD3_DARK_TERTIARY_CONTAINER : MD3_DARK_WARNING_CONTAINER,
          gpu_ok ? MD3_DARK_ON_TERTIARY_CONTAINER : MD3_DARK_ON_WARNING_CONTAINER},
        {"Wi-Fi Hardware", wifi_hw_ok ? "Marvell SD8787 (mlan0)" : "No wireless adapter", wifi_hw_ok ? "Ready" : "Offline",
          wifi_hw_ok ? MD3_DARK_TERTIARY_CONTAINER : MD3_DARK_WARNING_CONTAINER,
          wifi_hw_ok ? MD3_DARK_ON_TERTIARY_CONTAINER : MD3_DARK_ON_WARNING_CONTAINER}
      };
      for (int i = 0; i < 4; i++) {
        int ry = 184 + i * 60;
        draw_text(504, ry, rows[i].k, MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
        draw_text_clipped(504, ry + 18, 280, rows[i].v, MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
        draw_chip_right(916, ry + 8, rows[i].c, rows[i].bg, rows[i].fg);
        if (i < 3) draw_rect(504, ry + 48, 412, 1, MD3_DARK_OUTLINE_VARIANT);
      }

      draw_button(&r_prev, "Reboot to VitaOS", "Return to LiveArea", "O", BTN_STYLE_OUTLINED, 0);
      draw_button(&r_next, "Get Started", "Configure Wi-Fi", "X", BTN_STYLE_FILLED_PRIMARY, 0);
    } else if (step == 1) {
      draw_wizard_chrome(1, "Wi-Fi Connection");
      UiRect r_stat = {24, 136, 912, 56};
      draw_card(&r_stat, MD3_RADIUS_LG,
                net_online ? MD3_DARK_TERTIARY_CONTAINER : MD3_DARK_SURFACE_CONTAINER,
                MD3_DARK_OUTLINE_VARIANT, net_online ? 0 : 1);
      draw_icon_status(52, 164, net_online ? ICON_CHECK : ICON_INFO,
                       net_online ? MD3_DARK_TERTIARY : MD3_DARK_SURFACE_CONTAINER_HIGHEST,
                       net_online ? MD3_DARK_ON_TERTIARY : MD3_DARK_ON_SURFACE);
      char wtxt[192];
      if (wifi_conn && eth_conn)
        snprintf(wtxt, sizeof(wtxt), "Online: Wi-Fi (%s) & Ethernet (%s)", wifi_ssid, eth_ip);
      else if (eth_conn)
        snprintf(wtxt, sizeof(wtxt), "Ethernet connected (%s) - Online! You can skip Wi-Fi.", eth_ip);
      else if (wifi_conn)
        snprintf(wtxt, sizeof(wtxt), "Connected to Wi-Fi: %s (%s)", wifi_ssid, wifi_ip);
      else
        snprintf(wtxt, sizeof(wtxt), "%s", wifi_status_note[0] ? wifi_status_note : "Select a Wi-Fi network below to connect");
      draw_text_clipped(78, 154, 680, wtxt, net_online ? MD3_DARK_ON_TERTIARY_CONTAINER : MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_MD);
      draw_button(&r_rescan, "Rescan", NULL, "[]", BTN_STYLE_COMPACT_TONAL, 0);

      UiRect r_list = {24, 204, 912, 234};
      draw_card(&r_list, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);
      if (net_count == 0) {
        draw_text_centered(SCREEN_W / 2, 310, "No Wi-Fi networks found. Press [] or tap Rescan.", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      } else {
        int page_start = (net_sel / 5) * 5;
        for (int idx = 0; idx < 5 && page_start + idx < net_count; idx++) {
          int i = page_start + idx;
          UiRect rr = {38, 216 + idx * 42, 884, 38};
          int is_sel = (!wifi_focus_continue && i == net_sel);
          draw_card(&rr, MD3_RADIUS_MD,
                    is_sel ? MD3_DARK_SURFACE_CONTAINER_HIGH : MD3_DARK_SURFACE_CONTAINER_LOW,
                    is_sel ? MD3_DARK_PRIMARY : MD3_RGBA(0, 0, 0, 0), is_sel ? 2 : 0);
          draw_text_clipped(rr.x + 14, rr.y + 9, 540, nets[i].ssid,
                            is_sel ? MD3_DARK_PRIMARY : MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
          int rx = rr.x + rr.w - 12;
          char rssi_buf[24];
          snprintf(rssi_buf, sizeof(rssi_buf), "%d dBm", nets[i].rssi);
          int cw = draw_chip_right(rx, rr.y + 8, rssi_buf, MD3_DARK_SURFACE_CONTAINER_HIGHEST, MD3_DARK_ON_SURFACE_VARIANT);
          draw_chip_right(rx - cw - 8, rr.y + 8, nets[i].sec, MD3_DARK_SECONDARY_CONTAINER, MD3_DARK_ON_SECONDARY_CONTAINER);
        }
      }

      draw_text_centered(SCREEN_W / 2, 488,
                         wifi_focus_continue ? "Press X / Enter to continue  |  Up / Left: Wi-Fi list"
                                             : "X / Enter: Connect  |  Right / START: Continue",
                         MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
      draw_button(&r_prev, "Back", "Hardware check", "O", BTN_STYLE_TONAL, 0);
      draw_button(&r_next,
                  wifi_conn ? "Continue" : (eth_conn ? "Continue (Ethernet)" : "Skip (Offline)"),
                  "Choose Linux edition",
                  wifi_focus_continue ? "X" : "START",
                  BTN_STYLE_FILLED_PRIMARY, wifi_focus_continue);
    } else if (step == 2) {
      draw_wizard_chrome(2, "Choose Your Edition");
      UiRect c0 = {24, 136, 444, 300};
      UiRect c1 = {492, 136, 444, 300};
      draw_card(&c0, MD3_RADIUS_LG, mode_desktop ? MD3_DARK_SURFACE_CONTAINER_HIGH : MD3_DARK_SURFACE_CONTAINER,
                mode_desktop ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT, mode_desktop ? 2 : 1);
      draw_text(46, 156, "Alpine Desktop", mode_desktop ? MD3_DARK_PRIMARY : MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_LG);
      draw_chip_right(446, 158, "Recommended", MD3_DARK_PRIMARY_CONTAINER, MD3_DARK_ON_PRIMARY_CONTAINER);
      draw_text(46, 198, "Minimal XFCE4 desktop with MD3 Cobalt theme", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      draw_text(46, 220, "and SGX543MP4+ 2D/3D GPU acceleration.", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      draw_text(46, 260, "- Touch-tuned XFCE4 panel & Whisker Menu", MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(46, 286, "- Thunar files, terminal, browser & video", MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(46, 312, "- Hardware OpenGL ES 2.0 & desktop OpenGL", MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(46, 348, "Requires internet (~370 MB installed)", MD3_DARK_WARNING, MD3_FONT_LABEL_SM);

      draw_card(&c1, MD3_RADIUS_LG, !mode_desktop ? MD3_DARK_SURFACE_CONTAINER_HIGH : MD3_DARK_SURFACE_CONTAINER,
                !mode_desktop ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT, !mode_desktop ? 2 : 1);
      draw_text(514, 156, "Alpine CLI", !mode_desktop ? MD3_DARK_PRIMARY : MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_LG);
      draw_chip_right(914, 158, "Minimal", MD3_DARK_SECONDARY_CONTAINER, MD3_DARK_ON_SECONDARY_CONTAINER);
      draw_text(514, 198, "Fast persistent Alpine Linux console with", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      draw_text(514, 220, "on-screen touch keyboard and D-pad shell.", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      draw_text(514, 260, "- Boots straight to persistent Alpine shell", MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(514, 286, "- Full apk package manager & SSH access", MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(514, 312, "- Lowest memory & storage footprint", MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(514, 348, "Works offline or online", MD3_DARK_TERTIARY, MD3_FONT_LABEL_SM);

      draw_button(&r_prev, "Back", "Wi-Fi setup", "O", BTN_STYLE_TONAL, 0);
      draw_button(&r_next, "Continue", "Select storage", "X", BTN_STYLE_FILLED_PRIMARY, 0);
    } else if (step == 3) {
      draw_wizard_chrome(3, "Storage & Upgrade Strategy");
      for (int i = 0; i < 2; i++) {
        UiRect rc = {24, 136 + i * 64, 448, 56};
        int is_sel = (i == stor_sel);
        draw_card(&rc, MD3_RADIUS_LG, is_sel ? MD3_DARK_SURFACE_CONTAINER_HIGH : MD3_DARK_SURFACE_CONTAINER,
                  is_sel ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT, is_sel ? 2 : 1);
        draw_text(40, rc.y + 8, stor[i].label,
                  is_sel ? MD3_DARK_PRIMARY : MD3_DARK_ON_SURFACE, MD3_FONT_LABEL_LG);
        draw_chip_right(458, rc.y + 8, stor[i].mounted ? "Mounted" : "Unmounted",
                        stor[i].mounted ? MD3_DARK_TERTIARY_CONTAINER : MD3_DARK_ERROR_CONTAINER,
                        stor[i].mounted ? MD3_DARK_ON_TERTIARY_CONTAINER : MD3_DARK_ON_ERROR_CONTAINER);
        char sbuf[96];
        if (stor[i].mounted) {
          snprintf(sbuf, sizeof(sbuf), "%llu MB free / %llu MB  |  %s",
                   (unsigned long long)stor[i].free_mb, (unsigned long long)stor[i].total_mb,
                   stor[i].has_img ? "alpine.img found" : "No image");
        } else {
          snprintf(sbuf, sizeof(sbuf), "Partition not mounted");
        }
        draw_text(40, rc.y + 32, sbuf, MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
      }

      int m_y0 = 268;
      int m_step = 56;
      int m_h = 50;
      if (stor[stor_sel].has_img) {
        static const char *const m_titles[3] = {
          "Keep Current As-Is",
          "Upgrade Current (Recommended)",
          "Delete & Fresh Install"
        };
        for (int m = 0; m < 3; m++) {
          UiRect rm = {24, m_y0 + m * m_step, 448, m_h};
          int is_m = ((int)migrate_mode == m);
          draw_card(&rm, MD3_RADIUS_MD, is_m ? MD3_DARK_PRIMARY_CONTAINER : MD3_DARK_SURFACE_CONTAINER,
                    is_m ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT, is_m ? 2 : 1);
          draw_text(42, rm.y + (m_h - 18) / 2, m_titles[m],
                    is_m ? MD3_DARK_ON_PRIMARY_CONTAINER : MD3_DARK_ON_SURFACE, MD3_FONT_LABEL_LG);
        }
      } else {
        UiRect r_new = {24, m_y0, 448, 436 - m_y0};
        draw_card(&r_new, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);
        draw_text(44, m_y0 + 18, "Fresh Installation", MD3_DARK_PRIMARY, MD3_FONT_TITLE_MD);
        draw_text(44, m_y0 + 48, "No existing alpine.img found on this drive.", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        draw_text(44, m_y0 + 72, "A new ext4 container will be created cleanly.", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      }

      UiRect r_sz = {488, 136, 448, 300};
      draw_card(&r_sz, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);
      if (stor[stor_sel].has_img && migrate_mode == MIGRATE_KEEP) {
        draw_text(508, 156, "KEEP CURRENT SETUP AS-IS", MD3_DARK_TERTIARY, MD3_FONT_LABEL_SM);
        draw_text(508, 184, "Preserve Existing Setup", MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_MD);
        draw_text(508, 218, "- Leaves existing apps and user files untouched", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        draw_text(508, 244, "- Skips user creation and extra software steps", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        draw_text(508, 270, "- Writes v2.0 boot.conf for direct Alpine boot", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        draw_text(508, 310, "Tip: Use Upgrade Current to refresh GPU drivers.", MD3_DARK_PRIMARY, MD3_FONT_LABEL_SM);
      } else if (stor[stor_sel].has_img && migrate_mode == MIGRATE_UPGRADE) {
        draw_text(508, 156, "WHAT WILL BE UPGRADED / CHANGED", MD3_DARK_PRIMARY, MD3_FONT_LABEL_SM);
        draw_text(508, 184, "Non-Destructive Container Upgrade", MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_MD);
        draw_text(508, 218, "- Keeps your personal files and installed apk packages", MD3_DARK_TERTIARY, MD3_FONT_BODY_MD);
        draw_text(508, 244, "- Updates SGX543 2D/3D GPU drivers and vita_drv.so", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        draw_text(508, 270, "- Adds normal user account and sudoers config", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        draw_text(508, 296, "- Refreshes apk repos and desktop/CLI configs", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        draw_text(508, 322, "- Installs any optional extra software you pick next", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      } else {
        int fit_idx[4];
        int fit_count = get_fitting_sizes(&stor[stor_sel], size_opts, 4, fit_idx);
        ensure_valid_size_idx(&stor[stor_sel], size_opts, 4, &size_idx);
        uint64_t avail_mb = storage_avail_mb(&stor[stor_sel]);
        char abuf[48];
        if (avail_mb >= 1024ULL) {
          snprintf(abuf, sizeof(abuf), "%.1f GB available", (double)avail_mb / 1024.0);
        } else {
          snprintf(abuf, sizeof(abuf), "%llu MB available", (unsigned long long)avail_mb);
        }
        draw_text(508, 154, "CONTAINER SIZE", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
        draw_text_right(916, 154, abuf, MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);

        if (fit_count > 0) {
          for (int k = 0; k < fit_count; k++) {
            int idx = fit_idx[k];
            UiRect rb = {508 + (k % 2) * 204, 184 + (k / 2) * 58, 192, 48};
            int is_sel = (idx == size_idx);
            char slbl[24];
            snprintf(slbl, sizeof(slbl), "%d GB", size_opts[idx] / 1024);
            draw_card(&rb, MD3_RADIUS_MD, is_sel ? MD3_DARK_PRIMARY_CONTAINER : MD3_DARK_SURFACE_CONTAINER_HIGH,
                      is_sel ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT, is_sel ? 2 : 1);
            draw_text_centered(rb.x + rb.w / 2, rb.y + 15, slbl,
                               is_sel ? MD3_DARK_ON_PRIMARY_CONTAINER : MD3_DARK_ON_SURFACE, MD3_FONT_LABEL_LG);
          }
        } else {
          draw_chip(508, 196, "Insufficient free space (< 1 GB)", MD3_DARK_ERROR_CONTAINER, MD3_DARK_ON_ERROR_CONTAINER);
          draw_text(508, 240, "Select another mount or free up space.", MD3_DARK_ERROR, MD3_FONT_BODY_MD);
        }
        if (stor[stor_sel].has_img) {
          draw_chip(508, 316, "Warning: Deletes old alpine.img", MD3_DARK_ERROR_CONTAINER, MD3_DARK_ON_ERROR_CONTAINER);
          draw_text(508, 352, "Existing container data will be erased.", MD3_DARK_ERROR, MD3_FONT_BODY_MD);
        } else if (fit_count > 0) {
          draw_text(508, 326, "Creates persistent ext4 alpine.img", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        }
      }

      int can_continue = stor[stor_sel].mounted && ((stor[stor_sel].has_img && migrate_mode != MIGRATE_FRESH) || size_idx >= 0);
      draw_button(&r_prev, "Back", "Choose edition", "O", BTN_STYLE_TONAL, 0);
      draw_button(&r_next,
                  (stor[stor_sel].has_img && migrate_mode == MIGRATE_KEEP) ? "Apply & Finish" : "Continue",
                  (stor[stor_sel].has_img && migrate_mode == MIGRATE_KEEP) ? "Write boot config" : "Configure ZRAM & swap",
                  "X", can_continue ? BTN_STYLE_FILLED_PRIMARY : BTN_STYLE_TONAL, 0);
    } else if (step == 4) {
      draw_wizard_chrome(4, "Memory & Swap");
      int is_fresh = (!stor[stor_sel].has_img || migrate_mode == MIGRATE_FRESH);
      int cont_mb = (size_idx >= 0 && size_idx < 4) ? size_opts[size_idx] : 2048;
      uint64_t sw_avail = storage_swap_avail_mb(&stor[stor_sel], is_fresh, cont_mb);
      int rec_zram = recommended_zram_mb();
      int rec_swap = recommended_swap_mb(mode_desktop, sw_avail);
      int sfit[4];
      int sfit_cnt = get_fitting_swaps(sw_avail, swap_opts, 4, sfit);
      ensure_valid_swap_idx(sw_avail, swap_opts, 4, &swap_idx);

      UiRect r_rec = {24, 136, 420, 140};
      UiRect r_cus = {24, 292, 420, 140};
      draw_card(&r_rec, MD3_RADIUS_LG,
                !mem_custom ? MD3_DARK_SURFACE_CONTAINER_HIGH : MD3_DARK_SURFACE_CONTAINER,
                !mem_custom ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT, !mem_custom ? 2 : 1);
      draw_text(44, 152, "Recommended", !mem_custom ? MD3_DARK_PRIMARY : MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_LG);
      draw_chip_right(426, 154, "Default", MD3_DARK_PRIMARY_CONTAINER, MD3_DARK_ON_PRIMARY_CONTAINER);
      char rec_line1[64], rec_line2[64];
      snprintf(rec_line1, sizeof(rec_line1), "ZRAM: %d MB (LZ4 compressed in RAM)", rec_zram);
      if (rec_swap > 0) snprintf(rec_line2, sizeof(rec_line2), "Swapfile: %d MB on %s", rec_swap, stor_sel == 0 ? "ux0" : "ur0");
      else snprintf(rec_line2, sizeof(rec_line2), "Swapfile: Off (minimal SD wear)");
      draw_text(44, 194, rec_line1, MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(44, 218, rec_line2, MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(44, 246, "Auto-tuned for PS Vita 512 MB RAM", MD3_DARK_TERTIARY, MD3_FONT_LABEL_SM);

      draw_card(&r_cus, MD3_RADIUS_LG,
                mem_custom ? MD3_DARK_SURFACE_CONTAINER_HIGH : MD3_DARK_SURFACE_CONTAINER,
                mem_custom ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT, mem_custom ? 2 : 1);
      draw_text(44, 308, "Custom Settings", mem_custom ? MD3_DARK_PRIMARY : MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_LG);
      draw_chip_right(426, 310, "Manual", MD3_DARK_SECONDARY_CONTAINER, MD3_DARK_ON_SECONDARY_CONTAINER);
      draw_text(44, 350, "Choose your own compressed ZRAM pool", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      draw_text(44, 374, "and storage swapfile size.", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
      draw_text(44, 402, "Press [] or tap here to customize", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);

      UiRect r_det = {464, 136, 472, 296};
      draw_card(&r_det, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);

      if (!mem_custom) {
        draw_text(484, 154, "RECOMMENDED MEMORY PROFILE", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
        char c1[48], c2[48];
        snprintf(c1, sizeof(c1), "ZRAM (Prio 100): %d MB LZ4", rec_zram);
        if (rec_swap > 0) snprintf(c2, sizeof(c2), "Swapfile (Prio 10): %d MB", rec_swap);
        else snprintf(c2, sizeof(c2), "Swapfile: Off");
        draw_chip(484, 186, c1, MD3_DARK_PRIMARY_CONTAINER, MD3_DARK_ON_PRIMARY_CONTAINER);
        draw_chip(484, 224, c2,
                  rec_swap > 0 ? MD3_DARK_TERTIARY_CONTAINER : MD3_DARK_SURFACE_CONTAINER_HIGHEST,
                  rec_swap > 0 ? MD3_DARK_ON_TERTIARY_CONTAINER : MD3_DARK_ON_SURFACE_VARIANT);
        draw_text(484, 272, "- ZRAM compresses idle memory pages in RAM", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        draw_text(484, 296, "  for fast multitasking with zero SD card wear.", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        draw_text(484, 330, "- Storage swapfile acts as an overflow safety", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        draw_text(484, 354, "  net for heavy Desktop apps & compilers.", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
        draw_text(484, 392, "Persists automatically across every reboot.", MD3_DARK_TERTIARY, MD3_FONT_LABEL_SM);
      } else {
        draw_text(484, 154, "COMPRESSED ZRAM (IN RAM)",
                  mem_row == 0 ? MD3_DARK_PRIMARY : MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
        for (int i = 0; i < 5; i++) {
          UiRect rb = {484 + i * 88, 184, 80, 48};
          int is_sel = (i == zram_idx);
          char zlbl[16];
          if (zram_opts[i] == 0) snprintf(zlbl, sizeof(zlbl), "Off");
          else snprintf(zlbl, sizeof(zlbl), "%dM", zram_opts[i]);
          draw_card(&rb, MD3_RADIUS_MD, is_sel ? MD3_DARK_PRIMARY_CONTAINER : MD3_DARK_SURFACE_CONTAINER_HIGH,
                    is_sel ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT, is_sel ? 2 : 1);
          draw_text_centered(rb.x + rb.w / 2, rb.y + 15, zlbl,
                             is_sel ? MD3_DARK_ON_PRIMARY_CONTAINER : MD3_DARK_ON_SURFACE, MD3_FONT_LABEL_LG);
        }

        draw_text(484, 266, "STORAGE SWAPFILE",
                  mem_row == 1 ? MD3_DARK_PRIMARY : MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
        char fbuf[40];
        if (sw_avail >= 1024ULL) snprintf(fbuf, sizeof(fbuf), "%.1f GB free", (double)sw_avail / 1024.0);
        else snprintf(fbuf, sizeof(fbuf), "%llu MB free", (unsigned long long)sw_avail);
        draw_text_right(916, 266, fbuf, MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);

        for (int k = 0; k < sfit_cnt; k++) {
          int idx = sfit[k];
          UiRect rb = {484 + k * 108, 296, 100, 48};
          int is_sel = (idx == swap_idx);
          char slbl[16];
          if (swap_opts[idx] == 0) snprintf(slbl, sizeof(slbl), "Off");
          else if (swap_opts[idx] >= 1024) snprintf(slbl, sizeof(slbl), "%d GB", swap_opts[idx] / 1024);
          else snprintf(slbl, sizeof(slbl), "%dM", swap_opts[idx]);
          draw_card(&rb, MD3_RADIUS_MD, is_sel ? MD3_DARK_PRIMARY_CONTAINER : MD3_DARK_SURFACE_CONTAINER_HIGH,
                    is_sel ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT, is_sel ? 2 : 1);
          draw_text_centered(rb.x + rb.w / 2, rb.y + 15, slbl,
                             is_sel ? MD3_DARK_ON_PRIMARY_CONTAINER : MD3_DARK_ON_SURFACE, MD3_FONT_LABEL_LG);
        }
        draw_text(484, 368, "D-Pad Up/Down switches row  |  Left/Right picks size", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
        draw_text(484, 392, "Saved to boot.conf and restored every boot.", MD3_DARK_TERTIARY, MD3_FONT_LABEL_SM);
      }

      draw_button(&r_prev, "Back", "Storage settings", "O", BTN_STYLE_TONAL, 0);
      draw_button(&r_next, "Continue", "Create user account", "X", BTN_STYLE_FILLED_PRIMARY, 0);
    } else if (step == 5) {
      draw_wizard_chrome(5, "Account & System");
      UiRect r_u  = {24, 136, 444, 140};
      UiRect r_pw = {492, 136, 444, 140};
      UiRect r_h  = {24, 292, 444, 140};
      UiRect r_su = {492, 292, 444, 140};

      draw_card(&r_u, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);
      draw_text(44, 152, "Linux Username (Standard User)", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
      draw_text(44, 180, user_buf, MD3_DARK_PRIMARY, MD3_FONT_TITLE_LG);
      draw_text(44, 222, "Tap here or press [] to edit username", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);

      draw_card(&r_pw, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);
      draw_text(512, 152, "User Password", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
      draw_text(512, 180, user_pass_buf[0] ? "******** (Set)" : "Not set",
                user_pass_buf[0] ? MD3_DARK_TERTIARY : MD3_DARK_WARNING, MD3_FONT_TITLE_MD);
      draw_text(512, 222, "Tap here or press /\\ to change password", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);

      draw_card(&r_h, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);
      draw_text(44, 308, "Device Hostname", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
      draw_text(44, 336, host_buf, MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_LG);
      draw_text(44, 378, "Tap here to edit network hostname", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);

      draw_card(&r_su, MD3_RADIUS_LG,
                enable_sudo ? MD3_DARK_SURFACE_CONTAINER_HIGH : MD3_DARK_SURFACE_CONTAINER,
                enable_sudo ? MD3_DARK_PRIMARY : MD3_DARK_OUTLINE_VARIANT, enable_sudo ? 2 : 1);
      draw_text(512, 308, "Administrator (sudo) Access", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
      draw_chip_right(916, 304, enable_sudo ? "Enabled" : "Disabled",
                      enable_sudo ? MD3_DARK_TERTIARY_CONTAINER : MD3_DARK_SURFACE_CONTAINER_HIGHEST,
                      enable_sudo ? MD3_DARK_ON_TERTIARY_CONTAINER : MD3_DARK_ON_SURFACE_VARIANT);
      draw_text(512, 340, enable_sudo
                ? (user_pass_buf[0] ? "Sudo uses the account password" : "New accounts get passwordless sudo")
                : "Standard non-admin user only",
                MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
      draw_text(512, 378, "Tap here or press SEL to toggle sudoers", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);

      draw_button(&r_prev, "Back", "Memory & swap", "O", BTN_STYLE_TONAL, 0);
      draw_button(&r_next, "Continue", "Optional extra software", "X", BTN_STYLE_FILLED_PRIMARY, 0);
    } else if (step == 6) {
      draw_wizard_chrome(6, mode_desktop ? "Optional Desktop Software" : "Optional CLI Software");
      const ExtraBundle *bundles = mode_desktop ? desktop_bundles : cli_bundles;

      int total_est_mb = 0;
      int sel_count = 0;
      for (int i = 0; i < 8; i++) {
        if (extra_sel[i]) {
          total_est_mb += bundles[i].est_mb;
          sel_count++;
        }
        int col = i % 2;
        int row = i / 2;
        UiRect rc = {24 + col * 468, 130 + row * 78, 444, 70};
        int is_on = extra_sel[i];
        int is_cur = (i == extra_cursor);
        draw_card(&rc, MD3_RADIUS_LG,
                  is_on ? MD3_DARK_SURFACE_CONTAINER_HIGH : MD3_DARK_SURFACE_CONTAINER,
                  is_cur ? MD3_DARK_PRIMARY : (is_on ? MD3_DARK_TERTIARY : MD3_DARK_OUTLINE_VARIANT),
                  is_cur ? 2 : 1);
        draw_text(rc.x + 14, rc.y + 8, bundles[i].title,
                  is_on ? MD3_DARK_PRIMARY : MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_MD);
        draw_chip_right(rc.x + rc.w - 12, rc.y + 8, is_on ? "Selected" : "Optional",
                        is_on ? MD3_DARK_TERTIARY_CONTAINER : MD3_DARK_SURFACE_CONTAINER_HIGHEST,
                        is_on ? MD3_DARK_ON_TERTIARY_CONTAINER : MD3_DARK_ON_SURFACE_VARIANT);
        draw_text_clipped(rc.x + 14, rc.y + 34, rc.w - 28, bundles[i].pkgs,
                          MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_MONO_SM);
        char sbuf[40];
        snprintf(sbuf, sizeof(sbuf), "Est. install size: ~%d MB", bundles[i].est_mb);
        draw_text(rc.x + 14, rc.y + 52, sbuf,
                  is_on ? MD3_DARK_PRIMARY : MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
      }

      int is_fresh = (!stor[stor_sel].has_img || migrate_mode == MIGRATE_FRESH);
      int avail_mb = is_fresh
                     ? ((size_idx >= 0 && size_idx < 4) ? size_opts[size_idx] : 2048)
                     : (int)stor[stor_sel].img_mb;
      int base_mb = mode_desktop ? 850 : 180;
      int headroom_mb = 256;
      int need_mb = base_mb + total_est_mb + headroom_mb;
      int too_big = (avail_mb > 0 && need_mb > avail_mb);
      int expand_idx = -1;
      if (too_big && is_fresh) {
        for (int k = 0; k < 4; k++) {
          if (size_opts[k] >= need_mb &&
              (uint64_t)size_opts[k] + 256ULL <= stor[stor_sel].free_mb) {
            expand_idx = k;
            break;
          }
        }
      }

      char est_summary[96];
      if (too_big) {
        snprintf(est_summary, sizeof(est_summary),
                 "Required ~%.2f GB exceeds %.1f GB image!",
                 (double)need_mb / 1024.0, (double)avail_mb / 1024.0);
      } else if (sel_count == 0) {
        snprintf(est_summary, sizeof(est_summary),
                 "No extra bundles selected (%.1f GB image)", (double)avail_mb / 1024.0);
      } else {
        snprintf(est_summary, sizeof(est_summary),
                 "Est. total: ~%.2f GB / %.1f GB image",
                 (double)need_mb / 1024.0, (double)avail_mb / 1024.0);
      }
      draw_text_centered(SCREEN_W / 2, 464, est_summary,
                         too_big ? MD3_DARK_ERROR : (sel_count == 0 ? MD3_DARK_ON_SURFACE_VARIANT : MD3_DARK_PRIMARY),
                         MD3_FONT_LABEL_LG);

      if (too_big && expand_idx >= 0) {
        char hint[80];
        snprintf(hint, sizeof(hint), "Press X to expand image to %d GB, or uncheck bundles",
                 size_opts[expand_idx] / 1024);
        draw_text_centered(SCREEN_W / 2, 490, hint, MD3_DARK_WARNING, MD3_FONT_LABEL_SM);
      } else if (too_big) {
        draw_text_centered(SCREEN_W / 2, 490, "Uncheck some bundles or free SD card space to continue",
                           MD3_DARK_ERROR, MD3_FONT_LABEL_SM);
      } else if (!net_online) {
        draw_text_centered(SCREEN_W / 2, 490, "Offline: extras require internet",
                           MD3_DARK_WARNING, MD3_FONT_LABEL_SM);
      } else {
        draw_text_centered(SCREEN_W / 2, 490, "Tap cards or D-Pad + [] to toggle",
                           MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
      }

      draw_button(&r_prev, "Back", "Account & system", "O", BTN_STYLE_TONAL, 0);
      if (too_big && expand_idx >= 0) {
        char exp_lbl[24];
        snprintf(exp_lbl, sizeof(exp_lbl), "Expand to %d GB", size_opts[expand_idx] / 1024);
        draw_button(&r_next, exp_lbl, "Resize image to fit", "X", BTN_STYLE_FILLED_WARNING, 0);
      } else if (too_big) {
        draw_button(&r_next, "Not Enough Space", "Uncheck bundles first", NULL, BTN_STYLE_TONAL, 0);
      } else {
        draw_button(&r_next, "Start Install", "Provision Alpine Linux", "X", BTN_STYLE_FILLED_PRIMARY, 0);
      }
    } else if (step == 7 && install_done) {
      draw_wizard_chrome(7, install_ok ? "Ready to Launch" : "Installation Error");
      UiRect r_ban = {24, 136, 912, 86};
      draw_card(&r_ban, MD3_RADIUS_LG,
                install_ok ? MD3_DARK_TERTIARY_CONTAINER : MD3_DARK_ERROR_CONTAINER,
                MD3_RGBA(0, 0, 0, 0), 0);
      draw_icon_status(58, 179, install_ok ? ICON_CHECK : ICON_ERROR,
                       install_ok ? MD3_DARK_TERTIARY : MD3_DARK_ERROR,
                       install_ok ? MD3_DARK_ON_TERTIARY : MD3_DARK_ON_ERROR);
      draw_text(86, 152, install_ok ? "Alpine Linux is ready" : "Installation encountered an error",
                install_ok ? MD3_DARK_ON_TERTIARY_CONTAINER : MD3_DARK_ON_ERROR_CONTAINER, MD3_FONT_TITLE_LG);
      draw_text_clipped(86, 186, 820,
                        install_ok ? "Your PlayStation Vita will now boot straight into Alpine." : install_msg,
                        install_ok ? MD3_DARK_ON_TERTIARY_CONTAINER : MD3_DARK_ON_ERROR_CONTAINER, MD3_FONT_BODY_MD);

      UiRect r_log = {24, 236, 912, 200};
      draw_card(&r_log, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER_LOWEST, MD3_DARK_OUTLINE_VARIANT, 1);
      draw_text(44, 248, "PROVISIONING LOG", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
      for (int l = 0; l < 6; l++) {
        if (log_lines[l][0]) draw_text_clipped(44, 276 + l * 24, 872, log_lines[l], MD3_DARK_ON_SURFACE, MD3_FONT_MONO_SM);
      }

      draw_button(&r_prev, "Reboot to VitaOS", "Return to LiveArea", "O", BTN_STYLE_TONAL, 0);
      if (install_ok) {
        draw_button(&r_next, mode_desktop ? "Launch Desktop" : "Launch Alpine CLI",
                    "Start Alpine Linux now", "X", BTN_STYLE_FILLED_PRIMARY, 0);
      } else {
        draw_button(&r_next, "Retry Setup", "Back to storage", "X", BTN_STYLE_FILLED_WARNING, 0);
      }
    }

    fb_present();

    int tap = 0, tx = 0, ty = 0;
    UiButton btn = INP_NONE;
    poll_input(40, &tap, &tx, &ty, &btn);

    if (step == 0) {
      if ((tap && hit_test(&r_prev, tx, ty)) || btn == INP_CIRCLE) {
        fb_cleanup();
        if (system("/sbin/reboot") != 0) {}
        return 13;
      } else if ((tap && hit_test(&r_next, tx, ty)) || btn == INP_CROSS || btn == INP_START) {
        step = 1;
      }
    } else if (step == 1) {
      if ((tap && hit_test(&r_rescan, tx, ty)) || btn == INP_SQUARE) {
        scanned_once = 0;
      } else if ((tap && hit_test(&r_prev, tx, ty)) || btn == INP_CIRCLE) {
        step = 0;
      } else if ((tap && hit_test(&r_next, tx, ty)) || btn == INP_START) {
        step = 2;
      } else if (btn == INP_RIGHT) {
        wifi_focus_continue = 1;
      } else if (btn == INP_LEFT) {
        if (net_count > 0) wifi_focus_continue = 0;
      } else if (btn == INP_UP) {
        if (wifi_focus_continue && net_count > 0) {
          wifi_focus_continue = 0;
          net_sel = net_count - 1;
        } else if (net_count > 0) {
          if (net_sel > 0) net_sel--;
          else wifi_focus_continue = 1;
        }
      } else if (btn == INP_DOWN) {
        if (!wifi_focus_continue && net_count > 0) {
          if (net_sel + 1 < net_count) net_sel++;
          else wifi_focus_continue = 1;
        } else if (net_count > 0) {
          wifi_focus_continue = 0;
          net_sel = 0;
        }
      } else if (btn == INP_CROSS && (wifi_focus_continue || net_count == 0)) {
        step = 2;
      } else {
        int picked = -1;
        if (tap) {
          int page_start = (net_sel / 5) * 5;
          for (int idx = 0; idx < 5 && page_start + idx < net_count; idx++) {
            UiRect rr = {38, 216 + idx * 42, 884, 38};
            if (hit_test(&rr, tx, ty)) {
              picked = page_start + idx;
              net_sel = picked;
              wifi_focus_continue = 0;
              break;
            }
          }
        } else if (btn == INP_CROSS && net_count > 0) {
          picked = net_sel;
        }
        if (picked >= 0) {
          char pass[128] = "";
          int cancelled = 0;
          if (strcmp(nets[picked].sec, "Open") != 0) {
            char prompt[128];
            snprintf(prompt, sizeof(prompt), "Wi-Fi Password: %s", nets[picked].ssid);
            run_osk_modal(prompt, "", pass, sizeof(pass), 1);
            if (!pass[0]) cancelled = 1;
          }
          if (!cancelled) {
            char sq[256], pq[256], wcmd[600];
            shell_quote(nets[picked].ssid, sq, sizeof(sq));
            shell_quote(pass, pq, sizeof(pq));
            if (pass[0]) snprintf(wcmd, sizeof(wcmd), "/usr/bin/vita-wifi connect %s %s >/dev/null 2>&1", sq, pq);
            else snprintf(wcmd, sizeof(wcmd), "/usr/bin/vita-wifi connect %s >/dev/null 2>&1", sq);
            draw_wizard_chrome(1, "Wi-Fi Connection");
            UiRect rw = {24, 136, 912, 300};
            draw_card(&rw, MD3_RADIUS_LG, MD3_DARK_SURFACE_CONTAINER, MD3_DARK_OUTLINE_VARIANT, 1);
            draw_text_centered(SCREEN_W / 2, 268, "Connecting to Wi-Fi...", MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_MD);
            fb_present();
            int rc = system(wcmd);
            query_wifi_status(&wifi_conn, wifi_ssid, sizeof(wifi_ssid), wifi_ip, sizeof(wifi_ip));
            query_eth_status(&eth_conn, eth_ip, sizeof(eth_ip));
            if (!wifi_conn || rc != 0) {
              snprintf(wifi_status_note, sizeof(wifi_status_note), "Could not connect to %s - check password and retry", nets[picked].ssid);
            } else {
              wifi_status_note[0] = '\0';
              wifi_focus_continue = 1;
            }
          }
        }
      }
    } else if (step == 2) {
      UiRect c0 = {24, 136, 444, 300};
      UiRect c1 = {492, 136, 444, 300};
      if (tap && hit_test(&c0, tx, ty)) mode_desktop = 1;
      else if (tap && hit_test(&c1, tx, ty)) mode_desktop = 0;
      else if (btn == INP_LEFT || btn == INP_RIGHT) mode_desktop = !mode_desktop;
      else if ((tap && hit_test(&r_prev, tx, ty)) || btn == INP_CIRCLE) step = 1;
      else if ((tap && hit_test(&r_next, tx, ty)) || btn == INP_CROSS || btn == INP_START) {
        refresh_storage(stor);
        ensure_valid_size_idx(&stor[stor_sel], size_opts, 4, &size_idx);
        step = 3;
      }
    } else if (step == 3) {
      int fit_idx[4];
      int fit_count = get_fitting_sizes(&stor[stor_sel], size_opts, 4, fit_idx);
      ensure_valid_size_idx(&stor[stor_sel], size_opts, 4, &size_idx);
      int can_continue = stor[stor_sel].mounted && ((stor[stor_sel].has_img && migrate_mode != MIGRATE_FRESH) || size_idx >= 0);

      if ((tap && hit_test(&r_prev, tx, ty)) || btn == INP_CIRCLE) {
        step = 2;
      } else if ((tap && hit_test(&r_next, tx, ty)) || btn == INP_CROSS || btn == INP_START) {
        if (can_continue) {
          if (stor[stor_sel].has_img && migrate_mode == MIGRATE_KEEP) {
            install_started = 0;
            install_done = 0;
            install_ok = 0;
            install_pct = 0;
            memset(log_lines, 0, sizeof(log_lines));
            step = 7;
          } else {
            step = 4;
          }
        }
      } else if (btn == INP_UP || btn == INP_DOWN) {
        if (stor[stor_sel].has_img) {
          migrate_mode = (MigrateMode)(((int)migrate_mode + (btn == INP_UP ? 2 : 1)) % 3);
        } else {
          stor_sel = 1 - stor_sel;
          ensure_valid_size_idx(&stor[stor_sel], size_opts, 4, &size_idx);
        }
      } else if (btn == INP_SQUARE) {
        stor_sel = 1 - stor_sel;
        ensure_valid_size_idx(&stor[stor_sel], size_opts, 4, &size_idx);
      } else if ((btn == INP_LEFT || btn == INP_RIGHT) && fit_count > 0) {
        int cur_k = 0;
        for (int k = 0; k < fit_count; k++) {
          if (fit_idx[k] == size_idx) { cur_k = k; break; }
        }
        cur_k = (btn == INP_LEFT) ? (cur_k + fit_count - 1) % fit_count : (cur_k + 1) % fit_count;
        size_idx = fit_idx[cur_k];
      } else if (tap) {
        for (int i = 0; i < 2; i++) {
          UiRect rc = {24, 136 + i * 64, 448, 56};
          if (hit_test(&rc, tx, ty)) {
            stor_sel = i;
            ensure_valid_size_idx(&stor[stor_sel], size_opts, 4, &size_idx);
          }
        }
        if (stor[stor_sel].has_img) {
          for (int m = 0; m < 3; m++) {
            UiRect rm = {24, 268 + m * 56, 448, 50};
            if (hit_test(&rm, tx, ty)) migrate_mode = (MigrateMode)m;
          }
        }
        if (!stor[stor_sel].has_img || migrate_mode == MIGRATE_FRESH) {
          fit_count = get_fitting_sizes(&stor[stor_sel], size_opts, 4, fit_idx);
          for (int k = 0; k < fit_count; k++) {
            UiRect rb = {508 + (k % 2) * 204, 184 + (k / 2) * 58, 192, 48};
            if (hit_test(&rb, tx, ty)) size_idx = fit_idx[k];
          }
        }
      }
    } else if (step == 4) {
      int is_fresh = (!stor[stor_sel].has_img || migrate_mode == MIGRATE_FRESH);
      int cont_mb = (size_idx >= 0 && size_idx < 4) ? size_opts[size_idx] : 2048;
      uint64_t sw_avail = storage_swap_avail_mb(&stor[stor_sel], is_fresh, cont_mb);
      int sfit[4];
      int sfit_cnt = get_fitting_swaps(sw_avail, swap_opts, 4, sfit);
      ensure_valid_swap_idx(sw_avail, swap_opts, 4, &swap_idx);

      UiRect r_rec = {24, 136, 420, 140};
      UiRect r_cus = {24, 292, 420, 140};
      if ((tap && hit_test(&r_prev, tx, ty)) || btn == INP_CIRCLE) {
        step = 3;
      } else if ((tap && hit_test(&r_next, tx, ty)) || btn == INP_CROSS || btn == INP_START) {
        step = 5;
      } else if (btn == INP_SQUARE) {
        mem_custom = !mem_custom;
      } else if (btn == INP_UP || btn == INP_DOWN) {
        if (!mem_custom) mem_custom = 1;
        else mem_row = 1 - mem_row;
      } else if ((btn == INP_LEFT || btn == INP_RIGHT) && mem_custom) {
        if (mem_row == 0) {
          zram_idx = (btn == INP_LEFT) ? (zram_idx + 4) % 5 : (zram_idx + 1) % 5;
        } else if (sfit_cnt > 0) {
          int cur_k = 0;
          for (int k = 0; k < sfit_cnt; k++) {
            if (sfit[k] == swap_idx) { cur_k = k; break; }
          }
          cur_k = (btn == INP_LEFT) ? (cur_k + sfit_cnt - 1) % sfit_cnt : (cur_k + 1) % sfit_cnt;
          swap_idx = sfit[cur_k];
        }
      } else if (tap) {
        if (hit_test(&r_rec, tx, ty)) mem_custom = 0;
        else if (hit_test(&r_cus, tx, ty)) mem_custom = 1;
        else if (mem_custom) {
          for (int i = 0; i < 5; i++) {
            UiRect rb = {484 + i * 88, 184, 80, 48};
            if (hit_test(&rb, tx, ty)) { mem_row = 0; zram_idx = i; }
          }
          for (int k = 0; k < sfit_cnt; k++) {
            UiRect rb = {484 + k * 108, 296, 100, 48};
            if (hit_test(&rb, tx, ty)) { mem_row = 1; swap_idx = sfit[k]; }
          }
        }
      }
    } else if (step == 5) {
      UiRect r_u  = {24, 136, 444, 140};
      UiRect r_pw = {492, 136, 444, 140};
      UiRect r_h  = {24, 292, 444, 140};
      UiRect r_su = {492, 292, 444, 140};
      if ((tap && hit_test(&r_u, tx, ty)) || btn == INP_SQUARE) {
        run_osk_modal("Linux Username", user_buf, user_buf, sizeof(user_buf), 0);
        sanitize_username(user_buf);
      } else if ((tap && hit_test(&r_pw, tx, ty)) || btn == INP_TRIANGLE) {
        run_osk_modal("User Password", user_pass_buf, user_pass_buf, sizeof(user_pass_buf), 1);
      } else if (tap && hit_test(&r_h, tx, ty)) {
        run_osk_modal("Device Hostname", host_buf, host_buf, sizeof(host_buf), 0);
        if (!host_buf[0]) snprintf(host_buf, sizeof(host_buf), "vita");
      } else if ((tap && hit_test(&r_su, tx, ty)) || btn == INP_SELECT) {
        enable_sudo = !enable_sudo;
      } else if ((tap && hit_test(&r_prev, tx, ty)) || btn == INP_CIRCLE) {
        step = 4;
      } else if ((tap && hit_test(&r_next, tx, ty)) || btn == INP_CROSS || btn == INP_START) {
        step = 6;
      }
    } else if (step == 6) {
      if ((tap && hit_test(&r_prev, tx, ty)) || btn == INP_CIRCLE) {
        step = 5;
      } else if ((tap && hit_test(&r_next, tx, ty)) || btn == INP_CROSS || btn == INP_START) {
        const ExtraBundle *bundles = mode_desktop ? desktop_bundles : cli_bundles;
        int total_est_mb = 0;
        for (int i = 0; i < 8; i++) {
          if (extra_sel[i]) total_est_mb += bundles[i].est_mb;
        }
        int is_fresh = (!stor[stor_sel].has_img || migrate_mode == MIGRATE_FRESH);
        int avail_mb = is_fresh
                       ? ((size_idx >= 0 && size_idx < 4) ? size_opts[size_idx] : 2048)
                       : (int)stor[stor_sel].img_mb;
        int base_mb = mode_desktop ? 850 : 180;
        int need_mb = base_mb + total_est_mb + 256;
        int too_big = (avail_mb > 0 && need_mb > avail_mb);
        if (too_big) {
          if (is_fresh) {
            for (int k = 0; k < 4; k++) {
              if (size_opts[k] >= need_mb &&
                  (uint64_t)size_opts[k] + 256ULL <= stor[stor_sel].free_mb) {
                size_idx = k;
                break;
              }
            }
          }
        } else {
          install_started = 0;
          install_done = 0;
          install_ok = 0;
          install_pct = 0;
          memset(log_lines, 0, sizeof(log_lines));
          step = 7;
        }
      } else if (btn == INP_SQUARE) {
        extra_sel[extra_cursor] = !extra_sel[extra_cursor];
      } else if (btn == INP_LEFT || btn == INP_RIGHT) {
        extra_cursor ^= 1;
      } else if (btn == INP_UP) {
        extra_cursor = (extra_cursor + 6) % 8;
      } else if (btn == INP_DOWN) {
        extra_cursor = (extra_cursor + 2) % 8;
      } else if (tap) {
        for (int i = 0; i < 8; i++) {
          UiRect rc = {24 + (i % 2) * 468, 130 + (i / 2) * 78, 444, 70};
          if (hit_test(&rc, tx, ty)) {
            extra_cursor = i;
            extra_sel[i] = !extra_sel[i];
            break;
          }
        }
      }
    } else if (step == 7 && install_done) {
      if ((tap && hit_test(&r_prev, tx, ty)) || btn == INP_CIRCLE) {
        fb_cleanup();
        if (system("/sbin/reboot") != 0) {}
        return 13;
      } else if ((tap && hit_test(&r_next, tx, ty)) || btn == INP_CROSS || btn == INP_START) {
        if (install_ok) return 0;
        step = 3;
      }
    }
  }
}

#define POWERD_INHIBIT_PATH "/var/run/vita-powerd.inhibit"
static volatile sig_atomic_t g_inhibit_active = 0;

static void set_power_inhibit(int enable) {
  if (enable) {
    mkdir("/var/run", 0755);
    int fd = open(POWERD_INHIBIT_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
      ssize_t w = write(fd, "1\n", 2);
      (void)w;
      close(fd);
      g_inhibit_active = 1;
    }
    if (system("vita-powerd wake >/dev/null 2>&1") != 0) {}
    fb_unblank_now();
    int tfd = open("/dev/tty1", O_WRONLY | O_NONBLOCK);
    if (tfd >= 0) {
      const char *seq = "\033[9;0]\033[?25l";
      ssize_t w = write(tfd, seq, strlen(seq));
      (void)w;
      close(tfd);
    }
  } else if (g_inhibit_active) {
    unlink(POWERD_INHIBIT_PATH);
    g_inhibit_active = 0;
  }
}

static void on_term_signal(int sig) {
  if (g_inhibit_active) {
    unlink(POWERD_INHIBIT_PATH);
    g_inhibit_active = 0;
  }
  _exit(128 + sig);
}

int main(int argc, char **argv) {
  int session_menu = 0;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--session-menu") == 0) session_menu = 1;
  }

  signal(SIGINT, on_term_signal);
  signal(SIGTERM, on_term_signal);

  /* Pause fbkeyboard while fullscreen installer renders */
  if (system("killall -STOP fbkeyboard >/dev/null 2>&1") != 0) {}
  set_power_inhibit(1);

  if (fb_init() < 0) {
    set_power_inhibit(0);
    return 1;
  }
  input_init();

  int rc = session_menu ? run_session_menu() : run_installer_wizard();

  input_cleanup();
  fb_cleanup();
  set_power_inhibit(0);
  return rc;
}
