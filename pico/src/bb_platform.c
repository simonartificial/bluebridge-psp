// Bluepad32 "custom platform": receives controller events from Bluepad32
// and turns them into BlueBridge state (bb_state).
//
// All callbacks run on the Bluetooth (BTstack) run loop.

#include <stdio.h>

#include <btstack.h>
#include <uni.h>

#include "bb_console.h"
#include "bb_led.h"
#include "bb_platform.h"
#if BB_USB_HOST
#include "bb_pads.h"
#include "bb_rumble.h"
#endif
#include "bb_state.h"
#include "bb_xbox.h"
#include "bluebridge_protocol.h"
#include "sdkconfig.h"

#ifndef CONFIG_BLUEPAD32_PLATFORM_CUSTOM
#error "Pico W must use BLUEPAD32_PLATFORM_CUSTOM"
#endif

// The connected controllers, in the order they became ready. Only the newest
// one drives the PSP. A controller that is switched off can stay "connected"
// until its link times out (many seconds), so the next one must not wait
// for that.
static uni_hid_device_t* g_ready[CONFIG_BLUEPAD32_MAX_DEVICES];
static int g_ready_count;

// Why a controller disconnected. Bluepad32 doesn't tell, and has already
// cleared the handle when it calls plat_on_device_disconnected().
static hci_con_handle_t g_handles[CONFIG_BLUEPAD32_MAX_DEVICES];  // by device index
static bool g_expected[CONFIG_BLUEPAD32_MAX_DEVICES];  // disconnected on purpose
static hci_con_handle_t g_lost_handle = HCI_CON_HANDLE_INVALID;
static uint8_t g_lost_reason;
static bool g_above_100[CONFIG_BLUEPAD32_MAX_DEVICES];

static uni_hid_device_t* active_device(void) {
    return g_ready_count > 0 ? g_ready[g_ready_count - 1] : NULL;
}

static void remove_ready(const uni_hid_device_t* d) {
    int n = 0;
    for (int i = 0; i < g_ready_count; i++) {
        if (g_ready[i] != d)
            g_ready[n++] = g_ready[i];
    }
    g_ready_count = n;
}

// Bluepad32 sticks are -512..511 (up and left negative); BlueBridge sticks
// are 0..255 with 128 at the centre (up and left 0), like the PSP's.
static uint8_t stick8(int32_t v) {
    v = (v + 512) >> 2;
    return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
}

// Bluepad32 triggers (brake, throttle) are 0..1023.
static uint8_t trigger8(int32_t v) {
    v >>= 2;
    return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
}

// Some controllers report L2 and R2 only as analog triggers (an Xbox
// controller with older firmware, or an 8BitDo pad pretending to be one), so
// pressing a trigger an eighth of the way also presses the button.
#define TRIGGER_PRESSED 128  // of 1023

// Bluepad32 uses a positional layout: A is the bottom face button (Cross on
// a PlayStation pad), B the right one, X the left one, Y the top one.
static uint32_t map_buttons(const uni_gamepad_t* gp) {
    uint32_t b = 0;

    if (gp->buttons & BUTTON_A) b |= BB_BTN_SOUTH;
    if (gp->buttons & BUTTON_B) b |= BB_BTN_EAST;
    if (gp->buttons & BUTTON_X) b |= BB_BTN_WEST;
    if (gp->buttons & BUTTON_Y) b |= BB_BTN_NORTH;
    if (gp->buttons & BUTTON_SHOULDER_L) b |= BB_BTN_L1;
    if (gp->buttons & BUTTON_SHOULDER_R) b |= BB_BTN_R1;
    if (gp->buttons & BUTTON_TRIGGER_L) b |= BB_BTN_L2;
    if (gp->buttons & BUTTON_TRIGGER_R) b |= BB_BTN_R2;
    if (gp->brake >= TRIGGER_PRESSED) b |= BB_BTN_L2;
    if (gp->throttle >= TRIGGER_PRESSED) b |= BB_BTN_R2;
    if (gp->buttons & BUTTON_THUMB_L) b |= BB_BTN_L3;
    if (gp->buttons & BUTTON_THUMB_R) b |= BB_BTN_R3;

    if (gp->misc_buttons & MISC_BUTTON_SELECT) b |= BB_BTN_SELECT;
    if (gp->misc_buttons & MISC_BUTTON_START) b |= BB_BTN_START;
    if (gp->misc_buttons & MISC_BUTTON_SYSTEM) b |= BB_BTN_HOME;

    if (gp->dpad & DPAD_UP) b |= BB_BTN_UP;
    if (gp->dpad & DPAD_DOWN) b |= BB_BTN_DOWN;
    if (gp->dpad & DPAD_LEFT) b |= BB_BTN_LEFT;
    if (gp->dpad & DPAD_RIGHT) b |= BB_BTN_RIGHT;
    return b;
}

