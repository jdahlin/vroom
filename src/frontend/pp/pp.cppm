/* the module `pp`: what src/include/frontend/pp/pp.h declares (doc/PLAN-modules.md, MO9) */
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
#include <type_traits>
#include "arch/x64/x86features.h"
#include "common/vector.h"
#include "common/attributes.h"
#include "diag/diag.h"
#include "frontend/lex/lex.h"

export module pp;

export extern "C++" {
#include "frontend/pp/pp.h"
#include "frontend/pp/cxx.h"
}
