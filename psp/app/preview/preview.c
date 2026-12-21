/*
 * Runs the app's screens on a PC, with made-up input: checks that the
 * buttons do what they should and writes a picture of each screen.
 * Run it with preview.sh.
 */
#include <stdio.h>
#include <string.h>

#include "../gfx.h"
#include "../ui.h"

static ui_input g_in;
static BBConfig g_saved;
static BBController g_forgot;
static int g_saves, g_forgets, g_resets, g_failures;
static const char *g_dir;

int app_save_config(const BBConfig *config)
{
    g_saved = *config;
    g_saves++;
    return 0;
}

int app_forget(const BBController *controller)
{
    g_forgot = *controller;
    g_forgets++;
    return 0;
}

void app_reset_counters(void)
{
    g_resets++;
}

static void check(const char *what, int ok)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    g_failures += !ok;
}

static void run(uint32_t buttons, int ms)
{
    int t;

    for (t = 0; t < ms; t += 16) {
        g_in.now_us += 16667;
        g_in.buttons = buttons;
        if (g_in.status.active)
            g_in.status.last.buttons = buttons;
        ui_frame(&g_in);
    }
}

static void tap(uint32_t button)
{
    run(button, 48);
    run(0, 48);
}

static void picture(const char *name)
{
    char path[512];
    FILE *f;
    int x, y;

    snprintf(path, sizeof(path), "%s/%s.ppm", g_dir, name);
    f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6 %d %d 255\n", SCREEN_W, SCREEN_H);
    for (y = 0; y < SCREEN_H; y++)
        for (x = 0; x < SCREEN_W; x++) {
            uint32_t c = gfx_buffer[y * SCREEN_STRIDE + x];
            fputc(c & 255, f);
            fputc(c >> 8 & 255, f);
            fputc(c >> 16 & 255, f);
        }
    fclose(f);
}

static void add_pad(const char *name, int last_byte, int flags)
{
    BBController *c = &g_in.pads.list[g_in.pads.count++];

    memset(c, 0, sizeof(*c));
    snprintf(c->name, sizeof(c->name), "%s", name);
    c->addr[0] = 0x02;          /* made-up addresses */
    c->addr[5] = last_byte;
    c->flags = flags;
}

