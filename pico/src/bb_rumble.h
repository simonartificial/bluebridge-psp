#ifndef BB_RUMBLE_H
#define BB_RUMBLE_H

// Bridge firmware only. Rumbles when the PSP plugin reports that it switched
// the PS1 controller type: twice for analog, once for digital. Call from the
// Bluetooth run loop once Bluepad32 is initialised.
void bb_rumble_start(void);

#endif
