/*
 * The functions BlueBridge uses from the custom firmware (ARK-4).
 *
 * Declared here instead of using the SDK of the custom firmware, which is GPL:
 * BlueBridge has the MIT licence. cfw_imports.S has their IDs.
 */
#ifndef BB_CFW_H
#define BB_CFW_H

#include <pspkernel.h>
#include <psploadcore.h>

/* Called for each module that is about to start. */
typedef int (*bb_module_handler)(SceModule *mod);

/* Address of a function by module, library and ID, or 0. */
unsigned int sctrlHENFindFunction(const char *module, const char *library,
                                  unsigned int nid);

/* Sets the handler and returns the previous one, which must be called too. */
bb_module_handler sctrlHENSetStartModuleHandler(bb_module_handler handler);

/* Makes changed code visible to the CPU. */
void sctrlFlushCache(void);

#endif
