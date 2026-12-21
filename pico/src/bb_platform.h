#ifndef BB_PLATFORM_H
#define BB_PLATFORM_H

#include <uni.h>

// The Bluepad32 platform; pass it to uni_platform_set_custom().
struct uni_platform* bb_get_platform(void);

// Bluepad32 index of the controller that drives the PSP, or -1.
int bb_active_device_index(void);

// The connected controllers: 0 is the one in use, then the one before it, and
// so on. NULL if there is no such controller.
uni_hid_device_t* bb_ready_device(int i);

// Battery level in percent, 1 to 100, or 0 if it isn't known.
uint8_t bb_battery_percent(const uni_hid_device_t* d);

// The Pico is about to disconnect this one on purpose.
void bb_expect_disconnect(const uni_hid_device_t* d);

#endif
