/* Physical files behind translation-unit locations, before #line remapping. */
#pragma once
#include "frontend/lex/lex.h"

namespace pp
{
struct Context;
const lex::File *physical_source(const Context *p, uint32_t location,
                                 uint32_t *offset);
} // namespace pp
