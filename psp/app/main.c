/*
 * The BlueBridge app: tests the controller, sets the button map and how PS1
 * games start, and manages the controllers paired with the Pico.
 *
 * This file is the PSP side: display, input and the plugin. The screens are
 * in ui.c. If ARK-4 hasn't loaded bluebridge.prx (PLUGINS.TXT), the app
 * loads the copy in its own folder, which then works in this app only.
 */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspdmac.h>
#include <psppower.h>
#include <pspge.h>
#include <stdio.h>
#include <string.h>

#include "bluebridge.h"
#include "gfx.h"
#include "ui.h"

PSP_MODULE_INFO("BlueBridgeApp", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

#define FRAME_BYTES (SCREEN_STRIDE * SCREEN_H * 4)

static volatile int g_running = 1;

/* ---- For ui.c ----------------------------------------------------------- */

int app_save_config(const BBConfig *config)
{
    return bbSetConfig(config);
}

int app_forget(const BBController *controller)
{
    return bbForgetController(controller);
}

void app_reset_counters(void)
{
    bbResetCounters();
}

/* ---- Leaving through HOME ----------------------------------------------- */

static int exit_callback(int arg1, int arg2, void *common)
{
    g_running = 0;
    return 0;
}

static int callback_thread(SceSize args, void *argp)
{
    int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}

static void setup_callbacks(void)
{
    int thid = sceKernelCreateThread("update_thread", callback_thread, 0x11,
                                     0xFA0, 0, 0);
    if (thid >= 0)
        sceKernelStartThread(thid, 0, 0);
}

/* ---- Plugin ------------------------------------------------------------- */

/* The app's folder, with a / at the end. */
static void app_folder(char *out, int size, const char *argv0)
{
    char *slash;

    strncpy(out, argv0, size - 1);
    out[size - 1] = 0;
    slash = strrchr(out, '/');
    if (slash)
        slash[1] = 0;
    else
        out[0] = 0;
}

/* Fails if ARK-4 has already loaded it. */
static int load_plugin(const char *folder)
{
    char path[300];
    SceUID mod;
    int status, ret;

    snprintf(path, sizeof(path), "%sbluebridge.prx", folder);
    mod = sceKernelLoadModule(path, 0, NULL);
    if (mod < 0)
        return mod;
    ret = sceKernelStartModule(mod, 0, NULL, &status, NULL);
    if (ret < 0) {
        sceKernelUnloadModule(mod);
        return ret;
    }
    return 0;
}

/* Save what the plugin found in the firmware next to the EBOOT, to look into
 * a hook that doesn't work. */
static void write_hook_dump(const char *folder, const BBStatus *st)
{
    static const char *names[6] = {
        "sceCtrlPeekBufferPositive", "sceCtrlReadBufferPositive",
        "sceCtrlPeekBufferNegative", "sceCtrlReadBufferNegative",
        "sceUsbStart", "sceUsbStop",
    };
    char path[300], line[160];
    SceUID fd;
    int i, j, n;

    snprintf(path, sizeof(path), "%shookdump.txt", folder);
    fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0)
        return;
    n = snprintf(line, sizeof(line),
                 "hook %d\nusb hook %d\nhijack 0x%08lX\n"
                 "button emulation 0x%08lX\n",
                 st->hook, st->usb_hook, (unsigned long)st->hijack_func,
                 (unsigned long)st->emulation_func);
    sceIoWrite(fd, line, n);
    for (i = 0; i < 6; i++) {
        const uint32_t *code = i < 4 ? st->ctrl_code[i] : st->usb_code[i - 4];
        n = snprintf(line, sizeof(line), "%s 0x%08lX:", names[i],
                     (unsigned long)(i < 4 ? st->ctrl_func[i]
                                           : st->usb_func[i - 4]));
        sceIoWrite(fd, line, n);
        for (j = 0; j < BB_DIAG_INSNS; j++) {
            n = snprintf(line, sizeof(line), " %08lX", (unsigned long)code[j]);
            sceIoWrite(fd, line, n);
        }
        sceIoWrite(fd, "\n", 1);
    }
    sceIoClose(fd);
}

/* ---- Every frame -------------------------------------------------------- */

