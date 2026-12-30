/* the module `cc`, the C front end: what src/include/frontend/cplusplus/c/ declares (doc/PLAN-modules.md, MO9) */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstdint>
#include <limits>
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
#include <utility>
#include "frontend/pp/pp.h"
#include "arch/x64/tuning.h"
#include "arch/x64/x86features.h"
#include "common/span.h"
#include "frontend/ast.h"
#include "frontend/cplusplus/c/builtin-ids.h"
#include "common/constant-arithmetic.h"
#include "frontend/lex/lex.h"

export module cc;

export extern "C++" {
#include "frontend/cplusplus/c/cc.h"
#include "frontend/cplusplus/c/unit.h"
#include "frontend/cplusplus/c/ast-builder.h"
#include "frontend/cplusplus/c/constant-operations.h"
#include "frontend/cplusplus/c/os-log.h"
}
