// Serial console: over USB in the serial firmware, over the UART (GP0, GP1)
// in the bridge firmware.
//
// Runs as a BTstack timer on the Bluetooth run loop, so it may call the
// Bluepad32 "_unsafe" functions.

#include "bb_console.h"

#include <stdio.h>
#include <stdlib.h>

#include <btstack_run_loop.h>
#include <pico/stdlib.h>
#include <uni.h>

#include "bb_platform.h"
#include "bb_state.h"
#if BB_USB_HOST
#include "bb_psp.h"
#endif

#define TICK_MS 20         // print at most 50 lines a second
#define NOISE_NORMAL 8     // ignore stick and trigger changes this small
#define NOISE_VERBOSE 1

static btstack_timer_source_t g_timer;
static bb_state_t g_printed;
static bool g_have_printed;
static bool g_verbose;
// Printing over the UART holds up the Bluetooth side, so the bridge firmware
// doesn't print input unless asked.
static bool g_show_input = !BB_USB_HOST;
static uint32_t g_rate_reports;
static uint32_t g_rate_start_us;

static const char* const BUTTON_NAMES[BB_BTN_COUNT] = {
    "SOUTH", "EAST", "WEST", "NORTH", "L1", "R1", "L2", "R2", "L3", "R3",
    "SELECT", "START", "HOME", "UP", "DOWN", "LEFT", "RIGHT",
};

static void print_help(void) {
    printf("BB commands: ? help | l list pairings | f forget pairings |\n"
           "             d disconnect controller | i print input on/off |\n"
           "             v print small stick moves on/off\n");
}

static bool moved(uint8_t a, uint8_t b, int noise) {
    return abs((int)a - (int)b) > noise;
}

static bool changed(const bb_state_t* a, const bb_state_t* b, int noise) {
    return a->connected != b->connected || a->buttons != b->buttons || moved(a->lx, b->lx, noise) ||
           moved(a->ly, b->ly, noise) || moved(a->rx, b->rx, noise) || moved(a->ry, b->ry, noise) ||
           moved(a->lt, b->lt, noise) || moved(a->rt, b->rt, noise);
}

static void print_state(const bb_state_t* s) {
    printf("IN btn=");
    if (s->buttons == 0) {
        printf("-");
    } else {
        bool first = true;
        for (int i = 0; i < BB_BTN_COUNT; i++) {
            if (s->buttons & (1u << i)) {
                printf("%s%s", first ? "" : ",", BUTTON_NAMES[i]);
                first = false;
            }
        }
    }
    printf(" L=%u,%u R=%u,%u LT=%u RT=%u\n", s->lx, s->ly, s->rx, s->ry, s->lt, s->rt);
}

static void handle_key(int c) {
    switch (c) {
        case '?':
        case 'h':
            print_help();
            break;
        case 'l':
            uni_bt_list_keys_unsafe();
            break;
        case 'f':
            printf("BB forgetting all pairings\n");
            uni_bt_del_keys_unsafe();
            break;
        case 'd': {
            int idx = bb_active_device_index();
            if (idx < 0) {
                printf("BB no controller connected\n");
            } else {
                printf("BB disconnecting controller\n");
                uni_bt_disconnect_device_safe(idx);
            }
            break;
        }
        case 'i':
            g_show_input = !g_show_input;
            printf("BB print input: %s\n", g_show_input ? "on" : "off");
            break;
        case 'v':
            g_verbose = !g_verbose;
            printf("BB print every change: %s\n", g_verbose ? "on" : "off");
            break;
        case 0:  // line noise
        case '\r':
        case '\n':
            break;
        default:
            printf("BB unknown command '%c'\n", c);
            print_help();
            break;
    }
}

#if BB_USB_HOST
static void print_psp(void) {
    static bb_psp_status_t printed;
    static uint32_t start_us;
    bb_psp_status_t p;
    bb_psp_get_status(&p);
    uint32_t now = time_us_32();

    if (p.linked != printed.linked || p.links != printed.links || p.device != printed.device ||
        p.restarts != printed.restarts) {
        printf("BB PSP %s (found %lu times, USB restarts %lu)\n",
               p.linked   ? "connected"
               : p.device ? "USB device connected, but not BlueBridge (yet)"
                          : "not connected",
               (unsigned long)p.links, (unsigned long)p.restarts);
    } else if (p.linked && now - start_us >= 5000000) {
        printf("BB PSP: %lu packets/s, button %lu us (max %lu), echo %lu us, lost %lu, invalid %lu\n",
               (unsigned long)((p.sent - printed.sent) * 1000000ull / (now - start_us)),
               (unsigned long)p.button_us, (unsigned long)p.button_max_us, (unsigned long)p.echo_us,
               (unsigned long)p.psp_lost, (unsigned long)p.psp_invalid);
    } else {
        return;
    }
    printed = p;
    start_us = now;
}
#endif

static void tick(btstack_timer_source_t* ts) {
#if BB_USB_HOST
    bb_psp_heartbeat();
    print_psp();
#endif
    // Not until there are none left: noise on the line could go on forever.
    int c;
    for (int i = 0; i < 4 && (c = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT; i++)
        handle_key(c);

    bb_state_t s;
    bb_state_get(&s);

    if (s.connected != g_printed.connected || !g_have_printed) {
        printf("BB controller %s\n", s.connected ? "active" : "none");
        g_rate_reports = s.reports;
        g_rate_start_us = time_us_32();
    }

    // Without 'v', small stick and trigger changes are ignored, so a
    // resting stick doesn't flood the console.
    if (!g_have_printed || changed(&s, &g_printed, g_verbose ? NOISE_VERBOSE : NOISE_NORMAL)) {
        if (s.connected && g_show_input)
            print_state(&s);
        g_printed = s;
        g_have_printed = true;
    }

    uint32_t now = time_us_32();
    if (s.connected && now - g_rate_start_us >= 5000000) {
        uint32_t n = s.reports - g_rate_reports;
        printf("BB rate: %lu reports/s\n", (unsigned long)(n * 1000000ull / (now - g_rate_start_us)));
        g_rate_reports = s.reports;
        g_rate_start_us = now;
    }

    btstack_run_loop_set_timer(ts, TICK_MS);
    btstack_run_loop_add_timer(ts);
}

void bb_console_start(void) {
    print_help();
    btstack_run_loop_set_timer_handler(&g_timer, tick);
    btstack_run_loop_set_timer(&g_timer, TICK_MS);
    btstack_run_loop_add_timer(&g_timer);
}
