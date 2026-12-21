#include "bb_psp.h"

#include <string.h>

#include <hardware/structs/usb.h>
#include <hardware/watchdog.h>
#include <pico/flash.h>
#include <pico/multicore.h>
#include <pico/time.h>
#include <tusb.h>
#include <host/usbh_pvt.h>

#include "bb_crash.h"
#include "bb_pads.h"
#include "bb_state.h"
#include "bluebridge_protocol.h"

#define PSP_ADDR 1  // the only address TinyUSB gives out (CFG_TUH_DEVICE_MAX 1)

#define SEND_INTERVAL_US (1000000 / BB_SEND_RATE_HZ)
#define ECHO_INTERVAL_US 100000
#define PAD_INTERVAL_US 50000        // paired controllers, when the PSP asks
#define PAD_IDLE_INTERVAL_US 500000  // and without a controller
#define INFO_INTERVAL_US 1000000
#define SEND_STUCK_US 1000000    // a packet not accepted for this long
#define SETUP_STUCK_US 4000000   // connected but not set up for this long
#define WATCHDOG_MS 5000
#define HEARTBEAT_LOST_US 3000000
#define STUCK_US 1500000       // no sign of life from the other core
#define STUCK_RATE_US 1000000  // then count reports for this long

static uint32_t g_stack[1024];
static volatile bool g_core1_ready;
static volatile uint32_t g_heartbeat_us;
static volatile bool g_heartbeat_seen;
static volatile uint32_t g_core1_us;  // core 1 was alive, 0 = not yet

// Written by core 1 only. Core 0 only displays it, so an occasional mix of
// old and new fields doesn't matter.
static volatile bb_psp_status_t g_status;

// Everything below is used by core 1 only.
static uint8_t g_dev;               // USB address of the PSP, 0 = not linked
static uint16_t g_seq;
static bool g_sending;
static bool g_sending_pad;          // it is a pad or info packet, not input
static uint32_t g_queued_us;        // when the last packet was queued
static uint32_t g_sent_at_us;       // the same, for input packets only
static uint32_t g_pad_at_us;        // and for pad and info packets only
static uint32_t g_info_at_us;       // and for info packets only
static bool g_info_sent;            // since the PSP was found
static bool g_want_pads;            // the PSP asks for them
static uint32_t g_sent_buttons;
static bool g_sent_connected;       // the last packet had a controller
static bool g_button_change;        // the packet in flight changes a button
static uint32_t g_button_report_us; // when the controller reported it
static bool g_receiving;
static bool g_echo_waiting;
static uint16_t g_echo_seq;
static uint32_t g_echo_at_us;
static bool g_have_mode;            // the PSP has reported its mode
static uint32_t g_setup_ok_us;

static bb_input_packet g_tx __attribute__((aligned(4)));
static bb_pad_packet g_tx_pad __attribute__((aligned(4)));
static bb_info_packet g_tx_info __attribute__((aligned(4)));
static uint8_t g_rx[64] __attribute__((aligned(4)));

// ---- TinyUSB class driver for the BlueBridge interface ---------------------

static void unlink_psp(void) {
    g_dev = 0;
    g_sending = false;
    g_receiving = false;
    g_echo_waiting = false;
    g_have_mode = false;
    g_want_pads = false;
    g_info_sent = false;
    g_status.linked = false;
}

static bool drv_init(void) {
    unlink_psp();
    return true;
}

static bool drv_deinit(void) {
    unlink_psp();
    return true;
}