uint8_t bb_battery_percent(const uni_hid_device_t* d) {
    int v = d->controller.battery;
    if (v == UNI_CONTROLLER_BATTERY_NOT_AVAILABLE)
        return 0;
    // Bluepad32 makes it 1..255 for Sony and Nintendo, in steps of a tenth or
    // a quarter. Others are passed on as the controller sends them: a
    // percentage, or 0..255 (Xbox).
    int i = uni_hid_device_get_idx_for_instance(d);
    bool scaled = d->vendor_id == 0x054c || d->vendor_id == 0x057e || d->vendor_id == 0x045e;
    if (v > 100 && i >= 0)
        g_above_100[i] = true;
    if (scaled || (i >= 0 && g_above_100[i]))
        v = (v * 100 / 255 + 5) / 10 * 10;
    return v < 1 ? 1 : v > 100 ? 100 : (uint8_t)v;
}

void bb_expect_disconnect(const uni_hid_device_t* d) {
    int i = uni_hid_device_get_idx_for_instance(d);
    if (i >= 0)
        g_expected[i] = true;
}

// Registered before Bluepad32's, so it knows the reason first.
static void on_hci_event(uint8_t type, uint16_t channel, uint8_t* packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_DISCONNECTION_COMPLETE)
        return;
    g_lost_handle = hci_event_disconnection_complete_get_connection_handle(packet);
    g_lost_reason = hci_event_disconnection_complete_get_reason(packet);
}

static void plat_init(int argc, const char** argv) {
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);
    static btstack_packet_callback_registration_t registration = {.callback = on_hci_event};
    hci_add_event_handler(&registration);
}

static void plat_on_init_complete(void) {
    // Keep the stored pairings so a controller paired once reconnects by
    // itself. The console's "f" command forgets them.
    uni_bt_start_scanning_and_autoconnect_unsafe();
    uni_bt_list_keys_unsafe();
    bb_led_start();
#if BB_USB_HOST
    bb_rumble_start();
    bb_pads_start();
#endif
    printf("BB ready: put the controller in pairing mode\n");
    bb_console_start();
}

static uni_error_t plat_on_device_discovered(bd_addr_t addr, const char* name, uint16_t cod, uint8_t rssi) {
    (void)addr;
    ARG_UNUSED(rssi);
    if (((cod & UNI_BT_COD_MINOR_MASK) & UNI_BT_COD_MINOR_KEYBOARD) == UNI_BT_COD_MINOR_KEYBOARD) {
        printf("BB ignoring keyboard %s\n", name ? name : "");
        return UNI_ERROR_IGNORE_DEVICE;
    }
    return UNI_ERROR_SUCCESS;
}

static void plat_on_device_connected(uni_hid_device_t* d) {
    bb_xbox_forget(uni_hid_device_get_idx_for_instance(d));
    printf("BB connected: %s\n", d->name);
}

