/* from the model to VIR: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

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
#include <variant>
// (what :internal and the headers below both read: here, for a second text after the import is an error)
#include "port/fd.h"
#include "common/big-integer.h"
#include "common/buffer.h"
#include "common/literal.h"
#include "frontend/wasm-builtins.h"
#include "frontend/cplusplus/c/ast-builder.h"
#include "port/job-regions.h"

module cplusplus:lower;

import :internal;
import :model;
import :context;

extern "C++" {
#include "vir/all.h"
#include "codegen/x86-stencil.h"
#include "codegen/assembly-code.h"
#include "codegen/atomic-code.h"
#include "codegen/big-integers.h"
#include "codegen/builtin-code.h"
#include "codegen/wide-values.h"
#include "codegen/emit.h"
#include "codegen/lane-operations.h"
#include "codegen/vector-code.h"
#include "codegen/x86-builtins.h"
#include "codegen/initializer-section.h"
#include "frontend/cplusplus/c/cc.h"
#include "frontend/cplusplus/c/ast-builder.h"
#include "obj/obj.h"
#include "back-end.h"
#include "basic-type.h"
#include "big-integers.h"
#include "bit-field-units.h"
#include "complex.h"
#include "debug-information.h"
#include "inline-assembly.h"
#include "linkage.h"
#include "lowering.h"
#include "mangling.h"
#include "microsoft-mangling.h"
#include "microsoft-tables.h"
#include "object-elements.h"
#include "symbol-name.h"
#include "called-builtin.h"
#include "vectors.h"
#include "visibility.h"
#include "vtable-layout.h"
#include "wasm-builtins.h"
#include "x86-builtins.h"
} // extern "C++"
