/*
 * vita-usb-gui.c - Native C + X11 USB Gadget Manager for LinuxOnVita
 *
 * Pure C X11 binary styled with Vita-Cobalt Material Design 3 tokens.
 * Manages ConfigFS USB Gadget modes on PS Vita 1000 and 2000 via vita-udc.
 */

#include "x11_mini.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define WIN_W 540
#define WIN_H 474

typedef struct {
    const char *id;
    const char *title;
    const char *desc;
    const char *tag;
    uint32_t    accent;
} UsbMode;

static const UsbMode MODES[5] = {
    { "ncm",       "USB Ethernet (CDC NCM)",   "Driverless PC network & SSH (172.16.42.1/24)", "NET",  MD3_PRIMARY   },
    { "rndis",     "USB Ethernet (RNDIS)",     "Legacy Windows USB network (172.16.42.1/24)",  "WIN",  MD3_SECONDARY },
    { "serial",    "USB Serial Console (ACM)", "Exposes /dev/ttyGS0 -> PC /dev/ttyACM0",       "TTY",  MD3_TERTIARY  },
    { "composite", "Composite (NCM + Serial)", "USB Ethernet + Serial console together",       "DUAL", MD3_WARNING   },
    { "stop",      "Disable USB Gadget",       "Unbind controller and disconnect from PC",     "OFF",  MD3_ERROR     }
};

typedef struct {
    int      has_udc;
    char     udc_name[64];
    char     udc_state[32];
    char     udc_speed[32];
    char     pill_label[24];
    int      active_idx;
    int      hover_idx;
    char     status_msg[80];
    uint32_t status_col;
} UsbState;

static void read_sysfs_line(const char *path, char *buf, size_t len) {
    FILE *f = fopen(path, "r");
    buf[0] = '\0';
    if (!f) return;
    if (fgets(buf, (int)len, f)) {
        size_t n = strlen(buf);
        while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
            buf[--n] = '\0';
        }
    }
    fclose(f);
}

static int dir_exists(const char *path) {
    struct stat sb;
    return (stat(path, &sb) == 0 && S_ISDIR(sb.st_mode));
}

static void refresh_usb(UsbState *st) {
    DIR *d;
    struct dirent *de;
    char path[160];
    int has_ncm, has_rndis, has_acm, has_ms;

    st->has_udc = 0;
    st->udc_name[0] = '\0';
    snprintf(st->udc_state, sizeof(st->udc_state), "none");
    snprintf(st->udc_speed, sizeof(st->udc_speed), "UNKNOWN");

    d = opendir("/sys/class/udc");
    if (d) {
        while ((de = readdir(d)) != NULL) {
            if (de->d_name[0] == '.') continue;
            snprintf(st->udc_name, sizeof(st->udc_name), "%s", de->d_name);
            st->has_udc = 1;
            break;
        }
        closedir(d);
    }

    if (st->has_udc) {
        snprintf(path, sizeof(path), "/sys/class/udc/%s/state", st->udc_name);
        read_sysfs_line(path, st->udc_state, sizeof(st->udc_state));
        if (!st->udc_state[0]) snprintf(st->udc_state, sizeof(st->udc_state), "unknown");

        snprintf(path, sizeof(path), "/sys/class/udc/%s/current_speed", st->udc_name);
        read_sysfs_line(path, st->udc_speed, sizeof(st->udc_speed));
        if (!st->udc_speed[0]) snprintf(st->udc_speed, sizeof(st->udc_speed), "UNKNOWN");
    }

    has_ncm = dir_exists("/sys/kernel/config/usb_gadget/g_vita/functions/ncm.usb0");
    has_rndis = dir_exists("/sys/kernel/config/usb_gadget/g_vita/functions/rndis.usb0");
    has_acm = dir_exists("/sys/kernel/config/usb_gadget/g_vita/functions/acm.usb0");
    has_ms = dir_exists("/sys/kernel/config/usb_gadget/g_vita/functions/mass_storage.usb0");

    if (has_ncm && has_acm) {
        st->active_idx = 3;
        snprintf(st->pill_label, sizeof(st->pill_label), "NCM+ACM");
    } else if (has_ncm) {
        st->active_idx = 0;
        snprintf(st->pill_label, sizeof(st->pill_label), "NCM");
    } else if (has_rndis) {
        st->active_idx = 1;
        snprintf(st->pill_label, sizeof(st->pill_label), "RNDIS");
    } else if (has_acm) {
        st->active_idx = 2;
        snprintf(st->pill_label, sizeof(st->pill_label), "ACM");
    } else if (has_ms) {
        st->active_idx = -1;
        snprintf(st->pill_label, sizeof(st->pill_label), "STORAGE");
    } else {
        st->active_idx = 4;
        snprintf(st->pill_label, sizeof(st->pill_label), "OFF");
    }
}

