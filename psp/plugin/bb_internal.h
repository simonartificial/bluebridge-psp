#ifndef BB_INTERNAL_H
#define BB_INTERNAL_H

#include <psptypes.h>

#include "bluebridge.h"

/* ---- usb.c ---- */

/* Start and stop the USB driver. Start never fails outright: a setup
 * error is recorded in the status for the app to show. */
void bb_usb_start(void);
void bb_usb_stop(void);

/* Snapshot of the status. Safe to call from any thread. */
void bb_usb_get_status(BBStatus *out);
void bb_usb_reset_counters(void);
/* Record the hook state, and the hook diagnostics from diag if not NULL. */
void bb_usb_set_hook_state(int hook, const BBStatus *diag);

/* 1 while the memory stick may be shared with a PC (USB mode). */
int bb_usb_stick_shared(void);

/* Paired controllers, see bluebridge.h. out must be valid. */
void bb_usb_get_controllers(BBControllers *out);
int bb_usb_forget_controller(const BBController *c);

/* 1 while L3 and R3 are both held on the controller, whatever they are
 * mapped to. */
int bb_usb_switch_held(void);

/* Latest external input, with the button map applied. Returns 1 if it is current (a packet arrived in
 * the last 100 ms), else 0. Fast enough to call from the sceCtrl hook. */
int bb_usb_peek_input(bb_input_packet *out);

/* ---- config.c ---- */

void bb_config_load(void);
void bb_config_get(BBConfig *out);
/* Checks, uses and saves the settings. 0 or < 0. */
int bb_config_set(const BBConfig *c);
int bb_config_ps1_analog(void);
int bb_config_standby(void);
void bb_config_use_map(int on);
/* What the pressed buttons (BB_BTN_*) act as. */
u32 bb_config_map(u32 buttons);

/* ---- log.c ---- */

/* Queue a line for ms0:/SEPLUGINS/bluebridge.log (any thread). The
 * kernel's C library has snprintf but no vsnprintf, hence the macro. */
#include <stdio.h>
#define BB_LOG_TEXT 72
void bb_log_text(const char *text);
#define bb_log(...)                                  \
    do {                                             \
        char bb_log_buf_[BB_LOG_TEXT];               \
        snprintf(bb_log_buf_, sizeof(bb_log_buf_), __VA_ARGS__); \
        bb_log_text(bb_log_buf_);                    \
    } while (0)
int bb_log_pending(void);
/* Write the queued lines. Only while the memory stick isn't shared with
 * a PC (USB mode). */
void bb_log_flush(void);

/* ---- hook.c ---- */

/* Address of ARK-4's sctrlHENHijackFunction, or 0 (then own trampolines). */
u32 bb_hook_hijack_func(void);
/* Target of a "j" instruction at stub (a resolved import stub), or 0. */
u32 bb_hook_jump_target(u32 stub);
/* 1 if func can be hooked safely. */
int bb_hook_can_install(u32 func);
/* Redirect func to hook; *orig is set to call the original. 0 or < 0.
 * Can't be undone. */
int bb_hook_install(u32 func, void *hook, void **orig);
/* Number of hooks installed. */
int bb_hook_count(void);

/* ---- ctrl.c ---- */

/* Find the sceCtrl functions and fill the diagnostic fields of diag.
 * Returns an enum BBHook value. */
int bb_ctrl_init(BBStatus *diag);
/* Hook them. Returns BB_HOOK_INSTALLED(_OWN) or < 0. Can't be undone. */
int bb_ctrl_install(void);
/* 1 if all the given PSP buttons are held (reads the PSP's own input). */
int bb_ctrl_psp_buttons_held(u32 buttons);
/* Press or release the system buttons (HOME) through the controller
 * driver's button emulation. in == NULL releases them. USB thread only. */
void bb_ctrl_update_system_buttons(const bb_input_packet *in);
/* 1 while a system button is emulated (it must be released on timeout). */
int bb_ctrl_system_buttons_held(void);
/* Tell the PSP there is user activity, so it doesn't dim or sleep. */
void bb_ctrl_power_tick(void);
/* Ask the PSP to go to sleep, as with its power switch. Returns before it
 * does; a game can delay it. < 0 if that isn't possible. */
int bb_ctrl_sleep(void);
/* Keep the PSP from going to sleep by itself, without turning the screen on. */
void bb_ctrl_stay_awake(void);
/* The PSP's own buttons that are pressed, not the controller's. */
u32 bb_ctrl_own_buttons(void);
/* Changes each time the PSP wakes up, < 0 if not known. */
int bb_ctrl_resume_count(void);

/* ---- standby.c (USB thread only) ---- */

/* Pause the game and turn the screen off. 0, or < 0 if it isn't possible. */
int bb_standby_enter(void);
/* 1 while in standby. Don't use the memory stick then. */
int bb_standby_on(void);
/* Call about once a second while in standby. */
void bb_standby_tick(void);
void bb_standby_leave(const char *why);

/* ---- pops.c ---- */

/* In PS1 games: prepare to add L2, R2 and the sticks once the emulator
 * (pops) starts. */
void bb_pops_init(void);
/* 1 if that worked, so sceCtrl shouldn't get them. */
int bb_pops_active(void);
/* 1 while the PS1 pad is in analog mode. */
int bb_pops_analog(void);
/* Input for the PS1 pad pops is about to update, NULL if there is none. Call
 * each time pops reads the PSP's buttons. */
void bb_pops_set_input(const bb_input_packet *in);

#endif
