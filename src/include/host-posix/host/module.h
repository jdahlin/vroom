#ifndef VCC_HOST_MODULE_H
#define VCC_HOST_MODULE_H
/* port::module_of_address for POSIX: dladdr. */
#include <dlfcn.h>
#include <stdio.h>
#include <stddef.h>

namespace port
{

inline bool module_of_address(const void *pc, ModuleOfAddress *out)
{
    Dl_info di;

    if (!pc || !dladdr(pc, &di))
        return false;
    out->path = di.dli_fname;
    out->base = di.dli_fbase;
    return true;
}

inline bool command_first_line(const char *cmd, char *out, size_t cap)
{
    FILE *f = popen(cmd, "r");
    bool ok = f && fgets(out, static_cast<int>(cap), f);

    if (f)
        pclose(f);
    return ok;
}

} // namespace port
#endif
