/* from the checked bodies to VIR (doc/PLAN-modules.md, MO9) */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>
#include <utility>

module rust:lower;

import :internal;
import :check;

extern "C++" {
#include "library-object.h"
#include "object.h"
#include "lower.h"
} // extern "C++"
