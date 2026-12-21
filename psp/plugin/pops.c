/*
 * L2, R2 and the sticks in PS1 games.
 *
 * The PSP has no L2 and R2, so they can't go through sceCtrl like the other
 * buttons. In analog mode, which starts with the first input from the
 * controller (a setting, see config.c), the game sees a DualShock with its Analog light on: both
 * sticks, L3 and R3. In digital mode (L3 + R3 switches), for games that don't
 * support that, the left stick acts as the D-pad, whatever the Assign Buttons
 * setting does with the PSP's own stick.
 *
 * PS1 games run in the "pops" module, which reads the PSP's buttons with
 * sceCtrlPeekBufferNegative, converts them (using the game's Assign Buttons
 * setting) and stores them as a PS1 pad's button halfword.
 * This adds the extra buttons right after that store.
 *
 * The store is in the delay slot of a jump that follows the sceCtrl call:
 *
 *     jal  sceCtrlPeekBufferNegative
 *     ...
 *     j    <end>
 *     sh   $s1, 0($s0)          ($s0 = the PS1 pad)
 *
 * The jump is redirected to a few instructions in user memory that add the
 * input from g_extra and then jump to <end>. That code also runs for
 * the second PS1 pad, for which pops doesn't call sceCtrl. So the sceCtrl
 * hook sets g_extra->state on every call, and the added code clears it once
 * used.
 *
 * The PS1 pad in pops: buttons at 0, right stick x, y at 2, left stick x, y
 * at 4, controller type at 0x22 and its number of data bytes at 0x23.
 *
 * If pops doesn't look like this, nothing is changed: L2 and R2 act as L and
 * R, and the stick as the PSP's stick, as in PSP games.
 *
 * How pops handles its pad was documented by ste2425's POPS-Analog
 * (https://github.com/ste2425/POPS-Analog). No code is taken from it.
 */
#include <pspinit.h>
#include <pspkernel.h>
#include <pspsdk.h>
#include <string.h>

#include "cfw.h"
#include "bb_internal.h"

#define NID_PEEK_NEG 0xC152080A

/* PS1 pad buttons, 0 = pressed. */
#define PS1_L3    0x0002
#define PS1_R3    0x0004
#define PS1_UP    0x0010
#define PS1_RIGHT 0x0020
#define PS1_DOWN  0x0040
#define PS1_LEFT  0x0080
#define PS1_L2 0x0100
#define PS1_R2 0x0200

/* How far from the centre (of 128) the stick must be to press the D-pad. */
#define STICK_THRESHOLD 48

#define SEARCH_BYTES 0x200          /* from the sceCtrl call to the store */
#define INSN_SH_S1_S0 0xA6110000    /* sh $s1, 0($s0) */

#define CODE_WORDS 32               /* two 64-byte cache lines */

#define BLOCK_SIZE (CODE_WORDS * 4 + 64)

#define TYPE_ANALOG 0x0673          /* type 0x73, 6 data bytes */
#define SWITCH_US 1000000

enum { STATE_NONE, STATE_BUTTONS, STATE_ALL };

/* In user memory. write_code() uses these offsets. */
struct extra {
    u32 state;                      /* 0: what to change, STATE_* */
    u32 pad;                        /* 4: address of the pad, from pops */
    u32 keep;                       /* 8: buttons to leave as they are */
    u16 right, left;                /* 12, 14: sticks, x | y << 8 */
    u16 type;                       /* 16: type | data bytes << 8 */
};

static bb_module_handler g_previous;
static volatile struct extra *g_extra;  /* NULL = not installed */
static int g_analog;                /* the mode, once g_digital_type_known */
static int g_digital_type_known;
static u16 g_digital_type;          /* what pops had before analog mode */

static u32 encode_jump(u32 op, u32 target)
{
    return op << 26 | (target & 0x0FFFFFFF) >> 2;
}

/* Address of the module's import stub for a function, or 0. */
static u32 find_import(SceModule *mod, const char *library, u32 nid)
{
    u32 p = (u32)mod->stub_top;
    u32 end = p + mod->stub_size;

    while (p < end) {
        SceLibraryStubTable *lib = (SceLibraryStubTable *)p;
        int i;

        if (lib->len == 0)
            break;
        if (lib->libname && strcmp(lib->libname, library) == 0)
            for (i = 0; i < lib->stubcount; i++)
                if (((u32 *)lib->nidtable)[i] == nid)
                    return (u32)lib->stubtable + i * 8;
        p += lib->len * 4;
    }
    return 0;
}

static u32 find_call(u32 start, u32 end, u32 func)
{
    u32 insn = encode_jump(3, func);    /* jal */
    u32 a;

    for (a = start; a < end; a += 4)
        if (_lw(a) == insn)
            return a;
    return 0;
}

static u32 find_store_jump(u32 start, u32 end)
{
    u32 a;

    for (a = start; a + 4 < end; a += 4)
        if (_lw(a) >> 26 == 2 && _lw(a + 4) == INSN_SH_S1_S0)
            return a;
    return 0;
}

