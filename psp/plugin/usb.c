/*
 * BlueBridge USB device driver.
 *
 * Presents one vendor-specific interface with a bulk OUT endpoint (input
 * packets from the Pico or the PC) and a bulk IN endpoint (status replies).
 * Based on the USB driver in PSPLink's usbhostfs:
 *   Copyright (c) 2005-2007 James F
 *   Copyright (c) 2005/2006 Julian T
 *   Copyright (c) 2006 Rasmus B
 *   Copyright (c) 2005 John Kelley
 *   Copyright (c) 2010-2020 pspdev
 *   All rights reserved. BSD licence: see licenses/psplink.txt.
 *
 * Threading: the USB callbacks only set event flags. One thread queues the
 * transfers and parses the packets. The status is read by other threads, so
 * every access to it is done with interrupts disabled.
 */
#include <pspkernel.h>
#include <pspkerror.h>
#include <pspsdk.h>
#include <pspusb.h>
#include <pspusbbus.h>
#include <string.h>

#include "cfw.h"
#include "bb_internal.h"

#define EV_ATTACH 0x01
#define EV_DETACH 0x02
#define EV_RECV   0x04
#define EV_SEND   0x08
#define EV_QUIT   0x10
#define EV_YIELD   0x20   /* someone else starts the USB bus: release it */
#define EV_RECLAIM 0x40   /* they stopped it again: take it back */
#define EV_ALL    0x7F

/* How long to wait before retrying a receive that could not be queued. */
#define RETRY_US  10000
/* How long after bbGetControllers the Pico is asked for the list. */
#define PADS_WANTED_US 1000000

/* ---- Descriptors -------------------------------------------------------- */

static struct DeviceDescriptor devdesc_hi = {
    .bLength = 18, .bDescriptorType = 0x01, .bcdUSB = 0x200,
    .bDeviceClass = 0, .bDeviceSubClass = 0, .bDeviceProtocol = 0,
    .bMaxPacketSize = 64,
    .idVendor = 0, .idProduct = 0,   /* filled in by the PSP */
    .bcdDevice = 0x100,
    .iManufacturer = 0, .iProduct = 0, .iSerialNumber = 0,
    .bNumConfigurations = 1,
};

static struct ConfigDescriptor confdesc_hi = {
    .bLength = 9, .bDescriptorType = 2, .wTotalLength = 9 + 9 + 2 * 7,
    .bNumInterfaces = 1, .bConfigurationValue = 1, .iConfiguration = 0,
    .bmAttributes = 0xC0, .bMaxPower = 0,
};

static struct InterfaceDescriptor interdesc_hi = {
    .bLength = 9, .bDescriptorType = 4, .bInterfaceNumber = BB_USB_INTERFACE,
    .bAlternateSetting = 0, .bNumEndpoints = 2,
    .bInterfaceClass = 0xFF, .bInterfaceSubClass = 0x01,
    .bInterfaceProtocol = 0xFF, .iInterface = 1,
};

static struct EndpointDescriptor endpdesc_hi[2] = {
    { .bLength = 7, .bDescriptorType = 5, .bEndpointAddress = BB_EP_IN,
      .bmAttributes = 2, .wMaxPacketSize = 512, .bInterval = 0 },
    { .bLength = 7, .bDescriptorType = 5, .bEndpointAddress = BB_EP_OUT,
      .bmAttributes = 2, .wMaxPacketSize = 512, .bInterval = 0 },
};

static struct DeviceDescriptor devdesc_full = {
    .bLength = 18, .bDescriptorType = 0x01, .bcdUSB = 0x200,
    .bDeviceClass = 0, .bDeviceSubClass = 0, .bDeviceProtocol = 0,
    .bMaxPacketSize = 64,
    .idVendor = 0, .idProduct = 0,
    .bcdDevice = 0x100,
    .iManufacturer = 0, .iProduct = 0, .iSerialNumber = 0,
    .bNumConfigurations = 1,
};

static struct ConfigDescriptor confdesc_full = {
    .bLength = 9, .bDescriptorType = 2, .wTotalLength = 9 + 9 + 2 * 7,
    .bNumInterfaces = 1, .bConfigurationValue = 1, .iConfiguration = 0,
    .bmAttributes = 0xC0, .bMaxPower = 0,
};

static struct InterfaceDescriptor interdesc_full = {
    .bLength = 9, .bDescriptorType = 4, .bInterfaceNumber = BB_USB_INTERFACE,
    .bAlternateSetting = 0, .bNumEndpoints = 2,
    .bInterfaceClass = 0xFF, .bInterfaceSubClass = 0x01,
    .bInterfaceProtocol = 0xFF, .iInterface = 1,
};

static struct EndpointDescriptor endpdesc_full[2] = {
    { .bLength = 7, .bDescriptorType = 5, .bEndpointAddress = BB_EP_IN,
      .bmAttributes = 2, .wMaxPacketSize = 64, .bInterval = 0 },
    { .bLength = 7, .bDescriptorType = 5, .bEndpointAddress = BB_EP_OUT,
      .bmAttributes = 2, .wMaxPacketSize = 64, .bInterval = 0 },
};

/* Default string descriptor ("<>"), as in usbhostfs. */
static unsigned char strp[] = { 0x8, 0x3, '<', 0, '>', 0, 0, 0 };

/* endp[0] is the control endpoint, endp[1] is EP1 IN, endp[2] is EP2 OUT. */
static struct UsbEndpoint g_endp[3] = {
    { 0, 0, 0 }, { 1, 0, 0 }, { 2, 0, 0 },
};
#define ENDP_IN  (&g_endp[1])
#define ENDP_OUT (&g_endp[2])

static struct UsbInterface g_intp = { 0xFFFFFFFF, 0, 1 };