static void apply_mode(UsbState *st, int idx) {
    char cmd[160];
    int rc;

    if (idx < 0 || idx >= 5) return;
    if (!st->has_udc) {
        snprintf(st->status_msg, sizeof(st->status_msg), "No UDC available on this model");
        st->status_col = MD3_ERROR;
        return;
    }

    if (geteuid() == 0) {
        snprintf(cmd, sizeof(cmd), "/usr/bin/vita-usb-gadget %s >/dev/null 2>&1", MODES[idx].id);
    } else {
        snprintf(cmd, sizeof(cmd), "sudo -n /usr/bin/vita-usb-gadget %s >/dev/null 2>&1", MODES[idx].id);
    }

    rc = system(cmd);
    refresh_usb(st);
    if (rc == 0) {
        snprintf(st->status_msg, sizeof(st->status_msg), "Applied %s", MODES[idx].title);
        st->status_col = MD3_TERTIARY;
    } else {
        snprintf(st->status_msg, sizeof(st->status_msg), "Failed to apply %s", MODES[idx].title);
        st->status_col = MD3_ERROR;
    }
}

static void render(X11Window *w, const UsbState *st) {
    char info[96];
    int i;

    x11_clear(w, MD3_SURFACE);

    /* MD3 Top Header */
    x11_md3_text(w, 24, 20, MD3_FONT_TITLE_LG, "USB Gadget Modes", MD3_ON_SURFACE);
    if (st->has_udc) {
        snprintf(info, sizeof(info), "State: %s  |  Speed: %s", st->udc_state, st->udc_speed);
    } else {
        snprintf(info, sizeof(info), "No UDC detected (PlayStation TV uses USB-A Host)");
    }
    x11_md3_text(w, 24, 50, MD3_FONT_BODY_MD, info, MD3_ON_SURFACE_VARIANT);

    /* Active Mode Pill */
    {
        int pw = 96;
        int tw = x11_md3_text_width(MD3_FONT_LABEL_SM, st->pill_label);
        int lh = x11_md3_line_height(MD3_FONT_LABEL_SM);
        int is_on = (strcmp(st->pill_label, "OFF") != 0);
        uint32_t pill_bg = is_on ? MD3_PRIMARY_CONTAINER : MD3_SURFACE_HIGH;
        uint32_t pill_fg = is_on ? MD3_ON_PRIMARY_CONTAINER : MD3_ON_SURFACE_VARIANT;

        x11_fill_round_rect(w, WIN_W - 24 - pw, 24, pw, 28, 14, pill_bg);
        x11_md3_text(w, WIN_W - 24 - pw + (pw - tw) / 2, 24 + (28 - lh) / 2,
                     MD3_FONT_LABEL_SM, st->pill_label, pill_fg);
    }

    /* 5 MD3 Selectable Cards */
    for (i = 0; i < 5; i++) {
        int y = 82 + i * 64;
        int is_active = (st->active_idx == i);
        int is_hover = (st->hover_idx == i);
        uint32_t bg = is_active ? MD3_SURFACE_HIGHEST : (is_hover ? MD3_SURFACE_HIGH : MD3_SURFACE_CONTAINER);
        uint32_t bd = is_active ? (i == 4 ? MD3_ERROR : MD3_PRIMARY) : (is_hover ? MD3_OUTLINE : MD3_OUTLINE_VARIANT);
        int thick = is_active ? 2 : 1;

        x11_fill_round_rect(w, 24, y, WIN_W - 48, 56, 14, bg);
        x11_draw_round_outline(w, 24, y, WIN_W - 48, 56, 14, thick, bd);

        x11_md3_text(w, 42, y + 9, MD3_FONT_LABEL_LG, MODES[i].title, MD3_ON_SURFACE);
        x11_md3_text(w, 42, y + 30, MD3_FONT_BODY_MD, MODES[i].desc, MD3_ON_SURFACE_VARIANT);

        if (is_active) {
            int bw = 72;
            int tw = x11_md3_text_width(MD3_FONT_LABEL_SM, "Active");
            int lh = x11_md3_line_height(MD3_FONT_LABEL_SM);
            uint32_t abg = (i == 4) ? MD3_ERROR : MD3_PRIMARY;
            uint32_t afg = (i == 4) ? MD3_ON_ERROR : MD3_ON_PRIMARY;
            x11_fill_round_rect(w, WIN_W - 42 - bw, y + 15, bw, 26, 13, abg);
            x11_md3_text(w, WIN_W - 42 - bw + (bw - tw) / 2, y + 15 + (26 - lh) / 2,
                         MD3_FONT_LABEL_SM, "Active", afg);
        } else {
            int bw = 60;
            int tw = x11_md3_text_width(MD3_FONT_LABEL_SM, MODES[i].tag);
            int lh = x11_md3_line_height(MD3_FONT_LABEL_SM);
            x11_fill_round_rect(w, WIN_W - 42 - bw, y + 15, bw, 26, 13, MD3_SURFACE_HIGH);
            x11_md3_text(w, WIN_W - 42 - bw + (bw - tw) / 2, y + 15 + (26 - lh) / 2,
                         MD3_FONT_LABEL_SM, MODES[i].tag, MODES[i].accent);
        }
    }

    /* Footer Bar */
    x11_fill_rect(w, 0, WIN_H - 64, WIN_W, 64, MD3_SURFACE_LOW);
    x11_fill_rect(w, 0, WIN_H - 64, WIN_W, 1, MD3_OUTLINE_VARIANT);
    x11_md3_text(w, 24, WIN_H - 40, MD3_FONT_LABEL_SM, st->status_msg, st->status_col);
    x11_md3_button(w, WIN_W - 124, WIN_H - 50, 100, 36, "Close", X11_BTN_OUTLINED, st->hover_idx == 5);

    x11_present(w);
}

