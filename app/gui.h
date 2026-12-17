#ifndef GUI_H
#define GUI_H

#include <stdint.h>
#include <psp2/touch.h>
#include "../design/md3_tokens.h"
#include "md3_fonts.h"

#define SCREEN_W 960
#define SCREEN_H 544

/* Color Palette (RGBA for Sony Vita A8B8G8R8) */
#define COLOR_RGBA(r, g, b, a) MD3_RGBA(r, g, b, a)

/* Compatibility mappings to Material Design 3 Dark Roles */
#define GUI_COLOR_BG_TOP       MD3_DARK_SURFACE
#define GUI_COLOR_BG_BOT       MD3_DARK_SURFACE_CONTAINER_LOWEST
#define GUI_COLOR_CARD_BG      MD3_DARK_SURFACE_CONTAINER
#define GUI_COLOR_CARD_BORDER  MD3_DARK_OUTLINE_VARIANT
#define GUI_COLOR_CARD_SEL_BG  MD3_DARK_SURFACE_CONTAINER_HIGH
#define GUI_COLOR_CARD_SEL_BDR MD3_DARK_PRIMARY

#define GUI_COLOR_TEXT_MAIN    MD3_DARK_ON_SURFACE
#define GUI_COLOR_TEXT_MUTED   MD3_DARK_ON_SURFACE_VARIANT
#define GUI_COLOR_TEXT_DIM     MD3_DARK_OUTLINE

#define GUI_COLOR_ACCENT_CYAN  MD3_DARK_PRIMARY
#define GUI_COLOR_ACCENT_GREEN MD3_DARK_TERTIARY
#define GUI_COLOR_ACCENT_AMBER MD3_DARK_WARNING
#define GUI_COLOR_ACCENT_RED   MD3_DARK_ERROR
#define GUI_COLOR_ACCENT_BLUE  MD3_DARK_PRIMARY
#define GUI_COLOR_ACCENT_PURP  MD3_DARK_SECONDARY

/* Button Style Colors */
#define GUI_BTN_EMERALD        MD3_DARK_TERTIARY_CONTAINER
#define GUI_BTN_SKY            MD3_DARK_PRIMARY_CONTAINER
#define GUI_BTN_SLATE          MD3_DARK_SURFACE_CONTAINER_HIGH
#define GUI_BTN_AMBER          MD3_DARK_WARNING_CONTAINER

/* Rectangle structure for hit detection and layout */
typedef struct {
    int x, y, w, h;
} GuiRect;

/* Touch input state structure */
typedef struct {
    int is_down;
    int x, y;
    int was_down;
    int just_pressed;
    int just_released;
} GuiTouchState;

typedef enum {
    MD3_BTN_FILLED_PRIMARY = 0,
    MD3_BTN_FILLED_TERTIARY,
    MD3_BTN_FILLED_WARNING,
    MD3_BTN_TONAL,
    MD3_BTN_OUTLINED,
    MD3_BTN_COMPACT_TONAL
} Md3ButtonStyle;

typedef enum {
    MD3_ICON_CHECK = 0,
    MD3_ICON_WARNING,
    MD3_ICON_ERROR,
    MD3_ICON_DRIVE
} Md3IconType;

/* Subsystem initialization and double-buffered display management */
int  gui_init(void);
void gui_swap_buffers(void);
void gui_wait_vblank(void);
void gui_touch_init(void);
void gui_touch_poll(GuiTouchState *ts);
int  gui_hit_test(const GuiRect *r, int x, int y);

/* Core drawing primitives */
void gui_clear_screen(void);
void gui_draw_rect(int x, int y, int w, int h, uint32_t color);
void gui_draw_rect_outline(int x, int y, int w, int h, int thickness, uint32_t color);
void gui_draw_rounded_rect(int x, int y, int w, int h, int radius, uint32_t color);
void gui_draw_rounded_outline(int x, int y, int w, int h, int radius, int thickness, uint32_t color);
void gui_draw_circle(int cx, int cy, int r, uint32_t color);
void gui_draw_icon_status(int cx, int cy, Md3IconType type, uint32_t bg, uint32_t fg);

/* Anti-aliased MD3 TrueType text rendering */
int  gui_measure_md3_text(Md3FontId font_id, const char *str);
int  gui_get_md3_line_height(Md3FontId font_id);
void gui_draw_md3_text(int x, int y, const char *str, uint32_t color, Md3FontId font_id);
void gui_draw_md3_text_clipped(int x, int y, int max_w, const char *str, uint32_t color, Md3FontId font_id);
void gui_draw_md3_text_centered(int cx, int y, const char *str, uint32_t color, Md3FontId font_id);
void gui_draw_md3_text_right(int rx, int y, const char *str, uint32_t color, Md3FontId font_id);

/* Legacy text compatibility */
void gui_draw_char(int x, int y, char c, uint32_t color, int scale);
void gui_draw_text(int x, int y, const char *str, uint32_t color, int scale);
void gui_draw_text_centered(int cx, int y, const char *str, uint32_t color, int scale);
int  gui_get_text_width(const char *str, int scale);

/* High-level MD3 UI components */
void gui_draw_md3_card(const GuiRect *r, int radius, uint32_t bg, uint32_t border, int border_w);
int  gui_draw_md3_chip(int x, int y, const char *text, uint32_t bg, uint32_t fg, uint32_t border);
int  gui_draw_md3_chip_right(int right_x, int y, const char *text, uint32_t bg, uint32_t fg, uint32_t border);
void gui_draw_md3_button(const GuiRect *r, const char *title, const char *subtext, const char *keycap, Md3ButtonStyle style, int pressed);
void gui_draw_md3_progress_bar(int x, int y, int w, int h, float progress, uint32_t track_col, uint32_t fill_col);
void gui_draw_md3_stepper(int y, const char *const *labels, int count, int active_step);

/* Compatibility high-level components (render using MD3 styles) */
void gui_draw_card(int x, int y, int w, int h, uint32_t bg_color, uint32_t border_color);
void gui_draw_badge(int x, int y, const char *text, uint32_t bg, uint32_t fg);
void gui_draw_action_button(const GuiRect *r, const char *title, const char *subtext, const char *badge, uint32_t bg_color, int pressed);
void gui_draw_progress_bar(int x, int y, int w, int h, float progress, uint32_t bg, uint32_t fill);
void gui_draw_progress_modal(const char *title, const char *cur_file, float progress, const char *status_str, const char *badge_prompt);
uint32_t gui_wait_button_press(uint32_t mask);

#endif /* GUI_H */
