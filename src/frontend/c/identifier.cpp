/* vcc front end: spelling of an interned identifier */
#include "cc-internal.h"

namespace cc
{

CC_PRIVATE const char *identifier_name(uint32_t id, int *len)
{
    *len = static_cast<int>(common::intern_ents[id].len);
    return common::intern_ents[id].s;
}
CC_PRIVATE int identifier_length(uint32_t id)
{
    return static_cast<int>(common::intern_ents[id].len);
}
CC_PRIVATE const char *identifier_string(uint32_t id)
{
    return common::intern_ents[id].s;
}

} // namespace cc
