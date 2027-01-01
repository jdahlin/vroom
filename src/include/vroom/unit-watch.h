// What a compile that goes on from an added -include file has to be told to
// be the compile without it (boundary-server.cpp, "Added").
#pragma once

#include <string_view>

#include "frontend/cplusplus/prefix-fact.h"

namespace vroom
{

// For the one compile of this process.  `missed` is called when its result is
// not that of the compile alone, with a word for why and the file or macro,
// and does not return.  `any_order`: a directory whose headers mean the same
// whatever was declared before them, as those of a C++ library have to: what
// they look up is not held against what came later.  It outlives the compile
cplusplus::PrefixWatch *unit_watch(void (*missed)(const char *why,
                                                  const char *what),
                                   std::string_view any_order = {});

} // namespace vroom
