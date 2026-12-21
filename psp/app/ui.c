/*
 * The screens of the BlueBridge app. main.c calls ui_frame() for every
 * frame with what the PSP and the plugin know.
 */
#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "padview.h"

#define WHITE  RGB(240, 248, 255)
#define SOFT   RGB(176, 200, 240)
#define DIM    RGB(116, 138, 188)
#define ACCENT RGB(120, 240, 255)
#define GOOD   RGB(120, 236, 160)
#define WARN   RGB(255, 214, 110)
#define BAD    RGB(255, 124, 130)
#define PANEL  RGB(16, 26, 72)
#define SELECT RGB(44, 92, 200)

#define LEFT   16
#define RIGHT  (SCREEN_W - 16)
#define TOP    46               /* below the title */
#define FOOTER 250

#define REPEAT_FIRST_US 400000
#define REPEAT_US       110000
#define BACK_HOLD_US    1000000
#define TOAST_US        2500000

enum { HOME, TEST, BUTTONS, PS1, SLEEP, PADS, STATUS };

static int g_screen;
static int g_menu;              /* selected line of the start screen */
static int g_row, g_top;        /* selected and first line of a list */
static BBConfig g_config;
static int g_unsaved;
static int g_asking;            /* "Remove this controller?" is open */
static BBController g_ask;      /* the controller it is about */
static char g_toast[64];
static uint32_t g_toast_color, g_toast_us;

static uint32_t g_held, g_pressed;      /* this frame's buttons */
static uint32_t g_repeat_us;
static uint32_t g_back_us;              /* when Circle was pressed */
static int g_back_held;
static uint32_t g_screen_us;            /* when the screen opened */

static const char *const g_names[BB_BTN_COUNT] = {
    "Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2",
    "L3", "R3", "Select", "Start", "HOME", "Up", "Down", "Left", "Right",
};

static const struct { const char *name; const uint32_t *icon; } g_items[] = {
    { "Test the controller", icon_gamepad },
    { "Button mapping", icon_sliders },
    { "PS1 games", icon_play },
    { "Sleep", icon_moon },
    { "Paired controllers", icon_link },
    { "Status", icon_circle_info },
};
#define ITEMS ((int)(sizeof(g_items) / sizeof(g_items[0])))

/* ---- Helpers ------------------------------------------------------------ */

static void toast(const char *text, uint32_t color, uint32_t now)
{
    snprintf(g_toast, sizeof(g_toast), "%s", text);
    g_toast_color = color;
    g_toast_us = now;
}

static void panel(int x, int y, int w, int h)
{
    gfx_blend(x, y, w, h, PANEL, 190);
}

/* A lamp with a label, ending at x. Returns where it starts. */
static int lamp(int x, const char *text, int on, uint32_t color)
{
    x -= gfx_text_width(&FONT_SMALL, text);
    gfx_text(&FONT_SMALL, x, 13, color, text);
    x -= 14;
    gfx_rect(x, 14, 8, 8, on ? color : RGB(96, 60, 40));
    gfx_frame(x, 14, 8, 8, color);
    return x - 16;
}

static const BBController *pad_in_use(const ui_input *in)
{
    int i;

    for (i = 0; in->have_settings && i < in->pads.count; i++)
        if (in->pads.list[i].flags & BB_PAD_IN_USE)
            return &in->pads.list[i];
    return NULL;
}

static uint32_t battery_color(int percent)
{
    return percent <= 10 ? BAD : percent <= 30 ? WARN : GOOD;
}

/* The top of every screen, which always shows what is connected. */
static void title(const ui_input *in, const char *text)
{
    int active = in->have_plugin && in->status.active;
    int found = in->have_plugin && in->status.attached;
    const BBController *c = active ? pad_in_use(in) : NULL;
    uint32_t color = active ? GOOD : WARN;
    char line[24];
    int x;

    gfx_blend(0, 0, SCREEN_W, 38, PANEL, 200);
    gfx_rect(0, 38, SCREEN_W, 2, SELECT);
    gfx_text(&FONT_BIG, LEFT, 7, WHITE, text);
    snprintf(line, sizeof(line), active ? "Controller" : "No controller");
    if (c && c->battery) {
        snprintf(line, sizeof(line), "Controller %d%%", c->battery);
        color = battery_color(c->battery);
    }
    x = lamp(RIGHT, line, active, color);
    lamp(x, found ? "Pico" : "No Pico", found, found ? GOOD : WARN);
}

static void footer(void)
{
    gfx_blend(0, FOOTER - 2, SCREEN_W, SCREEN_H - FOOTER + 2, PANEL, 200);
}

/* A button symbol and what it does. Returns the x after it. */
static int hint(int x, int button, const char *text)
{
    static const uint32_t colors[4] = {
        RGB(140, 180, 255), RGB(255, 120, 130), RGB(250, 160, 220),
        RGB(110, 230, 180),
    };

    padview_symbol(x, FOOTER + 4, 2, button, colors[button]);
    return gfx_text(&FONT_NORMAL, x + 20, FOOTER + 3, SOFT, text) + 20;
}

