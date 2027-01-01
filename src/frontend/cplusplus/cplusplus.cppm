/* the module `cplusplus`, the C++ front end: what src/include/frontend/cplusplus/ declares for the driver
   and the programs (doc/PLAN-modules.md, MO9) */
module;

#include <optional>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <errno.h>
#include <limits.h>
#include <limits>
#include <setjmp.h>
#include <source_location>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <time.h>
#include <type_traits>
#include <utility>
#include "arch/x64/x86features.h"
#include "common/int128.h"
#include "common/buffer.h"
#include "common/format.h"
#include "common/hash.h"
#include "common/region.h"
#include "common/softfloat.h"
#include "port/job-regions.h"
#include "port/stable-memory.h"
#include "port/stack-guard.h"
#include "common/bytes.h"
#include "common/owned-array.h"
#include "port/page-snapshot.h"
#include "common/asan.h"
#include "common/attributes.h"
#include "common/fail.h"
#include "common/message.h"
#include "diag/warning-choice.h"
#include "diag/warning-policy.h"
#include "common/hash-table.h"
#include "common/stable-array.h"
#include "common/span.h"
#include "frontend/pp/cxx.h"
#include "port/cpu.h"
#include "frontend/cplusplus/c/ast-builder.h"
#include "frontend/cplusplus/c/cc.h"
#include "frontend/pp/pp.h"

export module cplusplus;

export extern "C++" {
#include "frontend/cplusplus/cplusplus.h"
#include "frontend/cplusplus/syntax.h"
#include "frontend/cplusplus/syntax-views.h"
#include "frontend/cplusplus/parse.h"
#include "common/print.h"
#include "frontend/cplusplus/flags.h"
#include "frontend/cplusplus/extensions.h"
#include "frontend/cplusplus/language-features.h"
#include "frontend/cplusplus/module-file.h"
#include "frontend/cplusplus/module-imports.h"
#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/c-front-end.h"
#include "frontend/cplusplus/compile.h"
}