/* Padded copies of the descriptors, in the layout the bus driver expects. */
static struct UsbData g_usbdata[2];

/* ---- State -------------------------------------------------------------- */

static SceUID g_event = -1;
static SceUID g_thid = -1;

static BBStatus g_status;          /* guarded by disabling interrupts */
static u32 g_buttons;              /* the last packet's, mapped */
static u32 g_last_rx_time;         /* sceKernelGetSystemTimeLow() */
static int g_have_seq;
static uint16_t g_last_seq;

/* Paired controllers, guarded by disabling interrupts. */
static BBController g_pads[BB_MAX_PADS];   /* the complete list */
static int g_pad_count;
static int g_pads_known;
static BBController g_new_pads[BB_MAX_PADS];  /* the list being received */
static u32 g_new_have;                     /* which entries it has */
static uint8_t g_new_id, g_new_count;
static uint8_t g_done_id;                  /* last command the Pico did */
static bb_command_packet g_command;        /* id 0 = none to send */
static int g_pads_wanted;
static bb_info_packet g_info;              /* the Pico's, magic 0 = none */
static u32 g_pads_wanted_time;

/* Owned by the USB thread. */
static int g_attached;
static int g_recv_pending;
static int g_send_pending;
static struct UsbdDeviceReq g_recv_req;
static struct UsbdDeviceReq g_send_req;
static int g_recv_tag;             /* tag of the queued receive */
static int g_send_tag;
static volatile int g_recv_done_tag;  /* written by the completion callback */
static volatile int g_send_done_tag;

static unsigned char g_rx_buf[512] __attribute__((aligned(64)));
static unsigned char g_tx_buf[64] __attribute__((aligned(64)));

static void set_error(int err)
{
    unsigned int intr = pspSdkDisableInterrupts();
    g_status.error = err;
    pspSdkEnableInterrupts(intr);
}

static void set_stage(int stage)
{
    unsigned int intr = pspSdkDisableInterrupts();
    g_status.stage = stage;
    pspSdkEnableInterrupts(intr);
}

/* ---- Bus driver callbacks (may run in interrupt context) ---------------- */

static int usb_request(int arg1, int arg2, struct DeviceRequest *req)
{
    return 0;
}

static int usb_func28(int arg1, int arg2, int arg3)
{
    return 0;
}

static int usb_attach(int speed, void *arg2, void *arg3)
{
    sceKernelSetEventFlag(g_event, EV_ATTACH);
    return 0;
}

static int usb_detach(int arg1, int arg2, int arg3)
{
    sceKernelSetEventFlag(g_event, EV_DETACH);
    return 0;
}

static int recv_done(struct UsbdDeviceReq *req, int arg2, int arg3)
{
    g_recv_done_tag = (int)req->arg;
    sceKernelSetEventFlag(g_event, EV_RECV);
    return 0;
}

static int send_done(struct UsbdDeviceReq *req, int arg2, int arg3)
{
    g_send_done_tag = (int)req->arg;
    sceKernelSetEventFlag(g_event, EV_SEND);
    return 0;
}

static void fill_usbdata(struct UsbData *d, struct DeviceDescriptor *dev,
                         struct ConfigDescriptor *conf,
                         struct InterfaceDescriptor *inter,
                         struct EndpointDescriptor *endp)
{
    memset(d, 0, sizeof(*d));
    memcpy(d->devdesc, dev, sizeof(*dev));
    d->config.pconfdesc = &d->confdesc;
    d->config.pinterfaces = &d->interfaces;
    d->config.pinterdesc = &d->interdesc;
    d->config.pendp = d->endp;
    memcpy(d->confdesc.desc, conf, sizeof(*conf));
    d->confdesc.pinterfaces = &d->interfaces;
    d->interfaces.pinterdesc[0] = &d->interdesc;
    d->interfaces.intcount = 1;
    memcpy(d->interdesc.desc, inter, sizeof(*inter));
    d->interdesc.pendp = d->endp;
    memcpy(d->endp[0].desc, &endp[0], sizeof(endp[0]));
    memcpy(d->endp[1].desc, &endp[1], sizeof(endp[1]));
}

static struct UsbDriver g_driver;

static int usb_start_func(int size, void *args)
{
    fill_usbdata(&g_usbdata[0], &devdesc_hi, &confdesc_hi, &interdesc_hi,
                 endpdesc_hi);
    fill_usbdata(&g_usbdata[1], &devdesc_full, &confdesc_full,
                 &interdesc_full, endpdesc_full);
    g_driver.devp_hi = g_usbdata[0].devdesc;
    g_driver.confp_hi = &g_usbdata[0].config;
    g_driver.devp = g_usbdata[1].devdesc;
    g_driver.confp = &g_usbdata[1].config;
    return 0;
}

static int usb_stop_func(int size, void *args)
{
    return 0;
}

static struct UsbDriver g_driver = {
    BB_USB_DRIVER_NAME,
    3,                  /* endpoints, including the control endpoint */
    g_endp,
    &g_intp,
    NULL, NULL, NULL, NULL,
    (struct StringDescriptor *)strp,
    usb_request, usb_func28, usb_attach, usb_detach,
    0,
    usb_start_func,
    usb_stop_func,
    NULL,
};

/* ---- Transfers (USB thread only) ---------------------------------------- */

static void queue_recv(void)
{
    int ret;

    sceKernelDcacheInvalidateRange(g_rx_buf, sizeof(g_rx_buf));
    memset(&g_recv_req, 0, sizeof(g_recv_req));
    g_recv_req.endp = ENDP_OUT;
    g_recv_req.data = g_rx_buf;
    g_recv_req.size = sizeof(g_rx_buf);
    g_recv_req.func = recv_done;
    g_recv_req.arg = (void *)++g_recv_tag;
    ret = sceUsbbdReqRecv(&g_recv_req);
    if (ret < 0)
        set_error(ret);
    else
        g_recv_pending = 1;
}

