/*
 * BlueBridge wire protocol, shared by the PSP plugin, the Pico W firmware
 * and (mirrored in Python) pc-tools/bbproto.py. Keep all three in sync.
 *
 * Transport: the PSP is a USB device with one vendor-specific interface.
 *   - Bulk OUT endpoint 0x02 (host -> PSP): one bb_input_packet or
 *     bb_pad_packet (or bb_info_packet) per transfer.
 *   - Bulk IN  endpoint 0x81 (PSP -> host): one bb_status_packet, or a
 *     bb_command_packet while the PSP wants something done. Sent only in
 *     reply to an input packet that has BB_FLAG_ECHO set or to one of the
 *     other packets.
 *
 * The pad and command packets were added later. Older plugins count a pad
 * packet as invalid and older Pico firmware ignores a command, so old and
 * new versions work together.
 *
 * All multi-byte fields are little-endian (PSP, Pico and PC are all
 * little-endian, so the structs can be used directly).
 */
#ifndef BLUEBRIDGE_PROTOCOL_H
#define BLUEBRIDGE_PROTOCOL_H

#include <stdint.h>

/* USB identity. The PSP always reports Sony's vendor ID (0x054C); the
 * product ID is chosen by the driver. PSPLink uses 0x01C9. */
#define BB_USB_VID          0x054C
#define BB_USB_PID          0x01CB
#define BB_USB_DRIVER_NAME  "BlueBridgeDriver"
#define BB_USB_INTERFACE    0
#define BB_EP_OUT           0x02
#define BB_EP_IN            0x81

#define BB_MAGIC            0xBB
#define BB_PROTOCOL_VERSION 1
#define BB_PACKET_SIZE      16

/* Nominal send rate and the fallback timeout on the PSP. */
#define BB_SEND_RATE_HZ     250
#define BB_TIMEOUT_US       100000

/* Buttons, in a generic gamepad layout (positions, not labels):
 * SOUTH is Cross / A, EAST is Circle / B, WEST is Square / X,
 * NORTH is Triangle / Y. Mapping to PSP buttons happens on the PSP. */
#define BB_BTN_SOUTH   (1u << 0)
#define BB_BTN_EAST    (1u << 1)
#define BB_BTN_WEST    (1u << 2)
#define BB_BTN_NORTH   (1u << 3)
#define BB_BTN_L1      (1u << 4)
#define BB_BTN_R1      (1u << 5)
#define BB_BTN_L2      (1u << 6)
#define BB_BTN_R2      (1u << 7)
#define BB_BTN_L3      (1u << 8)
#define BB_BTN_R3      (1u << 9)
#define BB_BTN_SELECT  (1u << 10)
#define BB_BTN_START   (1u << 11)
#define BB_BTN_HOME    (1u << 12)
#define BB_BTN_UP      (1u << 13)
#define BB_BTN_DOWN    (1u << 14)
#define BB_BTN_LEFT    (1u << 15)
#define BB_BTN_RIGHT   (1u << 16)
#define BB_BTN_COUNT   17

/* bb_input_packet.flags */
#define BB_FLAG_ECHO   0x01  /* PSP replies with a bb_status_packet */

/* Host -> PSP. Sticks: 0 = left/up, 128 = centre, 255 = right/down
 * (same convention as the PSP's own analog stick). Triggers: 0 = released,
 * 255 = fully pressed. */
typedef struct __attribute__((packed)) {
    uint8_t  magic;      /* BB_MAGIC */
    uint8_t  version;    /* BB_PROTOCOL_VERSION */
    uint16_t seq;        /* increments by 1 per packet, wraps */
    uint32_t buttons;    /* BB_BTN_* bits */
    uint8_t  lx, ly;     /* left stick */
    uint8_t  rx, ry;     /* right stick */
    uint8_t  lt, rt;     /* analog triggers */
    uint8_t  flags;      /* BB_FLAG_* */
    uint8_t  reserved;   /* 0 */
} bb_input_packet;

/* bb_status_packet.mode */
#define BB_MODE_PS1_ANALOG 0x01  /* PS1 game: the pad is an analog DualShock */
#define BB_MODE_WANT_PADS  0x02  /* send the list of paired controllers */

/* PSP -> host, reply to a packet with BB_FLAG_ECHO. */
typedef struct __attribute__((packed)) {
    uint8_t  magic;      /* BB_MAGIC */
    uint8_t  version;    /* BB_PROTOCOL_VERSION */
    uint16_t echo_seq;   /* seq of the packet being answered */
    uint32_t received;   /* valid packets received since attach */
    uint32_t lost;       /* packets missing according to seq gaps */
    uint16_t invalid;    /* packets rejected (bad size, magic or version),
                          * at most 65535 */
    uint8_t  mode;       /* BB_MODE_* */
    uint8_t  reserved;   /* 0 */
} bb_status_packet;

/* ---- Paired controllers ---- */

