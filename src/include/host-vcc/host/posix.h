#ifndef VCC_HOST_VCC_POSIX_H
#define VCC_HOST_VCC_POSIX_H
/* vcc's own build for Windows (include/host-vcc first, then host-windows): MinGW-w64's runtime has most POSIX
   names, only what it lacks; MSVC's has none, host-windows/host/posix.h has the rest. */
#ifdef __MINGW32__
#include <host/posix-missing.h>
#else
#include "../../host-windows/host/posix.h"
#endif
#endif
