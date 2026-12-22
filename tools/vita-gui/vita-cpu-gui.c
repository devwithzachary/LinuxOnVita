/*
 * vita-cpu-gui.c - Native C + X11 CPU Power Profiles Manager for LinuxOnVita
 *
 * Pure C X11 binary styled with Vita-Cobalt Material Design 3 tokens,
 * anti-aliased elevated cards/pills, and Noto Sans MD3 typography.
 */

#include "x11_mini.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define WIN_W 540
#define WIN_H 474

typedef struct {
    const char *id;
    const char *title;
    const char *desc;
    const char *tag;
    uint32_t    accent;
} CpuProfile;

static const CpuProfile PROFILES[5] = {
    { "overclock", "500 MHz Overclock",  "Opt-in boost clock (monitor thermals)",  "OC",   MD3_ERROR     },
    { "max",       "444 MHz Max",        "Fixed maximum stock clock for gaming",   "MAX",  MD3_WARNING   },
    { "balanced",  "333 MHz Balanced",   "Fixed 333 MHz clock (standard desktop)", "BAL",  MD3_PRIMARY   },
    { "schedutil", "Dynamic (Schedutil)","Auto-scales 111 - 444 MHz by CPU load",  "AUTO", MD3_TERTIARY  },
    { "powersave", "111 MHz Powersave",  "Minimum clock for maximum battery life", "LOW",  MD3_SECONDARY }
};

typedef struct {
    int      cur_mhz;
    int      pmic_temp_c;
    int      boost_on;
    char     gov[32];
    int      active_idx;
    int      hover_idx;
    char     status_msg[80];
    uint32_t status_col;
} CpuState;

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

static int read_pmic_temp_c(void) {
    char path[96], name[32], tbuf[32];
    int i;

    for (i = 0; i < 6; i++) {
        snprintf(path, sizeof(path), "/sys/class/hwmon/hwmon%d/name", i);
        read_sysfs_line(path, name, sizeof(name));
        if (strcmp(name, "vita_thermal") == 0) {
            snprintf(path, sizeof(path), "/sys/class/hwmon/hwmon%d/temp2_input", i);
            read_sysfs_line(path, tbuf, sizeof(tbuf));
            if (tbuf[0]) {
                return (int)(strtol(tbuf, NULL, 10) / 1000L);
            }
        }
    }
    return -999;
}

static void refresh_cpu(CpuState *st) {
    char buf[64];
    long khz = 0;

    read_sysfs_line("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", buf, sizeof(buf));
    if (buf[0]) {
        khz = strtol(buf, NULL, 10);
        st->cur_mhz = (int)(khz / 1000L);
    } else {
        st->cur_mhz = 0;
    }

    st->pmic_temp_c = read_pmic_temp_c();

    read_sysfs_line("/sys/devices/system/cpu/cpufreq/boost", buf, sizeof(buf));
    st->boost_on = (buf[0] == '1') ? 1 : 0;

    read_sysfs_line("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor", st->gov, sizeof(st->gov));
    if (!st->gov[0]) snprintf(st->gov, sizeof(st->gov), "unknown");

    if (strcmp(st->gov, "schedutil") == 0 || strcmp(st->gov, "ondemand") == 0) {
        st->active_idx = 3;
    } else if (st->cur_mhz >= 470 || (st->boost_on && strcmp(st->gov, "performance") == 0)) {
        st->active_idx = 0;
    } else if (strcmp(st->gov, "performance") == 0 || st->cur_mhz >= 400) {
        st->active_idx = 1;
    } else if (strcmp(st->gov, "powersave") == 0 || st->cur_mhz <= 150) {
        st->active_idx = 4;
    } else {
        st->active_idx = 2;
    }
}

static void apply_profile(CpuState *st, int idx) {
    char cmd[160];
    int rc;
    if (idx < 0 || idx >= 5) return;
    if (geteuid() == 0) {
        snprintf(cmd, sizeof(cmd), "/usr/bin/vita-cpu %s >/dev/null 2>&1", PROFILES[idx].id);
    } else {
        snprintf(cmd, sizeof(cmd), "sudo -n /usr/bin/vita-cpu %s >/dev/null 2>&1", PROFILES[idx].id);
    }
    rc = system(cmd);
    refresh_cpu(st);
    if (rc == 0) {
        snprintf(st->status_msg, sizeof(st->status_msg), "Applied %s", PROFILES[idx].title);
        st->status_col = MD3_TERTIARY;
    } else {
        snprintf(st->status_msg, sizeof(st->status_msg), "Failed to apply %s", PROFILES[idx].title);
        st->status_col = MD3_ERROR;
    }
}