static bool drv_open(uint8_t rhport, uint8_t dev, tusb_desc_interface_t const* itf, uint16_t max_len) {
    (void)rhport;
    uint16_t vid, pid;
    // In USB mode the PSP has the same vendor ID but is a memory stick.
    if (!tuh_vid_pid_get(dev, &vid, &pid) || vid != BB_USB_VID || pid != BB_USB_PID)
        return false;
    if (itf->bInterfaceNumber != BB_USB_INTERFACE || itf->bInterfaceClass != TUSB_CLASS_VENDOR_SPECIFIC)
        return false;

    bool have_in = false, have_out = false;
    uint8_t const* p = (uint8_t const*)itf;
    uint8_t const* end = p + max_len;
    for (p = tu_desc_next(p); p < end && tu_desc_len(p) != 0; p = tu_desc_next(p)) {
        if (tu_desc_type(p) != TUSB_DESC_ENDPOINT)
            continue;
        tusb_desc_endpoint_t const* ep = (tusb_desc_endpoint_t const*)p;
        if (ep->bEndpointAddress != BB_EP_IN && ep->bEndpointAddress != BB_EP_OUT)
            continue;
        if (!tuh_edpt_open(dev, ep))
            return false;
        if (ep->bEndpointAddress == BB_EP_IN)
            have_in = true;
        else
            have_out = true;
    }
    return have_in && have_out;
}

static bool drv_set_config(uint8_t dev, uint8_t itf_num) {
    g_dev = dev;
    g_seq = 0;  // tells the plugin that the sender (re)started
    g_sending = false;
    g_receiving = false;
    g_echo_waiting = false;
    g_sent_connected = false;
    g_sent_buttons = 0;
    g_sent_at_us = g_echo_at_us = time_us_32() - ECHO_INTERVAL_US;
    g_status.links++;
    g_status.linked = true;
    usbh_driver_set_config_complete(dev, itf_num);
    return true;
}

static bool drv_xfer_cb(uint8_t dev, uint8_t ep_addr, xfer_result_t result, uint32_t len) {
    if (dev != g_dev)
        return true;
    uint32_t now = time_us_32();

    if (ep_addr == BB_EP_OUT) {
        g_sending = false;
        if (result != XFER_RESULT_SUCCESS || g_sending_pad)
            return true;
        g_status.sent++;
        if (g_button_change) {
            uint32_t us = now - g_button_report_us;
            g_status.button_us = us;
            if (us > g_status.button_max_us)
                g_status.button_max_us = us;
        }
    } else if (ep_addr == BB_EP_IN) {
        g_receiving = false;
        bb_status_packet r;
        if (result != XFER_RESULT_SUCCESS || len != sizeof(r))
            return true;
        memcpy(&r, g_rx, sizeof(r));
        if (r.magic == BB_MAGIC_COMMAND && r.version == BB_PROTOCOL_VERSION) {
            bb_command_packet c;
            memcpy(&c, g_rx, sizeof(c));
            bb_pads_command(&c);
            return true;
        }
        if (r.magic != BB_MAGIC || r.version != BB_PROTOCOL_VERSION)
            return true;
        g_want_pads = (r.mode & BB_MODE_WANT_PADS) != 0;
        g_status.psp_lost = r.lost;
        g_status.psp_invalid = r.invalid;
        // The first reply after linking only tells the mode the game starts in.
        bool analog = (r.mode & BB_MODE_PS1_ANALOG) != 0;
        bool switched = g_have_mode && analog != g_status.analog;
        g_have_mode = true;
        g_status.analog = analog;
        if (switched)
            g_status.analog_switches++;
        if (g_echo_waiting && r.echo_seq == g_echo_seq) {
            g_echo_waiting = false;
            g_status.echo_us = now - g_echo_at_us;
        }
    }
    return true;
}

static void drv_close(uint8_t dev) {
    if (dev == g_dev)
        unlink_psp();
}

static usbh_class_driver_t const g_driver = {
    .name = "BlueBridge",
    .init = drv_init,
    .deinit = drv_deinit,
    .open = drv_open,
    .set_config = drv_set_config,
    .xfer_cb = drv_xfer_cb,
    .close = drv_close,
};

usbh_class_driver_t const* usbh_app_driver_get_cb(uint8_t* driver_count) {
    *driver_count = 1;
    return &g_driver;
}

// ---- USB bus ----------------------------------------------------------------

