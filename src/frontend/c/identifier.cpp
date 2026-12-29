/* vcc front end: spelling of an interned identifier */
module;

#include <stdint.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

const char *identifier_name(uint32_t id, int *len)
{
    *len = static_cast<int>(port::intern_ents[id].len);
    return port::intern_ents[id].s;
}
int identifier_length(uint32_t id)
{
    return static_cast<int>(port::intern_ents[id].len);
}
const char *identifier_string(uint32_t id)
{
    return port::intern_ents[id].s;
}

} // namespace cc

} // extern "C++"
