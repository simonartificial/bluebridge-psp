// Xbox button of Xbox Wireless controllers with newer firmware.
//
// Those send the Xbox button in a report of its own, as "AC Home" from the
// consumer page, which Bluepad32 4.2's Xbox driver ignores. This wraps two
// functions of that driver (--wrap in CMakeLists.txt) to handle it.
//
// Only a report with "AC Home" alone is taken as the Xbox button. Other
// controllers that pretend to be an Xbox controller (an 8BitDo pad in X-input
// mode) have the same field among their other buttons, and use it for
// something else: there it is ignored, as Bluepad32 does.
//
// Bluepad32 clears the controller state at the start of every report, so the
// report with only the Xbox button in it would release the other buttons for
// a moment. That report gets the previous state back, and the button is kept
// pressed in the reports that follow until the controller releases it.

#include <stdbool.h>
#include <string.h>

#include <uni.h>

#include "bb_xbox.h"
#include "hid_usage.h"
#include "parser/uni_hid_parser_xboxone.h"

void __real_uni_hid_parser_xboxone_init_report(uni_hid_device_t* d);
void __real_uni_hid_parser_xboxone_parse_usage(uni_hid_device_t* d,
                                               const hid_globals_t* globals,
                                               uint16_t usage_page,
                                               uint16_t usage,
                                               int32_t value);

// Per controller.
static uni_controller_t g_previous[CONFIG_BLUEPAD32_MAX_DEVICES];  // before this report
static bool g_home[CONFIG_BLUEPAD32_MAX_DEVICES];          // the Xbox button is held
static bool g_home_before[CONFIG_BLUEPAD32_MAX_DEVICES];   // g_home before this report
static bool g_report_start[CONFIG_BLUEPAD32_MAX_DEVICES];  // no field parsed yet
static bool g_home_first[CONFIG_BLUEPAD32_MAX_DEVICES];    // AC Home was the first field

void __wrap_uni_hid_parser_xboxone_init_report(uni_hid_device_t* d) {
    int i = uni_hid_device_get_idx_for_instance(d);
    if (i >= 0)
        g_previous[i] = d->controller;
    __real_uni_hid_parser_xboxone_init_report(d);
    if (i < 0)
        return;
    g_report_start[i] = true;
    g_home_first[i] = false;
    if (g_home[i])
        d->controller.gamepad.misc_buttons |= MISC_BUTTON_SYSTEM;
}

void __wrap_uni_hid_parser_xboxone_parse_usage(uni_hid_device_t* d,
                                               const hid_globals_t* globals,
                                               uint16_t usage_page,
                                               uint16_t usage,
                                               int32_t value) {
    int i = uni_hid_device_get_idx_for_instance(d);
    bool home = usage_page == HID_USAGE_PAGE_CONSUMER && usage == HID_USAGE_AC_HOME;

    if (i >= 0 && home && g_report_start[i]) {
        // Maybe the Xbox button in a report of its own.
        g_report_start[i] = false;
        g_home_first[i] = true;
        g_home_before[i] = g_home[i];
        d->controller = g_previous[i];
        g_home[i] = value != 0;
        if (g_home[i])
            d->controller.gamepad.misc_buttons |= MISC_BUTTON_SYSTEM;
        else
            d->controller.gamepad.misc_buttons &= ~MISC_BUTTON_SYSTEM;
        return;
    }
    if (i >= 0 && g_home_first[i]) {
        // More fields follow: not the Xbox button. Undo it and start again.
        g_home_first[i] = false;
        g_home[i] = g_home_before[i];
        __real_uni_hid_parser_xboxone_init_report(d);
        if (g_home[i])
            d->controller.gamepad.misc_buttons |= MISC_BUTTON_SYSTEM;
    }
    if (i >= 0)
        g_report_start[i] = false;
    __real_uni_hid_parser_xboxone_parse_usage(d, globals, usage_page, usage, value);
}

void bb_xbox_forget(int i) {
    if (i >= 0 && i < CONFIG_BLUEPAD32_MAX_DEVICES)
        g_home[i] = false;
}
