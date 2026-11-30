/* vcc front end: spelling of an interned identifier */
#include "cc-internal.h"

CC_PRIVATE const char *cc_identifier_name(uint32_t id, int *len)
{
    *len = static_cast<int>(common::intern_ents[id].len);
    return common::intern_ents[id].s;
}
CC_PRIVATE int cc_identifier_length(uint32_t id)
{
    return static_cast<int>(common::intern_ents[id].len);
}
CC_PRIVATE const char *cc_identifier_string(uint32_t id)
{
    return common::intern_ents[id].s;
}
