/*
 * Feeds the external input into the PSP's own controller input (sceCtrl),
 * so the XMB, games and the HOME menu all see it.
 *
 * sceCtrlPeek/ReadBufferPositive/Negative are hooked (hook.c). Our hook
 * calls the original (or the next hook, e.g. ARK-4's own), then adds the
 * external buttons and stick. The functions are found through ARK-4's
 * sctrlHENFindFunction using the user-mode NIDs, which are the same on
 * every firmware.
 *
 * HOME is only added for kernel-mode callers (k1 == 0), and also pressed
 * through the controller driver's button emulation: the HOME screen is
 * opened by a button callback inside the driver, which never sees what the
 * read functions return.
 */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspsdk.h>
#include <string.h>

#include "cfw.h"
#include "bb_internal.h"

#define NID_PEEK_POS   0x3A622550
#define NID_READ_POS   0x1F803938
#define NID_PEEK_NEG   0xC152080A
#define NID_READ_NEG   0x60B81F86
#define NID_POWER_TICK 0xEFD3C963
#define NID_REQUEST_SUSPEND 0xAC32C9CC
#define NID_RESUME_COUNT    0x0074EF9B
/* sceCtrl_driver, firmware 6.60 NIDs (from uOFW). */
#define NID_SET_BUTTON_EMULATION_660 0x5130DAE3
#define NID_GET_BUTTON_INTERCEPT_660 0x1809B9FC
/* sceCtrlGetButtonIntercept result: the buttons never reach user mode. */
#define MASK_IGNORE_BUTTONS 1

/* Buttons only the system handles (HOME): they go through emulation. */
#define SYSTEM_BUTTONS PSP_CTRL_HOME
#define EMULATION_SLOT 3

/* Buttons a user-mode caller may see. */
#define USER_BUTTONS 0x0000FFFF

/* A stick only overrides the PSP's own stick when it is this far from
 * the centre. */
#define STICK_DEADZONE 24

typedef int (*ctrl_read_t)(SceCtrlData *pad, int count);
typedef int (*power_tick_t)(int type);
typedef int (*power_func_t)(void);
/* uiMake: how many samples the user-mode buttons stay emulated. The
 * kernel-mode buttons stay until set again (the driver never clears
 * them), so they must be cleared explicitly. */
typedef int (*button_emulation_t)(u8 slot, u32 user_buttons,
                                  u32 kernel_buttons, u32 ui_make);
typedef u32 (*get_button_intercept_t)(u32 buttons);

enum { PEEK_POS, READ_POS, PEEK_NEG, READ_NEG, NFUNCS };

static const u32 g_nids[NFUNCS] = {
    NID_PEEK_POS, NID_READ_POS, NID_PEEK_NEG, NID_READ_NEG,
};

static u32 g_func[NFUNCS];
static ctrl_read_t g_orig[NFUNCS];
static power_tick_t g_power_tick;
static power_func_t g_request_suspend;
static power_func_t g_resume_count;
static button_emulation_t g_button_emulation;
static get_button_intercept_t g_get_button_intercept;
static u32 g_emulated;          /* system buttons currently emulated */
static int g_installed;

static u8 pick_axis(u8 psp, u8 ext)
{
    int d = (int)ext - 128;
    if (d < 0)
        d = -d;
    return d >= STICK_DEADZONE ? ext : psp;
}

