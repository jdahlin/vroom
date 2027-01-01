/* what the files share: tokens, syntax, macros and the parser (doc/PLAN-modules.md, MO9) */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <limits>
#include <optional>
#include <setjmp.h>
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

module rust:internal;

extern "C++" {
// (what the files share of vcc's: an importer of the partition sees the names, not the macros)
#include "vir/all.h"
#include "frontend/rust/compile.h"
#include "port/fd.h"
#include "port/memory.h"
#include "codegen/emit.h"
#include "common/span.h"
#include "common/constant-arithmetic.h"
#include "common/bytes.h"
#include "codegen/x86-stencil.h"
#include "codegen/lane-operations.h"
#include "common/softfloat.h"
#include "common/owned-array.h"
#include "port/process.h"
#include "common/digest.h"
#include "frontend/lex/lex.h"
#include "frontend/pp/pp.h"
#include "common/hash.h"
#include "port/file.h"
#include "port/path.h"
#include "common/vector.h"
#include "codegen/gen.h"
#include "common/block-arena.h"
#include "common/int128.h"
#include "common/hash-table.h"
#include "common/attributes.h"
#include "port/stack-guard.h"
#include "frontend/cplusplus/c/ast-builder.h"
#include "common/region.h"
#include "library-memory.h"
#include "features.h"
#include "intrinsics.h"
#include "syntax.h"
#include "assembly.h"
#include "lints.h"
#include "stability.h"
#include "unit.h"
#include "library-image.h"
#include "attribute-places.h"
#include "escapes.h"
#include "macros.h"
#include "parser.h"
#include "macro-program.h"
#include "macro-server.h"
#include "macro-answers.h"
} // extern "C++"
