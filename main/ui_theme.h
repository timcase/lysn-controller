#ifndef LYSN_UI_THEME_H
#define LYSN_UI_THEME_H

#include "lvgl.h"

/* Colors */

#define UI_COLOR_CANVAS     lv_color_hex(0x121212)
#define UI_COLOR_SURFACE    lv_color_hex(0x1E1E1E)
#define UI_COLOR_SELECTED   lv_color_hex(0x333333)
#define UI_COLOR_BORDER     lv_color_hex(0x383838)
#define UI_COLOR_MUTED      lv_color_hex(0x666666)
#define UI_COLOR_SECONDARY  lv_color_hex(0xA3A3A3)
#define UI_COLOR_PRIMARY    lv_color_hex(0xF5F5F5)
/* Actions that destroy data */
#define UI_COLOR_DANGER          lv_color_hex(0xB3261E)
#define UI_COLOR_DANGER_PRESSED  lv_color_hex(0x8C1D18)

/* Typography */
LV_FONT_DECLARE(inter_bold_28);
LV_FONT_DECLARE(inter_semibold_26);
LV_FONT_DECLARE(inter_medium_22);
LV_FONT_DECLARE(inter_medium_18);
LV_FONT_DECLARE(inter_regular_16);
LV_FONT_DECLARE(inter_regular_14);
LV_FONT_DECLARE(inter_semibold_12);

#define UI_FONT_BRAND       (&inter_bold_28)
#define UI_FONT_TITLE       (&inter_semibold_26)
#define UI_FONT_ARTIST      (&inter_medium_22)
#define UI_FONT_STATION     (&inter_medium_18)
#define UI_FONT_BODY        (&inter_regular_16)
#define UI_FONT_CAPTION     (&inter_regular_14)
#define UI_FONT_SECTION     (&inter_semibold_12)
#define UI_FONT_ICON        (&lv_font_montserrat_22)


/* Spacing */

#define UI_SPACE_1          4
#define UI_SPACE_2          8
#define UI_SPACE_3          12
#define UI_SPACE_4          16
#define UI_SPACE_5          20
#define UI_SPACE_6          24
#define UI_SPACE_8          32
#define UI_SPACE_12         48

/* Layout */

#define UI_SCREEN_WIDTH     800
#define UI_SCREEN_HEIGHT    480
#define UI_SIDEBAR_WIDTH    220
#define UI_SIDEBAR_HEADER   100
#define UI_ARTWORK_SIZE     224
#define UI_STATION_HEIGHT   49
#define UI_TOUCH_MIN        48

/* Shape */

#define UI_RADIUS_NONE      0
#define UI_RADIUS_SMALL     4
#define UI_BORDER_WIDTH     1

#endif
