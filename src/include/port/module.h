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

/* port::command_first_line(cmd, out, cap): the first line a shell command
 * prints; false if it cannot run or prints nothing (Windows: always false) */
#endif
