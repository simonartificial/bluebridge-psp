/* The app's screens. No PSP functions, so that they also run on a PC
 * (preview/). */
#ifndef UI_H
#define UI_H

#include "bluebridge.h"

typedef struct {
    uint32_t now_us;
    /* What the PSP itself reads (its own buttons and the controller), as
     * BB_BTN_* bits. Used to move around the app. */
    uint32_t buttons;
    uint8_t  lx, ly;
    int      have_plugin;       /* status is valid */
    int      load_error;        /* why not, from loading the plugin */
    int      own_plugin;        /* loaded by this app, not by ARK-4 */
    BBStatus status;
    uint32_t rate;              /* packets in the last second */
    int      have_settings;     /* config and pads are valid */
    BBConfig config;            /* only read when the app starts */
    BBControllers pads;
} ui_input;

/* Call once, when the first ui_input is known. */
void ui_init(const ui_input *in);
/* Handle the input and draw one frame. */
void ui_frame(const ui_input *in);
/* Before the app ends: saves settings that aren't saved yet. */
void ui_exit(void);

/* Provided by main.c and the preview. */
int app_save_config(const BBConfig *config);        /* 0, or < 0 */
int app_forget(const BBController *controller);     /* 0, or < 0 */
void app_reset_counters(void);

#endif
