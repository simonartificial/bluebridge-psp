/*
 * Small event log, written to ms0:/SEPLUGINS/bluebridge.log.
 *
 * Events are queued in RAM (safe from any thread and from hooks) and
 * written by the USB thread with bb_log_flush(). Never flush while the
 * memory stick is shared with a PC (USB mode): the caller only flushes
 * while BlueBridge itself holds the USB port.
 */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspsdk.h>
#include <stdio.h>
#include <string.h>

#include "bb_internal.h"

#define LOG_PATH   "ms0:/SEPLUGINS/bluebridge.log"
#define LOG_SLOTS  64
#define LOG_TEXT   BB_LOG_TEXT
#define LOG_MAX_SIZE (64 * 1024)   /* start over when the file gets big */

struct entry {
    u32 time_ms;
    char text[LOG_TEXT];
};

static struct entry g_ring[LOG_SLOTS];
static volatile unsigned int g_head;   /* next slot to write */
static volatile unsigned int g_tail;   /* next slot to flush */
static volatile unsigned int g_dropped;
static int g_started;

void bb_log_text(const char *text)
{
    unsigned int intr;

    intr = pspSdkDisableInterrupts();
    if (g_head - g_tail >= LOG_SLOTS) {
        g_dropped++;
    } else {
        struct entry *e = &g_ring[g_head % LOG_SLOTS];
        e->time_ms = sceKernelGetSystemTimeLow() / 1000;
        strncpy(e->text, text, LOG_TEXT - 1);
        e->text[LOG_TEXT - 1] = 0;
        g_head++;
    }
    pspSdkEnableInterrupts(intr);
}

int bb_log_pending(void)
{
    return g_head != g_tail;
}

void bb_log_flush(void)
{
    char line[LOG_TEXT + 24];
    SceUID fd;
    int flags = PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND;
    SceIoStat st;

    if (!bb_log_pending())
        return;
    if (!g_started) {
        /* One file per boot of the XMB or a game would be lost between
         * reboots, so append, but start over when it gets large. */
        if (sceIoGetstat(LOG_PATH, &st) >= 0 && st.st_size > LOG_MAX_SIZE)
            flags = PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC;
    }
    fd = sceIoOpen(LOG_PATH, flags, 0777);
    if (fd < 0)
        return;
    if (!g_started) {
        static const char sep[] = "----\n";
        sceIoWrite(fd, sep, sizeof(sep) - 1);
        g_started = 1;
    }
    while (g_tail != g_head) {
        struct entry *e = &g_ring[g_tail % LOG_SLOTS];
        int n = snprintf(line, sizeof(line), "%8lu %s\n",
                         (unsigned long)e->time_ms, e->text);
        sceIoWrite(fd, line, n);
        g_tail++;
    }
    if (g_dropped) {
        int n = snprintf(line, sizeof(line), "(%u events dropped)\n",
                         g_dropped);
        sceIoWrite(fd, line, n);
        g_dropped = 0;
    }
    sceIoClose(fd);
}
