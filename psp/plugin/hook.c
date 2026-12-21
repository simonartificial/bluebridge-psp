/*
 * Function hooking, shared by ctrl.c (sceCtrl) and usb.c (sceUsb).
 *
 * Uses ARK-4's sctrlHENHijackFunction when ARK-4 exports it (stackable,
 * the official way). It is looked up at run time, not imported, so older
 * ARK-4 builds still load the plugin; there an own trampoline is used:
 *
 * the first two instructions of the function are copied into a trampoline
 * followed by a jump back to the third, and replaced with a jump to the
 * hook. Calling the trampoline runs the original function. That is safe
 * as long as neither copied instruction is a PC-relative branch, and the
 * second one isn't a jump (its delay slot would be our jump back). A jump
 * in the first one (for example an earlier hook by ARK-4) is fine: it is
 * absolute and its delay slot is copied with it.
 *
 * Hooks can't be undone: the plugin must stay loaded once one is in.
 */
#include <pspkernel.h>
#include <pspsdk.h>

#include "cfw.h"
#include "bb_internal.h"

#define NID_HIJACK 0xDB39A3EC   /* sctrlHENHijackFunction */
#define MIPS_NOP   0x00000000
#define MAX_HOOKS  8

/* Storage that ARK-4 fills in and keeps using, 32 bytes for each hook. */
typedef u32 patch_t[8];
typedef void (*hijack_t)(patch_t *patch, void *func, void *hook,
                         void **orig);

static hijack_t g_hijack;
static int g_looked_up;
static int g_count;
static patch_t g_patch[MAX_HOOKS];
static u32 g_tramp[MAX_HOOKS][4] __attribute__((aligned(16)));

u32 bb_hook_hijack_func(void)
{
    if (!g_looked_up) {
        g_hijack = (hijack_t)sctrlHENFindFunction("SystemControl",
                                                  "SystemCtrlForKernel",
                                                  NID_HIJACK);
        g_looked_up = 1;
    }
    return (u32)g_hijack;
}

static int is_relative_branch(u32 insn)
{
    u32 op = insn >> 26;

    if (op == 1 || (op >= 4 && op <= 7) || (op >= 20 && op <= 23))
        return 1;                         /* REGIMM, beq..bgtz, beql..bgtzl */
    if ((op == 16 || op == 17 || op == 18) && ((insn >> 21) & 0x1F) == 8)
        return 1;                         /* bc0/bc1/bc2 f/t */
    return 0;
}

static int is_jump(u32 insn)
{
    u32 op = insn >> 26;

    if (op == 2 || op == 3)
        return 1;                         /* j, jal */
    if (op == 0 && ((insn & 0x3F) == 8 || (insn & 0x3F) == 9))
        return 1;                         /* jr, jalr */
    return 0;
}

static u32 encode_j(u32 target)
{
    return 0x08000000 | ((target & 0x0FFFFFFF) >> 2);
}

u32 bb_hook_jump_target(u32 stub)
{
    u32 insn;

    if (!stub)
        return 0;
    insn = _lw(stub);
    if ((insn >> 26) != 2)                /* not a j */
        return 0;
    return ((stub + 4) & 0xF0000000) | ((insn & 0x03FFFFFF) << 2);
}

int bb_hook_can_install(u32 func)
{
    u32 a, b;

    if (!func || g_count >= MAX_HOOKS)
        return 0;
    if (bb_hook_hijack_func())
        return 1;
    a = _lw(func);
    b = _lw(func + 4);
    return !is_relative_branch(a) && !is_relative_branch(b) && !is_jump(b);
}

int bb_hook_install(u32 func, void *hook, void **orig)
{
    unsigned int intr;
    int i;

    if (!bb_hook_can_install(func))
        return -1;
    i = g_count++;

    if (bb_hook_hijack_func()) {
        g_hijack(&g_patch[i], (void *)func, hook, orig);
        sctrlFlushCache();
        return 0;
    }

    /* With interrupts off no other thread can run half-patched code. */
    intr = pspSdkDisableInterrupts();
    g_tramp[i][0] = _lw(func);
    g_tramp[i][1] = _lw(func + 4);
    g_tramp[i][2] = encode_j(func + 8);
    g_tramp[i][3] = MIPS_NOP;
    *orig = g_tramp[i];
    _sw(encode_j((u32)hook), func);
    _sw(MIPS_NOP, func + 4);
    sctrlFlushCache();
    pspSdkEnableInterrupts(intr);
    return 0;
}

int bb_hook_count(void)
{
    return g_count;
}