static const char *pad_name(const BBController *c)
{
    return c->name[0] ? c->name : "Unknown controller";
}

/* The pressed buttons as text, cut off with "..." if there isn't room. */
static void list_buttons(char *out, int size, uint32_t buttons)
{
    int i, n = 0;

    out[0] = 0;
    for (i = 0; i < BB_BTN_COUNT; i++) {
        if (!(buttons >> i & 1))
            continue;
        if (n + (int)strlen(g_names[i]) + 7 > size) {
            snprintf(out + n, size - n, "...");
            return;
        }
        n += snprintf(out + n, size - n, "%s%s", n ? " + " : "", g_names[i]);
    }
    if (n == 0)
        snprintf(out, size, "-");
}

static uint32_t map_buttons(uint32_t buttons)
{
    uint32_t out = 0;
    int i;

    for (i = 0; i < BB_BTN_COUNT; i++)
        if ((buttons >> i & 1) && g_config.map[i] != BB_MAP_NONE)
            out |= 1u << g_config.map[i];
    return out;
}

static void save(uint32_t now)
{
    if (!g_unsaved)
        return;
    g_unsaved = 0;
    if (app_save_config(&g_config) == 0)
        toast("Saved", GOOD, now);
    else
        toast("The settings could not be saved", BAD, now);
}

static void open_screen(int screen, uint32_t now)
{
    g_screen = screen;
    g_screen_us = now;
    g_row = g_top = 0;
    g_back_held = 0;
    g_asking = 0;
}

/* Up and down in a list of count lines, of which visible fit. */
static void move_row(int count, int visible)
{
    if (g_pressed & BB_BTN_UP)
        g_row--;
    if (g_pressed & BB_BTN_DOWN)
        g_row++;
    if (g_row >= count)
        g_row = count - 1;
    if (g_row < 0)
        g_row = 0;
    if (g_row < g_top)
        g_top = g_row;
    if (g_row >= g_top + visible)
        g_top = g_row - visible + 1;
    if (g_top > count - visible)
        g_top = count - visible;
    if (g_top < 0)
        g_top = 0;
}

static void scroll_bar(int x, int y, int h, int count, int visible)
{
    if (count <= visible)
        return;
    gfx_blend(x, y, 4, h, WHITE, 40);
    gfx_rect(x, y + h * g_top / count, 4, h * visible / count, DIM);
}

static int needs_new_plugin(const ui_input *in)
{
    if (in->have_settings)
        return 0;
    panel(LEFT, TOP + 40, RIGHT - LEFT, 84);
    gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 50, WARN,
             in->have_plugin ? "The BlueBridge plugin is an older version."
                             : "The BlueBridge plugin isn't running.");
    gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 74, SOFT,
             "Copy the newest bluebridge.prx to SEPLUGINS on the");
    gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 94, SOFT,
             "memory stick, then start BlueBridge again.");
    return 1;
}

/* ---- Start screen ------------------------------------------------------- */

static void screen_home(const ui_input *in)
{
    const BBController *c = pad_in_use(in);
    const char *text;
    uint32_t color;
    char line[48];
    int i, x;

    if (g_pressed & BB_BTN_UP)
        g_menu = (g_menu + ITEMS - 1) % ITEMS;
    if (g_pressed & BB_BTN_DOWN)
        g_menu = (g_menu + 1) % ITEMS;
    if (g_pressed & BB_BTN_SOUTH) {
        open_screen(TEST + g_menu, in->now_us);
        return;
    }

    title(in, "BlueBridge");
    for (i = 0; i < ITEMS; i++) {
        int y = TOP + 6 + i * 32;
        int on = i == g_menu;
        panel(LEFT, y, 236, 28);
        if (on) {
            gfx_rect(LEFT, y, 236, 28, SELECT);
            gfx_rect(LEFT, y, 4, 28, ACCENT);
        }
        gfx_icon(LEFT + 14, y + 2, g_items[i].icon, on ? WHITE : SOFT);
        gfx_text(&FONT_NORMAL, LEFT + 50, y + 6, on ? WHITE : SOFT,
                 g_items[i].name);
    }

    x = 268;
    panel(x, TOP + 6, RIGHT - x, 186);
    x += 12;
    gfx_text(&FONT_SMALL, x, TOP + 16, DIM, "CONTROLLER");
    if (in->have_plugin && in->status.active) {
        text = c ? pad_name(c) : "Connected";
        color = GOOD;
    } else {
        text = "Not connected";
        color = WARN;
    }
    snprintf(line, sizeof(line), "%.21s", text);
    gfx_text(&FONT_NORMAL, x, TOP + 28, color, line);
    if (in->have_plugin && in->status.active && c) {
        if (c->battery)
            snprintf(line, sizeof(line), "Battery about %d%%%s", c->battery,
                     c->battery <= 10 ? ": charge it" : "");
        else
            snprintf(line, sizeof(line), "Battery not known");
        gfx_text(&FONT_SMALL, x, TOP + 45,
                 c->battery ? battery_color(c->battery) : DIM, line);
    }

    gfx_text(&FONT_SMALL, x, TOP + 62, DIM, "PICO");
    if (!in->have_plugin) {
        text = "Plugin not running";
        color = BAD;
    } else if (in->status.attached) {
        text = "Found";
        color = GOOD;
    } else {
        text = "Not found";
        color = WARN;
    }
    gfx_text(&FONT_NORMAL, x, TOP + 76, color, text);

    gfx_text(&FONT_SMALL, x, TOP + 108, DIM, "PS1 GAMES START IN");
    if (in->have_settings)
        gfx_text(&FONT_NORMAL, x, TOP + 122, SOFT,
                 g_config.ps1_analog ? "DualShock mode" : "The usual mode");
    else
        gfx_text(&FONT_NORMAL, x, TOP + 122, DIM, "-");

    gfx_text(&FONT_SMALL, x, TOP + 154, DIM, "BUTTON MAPPING");
    for (i = 0; i < BB_BTN_COUNT && g_config.map[i] == i; i++)
        ;
    gfx_text(&FONT_NORMAL, x, TOP + 168, SOFT,
             !in->have_settings ? "-" : i == BB_BTN_COUNT ? "Normal"
                                                          : "Changed");

    footer();
    hint(LEFT, 0, "Open");
    gfx_text(&FONT_NORMAL, 344, FOOTER + 3, DIM, "HOME to leave");
}

