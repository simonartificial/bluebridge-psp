/*
 * BlueBridge PSP plugin: module entry points and exported API.
 *
 * The plugin presents a custom USB device, receives input packets, and
 * feeds them into the PSP's controller input (ctrl.c). It is loaded either
 * by ARK-4 from SEPLUGINS/PLUGINS.TXT (in the XMB and in games) or by the
 * BlueBridge app.
 *
 * Holding L while the plugin starts turns BlueBridge off until the next
 * start (for example to use the XMB's USB connection mode).
 */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspinit.h>
#include <pspsdk.h>
#include <string.h>

#include "bb_internal.h"

PSP_MODULE_INFO("BlueBridge", PSP_MODULE_KERNEL, 0, 2);

static int g_disabled;

/* User-mode RAM (cached and uncached views). Pointers from a user-mode
 * caller must fall inside it, so the caller can't make the plugin write
 * into kernel memory. */
static int is_user_range(const void *p, unsigned int size)
{
    unsigned int a = (unsigned int)p & 0x3FFFFFFF;
    unsigned int top = (unsigned int)p >> 30;

    if (top != 0 && top != 1)   /* 0x0xxxxxxx cached, 0x4xxxxxxx uncached */
        return 0;
    return a >= 0x08000000 && a + size <= 0x0C000000 && a + size > a;
}

int bbGetStatus(BBStatus *out)
{
    BBStatus s;

    if (!is_user_range(out, sizeof(*out)))
        return -1;
    bb_usb_get_status(&s);
    memcpy(out, &s, sizeof(s));
    return 0;
}

int bbResetCounters(void)
{
    bb_usb_reset_counters();
    return 0;
}

int bbGetConfig(BBConfig *out)
{
    BBConfig c;

    if (!is_user_range(out, sizeof(*out)))
        return -1;
    bb_config_get(&c);
    memcpy(out, &c, sizeof(c));
    return 0;
}

int bbSetConfig(const BBConfig *config)
{
    BBConfig c;
    u32 k1;
    int ret;

    if (!is_user_range(config, sizeof(*config)))
        return -1;
    memcpy(&c, config, sizeof(c));
    k1 = pspSdkSetK1(0);    /* the file functions get kernel pointers */
    ret = bb_config_set(&c);
    pspSdkSetK1(k1);
    return ret;
}

int bbUseMap(int on)
{
    bb_config_use_map(on);
    return 0;
}

int bbGetControllers(BBControllers *out)
{
    if (!is_user_range(out, sizeof(*out)))
        return -1;
    bb_usb_get_controllers(out);
    return 0;
}

int bbForgetController(const BBController *controller)
{
    BBController c;

    if (!is_user_range(controller, sizeof(*controller)))
        return -1;
    memcpy(&c, controller, sizeof(c));
    return bb_usb_forget_controller(&c);
}

static const char *mode_name(void)
{
    switch (sceKernelInitKeyConfig()) {
    case PSP_INIT_KEYCONFIG_VSH:  return "XMB";
    case PSP_INIT_KEYCONFIG_POPS: return "PS1 game";
    default:                      return "game";
    }
}

int module_start(SceSize args, void *argp)
{
    static BBStatus diag;
    int hook = bb_ctrl_init(&diag);

    bb_config_load();
    if (bb_ctrl_psp_buttons_held(PSP_CTRL_LTRIGGER)) {
        g_disabled = 1;
        bb_usb_set_hook_state(BB_HOOK_DISABLED, &diag);
        return 0;
    }

    bb_log("BlueBridge %s start: ctrl hook %d, hijack %08lX, emulation %08lX",
           mode_name(),
           hook, (unsigned long)diag.hijack_func,
           (unsigned long)diag.emulation_func);
    bb_usb_start();
    if (hook == BB_HOOK_READY)
        hook = bb_ctrl_install();
    if (hook == BB_HOOK_INSTALLED || hook == BB_HOOK_INSTALLED_OWN)
        bb_pops_init();
    bb_usb_set_hook_state(hook, &diag);
    bb_log("ctrl hook result %d", hook);
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    /* The sceCtrl hook can't be removed, so the code it jumps to must stay
     * loaded: refuse to stop. (Exiting to the XMB reboots the kernel,
     * which clears everything anyway.) */
    if (bb_hook_count() > 0)
        return 1;
    if (!g_disabled)
        bb_usb_stop();
    return 0;
}
