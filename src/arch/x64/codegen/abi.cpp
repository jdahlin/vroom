/* abi.cpp: a place in the frame as an operand. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

CodegenLvalue x64_fr(int64_t off)
{
    return VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueFrame, .align = 8,
                       .offset = off);
}

/* ---------------- the incoming side ---------------- */

/* ---------------- varargs ---------------- */
} // namespace codegen

} // extern "C++"