// TinyUSB doesn't reset the bus on the RP2040. Without a reset, a PSP that
// was already set up (the Pico restarted, or the USB host did) keeps its old
// address and never answers. The linker redirects TinyUSB's calls here
// (--wrap in CMakeLists.txt); it waits 50 ms between the two.
//
// The reset can look like the PSP being unplugged, which would start the
// setup again and so reset the bus again, so that event is off meanwhile.
void __wrap_hcd_port_reset(uint8_t rhport) {
    (void)rhport;
    hw_clear_bits(&usb_hw->inte, USB_INTE_HOST_CONN_DIS_BITS);
    hw_set_bits(&usb_hw->sie_ctrl, USB_SIE_CTRL_RESET_BUS_BITS);
}

void __wrap_hcd_port_reset_end(uint8_t rhport) {
    (void)rhport;
    hw_clear_bits(&usb_hw->sie_status, USB_SIE_STATUS_SPEED_BITS);
    hw_set_bits(&usb_hw->inte, USB_INTE_HOST_CONN_DIS_BITS);
}

static void host_start(void) {
    tuh_init(0);
    // TinyUSB halts the whole Pico on these two. Neither is worth that: a
    // lost packet is replaced 4 ms later, and a stuck link is restarted.
    hw_clear_bits(&usb_hw->inte, USB_INTE_ERROR_DATA_SEQ_BITS | USB_INTE_HOST_RESUME_BITS);
    g_setup_ok_us = time_us_32();
}

static void host_restart(void) {
    tuh_deinit(0);
    host_start();
    g_status.restarts++;
}

// TinyUSB waits forever if the device stops answering, and can't cancel a
// transfer on the RP2040. Starting over is the only way out.
static void check_stuck(void) {
    uint32_t now = time_us_32();
    bool device = (usb_hw->sie_status & USB_SIE_STATUS_SPEED_BITS) != 0;
    g_status.device = device;

    // A device that isn't BlueBridge (the PSP in USB mode) counts as set up.
    if (!device || tuh_mounted(PSP_ADDR))
        g_setup_ok_us = now;

    if (now - g_setup_ok_us > SETUP_STUCK_US || (g_sending && now - g_queued_us > SEND_STUCK_US))
        host_restart();
}

// ---- Sending ----------------------------------------------------------------

static void queue_reply(void) {
    if (!g_receiving)
        g_receiving = usbh_edpt_xfer(g_dev, BB_EP_IN, g_rx, sizeof(g_rx));
}

// The paired controllers, one at a time, and now and then the Pico itself.
// Also sent without a controller, so that the PSP always has something to
// reply to.
static void send_pad(void) {
    if (g_dev == 0 || g_sending)
        return;
    uint32_t now = time_us_32();
    uint32_t since = now - g_pad_at_us;
    if (g_info_sent && (since < PAD_INTERVAL_US ||
                        (!g_want_pads && (g_sent_connected || since < PAD_IDLE_INTERVAL_US))))
        return;

    bool info = !g_info_sent || now - g_info_at_us >= INFO_INTERVAL_US;
    uint8_t* data = info ? (uint8_t*)&g_tx_info : (uint8_t*)&g_tx_pad;
    uint16_t size = info ? sizeof(g_tx_info) : sizeof(g_tx_pad);
    if (info) {
        g_tx_info.magic = BB_MAGIC_INFO;
        g_tx_info.version = BB_PROTOCOL_VERSION;
        bb_crash_fill(&g_tx_info);
        bb_pads_fill_drop(&g_tx_info);
    } else {
        bb_pads_next_packet(&g_tx_pad);
    }
    queue_reply();
    if (!usbh_edpt_xfer(g_dev, BB_EP_OUT, data, size))
        return;
    if (info) {
        g_info_sent = true;
        g_info_at_us = now;
    }
    g_sending = true;
    g_sending_pad = true;
    g_queued_us = g_pad_at_us = now;
}

