/*
 * Settings, in ms0:/SEPLUGINS/bluebridge.cfg. The BlueBridge app changes
 * them; the plugin reads them each time it starts (XMB, game, PS1 game).
 *
 * The file has one "name=value" per line. Unknown lines are skipped and
 * missing ones keep their default, so files from other versions still work:
 *
 *     ps1_analog=1
 *     standby=1            (BB_STANDBY_*)
 *     map.L3=SELECT        (only the buttons that were changed)
 */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspsdk.h>
#include <stdio.h>
#include <string.h>

#include "bb_internal.h"

#define CONFIG_PATH "ms0:/SEPLUGINS/bluebridge.cfg"

static const char *const g_names[BB_BTN_COUNT] = {
    "SOUTH", "EAST", "WEST", "NORTH", "L1", "R1", "L2", "R2", "L3", "R3",
    "SELECT", "START", "HOME", "UP", "DOWN", "LEFT", "RIGHT",
};

static BBConfig g_config;
static volatile int g_use_map = 1;
/* Not on the stack: a syscall from a user thread only has 2 KB. */
static char g_text[1024];

static void set_defaults(BBConfig *c)
{
    int i;

    memset(c, 0, sizeof(*c));
    c->size = sizeof(*c);
    c->ps1_analog = 1;
    for (i = 0; i < BB_BTN_COUNT; i++)
        c->map[i] = i;
}

static int find_button(const char *name)
{
    int i;

    for (i = 0; i < BB_BTN_COUNT; i++)
        if (strcmp(g_names[i], name) == 0)
            return i;
    return -1;
}

static void parse_line(BBConfig *c, char *line)
{
    char *value = strchr(line, '=');
    int from, to;

    if (!value)
        return;
    *value++ = 0;
    if (strcmp(line, "ps1_analog") == 0) {
        c->ps1_analog = value[0] != '0';
    } else if (strcmp(line, "standby") == 0) {
        if (value[0] >= '0' && value[0] < '0' + BB_STANDBY_COUNT && !value[1])
            c->standby = value[0] - '0';
    } else if (strncmp(line, "map.", 4) == 0) {
        from = find_button(line + 4);
        to = strcmp(value, "NONE") == 0 ? BB_MAP_NONE : find_button(value);
        if (from >= 0 && to >= 0)
            c->map[from] = to;
    }
}

void bb_config_load(void)
{
    SceUID fd;
    char *p = g_text;
    int n;

    set_defaults(&g_config);
    fd = sceIoOpen(CONFIG_PATH, PSP_O_RDONLY, 0777);
    if (fd < 0)
        return;
    n = sceIoRead(fd, g_text, sizeof(g_text) - 1);
    sceIoClose(fd);
    if (n <= 0)
        return;
    g_text[n] = 0;
    while (*p) {
        char *line = p;
        while (*p && *p != '\n' && *p != '\r')
            p++;
        while (*p == '\n' || *p == '\r')
            *p++ = 0;
        parse_line(&g_config, line);
    }
}

static int save(const BBConfig *c)
{
    SceUID fd;
    int i, n, written;

    n = snprintf(g_text, sizeof(g_text), "ps1_analog=%d\nstandby=%d\n",
                 c->ps1_analog, c->standby);
    for (i = 0; i < BB_BTN_COUNT; i++)
        if (c->map[i] != i)
            n += snprintf(g_text + n, sizeof(g_text) - n, "map.%s=%s\n",
                          g_names[i], c->map[i] == BB_MAP_NONE
                                          ? "NONE" : g_names[c->map[i]]);
    fd = sceIoOpen(CONFIG_PATH, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0)
        return fd;
    written = sceIoWrite(fd, g_text, n);
    sceIoClose(fd);
    return written == n ? 0 : -1;
}

void bb_config_get(BBConfig *out)
{
    unsigned int intr = pspSdkDisableInterrupts();
    *out = g_config;
    pspSdkEnableInterrupts(intr);
}

int bb_config_set(const BBConfig *c)
{
    unsigned int intr;
    BBConfig copy = *c;
    int i;

    if (copy.size != sizeof(copy))
        return -1;
    copy.ps1_analog = copy.ps1_analog != 0;
    if (copy.standby >= BB_STANDBY_COUNT)
        return -1;
    for (i = 0; i < BB_BTN_COUNT; i++)
        if (copy.map[i] >= BB_BTN_COUNT && copy.map[i] != BB_MAP_NONE)
            return -1;
    intr = pspSdkDisableInterrupts();
    g_config = copy;
    pspSdkEnableInterrupts(intr);

    if (bb_usb_stick_shared())
        return -1;
    return save(&copy);
}

int bb_config_ps1_analog(void)
{
    return g_config.ps1_analog;
}

int bb_config_standby(void)
{
    return g_config.standby;
}

void bb_config_use_map(int on)
{
    g_use_map = on != 0;
}

u32 bb_config_map(u32 buttons)
{
    u32 out = 0;
    int i;

    if (!g_use_map)
        return buttons;
    for (i = 0; i < BB_BTN_COUNT; i++)
        if ((buttons >> i & 1) && g_config.map[i] != BB_MAP_NONE)
            out |= 1u << g_config.map[i];
    return out;
}
