/* escapes.h: what is between the quotes of a literal (escapes.cpp) */
#pragma once

#include "unit.h"

namespace rust
{

struct LiteralForm {
    /* 'a' and b'a': one of them */
    bool is_one = false;
    /* b'a' and b"a": no character that is no byte */
    bool of_bytes = false;
    bool is_raw = false;
    /* c"a": no NUL */
    bool is_c = false;
};

/* the bytes that `inside` is, whose first is at `at`; a character's value.
   What it may not have is reported, and is_wrong set. */
uint32_t unescaped(Unit &unit, std::string_view inside, Location at,
                   const LiteralForm &form, OwnedArray<uint8_t> &bytes,
                   bool &is_wrong);

/* the one at `from` in `text`, decoded from UTF-8, which is moved past it */
uint32_t next_character(std::string_view text, size_t &from);

} // namespace rust
