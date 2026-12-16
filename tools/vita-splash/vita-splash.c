/*
 * vita-splash.c
 * Material Design 3 Animated Direct-Framebuffer Boot Splash for LinuxOnVita.
 * Displays an animated MD3 indeterminate progress indicator and live init status
 * from /run/vita-splash.msg. Pressing SELECT (or L / ESC) reveals the boot log.
 */

#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "../../app/md3_fonts.h"
#include "../../design/md3_tokens.h"

static int g_scr_w = 960;
static int g_scr_h = 544;

static volatile sig_atomic_t g_running = 1;
static int g_fb_fd = -1;
static uint8_t *g_fb_mem = NULL;
static long g_fb_map_size = 0;
static struct fb_var_screeninfo g_vinfo;
static struct fb_fix_screeninfo g_finfo;
static uint32_t *g_backbuf = NULL;

static void handle_sig(int sig) {
  (void)sig;
  g_running = 0;
}

static inline uint32_t blend_pixel(uint32_t dst, uint32_t src, uint8_t alpha) {
  if (alpha == 0) return dst;
  if (alpha == 255) return src | 0xFF000000u;
  uint32_t a = (uint32_t)alpha, inv = 255u - a;
  uint32_t dr = dst & 0xFFu, dg = (dst >> 8) & 0xFFu, db = (dst >> 16) & 0xFFu;
  uint32_t sr = src & 0xFFu, sg = (src >> 8) & 0xFFu, sb = (src >> 16) & 0xFFu;
  return 0xFF000000u |
         (((sb * a + db * inv + 127u) / 255u) << 16) |
         (((sg * a + dg * inv + 127u) / 255u) << 8) |
         ((sr * a + dr * inv + 127u) / 255u);
}

static inline void put_pixel_alpha(int x, int y, uint32_t color, uint8_t cov) {
  if (x < 0 || x >= g_scr_w || y < 0 || y >= g_scr_h || cov == 0) return;
  uint8_t src_a = (uint8_t)((color >> 24) & 0xFFu);
  uint8_t eff_a = (uint8_t)(((uint32_t)src_a * (uint32_t)cov + 127u) / 255u);
  if (eff_a == 0) return;
  uint32_t *p = &g_backbuf[y * g_scr_w + x];
  *p = blend_pixel(*p, color, eff_a);
}

static void draw_rect(int x, int y, int w, int h, uint32_t color) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > g_scr_w) w = g_scr_w - x;
  if (y + h > g_scr_h) h = g_scr_h - y;
  if (w <= 0 || h <= 0) return;
  uint32_t opaque = color | 0xFF000000u;
  for (int j = y; j < y + h; j++) {
    uint32_t *row = &g_backbuf[j * g_scr_w];
    for (int i = x; i < x + w; i++) row[i] = opaque;
  }
}

