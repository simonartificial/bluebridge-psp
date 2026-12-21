#include "bb_led.h"

#include <btstack_run_loop.h>
#include <pico/cyw43_arch.h>
#include <pico/time.h>

#include "bb_state.h"
#if BB_USB_HOST
#include "bb_psp.h"
#endif

#define TICK_MS 50
#define BLINK_MS 500
#define ALIVE_EVERY_MS 3000  // a short flash without a controller
#define ALIVE_MS 100

static btstack_timer_source_t g_timer;
static bool g_on = true;  // main.c turns it on at startup

static void tick(btstack_timer_source_t* ts) {
    bb_state_t s;
    bb_state_get(&s);
    uint32_t ms = to_ms_since_boot(get_absolute_time());
    bool on = s.connected || ms % ALIVE_EVERY_MS < ALIVE_MS;

#if BB_USB_HOST
    bb_psp_status_t psp;
    bb_psp_get_status(&psp);
    if (s.connected && !psp.linked)
        on = (ms / BLINK_MS) % 2 == 0;
#endif

    // The LED is on the radio chip, so only talk to it when needed.
    if (on != g_on) {
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on);
        g_on = on;
    }
    btstack_run_loop_set_timer(ts, TICK_MS);
    btstack_run_loop_add_timer(ts);
}

void bb_led_start(void) {
    btstack_run_loop_set_timer_handler(&g_timer, tick);
    btstack_run_loop_set_timer(&g_timer, TICK_MS);
    btstack_run_loop_add_timer(&g_timer);
}
