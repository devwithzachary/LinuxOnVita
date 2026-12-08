#include "gui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>

extern unsigned char psvDebugScreenFont[];

#define SCREEN_FB_SIZE (2 * 1024 * 1024) /* 2MB per framebuffer (256KB-aligned) */

static SceUID g_displayblock = -1;
static uint32_t *g_fb[2] = {NULL, NULL};
static int g_current_fb_idx = 0; /* Front buffer currently scanned out */
static int g_draw_fb_idx = 1;    /* Backbuffer currently being drawn to */

static inline uint32_t blend_pixel(uint32_t dst, uint32_t src, uint8_t alpha) {
    if (alpha == 0) return dst;
    if (alpha == 255) return src | 0xFF000000u;

    uint32_t a = (uint32_t)alpha;
    uint32_t inv = 255u - a;

    uint32_t dr = dst & 0xFFu;
    uint32_t dg = (dst >> 8) & 0xFFu;
    uint32_t db = (dst >> 16) & 0xFFu;

    uint32_t sr = src & 0xFFu;
    uint32_t sg = (src >> 8) & 0xFFu;
    uint32_t sb = (src >> 16) & 0xFFu;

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
    uint32_t *p = &g_fb[g_draw_fb_idx][y * SCREEN_W + x];
    *p = blend_pixel(*p, color, eff_a);
}

static inline uint32_t lighten_color(uint32_t color, int delta) {
    uint32_t r = color & 0xFFu;
    uint32_t g = (color >> 8) & 0xFFu;
    uint32_t b = (color >> 16) & 0xFFu;
    uint32_t a = (color >> 24) & 0xFFu;

    r = (r + (uint32_t)delta > 255u) ? 255u : (r + (uint32_t)delta);
    g = (g + (uint32_t)delta > 255u) ? 255u : (g + (uint32_t)delta);
    b = (b + (uint32_t)delta > 255u) ? 255u : (b + (uint32_t)delta);

    return (a << 24) | (b << 16) | (g << 8) | r;
}

int gui_init(void) {
    if (g_displayblock >= 0) {
        return 0;
    }

    /* Allocate 4MB in CDRAM for two 256KB-aligned framebuffers */
    g_displayblock = sceKernelAllocMemBlock("gui_display", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, SCREEN_FB_SIZE * 2, NULL);
    if (g_displayblock < 0) {
        return g_displayblock;
    }

    void *base = NULL;
    sceKernelGetMemBlockBase(g_displayblock, &base);
    if (!base) {
        return -1;
    }

    g_fb[0] = (uint32_t *)base;
    g_fb[1] = (uint32_t *)((uint8_t *)base + SCREEN_FB_SIZE);

    /* Initialize both framebuffers with the MD3 surface color */
    for (int b = 0; b < 2; b++) {
        uint32_t *fb = g_fb[b];
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
            fb[i] = MD3_DARK_SURFACE;
        }
    }

    g_current_fb_idx = 0;
    g_draw_fb_idx = 1;

    SceDisplayFrameBuf framebuf = {
        .size = sizeof(framebuf),
        .base = g_fb[g_current_fb_idx],
        .pitch = SCREEN_W,
        .pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8,
        .width = SCREEN_W,
        .height = SCREEN_H,
    };

    sceDisplaySetFrameBuf(&framebuf, SCE_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitVblankStart();

    return 0;
}

void gui_swap_buffers(void) {
    if (!g_fb[g_draw_fb_idx]) return;

    SceDisplayFrameBuf framebuf = {
        .size = sizeof(framebuf),
        .base = g_fb[g_draw_fb_idx],
        .pitch = SCREEN_W,
        .pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8,
        .width = SCREEN_W,
        .height = SCREEN_H,
    };

    sceDisplaySetFrameBuf(&framebuf, SCE_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitVblankStart();

    g_current_fb_idx = g_draw_fb_idx;
    g_draw_fb_idx = 1 - g_draw_fb_idx;
}

void gui_wait_vblank(void) {
    sceDisplayWaitVblankStart();
}

void gui_touch_init(void) {
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, 1);
}

