/* registry.cpp: the Windows registry (port/registry.h). */
#include "port/registry.h"

#include "host/registry.h"

namespace port
{

bool registry_string(const char *key, const char *value, char *out,
                     size_t capacity)
{
    return ::host::registry_string(key, value, out, capacity);
}

} // namespace port
