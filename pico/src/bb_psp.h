// PSP side: the Pico is the USB host and sends the controller state to the
// BlueBridge plugin on the PSP. Everything USB runs on core 1; Bluetooth
// stays on core 0.
#ifndef BB_PSP_H
#define BB_PSP_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool device;               // some USB device is connected
    bool linked;               // it is a PSP running BlueBridge
    uint32_t links;            // times the PSP was found
    uint32_t restarts;         // times the USB host was restarted (stuck)
    uint32_t sent;             // packets the PSP has accepted
    uint32_t button_us;        // last button change: controller report ->
    uint32_t button_max_us;    //   accepted by the PSP, and the worst case
    uint32_t echo_us;          // last round trip to the plugin and back
    uint32_t psp_lost;         // from the plugin's last reply
    uint32_t psp_invalid;
    bool analog;               // PS1 game: the plugin is in analog mode
    uint32_t analog_switches;  // times that changed while linked
} bb_psp_status_t;

// Starts core 1. Returns when core 1 is ready for flash writes from core 0
// (Bluetooth stores pairings in flash), so call it before starting Bluetooth.
void bb_psp_start(void);

// Call regularly from the Bluetooth run loop. Once called, the watchdog
// restarts the Pico if either core hangs.
void bb_psp_heartbeat(void);

void bb_psp_get_status(bb_psp_status_t* out);

#endif