#define BB_MAGIC_PAD        0xBC
#define BB_MAGIC_COMMAND    0xBD
#define BB_MAX_PADS         16
#define BB_PAD_NAME         32
#define BB_NO_PAD           0xFF

/* bb_pad_packet.type */
#define BB_PAD_CLASSIC      0     /* Bluetooth Classic */
#define BB_PAD_LE           1     /* Bluetooth LE: 1 + BTstack address type */

/* bb_pad_packet.flags */
#define BB_PAD_CONNECTED    0x01
#define BB_PAD_IN_USE       0x02  /* the one that drives the PSP */

/* Host -> PSP: one entry of the list of paired controllers. The host goes
 * through the list again and again, while the PSP asks for it
 * (BB_MODE_WANT_PADS) or while there is no controller, when no input
 * packets are sent that the PSP could reply to. Under 64 bytes, so that the
 * transfer always ends with a short USB packet. */
typedef struct __attribute__((packed)) {
    uint8_t  magic;      /* BB_MAGIC_PAD */
    uint8_t  version;    /* BB_PROTOCOL_VERSION */
    uint8_t  list_id;    /* changes when the list does */
    uint8_t  count;      /* entries in the list, at most BB_MAX_PADS */
    uint8_t  index;      /* this entry, BB_NO_PAD if the list is empty */
    uint8_t  done_id;    /* id of the last command carried out, 0 = none */
    uint8_t  type;       /* BB_PAD_* */
    uint8_t  flags;      /* BB_PAD_* */
    uint8_t  addr[6];    /* Bluetooth address, in the order it is written */
    uint8_t  battery;    /* percent, 1 to 100, 0 = not known */
    uint8_t  reserved;   /* 0 */
    char     name[BB_PAD_NAME];  /* zero-terminated, "" = not known */
} bb_pad_packet;

/* ---- The Pico itself ---- */

#define BB_MAGIC_INFO       0xBE
#define BB_INFO_TEXT        28

/* bb_info_packet.reason: why it last started */
#define BB_RESET_POWER_ON   0     /* or a new firmware */
#define BB_RESET_HANG       1     /* it stopped working: watchdog */
#define BB_RESET_PANIC      2     /* its software gave up: see text */
#define BB_RESET_FAULT      3     /* a crash, at pc */

/* bb_info_packet.drop_reason: the ones worth telling apart */
#define BB_DROP_TIMEOUT     0x08  /* no answer: out of range, or it went dead */
#define BB_DROP_BY_PAD      0x13  /* the controller ended it (turned off) */
#define BB_DROP_LOW_POWER   0x14  /* the same, "low resources" */
#define BB_DROP_POWER_OFF   0x15  /* the same, "power off" */
#define BB_DROP_BY_PICO     0x16  /* the Pico ended it */
#define BB_DROP_NO_REPLY    0x22  /* like a timeout */

/* Host -> PSP: once after connecting, and then every second while pad
 * packets are sent. */
typedef struct __attribute__((packed)) {
    uint8_t  magic;      /* BB_MAGIC_INFO */
    uint8_t  version;    /* BB_PROTOCOL_VERSION */
    uint8_t  reason;     /* BB_RESET_* */
    uint8_t  restarts;   /* since the power came on, at most 255 */
    uint32_t uptime_s;   /* since the last start */
    uint32_t pc;
    char     text[BB_INFO_TEXT];  /* zero-terminated */
    /* The last time the controller in use disconnected */
    uint8_t  drops;      /* how often since the last start, at most 255 */
    uint8_t  drop_reason;   /* Bluetooth (HCI) error code, BB_DROP_* */
    uint8_t  drop_battery;  /* as in bb_pad_packet */
    uint8_t  reserved;   /* 0 */
    uint32_t drop_age_s; /* how long ago */
} bb_info_packet;

/* bb_command_packet.command */
#define BB_CMD_FORGET       1     /* remove a pairing, and disconnect it */
#define BB_CMD_TURN_OFF     2     /* disconnect all controllers, which turns
                                   * most of them off; type and addr are 0 */

/* PSP -> host, instead of a status packet, until a bb_pad_packet has the
 * command's id in done_id. */
typedef struct __attribute__((packed)) {
    uint8_t  magic;      /* BB_MAGIC_COMMAND */
    uint8_t  version;    /* BB_PROTOCOL_VERSION */
    uint8_t  id;         /* not 0 */
    uint8_t  command;    /* BB_CMD_* */
    uint8_t  type;       /* the controller, as in bb_pad_packet */
    uint8_t  addr[6];
    uint8_t  reserved[5];
} bb_command_packet;

_Static_assert(sizeof(bb_pad_packet) == 48, "pad packet size");
_Static_assert(sizeof(bb_info_packet) == 48, "info packet size");
_Static_assert(sizeof(bb_command_packet) == 16, "command packet size");
_Static_assert(sizeof(bb_input_packet) == BB_PACKET_SIZE, "input packet size");
_Static_assert(sizeof(bb_status_packet) == BB_PACKET_SIZE, "status packet size");

#endif
