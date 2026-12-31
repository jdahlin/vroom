/* the module `rust`, the Rust front end: what src/include/frontend/rust/ declares (doc/PLAN-modules.md, MO9) */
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
#include "frontend/pp/pp.h"

export module rust;

export extern "C++" {
#include "frontend/rust/compile.h"
}