/* With interrupts disabled. */
static void fill_status(bb_status_packet *p, uint16_t seq)
{
    p->magic = BB_MAGIC;
    p->version = BB_PROTOCOL_VERSION;
    p->echo_seq = seq;
    p->received = g_status.received;
    p->lost = g_status.lost;
    p->invalid = g_status.invalid > 0xFFFF ? 0xFFFF : g_status.invalid;
    p->mode = bb_pops_analog() ? BB_MODE_PS1_ANALOG : 0;
    if (g_pads_wanted &&
        sceKernelGetSystemTimeLow() - g_pads_wanted_time < PADS_WANTED_US)
        p->mode |= BB_MODE_WANT_PADS;
    else
        g_pads_wanted = 0;
    p->reserved = 0;
}

static void queue_echo(uint16_t seq)
{
    unsigned int intr;
    int ret;

    intr = pspSdkDisableInterrupts();
    if (g_command.id)
        memcpy(g_tx_buf, &g_command, sizeof(g_command));
    else
        fill_status((bb_status_packet *)g_tx_buf, seq);
    pspSdkEnableInterrupts(intr);

    sceKernelDcacheWritebackRange(g_tx_buf, sizeof(g_tx_buf));
    memset(&g_send_req, 0, sizeof(g_send_req));
    g_send_req.endp = ENDP_IN;
    g_send_req.data = g_tx_buf;
    g_send_req.size = sizeof(bb_status_packet);
    g_send_req.func = send_done;
    g_send_req.arg = (void *)++g_send_tag;
    ret = sceUsbbdReqSend(&g_send_req);
    if (ret < 0)
        set_error(ret);
    else
        g_send_pending = 1;
}

#define SWITCH_BUTTONS (BB_BTN_L3 | BB_BTN_R3)

#define SLEEP_BUTTONS (BB_BTN_SELECT | BB_BTN_START)
#define SLEEP_HOLD_US 2000000
#define TURN_OFF_US 1500000         /* for turning the controller off */

static u32 g_last_tick_time;
static int g_sleep_wanted;
static u32 g_sleep_time;            /* when it was asked for */
/* In standby (standby.c): what must happen before something wakes the PSP. */
static int g_pad_gone;              /* the controller's input has stopped */
static int g_pad_released;          /* or it has no button pressed */
static int g_own_released;          /* the PSP's own buttons */
static int g_wake;                  /* input that wakes the PSP */
static int g_ignore_buttons;        /* until all are released */
static int g_resume_count;

/* Select + Start held for 2 seconds, and nothing else: L + R + Select + Start
 * resets some games. As pressed, whatever they are mapped to. */
static void check_sleep(u32 buttons, u32 now, u32 last)
{
    static u32 since;
    static int was_held, done;
    unsigned int intr;

    if (buttons != SLEEP_BUTTONS) {
        was_held = done = 0;    /* must be let go before the next time */
        return;
    }
    if (!was_held || now - last >= BB_TIMEOUT_US)
        since = now;
    was_held = 1;
    if (done || now - since < SLEEP_HOLD_US)
        return;
    done = 1;
    if (bb_config_standby() != BB_STANDBY_OFF && !bb_standby_on()) {
        g_sleep_wanted = 1;
        g_sleep_time = now;
        /* First have the Pico turn the controller off. This goes out as the
         * next reply. */
        intr = pspSdkDisableInterrupts();
        memset(&g_command, 0, sizeof(g_command));
        g_command.magic = BB_MAGIC_COMMAND;
        g_command.version = BB_PROTOCOL_VERSION;
        g_command.command = BB_CMD_TURN_OFF;
        g_command.id = g_done_id == 0xFF ? 1 : g_done_id + 1;
        pspSdkEnableInterrupts(intr);
    }
}

/* 1 once the controller is off: its input has stopped, or the Pico says so.
 * Older Pico firmware can't do it, so don't wait forever. */
static int ready_to_sleep(void)
{
    u32 now = sceKernelGetSystemTimeLow();

    return g_command.id == 0 || now - g_last_rx_time >= 200000 ||
           now - g_sleep_time >= TURN_OFF_US;
}

static int stick_moved(const bb_input_packet *p)
{
    return p->lx < 96 || p->lx > 160 || p->ly < 96 || p->ly > 160 ||
           p->rx < 96 || p->rx > 160 || p->ry < 96 || p->ry > 160;
}

/* One entry of the Pico's list of paired controllers. The list is only
 * used once it is complete. */
static void handle_pad(const bb_pad_packet *p)
{
    unsigned int intr = pspSdkDisableInterrupts();
    uint8_t count = p->count > BB_MAX_PADS ? BB_MAX_PADS : p->count;

    if (p->list_id != g_new_id || count != g_new_count) {
        g_new_id = p->list_id;
        g_new_count = count;
        g_new_have = 0;
    }
    if (p->index < count) {
        BBController *c = &g_new_pads[p->index];
        memcpy(c->addr, p->addr, sizeof(c->addr));
        c->type = p->type;
        c->flags = p->flags;
        c->battery = p->battery;
        memcpy(c->name, p->name, sizeof(c->name));
        c->name[sizeof(c->name) - 1] = 0;
        g_new_have |= 1u << p->index;
    }
    if (g_new_have == (1u << count) - 1) {
        memcpy(g_pads, g_new_pads, count * sizeof(g_pads[0]));
        g_pad_count = count;
        g_pads_known = 1;
    }
    g_done_id = p->done_id;
    if (g_command.id == g_done_id)
        g_command.id = 0;
    pspSdkEnableInterrupts(intr);
}

