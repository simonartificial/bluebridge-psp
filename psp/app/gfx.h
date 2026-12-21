/* Drawing into a 480x272 picture in memory. No PSP functions, so that it
 * also runs on a PC (preview/). */
#ifndef GFX_H
#define GFX_H

#include <stdint.h>

#include "assets.h"

#define SCREEN_W 480
#define SCREEN_H 272
#define SCREEN_STRIDE 512       /* what the PSP's display needs */

#define RGB(r, g, b) (0xFF000000u | (uint32_t)(b) << 16 | (g) << 8 | (r))

typedef struct {
    const uint16_t *glyphs;
    int w, h;
} gfx_font;

extern const gfx_font FONT_SMALL, FONT_NORMAL, FONT_BIG;

extern uint32_t gfx_buffer[SCREEN_STRIDE * SCREEN_H];

void gfx_background(void);
void gfx_rect(int x, int y, int w, int h, uint32_t color);
/* Mixed with what is there. alpha: 0 (nothing) to 256 (solid). */
void gfx_blend(int x, int y, int w, int h, uint32_t color, int alpha);
void gfx_frame(int x, int y, int w, int h, uint32_t color);
/* Returns the x after the text. */
int gfx_text(const gfx_font *font, int x, int y, uint32_t color,
             const char *text);
int gfx_text_width(const gfx_font *font, const char *text);
/* Rows of bits, bit 0 on the left, each drawn as scale x scale pixels. */
void gfx_bits32(int x, int y, const uint32_t *rows, int h, int scale,
                uint32_t color);
void gfx_icon(int x, int y, const uint32_t *icon, uint32_t color);

#endif