/* The code that changes the pad, with $s0 = the pad. Does nothing unless
 * extra->state is set, and clears it. Uses $t0-$t2, saved on the stack. */
static void write_code(u32 *c, u32 extra, u32 end)
{
    u32 hi = (extra + 0x8000) >> 16;
    u32 lo = extra & 0xFFFF;

    *c++ = 0x27BDFFF0;                  /* addiu $sp, $sp, -16 */
    *c++ = 0xAFA80000;                  /* sw    $t0, 0($sp) */
    *c++ = 0xAFA90004;                  /* sw    $t1, 4($sp) */
    *c++ = 0xAFAA0008;                  /* sw    $t2, 8($sp) */
    *c++ = 0x3C080000 | hi;             /* lui   $t0, %hi(extra) */
    *c++ = 0x25080000 | lo;             /* addiu $t0, $t0, %lo(extra) */
    *c++ = 0x8D0A0000;                  /* lw    $t2, 0($t0)    state */
    *c++ = 0x1140000F;                  /* beqz  $t2, done */
    *c++ = 0xAD000000;                  /*  sw   $zero, 0($t0) */
    *c++ = 0xAD100004;                  /* sw    $s0, 4($t0)    pad */
    *c++ = 0x254AFFFF;                  /* addiu $t2, $t2, -1 */
    *c++ = 0x11400007;                  /* beqz  $t2, buttons   STATE_BUTTONS */
    *c++ = 0x00000000;                  /*  nop */
    *c++ = 0x9509000C;                  /* lhu   $t1, 12($t0)   right stick */
    *c++ = 0xA6090002;                  /* sh    $t1, 2($s0) */
    *c++ = 0x9509000E;                  /* lhu   $t1, 14($t0)   left stick */
    *c++ = 0xA6090004;                  /* sh    $t1, 4($s0) */
    *c++ = 0x95090010;                  /* lhu   $t1, 16($t0)   type */
    *c++ = 0xA6090022;                  /* sh    $t1, 0x22($s0) */
                                        /* buttons: */
    *c++ = 0x96090000;                  /* lhu   $t1, 0($s0) */
    *c++ = 0x8D0A0008;                  /* lw    $t2, 8($t0)    keep */
    *c++ = 0x012A4824;                  /* and   $t1, $t1, $t2 */
    *c++ = 0xA6090000;                  /* sh    $t1, 0($s0) */
                                        /* done: */
    *c++ = 0x8FA80000;                  /* lw    $t0, 0($sp) */
    *c++ = 0x8FA90004;                  /* lw    $t1, 4($sp) */
    *c++ = 0x8FAA0008;                  /* lw    $t2, 8($sp) */
    *c++ = encode_jump(2, end);         /* j     end */
    *c++ = 0x27BD0010;                  /*  addiu $sp, $sp, 16 */
}

/* The log is the only way to see why it failed on another pops version. */
static void log_code(u32 start, u32 end)
{
    u32 a;

    for (a = start; a + 12 < end; a += 16)
        bb_log("%08lX: %08lX %08lX %08lX %08lX", (unsigned long)a,
               (unsigned long)_lw(a), (unsigned long)_lw(a + 4),
               (unsigned long)_lw(a + 8), (unsigned long)_lw(a + 12));
}

static void patch_pops(SceModule *mod)
{
    u32 text = mod->text_addr;
    u32 text_end = text + mod->text_size;
    u32 stub, call, limit, jump, end;
    SceUID block;
    u32 *code;

    stub = find_import(mod, "sceCtrl", NID_PEEK_NEG);
    call = stub ? find_call(text, text_end, stub) : 0;
    if (!call) {
        bb_log("PS1 L2/R2: sceCtrl call not found (stub %08lX)",
               (unsigned long)stub);
        return;
    }
    limit = call + SEARCH_BYTES;
    if (limit > text_end)
        limit = text_end;
    jump = find_store_jump(call + 4, limit);
    end = jump ? (jump & 0xF0000000) | (_lw(jump) & 0x03FFFFFF) << 2 : 0;
    if (end < text || end >= text_end) {
        bb_log("PS1 L2/R2: button store not found after %08lX",
               (unsigned long)call);
        log_code(call, limit);
        return;
    }

    /* The input goes in a cache line of its own, after the code. */
    block = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER,
                                          "BlueBridgePS1", PSP_SMEM_Low,
                                          BLOCK_SIZE, NULL);
    if (block < 0) {
        bb_log("PS1 L2/R2: no memory %08X", block);
        return;
    }
    code = sceKernelGetBlockHeadAddr(block);
    memset(code, 0, BLOCK_SIZE);
    write_code(code, (u32)(code + CODE_WORDS), end);
    _sw(encode_jump(2, (u32)code), jump);
    sctrlFlushCache();
    g_extra = (volatile struct extra *)(code + CODE_WORDS);
    bb_log("PS1 L2/R2: installed at %08lX", (unsigned long)jump);
}