static int hit_test(int x, int y) {
    int i;
    if (x11_pt_in_rect(x, y, WIN_W - 124, WIN_H - 50, 100, 36)) return 5;
    for (i = 0; i < 5; i++) {
        int cy = 82 + i * 64;
        if (x11_pt_in_rect(x, y, 24, cy, WIN_W - 48, 56)) return i;
    }
    return -1;
}

int main(void) {
    X11Window *w;
    UsbState st;
    X11Event ev;
    int running = 1;

    memset(&st, 0, sizeof(st));
    snprintf(st.status_msg, sizeof(st.status_msg), "Select a USB mode (keys 1-5)");
    st.status_col = MD3_ON_SURFACE_VARIANT;
    st.active_idx = 4;
    st.hover_idx = -1;

    w = x11_open(WIN_W, WIN_H, "USB Gadget Modes");
    if (!w) {
        fprintf(stderr, "vita-usb-gui: failed to open X11 window\n");
        return 1;
    }

    refresh_usb(&st);
    render(w, &st);

    while (running) {
        int got = x11_poll_event(w, &ev, 500);
        if (got < 0) break;
        if (got == 0) {
            char prev_state[32], prev_speed[32], prev_pill[24];
            snprintf(prev_state, sizeof(prev_state), "%s", st.udc_state);
            snprintf(prev_speed, sizeof(prev_speed), "%s", st.udc_speed);
            snprintf(prev_pill, sizeof(prev_pill), "%s", st.pill_label);
            refresh_usb(&st);
            if (strcmp(prev_state, st.udc_state) != 0 ||
                strcmp(prev_speed, st.udc_speed) != 0 ||
                strcmp(prev_pill, st.pill_label) != 0) {
                render(w, &st);
            }
            continue;
        }

        if (ev.type == X11_EV_CLOSE) {
            running = 0;
        } else if (ev.type == X11_EV_EXPOSE) {
            render(w, &st);
        } else if (ev.type == X11_EV_MOUSE_MOVE) {
            int nh = hit_test(ev.x, ev.y);
            if (nh != st.hover_idx) {
                st.hover_idx = nh;
                render(w, &st);
            }
        } else if (ev.type == X11_EV_KEY) {
            if (ev.keysym == 0xff1b) {
                running = 0;
            } else if (ev.ch >= '1' && ev.ch <= '5') {
                apply_mode(&st, ev.ch - '1');
                render(w, &st);
            }
        } else if (ev.type == X11_EV_MOUSE_DOWN && ev.button == 1) {
            int h = hit_test(ev.x, ev.y);
            if (h == 5) {
                running = 0;
            } else if (h >= 0 && h < 5) {
                apply_mode(&st, h);
                render(w, &st);
            }
        }
    }

    x11_close(w);
    return 0;
}