static void send_input(void) {
    if (g_dev == 0 || g_sending)
        return;

    bb_state_t s;
    bb_state_get(&s);
    // Without a controller nothing is sent, so the PSP uses its own buttons.
    // One last packet (neutral) releases whatever was held.
    if (!s.connected && !g_sent_connected)
        return;

    uint32_t now = time_us_32();
    bool button_change = s.buttons != g_sent_buttons;
    // Button changes go out at once, everything else at the fixed rate.
    if (!button_change && s.connected == g_sent_connected && now - g_sent_at_us < SEND_INTERVAL_US)
        return;

    memset(&g_tx, 0, sizeof(g_tx));
    g_tx.magic = BB_MAGIC;
    g_tx.version = BB_PROTOCOL_VERSION;
    g_tx.seq = g_seq;
    g_tx.buttons = s.buttons;
    g_tx.lx = s.lx;
    g_tx.ly = s.ly;
    g_tx.rx = s.rx;
    g_tx.ry = s.ry;
    g_tx.lt = s.lt;
    g_tx.rt = s.rt;

    // Ask for a reply 10 times a second, to measure the round trip and to
    // notice mode changes. The plugin may skip a reply; the pending receive
    // then takes the next one.
    bool echo = now - g_echo_at_us >= ECHO_INTERVAL_US;
    if (echo) {
        queue_reply();
        g_tx.flags = BB_FLAG_ECHO;
        g_echo_seq = g_seq;
        g_echo_at_us = now;
        g_echo_waiting = true;
    }

    if (!usbh_edpt_xfer(g_dev, BB_EP_OUT, (uint8_t*)&g_tx, sizeof(g_tx)))
        return;
    g_sending = true;
    g_sending_pad = false;
    g_seq++;
    g_queued_us = g_sent_at_us = now;
    g_sent_buttons = s.buttons;
    g_sent_connected = s.connected;
    g_button_change = button_change && s.connected;
    g_button_report_us = s.buttons_us;
}

// ---- Core 1 -----------------------------------------------------------------

// Notes where core 0 is when it stops, before the watchdog restarts the Pico.
static void check_core0(void) {
    static enum { ALIVE, COUNTING, NOTED } state;
    static uint32_t start_us, start_reports;
    if (!g_heartbeat_seen)
        return;
    int32_t age = (int32_t)(time_us_32() - g_heartbeat_us);
    if (age < STUCK_US) {
        if (state == NOTED)
            bb_crash_other_ok();
        state = ALIVE;
        return;
    }
    if (state == NOTED)
        return;
    bb_state_t s;
    bb_state_get(&s);
    uint32_t now = time_us_32();
    if (state == ALIVE) {
        state = COUNTING;
        start_us = now;
        start_reports = s.reports;
    } else if (now - start_us >= STUCK_RATE_US) {
        state = NOTED;
        bb_crash_other_stuck(s.reports - start_reports);
    }
}

static void core1_main(void) {
    flash_safe_execute_core_init();
    bb_crash_watch();
    g_core1_ready = true;
    host_start();

    bool watchdog = false;
    for (;;) {
        tuh_task();
        send_input();
        send_pad();  // only when no input is due
        check_stuck();
        check_core0();
        g_core1_us = time_us_32() | 1;

        if (g_heartbeat_seen && !watchdog) {
            watchdog_enable(WATCHDOG_MS, true);
            watchdog = true;
        }
        if (watchdog && time_us_32() - g_heartbeat_us < HEARTBEAT_LOST_US)
            watchdog_update();

        busy_wait_us_32(20);  // leaves the shared state lock free for core 0
    }
}

void bb_psp_start(void) {
    bb_crash_watch();
    multicore_launch_core1_with_stack(core1_main, g_stack, sizeof(g_stack));
    while (!g_core1_ready)
        tight_loop_contents();
}

void bb_psp_heartbeat(void) {
    g_heartbeat_us = time_us_32();
    g_heartbeat_seen = true;

    static bool noted;
    uint32_t seen = g_core1_us;
    bool stuck = seen != 0 && (int32_t)(time_us_32() - seen) > STUCK_US;
    if (stuck && !noted)
        bb_crash_other_stuck(0);
    else if (!stuck && noted)
        bb_crash_other_ok();
    noted = stuck;
}

void bb_psp_get_status(bb_psp_status_t* out) {
    *out = g_status;
}
