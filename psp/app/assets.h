/* The pictures and fonts in assets.c, made by art/make_art.py. */
#ifndef ASSETS_H
#define ASSETS_H

#include <stdint.h>

/* The background, at half size. */
#define BG_W 240
#define BG_H 136
extern const uint32_t bg_palette[256];
extern const uint8_t bg_pixels[BG_W * BG_H];

/* One row per word, bit 0 on the left. */
#define ICON_SIZE 24
extern const uint32_t icon_check[ICON_SIZE];
extern const uint32_t icon_circle_info[ICON_SIZE];
extern const uint32_t icon_gamepad[ICON_SIZE];
extern const uint32_t icon_link[ICON_SIZE];
extern const uint32_t icon_moon[ICON_SIZE];
extern const uint32_t icon_play[ICON_SIZE];
extern const uint32_t icon_sliders[ICON_SIZE];
extern const uint32_t icon_trash[ICON_SIZE];

/* ASCII 32 to 126, one row per word, bit 0 on the left. */
extern const uint16_t font_6x12[95 * 12];
extern const uint16_t font_8x16[95 * 16];
extern const uint16_t font_12x24[95 * 24];

#endif