static void handle_info(const bb_info_packet *p)
{
    unsigned int intr = pspSdkDisableInterrupts();
    int first = g_info.magic == 0;
    int dropped = p->drops != 0 && (first || p->drops != g_info.drops);

    g_info = *p;
    g_info.text[sizeof(g_info.text) - 1] = 0;
    pspSdkEnableInterrupts(intr);
    if (first)
        bb_log("Pico: on for %lu s, restarts %d, reason %d %08lX %s",
               (unsigned long)g_info.uptime_s, g_info.restarts, g_info.reason,
               (unsigned long)g_info.pc, g_info.text);
    if (dropped)
        bb_log("Controller disconnected %lu s ago: reason %02X, battery %d%%, "
               "%d times", (unsigned long)g_info.drop_age_s,
               g_info.drop_reason, g_info.drop_battery, g_info.drops);
}

static void handle_recv(void)
{
    bb_input_packet pkt;
    bb_pad_packet *pad = (bb_pad_packet *)g_rx_buf;
    bb_info_packet *info = (bb_info_packet *)g_rx_buf;
    unsigned int intr;
    int ret = g_recv_req.retcode;
    int size = g_recv_req.recvsize;
    u32 buttons, last_time;

    if (ret != 0) {
        if (ret != -3)          /* -3: cancelled by a detach */
            set_error(ret);
        return;
    }

    sceKernelDcacheInvalidateRange(g_rx_buf, 64);
    if (size == sizeof(*pad) && pad->magic == BB_MAGIC_PAD &&
        pad->version == BB_PROTOCOL_VERSION) {
        handle_pad(pad);
        if (!g_send_pending)
            queue_echo(g_last_seq);
        return;
    }
    if (size == sizeof(*info) && info->magic == BB_MAGIC_INFO &&
        info->version == BB_PROTOCOL_VERSION) {
        handle_info(info);
        if (!g_send_pending)
            queue_echo(g_last_seq);
        return;
    }
    memcpy(&pkt, g_rx_buf, sizeof(pkt));

    intr = pspSdkDisableInterrupts();
    if (size != BB_PACKET_SIZE || pkt.magic != BB_MAGIC ||
        pkt.version != BB_PROTOCOL_VERSION) {
        g_status.invalid++;
        pspSdkEnableInterrupts(intr);
        return;
    }
    /* seq 0 means the sender (re)started, so it is not a gap. A gap of
     * 0x8000 or more is treated as a restart too. */
    if (g_have_seq && pkt.seq != 0) {
        uint16_t gap = (uint16_t)(pkt.seq - (uint16_t)(g_last_seq + 1));
        if (gap < 0x8000)
            g_status.lost += gap;
    }
    g_have_seq = 1;
    g_last_seq = pkt.seq;
    g_status.received++;
    g_status.last = pkt;
    buttons = pkt.buttons;
    /* Holding both switches the mode of a PS1 game: the game shouldn't see
     * them pressed too. */
    if (bb_pops_active() && (buttons & SWITCH_BUTTONS) == SWITCH_BUTTONS)
        buttons &= ~SWITCH_BUTTONS;
    /* What was pressed to enter or leave standby isn't for the game. */
    if (buttons == 0 && !bb_standby_on())
        g_ignore_buttons = 0;
    if (g_ignore_buttons)
        buttons = 0;
    g_buttons = bb_config_map(buttons);
    last_time = g_last_rx_time;
    g_last_rx_time = sceKernelGetSystemTimeLow();
    pspSdkEnableInterrupts(intr);
    check_sleep(pkt.buttons, g_last_rx_time, last_time);
    if (bb_standby_on()) {
        if (g_pad_gone || (g_pad_released && pkt.buttons != 0))
            g_wake = 1;
        if (pkt.buttons == 0)
            g_pad_released = 1;
    }

    buttons = pkt.buttons;
    pkt.buttons = g_buttons;
    bb_ctrl_update_system_buttons(&pkt);

    /* Input from the pad isn't seen by the PSP's idle timer, so report
     * activity while the pad is being used (at most twice a second). */
    if (buttons != 0 || stick_moved(&pkt)) {
        if (g_last_rx_time - g_last_tick_time >= 500000) {
            g_last_tick_time = g_last_rx_time;
            bb_ctrl_power_tick();
        }
    }

    /* Only one reply is in flight at a time; if one is still pending the
     * host just gets no reply for this packet. */
    if ((pkt.flags & BB_FLAG_ECHO) && !g_send_pending)
        queue_echo(pkt.seq);
}

static void set_attached(int attached)
{
    unsigned int intr = pspSdkDisableInterrupts();
    g_status.attached = attached;
    if (attached)
        g_status.attaches++;
    g_pads_known = 0;       /* it may be another Pico, or a PC */
    g_new_have = 0;
    g_new_count = BB_NO_PAD;
    g_command.id = 0;
    g_info.magic = 0;
    g_have_seq = 0;
    pspSdkEnableInterrupts(intr);
}

static void cancel_transfers(void)
{
    if (g_recv_pending)
        sceUsbbdReqCancelAll(ENDP_OUT);
    if (g_send_pending)
        sceUsbbdReqCancelAll(ENDP_IN);
    g_recv_pending = 0;
    g_send_pending = 0;
}

/* ---- Sharing the USB port ------------------------------------------------
 *
 * The USB bus can carry one active device driver at a time. Starting the
 * bus itself doesn't conflict (ARK-4's USB charging and the XMB start it
 * about a second after boot without starting any driver), so:
 *
 *   - someone else starts the bus while it runs: report success, share it;
 *   - someone else stops the bus while BlueBridge still uses it: report
 *     success and keep it running;
 *   - someone else starts a USB driver (the XMB's USB Connection mode, a
 *     game's camera or GPS): BlueBridge first deactivates and stops its own
 *     driver ("yields"), and starts it again once all such drivers are
 *     stopped ("reclaims").
 *
 * sceUsbStart, sceUsbStop (and, for the log only, sceUsbActivate and
 * sceUsbDeactivate) are hooked for this (hook.c). BlueBridge's own calls go
 * to the originals. */

