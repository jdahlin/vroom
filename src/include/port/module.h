/*
 * Which executable or shared object holds an address: its path and load
 * address, for the diagnostics' VCC_TRACK_DIAG aid.  <host/module.h>
 * implements it (dladdr; GetModuleHandleEx).
 */
#ifndef VCC_PORT_MODULE_H
#define VCC_PORT_MODULE_H

namespace port
{

struct ModuleOfAddress {
    const char *path; /* valid until the next call on this thread */
    const void *base;
};

} // namespace port
#include <host/module.h>
#endif
