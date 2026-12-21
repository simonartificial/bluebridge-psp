#include "gfx.h"

#include <string.h>

const gfx_font FONT_SMALL = { font_6x12, 6, 12 };
const gfx_font FONT_NORMAL = { font_8x16, 8, 16 };
const gfx_font FONT_BIG = { font_12x24, 12, 24 };

uint32_t gfx_buffer[SCREEN_STRIDE * SCREEN_H] __attribute__((aligned(64)));

void gfx_background(void)
{
    /* Drawn once at full size, then copied. */
    static uint32_t full[SCREEN_STRIDE * SCREEN_H] __attribute__((aligned(64)));
    static int ready;
    int x, y;

    if (!ready) {
        for (y = 0; y < SCREEN_H; y++)
            for (x = 0; x < SCREEN_W; x++)
                full[y * SCREEN_STRIDE + x] =
                    bg_palette[bg_pixels[y / 2 * BG_W + x / 2]];
        ready = 1;
    }
    memcpy(gfx_buffer, full, sizeof(full));
}

static int clip(int *x, int *y, int *w, int *h)
{
    if (*x < 0) {
        *w += *x;
        *x = 0;
    }
    if (*y < 0) {
        *h += *y;
        *y = 0;
    }
    if (*x + *w > SCREEN_W)
        *w = SCREEN_W - *x;
    if (*y + *h > SCREEN_H)
        *h = SCREEN_H - *y;
    return *w > 0 && *h > 0;
}

void gfx_rect(int x, int y, int w, int h, uint32_t color)
{
    int i, j;

    if (!clip(&x, &y, &w, &h))
        return;
    for (j = 0; j < h; j++) {
        uint32_t *p = &gfx_buffer[(y + j) * SCREEN_STRIDE + x];
        for (i = 0; i < w; i++)
            p[i] = color;
    }
}

void gfx_blend(int x, int y, int w, int h, uint32_t color, int alpha)
{
    uint32_t rb = (color & 0xFF00FF) * alpha;
    uint32_t g = (color & 0x00FF00) * alpha;
    int i, j;

    if (!clip(&x, &y, &w, &h))
        return;
    for (j = 0; j < h; j++) {
        uint32_t *p = &gfx_buffer[(y + j) * SCREEN_STRIDE + x];
        for (i = 0; i < w; i++) {
            uint32_t c = p[i];
            p[i] = 0xFF000000u |
                   (((c & 0xFF00FF) * (256 - alpha) + rb) >> 8 & 0xFF00FF) |
                   (((c & 0x00FF00) * (256 - alpha) + g) >> 8 & 0x00FF00);
        }
    }
}

void gfx_frame(int x, int y, int w, int h, uint32_t color)
{
    gfx_rect(x, y, w, 2, color);
    gfx_rect(x, y + h - 2, w, 2, color);
    gfx_rect(x, y + 2, 2, h - 4, color);
    gfx_rect(x + w - 2, y + 2, 2, h - 4, color);
}

int gfx_text(const gfx_font *font, int x, int y, uint32_t color,
             const char *text)
{
    for (; *text; text++, x += font->w) {
        int c = (unsigned char)*text;
        const uint16_t *rows;
        int i, j;

        if (c <= 32 || c > 126)
            continue;
        if (x < 0 || x + font->w > SCREEN_W || y < 0 || y + font->h > SCREEN_H)
            continue;
        rows = &font->glyphs[(c - 32) * font->h];
        for (j = 0; j < font->h; j++) {
            uint32_t *p = &gfx_buffer[(y + j) * SCREEN_STRIDE + x];
            for (i = 0; i < font->w; i++)
                if (rows[j] >> i & 1)
                    p[i] = color;
        }
    }
    return x;
}

int gfx_text_width(const gfx_font *font, const char *text)
{
    return (int)strlen(text) * font->w;
}

void gfx_bits32(int x, int y, const uint32_t *rows, int h, int scale,
                uint32_t color)
{
    int i, j;

    for (j = 0; j < h; j++)
        for (i = 0; i < 32; i++)
            if (rows[j] >> i & 1)
                gfx_rect(x + i * scale, y + j * scale, scale, scale, color);
}

void gfx_icon(int x, int y, const uint32_t *icon, uint32_t color)
{
    gfx_bits32(x, y, icon, ICON_SIZE, 1, color);
}