#define NID_USB_START 0xAE5DE6AF
#define NID_USB_STOP  0xC2464FA0

typedef int (*usb_start_t)(const char *name, int size, void *args);
typedef int (*usb_stop_t)(const char *name, int size, void *args);

static usb_start_t g_usb_start = sceUsbStart;   /* original once hooked */
static usb_stop_t g_usb_stop = sceUsbStop;
static SceUID g_yield_event = -1;   /* bit 1: our driver has been stopped */

static volatile int g_bus_running;  /* the bus is started */
static volatile int g_bus_ours;     /* BlueBridge uses the bus */
static volatile int g_bus_other;    /* someone else started the bus */
static volatile int g_usb_up;       /* our driver is started and active */
static volatile int g_yielded;      /* our driver stopped for someone else */
/* Other USB drivers running. One of them may share the memory stick with a
 * PC (USB mode), so the log isn't written while this isn't 0. */
static volatile int g_other_drivers;

static int start_bus(void)
{
    int ret;

    if (g_bus_running) {
        g_bus_ours = 1;
        return 0;
    }
    ret = g_usb_start(PSP_USBBUS_DRIVERNAME, 0, 0);
    if (ret < 0) {
        set_error(ret);
        bb_log("bus start failed %08X", ret);
        return ret;
    }
    g_bus_running = 1;
    g_bus_ours = 1;
    return 0;
}

static void release_bus(void)
{
    g_bus_ours = 0;
    if (g_bus_running && !g_bus_other) {
        g_usb_stop(PSP_USBBUS_DRIVERNAME, 0, 0);
        g_bus_running = 0;
    }
}

static int driver_up(void)
{
    int ret;

    ret = g_usb_start(BB_USB_DRIVER_NAME, 0, 0);
    if (ret < 0) {
        set_error(ret);
        bb_log("driver start failed %08X", ret);
        return ret;
    }
    set_stage(BB_STAGE_DRIVER_STARTED);

    ret = sceUsbActivate(BB_USB_PID);
    if (ret < 0) {
        set_error(ret);
        bb_log("activate failed %08X", ret);
        g_usb_stop(BB_USB_DRIVER_NAME, 0, 0);
        set_stage(BB_STAGE_BUS_STARTED);
        return ret;
    }
    set_stage(BB_STAGE_ACTIVATED);
    set_error(0);
    g_usb_up = 1;
    bb_log("driver up");
    return 0;
}

static void driver_down(void)
{
    cancel_transfers();
    if (g_attached) {
        g_attached = 0;
        set_attached(0);
    }
    bb_ctrl_update_system_buttons(NULL);

    if (g_status.stage >= BB_STAGE_ACTIVATED)
        sceUsbDeactivate(BB_USB_PID);
    if (g_status.stage >= BB_STAGE_DRIVER_STARTED)
        g_usb_stop(BB_USB_DRIVER_NAME, 0, 0);
    set_stage(BB_STAGE_BUS_STARTED);
    g_usb_up = 0;
    bb_log("driver down");
}

static int usb_up(void)
{
    int ret = start_bus();

    if (ret < 0) {
        /* Most likely someone else started the bus before we hooked
         * sceUsbStart: use theirs, and don't stop it ourselves. */
        bb_log("bus start failed, assuming it already runs");
        g_bus_running = 1;
        g_bus_ours = 1;
        g_bus_other = 1;
    }
    set_stage(BB_STAGE_BUS_STARTED);
    ret = driver_up();
    if (ret < 0) {
        release_bus();
        set_stage(BB_STAGE_DRIVER_REGISTERED);
    }
    return ret;
}

static void usb_down(void)
{
    if (g_usb_up)
        driver_down();
    release_bus();
    set_stage(BB_STAGE_DRIVER_REGISTERED);
}

/* Put the PSP to sleep. The USB side is taken down first and started again
 * after waking up, so that it doesn't have to survive that. */
static void go_to_sleep(void)
{
    int count = bb_ctrl_resume_count();
    int i, ret;

    bb_log("sleep: asked by the controller");
    usb_down();
    if (g_other_drivers == 0)
        bb_log_flush();

    ret = bb_ctrl_sleep();
    /* The PSP sleeps somewhere in this loop. If it doesn't (a game can
     * prevent it), carry on after 5 seconds. */
    for (i = 0; ret >= 0 && i < 50; i++) {
        sceKernelDelayThread(100000);
        if (count >= 0 && bb_ctrl_resume_count() != count)
            break;
    }
    bb_log("sleep: request %08X, %s", ret,
           count >= 0 && bb_ctrl_resume_count() != count ? "woke up"
                                                         : "didn't sleep");

    for (i = 0; i < 10; i++) {
        sceKernelDelayThread(300000);
        if (g_other_drivers != 0) {     /* started meanwhile */
            g_yielded = 1;
            set_stage(BB_STAGE_YIELDED);
            break;
        }
        if (usb_up() == 0)
            break;
    }
}

static void enter_standby(void)
{
    if (g_other_drivers == 0)
        bb_log_flush();     /* not possible until it ends */
    if (bb_standby_enter() < 0)
        return;
    g_pad_gone = g_pad_released = g_own_released = g_wake = 0;
    g_ignore_buttons = 1;
    g_resume_count = bb_ctrl_resume_count();
    /* If the Pico didn't confirm it, it must not be sent again: that would turn
     * off the controller that wakes the PSP. */
    if (g_command.command == BB_CMD_TURN_OFF)
        g_command.id = 0;
}