/* ---- Test --------------------------------------------------------------- */

static void screen_test(const ui_input *in)
{
    bb_input_packet p;
    const BBController *c = pad_in_use(in);
    int active = in->have_plugin && in->status.active;
    char list[42], line[64];
    int x;

    if (active) {
        p = in->status.last;
    } else {
        /* Without a controller, show the PSP's own buttons. */
        memset(&p, 0, sizeof(p));
        p.buttons = in->buttons;
        p.lx = in->lx;
        p.ly = in->ly;
        p.rx = p.ry = 128;
    }

    /* Every button is shown here, so going back takes a longer press. */
    if (g_pressed & BB_BTN_EAST) {
        g_back_held = 1;
        g_back_us = in->now_us;
    }
    if (!(g_held & BB_BTN_EAST))
        g_back_held = 0;
    if (g_back_held && in->now_us - g_back_us >= BACK_HOLD_US) {
        open_screen(HOME, in->now_us);
        return;
    }

    title(in, "Test the controller");
    padview_draw((SCREEN_W - PADVIEW_W) / 2, TOP, &p);

    gfx_text(&FONT_SMALL, 8, 150, DIM, "Left stick");
    snprintf(line, sizeof(line), "%3d,%3d", p.lx, p.ly);
    gfx_text(&FONT_NORMAL, 8, 164, WHITE, line);
    x = SCREEN_W - 8;
    gfx_text(&FONT_SMALL, x - 66, 150, DIM, "Right stick");
    snprintf(line, sizeof(line), "%3d,%3d", p.rx, p.ry);
    gfx_text(&FONT_NORMAL, x - 56, 164, WHITE, line);
    snprintf(line, sizeof(line), "L2 %3d", p.lt);
    gfx_text(&FONT_NORMAL, 48, TOP + 2, DIM, line);
    snprintf(line, sizeof(line), "R2 %3d", p.rt);
    gfx_text(&FONT_NORMAL, SCREEN_W - 48 - 48, TOP + 2, DIM, line);

    if (active && c)
        gfx_text(&FONT_SMALL,
                 (SCREEN_W - gfx_text_width(&FONT_SMALL, pad_name(c))) / 2,
                 TOP - 2, GOOD, pad_name(c));
    if (active) {
        list_buttons(list, sizeof(list), p.buttons);
        snprintf(line, sizeof(line), "Pressed   %s", list);
        gfx_text(&FONT_NORMAL, LEFT + 32, 217, p.buttons ? ACCENT : DIM, line);
        list_buttons(list, sizeof(list), map_buttons(p.buttons));
        snprintf(line, sizeof(line), "Acts as   %s", list);
        gfx_text(&FONT_NORMAL, LEFT + 32, 232, p.buttons ? WHITE : DIM, line);
    } else {
        gfx_text(&FONT_NORMAL, 84, 224, WARN,
                 "Showing the PSP's own buttons and stick");
    }

    footer();
    if (g_back_held)
        gfx_rect(0, FOOTER - 2,
                 (int)((in->now_us - g_back_us) / (BACK_HOLD_US / SCREEN_W)),
                 2, ACCENT);
    hint(LEFT, 1, "Hold for 1 second to go back");
}

/* ---- Button mapping ----------------------------------------------------- */

#define MAP_VISIBLE 9
#define MAP_ROWS    (BB_BTN_COUNT + 1)  /* and "Back to normal" */

