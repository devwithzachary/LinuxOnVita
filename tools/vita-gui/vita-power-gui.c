/*
 * vita-power-gui.c - Native C + X11 Power & Session Dialog for LinuxOnVita
 *
 * Pure C X11 binary styled with Vita-Cobalt Material Design 3 tokens.
 * Launched from the bottom-right XFCE4 taskbar power button.
 */

#include "x11_mini.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#define WIN_W 380
#define WIN_H 336

typedef enum {
    ACT_LOGOUT = 0,
    ACT_RESTART,
    ACT_POWEROFF,
    ACT_CANCEL,
    ACT_COUNT
} PowerAction;

static void run_detached(const char *arg0, const char *arg1, const char *arg2, const char *arg3) {
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        execlp(arg0, arg0, arg1, arg2, arg3, (char *)NULL);
        _exit(127);
    }
}

static void trigger_action(PowerAction act) {
    if (act == ACT_LOGOUT) {
        run_detached("xfce4-session-logout", "--logout", "--fast", NULL);
    } else if (act == ACT_RESTART) {
        run_detached("sudo", "/usr/bin/vita-reboot", "-f", NULL);
    } else if (act == ACT_POWEROFF) {
        run_detached("sudo", "/usr/bin/vita-reboot", "--poweroff", "-f");
    }
}

static void draw_poweroff_button(X11Window *w, int x, int y, int bw, int bh, int focused) {
    uint32_t bg = focused ? MD3_ERROR : MD3_ERROR_CONTAINER;
    uint32_t fg = focused ? MD3_ON_ERROR : MD3_ON_ERROR_CONTAINER;
    int r = bh / 2;
    int tw = x11_md3_text_width(MD3_FONT_LABEL_LG, "Power Off");
    int lh = x11_md3_line_height(MD3_FONT_LABEL_LG);

    x11_fill_round_rect(w, x, y, bw, bh, r, bg);
    x11_draw_round_outline(w, x, y, bw, bh, r, focused ? 2 : 1, MD3_ERROR);
    x11_md3_text(w, x + (bw - tw) / 2, y + (bh - lh) / 2, MD3_FONT_LABEL_LG, "Power Off", fg);
}

static void render(X11Window *w, int sel_idx) {
    int bx = 24;
    int bw = WIN_W - 48;
    int bh = 42;
    int ys[ACT_COUNT] = {96, 150, 204, 266};

    x11_clear(w, MD3_SURFACE);

    /* MD3 Header */
    x11_fill_rect(w, 0, 0, WIN_W, 76, MD3_SURFACE_LOW);
    x11_fill_rect(w, 0, 76, WIN_W, 1, MD3_OUTLINE_VARIANT);
    x11_md3_text(w, 24, 18, MD3_FONT_TITLE_LG, "Power & Session", MD3_ON_SURFACE);
    x11_md3_text(w, 24, 48, MD3_FONT_BODY_MD, "Choose a session or console action", MD3_ON_SURFACE_VARIANT);

    /* Action Buttons */
    x11_md3_button(w, bx, ys[ACT_LOGOUT], bw, bh, "Log Out",
                   sel_idx == ACT_LOGOUT ? X11_BTN_PRIMARY : X11_BTN_TONAL,
                   sel_idx == ACT_LOGOUT);
    x11_md3_button(w, bx, ys[ACT_RESTART], bw, bh, "Restart to VitaOS",
                   sel_idx == ACT_RESTART ? X11_BTN_PRIMARY : X11_BTN_TONAL,
                   sel_idx == ACT_RESTART);
    draw_poweroff_button(w, bx, ys[ACT_POWEROFF], bw, bh, sel_idx == ACT_POWEROFF);
    x11_md3_button(w, bx, ys[ACT_CANCEL], bw, bh, "Cancel",
                   X11_BTN_OUTLINED, sel_idx == ACT_CANCEL);

    x11_present(w);
}

static int hit_test(int x, int y) {
    int bx = 24;
    int bw = WIN_W - 48;
    int bh = 42;
    int ys[ACT_COUNT] = {96, 150, 204, 266};

    for (int i = 0; i < ACT_COUNT; i++) {
        if (x11_pt_in_rect(x, y, bx, ys[i], bw, bh)) {
            return i;
        }
    }
    return -1;
}

int main(void) {
    X11Window *w;
    X11Event ev;
    int sel_idx = ACT_LOGOUT;
    int running = 1;

    w = x11_open(WIN_W, WIN_H, "Power & Session");
    if (!w) {
        fprintf(stderr, "vita-power-gui: failed to open X11 window\n");
        return 1;
    }

    render(w, sel_idx);

    while (running) {
        int got = x11_poll_event(w, &ev, 250);
        if (got < 0) break;
        if (got == 0) continue;

        if (ev.type == X11_EV_CLOSE) {
            running = 0;
        } else if (ev.type == X11_EV_EXPOSE) {
            render(w, sel_idx);
        } else if (ev.type == X11_EV_MOUSE_MOVE) {
            int h = hit_test(ev.x, ev.y);
            if (h >= 0 && h != sel_idx) {
                sel_idx = h;
                render(w, sel_idx);
            }
        } else if (ev.type == X11_EV_KEY) {
            if (ev.keysym == 0xff1b) {
                running = 0;
            } else if (ev.keysym == 0xff52) {
                sel_idx = (sel_idx + ACT_COUNT - 1) % ACT_COUNT;
                render(w, sel_idx);
            } else if (ev.keysym == 0xff54) {
                sel_idx = (sel_idx + 1) % ACT_COUNT;
                render(w, sel_idx);
            } else if (ev.keysym == 0xff0d || ev.keysym == 0x20) {
                if (sel_idx != ACT_CANCEL) {
                    trigger_action((PowerAction)sel_idx);
                }
                running = 0;
            }
        } else if (ev.type == X11_EV_MOUSE_DOWN && ev.button == 1) {
            int h = hit_test(ev.x, ev.y);
            if (h >= 0) {
                if (h != ACT_CANCEL) {
                    trigger_action((PowerAction)h);
                }
                running = 0;
            }
        }
    }

    x11_close(w);
    return 0;
}