void gui_touch_poll(GuiTouchState *ts) {
    SceTouchData touch;
    memset(&touch, 0, sizeof(touch));
    sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1);

    int prev_down = ts->is_down;
    if (touch.reportNum > 0) {
        ts->is_down = 1;
        /* Front touch digitizer reports 0..1919 and 0..1087 on Vita */
        ts->x = touch.report[0].x / 2;
        ts->y = touch.report[0].y / 2;
        if (ts->x < 0) ts->x = 0;
        if (ts->x >= SCREEN_W) ts->x = SCREEN_W - 1;
        if (ts->y < 0) ts->y = 0;
        if (ts->y >= SCREEN_H) ts->y = SCREEN_H - 1;
    } else {
        ts->is_down = 0;
    }

    ts->just_pressed = (ts->is_down && !prev_down);
    ts->just_released = (!ts->is_down && prev_down);
    ts->was_down = prev_down;
}

int gui_hit_test(const GuiRect *r, int x, int y) {
    if (!r) return 0;
    return (x >= r->x && x < (r->x + r->w) && y >= r->y && y < (r->y + r->h));
}

void gui_clear_screen(void) {
    uint32_t *target_fb = g_fb[g_draw_fb_idx];
    if (!target_fb) return;

    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        target_fb[i] = MD3_DARK_SURFACE;
    }
}

void gui_draw_rect(int x, int y, int w, int h, uint32_t color) {
    uint32_t *target_fb = g_fb[g_draw_fb_idx];
    if (!target_fb) return;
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
            uint32_t *row = &target_fb[j * SCREEN_W];
            for (int i = x; i < x + w; i++) {
                row[i] = opaque;
            }
        }
    } else {
        for (int j = y; j < y + h; j++) {
            uint32_t *row = &target_fb[j * SCREEN_W];
            for (int i = x; i < x + w; i++) {
                row[i] = blend_pixel(row[i], color, a);
            }
        }
    }
}

void gui_draw_rect_outline(int x, int y, int w, int h, int thickness, uint32_t color) {
    if (thickness <= 0 || w <= 0 || h <= 0) return;
    gui_draw_rect(x, y, w, thickness, color);
    gui_draw_rect(x, y + h - thickness, w, thickness, color);
    gui_draw_rect(x, y + thickness, thickness, h - thickness * 2, color);
    gui_draw_rect(x + w - thickness, y + thickness, thickness, h - thickness * 2, color);
}