static void change_map(int button, int step)
{
    /* The choices go round: the buttons, then "Nothing". */
    int v = g_config.map[button];

    if (v == BB_MAP_NONE)
        v = BB_BTN_COUNT;
    v = (v + step + BB_BTN_COUNT + 1) % (BB_BTN_COUNT + 1);
    g_config.map[button] = v == BB_BTN_COUNT ? BB_MAP_NONE : v;
    g_unsaved = 1;
}

static void screen_buttons(const ui_input *in)
{
    int i, y, x;

    if (g_pressed & BB_BTN_EAST) {
        save(in->now_us);
        open_screen(HOME, in->now_us);
        return;
    }
    title(in, "Button mapping");
    footer();
    if (needs_new_plugin(in)) {
        hint(LEFT, 1, "Back");
        return;
    }

    move_row(MAP_ROWS, MAP_VISIBLE);
    if (g_row < BB_BTN_COUNT) {
        if (g_pressed & BB_BTN_LEFT)
            change_map(g_row, -1);
        if (g_pressed & BB_BTN_RIGHT)
            change_map(g_row, 1);
        if ((g_pressed & BB_BTN_WEST) && g_config.map[g_row] != g_row) {
            g_config.map[g_row] = g_row;
            g_unsaved = 1;
        }
    } else if (g_pressed & BB_BTN_SOUTH) {
        for (i = 0; i < BB_BTN_COUNT; i++)
            g_config.map[i] = i;
        g_unsaved = 1;
        toast("All buttons are back to normal", GOOD, in->now_us);
    }

    gfx_text(&FONT_SMALL, LEFT + 28, TOP - 2, DIM, "ON THE CONTROLLER");
    gfx_text(&FONT_SMALL, LEFT + 220, TOP - 2, DIM, "ACTS AS");
    for (i = g_top; i < g_top + MAP_VISIBLE && i < MAP_ROWS; i++) {
        int on = i == g_row;
        y = TOP + 12 + (i - g_top) * 19;
        panel(LEFT, y, RIGHT - LEFT - 10, 18);
        if (on)
            gfx_rect(LEFT, y, RIGHT - LEFT - 10, 18, SELECT);
        if (i == BB_BTN_COUNT) {
            gfx_text(&FONT_NORMAL, LEFT + 28, y + 1, on ? WHITE : SOFT,
                     "Put all buttons back to normal");
            continue;
        }
        /* Lights up while the button is pressed, to find it. */
        if (in->status.active && (in->status.last.buttons >> i & 1))
            gfx_rect(LEFT + 10, y + 5, 8, 8, ACCENT);
        gfx_text(&FONT_NORMAL, LEFT + 28, y + 1, on ? WHITE : SOFT,
                 1u << i == BB_BTN_HOME ? "PS / Home" : g_names[i]);
        x = LEFT + 220;
        gfx_text(&FONT_NORMAL, x, y + 1,
                 g_config.map[i] == i ? (on ? WHITE : DIM) : WARN,
                 g_config.map[i] == BB_MAP_NONE ? "Nothing"
                                                : g_names[g_config.map[i]]);
        if (on) {
            gfx_text(&FONT_NORMAL, x - 18, y + 1, ACCENT, "<");
            gfx_text(&FONT_NORMAL, x + 76, y + 1, ACCENT, ">");
        }
    }
    scroll_bar(RIGHT - 4, TOP + 12, MAP_VISIBLE * 19 - 1, MAP_ROWS,
               MAP_VISIBLE);
    gfx_text(&FONT_SMALL, LEFT, FOOTER - 18, DIM,
             "PSP games have no L2, R2, L3 or R3: there, L2 is L and R2 is R.");

    x = hint(LEFT, 1, "Save and go back");
    if (g_row == BB_BTN_COUNT)
        hint(x, 0, "Reset all");
    else
        hint(x, 2, "Reset this one");
}

/* ---- PS1 games ---------------------------------------------------------- */

