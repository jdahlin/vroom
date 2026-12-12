#ifndef VCC_HOST_MODULE_H
#define VCC_HOST_MODULE_H
/* port::module_of_address for Windows: the module that contains the address. */
#include <windows.h>

#include <stddef.h>

namespace port
{

inline bool module_of_address(const void *pc, ModuleOfAddress *out)
{
    static thread_local char path[MAX_PATH];
    HMODULE module = nullptr;

    if (!pc ||
        !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCSTR>(pc), &module) ||
        !GetModuleFileNameA(module, path, MAX_PATH))
        return false;
    out->path = path;
    out->base = module;
    return true;
}

inline bool command_first_line(const char *, char *, size_t)
{
    return false;
}

} // namespace port
#endif
