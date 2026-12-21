// TinyUSB settings for the bridge firmware: USB host, one device (the PSP),
// no hubs and no built-in class drivers (bb_psp.c has its own). The serial
// firmware uses the Pico SDK's own tusb_config.h instead.
#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#define CFG_TUSB_RHPORT0_MODE OPT_MODE_HOST

#define CFG_TUH_ENABLED 1
#define CFG_TUH_DEVICE_MAX 1
#define CFG_TUH_HUB 0
#define CFG_TUH_CDC 0
#define CFG_TUH_HID 0
#define CFG_TUH_MSC 0
#define CFG_TUH_VENDOR 0
#define CFG_TUH_ENUMERATION_BUFSIZE 256

#endif
