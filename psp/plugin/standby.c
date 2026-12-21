/*
 * The "screen off" standby: the PSP stays on, with the backlight off and the
 * game paused, so that USB keeps working and the controller can wake it.
 *
 * A game is paused by suspending its threads (all user-mode ones). The
 * plugin's own thread, the USB driver and the rest of the system run in
 * kernel mode and carry on. In the XMB nothing is paused: its threads also
 * handle things like the power switch.
 *
 * A thread can be suspended in the middle of a file access, so nothing here
 * may use the memory stick until the game goes on.
 */
#include <pspinit.h>
#include <pspkernel.h>
#include <string.h>

#include "cfw.h"
#include "bb_internal.h"

/* sceDisplay_driver, firmware 6.60 NIDs (from ARK-4's table). */
#define NID_SET_BRIGHTNESS_660 0x60112E07
#define NID_GET_BRIGHTNESS_660 0x0043973F
/* ThreadManForUser, the same on every firmware. */
#define NID_GET_ID_LIST    0x94416130
#define NID_REFER_STATUS   0x17C1684E
#define NID_SUSPEND_THREAD 0x9944F31F
#define NID_RESUME_THREAD  0x75156E8F

#define ID_LIST_THREAD 1
#define MAX_THREADS 128
#define DEFAULT_BRIGHTNESS 44   /* if the old one isn't known */

static void (*g_set_brightness)(int level, int unk);
static void (*g_get_brightness)(int *level, int *unk);
static int (*g_get_id_list)(int type, SceUID *list, int size, int *count);
static int (*g_refer_status)(SceUID id, SceKernelThreadInfo *info);
static int (*g_suspend)(SceUID id);
static int (*g_resume)(SceUID id);

static int g_on;
static int g_level, g_unk;      /* the brightness before */
static SceUID g_paused[MAX_THREADS];
static int g_paused_count;

static int find_functions(void)
{
    g_set_brightness = (void *)sctrlHENFindFunction(
        "sceDisplay_Service", "sceDisplay_driver", NID_SET_BRIGHTNESS_660);
    g_get_brightness = (void *)sctrlHENFindFunction(
        "sceDisplay_Service", "sceDisplay_driver", NID_GET_BRIGHTNESS_660);
    g_get_id_list = (void *)sctrlHENFindFunction(
        "sceThreadManager", "ThreadManForUser", NID_GET_ID_LIST);
    g_refer_status = (void *)sctrlHENFindFunction(
        "sceThreadManager", "ThreadManForUser", NID_REFER_STATUS);
    g_suspend = (void *)sctrlHENFindFunction(
        "sceThreadManager", "ThreadManForUser", NID_SUSPEND_THREAD);
    g_resume = (void *)sctrlHENFindFunction(
        "sceThreadManager", "ThreadManForUser", NID_RESUME_THREAD);
    return g_set_brightness && g_get_brightness && g_get_id_list &&
           g_refer_status && g_suspend && g_resume;
}

/* Suspend the user-mode threads that aren't yet. Returns how many. */
static int pause_threads(void)
{
    static SceUID ids[MAX_THREADS];
    static SceKernelThreadInfo info;
    int i, count = 0, before = g_paused_count;

    if (g_get_id_list(ID_LIST_THREAD, ids, MAX_THREADS, &count) < 0)
        return 0;
    if (count > MAX_THREADS)
        count = MAX_THREADS;
    for (i = 0; i < count && g_paused_count < MAX_THREADS; i++) {
        memset(&info, 0, sizeof(info));
        info.size = sizeof(info);
        if (g_refer_status(ids[i], &info) < 0 ||
            !(info.attr & PSP_THREAD_ATTR_USER))
            continue;
        /* Fails for one that is already suspended or has ended: those must
         * not be resumed later. */
        if (g_suspend(ids[i]) >= 0)
            g_paused[g_paused_count++] = ids[i];
    }
    return g_paused_count - before;
}

int bb_standby_on(void)
{
    return g_on;
}

int bb_standby_enter(void)
{
    int pass;

    if (g_on)
        return 0;
    if (!find_functions()) {
        bb_log("standby: functions not found");
        return -1;
    }

    g_paused_count = 0;
    if (sceKernelInitKeyConfig() != PSP_INIT_KEYCONFIG_VSH)
        /* Again, for threads that were started meanwhile. */
        for (pass = 0; pass < 4 && pause_threads() > 0; pass++)
            ;

    g_level = g_unk = 0;
    g_get_brightness(&g_level, &g_unk);
    if (g_level <= 0 || g_level > 100)
        g_level = DEFAULT_BRIGHTNESS;
    g_set_brightness(0, 0);
    g_on = 1;
    bb_log("standby: on, %d threads paused, brightness was %d",
           g_paused_count, g_level);
    return 0;
}

void bb_standby_tick(void)
{
    int level = 0, unk = 0;

    if (!g_on)
        return;
    bb_ctrl_stay_awake();
    /* The system can turn it on again by itself. */
    g_get_brightness(&level, &unk);
    if (level != 0)
        g_set_brightness(0, 0);
}

void bb_standby_leave(const char *why)
{
    int i, failed = 0;

    if (!g_on)
        return;
    g_on = 0;
    bb_ctrl_power_tick();
    g_set_brightness(g_level, g_unk);
    for (i = 0; i < g_paused_count; i++)
        if (g_resume(g_paused[i]) < 0)
            failed++;
    bb_log("standby: off (%s), %d threads, %d failed", why, g_paused_count,
           failed);
    g_paused_count = 0;
}