/* Called often while in standby. */
static void check_standby(void)
{
    static u32 last_tick;
    u32 now = sceKernelGetSystemTimeLow();
    u32 own = bb_ctrl_own_buttons();

    if (now - g_last_rx_time >= 300000)
        g_pad_gone = 1;
    if (g_wake) {
        bb_standby_leave("controller");
    } else if (own && g_own_released) {
        bb_standby_leave("button on the PSP");
    } else if (bb_ctrl_resume_count() != g_resume_count) {
        /* Its power switch was used, and has turned the screen on. */
        bb_standby_leave("woke up from sleep");
    } else if (now - last_tick >= 1000000) {
        last_tick = now;
        bb_standby_tick();
    }
    if (!own)
        g_own_released = 1;
}

static int is_bus(const char *name)
{
    return name && strcmp(name, PSP_USBBUS_DRIVERNAME) == 0;
}

static int is_ours(const char *name)
{
    return name && strcmp(name, BB_USB_DRIVER_NAME) == 0;
}

static void log_name(char *out, int size, const char *name)
{
    if (!name) {
        strcpy(out, "(null)");
        return;
    }
    strncpy(out, name, size - 1);
    out[size - 1] = 0;
}

/* Ask the USB thread to stop our driver, and wait (at most 1 s). */
static void yield_and_wait(void)
{
    /* May be called from user mode: use kernel k1 for our own calls. */
    u32 k1 = pspSdkSetK1(0);
    u32 result;
    SceUInt timeout = 1000000;

    sceKernelClearEventFlag(g_yield_event, 0);
    sceKernelSetEventFlag(g_event, EV_YIELD);
    sceKernelWaitEventFlag(g_yield_event, 1,
                           PSP_EVENT_WAITOR | PSP_EVENT_WAITCLEAR,
                           &result, &timeout);
    pspSdkSetK1(k1);
}

static int hook_usb_start(const char *name, int size, void *args)
{
    char n[24];
    int ret;

    if (sceKernelGetThreadId() == g_thid || is_ours(name))
        return g_usb_start(name, size, args);
    log_name(n, sizeof(n), name);

    if (is_bus(name)) {
        if (g_bus_running) {
            g_bus_other = 1;
            bb_log("other: sceUsbStart(%s): already running, shared", n);
            return 0;
        }
        ret = g_usb_start(name, size, args);
        if (ret >= 0) {
            g_bus_running = 1;
            g_bus_other = 1;
        }
        bb_log("other: sceUsbStart(%s) = %08X", n, ret);
        return ret;
    }

    /* Another USB driver. Count it before it starts: from here the stick
     * may be exported. */
    g_other_drivers++;
    if (g_usb_up)
        yield_and_wait();
    ret = g_usb_start(name, size, args);
    if (ret < 0 && g_other_drivers > 0)
        g_other_drivers--;
    bb_log("other: sceUsbStart(%s) = %08X%s", n, ret,
           g_yielded ? " (BlueBridge stepped aside)" : "");
    return ret;
}

static int hook_usb_stop(const char *name, int size, void *args)
{
    char n[24];
    int ret;

    if (sceKernelGetThreadId() == g_thid || is_ours(name))
        return g_usb_stop(name, size, args);
    log_name(n, sizeof(n), name);

    if (is_bus(name)) {
        g_bus_other = 0;
        if (g_bus_ours) {
            bb_log("other: sceUsbStop(%s): kept running for BlueBridge", n);
            return 0;
        }
        ret = g_usb_stop(name, size, args);
        if (ret >= 0)
            g_bus_running = 0;
        bb_log("other: sceUsbStop(%s) = %08X", n, ret);
        return ret;
    }

    ret = g_usb_stop(name, size, args);
    if (ret >= 0 && g_other_drivers > 0)
        g_other_drivers--;
    bb_log("other: sceUsbStop(%s) = %08X", n, ret);
    if (g_yielded && g_other_drivers == 0) {
        u32 k1 = pspSdkSetK1(0);
        sceKernelSetEventFlag(g_event, EV_RECLAIM);
        pspSdkSetK1(k1);
    }
    return ret;
}

/* Logging only: shows the whole sequence other USB users go through. */
typedef int (*usb_pid_t)(u32 pid);
static usb_pid_t g_usb_activate = sceUsbActivate;
static usb_pid_t g_usb_deactivate = sceUsbDeactivate;

static int hook_usb_activate(u32 pid)
{
    int ret = g_usb_activate(pid);

    if (sceKernelGetThreadId() != g_thid)
        bb_log("other: sceUsbActivate(0x%lX) = %08X", (unsigned long)pid, ret);
    return ret;
}

static int hook_usb_deactivate(u32 pid)
{
    int ret = g_usb_deactivate(pid);

    if (sceKernelGetThreadId() != g_thid)
        bb_log("other: sceUsbDeactivate(0x%lX) = %08X", (unsigned long)pid, ret);
    return ret;
}

