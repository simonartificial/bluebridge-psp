// Why the Pico last restarted, kept in RAM across the restart. The PSP shows
// it, because nothing else can: the bridge has no console on USB.
#ifndef BB_CRASH_H
#define BB_CRASH_H

#include "bluebridge_protocol.h"

// First thing in main(), before the watchdog is started.
void bb_crash_init(void);

// Fills in everything but the magic and version.
void bb_crash_fill(bb_info_packet* out);

// Lets the other core find out where this one is stuck. Call it on each core.
void bb_crash_watch(void);

// This core works and the other one doesn't: keep where it is, for after the
// restart. rate: controller reports per second at the moment.
void bb_crash_other_stuck(uint32_t rate);

// The other core works again.
void bb_crash_other_ok(void);

#endif