static int on_module_start(SceModule *mod)
{
    if (mod && !g_extra && strcmp(mod->modname, "pops") == 0)
        patch_pops(mod);
    return g_previous ? g_previous(mod) : 0;
}

void bb_pops_init(void)
{
    if (sceKernelInitKeyConfig() == PSP_INIT_KEYCONFIG_POPS) {
        /* Set now, so that the start isn't reported as a mode change. */
        g_analog = bb_config_ps1_analog();
        g_previous = sctrlHENSetStartModuleHandler(on_module_start);
    }
}

int bb_pops_active(void)
{
    return g_extra != NULL;
}

int bb_pops_analog(void)
{
    return g_analog;
}

/* Eight equal directions: a second direction is added when the stick is
 * more than 22.5 degrees (a slope of about 5/12) from the first one. */
static u32 stick_to_dpad(int x, int y)
{
    int ax, ay;
    u32 pressed = 0;

    x -= 128;
    y -= 128;
    ax = x < 0 ? -x : x;
    ay = y < 0 ? -y : y;
    if (ax < STICK_THRESHOLD && ay < STICK_THRESHOLD)
        return 0;
    if (ax * 12 > ay * 5)
        pressed |= x < 0 ? PS1_LEFT : PS1_RIGHT;
    if (ay * 12 > ax * 5)
        pressed |= y < 0 ? PS1_UP : PS1_DOWN;
    return pressed;
}

/* 1 if a pad could be at this address: in user memory or in the scratchpad,
 * where pops on 6.60 (PSP-2000) keeps it (0x00013C00). */
static int is_user_data(u32 a)
{
    u32 addr = a & 0x3FFFFFFF;

    if (a & 1)
        return 0;
    return (addr >= 0x08800000 && addr < 0x0C000000 - 0x24) ||
           (a >= 0x00010000 && a < 0x00014000 - 0x24);
}

/* Before the pad's type is changed for the first time, remember what pops
 * had, for digital mode. The pad's address comes from the code in pops. */
static void read_digital_type(void)
{
    static int failed;
    u32 pad = g_extra->pad;
    u16 type;

    if (g_digital_type_known || failed || !pad)
        return;
    if (!is_user_data(pad)) {
        failed = 1;
        g_analog = 0;
        bb_log("PS1 analog: bad pad address %08lX", (unsigned long)pad);
        return;
    }
    type = *(volatile u16 *)(pad + 0x22);
    if (!type)
        return;             /* not set up yet */
    g_digital_type = type;
    g_digital_type_known = 1;
    bb_log("PS1 analog: pad at %08lX, digital type %04X, analog %s",
           (unsigned long)pad, type, g_analog ? "on" : "off");
}

/* L3 + R3 held for a second switches between analog and digital, like the
 * Analog button on a real DualShock. */
static void check_switch(int held)
{
    static u32 since;
    static int was_held, done;
    u32 now = sceKernelGetSystemTimeLow();

    if (!held) {
        was_held = 0;
        return;
    }
    if (!was_held) {
        was_held = 1;
        done = 0;
        since = now;
    }
    if (done || now - since < SWITCH_US)
        return;
    done = 1;

    if (!g_digital_type_known)
        return;
    g_analog = !g_analog;
    bb_log("PS1 analog: %s", g_analog ? "on" : "off");
}

void bb_pops_set_input(const bb_input_packet *in)
{
    u32 pressed = 0;
    u32 b = in ? in->buttons : 0;
    int analog;

    if (!g_extra)
        return;
    /* Without a controller the game keeps the pad pops gives it. */
    if (in)
        read_digital_type();
    check_switch(bb_usb_switch_held());
    analog = g_analog && g_digital_type_known;

    if (b & BB_BTN_L2)
        pressed |= PS1_L2;
    if (b & BB_BTN_R2)
        pressed |= PS1_R2;
    if (analog) {
        if (b & BB_BTN_L3)
            pressed |= PS1_L3;
        if (b & BB_BTN_R3)
            pressed |= PS1_R3;
    } else if (in && !(b & (BB_BTN_UP | BB_BTN_DOWN | BB_BTN_LEFT |
                            BB_BTN_RIGHT))) {
        /* The D-pad wins, so opposite directions are never both pressed. */
        pressed |= stick_to_dpad(in->lx, in->ly);
    }
    g_extra->keep = 0xFFFF & ~pressed;

    if (analog && in) {
        g_extra->right = in->rx | in->ry << 8;
        g_extra->left = in->lx | in->ly << 8;
    } else {
        g_extra->right = g_extra->left = 0x8080;    /* centre */
    }
    g_extra->type = analog ? TYPE_ANALOG : g_digital_type;
    /* The type is left alone until the controller is first used; after that
     * it is always written, in digital mode to put the original back. */
    g_extra->state = g_digital_type_known ? STATE_ALL : STATE_BUTTONS;
}