static void install_usb_hooks(void)
{
    u32 start, stop;
    int i;

    /* Our own import stubs are resolved to "j <function>". */
    start = bb_hook_jump_target((u32)sceUsbStart);
    stop = bb_hook_jump_target((u32)sceUsbStop);
    if (!start)
        start = sctrlHENFindFunction("sceUSB_Driver", "sceUsb", NID_USB_START);
    if (!stop)
        stop = sctrlHENFindFunction("sceUSB_Driver", "sceUsb", NID_USB_STOP);

    g_status.usb_func[0] = start;
    g_status.usb_func[1] = stop;
    for (i = 0; i < BB_DIAG_INSNS; i++) {
        g_status.usb_code[0][i] = start ? _lw(start + i * 4) : 0;
        g_status.usb_code[1][i] = stop ? _lw(stop + i * 4) : 0;
    }

    if (!start || !stop) {
        g_status.usb_hook = BB_HOOK_ERR_NOT_FOUND;
        bb_log("usb hooks: functions not found (%08lX %08lX)",
               (unsigned long)start, (unsigned long)stop);
        return;
    }
    if (!bb_hook_can_install(start) || !bb_hook_can_install(stop)) {
        g_status.usb_hook = BB_HOOK_ERR_UNSAFE;
        bb_log("usb hooks: unsafe (%08lX %08lX / %08lX %08lX)",
               (unsigned long)_lw(start), (unsigned long)_lw(start + 4),
               (unsigned long)_lw(stop), (unsigned long)_lw(stop + 4));
        return;
    }
    bb_hook_install(start, hook_usb_start, (void **)&g_usb_start);
    bb_hook_install(stop, hook_usb_stop, (void **)&g_usb_stop);
    g_status.usb_hook = bb_hook_hijack_func() ? BB_HOOK_INSTALLED
                                              : BB_HOOK_INSTALLED_OWN;
    bb_log("usb hooks installed: start %08lX stop %08lX",
           (unsigned long)start, (unsigned long)stop);

    /* Activate / Deactivate: only logged, skipped if unsafe. */
    {
        u32 act = bb_hook_jump_target((u32)sceUsbActivate);
        u32 deact = bb_hook_jump_target((u32)sceUsbDeactivate);
        if (bb_hook_can_install(act) && bb_hook_can_install(deact)) {
            bb_hook_install(act, hook_usb_activate, (void **)&g_usb_activate);
            bb_hook_install(deact, hook_usb_deactivate,
                            (void **)&g_usb_deactivate);
        } else {
            bb_log("activate/deactivate not hooked (%08lX %08lX)",
                   (unsigned long)act, (unsigned long)deact);
        }
    }
}

static int usb_thread(SceSize args, void *argp)
{
    int ret;
    u32 last_flush = 0;

    usb_up();

    for (;;) {
        u32 ev = 0;
        int retry = g_attached && !g_recv_pending;
        /* An emulated system button (HOME) must be released when the
         * packets stop, so wake up regularly while one is held. Otherwise
         * wake up twice a second to write the log. */
        int watch = bb_ctrl_system_buttons_held();
        SceUInt timeout = (retry || watch || g_sleep_wanted) ? RETRY_US
                          : bb_standby_on() ? 50000 : 500000;
        bb_input_packet unused;
        u32 now;

        ret = sceKernelWaitEventFlag(g_event, EV_ALL,
                                     PSP_EVENT_WAITOR | PSP_EVENT_WAITCLEAR,
                                     &ev, &timeout);
        if (watch && !bb_usb_peek_input(&unused))
            bb_ctrl_update_system_buttons(NULL);

        if (g_sleep_wanted && (!g_attached || ready_to_sleep())) {
            g_sleep_wanted = 0;
            if (bb_config_standby() == BB_STANDBY_SCREEN) {
                enter_standby();
            } else if (g_usb_up && !(ev & (EV_QUIT | EV_YIELD))) {
                go_to_sleep();
                continue;
            }
        }
        if (bb_standby_on())
            check_standby();

        /* Never touch the memory stick while it may be shared with a PC
         * (another USB driver is running). */
        now = sceKernelGetSystemTimeLow();
        if (g_other_drivers == 0 && !bb_standby_on() && bb_log_pending() &&
            now - last_flush >= 500000) {
            bb_log_flush();
            last_flush = now;
        }
        if (ret == (int)SCE_KERNEL_ERROR_WAIT_TIMEOUT) {
            if (g_attached && !g_recv_pending)
                queue_recv();
            continue;
        }
        if (ret < 0) {
            set_error(ret);
            break;
        }
        if (ev & EV_QUIT)
            break;

        if (ev & EV_YIELD) {
            bb_log("yield: another USB driver starts");
            if (g_usb_up) {
                driver_down();
                g_yielded = 1;
                set_stage(BB_STAGE_YIELDED);
            }
            sceKernelSetEventFlag(g_yield_event, 1);
            continue;
        }
        if (ev & EV_RECLAIM) {
            bb_log("reclaim: the other USB drivers stopped");
            /* Give the other user a moment to finish shutting down. */
            sceKernelDelayThread(200000);
            if (!g_usb_up && g_other_drivers == 0) {
                int ret = g_bus_running ? driver_up() : usb_up();
                if (ret == 0)
                    g_yielded = 0;
            }
            continue;
        }
        if (!g_usb_up)
            continue;

        if (ev & EV_DETACH) {
            bb_log("host detached");
            g_attached = 0;
            cancel_transfers();
            set_attached(0);
            bb_ctrl_update_system_buttons(NULL);
        }
        if (ev & EV_ATTACH) {
            bb_log("host attached");
            cancel_transfers();
            g_attached = 1;
            set_attached(1);
            queue_recv();
        }
        if ((ev & EV_SEND) && g_send_pending && g_send_done_tag == g_send_tag) {
            g_send_pending = 0;
            if (g_send_req.retcode == 0) {
                unsigned int intr = pspSdkDisableInterrupts();
                g_status.echoes++;
                pspSdkEnableInterrupts(intr);
            }
        }
        if ((ev & EV_RECV) && g_recv_pending && g_recv_done_tag == g_recv_tag) {
            g_recv_pending = 0;
            handle_recv();
            if (g_attached)
                queue_recv();
        }
    }

    cancel_transfers();
    return 0;
}

/* ---- Public ------------------------------------------------------------- */