static void screen_ps1(const ui_input *in)
{
    static const char *const text[] = {
        "To go back to the usual mode, hold L3 + R3 (press both",
        "sticks) for 1 second after the game has started. The",
        "left stick then works as the D-pad. Hold them again to",
        "return to DualShock mode.",
    };
    int on = g_config.ps1_analog;
    int i, x;

    if (g_pressed & BB_BTN_EAST) {
        save(in->now_us);
        open_screen(HOME, in->now_us);
        return;
    }
    title(in, "PS1 games");
    footer();
    if (needs_new_plugin(in)) {
        hint(LEFT, 1, "Back");
        return;
    }
    if (g_pressed & (BB_BTN_SOUTH | BB_BTN_LEFT | BB_BTN_RIGHT)) {
        g_config.ps1_analog = on = !on;
        g_unsaved = 1;
    }

    gfx_rect(LEFT, TOP + 8, RIGHT - LEFT, 36, SELECT);
    gfx_rect(LEFT, TOP + 8, 4, 36, ACCENT);
    gfx_text(&FONT_NORMAL, LEFT + 16, TOP + 18, WHITE,
             "Start in DualShock mode");
    x = RIGHT - 104;
    gfx_text(&FONT_NORMAL, x, TOP + 18, on ? GOOD : SOFT, on ? "ON" : "OFF");
    gfx_rect(x + 40, TOP + 17, 48, 18, on ? GOOD : DIM);
    gfx_rect(x + (on ? 72 : 42), TOP + 19, 14, 14, WHITE);

    panel(LEFT, TOP + 54, RIGHT - LEFT, 142);
    if (on) {
        gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 60, WHITE,
                 "The game sees a DualShock with both sticks.");
        for (i = 0; i < 4; i++)
            gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 82 + i * 17, SOFT, text[i]);
    } else {
        gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 60, WHITE,
                 "The usual mode: the left stick works as the D-pad.");
        gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 82, SOFT,
                 "For DualShock mode, hold L3 + R3 (press both sticks)");
        gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 99, SOFT,
                 "for 1 second after the game has started.");
    }
    gfx_text(&FONT_SMALL, LEFT + 12, TOP + 160, DIM,
             "It rumbles twice for DualShock mode and once for the usual mode.");
    gfx_text(&FONT_SMALL, LEFT + 12, TOP + 176, DIM,
             "Some older games only work in the usual mode.");

    x = hint(LEFT, 0, "Change");
    hint(x, 1, "Save and go back");
}

/* ---- Sleep -------------------------------------------------------------- */

static void screen_sleep(const ui_input *in)
{
    static const struct { const char *name; const char *text[7]; } modes[] = {
        { "Nothing", {
            "The controller can't put the PSP to sleep.",
            "", "", "", "", "", "" } },
        { "Sleep", {
            "Hold Select + Start for 2 seconds to sleep.",
            "The PSP's own sleep mode, which uses very little",
            "power. The controller is turned off too.",
            "",
            "To wake it up, use the PSP's power switch, then",
            "turn the controller on (PS / Home button).",
            "" } },
        { "Screen off", {
            "Hold Select + Start for 2 seconds for standby.",
            "The game is paused, the screen and the controller",
            "are turned off. Turn the controller on, or press a",
            "button on the PSP, to go on.",
            "",
            "The PSP stays on and uses more power than in sleep",
            "mode: keep it on its charger." } },
    };
    int i, x, mode;

    if (g_pressed & BB_BTN_EAST) {
        save(in->now_us);
        open_screen(HOME, in->now_us);
        return;
    }
    title(in, "Sleep");
    footer();
    if (needs_new_plugin(in)) {
        hint(LEFT, 1, "Back");
        return;
    }
    mode = g_config.standby < BB_STANDBY_COUNT ? g_config.standby : 0;
    if (g_pressed & (BB_BTN_SOUTH | BB_BTN_LEFT | BB_BTN_RIGHT)) {
        mode += g_pressed & BB_BTN_LEFT ? BB_STANDBY_COUNT - 1 : 1;
        mode %= BB_STANDBY_COUNT;
        g_config.standby = mode;
        g_unsaved = 1;
    }

    gfx_rect(LEFT, TOP + 8, RIGHT - LEFT, 36, SELECT);
    gfx_rect(LEFT, TOP + 8, 4, 36, ACCENT);
    gfx_text(&FONT_NORMAL, LEFT + 16, TOP + 18, WHITE, "Hold Select + Start");
    x = RIGHT - 144;
    gfx_text(&FONT_NORMAL, x, TOP + 18, ACCENT, "<");
    gfx_text(&FONT_NORMAL, x + 124, TOP + 18, ACCENT, ">");
    gfx_text(&FONT_NORMAL,
             x + 66 - gfx_text_width(&FONT_NORMAL, modes[mode].name) / 2,
             TOP + 18, mode ? GOOD : WHITE, modes[mode].name);

    panel(LEFT, TOP + 54, RIGHT - LEFT, 142);
    for (i = 0; i < 7; i++)
        gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 60 + i * 18 + (i ? 4 : 0),
                 i ? SOFT : WHITE, modes[mode].text[i]);

    x = hint(LEFT, 0, "Change");
    hint(x, 1, "Save and go back");
}

/* ---- Paired controllers ------------------------------------------------- */

#define PADS_VISIBLE 4

