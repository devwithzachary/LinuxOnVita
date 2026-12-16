#ifndef X11_MINI_H
#define X11_MINI_H

#include <stdint.h>
#include <stddef.h>
#include "../../app/md3_fonts.h"

/* Vita-Cobalt Material Design 3 Dark Tokens (0x00RRGGBB) */
#define MD3_SURFACE                 0x0E1117
#define MD3_SURFACE_DIM             0x0A0D12
#define MD3_SURFACE_LOW             0x151A23
#define MD3_SURFACE_CONTAINER       0x1A202B
#define MD3_SURFACE_HIGH            0x222A38
#define MD3_SURFACE_HIGHEST         0x2C3546

#define MD3_PRIMARY                 0xA8C7FA
#define MD3_ON_PRIMARY              0x002F6C
#define MD3_PRIMARY_CONTAINER       0x0B479A
#define MD3_ON_PRIMARY_CONTAINER    0xD6E3FF

#define MD3_SECONDARY               0xBCC7DC
#define MD3_SECONDARY_CONTAINER     0x3D4758
#define MD3_ON_SECONDARY_CONTAINER  0xD8E3F8

#define MD3_TERTIARY                0x7CD9B8
#define MD3_ON_TERTIARY             0x003828
#define MD3_TERTIARY_CONTAINER      0x00513B
#define MD3_ON_TERTIARY_CONTAINER   0x99F6D4

#define MD3_WARNING                 0xFFD07A
#define MD3_ON_WARNING              0x422C00
#define MD3_WARNING_CONTAINER       0x5F4100
#define MD3_ON_WARNING_CONTAINER    0xFFDEA8

#define MD3_ERROR                   0xFFB4AB
#define MD3_ON_ERROR                0x690005
#define MD3_ERROR_CONTAINER         0x93000A
#define MD3_ON_ERROR_CONTAINER      0xFFDAD6

#define MD3_ON_SURFACE              0xE2E8F0
#define MD3_ON_SURFACE_VARIANT      0xB9C3D3
#define MD3_OUTLINE                 0x8490A4
#define MD3_OUTLINE_VARIANT         0x394254

/* Legacy COL_* aliases mapped to MD3 palette for vita-gpu-gui compatibility */
#define COL_BG           MD3_SURFACE
#define COL_HEADER       MD3_SURFACE_LOW
#define COL_CARD         MD3_SURFACE_CONTAINER
#define COL_CARD_HOVER   MD3_SURFACE_HIGH
#define COL_CARD_SEL     MD3_SURFACE_HIGHEST
#define COL_BORDER       MD3_OUTLINE_VARIANT
#define COL_COBALT       0x2F7CF6
#define COL_COBALT_LIGHT MD3_PRIMARY
#define COL_CYAN         MD3_TERTIARY
#define COL_BLUE         MD3_PRIMARY_CONTAINER
#define COL_BLUE_HOVER   0x1559BA
#define COL_GREEN        MD3_TERTIARY
#define COL_AMBER        MD3_WARNING
#define COL_RED          MD3_ERROR
#define COL_TEXT         MD3_ON_SURFACE
#define COL_TEXT_DIM     MD3_ON_SURFACE_VARIANT
#define COL_TEXT_DARK    MD3_SURFACE

typedef enum {
    X11_BTN_PRIMARY = 0,
    X11_BTN_TONAL,
    X11_BTN_OUTLINED
} X11BtnStyle;

typedef enum {
    X11_EV_NONE = 0,
    X11_EV_EXPOSE,
    X11_EV_MOUSE_MOVE,
    X11_EV_MOUSE_DOWN,
    X11_EV_MOUSE_UP,
    X11_EV_KEY,
    X11_EV_CLOSE
} X11EventType;

typedef struct {
    X11EventType type;
    int x;
    int y;
    int button;     /* 1 = Left, 3 = Right, 4 = WheelUp, 5 = WheelDown */
    char ch;        /* Printable ASCII if applicable, else 0 */
    uint32_t keysym;
} X11Event;

typedef struct {
    int fd;
    uint32_t rid_base;
    uint32_t root_win;
    uint32_t root_visual;
    uint8_t root_depth;
    uint8_t bpp;        /* 32 or 16 */
    uint16_t screen_w;
    uint16_t screen_h;
    uint32_t max_req_bytes;

    uint32_t win;
    uint32_t gc;
    uint32_t atom_wm_protocols;
    uint32_t atom_wm_delete;

    int width;
    int height;
    uint32_t *fb;       /* 0x00RRGGBB backbuffer */
    uint8_t *xmit_buf;  /* Converted pixel strip buffer */

    uint8_t min_keycode;
    uint8_t max_keycode;
    uint8_t keysyms_per_kc;
    uint32_t *keymap;
} X11Window;

/* Window lifecycle */
X11Window *x11_open(int width, int height, const char *title);
void x11_close(X11Window *w);
void x11_present(X11Window *w);

/* Event polling: timeout_ms = -1 blocks, 0 returns immediately */
int x11_poll_event(X11Window *w, X11Event *ev, int timeout_ms);

/* 2D Drawing Primitives */
void x11_clear(X11Window *w, uint32_t color);
void x11_fill_rect(X11Window *w, int x, int y, int rw, int rh, uint32_t color);
void x11_draw_rect(X11Window *w, int x, int y, int rw, int rh, uint32_t color);
void x11_fill_round_rect(X11Window *w, int x, int y, int rw, int rh, int r, uint32_t color);
void x11_draw_round_rect(X11Window *w, int x, int y, int rw, int rh, int r, uint32_t color);
void x11_draw_round_outline(X11Window *w, int x, int y, int rw, int rh, int r, int thickness, uint32_t color);
void x11_draw_aa_check(X11Window *w, int cx, int cy, uint32_t color);

/* Legacy 8x16 pixel font rendering */
void x11_draw_text(X11Window *w, int x, int y, const char *str, uint32_t color, int scale);
int x11_text_width(const char *str, int scale);

/* Material Design 3 anti-aliased typography & pill buttons */
int x11_md3_line_height(Md3FontId fid);
int x11_md3_text_width(Md3FontId fid, const char *str);
void x11_md3_text(X11Window *w, int x, int y, Md3FontId fid, const char *str, uint32_t color);
void x11_md3_button(X11Window *w, int x, int y, int bw, int bh, const char *label, int style, int hovered);

/* Helper UI components */
int x11_pt_in_rect(int px, int py, int rx, int ry, int rw, int rh);
void x11_draw_button(X11Window *w, int x, int y, int bw, int bh, const char *label,
                     uint32_t bg, uint32_t border, uint32_t fg, int scale);

#endif /* X11_MINI_H */
