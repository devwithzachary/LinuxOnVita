/*
 * vita-welcome-gui.c - Native C + X11 Desktop Welcome Guide for LinuxOnVita
 *
 * Pure C X11 binary styled with Vita-Cobalt Material Design 3 tokens,
 * anti-aliased rounded cards/pills, and Noto Sans MD3 typography.
 */

#include "x11_mini.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define WIN_W 660
#define WIN_H 452

static void get_conf_paths(char *dir_out, size_t dir_sz,
                           char *cfg_dir_out, size_t cfg_dir_sz,
                           char *file_out, size_t file_sz) {
    const char *home = getenv("HOME");
    if (!home || !*home) home = "/root";
    snprintf(dir_out, dir_sz, "%s/.config", home);
    snprintf(cfg_dir_out, cfg_dir_sz, "%s/.config/linuxonvita", home);
    snprintf(file_out, file_sz, "%s/.config/linuxonvita/welcome.conf", home);
}

static int read_show_welcome(void) {
    char d1[256], d2[256], path[300], line[128];
    FILE *f;
    int val = 1;

    get_conf_paths(d1, sizeof(d1), d2, sizeof(d2), path, sizeof(path));
    f = fopen(path, "r");
    if (!f) return 1;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "SHOW_WELCOME=false", 18) == 0) {
            val = 0;
            break;
        }
    }
    fclose(f);
    return val;
}

static void write_show_welcome(int show) {
    char d1[256], d2[256], path[300];
    FILE *f;

    get_conf_paths(d1, sizeof(d1), d2, sizeof(d2), path, sizeof(path));
    mkdir(d1, 0755);
    mkdir(d2, 0755);
    f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "SHOW_WELCOME=%s\n", show ? "true" : "false");
    fclose(f);
}

static void launch_terminal(void) {
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        execlp("xfce4-terminal", "xfce4-terminal", (char *)NULL);
        execlp("xterm", "xterm", (char *)NULL);
        _exit(127);
    }
}

static void draw_chip(X11Window *w, int x, int y, int cw, int ch,
                      const char *txt, uint32_t bg, uint32_t fg) {
    int r = ch / 2;
    int tw = x11_md3_text_width(MD3_FONT_LABEL_SM, txt);
    int lh = x11_md3_line_height(MD3_FONT_LABEL_SM);
    x11_fill_round_rect(w, x, y, cw, ch, r, bg);
    x11_md3_text(w, x + (cw - tw) / 2, y + (ch - lh) / 2, MD3_FONT_LABEL_SM, txt, fg);
}

static void draw_binding(X11Window *w, int x, int y, const char *key, const char *act) {
    draw_chip(w, x, y, 134, 24, key, MD3_SURFACE_HIGHEST, MD3_ON_SURFACE);
    x11_md3_text(w, x + 146, y + 3, MD3_FONT_BODY_MD, act, MD3_ON_SURFACE_VARIANT);
}

