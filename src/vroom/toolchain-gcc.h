/*
 * toolchain-gcc.h: a GCC installation: crtbegin.o, libgcc and libstdc++.
 *
 * Purpose: how GCC lays itself out is the same on Linux and in MinGW-w64, so
 * both finders ask here.
 * Boundary: the C library around it is the system's, not GCC's.
 */
#ifndef VCC_VROOM_TOOLCHAIN_GCC_H
#define VCC_VROOM_TOOLCHAIN_GCC_H

#include <string_view>

#include "toolchain-search.h"

namespace vroom
{

struct GccInstallation {
    std::string_view directory; /* ".../lib/gcc/TRIPLE/VERSION"; empty: none */
    std::string_view triple;
    std::string_view version;
    /* its C++ headers, and as clang writes them: from `directory`, with dots */
    std::string_view cxx_headers, cxx_headers_shown;
};

/* The newest GCC for one of the triples in the `roots`, which are whole paths.  One that has C++
   headers is preferred to a newer one without: clang 23 takes the newer, says
   that it will not in the future, and then finds no <vector> */
[[nodiscard]] GccInstallation
gcc_find(const ToolchainRequest &request, Search &search,
         common::VspanRange<const std::string_view> roots,
         common::VspanRange<const std::string_view> triples);

} // namespace vroom
#endif
