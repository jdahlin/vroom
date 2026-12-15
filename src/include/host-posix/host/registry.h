#ifndef VCC_HOST_REGISTRY_H
#define VCC_HOST_REGISTRY_H
/* host::registry_string where there is no registry: nothing is found */
#include <stddef.h>

namespace host
{

inline bool registry_string(const char *, const char *, char *, size_t)
{
    return false;
}

} // namespace host
#endif