static void ask_box(const ui_input *in)
{
    char line[64];

    if (g_pressed & BB_BTN_EAST) {
        g_asking = 0;
    } else if (g_pressed & BB_BTN_SOUTH) {
        g_asking = 0;
        if (app_forget(&g_ask) == 0)
            toast("Removing...", WHITE, in->now_us);
        else
            toast("The Pico is busy or not connected", BAD, in->now_us);
        return;
    }
    gfx_blend(0, 40, SCREEN_W, FOOTER - 42, RGB(4, 6, 20), 170);
    gfx_rect(60, 82, 360, 112, PANEL);
    gfx_frame(60, 82, 360, 112, SELECT);
    gfx_icon(76, 96, icon_trash, BAD);
    gfx_text(&FONT_NORMAL, 110, 100, WHITE, "Remove this controller?");
    snprintf(line, sizeof(line), "%s", pad_name(&g_ask));
    gfx_text(&FONT_NORMAL, 76, 130, ACCENT, line);
    gfx_text(&FONT_SMALL, 76, 154, SOFT,
             g_ask.flags & BB_PAD_CONNECTED
                 ? "It is connected now, and will be disconnected."
                 : "The Pico forgets it.");
    gfx_text(&FONT_SMALL, 76, 170, SOFT,
             "To use it again, pair it with the Pico again.");
}

static void screen_pads(const ui_input *in)
{
    const BBControllers *p = &in->pads;
    char line[64];
    int i, x;

    if ((g_pressed & BB_BTN_EAST) && !g_asking) {
        open_screen(HOME, in->now_us);
        return;
    }
    title(in, "Paired controllers");
    footer();
    if (needs_new_plugin(in)) {
        hint(LEFT, 1, "Back");
        return;
    }

    if (!p->known) {
        const char *a, *b = "";
        g_asking = 0;
        if (!in->status.attached) {
            a = "Connect the Pico to see its controllers.";
        } else if (in->now_us - g_screen_us < 3000000) {
            a = "Asking the Pico...";
        } else {
            a = "The Pico didn't send its list.";
            b = "It needs the newest firmware (bluebridge-picow.uf2).";
        }
        panel(LEFT, TOP + 50, RIGHT - LEFT, 60);
        gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 60, WARN, a);
        gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 84, SOFT, b);
        hint(LEFT, 1, "Back");
        return;
    }

    if (!g_asking) {
        move_row(p->count, PADS_VISIBLE);
        if ((g_pressed & BB_BTN_WEST) && g_row < p->count && !p->busy) {
            g_asking = 1;
            g_ask = p->list[g_row];
            g_pressed = 0;
        }
    }

    if (p->count == 0)
        gfx_text(&FONT_NORMAL, LEFT + 12, TOP + 60, SOFT,
                 "No controllers are paired with the Pico.");
    for (i = g_top; i < g_top + PADS_VISIBLE && i < p->count; i++) {
        const BBController *c = &p->list[i];
        int y = TOP + 2 + (i - g_top) * 40;
        int on = i == g_row;
        const char *state = c->flags & BB_PAD_IN_USE ? "In use"
                            : c->flags & BB_PAD_CONNECTED ? "Connected" : "";
        panel(LEFT, y, RIGHT - LEFT - 10, 37);
        if (on) {
            gfx_rect(LEFT, y, RIGHT - LEFT - 10, 37, SELECT);
            gfx_rect(LEFT, y, 4, 37, ACCENT);
        }
        gfx_icon(LEFT + 14, y + 7, icon_gamepad,
                 c->flags & BB_PAD_CONNECTED ? GOOD : on ? WHITE : DIM);
        gfx_text(&FONT_NORMAL, LEFT + 50, y + 3, on ? WHITE : SOFT,
                 pad_name(c));
        snprintf(line, sizeof(line), "%02X:%02X:%02X:%02X:%02X:%02X",
                 c->addr[0], c->addr[1], c->addr[2], c->addr[3], c->addr[4],
                 c->addr[5]);
        gfx_text(&FONT_SMALL, LEFT + 50, y + 21, on ? SOFT : DIM, line);
        gfx_text(&FONT_NORMAL,
                 RIGHT - 22 - gfx_text_width(&FONT_NORMAL, state),
                 c->battery ? y + 3 : y + 10, GOOD, state);
        if ((c->flags & BB_PAD_CONNECTED) && c->battery) {
            snprintf(line, sizeof(line), "Battery %d%%", c->battery);
            gfx_text(&FONT_SMALL,
                     RIGHT - 22 - gfx_text_width(&FONT_SMALL, line), y + 21,
                     battery_color(c->battery), line);
        }
    }
    scroll_bar(RIGHT - 4, TOP + 2, PADS_VISIBLE * 40 - 3, p->count,
               PADS_VISIBLE);

    gfx_text(&FONT_SMALL, LEFT, FOOTER - 34, DIM,
             "To add one, turn the others off and put the new controller in"
             " pairing");
    gfx_text(&FONT_SMALL, LEFT, FOOTER - 20, DIM,
             "mode near the Pico. To switch, turn on the one you want.");

    if (g_asking) {
        ask_box(in);
        x = hint(LEFT, 0, "Remove");
        hint(x, 1, "Keep");
        return;
    }
    x = hint(LEFT, 1, "Back");
    if (p->busy)
        gfx_text(&FONT_NORMAL, x, FOOTER + 3, WARN, "Removing...");
    else if (p->count > 0)
        hint(x, 2, "Remove");
}

/* ---- Status ------------------------------------------------------------- */

