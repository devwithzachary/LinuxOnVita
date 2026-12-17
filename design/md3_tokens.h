#ifndef MD3_TOKENS_H
#define MD3_TOKENS_H

#include <stdint.h>

/* Sony Vita A8B8G8R8 packed pixel format (R in low byte, A in high byte) */
#define MD3_RGBA(r, g, b, a) \
    (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

/* Dark Theme Color Roles ("Vita Cobalt", seed #2F7CF6) */
#define MD3_DARK_SURFACE                   MD3_RGBA(14, 17, 23, 255)    /* #0E1117 */
#define MD3_DARK_SURFACE_DIM               MD3_RGBA(10, 13, 18, 255)    /* #0A0D12 */
#define MD3_DARK_SURFACE_BRIGHT            MD3_RGBA(52, 59, 75, 255)    /* #343B4B */
#define MD3_DARK_SURFACE_CONTAINER_LOWEST  MD3_RGBA(9, 12, 17, 255)     /* #090C11 */
#define MD3_DARK_SURFACE_CONTAINER_LOW     MD3_RGBA(21, 26, 35, 255)    /* #151A23 */
#define MD3_DARK_SURFACE_CONTAINER         MD3_RGBA(26, 32, 43, 255)    /* #1A202B */
#define MD3_DARK_SURFACE_CONTAINER_HIGH    MD3_RGBA(34, 42, 56, 255)    /* #222A38 */
#define MD3_DARK_SURFACE_CONTAINER_HIGHEST MD3_RGBA(44, 53, 70, 255)    /* #2C3546 */

#define MD3_DARK_PRIMARY                   MD3_RGBA(168, 199, 250, 255) /* #A8C7FA */
#define MD3_DARK_ON_PRIMARY                MD3_RGBA(0, 47, 108, 255)    /* #002F6C */
#define MD3_DARK_PRIMARY_CONTAINER         MD3_RGBA(11, 71, 154, 255)   /* #0B479A */
#define MD3_DARK_ON_PRIMARY_CONTAINER      MD3_RGBA(214, 227, 255, 255) /* #D6E3FF */

#define MD3_DARK_SECONDARY                 MD3_RGBA(188, 199, 220, 255) /* #BCC7DC */
#define MD3_DARK_ON_SECONDARY              MD3_RGBA(38, 49, 65, 255)    /* #263141 */
#define MD3_DARK_SECONDARY_CONTAINER       MD3_RGBA(61, 71, 88, 255)    /* #3D4758 */
#define MD3_DARK_ON_SECONDARY_CONTAINER    MD3_RGBA(216, 227, 248, 255) /* #D8E3F8 */

#define MD3_DARK_TERTIARY                  MD3_RGBA(124, 217, 184, 255) /* #7CD9B8 */
#define MD3_DARK_ON_TERTIARY               MD3_RGBA(0, 56, 40, 255)     /* #003828 */
#define MD3_DARK_TERTIARY_CONTAINER        MD3_RGBA(0, 81, 59, 255)     /* #00513B */
#define MD3_DARK_ON_TERTIARY_CONTAINER     MD3_RGBA(153, 246, 212, 255) /* #99F6D4 */

#define MD3_DARK_ERROR                     MD3_RGBA(255, 180, 171, 255) /* #FFB4AB */
#define MD3_DARK_ON_ERROR                  MD3_RGBA(105, 0, 5, 255)      /* #690005 */
#define MD3_DARK_ERROR_CONTAINER           MD3_RGBA(147, 0, 10, 255)    /* #93000A */
#define MD3_DARK_ON_ERROR_CONTAINER        MD3_RGBA(255, 218, 214, 255) /* #FFDAD6 */

#define MD3_DARK_WARNING                   MD3_RGBA(255, 208, 122, 255) /* #FFD07A */
#define MD3_DARK_ON_WARNING                MD3_RGBA(66, 44, 0, 255)     /* #422C00 */
#define MD3_DARK_WARNING_CONTAINER         MD3_RGBA(95, 65, 0, 255)     /* #5F4100 */
#define MD3_DARK_ON_WARNING_CONTAINER      MD3_RGBA(255, 222, 168, 255) /* #FFDEA8 */

#define MD3_DARK_ON_SURFACE                MD3_RGBA(226, 232, 240, 255) /* #E2E8F0 */
#define MD3_DARK_ON_SURFACE_VARIANT        MD3_RGBA(185, 195, 211, 255) /* #B9C3D3 */
#define MD3_DARK_OUTLINE                   MD3_RGBA(132, 144, 164, 255) /* #8490A4 */
#define MD3_DARK_OUTLINE_VARIANT           MD3_RGBA(57, 66, 84, 255)    /* #394254 */
#define MD3_DARK_SCRIM                     MD3_RGBA(0, 0, 0, 160)       /* #000000 @ 63% */

/* Light Theme Color Roles (for shared reference) */
#define MD3_LIGHT_SURFACE                   MD3_RGBA(248, 249, 255, 255) /* #F8F9FF */
#define MD3_LIGHT_SURFACE_DIM               MD3_RGBA(216, 220, 230, 255) /* #D8DCE6 */
#define MD3_LIGHT_SURFACE_BRIGHT            MD3_RGBA(248, 249, 255, 255) /* #F8F9FF */
#define MD3_LIGHT_SURFACE_CONTAINER_LOWEST  MD3_RGBA(255, 255, 255, 255) /* #FFFFFF */
#define MD3_LIGHT_SURFACE_CONTAINER_LOW     MD3_RGBA(241, 244, 251, 255) /* #F1F4FB */
#define MD3_LIGHT_SURFACE_CONTAINER         MD3_RGBA(235, 238, 246, 255) /* #EBEEF6 */
#define MD3_LIGHT_SURFACE_CONTAINER_HIGH    MD3_RGBA(229, 233, 241, 255) /* #E5E9F1 */
#define MD3_LIGHT_SURFACE_CONTAINER_HIGHEST MD3_RGBA(223, 227, 236, 255) /* #DFE3EC */

#define MD3_LIGHT_PRIMARY                   MD3_RGBA(26, 95, 209, 255)   /* #1A5FD1 */
#define MD3_LIGHT_ON_PRIMARY                MD3_RGBA(255, 255, 255, 255) /* #FFFFFF */
#define MD3_LIGHT_PRIMARY_CONTAINER         MD3_RGBA(214, 227, 255, 255) /* #D6E3FF */
#define MD3_LIGHT_ON_PRIMARY_CONTAINER      MD3_RGBA(0, 27, 63, 255)     /* #001B3F */

#define MD3_LIGHT_SECONDARY                 MD3_RGBA(84, 95, 113, 255)   /* #545F71 */
#define MD3_LIGHT_ON_SECONDARY              MD3_RGBA(255, 255, 255, 255) /* #FFFFFF */
#define MD3_LIGHT_SECONDARY_CONTAINER       MD3_RGBA(216, 227, 248, 255) /* #D8E3F8 */
#define MD3_LIGHT_ON_SECONDARY_CONTAINER    MD3_RGBA(17, 28, 43, 255)    /* #111C2B */

#define MD3_LIGHT_TERTIARY                  MD3_RGBA(0, 107, 80, 255)    /* #006B50 */
#define MD3_LIGHT_ON_TERTIARY               MD3_RGBA(255, 255, 255, 255) /* #FFFFFF */
#define MD3_LIGHT_TERTIARY_CONTAINER        MD3_RGBA(153, 246, 212, 255) /* #99F6D4 */
#define MD3_LIGHT_ON_TERTIARY_CONTAINER     MD3_RGBA(0, 33, 22, 255)     /* #002116 */

#define MD3_LIGHT_ERROR                     MD3_RGBA(186, 26, 26, 255)   /* #BA1A1A */
#define MD3_LIGHT_ON_ERROR                  MD3_RGBA(255, 255, 255, 255) /* #FFFFFF */
#define MD3_LIGHT_ERROR_CONTAINER           MD3_RGBA(255, 218, 214, 255) /* #FFDAD6 */
#define MD3_LIGHT_ON_ERROR_CONTAINER        MD3_RGBA(65, 0, 2, 255)      /* #410002 */

#define MD3_LIGHT_WARNING                   MD3_RGBA(125, 87, 0, 255)    /* #7D5700 */
#define MD3_LIGHT_ON_WARNING                MD3_RGBA(255, 255, 255, 255) /* #FFFFFF */
#define MD3_LIGHT_WARNING_CONTAINER         MD3_RGBA(255, 222, 168, 255) /* #FFDEA8 */
#define MD3_LIGHT_ON_WARNING_CONTAINER      MD3_RGBA(39, 25, 0, 255)     /* #271900 */

#define MD3_LIGHT_ON_SURFACE                MD3_RGBA(24, 28, 34, 255)    /* #181C22 */
#define MD3_LIGHT_ON_SURFACE_VARIANT        MD3_RGBA(67, 74, 87, 255)    /* #434A57 */
#define MD3_LIGHT_OUTLINE                   MD3_RGBA(115, 122, 136, 255) /* #737A88 */
#define MD3_LIGHT_OUTLINE_VARIANT           MD3_RGBA(195, 201, 214, 255) /* #C3C9D6 */
#define MD3_LIGHT_SCRIM                     MD3_RGBA(0, 0, 0, 128)       /* #000000 @ 50% */

/* Shape Radius Scale (pixels) */
#define MD3_RADIUS_XS   4
#define MD3_RADIUS_SM   8
#define MD3_RADIUS_MD   12
#define MD3_RADIUS_LG   16
#define MD3_RADIUS_XL   20
#define MD3_RADIUS_XXL  28

/* Spacing Grid (4px base) */
#define MD3_SPACE_1     4
#define MD3_SPACE_2     8
#define MD3_SPACE_3     12
#define MD3_SPACE_4     16
#define MD3_SPACE_5     20
#define MD3_SPACE_6     24
#define MD3_SPACE_8     32

#endif /* MD3_TOKENS_H */
