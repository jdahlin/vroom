/* from the checked bodies to VIR (doc/PLAN-modules.md, MO9) */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module rust:lower;

import :internal;
import :check;

extern "C++" {
#include "object.h"
#include "lower.h"
} // extern "C++"