int main(int argc, char **argv)
{
    int i;

    g_dir = argc > 1 ? argv[1] : ".";
    g_in.now_us = 0xFFF00000u;  /* the PSP's timer wraps round too */
    g_in.lx = g_in.ly = 128;
    g_in.have_plugin = g_in.have_settings = 1;
    g_in.status.stage = BB_STAGE_ACTIVATED;
    g_in.status.hook = g_in.status.usb_hook = BB_HOOK_INSTALLED_OWN;
    g_in.status.attached = g_in.status.active = 1;
    g_in.status.attaches = 1;
    g_in.status.received = 52100;
    g_in.status.packet_age_us = 2100;
    g_in.status.usb_state = 0x232;
    g_in.rate = 250;
    g_in.status.last.lx = g_in.status.last.ly = 128;
    g_in.status.last.rx = g_in.status.last.ry = 128;
    g_in.config.size = sizeof(BBConfig);
    g_in.config.ps1_analog = 1;
    for (i = 0; i < BB_BTN_COUNT; i++)
        g_in.config.map[i] = i;
    g_in.pads.known = 1;
    add_pad("DualSense", 1, BB_PAD_CONNECTED | BB_PAD_IN_USE);
    g_in.pads.list[0].battery = 70;
    add_pad("8BitDo controller", 2, 0);
    add_pad("", 3, 0);
    ui_init(&g_in);

    run(0, 50);
    picture("01-home");

    /* Test screen */
    tap(BB_BTN_SOUTH);
    picture("02-test-idle");
    g_in.status.last.lx = 220;
    g_in.status.last.ly = 40;
    g_in.status.last.rx = 0;
    g_in.status.last.rt = 150;
    run(BB_BTN_SOUTH | BB_BTN_R1 | BB_BTN_UP | BB_BTN_L3 | BB_BTN_R2, 50);
    picture("03-test-pressed");
    g_in.status.last.lx = g_in.status.last.ly = g_in.status.last.rx = 128;
    g_in.status.last.rt = 0;
    run((1u << BB_BTN_COUNT) - 1 - BB_BTN_EAST, 50);
    picture("04-test-all");
    run(0, 50);
    run(BB_BTN_EAST, 700);
    picture("05-test-leaving");
    run(0, 50);
    run(BB_BTN_EAST, 1200);
    run(0, 50);

    /* Button mapping: L3 (line 8) one step on is R3 */
    tap(BB_BTN_DOWN);
    tap(BB_BTN_SOUTH);
    for (i = 0; i < 8; i++)
        tap(BB_BTN_DOWN);
    tap(BB_BTN_RIGHT);
    tap(BB_BTN_DOWN);
    tap(BB_BTN_DOWN);
    tap(BB_BTN_LEFT);
    picture("06-buttons");
    check("nothing saved yet", g_saves == 0);
    tap(BB_BTN_EAST);
    check("saved on leaving", g_saves == 1);
    check("L3 acts as R3", g_saved.map[8] == 9);
    check("Select acts as R3", g_saved.map[10] == 9);
    check("the others didn't change",
          g_saved.map[0] == 0 && g_saved.map[16] == 16);
    /* First button, one step back, is "Nothing" */
    tap(BB_BTN_SOUTH);
    tap(BB_BTN_LEFT);
    run(BB_BTN_DOWN, 4000);     /* repeats to the last line */
    run(0, 50);
    picture("07-buttons-end");
    tap(BB_BTN_EAST);
    check("Cross does nothing", g_saved.map[0] == BB_MAP_NONE);
    tap(BB_BTN_SOUTH);
    run(BB_BTN_DOWN, 4000);
    run(0, 50);
    tap(BB_BTN_SOUTH);
    tap(BB_BTN_EAST);
    for (i = 0; i < BB_BTN_COUNT && g_saved.map[i] == i; i++)
        ;
    check("reset all", i == BB_BTN_COUNT);

    /* PS1 games */
    tap(BB_BTN_DOWN);
    tap(BB_BTN_SOUTH);
    run(0, 2600);
    picture("08-ps1");
    tap(BB_BTN_SOUTH);
    picture("09-ps1-off");
    tap(BB_BTN_EAST);
    check("PS1 mode saved as off", g_saved.ps1_analog == 0);
    tap(BB_BTN_SOUTH);
    tap(BB_BTN_SOUTH);
    ui_exit();
    check("saved when the app ends", g_saved.ps1_analog == 1);
    tap(BB_BTN_EAST);
    i = g_saves;

    /* Sleep */
    tap(BB_BTN_DOWN);
    tap(BB_BTN_SOUTH);
    run(0, 2600);
    picture("09b-sleep-off");
    tap(BB_BTN_SOUTH);
    picture("09c-sleep-on");
    tap(BB_BTN_EAST);
    check("sleep saved as on", g_saved.standby == BB_STANDBY_SLEEP);
    check("and PS1 mode kept", g_saved.ps1_analog == 1);
    tap(BB_BTN_SOUTH);
    tap(BB_BTN_RIGHT);
    picture("09d-sleep-screen");
    tap(BB_BTN_EAST);
    check("standby saved as screen off", g_saved.standby == BB_STANDBY_SCREEN);
    i = g_saves;

    /* Paired controllers */
    tap(BB_BTN_DOWN);
    tap(BB_BTN_SOUTH);
    run(0, 2600);
    picture("10-pads");
    tap(BB_BTN_DOWN);
    tap(BB_BTN_WEST);
    picture("11-pads-remove");
    tap(BB_BTN_EAST);
    check("Keep keeps it", g_forgets == 0);
    tap(BB_BTN_WEST);
    tap(BB_BTN_SOUTH);
    check("Remove removes the selected one",
          g_forgets == 1 && g_forgot.addr[5] == 2);
    g_in.pads.count = 0;
    run(0, 2600);
    picture("12-pads-none");
    g_in.pads.known = 0;
    run(0, 4000);
    picture("13-pads-old-pico");
    tap(BB_BTN_EAST);
    check("nothing was saved for that", g_saves == i);

    /* Status, and an older plugin */
    tap(BB_BTN_DOWN);
    tap(BB_BTN_SOUTH);
    picture("14-status");
    g_in.pads.pico_known = 1;
    g_in.pads.pico_uptime_s = 3723;
    g_in.pads.pico_restarts = 2;
    g_in.pads.pico_reason = BB_RESET_PANIC;
    snprintf(g_in.pads.pico_text, sizeof(g_in.pads.pico_text),
             "a made-up error message");
    g_in.pads.drops = 255;
    g_in.pads.drop_reason = BB_DROP_BY_PAD;
    g_in.pads.drop_battery = 100;
    g_in.pads.drop_age_s = 5900;
    run(0, 50);
    picture("14b-status-restarted");
    g_in.pads.pico_reason = BB_RESET_HANG;
    g_in.pads.pico_pc = 0x10012345;
    snprintf(g_in.pads.pico_text, sizeof(g_in.pads.pico_text),
             "C0 9999/s 10023456");
    run(0, 50);
    picture("14d-status-froze");
    g_in.pads.count = 1;
    g_in.pads.known = 1;
    g_in.pads.list[0].battery = 10;
    tap(BB_BTN_EAST);
    picture("14c-home-low-battery");
    tap(BB_BTN_SOUTH);
    tap(BB_BTN_WEST);
    check("counters reset", g_resets == 1);
    tap(BB_BTN_EAST);
    g_in.have_settings = 0;
    g_in.status.active = 0;
    g_in.status.attached = 0;
    run(0, 2600);
    picture("15-home-nothing");
    tap(BB_BTN_UP);
    tap(BB_BTN_SOUTH);
    picture("16-old-plugin");
    tap(BB_BTN_EAST);

    /* No controller: the PSP's own buttons */
    tap(BB_BTN_UP);
    tap(BB_BTN_UP);
    tap(BB_BTN_UP);
    tap(BB_BTN_UP);
    tap(BB_BTN_SOUTH);
    run(BB_BTN_NORTH, 50);
    picture("17-test-own");

    printf("%d failures\n", g_failures);
    return g_failures != 0;
}