static const char *stage_name(int stage)
{
    switch (stage) {
    case BB_STAGE_NONE:              return "Not started";
    case BB_STAGE_DRIVER_REGISTERED: return "Driver registered";
    case BB_STAGE_BUS_STARTED:       return "USB bus started";
    case BB_STAGE_DRIVER_STARTED:    return "Driver started";
    case BB_STAGE_ACTIVATED:         return "Ready";
    case BB_STAGE_YIELDED:           return "Released for USB mode";
    default:                         return "?";
    }
}

static const char *hook_name(int hook)
{
    switch (hook) {
    case BB_HOOK_NONE:          return "Not attempted";
    case BB_HOOK_READY:         return "Found, not installed";
    case BB_HOOK_INSTALLED:     return "On";
    case BB_HOOK_INSTALLED_OWN: return "On (own trampoline)";
    case BB_HOOK_DISABLED:      return "Off (L was held at the start)";
    case BB_HOOK_ERR_NOT_FOUND: return "Error: functions not found";
    case BB_HOOK_ERR_UNSAFE:    return "Error: can't hook safely";
    default:                    return "?";
    }
}

static int hook_ok(int hook)
{
    return hook == BB_HOOK_INSTALLED || hook == BB_HOOK_INSTALLED_OWN;
}

static void status_line(int row, const char *name, const char *value,
                        uint32_t color)
{
    int y = TOP + 1 + row * 18;

    gfx_text(&FONT_NORMAL, LEFT + 12, y, DIM, name);
    gfx_text(&FONT_NORMAL, LEFT + 132, y, color, value);
}

/* When and why the controller last disconnected. */
static void drop_line(const BBControllers *p)
{
    unsigned long t = p->drop_age_s;
    const char *why;
    char line[64], ago[16], battery[16] = "";

    if (!p->pico_known || !p->drops) {
        status_line(10, "Disconnected", p->pico_known ? "Never" : "-",
                    p->pico_known ? GOOD : DIM);
        return;
    }
    switch (p->drop_reason) {
    case BB_DROP_BY_PAD:
    case BB_DROP_LOW_POWER:
    case BB_DROP_POWER_OFF: why = "turned off"; break;
    case BB_DROP_TIMEOUT:
    case BB_DROP_NO_REPLY:  why = "signal lost"; break;
    case BB_DROP_BY_PICO:   why = "by the Pico"; break;
    default:                why = NULL; break;
    }
    if (t < 60)
        snprintf(ago, sizeof(ago), "%lu s", t);
    else if (t < 6000)
        snprintf(ago, sizeof(ago), "%lu min", t / 60);
    else
        snprintf(ago, sizeof(ago), "%lu h", t / 3600 % 10000);
    if (p->drop_battery)
        snprintf(battery, sizeof(battery), " at %d%%", p->drop_battery);
    if (why)
        snprintf(line, sizeof(line), "%dx, %s ago: %s%s", p->drops, ago, why,
                 battery);
    else
        snprintf(line, sizeof(line), "%dx, %s ago: code %02X%s", p->drops, ago,
                 p->drop_reason, battery);
    status_line(10, "Disconnected", line, WARN);
}

/* How long the Pico has been on, and why it last restarted. */
static void pico_lines(const ui_input *in)
{
    const BBControllers *p = &in->pads;
    unsigned long t = p->pico_uptime_s;
    char line[64];

    if (!p->pico_known) {
        status_line(8, "Pico on for", "-", DIM);
        return;
    }
    snprintf(line, sizeof(line), "%lu:%02lu:%02lu, restarted %d times",
             t / 3600, t / 60 % 60, t % 60, p->pico_restarts);
    status_line(8, "Pico on for", line, p->pico_restarts ? WARN : GOOD);
    switch (p->pico_reason) {
    case BB_RESET_POWER_ON:
        snprintf(line, sizeof(line), "Power on");
        break;
    case BB_RESET_HANG:
        if (p->pico_text[0])    /* which core, reports/s, pc and lr */
            snprintf(line, sizeof(line), "Froze: %08lX %s",
                     (unsigned long)p->pico_pc, p->pico_text);
        else
            snprintf(line, sizeof(line), "It stopped responding");
        break;
    case BB_RESET_PANIC:
        snprintf(line, sizeof(line), "Error: %s", p->pico_text);
        break;
    default:
        snprintf(line, sizeof(line), "Crash at 0x%08lX",
                 (unsigned long)p->pico_pc);
        break;
    }
    status_line(9, "Last start", line,
                p->pico_reason == BB_RESET_POWER_ON ? WHITE : WARN);
}