static u32 map_buttons(u32 b)
{
    u32 p = 0;

    if (b & BB_BTN_SOUTH)  p |= PSP_CTRL_CROSS;
    if (b & BB_BTN_EAST)   p |= PSP_CTRL_CIRCLE;
    if (b & BB_BTN_WEST)   p |= PSP_CTRL_SQUARE;
    if (b & BB_BTN_NORTH)  p |= PSP_CTRL_TRIANGLE;
    if (b & BB_BTN_L1)     p |= PSP_CTRL_LTRIGGER;
    if (b & BB_BTN_R1)     p |= PSP_CTRL_RTRIGGER;
    /* The PSP has no L2 and R2. PS1 games get the real ones (pops.c). */
    if (!bb_pops_active()) {
        if (b & BB_BTN_L2) p |= PSP_CTRL_LTRIGGER;
        if (b & BB_BTN_R2) p |= PSP_CTRL_RTRIGGER;
    }
    if (b & BB_BTN_SELECT) p |= PSP_CTRL_SELECT;
    if (b & BB_BTN_START)  p |= PSP_CTRL_START;
    if (b & BB_BTN_HOME)   p |= PSP_CTRL_HOME;
    if (b & BB_BTN_UP)     p |= PSP_CTRL_UP;
    if (b & BB_BTN_DOWN)   p |= PSP_CTRL_DOWN;
    if (b & BB_BTN_LEFT)   p |= PSP_CTRL_LEFT;
    if (b & BB_BTN_RIGHT)  p |= PSP_CTRL_RIGHT;
    return p;
}

static void merge(SceCtrlData *pad, int count, int negative)
{
    bb_input_packet in;
    u32 buttons;
    u32 k1;
    int i;

    if (!bb_usb_peek_input(&in))
        return;

    buttons = map_buttons(in.buttons);
    __asm__ volatile("move %0, $k1" : "=r"(k1));
    if (k1) {
        /* A user-mode caller sees HOME only if the system lets the real
         * HOME through too: normally it's hidden (the system opens its own
         * quit screen), but homebrew such as the OoT port can unhide it
         * and handle HOME itself. */
        u32 allowed = USER_BUTTONS;
        if ((buttons & PSP_CTRL_HOME) && g_get_button_intercept &&
            g_get_button_intercept(PSP_CTRL_HOME) != MASK_IGNORE_BUTTONS)
            allowed |= PSP_CTRL_HOME;
        buttons &= allowed;
    }

    for (i = 0; i < count; i++) {
        if (negative)
            pad[i].Buttons &= ~buttons;
        else
            pad[i].Buttons |= buttons;
        if (!bb_pops_active()) {    /* else it is the D-pad (pops.c) */
            pad[i].Lx = pick_axis(pad[i].Lx, in.lx);
            pad[i].Ly = pick_axis(pad[i].Ly, in.ly);
        }
    }
}

#define DEFINE_HOOK(name, idx, negative)                     \
    static int name(SceCtrlData *pad, int count)             \
    {                                                        \
        int ret = g_orig[idx](pad, count);                   \
        if (ret > 0)                                         \
            merge(pad, ret, negative);                       \
        return ret;                                          \
    }

DEFINE_HOOK(hook_peek_pos, PEEK_POS, 0)
DEFINE_HOOK(hook_read_pos, READ_POS, 0)
DEFINE_HOOK(hook_read_neg, READ_NEG, 1)

/* The one pops (PS1 games) uses. */
static int hook_peek_neg(SceCtrlData *pad, int count)
{
    int ret = g_orig[PEEK_NEG](pad, count);
    u32 k1;

    if (ret > 0)
        merge(pad, ret, 1);
    __asm__ volatile("move %0, $k1" : "=r"(k1));
    if (k1 && bb_pops_active()) {   /* not for the system's own reads */
        bb_input_packet in;
        bb_pops_set_input(bb_usb_peek_input(&in) ? &in : NULL);
    }
    return ret;
}

static void *const g_hooks[NFUNCS] = {
    hook_peek_pos, hook_read_pos, hook_peek_neg, hook_read_neg,
};

