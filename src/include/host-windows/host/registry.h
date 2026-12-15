#ifndef VCC_HOST_REGISTRY_H
#define VCC_HOST_REGISTRY_H
/* host::registry_string for Windows: a REG_SZ value of HKEY_LOCAL_MACHINE's 32-bit view (where the Visual Studio
   and Windows Kits installers write theirs); advapi32 is looked up, so that no import library is needed */
#include <stddef.h>
#include <windows.h>

namespace host
{

inline bool registry_string(const char *key, const char *value, char *out,
                            size_t capacity)
{
    using GetFunction =
        LONG(WINAPI *)(HKEY, LPCSTR, LPCSTR, DWORD, LPDWORD, PVOID, LPDWORD);
    HMODULE advapi = LoadLibraryA("advapi32.dll");
    DWORD size = static_cast<DWORD>(capacity);
    constexpr DWORD ANY_STRING = 0x2;     /* RRF_RT_REG_SZ */
    constexpr DWORD VIEW_32 = 0x00020000; /* RRF_SUBKEY_WOW6432KEY */

    if (!advapi)
        return false;
    auto get = reinterpret_cast<GetFunction>(
        reinterpret_cast<void *>(GetProcAddress(advapi, "RegGetValueA")));
    return get && get(HKEY_LOCAL_MACHINE, key, value, ANY_STRING | VIEW_32,
                      nullptr, out, &size) == ERROR_SUCCESS;
}

} // namespace host
#endif
