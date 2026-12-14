#ifndef VCC_PORT_MSVC_TOOLCHAIN_H
#define VCC_PORT_MSVC_TOOLCHAIN_H
/*
 * Where the MSVC toolchain is installed, as the Developer Command Prompt's vcvars finds it, for a compile
 * that was not started from one (INCLUDE and LIB unset): the Visual Studio (or Build Tools) install from the
 * registry (HKLM\SOFTWARE\Microsoft\VisualStudio\SxS\VS7) or the standard directories, its newest
 * VC\Tools\MSVC version, and the newest Windows 10/11 SDK of the registry's KitsRoot10.  Nothing is found on
 * a host that is not Windows (a cross compile names its headers and libraries with INCLUDE, LIB or options).
 */
#include <stddef.h>

namespace port
{

struct MsvcToolchain {
    char vc[1024];  /* ...\VC\Tools\MSVC\14.xx.yyyyy */
    char sdk[1024]; /* ...\Windows Kits\10 */
    char sdk_version[64];
};

/* false when no Visual Studio with a compiler's headers is installed */
bool msvc_toolchain_find(MsvcToolchain *out);

/* the system include directories of that toolchain (vc include, ucrt, shared, um), in cl's order, and its
   library directories for x64 (vc lib\x64, ucrt\x64, um\x64): each count, `capacity` entries of `bytes` each */
int msvc_include_directories(char (*dirs)[1100], int capacity);
int msvc_library_directories(char (*dirs)[1100], int capacity);

} // namespace port
#endif