int bb_ctrl_init(BBStatus *diag)
{
    int i, j;

    g_power_tick = (power_tick_t)sctrlHENFindFunction("scePower_Service",
                                                      "scePower",
                                                      NID_POWER_TICK);
    g_request_suspend = (power_func_t)sctrlHENFindFunction(
        "scePower_Service", "scePower", NID_REQUEST_SUSPEND);
    g_resume_count = (power_func_t)sctrlHENFindFunction(
        "scePower_Service", "scePower", NID_RESUME_COUNT);
    g_button_emulation = (button_emulation_t)sctrlHENFindFunction(
        "sceController_Service", "sceCtrl_driver",
        NID_SET_BUTTON_EMULATION_660);
    g_get_button_intercept = (get_button_intercept_t)sctrlHENFindFunction(
        "sceController_Service", "sceCtrl_driver",
        NID_GET_BUTTON_INTERCEPT_660);
    diag->hijack_func = bb_hook_hijack_func();
    diag->emulation_func = (u32)g_button_emulation;
    bb_log("button intercept %08lX", (unsigned long)g_get_button_intercept);

    for (i = 0; i < NFUNCS; i++) {
        g_func[i] = sctrlHENFindFunction("sceController_Service", "sceCtrl",
                                         g_nids[i]);
        diag->ctrl_func[i] = g_func[i];
        if (g_func[i])
            for (j = 0; j < BB_DIAG_INSNS; j++)
                diag->ctrl_code[i][j] = _lw(g_func[i] + j * 4);
    }

    for (i = 0; i < NFUNCS; i++)
        if (!g_func[i])
            return BB_HOOK_ERR_NOT_FOUND;
    return BB_HOOK_READY;
}

int bb_ctrl_install(void)
{
    int i;

    for (i = 0; i < NFUNCS; i++)
        if (!bb_hook_can_install(g_func[i]))
            return BB_HOOK_ERR_UNSAFE;
    for (i = 0; i < NFUNCS; i++)
        bb_hook_install(g_func[i], g_hooks[i], (void **)&g_orig[i]);
    g_installed = 1;
    return bb_hook_hijack_func() ? BB_HOOK_INSTALLED : BB_HOOK_INSTALLED_OWN;
}

int bb_ctrl_psp_buttons_held(u32 buttons)
{
    SceCtrlData pad;
    ctrl_read_t peek = (ctrl_read_t)g_func[PEEK_POS];

    if (!peek || peek(&pad, 1) <= 0)
        return 0;
    return (pad.Buttons & buttons) == buttons;
}

void bb_ctrl_update_system_buttons(const bb_input_packet *in)
{
    u32 buttons = 0;

    if (!g_installed || !g_button_emulation)
        return;
    if (in)
        buttons = map_buttons(in->buttons) & SYSTEM_BUTTONS;
    if (buttons == g_emulated)
        return;
    g_emulated = buttons;
    g_button_emulation(EMULATION_SLOT, 0, buttons, 0);
}

int bb_ctrl_system_buttons_held(void)
{
    return g_emulated != 0;
}

void bb_ctrl_power_tick(void)
{
    if (g_power_tick)
        g_power_tick(0);   /* PSP_POWER_TICK_ALL */
}

int bb_ctrl_sleep(void)
{
    return g_request_suspend ? g_request_suspend() : -1;
}

int bb_ctrl_resume_count(void)
{
    return g_resume_count ? g_resume_count() : -1;
}

void bb_ctrl_stay_awake(void)
{
    if (g_power_tick)
        g_power_tick(1);   /* PSP_POWER_TICK_SUSPEND */
}

u32 bb_ctrl_own_buttons(void)
{
    /* Without the state of switches (HOLD, WLAN...) and drives. */
    const u32 mask = 0x0000F3F9 | PSP_CTRL_HOME | PSP_CTRL_SCREEN |
                     PSP_CTRL_NOTE | PSP_CTRL_VOLUP | PSP_CTRL_VOLDOWN;
    SceCtrlData pad;
    ctrl_read_t peek = g_installed ? g_orig[PEEK_POS]
                                   : (ctrl_read_t)g_func[PEEK_POS];

    if (!peek || peek(&pad, 1) <= 0)
        return 0;
    return pad.Buttons & mask;
}
