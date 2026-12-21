/*
 * All positions are in the picture's own pixels, drawn 2x2 on the screen.
 * The picture is symmetrical: MIRROR gives the x on the other side.
 */
#include "padview.h"

#include "gfx.h"

#define W (PADVIEW_W / 2)
#define H (PADVIEW_H / 2)
#define MIRROR(x) (W - 1 - (x))

#define DPAD_X   38
#define FACE_X   MIRROR(DPAD_X)
#define PAIR_Y   37             /* D-pad and face buttons */
#define STICK_X  60
#define STICK_Y  57
#define STICK_MOVE 5

#define EDGE     RGB(10, 14, 36)
#define BODY_HI  RGB(236, 242, 255)
#define BODY     RGB(204, 216, 244)
#define BODY_LO  RGB(160, 176, 216)
#define WELL     RGB(24, 30, 62)
#define PART     RGB(58, 68, 112)
#define PART_HI  RGB(92, 106, 160)
#define LIT      RGB(120, 240, 255)
#define LIT_HI   RGB(230, 255, 255)

static int g_ox, g_oy;

static void box(int x, int y, int w, int h, uint32_t c)
{
    gfx_rect(g_ox + x * 2, g_oy + y * 2, w * 2, h * 2, c);
}

static void disc(int cx, int cy, int r, uint32_t c)
{
    int y;

    for (y = -r; y <= r; y++) {
        int x = 0;
        while ((x + 1) * (x + 1) + y * y <= r * r + r / 2)
            x++;
        box(cx - x, cy + y, 2 * x + 1, 1, c);
    }
}

static int in_disc(int x, int y, int cx, int cy, int r)
{
    return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r + r / 2;
}

/* The outline of the controller. */
static int in_body(int x, int y)
{
    int i, cx, cy;

    if (x < 0 || x >= W)
        return 0;
    if (x >= W / 2)
        x = MIRROR(x);
    /* The middle: a box with round corners. */
    if (y >= 17 && y <= 67 && x >= 24) {
        cx = x < 36 ? 36 : x;
        cy = y < 29 ? 29 : y > 55 ? 55 : y;
        if (in_disc(x, y, cx, cy, 12))
            return 1;
    }
    /* The grip: discs along a line, getting smaller. */
    for (i = 0; i <= 16; i++)
        if (in_disc(x, y, 32 - i * 14 / 16, 38 + i * 36 / 16, 16 - i * 6 / 16))
            return 1;
    return 0;
}

static void draw_body(void)
{
    /* Worked out once: 0 nothing, 1 edge, 2 light, 3 normal, 4 shade. */
    static unsigned char body[H][W];
    static const uint32_t colors[5] = { 0, EDGE, BODY_HI, BODY, BODY_LO };
    static int ready;
    int x, y, start;

    if (!ready) {
        for (y = 0; y < H; y++)
            for (x = 0; x < W; x++) {
                int in = in_body(x, y);
                if (!in)
                    body[y][x] = in_body(x - 1, y) || in_body(x + 1, y) ||
                                 in_body(x, y - 1) || in_body(x, y + 1);
                else if (!in_body(x, y - 2))
                    body[y][x] = 2;
                else if (!in_body(x, y + 3))
                    body[y][x] = 4;
                else
                    body[y][x] = 3;
            }
        ready = 1;
    }
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x = start) {
            for (start = x + 1; start < W && body[y][start] == body[y][x];)
                start++;
            if (body[y][x])
                box(x, y, start - x, 1, colors[body[y][x]]);
        }
}

void padview_symbol(int x, int y, int scale, int button, uint32_t color)
{
    static const uint32_t symbols[4][7] = {
        { 0x41, 0x22, 0x14, 0x08, 0x14, 0x22, 0x41 },   /* Cross */
        { 0x1C, 0x22, 0x41, 0x41, 0x41, 0x22, 0x1C },   /* Circle */
        { 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7F },   /* Square */
        { 0x08, 0x08, 0x14, 0x14, 0x22, 0x22, 0x7F },   /* Triangle */
    };

    gfx_bits32(x, y, symbols[button], 7, scale, color);
}

