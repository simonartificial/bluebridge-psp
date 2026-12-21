#ifndef BB_CONSOLE_H
#define BB_CONSOLE_H

// Serial console (USB, or the UART in the bridge firmware): prints the
// controller state when it changes and handles one-key commands. Call from
// the Bluetooth run loop once Bluepad32 is initialised.
void bb_console_start(void);

#endif
