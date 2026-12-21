// Latest controller state, shared between the Bluetooth side (writer) and
// the PSP side (reader, on core 1).
#ifndef BB_STATE_H
#define BB_STATE_H

#include <stdbool.h>
#include <stdint.h>

#include "bluebridge_protocol.h"

typedef struct {
    bool connected;          // a controller is connected and ready
    uint32_t buttons;        // BB_BTN_*
    uint8_t lx, ly, rx, ry;  // 0..255, 128 = centre
    uint8_t lt, rt;          // 0..255
    uint32_t reports;        // controller reports received since boot
    uint32_t buttons_us;     // time_us_32() when the buttons last changed
} bb_state_t;

void bb_state_init(void);

// Writer (Bluetooth side).
void bb_state_set(const bb_state_t* s);
void bb_state_disconnected(void);

// Reader: copies the latest state.
void bb_state_get(bb_state_t* out);

#endif
