#include "bb_rumble.h"

#include <btstack_run_loop.h>
#include <uni.h>

#include "bb_platform.h"
#include "bb_psp.h"

#define TICK_MS 50
#define PULSE_MS 60
#define PERIOD_TICKS 4  // from one pulse to the next: 200 ms
#define WEAK 128        // small motor
#define STRONG 192      // big motor

static btstack_timer_source_t g_timer;
static uint32_t g_switches;  // switches already shown
static int g_pulses;         // still to play
static int g_wait;           // ticks until the next one

static void tick(btstack_timer_source_t* ts) {
    bb_psp_status_t psp;
    bb_psp_get_status(&psp);
    if (psp.analog_switches != g_switches) {
        g_switches = psp.analog_switches;
        g_pulses = psp.analog ? 2 : 1;
        g_wait = 0;
    }

    if (g_wait > 0) {
        g_wait--;
    } else if (g_pulses > 0) {
        int idx = bb_active_device_index();
        uni_hid_device_t* d = idx < 0 ? NULL : uni_hid_device_get_instance_for_idx(idx);
        if (d != NULL && d->report_parser.play_dual_rumble != NULL)
            d->report_parser.play_dual_rumble(d, 0, PULSE_MS, WEAK, STRONG);
        g_pulses--;
        g_wait = PERIOD_TICKS - 1;
    }

    btstack_run_loop_set_timer(ts, TICK_MS);
    btstack_run_loop_add_timer(ts);
}

void bb_rumble_start(void) {
    btstack_run_loop_set_timer_handler(&g_timer, tick);
    btstack_run_loop_set_timer(&g_timer, TICK_MS);
    btstack_run_loop_add_timer(&g_timer);
}
