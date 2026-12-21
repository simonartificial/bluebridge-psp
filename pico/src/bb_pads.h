// The controllers paired with the Pico, for the BlueBridge app on the PSP.
//
// Core 0 keeps the list and carries out commands. Core 1 (the USB side)
// only copies packets in and out.
#ifndef BB_PADS_H
#define BB_PADS_H

#include <stdbool.h>
#include <uni.h>

#include "bluebridge_protocol.h"

// Before core 1 starts.
void bb_pads_init(void);

// ---- Core 0, on the Bluetooth run loop ----
void bb_pads_start(void);
// A controller is ready: remember its name.
void bb_pads_on_ready(const uni_hid_device_t* d);
// One has gone.
void bb_pads_on_disconnected(void);

// ---- Core 1 ----
// The next entry of the list, going round.
void bb_pads_next_packet(bb_pad_packet* out);
// A command from the PSP. It is repeated until it has been carried out.
void bb_pads_command(const bb_command_packet* c);

// The controller in use disconnected by itself: HCI reason and battery level.
void bb_pads_on_drop(uint8_t reason, uint8_t battery);

// Core 1: fills in the drop_ fields.
void bb_pads_fill_drop(bb_info_packet* out);

#endif