static void draw_rounded_rect(int x, int y, int w, int h, int radius, uint32_t color) {
  if (w <= 0 || h <= 0) return;
  int max_r = (w < h ? w : h) / 2;
  if (radius > max_r) radius = max_r;
  if (radius <= 0) { draw_rect(x, y, w, h, color); return; }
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

static int measure_text(Md3FontId fid, const char *str) {
  const Md3Font *f = md3_get_font(fid);
  if (!f || !str) return 0;
  int w = 0;
  while (*str) {
    unsigned char c = (unsigned char)*str++;
    if (c < f->first_char || c > f->last_char) c = '?';
    w += f->glyphs[c - f->first_char].xadvance;
  }
  return w;
}

static void draw_text_centered(int cx, int y, const char *str, uint32_t color, Md3FontId fid) {
  const Md3Font *f = md3_get_font(fid);
  if (!f || !str) return;
  int pen_x = cx - measure_text(fid, str) / 2;
  int baseline_y = y + f->ascent;
  while (*str) {
    unsigned char c = (unsigned char)*str++;
    if (c < f->first_char || c > f->last_char) c = '?';
    const Md3Glyph *g = &f->glyphs[c - f->first_char];
    if (g->w > 0 && g->h > 0) {
      int gx0 = pen_x + g->xoff, gy0 = baseline_y + g->yoff;
      const uint8_t *bmp = &f->bitmap[g->offset];
      for (int row = 0; row < g->h; row++) {
        int py = gy0 + row;
        if (py < 0 || py >= g_scr_h) continue;
        uint32_t *fb_row = &g_backbuf[py * g_scr_w];
        const uint8_t *src_row = &bmp[row * g->w];
        for (int col = 0; col < g->w; col++) {
          uint8_t cov = src_row[col];
          if (!cov) continue;
          int px = gx0 + col;
          if (px >= 0 && px < g_scr_w) fb_row[px] = blend_pixel(fb_row[px], color, cov);
        }
      }
    }
    pen_x += g->xadvance;
  }
}

static void fb_fill_surface(void) {
  if (!g_fb_mem) return;
  int fast_abgr = (g_vinfo.bits_per_pixel == 32 && g_vinfo.red.offset == 0 &&
                   g_vinfo.green.offset == 8 && g_vinfo.blue.offset == 16);
  uint32_t r_off = g_vinfo.red.offset, g_off = g_vinfo.green.offset, b_off = g_vinfo.blue.offset;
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

static void fb_present(void) {
  if (!g_fb_mem || !g_backbuf) return;
  int copy_w = (int)g_vinfo.xres < g_scr_w ? (int)g_vinfo.xres : g_scr_w;
  int copy_h = (int)g_vinfo.yres < g_scr_h ? (int)g_vinfo.yres : g_scr_h;
  int fast_abgr = (g_vinfo.bits_per_pixel == 32 && g_vinfo.red.offset == 0 &&
                   g_vinfo.green.offset == 8 && g_vinfo.blue.offset == 16);
  uint32_t r_off = g_vinfo.red.offset, g_off = g_vinfo.green.offset, b_off = g_vinfo.blue.offset;
  uint32_t a_off = g_vinfo.transp.length ? g_vinfo.transp.offset : 24u;
  for (int y = 0; y < copy_h; y++) {
    uint32_t *dst = (uint32_t *)(g_fb_mem + (size_t)y * g_finfo.line_length);
    const uint32_t *src = &g_backbuf[y * g_scr_w];
    if (fast_abgr) {
      memcpy(dst, src, (size_t)copy_w * 4u);
    } else {
      for (int x = 0; x < copy_w; x++) {
        uint32_t p = src[x];
        dst[x] = ((p & 0xFFu) << r_off) | (((p >> 8) & 0xFFu) << g_off) |
                 (((p >> 16) & 0xFFu) << b_off) | (0xFFu << a_off);
      }
    }
  }
}

static void read_status_msg(char *out, size_t len) {
  FILE *f = fopen("/run/vita-splash.msg", "r");
  if (!f) {
    snprintf(out, len, "Starting LinuxOnVita...");
    return;
  }
  if (!fgets(out, (int)len, f)) {
    snprintf(out, len, "Starting LinuxOnVita...");
  }
  fclose(f);
  size_t n = strlen(out);
  while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = '\0';
  if (!out[0]) snprintf(out, len, "Starting LinuxOnVita...");
}

static int open_input_fds(int *fds, int max_fds) {
  int count = 0;
  char path[64], name[128];
  for (int i = 0; i < 32 && count < max_fds; i++) {
    snprintf(path, sizeof(path), "/dev/input/event%d", i);
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) continue;
    memset(name, 0, sizeof(name));
    if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) >= 0 &&
        (strcasestr(name, "buttons") || strcasestr(name, "vita-buttons") ||
         strcasestr(name, "keyboard") || strcasestr(name, "gamepad"))) {
      fds[count++] = fd;
    } else {
      close(fd);
    }
  }
  return count;
}

