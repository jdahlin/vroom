/* types, and what checks bodies and lifetimes (doc/PLAN-modules.md, MO9) */
module;

#include <array>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <string_view>
#include <utility>

module rust:check;

import :internal;

extern "C++" {
#include "types.h"
#include "program.h"
#include "suspended.h"
#include "checker.h"
#include "regions.h"
#include "flow.h"
#include "lifetimes.h"
} // extern "C++"
