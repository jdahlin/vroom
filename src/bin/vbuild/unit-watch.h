// What a compile that goes on from an added -include file has to be told to
// be the compile without it (boundary-server.cpp, "Added").
#pragma once

#include "frontend/cplusplus/prefix-fact.h"

namespace vbuild
{

// For the one compile of this process.  `missed` is called when its result is
// not that of the compile alone, with a word for why and the file or macro,
// and does not return
cplusplus::PrefixWatch *unit_watch(void (*missed)(const char *why,
                                                  const char *what));

} // namespace vbuild