static void render(X11Window *w, const CpuState *st) {
    char pill[32], info[80];
    int i;

    x11_clear(w, MD3_SURFACE);

    /* MD3 Top Header */
    x11_md3_text(w, 24, 20, MD3_FONT_TITLE_LG, "CPU Power Profiles", MD3_ON_SURFACE);
    if (st->pmic_temp_c > -100) {
        snprintf(info, sizeof(info), "Governor: %s  |  PMIC: %d C", st->gov, st->pmic_temp_c);
    } else {
        snprintf(info, sizeof(info), "Governor: %s", st->gov);
    }
    x11_md3_text(w, 24, 50, MD3_FONT_BODY_MD, info, MD3_ON_SURFACE_VARIANT);

    /* Live MHz Pill */
    if (st->cur_mhz > 0) {
        snprintf(pill, sizeof(pill), "%d MHz", st->cur_mhz);
    } else {
        snprintf(pill, sizeof(pill), "N/A");
    }
    {
        int pw = 96;
        int tw = x11_md3_text_width(MD3_FONT_LABEL_SM, pill);
        int lh = x11_md3_line_height(MD3_FONT_LABEL_SM);
        uint32_t pill_bg = (st->cur_mhz >= 470) ? MD3_ERROR_CONTAINER : MD3_PRIMARY_CONTAINER;
        uint32_t pill_fg = (st->cur_mhz >= 470) ? MD3_ON_ERROR_CONTAINER : MD3_ON_PRIMARY_CONTAINER;
        x11_fill_round_rect(w, WIN_W - 24 - pw, 24, pw, 28, 14, pill_bg);
        x11_md3_text(w, WIN_W - 24 - pw + (pw - tw) / 2, 24 + (28 - lh) / 2,
                     MD3_FONT_LABEL_SM, pill, pill_fg);
    }

    /* 5 MD3 Selectable Cards */
    for (i = 0; i < 5; i++) {
        int y = 82 + i * 64;
        int is_active = (st->active_idx == i);
        int is_hover = (st->hover_idx == i);
        uint32_t bg = is_active ? MD3_SURFACE_HIGHEST : (is_hover ? MD3_SURFACE_HIGH : MD3_SURFACE_CONTAINER);
        uint32_t bd = is_active ? (i == 0 ? MD3_ERROR : MD3_PRIMARY) : (is_hover ? MD3_OUTLINE : MD3_OUTLINE_VARIANT);
        int thick = is_active ? 2 : 1;

        x11_fill_round_rect(w, 24, y, WIN_W - 48, 56, 14, bg);
        x11_draw_round_outline(w, 24, y, WIN_W - 48, 56, 14, thick, bd);

        x11_md3_text(w, 42, y + 9, MD3_FONT_LABEL_LG, PROFILES[i].title, MD3_ON_SURFACE);
        x11_md3_text(w, 42, y + 30, MD3_FONT_BODY_MD, PROFILES[i].desc, MD3_ON_SURFACE_VARIANT);

        if (is_active) {
            int bw = 72;
            int tw = x11_md3_text_width(MD3_FONT_LABEL_SM, "Active");
            int lh = x11_md3_line_height(MD3_FONT_LABEL_SM);
            uint32_t abg = (i == 0) ? MD3_ERROR : MD3_PRIMARY;
            uint32_t afg = (i == 0) ? MD3_ON_ERROR : MD3_ON_PRIMARY;
            x11_fill_round_rect(w, WIN_W - 42 - bw, y + 15, bw, 26, 13, abg);
            x11_md3_text(w, WIN_W - 42 - bw + (bw - tw) / 2, y + 15 + (26 - lh) / 2,
                         MD3_FONT_LABEL_SM, "Active", afg);
        } else {
            int bw = 60;
            int tw = x11_md3_text_width(MD3_FONT_LABEL_SM, PROFILES[i].tag);
            int lh = x11_md3_line_height(MD3_FONT_LABEL_SM);
            x11_fill_round_rect(w, WIN_W - 42 - bw, y + 15, bw, 26, 13, MD3_SURFACE_HIGH);
            x11_md3_text(w, WIN_W - 42 - bw + (bw - tw) / 2, y + 15 + (26 - lh) / 2,
                         MD3_FONT_LABEL_SM, PROFILES[i].tag, PROFILES[i].accent);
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
    CpuState st;
    X11Event ev;
    int running = 1;

    memset(&st, 0, sizeof(st));
    snprintf(st.gov, sizeof(st.gov), "...");
    snprintf(st.status_msg, sizeof(st.status_msg), "Select a profile (keys 1-5)");
    st.status_col = MD3_ON_SURFACE_VARIANT;
    st.active_idx = -1;
    st.hover_idx = -1;

    w = x11_open(WIN_W, WIN_H, "CPU Power Profiles");
    if (!w) {
        fprintf(stderr, "vita-cpu-gui: failed to open X11 window\n");
        return 1;
    }

    refresh_cpu(&st);
    render(w, &st);

    while (running) {
        int got = x11_poll_event(w, &ev, 500);
        if (got < 0) break;
        if (got == 0) {
            int prev_mhz = st.cur_mhz;
            refresh_cpu(&st);
            if (st.cur_mhz != prev_mhz) render(w, &st);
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
                apply_profile(&st, ev.ch - '1');
                render(w, &st);
            }
        } else if (ev.type == X11_EV_MOUSE_DOWN && ev.button == 1) {
            int h = hit_test(ev.x, ev.y);
            if (h == 5) {
                running = 0;
            } else if (h >= 0 && h < 5) {
                apply_profile(&st, h);
                render(w, &st);
            }
        }
    }

    x11_close(w);
    return 0;
}