static void draw_dpad(uint32_t b)
{
    static const struct { uint32_t bit; int x, y, w, h; } arms[4] = {
        { BB_BTN_UP,    -3, -11, 7, 8 },
        { BB_BTN_DOWN,  -3,   4, 7, 8 },
        { BB_BTN_LEFT, -11,  -3, 8, 7 },
        { BB_BTN_RIGHT,  4,  -3, 8, 7 },
    };
    int i;

    box(DPAD_X - 4, PAIR_Y - 12, 9, 25, EDGE);
    box(DPAD_X - 12, PAIR_Y - 4, 25, 9, EDGE);
    box(DPAD_X - 3, PAIR_Y - 3, 7, 7, PART);
    for (i = 0; i < 4; i++) {
        int on = (b & arms[i].bit) != 0;
        box(DPAD_X + arms[i].x, PAIR_Y + arms[i].y, arms[i].w, arms[i].h,
            on ? LIT : PART);
        box(DPAD_X + arms[i].x, PAIR_Y + arms[i].y, arms[i].w, 1,
            on ? LIT_HI : PART_HI);
    }
}

static void draw_face(uint32_t b)
{
    static const struct { int dx, dy; uint32_t color; } face[4] = {
        { 0, 10, RGB(140, 180, 255) },      /* Cross */
        { 10, 0, RGB(255, 120, 130) },      /* Circle */
        { -10, 0, RGB(250, 160, 220) },     /* Square */
        { 0, -10, RGB(110, 230, 180) },     /* Triangle */
    };
    int i;

    for (i = 0; i < 4; i++) {
        int x = FACE_X + face[i].dx, y = PAIR_Y + face[i].dy;
        int on = b >> i & 1;
        disc(x, y, 6, EDGE);
        disc(x, y, 5, on ? LIT : PART);
        padview_symbol(g_ox + (x - 3) * 2, g_oy + (y - 3) * 2, 2, i,
                       on ? EDGE : face[i].color);
    }
}

static void draw_stick(int cx, int x, int y, int pressed)
{
    int dx = (x - 128) * STICK_MOVE / 127;
    int dy = (y - 128) * STICK_MOVE / 127;
    int moved = dx || dy;

    disc(cx, STICK_Y, 12, EDGE);
    disc(cx, STICK_Y, 11, WELL);
    disc(cx + dx, STICK_Y + dy, 8, EDGE);
    disc(cx + dx, STICK_Y + dy, 7, pressed ? LIT : moved ? PART_HI : PART);
    disc(cx + dx, STICK_Y + dy, 4,
         pressed ? LIT_HI : moved ? LIT : PART_HI);
}

/* L1 or R1, and L2 or R2 filled as far as it is pressed. */
static void draw_shoulder(int x, int on1, int on2, int pull)
{
    int fill = pull * 7 / 255;

    if (on2 && fill == 0)
        fill = 7;               /* a pad without analog triggers */
    box(x, 0, 30, 9, EDGE);
    box(x + 1, 1, 28, 7, PART);
    box(x + 1, 8 - fill, 28, fill, LIT);
    box(x - 2, 10, 34, 7, EDGE);
    box(x - 1, 11, 32, 5, on1 ? LIT : BODY_LO);
    box(x - 1, 11, 32, 1, on1 ? LIT_HI : BODY_HI);
}

static void draw_small(int x, int on)
{
    box(x - 1, 21, 6, 9, EDGE);
    box(x, 22, 4, 7, on ? LIT : PART);
}

void padview_draw(int x, int y, const bb_input_packet *in)
{
    uint32_t b = in->buttons;

    g_ox = x;
    g_oy = y;
    draw_shoulder(26, (b & BB_BTN_L1) != 0, (b & BB_BTN_L2) != 0, in->lt);
    draw_shoulder(MIRROR(26 + 29), (b & BB_BTN_R1) != 0, (b & BB_BTN_R2) != 0,
                  in->rt);
    draw_body();
    /* The touchpad, just for looks. */
    box(62, 19, 36, 21, EDGE);
    box(63, 19, 34, 20, BODY_HI);
    box(63, 37, 34, 2, BODY_LO);
    draw_small(54, (b & BB_BTN_SELECT) != 0);
    draw_small(MIRROR(54 + 3), (b & BB_BTN_START) != 0);
    disc(W / 2, STICK_Y, 5, EDGE);
    disc(W / 2, STICK_Y, 4, b & BB_BTN_HOME ? LIT : PART);
    draw_dpad(b);
    draw_face(b);
    draw_stick(STICK_X, in->lx, in->ly, (b & BB_BTN_L3) != 0);
    draw_stick(MIRROR(STICK_X), in->rx, in->ry, (b & BB_BTN_R3) != 0);
}
