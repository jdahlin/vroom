#ifndef VCC_HOST_ATTRIBUTES_VCC_H
#define VCC_HOST_ATTRIBUTES_VCC_H
/* vcc is a GNU-style compiler: the compiler-dependent part is the POSIX hosts (GNU spellings). */
#include "../../host-posix/host/attributes.h"
#ifdef _MSC_VER /* (Microsoft's ABI ignores the standard spelling, for any compiler) */
#undef VNO_UNIQUE_ADDRESS
#define VNO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#endif
#endif