static void plat_on_device_disconnected(uni_hid_device_t* d) {
    // Without a Bluetooth event first, the controller closed its channels.
    int i = uni_hid_device_get_idx_for_instance(d);
    uint8_t reason = BB_DROP_BY_PAD;
    if (i >= 0 && g_handles[i] != HCI_CON_HANDLE_INVALID && g_handles[i] == g_lost_handle)
        reason = g_lost_reason;
    g_lost_handle = HCI_CON_HANDLE_INVALID;
    if (i >= 0)
        g_handles[i] = HCI_CON_HANDLE_INVALID;
    bool expected = i >= 0 && g_expected[i];
    if (expected)
        g_expected[i] = false;
    printf("BB disconnected: %s (reason 0x%02x, battery %d%%)\n", d->name, reason, bb_battery_percent(d));
    bool was_active = d == active_device();
    remove_ready(d);
#if BB_USB_HOST
    bb_pads_on_disconnected();
    if (was_active && !expected)
        bb_pads_on_drop(reason, bb_battery_percent(d));
#else
    (void)expected;
#endif
    if (!was_active)
        return;
    bb_state_disconnected();  // releases whatever was held
    if (active_device() != NULL)
        printf("BB now using: %s\n", active_device()->name);
    else
        uni_bt_start_scanning_and_autoconnect_unsafe();
}

static uni_error_t plat_on_device_ready(uni_hid_device_t* d) {
    // The touchpad of a DualSense or DualShock 4 shows up as a mouse.
    if (uni_hid_device_is_virtual_device(d))
        return UNI_ERROR_SUCCESS;

    remove_ready(d);
    if (active_device() != NULL) {
        printf("BB replaces: %s\n", active_device()->name);
        bb_state_disconnected();  // releases whatever it held
    }
    g_ready[g_ready_count++] = d;
    int i = uni_hid_device_get_idx_for_instance(d);
    if (i >= 0) {
        g_handles[i] = d->conn.handle;
        g_above_100[i] = false;
        g_expected[i] = false;
    }
    printf("BB controller ready: %s (vid %04x pid %04x)\n", d->name, d->vendor_id, d->product_id);
#if BB_USB_HOST
    bb_pads_on_ready(d);
#endif
    // Scanning shares the radio with the controller's link (Bluepad32's BLE
    // scan is continuous), so stop it while a controller is connected.
    // Paired controllers can still reconnect: that doesn't need scanning.
    uni_bt_stop_scanning_unsafe();
    return UNI_ERROR_SUCCESS;
}

static void plat_on_controller_data(uni_hid_device_t* d, uni_controller_t* ctl) {
    if (d != active_device() || ctl->klass != UNI_CONTROLLER_CLASS_GAMEPAD)
        return;

    const uni_gamepad_t* gp = &ctl->gamepad;
    bb_state_t s = {0};
    s.buttons = map_buttons(gp);
    s.lx = stick8(gp->axis_x);
    s.ly = stick8(gp->axis_y);
    s.rx = stick8(gp->axis_rx);
    s.ry = stick8(gp->axis_ry);
    s.lt = trigger8(gp->brake);
    s.rt = trigger8(gp->throttle);
    bb_state_set(&s);
}

static const uni_property_t* plat_get_property(uni_property_idx_t idx) {
    ARG_UNUSED(idx);
    return NULL;
}

static void plat_on_oob_event(uni_platform_oob_event_t event, void* data) {
    // The system (PS / Xbox / Home) button also arrives as a normal button
    // in the controller data, which is what BlueBridge uses.
    ARG_UNUSED(event);
    ARG_UNUSED(data);
}

struct uni_platform* bb_get_platform(void) {
    static struct uni_platform plat = {
        .name = "BlueBridge",
        .init = plat_init,
        .on_init_complete = plat_on_init_complete,
        .on_device_discovered = plat_on_device_discovered,
        .on_device_connected = plat_on_device_connected,
        .on_device_disconnected = plat_on_device_disconnected,
        .on_device_ready = plat_on_device_ready,
        .on_oob_event = plat_on_oob_event,
        .on_controller_data = plat_on_controller_data,
        .get_property = plat_get_property,
    };
    return &plat;
}

int bb_active_device_index(void) {
    uni_hid_device_t* d = active_device();
    return d ? uni_hid_device_get_idx_for_instance(d) : -1;
}

uni_hid_device_t* bb_ready_device(int i) {
    return i < g_ready_count ? g_ready[g_ready_count - 1 - i] : NULL;
}
