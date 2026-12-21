// BlueBridge Pico W firmware.
//
// Core 0 runs Bluepad32, which reads the Bluetooth controller. Two versions
// are built from this:
//   - the bridge (BB_USB_HOST 1): core 1 is the USB host and sends the
//     controller state to the PSP. The console is on the UART (GP0, GP1).
//   - the serial version (BB_USB_HOST 0): no PSP side; the controller state
//     is printed over the Pico's USB serial port.

#include <btstack_run_loop.h>
#include <pico/cyw43_arch.h>
#include <pico/stdlib.h>
#include <stdio.h>
#include <uni.h>

#include "bb_platform.h"
#include "bb_state.h"
#if BB_USB_HOST
#include <hardware/gpio.h>
#include <hardware/watchdog.h>
#include "bb_crash.h"
#include "bb_pads.h"
#include "bb_psp.h"
#endif

#define STARTUP_TIMEOUT_MS 8000  // the watchdog can do 8.3 s at most

int main(void) {
#if BB_USB_HOST
    // Usually nothing is connected here. Keep the line idle, so noise isn't
    // read as console commands.
    gpio_pull_up(PICO_DEFAULT_UART_RX_PIN);
#endif
    stdio_init_all();
    bb_state_init();
#if BB_USB_HOST
    if (watchdog_enable_caused_reboot())
        printf("BB restarted by the watchdog\n");
    bb_crash_init();
    // Core 1 takes over the watchdog once Bluetooth runs. Until then this
    // restarts the Pico if it gets stuck while starting.
    watchdog_enable(STARTUP_TIMEOUT_MS, true);
    bb_pads_init();
    bb_psp_start();
#endif

    // Initialises the CYW43 radio, including Bluetooth.
    if (cyw43_arch_init()) {
        printf("BB error: cyw43_arch_init failed\n");
#if BB_USB_HOST
        panic("radio didn't start");  // restarts the Pico
#endif
        return -1;
    }

    // LED on while starting up; bb_platform turns it off when ready and
    // on again while a controller is connected.
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
    printf("BB BlueBridge Pico W starting\n");

    uni_platform_set_custom(bb_get_platform());
    uni_init(0, NULL);

    // Does not return.
    btstack_run_loop_execute();
    return 0;
}