void bb_usb_start(void)
{
    int ret;

    /* g_status starts zeroed (static) and keeps the hook fields set by
     * main.c. */

    g_event = sceKernelCreateEventFlag("BlueBridgeEvent", 0, 0, NULL);
    if (g_event < 0) {
        set_error(g_event);
        return;
    }
    g_yield_event = sceKernelCreateEventFlag("BlueBridgeYield", 0, 0, NULL);
    if (g_yield_event < 0) {
        set_error(g_yield_event);
        return;
    }

    ret = sceUsbbdRegister(&g_driver);
    if (ret < 0) {
        set_error(ret);
        return;
    }
    set_stage(BB_STAGE_DRIVER_REGISTERED);

    install_usb_hooks();

    g_thid = sceKernelCreateThread("BlueBridgeUSB", usb_thread, 16, 0x1000,
                                   0, NULL);
    if (g_thid < 0) {
        set_error(g_thid);
        return;
    }
    ret = sceKernelStartThread(g_thid, 0, NULL);
    if (ret < 0)
        set_error(ret);
}

/* Only used when no hook is installed (module_stop refuses otherwise). */
void bb_usb_stop(void)
{
    if (g_thid >= 0) {
        SceUInt timeout = 1000000;
        sceKernelSetEventFlag(g_event, EV_QUIT);
        if (sceKernelWaitThreadEnd(g_thid, &timeout) < 0)
            sceKernelTerminateThread(g_thid);
        sceKernelDeleteThread(g_thid);
        g_thid = -1;
    }

    if (g_usb_up || g_bus_ours)
        usb_down();
    if (g_status.stage >= BB_STAGE_DRIVER_REGISTERED)
        sceUsbbdUnregister(&g_driver);

    if (g_event >= 0) {
        sceKernelDeleteEventFlag(g_event);
        g_event = -1;
    }
    if (g_yield_event >= 0) {
        sceKernelDeleteEventFlag(g_yield_event);
        g_yield_event = -1;
    }
    set_stage(BB_STAGE_NONE);
}

void bb_usb_get_status(BBStatus *out)
{
    unsigned int intr;
    u32 now;

    intr = pspSdkDisableInterrupts();
    *out = g_status;
    now = sceKernelGetSystemTimeLow();
    out->packet_age_us = out->received ? now - g_last_rx_time : 0xFFFFFFFF;
    pspSdkEnableInterrupts(intr);

    out->active = out->received && out->packet_age_us < BB_TIMEOUT_US;
    out->usb_state = sceUsbGetState();
}

void bb_usb_set_hook_state(int hook, const BBStatus *diag)
{
    unsigned int intr = pspSdkDisableInterrupts();
    g_status.hook = hook;
    if (diag) {
        memcpy(g_status.ctrl_func, diag->ctrl_func, sizeof(g_status.ctrl_func));
        memcpy(g_status.ctrl_code, diag->ctrl_code, sizeof(g_status.ctrl_code));
        g_status.hijack_func = diag->hijack_func;
        g_status.emulation_func = diag->emulation_func;
    }
    pspSdkEnableInterrupts(intr);
}

int bb_usb_peek_input(bb_input_packet *out)
{
    unsigned int intr;
    int active;

    intr = pspSdkDisableInterrupts();
    active = g_status.received &&
             sceKernelGetSystemTimeLow() - g_last_rx_time < BB_TIMEOUT_US;
    if (active) {
        *out = g_status.last;
        out->buttons = g_buttons;
    }
    pspSdkEnableInterrupts(intr);
    return active;
}

int bb_usb_switch_held(void)
{
    unsigned int intr = pspSdkDisableInterrupts();
    int held = g_status.received &&
               sceKernelGetSystemTimeLow() - g_last_rx_time < BB_TIMEOUT_US &&
               (g_status.last.buttons & SWITCH_BUTTONS) == SWITCH_BUTTONS;
    pspSdkEnableInterrupts(intr);
    return held;
}

int bb_usb_stick_shared(void)
{
    return g_other_drivers != 0;
}

void bb_usb_get_controllers(BBControllers *out)
{
    unsigned int intr = pspSdkDisableInterrupts();

    g_pads_wanted = 1;
    g_pads_wanted_time = sceKernelGetSystemTimeLow();
    out->size = sizeof(*out);
    out->known = g_pads_known;
    out->busy = g_command.id != 0;
    out->count = g_pads_known ? g_pad_count : 0;
    memcpy(out->list, g_pads, sizeof(out->list));
    out->pico_known = g_info.magic != 0;
    out->pico_uptime_s = g_info.uptime_s;
    out->pico_pc = g_info.pc;
    out->pico_reason = g_info.reason;
    out->pico_restarts = g_info.restarts;
    memset(out->pico_text, 0, sizeof(out->pico_text));
    memcpy(out->pico_text, g_info.text, sizeof(g_info.text));
    out->drops = g_info.drops;
    out->drop_reason = g_info.drop_reason;
    out->drop_battery = g_info.drop_battery;
    out->reserved = 0;
    out->drop_age_s = g_info.drop_age_s;
    pspSdkEnableInterrupts(intr);
}

int bb_usb_forget_controller(const BBController *c)
{
    unsigned int intr = pspSdkDisableInterrupts();
    int ret = -1;

    if (g_pads_known && !g_command.id) {
        memset(&g_command, 0, sizeof(g_command));
        g_command.magic = BB_MAGIC_COMMAND;
        g_command.version = BB_PROTOCOL_VERSION;
        g_command.command = BB_CMD_FORGET;
        g_command.type = c->type;
        memcpy(g_command.addr, c->addr, sizeof(g_command.addr));
        /* Different from the last one the Pico did. */
        g_command.id = g_done_id == 0xFF ? 1 : g_done_id + 1;
        ret = 0;
    }
    pspSdkEnableInterrupts(intr);
    return ret;
}

void bb_usb_reset_counters(void)
{
    unsigned int intr = pspSdkDisableInterrupts();
    g_status.received = 0;
    g_status.lost = 0;
    g_status.invalid = 0;
    g_status.echoes = 0;
    g_have_seq = 0;
    pspSdkEnableInterrupts(intr);
}
