/* the module `codegen`: what src/include/codegen/emit.h and pass-order.h declare (doc/PLAN-modules.md, MO9) */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstdint>
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <type_traits>
#include "frontend/cplusplus/c/cc.h"
#include "common/vector.h"

export module codegen;

export extern "C++" {
#include "codegen/emit.h"
#include "codegen/pass-order.h"
}
