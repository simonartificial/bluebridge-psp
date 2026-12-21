#ifndef BB_LED_H
#define BB_LED_H

// Shows the connection status on the Pico's LED. Call from the Bluetooth run
// loop once Bluepad32 is initialised (the LED is on until then).
//   off            no controller
//   slow blinking  controller connected, PSP not found (bridge firmware)
//   on             controller connected (and PSP found, bridge firmware)
void bb_led_start(void);

#endif