static int check_verbose_hotkey(int *fds, int count) {
  for (int i = 0; i < count; i++) {
    struct input_event ev;
    while (read(fds[i], &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
      if (ev.type == EV_KEY && ev.value == 1 &&
          (ev.code == BTN_SELECT || ev.code == BTN_TL || ev.code == KEY_ESC)) {
        return 1;
      }
    }
  }
  return 0;
}

static void reveal_boot_log(void) {
  int vfd = open("/run/vita-splash.verbose", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (vfd >= 0) close(vfd);

  if (g_fb_mem) memset(g_fb_mem, 0, (size_t)g_fb_map_size);
  int tfd = open("/dev/tty1", O_WRONLY);
  if (tfd >= 0) {
    const char *rst = "\033[?25h\033[2J\033[1;1H";
    if (write(tfd, rst, strlen(rst)) < 0) {}
    close(tfd);
  }
  if (system("dmesg -n 7 >/dev/null 2>&1; dmesg | tail -n 25 > /dev/tty1 2>/dev/null; [ -f /tmp/boot-init.log ] && cat /tmp/boot-init.log > /dev/tty1 2>/dev/null") != 0) {}
}

int main(void) {
  signal(SIGTERM, handle_sig);
  signal(SIGINT, handle_sig);

  g_fb_fd = open("/dev/fb0", O_RDWR);
  if (g_fb_fd < 0) return 1;
  if (ioctl(g_fb_fd, FBIOGET_VSCREENINFO, &g_vinfo) < 0 ||
      ioctl(g_fb_fd, FBIOGET_FSCREENINFO, &g_finfo) < 0) {
    close(g_fb_fd);
    return 1;
  }
  g_scr_w = (g_vinfo.xres > 0) ? (int)g_vinfo.xres : 960;
  g_scr_h = (g_vinfo.yres > 0) ? (int)g_vinfo.yres : 544;
  g_backbuf = (uint32_t *)malloc((size_t)g_scr_w * (size_t)g_scr_h * sizeof(uint32_t));
  if (!g_backbuf) {
    close(g_fb_fd);
    return 1;
  }

  g_fb_map_size = (long)g_finfo.line_length * (long)g_vinfo.yres_virtual;
  if (g_fb_map_size <= 0) g_fb_map_size = (long)g_finfo.line_length * (long)g_vinfo.yres;
  g_fb_mem = (uint8_t *)mmap(NULL, (size_t)g_fb_map_size, PROT_READ | PROT_WRITE, MAP_SHARED, g_fb_fd, 0);
  if (g_fb_mem == MAP_FAILED) {
    free(g_backbuf);
    close(g_fb_fd);
    return 1;
  }
  fb_fill_surface();

  int input_fds[8];
  int input_cnt = open_input_fds(input_fds, 8);
  int frame = 0;

  while (g_running) {
    if (frame % 30 == 0 && input_cnt == 0) {
      input_cnt = open_input_fds(input_fds, 8);
    }
    if (check_verbose_hotkey(input_fds, input_cnt)) {
      reveal_boot_log();
      break;
    }

    int total_px = g_scr_w * g_scr_h;
    for (int i = 0; i < total_px; i++) g_backbuf[i] = MD3_DARK_SURFACE;

    int cx = g_scr_w / 2;
    int cy = g_scr_h / 2;

    /* Centered MD3 Brand & Indeterminate Progress Indicator */
    draw_rounded_rect(cx - 22, cy - 104, 44, 8, 4, MD3_DARK_PRIMARY);
    draw_text_centered(cx, cy - 78, "LinuxOnVita", MD3_DARK_ON_SURFACE, MD3_FONT_TITLE_LG);
    draw_text_centered(cx, cy - 40,
                       g_scr_w >= 1280 ? "PlayStation TV - Linux 6.12"
                                       : "PlayStation Vita - Linux 6.12",
                       MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_BODY_MD);

    int track_w = 340, track_h = 8;
    int track_x = cx - track_w / 2, track_y = cy + 4;
    draw_rounded_rect(track_x, track_y, track_w, track_h, 4, MD3_DARK_SURFACE_CONTAINER_HIGHEST);

    float phase = (float)(frame % 60) / 60.0f;
    float eased = 0.5f - 0.5f * cosf(phase * 3.14159265f);
    int ind_w = 104;
    int ind_x = track_x + (int)(eased * (float)(track_w - ind_w));
    if (frame % 120 >= 60) {
      ind_x = track_x + (track_w - ind_w) - (int)(eased * (float)(track_w - ind_w));
    }
    draw_rounded_rect(ind_x, track_y, ind_w, track_h, 4, MD3_DARK_PRIMARY);

    char msg[128];
    read_status_msg(msg, sizeof(msg));
    draw_text_centered(cx, cy + 32, msg, MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_LG);

    draw_rounded_rect(cx - 124, g_scr_h - 68, 248, 28, 14, MD3_DARK_SURFACE_CONTAINER);
    draw_text_centered(cx, g_scr_h - 62, "Press SELECT to show boot log", MD3_DARK_ON_SURFACE_VARIANT, MD3_FONT_LABEL_SM);

    fb_present();
    usleep(33000);
    frame++;
  }

  for (int i = 0; i < input_cnt; i++) close(input_fds[i]);
  munmap(g_fb_mem, (size_t)g_fb_map_size);
  free(g_backbuf);
  close(g_fb_fd);
  return 0;
}