void gui_draw_rounded_rect(int x, int y, int w, int h, int radius, uint32_t color) {
    if (w <= 0 || h <= 0) return;
    uint8_t src_a = (uint8_t)((color >> 24) & 0xFFu);
    if (src_a == 0) return;

    int max_r = (w < h ? w : h) / 2;
    if (radius > max_r) radius = max_r;
    if (radius <= 0) {
        gui_draw_rect(x, y, w, h, color);
        return;
    }

    /* Middle horizontal band */
    gui_draw_rect(x, y + radius, w, h - radius * 2, color);
    /* Top and bottom center bands between corners */
    gui_draw_rect(x + radius, y, w - radius * 2, radius, color);
    gui_draw_rect(x + radius, y + h - radius, w - radius * 2, radius, color);

    /* Four anti-aliased corner quadrants */
    float fr = (float)radius;
    for (int cy = 0; cy < radius; cy++) {
        float dy = (float)(radius - 1 - cy) + 0.5f;
        for (int cx = 0; cx < radius; cx++) {
            float dx = (float)(radius - 1 - cx) + 0.5f;
            float dist = sqrtf(dx * dx + dy * dy);
            float cov_f = fr - dist + 0.5f;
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

void gui_draw_rounded_outline(int x, int y, int w, int h, int radius, int thickness, uint32_t color) {
    if (w <= 0 || h <= 0 || thickness <= 0) return;
    uint8_t src_a = (uint8_t)((color >> 24) & 0xFFu);
    if (src_a == 0) return;

    int max_r = (w < h ? w : h) / 2;
    if (radius > max_r) radius = max_r;
    if (radius <= 0) {
        gui_draw_rect_outline(x, y, w, h, thickness, color);
        return;
    }

    /* Straight edge segments */
    gui_draw_rect(x + radius, y, w - radius * 2, thickness, color);
    gui_draw_rect(x + radius, y + h - thickness, w - radius * 2, thickness, color);
    gui_draw_rect(x, y + radius, thickness, h - radius * 2, color);
    gui_draw_rect(x + w - thickness, y + radius, thickness, h - radius * 2, color);

    /* Four anti-aliased corner arcs */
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

void gui_draw_circle(int cx, int cy, int r, uint32_t color) {
    if (r <= 0) return;
    float fr = (float)r;
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            float dist = sqrtf((float)(dx * dx + dy * dy));
            float cov_f = fr - dist + 0.5f;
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

    float vx = (float)(x1 - x0);
    float vy = (float)(y1 - y0);
    float len2 = vx * vx + vy * vy;
    if (len2 < 0.001f) return;

    for (int py = min_y; py <= max_y; py++) {
        for (int px = min_x; px <= max_x; px++) {
            float wx = (float)(px - x0);
            float wy = (float)(py - y0);
            float t = (wx * vx + wy * vy) / len2;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            float dx = wx - t * vx;
            float dy = wy - t * vy;
            float dist = sqrtf(dx * dx + dy * dy);
            float cov_f = half_w - dist + 0.5f;
            if (cov_f <= 0.0f) continue;
            if (cov_f > 1.0f) cov_f = 1.0f;
            put_pixel_alpha(px, py, color, (uint8_t)(cov_f * 255.0f + 0.5f));
        }
    }
}

void gui_draw_icon_status(int cx, int cy, Md3IconType type, uint32_t bg, uint32_t fg) {
    gui_draw_circle(cx, cy, 13, bg);
    if (type == MD3_ICON_CHECK) {
        draw_aa_segment(cx - 5, cy + 0, cx - 1, cy + 4, 1.3f, fg);
        draw_aa_segment(cx - 1, cy + 4, cx + 6, cy - 4, 1.3f, fg);
    } else if (type == MD3_ICON_WARNING) {
        draw_aa_segment(cx, cy - 6, cx, cy + 1, 1.4f, fg);
        gui_draw_circle(cx, cy + 5, 2, fg);
    } else if (type == MD3_ICON_ERROR) {
        draw_aa_segment(cx - 4, cy - 4, cx + 4, cy + 4, 1.3f, fg);
        draw_aa_segment(cx + 4, cy - 4, cx - 4, cy + 4, 1.3f, fg);
    } else if (type == MD3_ICON_DRIVE) {
        gui_draw_rounded_outline(cx - 7, cy - 5, 14, 10, 2, 1, fg);
        gui_draw_rect(cx - 5, cy + 1, 10, 2, fg);
    }
}

int gui_get_md3_line_height(Md3FontId font_id) {
    const Md3Font *f = md3_get_font(font_id);
    return f ? f->line_height : 16;
}

int gui_measure_md3_text(Md3FontId font_id, const char *str) {
    if (!str) return 0;
    const Md3Font *f = md3_get_font(font_id);
    if (!f) return 0;

    int w = 0;
    while (*str) {
        unsigned char c = (unsigned char)*str++;
        if (c < f->first_char || c > f->last_char) {
            c = '?';
        }
        w += f->glyphs[c - f->first_char].xadvance;
    }
    return w;
}

static void draw_md3_glyph(const Md3Font *f, int pen_x, int baseline_y, unsigned char c, uint32_t color) {
    if (c < f->first_char || c > f->last_char) {
        c = '?';
    }
    const Md3Glyph *g = &f->glyphs[c - f->first_char];
    if (g->w == 0 || g->h == 0) return;

    int gx0 = pen_x + g->xoff;
    int gy0 = baseline_y + g->yoff;
    const uint8_t *bmp = &f->bitmap[g->offset];
    uint32_t *fb = g_fb[g_draw_fb_idx];
    uint8_t col_a = (uint8_t)((color >> 24) & 0xFFu);

    for (int row = 0; row < g->h; row++) {
        int py = gy0 + row;
        if (py < 0 || py >= SCREEN_H) continue;
        uint32_t *fb_row = &fb[py * SCREEN_W];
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

void gui_draw_md3_text(int x, int y, const char *str, uint32_t color, Md3FontId font_id) {
    if (!str || !g_fb[g_draw_fb_idx]) return;
    const Md3Font *f = md3_get_font(font_id);
    if (!f) return;

    int pen_x = x;
    int baseline_y = y + f->ascent;
    while (*str) {
        unsigned char c = (unsigned char)*str++;
        if (c < f->first_char || c > f->last_char) {
            c = '?';
        }
        draw_md3_glyph(f, pen_x, baseline_y, c, color);
        pen_x += f->glyphs[c - f->first_char].xadvance;
    }
}

void gui_draw_md3_text_clipped(int x, int y, int max_w, const char *str, uint32_t color, Md3FontId font_id) {
    if (!str || max_w <= 0 || !g_fb[g_draw_fb_idx]) return;
    if (gui_measure_md3_text(font_id, str) <= max_w) {
        gui_draw_md3_text(x, y, str, color, font_id);
        return;
    }

    const Md3Font *f = md3_get_font(font_id);
    if (!f) return;

    int ell_w = gui_measure_md3_text(font_id, "...");
    int pen_x = x;
    int baseline_y = y + f->ascent;
    int limit_x = x + max_w - ell_w;

    while (*str) {
        unsigned char c = (unsigned char)*str++;
        if (c < f->first_char || c > f->last_char) {
            c = '?';
        }
        int adv = f->glyphs[c - f->first_char].xadvance;
        if (pen_x + adv > limit_x) {
            break;
        }
        draw_md3_glyph(f, pen_x, baseline_y, c, color);
        pen_x += adv;
    }
    if (ell_w <= max_w) {
        gui_draw_md3_text(pen_x, y, "...", color, font_id);
    }
}

void gui_draw_md3_text_centered(int cx, int y, const char *str, uint32_t color, Md3FontId font_id) {
    int w = gui_measure_md3_text(font_id, str);
    gui_draw_md3_text(cx - w / 2, y, str, color, font_id);
}

void gui_draw_md3_text_right(int rx, int y, const char *str, uint32_t color, Md3FontId font_id) {
    int w = gui_measure_md3_text(font_id, str);
    gui_draw_md3_text(rx - w, y, str, color, font_id);
}

/* Legacy bitmap font & rect helpers retained for compatibility */
void gui_draw_char(int x, int y, char c, uint32_t color, int scale) {
    uint32_t *target_fb = g_fb[g_draw_fb_idx];
    if (!target_fb || scale <= 0) return;
    if (c < 0) return;

    const unsigned char *glyph = &psvDebugScreenFont[(int)(unsigned char)c * 8];
    for (int row = 0; row < 8; row++) {
        unsigned char bits = glyph[row];
        for (int col = 0; col < 8; col++) {
            if ((bits >> (7 - col)) & 1) {
                int px = x + col * scale;
                int py = y + row * scale;
                for (int dy = 0; dy < scale; dy++) {
                    int curr_y = py + dy;
                    if (curr_y < 0 || curr_y >= SCREEN_H) continue;
                    uint32_t *fb_row = &target_fb[curr_y * SCREEN_W];
                    for (int dx = 0; dx < scale; dx++) {
                        int curr_x = px + dx;
                        if (curr_x >= 0 && curr_x < SCREEN_W) {
                            fb_row[curr_x] = color;
                        }
                    }
                }
            }
        }
    }
}

void gui_draw_text(int x, int y, const char *str, uint32_t color, int scale) {
    Md3FontId fid = (scale >= 2) ? MD3_FONT_TITLE_MD : MD3_FONT_BODY_MD;
    gui_draw_md3_text(x, y, str, color, fid);
}

int gui_get_text_width(const char *str, int scale) {
    Md3FontId fid = (scale >= 2) ? MD3_FONT_TITLE_MD : MD3_FONT_BODY_MD;
    return gui_measure_md3_text(fid, str);
}

void gui_draw_text_centered(int cx, int y, const char *str, uint32_t color, int scale) {
    Md3FontId fid = (scale >= 2) ? MD3_FONT_TITLE_MD : MD3_FONT_BODY_MD;
    gui_draw_md3_text_centered(cx, y, str, color, fid);
}

/* High-level MD3 Components */
void gui_draw_md3_card(const GuiRect *r, int radius, uint32_t bg, uint32_t border, int border_w) {
    if (!r) return;
    gui_draw_rounded_rect(r->x, r->y, r->w, r->h, radius, bg);
    if (border_w > 0 && ((border >> 24) & 0xFFu) > 0) {
        gui_draw_rounded_outline(r->x, r->y, r->w, r->h, radius, border_w, border);
    }
}

int gui_draw_md3_chip(int x, int y, const char *text, uint32_t bg, uint32_t fg, uint32_t border) {
    if (!text) return 0;
    int tw = gui_measure_md3_text(MD3_FONT_LABEL_SM, text);
    int cw = tw + 18;
    int ch = 22;
    gui_draw_rounded_rect(x, y, cw, ch, ch / 2, bg);
    if (((border >> 24) & 0xFFu) > 0) {
        gui_draw_rounded_outline(x, y, cw, ch, ch / 2, 1, border);
    }
    int lh = gui_get_md3_line_height(MD3_FONT_LABEL_SM);
    int ty = y + (ch - lh) / 2;
    gui_draw_md3_text(x + 9, ty, text, fg, MD3_FONT_LABEL_SM);
    return cw;
}

int gui_draw_md3_chip_right(int right_x, int y, const char *text, uint32_t bg, uint32_t fg, uint32_t border) {
    if (!text) return 0;
    int tw = gui_measure_md3_text(MD3_FONT_LABEL_SM, text);
    int cw = tw + 18;
    return gui_draw_md3_chip(right_x - cw, y, text, bg, fg, border);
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

static int is_ps_glyph_keycap(const char *keycap) {
    if (!keycap) return 0;
    return (strcmp(keycap, "X") == 0 ||
            strcmp(keycap, "O") == 0 ||
            strcmp(keycap, "[]") == 0 ||
            strcmp(keycap, "/\\") == 0 ||
            strcmp(keycap, "^") == 0 ||
            strcmp(keycap, "v") == 0);
}

static int keycap_pill_width(const char *keycap) {
    if (!keycap || !keycap[0]) return 0;
    if (is_ps_glyph_keycap(keycap)) return 24;
    return gui_measure_md3_text(MD3_FONT_LABEL_SM, keycap) + 12;
}

static void draw_ps_glyph(int cx, int cy, const char *keycap, uint32_t fg) {
    if (strcmp(keycap, "X") == 0) {
        draw_aa_segment(cx - 4, cy - 4, cx + 4, cy + 4, 1.15f, fg);
        draw_aa_segment(cx + 4, cy - 4, cx - 4, cy + 4, 1.15f, fg);
    } else if (strcmp(keycap, "O") == 0) {
        draw_aa_ring(cx, cy, 5.2f, 3.3f, fg);
    } else if (strcmp(keycap, "[]") == 0) {
        draw_aa_segment(cx - 4, cy - 4, cx + 4, cy - 4, 0.95f, fg);
        draw_aa_segment(cx + 4, cy - 4, cx + 4, cy + 4, 0.95f, fg);
        draw_aa_segment(cx + 4, cy + 4, cx - 4, cy + 4, 0.95f, fg);
        draw_aa_segment(cx - 4, cy + 4, cx - 4, cy - 4, 0.95f, fg);
    } else if (strcmp(keycap, "/\\") == 0) {
        draw_aa_segment(cx, cy - 5, cx + 5, cy + 4, 1.0f, fg);
        draw_aa_segment(cx + 5, cy + 4, cx - 5, cy + 4, 1.0f, fg);
        draw_aa_segment(cx - 5, cy + 4, cx, cy - 5, 1.0f, fg);
    } else if (strcmp(keycap, "^") == 0) {
        draw_aa_segment(cx - 5, cy + 2, cx, cy - 3, 1.2f, fg);
        draw_aa_segment(cx, cy - 3, cx + 5, cy + 2, 1.2f, fg);
    } else if (strcmp(keycap, "v") == 0) {
        draw_aa_segment(cx - 5, cy - 2, cx, cy + 3, 1.2f, fg);
        draw_aa_segment(cx, cy + 3, cx + 5, cy - 2, 1.2f, fg);
    }
}

static void draw_keycap_pill_right(int right_x, int y, const char *keycap, uint32_t bg, uint32_t fg) {
    if (!keycap || !keycap[0]) return;
    int kw = keycap_pill_width(keycap);
    int kh = 22;
    int kx = right_x - kw;
    gui_draw_rounded_rect(kx, y, kw, kh, MD3_RADIUS_SM, bg);
    if (is_ps_glyph_keycap(keycap)) {
        draw_ps_glyph(kx + kw / 2, y + kh / 2, keycap, fg);
    } else {
        int lh = gui_get_md3_line_height(MD3_FONT_LABEL_SM);
        gui_draw_md3_text(kx + 6, y + (kh - lh) / 2, keycap, fg, MD3_FONT_LABEL_SM);
    }
}

void gui_draw_md3_button(const GuiRect *r, const char *title, const char *subtext, const char *keycap, Md3ButtonStyle style, int pressed) {
    if (!r) return;

    uint32_t bg = MD3_DARK_SURFACE_CONTAINER_HIGH;
    uint32_t fg = MD3_DARK_ON_SURFACE;
    uint32_t sub_fg = MD3_DARK_ON_SURFACE_VARIANT;
    uint32_t border = MD3_DARK_OUTLINE_VARIANT;
    uint32_t key_bg = MD3_DARK_SURFACE_CONTAINER_HIGHEST;
    uint32_t key_fg = MD3_DARK_ON_SURFACE_VARIANT;
    int border_w = 0;

    switch (style) {
    case MD3_BTN_FILLED_PRIMARY:
        bg = MD3_DARK_PRIMARY;
        fg = MD3_DARK_ON_PRIMARY;
        sub_fg = MD3_RGBA(0, 47, 108, 210);
        key_bg = MD3_RGBA(0, 47, 108, 45);
        key_fg = MD3_DARK_ON_PRIMARY;
        break;
    case MD3_BTN_FILLED_TERTIARY:
        bg = MD3_DARK_TERTIARY_CONTAINER;
        fg = MD3_DARK_ON_TERTIARY_CONTAINER;
        sub_fg = MD3_RGBA(153, 246, 212, 210);
        key_bg = MD3_DARK_TERTIARY;
        key_fg = MD3_DARK_ON_TERTIARY;
        break;
    case MD3_BTN_FILLED_WARNING:
        bg = MD3_DARK_WARNING_CONTAINER;
        fg = MD3_DARK_ON_WARNING_CONTAINER;
        sub_fg = MD3_RGBA(255, 222, 168, 210);
        key_bg = MD3_DARK_WARNING;
        key_fg = MD3_DARK_ON_WARNING;
        break;
    case MD3_BTN_TONAL:
        bg = MD3_DARK_SURFACE_CONTAINER_HIGH;
        fg = MD3_DARK_ON_SURFACE;
        sub_fg = MD3_DARK_ON_SURFACE_VARIANT;
        border = MD3_DARK_OUTLINE_VARIANT;
        border_w = 1;
        key_bg = MD3_DARK_SURFACE_CONTAINER_HIGHEST;
        key_fg = MD3_DARK_PRIMARY;
        break;
    case MD3_BTN_OUTLINED:
        bg = MD3_DARK_SURFACE_CONTAINER_LOW;
        fg = MD3_DARK_PRIMARY;
        sub_fg = MD3_DARK_ON_SURFACE_VARIANT;
        border = MD3_DARK_OUTLINE_VARIANT;
        border_w = 1;
        key_bg = MD3_DARK_SURFACE_CONTAINER_HIGH;
        key_fg = MD3_DARK_PRIMARY;
        break;
    case MD3_BTN_COMPACT_TONAL:
        bg = MD3_DARK_SURFACE_CONTAINER_HIGH;
        fg = MD3_DARK_ON_SURFACE;
        sub_fg = MD3_DARK_ON_SURFACE_VARIANT;
        border = MD3_DARK_OUTLINE_VARIANT;
        border_w = 1;
        key_bg = MD3_DARK_SURFACE_CONTAINER_HIGHEST;
        key_fg = MD3_DARK_PRIMARY;
        break;
    }

    if (pressed) {
        bg = lighten_color(bg, 22);
        border = MD3_DARK_PRIMARY;
        border_w = 2;
    }

    int radius = (r->h <= 42) ? (r->h / 2) : MD3_RADIUS_XL;
    gui_draw_rounded_rect(r->x, r->y, r->w, r->h, radius, bg);
    if (border_w > 0) {
        gui_draw_rounded_outline(r->x, r->y, r->w, r->h, radius, border_w, border);
    }

    if (r->w < 72) {
        /* Narrow vertical scroll buttons */
        if (keycap && keycap[0]) {
            if (is_ps_glyph_keycap(keycap)) {
                draw_ps_glyph(r->x + r->w / 2, r->y + r->h / 2 - 12, keycap, MD3_DARK_PRIMARY);
            } else {
                gui_draw_md3_text_centered(r->x + r->w / 2, r->y + r->h / 2 - 18, keycap, MD3_DARK_PRIMARY, MD3_FONT_LABEL_LG);
            }
        }
        if (title) {
            gui_draw_md3_text_centered(r->x + r->w / 2, r->y + r->h / 2 + 2, title, fg, MD3_FONT_LABEL_SM);
        }
    } else if (r->h >= 58) {
        /* Large M3 Action Card Buttons */
        int title_h = gui_get_md3_line_height(MD3_FONT_TITLE_MD);
        int sub_h = (subtext && subtext[0]) ? gui_get_md3_line_height(MD3_FONT_BODY_MD) : 0;
        int gap = (sub_h > 0) ? 4 : 0;
        int top_y = r->y + (r->h - (title_h + gap + sub_h)) / 2;

        if (keycap && keycap[0]) {
            draw_keycap_pill_right(r->x + r->w - 14, top_y + (title_h - 22) / 2, keycap, key_bg, key_fg);
        }
        if (title) {
            int max_title_w = (keycap && keycap[0]) ? (r->w - keycap_pill_width(keycap) - 38) : (r->w - 32);
            gui_draw_md3_text_clipped(r->x + 16, top_y, max_title_w, title, fg, MD3_FONT_TITLE_MD);
        }
        if (subtext && subtext[0]) {
            gui_draw_md3_text_clipped(r->x + 16, top_y + title_h + gap, r->w - 32, subtext, sub_fg, MD3_FONT_BODY_MD);
        }
    } else {
        /* Compact Top Bar / Toggle Pill Buttons */
        int right_limit = r->x + r->w - 12;
        if (keycap && keycap[0]) {
            int kw = keycap_pill_width(keycap);
            draw_keycap_pill_right(r->x + r->w - 10, r->y + (r->h - 22) / 2, keycap, key_bg, key_fg);
            right_limit = r->x + r->w - kw - 18;
        }
        if (title) {
            int lh = gui_get_md3_line_height(MD3_FONT_LABEL_LG);
            int ty = r->y + (r->h - lh) / 2;
            if (!keycap || !keycap[0]) {
                gui_draw_md3_text_centered(r->x + r->w / 2, ty, title, fg, MD3_FONT_LABEL_LG);
            } else {
                gui_draw_md3_text_clipped(r->x + 14, ty, right_limit - (r->x + 14), title, fg, MD3_FONT_LABEL_LG);
            }
        }
    }
}

void gui_draw_md3_progress_bar(int x, int y, int w, int h, float progress, uint32_t track_col, uint32_t fill_col) {
    if (progress < 0.0f) progress = 0.0f;
    if (progress > 1.0f) progress = 1.0f;

    int radius = h / 2;
    gui_draw_rounded_rect(x, y, w, h, radius, track_col);

    int fill_w = (int)((float)w * progress + 0.5f);
    if (fill_w > 0) {
        if (fill_w < h && fill_w > 2) fill_w = h;
        gui_draw_rounded_rect(x, y, fill_w, h, radius, fill_col);
    }
}

void gui_draw_md3_stepper(int y, const char *const *labels, int count, int active_step) {
    if (!labels || count <= 0) return;

    int start_x = 120;
    int end_x = SCREEN_W - 120;
    int cy = y + 13;
    int span = (count > 1) ? (end_x - start_x) / (count - 1) : 0;

    /* Connector lines between adjacent step circles */
    for (int s = 0; s < count - 1; s++) {
        int x0 = start_x + s * span + 18;
        int x1 = start_x + (s + 1) * span - 18;
        if (x1 > x0) {
            uint32_t line_col = (s < active_step) ? MD3_DARK_TERTIARY : MD3_DARK_OUTLINE_VARIANT;
            gui_draw_rect(x0, cy - 1, x1 - x0, 2, line_col);
        }
    }

    int lh = gui_get_md3_line_height(MD3_FONT_LABEL_SM);
    for (int s = 0; s < count; s++) {
        int cx = (count > 1) ? (start_x + s * span) : (SCREEN_W / 2);

        if (s < active_step) {
            gui_draw_circle(cx, cy, 12, MD3_DARK_TERTIARY);
            draw_aa_segment(cx - 4, cy + 0, cx - 1, cy + 4, 1.3f, MD3_DARK_ON_TERTIARY);
            draw_aa_segment(cx - 1, cy + 4, cx + 5, cy - 4, 1.3f, MD3_DARK_ON_TERTIARY);
        } else if (s == active_step) {
            gui_draw_circle(cx, cy, 15, MD3_RGBA(168, 199, 250, 70));
            gui_draw_circle(cx, cy, 12, MD3_DARK_PRIMARY);
            char num_buf[16];
            snprintf(num_buf, sizeof(num_buf), "%d", s + 1);
            gui_draw_md3_text_centered(cx, cy - lh / 2, num_buf, MD3_DARK_ON_PRIMARY, MD3_FONT_LABEL_SM);
        } else {
            gui_draw_circle(cx, cy, 12, MD3_DARK_SURFACE_CONTAINER_HIGH);
            gui_draw_rounded_outline(cx - 12, cy - 12, 24, 24, 12, 1, MD3_DARK_OUTLINE_VARIANT);
            char num_buf[16];
            snprintf(num_buf, sizeof(num_buf), "%d", s + 1);
            gui_draw_md3_text_centered(cx, cy - lh / 2, num_buf, MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);
        }

        uint32_t lbl_col = (s <= active_step) ? MD3_DARK_ON_SURFACE : MD3_DARK_ON_SURFACE_VARIANT;
        gui_draw_md3_text_centered(cx, y + 30, labels[s], lbl_col, MD3_FONT_LABEL_SM);
    }
}

void gui_draw_card(int x, int y, int w, int h, uint32_t bg_color, uint32_t border_color) {
    GuiRect r = {x, y, w, h};
    gui_draw_md3_card(&r, MD3_RADIUS_LG, bg_color, border_color, 1);
}

void gui_draw_badge(int x, int y, const char *text, uint32_t bg, uint32_t fg) {
    gui_draw_md3_chip(x, y, text, bg, fg, MD3_RGBA(0, 0, 0, 0));
}

void gui_draw_action_button(const GuiRect *r, const char *title, const char *subtext, const char *badge, uint32_t bg_color, int pressed) {
    Md3ButtonStyle style = MD3_BTN_TONAL;
    if (bg_color == MD3_DARK_PRIMARY_CONTAINER || bg_color == MD3_DARK_PRIMARY) {
        style = MD3_BTN_FILLED_PRIMARY;
    } else if (bg_color == MD3_DARK_TERTIARY_CONTAINER) {
        style = MD3_BTN_FILLED_TERTIARY;
    } else if (bg_color == MD3_DARK_WARNING_CONTAINER) {
        style = MD3_BTN_FILLED_WARNING;
    }
    gui_draw_md3_button(r, title, subtext, badge, style, pressed);
}

void gui_draw_progress_bar(int x, int y, int w, int h, float progress, uint32_t bg, uint32_t fill) {
    gui_draw_md3_progress_bar(x, y, w, h, progress, bg, fill);
}

void gui_draw_progress_modal(const char *title, const char *cur_file, float progress, const char *status_str, const char *badge_prompt) {
    gui_clear_screen();

    int mw = 640;
    int mh = 250;
    int mx = (SCREEN_W - mw) / 2;
    int my = (SCREEN_H - mh) / 2;

    GuiRect r_modal = {mx, my, mw, mh};
    gui_draw_md3_card(&r_modal, MD3_RADIUS_XXL, MD3_DARK_SURFACE_CONTAINER_HIGH, MD3_DARK_OUTLINE_VARIANT, 1);

    if (title) {
        gui_draw_md3_text_clipped(mx + 28, my + 24, mw - 56, title, MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_LG);
    }
    gui_draw_rect(mx + 28, my + 62, mw - 56, 1, MD3_DARK_OUTLINE_VARIANT);

    if (cur_file) {
        gui_draw_md3_text_clipped(mx + 28, my + 78, mw - 56, cur_file, MD3_DARK_ON_SURFACE, MD3_FONT_BODY_MD);
    }

    gui_draw_md3_progress_bar(mx + 28, my + 114, mw - 56, 10, progress, MD3_DARK_SURFACE_CONTAINER_LOWEST, MD3_DARK_PRIMARY);

    if (status_str) {
        gui_draw_md3_text_clipped(mx + 28, my + 142, mw - 56, status_str, MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);
    }

    if (badge_prompt) {
        int pw = gui_measure_md3_text(MD3_FONT_LABEL_LG, badge_prompt) + 32;
        if (pw > mw - 56) pw = mw - 56;
        GuiRect r_prompt = {mx + (mw - pw) / 2, my + mh - 54, pw, 32};
        gui_draw_rounded_rect(r_prompt.x, r_prompt.y, r_prompt.w, r_prompt.h, r_prompt.h / 2, MD3_DARK_PRIMARY_CONTAINER);
        int lh = gui_get_md3_line_height(MD3_FONT_LABEL_LG);
        gui_draw_md3_text_centered(mx + mw / 2, r_prompt.y + (r_prompt.h - lh) / 2, badge_prompt, MD3_DARK_ON_PRIMARY_CONTAINER, MD3_FONT_LABEL_LG);
    }

    gui_swap_buffers();
}

uint32_t gui_wait_button_press(uint32_t mask) {
    SceCtrlData pad;
    GuiTouchState ts;
    memset(&ts, 0, sizeof(ts));

    while (1) {
        sceCtrlPeekBufferPositive(0, &pad, 1);
        gui_touch_poll(&ts);
        if (!(pad.buttons & mask) && !ts.is_down)
            break;
        gui_wait_vblank();
    }
    while (1) {
        sceCtrlPeekBufferPositive(0, &pad, 1);
        gui_touch_poll(&ts);
        if (ts.just_pressed) {
            return SCE_CTRL_CROSS;
        }
        if (pad.buttons & mask) {
            uint32_t pressed = pad.buttons & mask;
            while (1) {
                sceCtrlPeekBufferPositive(0, &pad, 1);
                if (!(pad.buttons & pressed))
                    break;
                gui_wait_vblank();
            }
            return pressed;
        }
        gui_wait_vblank();
    }
}
