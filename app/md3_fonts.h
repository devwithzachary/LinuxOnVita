#ifndef MD3_FONTS_H
#define MD3_FONTS_H

#include <stdint.h>

typedef enum {
    MD3_FONT_TITLE_LG = 0,
    MD3_FONT_TITLE_MD = 1,
    MD3_FONT_LABEL_LG = 2,
    MD3_FONT_BODY_MD = 3,
    MD3_FONT_LABEL_SM = 4,
    MD3_FONT_MONO_SM = 5,
    MD3_FONT_COUNT = 6
} Md3FontId;

typedef struct {
    uint32_t offset;
    uint8_t w;
    uint8_t h;
    int8_t xoff;
    int8_t yoff;
    uint8_t xadvance;
} Md3Glyph;

typedef struct {
    int16_t ascent;
    int16_t descent;
    int16_t line_height;
    uint8_t first_char;
    uint8_t last_char;
    const Md3Glyph *glyphs;
    const uint8_t *bitmap;
} Md3Font;

const Md3Font *md3_get_font(Md3FontId id);

#endif /* MD3_FONTS_H */