static void screen_status(const ui_input *in)
{
    const BBStatus *s = &in->status;
    char line[64];
    int x;

    if (g_pressed & BB_BTN_EAST) {
        open_screen(HOME, in->now_us);
        return;
    }
    if ((g_pressed & BB_BTN_WEST) && in->have_plugin) {
        app_reset_counters();
        toast("Counters set to 0", GOOD, in->now_us);
    }
    title(in, "Status");
    footer();
    panel(LEFT, TOP, RIGHT - LEFT, 200);
    if (!in->have_plugin) {
        snprintf(line, sizeof(line), "Couldn't load (0x%08X)",
                 (unsigned)in->load_error);
        status_line(0, "Plugin", line, BAD);
        hint(LEFT, 1, "Back");
        return;
    }
    status_line(0, "Plugin",
                in->own_plugin ? "Loaded by this app only"
                               : "Loaded by ARK-4 (PLUGINS.TXT)",
                in->own_plugin ? WARN : GOOD);
    status_line(1, "PSP input", hook_name(s->hook),
                hook_ok(s->hook) ? GOOD : BAD);
    status_line(2, "USB sharing", hook_name(s->usb_hook),
                hook_ok(s->usb_hook) ? GOOD : BAD);
    if (s->error)
        snprintf(line, sizeof(line), "%s, error 0x%08X", stage_name(s->stage),
                 (unsigned)s->error);
    else
        snprintf(line, sizeof(line), "%s", stage_name(s->stage));
    status_line(3, "USB driver", line, s->error ? BAD : GOOD);
    snprintf(line, sizeof(line), "%s (count %lu, 0x%03X)",
             s->attached ? "Connected" : "Not connected",
             (unsigned long)s->attaches, (unsigned)s->usb_state);
    status_line(4, "Pico or PC", line, s->attached ? GOOD : WARN);
    status_line(5, "Input from",
                s->active ? "The controller" : "The PSP's own buttons",
                s->active ? GOOD : WARN);
    snprintf(line, sizeof(line), "%lu/s, %lu, lost %lu, invalid %lu",
             (unsigned long)in->rate, (unsigned long)s->received,
             (unsigned long)s->lost, (unsigned long)s->invalid);
    status_line(6, "Packets", line, s->lost || s->invalid ? WARN : WHITE);
    pico_lines(in);
    drop_line(&in->pads);
    if (s->received)
        snprintf(line, sizeof(line), "%lu ms ago",
                 (unsigned long)(s->packet_age_us / 1000));
    else
        snprintf(line, sizeof(line), "None yet");
    status_line(7, "Last packet", line, WHITE);

    x = hint(LEFT, 1, "Back");
    hint(x, 2, "Set counters to 0");
}

/* ---- Main --------------------------------------------------------------- */

static void read_buttons(const ui_input *in)
{
    const uint32_t arrows = BB_BTN_UP | BB_BTN_DOWN | BB_BTN_LEFT |
                            BB_BTN_RIGHT;
    uint32_t held = in->buttons;

    if (!(held & arrows)) {     /* the stick works too */
        if (in->ly < 56)
            held |= BB_BTN_UP;
        else if (in->ly > 200)
            held |= BB_BTN_DOWN;
        else if (in->lx < 56)
            held |= BB_BTN_LEFT;
        else if (in->lx > 200)
            held |= BB_BTN_RIGHT;
    }
    g_pressed = held & ~g_held;
    if (g_pressed & arrows) {
        g_repeat_us = in->now_us + REPEAT_FIRST_US;
    } else if ((held & arrows) && (int32_t)(in->now_us - g_repeat_us) >= 0) {
        g_pressed |= held & arrows;
        g_repeat_us = in->now_us + REPEAT_US;
    }
    g_held = held;
}

void ui_init(const ui_input *in)
{
    int i;

    g_held = in->buttons;       /* what started the app isn't a press */
    if (in->have_settings) {
        g_config = in->config;
        return;
    }
    memset(&g_config, 0, sizeof(g_config));
    g_config.size = sizeof(g_config);
    g_config.ps1_analog = 1;
    for (i = 0; i < BB_BTN_COUNT; i++)
        g_config.map[i] = i;
}

void ui_frame(const ui_input *in)
{
    static void (*const screens[])(const ui_input *) = {
        screen_home, screen_test, screen_buttons, screen_ps1, screen_sleep,
        screen_pads, screen_status,
    };
    int before;

    read_buttons(in);
    /* A screen that opens another one draws nothing: draw that one. */
    do {
        before = g_screen;
        gfx_background();
        screens[g_screen](in);
        if (g_screen != before)
            g_pressed = 0;
    } while (g_screen != before);

    if (g_toast[0] && in->now_us - g_toast_us < TOAST_US) {
        int w = gfx_text_width(&FONT_NORMAL, g_toast) + 24;
        int x = SCREEN_W - 8 - w;
        gfx_rect(x, 6, w, 26, RGB(8, 12, 40));
        gfx_frame(x, 6, w, 26, g_toast_color);
        gfx_text(&FONT_NORMAL, x + 12, 11, g_toast_color, g_toast);
    } else {
        g_toast[0] = 0;
    }
}

void ui_exit(void)
{
    if (g_unsaved) {
        g_unsaved = 0;
        app_save_config(&g_config);
    }
}
