/*
 * API exported by bluebridge.prx (library "BlueBridge" for user mode,
 * "BlueBridge_driver" for kernel mode).
 */
#ifndef BLUEBRIDGE_H
#define BLUEBRIDGE_H

#include "../../protocol/bluebridge_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/* How far USB setup got. If setup failed, BBStatus.error holds the error
 * code returned by the step after the last one reached. */
enum BBStage {
    BB_STAGE_NONE = 0,
    BB_STAGE_DRIVER_REGISTERED,   /* sceUsbbdRegister ok */
    BB_STAGE_BUS_STARTED,         /* sceUsbStart(bus driver) ok */
    BB_STAGE_DRIVER_STARTED,      /* sceUsbStart(BlueBridge driver) ok */
    BB_STAGE_ACTIVATED,           /* sceUsbActivate ok: waiting for a host */
    BB_STAGE_YIELDED,             /* released for another USB user (the
                                     XMB's USB mode, a game): BlueBridge
                                     takes it back when they stop */
};

/* State of the sceCtrl hook that feeds external input to the PSP. */
enum BBHook {
    BB_HOOK_NONE = 0,             /* not attempted */
    BB_HOOK_READY = 1,            /* functions found, not patched yet */
    BB_HOOK_INSTALLED = 2,        /* active: the PSP sees external input */
    BB_HOOK_DISABLED = 3,         /* L was held at start: BlueBridge is off */
    BB_HOOK_INSTALLED_OWN = 4,    /* active, with our own trampoline
                                     (ARK-4 has no sctrlHENHijackFunction) */
    BB_HOOK_ERR_NOT_FOUND = -1,   /* a sceCtrl function wasn't found */
    BB_HOOK_ERR_UNSAFE = -3,      /* no hijack helper, and the functions'
                                     first instructions can't be moved */
};

#define BB_DIAG_INSNS 8

typedef struct {
    int      hook;           /* enum BBHook */
    /* Diagnostics for the hook: addresses of sceCtrlPeekBufferPositive,
     * ReadBufferPositive, PeekBufferNegative, ReadBufferNegative and of
     * sctrlHENHijackFunction, and the first instructions of each sceCtrl
     * function as found (before hooking). */
    uint32_t ctrl_func[4];
    uint32_t ctrl_code[4][BB_DIAG_INSNS];
    uint32_t hijack_func;
    uint32_t emulation_func; /* sceCtrlSetButtonEmulation, 0 if not found */
    /* Hook on sceUsbStart / sceUsbStop that shares the USB port (enum
     * BBHook), the two function addresses and their first instructions. */
    int      usb_hook;
    uint32_t usb_func[2];
    uint32_t usb_code[2][BB_DIAG_INSNS];
    int      stage;          /* enum BBStage */
    int      error;          /* last error code, 0 if none */
    int      usb_state;      /* sceUsbGetState() */
    int      attached;       /* a host has configured the device */
    int      active;         /* a valid packet arrived in the last 100 ms */
    uint32_t packet_age_us;  /* time since the last valid packet */
    uint32_t received;       /* valid packets since the plugin started */
    uint32_t lost;           /* packets missing according to seq gaps */
    uint32_t invalid;        /* rejected packets */
    uint32_t echoes;         /* status replies sent */
    uint32_t attaches;       /* number of host attaches */
    bb_input_packet last;    /* the last valid packet */
} BBStatus;

/* ---- Settings, kept in ms0:/SEPLUGINS/bluebridge.cfg ---- */

#define BB_MAP_NONE 0xFF

/* BBConfig.standby: what holding Select + Start on the controller does */
#define BB_STANDBY_OFF   0
#define BB_STANDBY_SLEEP 1       /* the PSP's own sleep mode */
#define BB_STANDBY_SCREEN 2      /* screen off, game paused, USB on: the
                                  * controller can wake the PSP */
#define BB_STANDBY_COUNT 3

typedef struct {
    uint32_t size;               /* sizeof(BBConfig) */
    uint8_t  ps1_analog;         /* PS1 games start in DualShock mode */
    /* What each controller button does: map[bit number of a BB_BTN_*] is
     * the bit number of the button it acts as, or BB_MAP_NONE. */
    uint8_t  map[BB_BTN_COUNT];
    uint8_t  standby;            /* BB_STANDBY_* */
    uint8_t  reserved;
} BBConfig;

/* ---- Controllers paired with the Pico ---- */

typedef struct {
    uint8_t addr[6];
    uint8_t type;                /* BB_PAD_CLASSIC, BB_PAD_LE... */
    uint8_t flags;               /* BB_PAD_CONNECTED, BB_PAD_IN_USE */
    char    name[BB_PAD_NAME];
    uint8_t battery;             /* percent, 0 = not known */
    uint8_t reserved[3];
} BBController;

typedef struct {
    uint32_t size;               /* sizeof(BBControllers) */
    int      known;              /* the Pico has sent its list */
    int      busy;               /* a bbForgetController is under way */
    int      count;
    BBController list[BB_MAX_PADS];
    /* The Pico itself, valid if pico_known. See bb_info_packet. */
    int      pico_known;
    uint32_t pico_uptime_s;
    uint32_t pico_pc;
    uint8_t  pico_reason;        /* BB_RESET_* */
    uint8_t  pico_restarts;
    char     pico_text[BB_INFO_TEXT + 2];
    uint8_t  drops;              /* see bb_info_packet */
    uint8_t  drop_reason;        /* BB_DROP_* */
    uint8_t  drop_battery;
    uint8_t  reserved;
    uint32_t drop_age_s;
} BBControllers;

/* Copy the current status into *out. Returns 0, or < 0 on a bad pointer. */
int bbGetStatus(BBStatus *out);

/* Reset the packet counters. Returns 0. */
int bbResetCounters(void);

/* The functions below are in the library "BlueBridgeSettings". Plugins from
 * before it don't fill in the structs: check that size was set. */

int bbGetConfig(BBConfig *out);
/* Use new settings and save them. Returns 0, or < 0 if they are invalid or
 * couldn't be saved. */
int bbSetConfig(const BBConfig *config);
/* Turn the button map off (0) or on until the PSP leaves this app. */
int bbUseMap(int on);

/* The paired controllers. The Pico only sends the list while this is called
 * at least once a second. */
int bbGetControllers(BBControllers *out);
/* Ask the Pico to forget a controller (addr and type are used). Returns 0,
 * or < 0 if the last request is still under way or there is no Pico. */
int bbForgetController(const BBController *controller);

#ifdef __cplusplus
}
#endif

#endif
