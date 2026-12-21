#include "bb_crash.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <hardware/irq.h>
#include <hardware/structs/timer.h>
#include <hardware/sync.h>
#include <hardware/timer.h>
#include <hardware/watchdog.h>
#include <pico/time.h>

#define SAVED_MAGIC 0xBB0C4A55u

// Not cleared at startup. Only valid after a restart by the watchdog.
typedef struct {
    uint32_t magic;
    uint32_t reason;  // BB_RESET_PANIC, BB_RESET_FAULT, or 0: it just stopped
    uint32_t pc;
    uint32_t restarts;
    uint32_t stuck;  // 1 + the number of the core that stopped, 0 = not known
    uint32_t lr;
    uint32_t rate;
    char text[BB_INFO_TEXT];
} saved_t;
static saved_t __uninitialized_ram(g_saved);

static bb_info_packet g_info;
static uint g_alarms[2];  // one per core, only used for its interrupt

void bb_crash_init(void) {
    if (watchdog_enable_caused_reboot() && g_saved.magic == SAVED_MAGIC) {
        g_saved.restarts++;
        g_info.reason = g_saved.reason != 0 ? (uint8_t)g_saved.reason : BB_RESET_HANG;
        g_info.pc = g_saved.pc;
        g_saved.text[BB_INFO_TEXT - 1] = 0;
        memcpy(g_info.text, g_saved.text, BB_INFO_TEXT);
        if (g_info.reason == BB_RESET_HANG && g_saved.stuck != 0) {
            unsigned long rate = g_saved.rate > 9999 ? 9999 : g_saved.rate;
            // Without a pc its interrupts were off, so it couldn't answer.
            snprintf(g_info.text, sizeof(g_info.text), "C%lu %lu/s %08lX", (unsigned long)g_saved.stuck - 1,
                     rate, (unsigned long)g_saved.lr);
        }
    } else {
        g_saved.restarts = 0;
        g_info.reason = BB_RESET_POWER_ON;
    }
    g_info.restarts = g_saved.restarts > 255 ? 255 : (uint8_t)g_saved.restarts;
    g_saved.magic = SAVED_MAGIC;
    g_saved.reason = 0;
    g_saved.pc = 0;
    g_saved.stuck = 0;
    g_saved.lr = 0;
    g_saved.rate = 0;
    memset(g_saved.text, 0, sizeof(g_saved.text));
}

void bb_crash_fill(bb_info_packet* out) {
    uint8_t magic = out->magic, version = out->version;
    *out = g_info;
    out->magic = magic;
    out->version = version;
    out->uptime_s = to_ms_since_boot(get_absolute_time()) / 1000;
}

// ---- A core that hangs ------------------------------------------------------
//
// A core's registers can't be read from the other one, but an interrupt can
// store them. A timer interrupt can be triggered from either core and goes to
// the core that enabled it. It has the highest priority, so it also gets
// through when the core is stuck in another interrupt.

static void __attribute__((used)) on_asked(const uint32_t* stack) {
    hw_clear_bits(&timer_hw->intf, 1u << g_alarms[get_core_num()]);
    g_saved.lr = stack[5];
    g_saved.pc = stack[6];
}

static void __attribute__((naked)) asked_isr(void) {
    __asm volatile(
        "mrs r0, msp\n"
        "ldr r1, =on_asked\n"
        "bx r1\n"
        ".ltorg\n");
}

void bb_crash_watch(void) {
    uint alarm = (uint)hardware_alarm_claim_unused(true);
    uint irq = hardware_alarm_get_irq_num(alarm);
    g_alarms[get_core_num()] = alarm;
    irq_set_exclusive_handler(irq, asked_isr);
    irq_set_priority(irq, PICO_HIGHEST_IRQ_PRIORITY);
    irq_set_enabled(irq, true);
}

void bb_crash_other_stuck(uint32_t rate) {
    uint other = get_core_num() ^ 1;
    g_saved.pc = 0;
    g_saved.lr = 0;
    g_saved.rate = rate;
    g_saved.stuck = 1 + other;
    hw_set_bits(&timer_hw->intf, 1u << g_alarms[other]);
}

void bb_crash_other_ok(void) {
    g_saved.stuck = 0;
    g_saved.pc = 0;
}

// ---- Errors -----------------------------------------------------------------

static void __attribute__((noreturn)) restart(void) {
    watchdog_enable(1, false);
    for (;;)
        tight_loop_contents();
}

// The SDK and TinyUSB call this through panic() (PICO_PANIC_FUNCTION).
void __attribute__((noreturn)) bb_panic(const char* fmt, ...) {
    (void)save_and_disable_interrupts();
    g_saved.reason = BB_RESET_PANIC;
    g_saved.pc = (uint32_t)__builtin_return_address(0);
    if (fmt != NULL) {
        va_list args;
        va_start(args, fmt);
        vsnprintf(g_saved.text, sizeof(g_saved.text), fmt, args);
        va_end(args);
    }
    restart();
}

void __attribute__((noreturn, used)) bb_fault(const uint32_t* stack) {
    g_saved.reason = BB_RESET_FAULT;
    g_saved.pc = stack[6];
    restart();
}

// Replaces the SDK's handler, which stops the core.
void __attribute__((naked)) isr_hardfault(void) {
    __asm volatile(
        "mrs r0, msp\n"
        "ldr r1, =bb_fault\n"
        "bx r1\n"
        ".ltorg\n");
}
