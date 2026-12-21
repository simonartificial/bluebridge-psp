#include "bb_state.h"

#include <pico/critical_section.h>
#include <pico/time.h>

static critical_section_t g_lock;
static bb_state_t g_state;

static void neutral(bb_state_t* s) {
    s->buttons = 0;
    s->lx = s->ly = s->rx = s->ry = 128;
    s->lt = s->rt = 0;
}

void bb_state_init(void) {
    critical_section_init(&g_lock);
    neutral(&g_state);
    g_state.connected = false;
}

void bb_state_set(const bb_state_t* s) {
    critical_section_enter_blocking(&g_lock);
    uint32_t reports = g_state.reports + 1;
    uint32_t buttons_us = s->buttons != g_state.buttons ? time_us_32() : g_state.buttons_us;
    g_state = *s;
    g_state.connected = true;
    g_state.reports = reports;
    g_state.buttons_us = buttons_us;
    critical_section_exit(&g_lock);
}

void bb_state_disconnected(void) {
    critical_section_enter_blocking(&g_lock);
    neutral(&g_state);
    g_state.connected = false;
    critical_section_exit(&g_lock);
}

void bb_state_get(bb_state_t* out) {
    critical_section_enter_blocking(&g_lock);
    *out = g_state;
    critical_section_exit(&g_lock);
}
