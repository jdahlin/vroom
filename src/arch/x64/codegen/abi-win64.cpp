/* abi-win64.cpp: the registers of the Microsoft x64 convention's first four positions (PLAN-win64.md WIN2); the rest of
   both conventions is arch/x64/vir/calling-convention.cpp's. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include "common/literal.h"

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

static std::array<const uint8_t, 4> x64w_gpr = {Rcx, Rdx, R8, R9};

int x64w_argreg(int i)
{
    return x64w_gpr[static_cast<size_t>(i)];
}

} // namespace codegen

} // extern "C++"
