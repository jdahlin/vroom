#ifndef VCC_HOST_ATTRIBUTES_H
#define VCC_HOST_ATTRIBUTES_H
#include "host/posix.h" /* (what a module unit, which has no forced include, sees of it) */
/*
 * The compiler attributes of vcc's own declarations, for MSVC:
 * common/attributes.h is the interface, this is one of its two
 * implementations (include/host-posix/host/attributes.h is the other).  A hint
 * MSVC has no spelling for (a format check, a non-null promise) is empty.
 */
#include <sal.h>

/* an empty member takes no room (MSVC ignores the standard spelling, to keep its ABI) */
#define VNO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#define VNOINLINE __declspec(noinline)
#define VALWAYS_INLINE __forceinline
#define VCOLD
#define VHIDDEN
#define VCODE_ALIGN64
#define VNORETURN __declspec(noreturn)
#define VUNUSED
#define VFORMAT(fmt, args)
#define VUSE _Check_return_
#define VLIFETIMEBOUND
#define VNONNULL(...)
#define VNONNULL_ALL
#define VRETNONNULL
#endif