static uint32_t from_psp_buttons(u32 b)
{
    static const struct { u32 psp, bb; } map[] = {
        { PSP_CTRL_CROSS, BB_BTN_SOUTH }, { PSP_CTRL_CIRCLE, BB_BTN_EAST },
        { PSP_CTRL_SQUARE, BB_BTN_WEST }, { PSP_CTRL_TRIANGLE, BB_BTN_NORTH },
        { PSP_CTRL_LTRIGGER, BB_BTN_L1 }, { PSP_CTRL_RTRIGGER, BB_BTN_R1 },
        { PSP_CTRL_SELECT, BB_BTN_SELECT }, { PSP_CTRL_START, BB_BTN_START },
        { PSP_CTRL_UP, BB_BTN_UP }, { PSP_CTRL_DOWN, BB_BTN_DOWN },
        { PSP_CTRL_LEFT, BB_BTN_LEFT }, { PSP_CTRL_RIGHT, BB_BTN_RIGHT },
    };
    uint32_t out = 0;
    unsigned i;

    for (i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (b & map[i].psp)
            out |= map[i].bb;
    return out;
}

static void read_input(ui_input *in)
{
    static u32 last_received, last_second;
    SceCtrlData pad;

    in->now_us = sceKernelGetSystemTimeLow();
    memset(&pad, 0, sizeof(pad));
    pad.Lx = pad.Ly = 128;
    sceCtrlPeekBufferPositive(&pad, 1);
    in->buttons = from_psp_buttons(pad.Buttons);
    in->lx = pad.Lx;
    in->ly = pad.Ly;

    in->have_plugin = bbGetStatus(&in->status) == 0;
    if (!in->have_plugin)
        memset(&in->status, 0, sizeof(in->status));

    /* An older plugin doesn't have this function, and then the result of the
     * call means nothing. So look at what it filled in. */
    in->pads.size = 0;
    if (in->have_settings)
        bbGetControllers(&in->pads);
    if (in->pads.size != sizeof(in->pads) || in->pads.count > BB_MAX_PADS)
        memset(&in->pads, 0, sizeof(in->pads));

    if (in->now_us - last_second >= 1000000) {
        /* After a reset of the counters, received is smaller than before. */
        in->rate = in->status.received >= last_received
                       ? in->status.received - last_received
                       : in->status.received;
        last_received = in->status.received;
        last_second = in->now_us;
    }
}

static void show_frame(void)
{
    static int next;
    u32 offset = next ? FRAME_BYTES : 0;
    u32 vram = (u32)sceGeEdramGetAddr() + offset;

    sceKernelDcacheWritebackRange(gfx_buffer, sizeof(gfx_buffer));
    if (sceDmacMemcpy((void *)(vram | 0x40000000), gfx_buffer, FRAME_BYTES) < 0)
        memcpy((void *)(vram | 0x40000000), gfx_buffer, FRAME_BYTES);
    /* Not IMMEDIATE: the PSP refuses that until this format is in use. */
    sceDisplaySetFrameBuf((void *)(vram | 0x40000000), SCREEN_STRIDE,
                          PSP_DISPLAY_PIXEL_FORMAT_8888,
                          PSP_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitVblankStart();
    next = !next;
}

int main(int argc, char *argv[])
{
    static ui_input in;
    char folder[256];

    setup_callbacks();
    sceDisplaySetMode(0, SCREEN_W, SCREEN_H);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    app_folder(folder, sizeof(folder), argc > 0 ? argv[0] : "");
    in.load_error = load_plugin(folder);
    in.own_plugin = in.load_error == 0;

    in.config.size = 0;
    bbGetConfig(&in.config);
    in.have_settings = in.config.size == sizeof(in.config);
    if (in.have_settings)
        bbUseMap(0);    /* so that no setting can make this app unusable */

    read_input(&in);
    if (in.have_plugin)
        write_hook_dump(folder, &in.status);
    else
        in.have_settings = 0;
    ui_init(&in);

    while (g_running) {
        read_input(&in);
        ui_frame(&in);
        show_frame();
        /* The controller doesn't count as activity for the PSP. */
        scePowerTick(PSP_POWER_TICK_ALL);
    }

    ui_exit();
    /* The plugin stays loaded (its hooks can't be removed); leaving restarts
     * the kernel, which unloads it. */
    sceKernelExitGame();
    return 0;
}