static void render(X11Window *w, int show_welcome, int hover_id) {
    x11_clear(w, MD3_SURFACE);

    /* MD3 Top Header */
    x11_md3_text(w, 28, 22, MD3_FONT_TITLE_LG, "Welcome to LinuxOnVita", MD3_ON_SURFACE);
    x11_md3_text(w, 28, 52, MD3_FONT_BODY_MD, "Alpine Linux 3.25  |  XFCE4 Hardware Desktop", MD3_ON_SURFACE_VARIANT);
    draw_chip(w, WIN_W - 148, 28, 120, 28, "SGX543 2D/3D", MD3_PRIMARY_CONTAINER, MD3_ON_PRIMARY_CONTAINER);

    /* Card 1: Handheld Controls */
    x11_fill_round_rect(w, 24, 88, WIN_W - 48, 160, 16, MD3_SURFACE_CONTAINER);
    x11_draw_round_outline(w, 24, 88, WIN_W - 48, 160, 16, 1, MD3_OUTLINE_VARIANT);
    x11_md3_text(w, 42, 102, MD3_FONT_LABEL_LG, "Handheld Controls", MD3_PRIMARY);

    draw_binding(w, 42,  134, "L-Stick / Touch", "Move cursor");
    draw_binding(w, 42,  168, "Cross / Tap",     "Left click");
    draw_binding(w, 42,  202, "Circle / 2-Tap",  "Right click");
    draw_binding(w, 344, 134, "D-Pad / R-Stick", "Arrows / Scroll");
    draw_binding(w, 344, 168, "L / R Triggers",  "Page Up / Down");
    draw_binding(w, 344, 202, "SELECT / START",  "Keyboard / Apps");

    /* Card 2: Desktop & Power */
    x11_fill_round_rect(w, 24, 262, WIN_W - 48, 114, 16, MD3_SURFACE_CONTAINER);
    x11_draw_round_outline(w, 24, 262, WIN_W - 48, 114, 16, 1, MD3_OUTLINE_VARIANT);
    x11_md3_text(w, 42, 276, MD3_FONT_LABEL_LG, "Desktop & Power", MD3_TERTIARY);
    x11_md3_text(w, 42, 304, MD3_FONT_BODY_MD, "Panel bar: Wi-Fi, Bluetooth, Volume & Battery", MD3_ON_SURFACE);
    x11_md3_text(w, 42, 326, MD3_FONT_BODY_MD, "Apps menu: Log Out, Restart to VitaOS & Shut Down", MD3_ON_SURFACE);
    x11_md3_text(w, 42, 348, MD3_FONT_MONO_SM, "vita-extras list   (optional GPU tools, WebUI, VPN & Quake)", MD3_ON_SURFACE_VARIANT);

    /* Footer Bar */
    x11_fill_rect(w, 0, WIN_H - 64, WIN_W, 64, MD3_SURFACE_LOW);
    x11_fill_rect(w, 0, WIN_H - 64, WIN_W, 1, MD3_OUTLINE_VARIANT);

    /* MD3 Checkbox */
    uint32_t chk_bg = show_welcome ? MD3_PRIMARY : (hover_id == 1 ? MD3_SURFACE_HIGH : MD3_SURFACE_CONTAINER);
    uint32_t chk_bd = show_welcome ? MD3_PRIMARY : (hover_id == 1 ? MD3_ON_SURFACE : MD3_OUTLINE);
    x11_fill_round_rect(w, 24, WIN_H - 43, 22, 22, 6, chk_bg);
    if (!show_welcome) {
        x11_draw_round_outline(w, 24, WIN_H - 43, 22, 22, 6, 2, chk_bd);
    } else {
        x11_draw_aa_check(w, 35, WIN_H - 32, MD3_ON_PRIMARY);
    }
    x11_md3_text(w, 56, WIN_H - 41, MD3_FONT_BODY_MD, "Show on startup", MD3_ON_SURFACE);

    /* MD3 Pill Buttons */
    x11_md3_button(w, WIN_W - 296, WIN_H - 50, 144, 36, "Open Terminal", X11_BTN_TONAL, hover_id == 2);
    x11_md3_button(w, WIN_W - 140, WIN_H - 50, 116, 36, "Get Started", X11_BTN_PRIMARY, hover_id == 3);

    x11_present(w);
}

static int hit_test(int x, int y) {
    if (x11_pt_in_rect(x, y, 20, WIN_H - 48, 175, 32)) return 1;
    if (x11_pt_in_rect(x, y, WIN_W - 296, WIN_H - 50, 144, 36)) return 2;
    if (x11_pt_in_rect(x, y, WIN_W - 140, WIN_H - 50, 116, 36)) return 3;
    return 0;
}

int main(void) {
    X11Window *w;
    X11Event ev;
    int show_welcome;
    int hover_id = 0;
    int running = 1;

    show_welcome = read_show_welcome();

    w = x11_open(WIN_W, WIN_H, "Welcome to LinuxOnVita");
    if (!w) {
        fprintf(stderr, "vita-welcome-gui: failed to open X11 window\n");
        return 1;
    }

    render(w, show_welcome, hover_id);

    while (running) {
        int got = x11_poll_event(w, &ev, 250);
        if (got < 0) break;
        if (got == 0) continue;

        if (ev.type == X11_EV_CLOSE) {
            running = 0;
        } else if (ev.type == X11_EV_EXPOSE) {
            render(w, show_welcome, hover_id);
        } else if (ev.type == X11_EV_MOUSE_MOVE) {
            int nh = hit_test(ev.x, ev.y);
            if (nh != hover_id) {
                hover_id = nh;
                render(w, show_welcome, hover_id);
            }
        } else if (ev.type == X11_EV_KEY) {
            if (ev.keysym == 0xff1b || ev.keysym == 0xff0d) {
                running = 0;
            }
        } else if (ev.type == X11_EV_MOUSE_DOWN && ev.button == 1) {
            int h = hit_test(ev.x, ev.y);
            if (h == 1) {
                show_welcome = !show_welcome;
                write_show_welcome(show_welcome);
                render(w, show_welcome, hover_id);
            } else if (h == 2) {
                launch_terminal();
            } else if (h == 3) {
                running = 0;
            }
        }
    }

    x11_close(w);
    return 0;
}
