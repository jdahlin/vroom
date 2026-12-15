#ifndef VCC_PORT_MSVC_TOOLCHAIN_H
#define VCC_PORT_MSVC_TOOLCHAIN_H
/*
 * Where the MSVC toolchain is installed, as the Developer Command Prompt's vcvars finds it, for a compile
 * that was not started from one (INCLUDE and LIB unset): the Visual Studio (or Build Tools) install from the
 * registry (HKLM\SOFTWARE\Microsoft\VisualStudio\SxS\VS7) or the standard directories, its newest
 * VC\Tools\MSVC version, and the newest Windows 10/11 SDK of the registry's KitsRoot10.  Nothing is found on
 * a host that is not Windows (a cross compile names its headers and libraries with INCLUDE, LIB or options).
 */
#include <array>
#include <stddef.h>

namespace port
{

struct MsvcToolchain {
    std::array<char, 1024> vc = {};  /* ...\VC\Tools\MSVC\14.xx.yyyyy */
    std::array<char, 1024> sdk = {}; /* ...\Windows Kits\10 */
    std::array<char, 64> sdk_version = {};
};

/* a directory's name, and a list of up to eight */
using MsvcPath = std::array<char, 1100>;
using MsvcPaths = std::array<MsvcPath, 8>;

/* false when no Visual Studio with a compiler's headers is installed */
bool msvc_toolchain_find(MsvcToolchain *out);

/* the system include directories of that toolchain (vc include, ucrt, shared, um), in cl's order, and its
   library directories for x64 (vc lib\x64, ucrt\x64, um\x64): each the count written to `dirs` */
size_t msvc_include_directories(MsvcPaths &dirs);
size_t msvc_library_directories(MsvcPaths &dirs);

} // namespace port
#endif
