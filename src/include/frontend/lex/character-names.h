/*
 * character-names.h: the characters of Unicode by name.
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace lex
{

/* the character whose name or name alias is `name`; UINT32_MAX: none */
uint32_t code_point_of_unicode_name(const char *name, size_t n);

} // namespace lex
