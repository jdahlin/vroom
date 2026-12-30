/*
 * registry.h: the Windows registry, as far as installers say in it where they
 * put things.  On every other system nothing is found.
 */
#ifndef VCC_PORT_REGISTRY_H
#define VCC_PORT_REGISTRY_H

#include <stddef.h>

namespace port
{

/* a string of HKEY_LOCAL_MACHINE's 32-bit view, with a NUL behind it; false:
   there is none, or it is longer than `capacity` */
[[nodiscard]] bool registry_string(const char *key, const char *value,
                                   char *out, size_t capacity);

} // namespace port
#endif
