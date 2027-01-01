/* the handles of sema's model and the tables and records behind them: every header of model/ and storage/, for the
   module's files (doc/PLAN-modules.md, MO9).  One partition: storage/model-inline.h defines the handles' inline
   functions, and an inline function is defined where it is used ([basic.def.odr]/12). */
module;

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <stddef.h>
#include <stdint.h>
#include <type_traits>
#include <utility>
#include "common/fail.h"

module cplusplus:model;

import :internal;

extern "C++" {
#include "model/assembly.h"
#include "model/class.h"
#include "model/closure.h"
#include "model/constant-value.h"
#include "model/declaration.h"
#include "model/enumeration.h"
#include "model/expression.h"
#include "model/function.h"
#include "model/handle.h"
#include "model/index-set.h"
#include "model/index.h"
#include "model/instantiation.h"
#include "model/iterator.h"
#include "model/label.h"
#include "model/location.h"
#include "model/lookup.h"
#include "model/name.h"
#include "model/namespace.h"
#include "model/scope.h"
#include "model/source-location.h"
#include "model/statement.h"
#include "model/subobject-initializers.h"
#include "model/template.h"
#include "model/type-trait.h"
#include "model/type.h"
#include "model/variable.h"
#include "model/wasm-builtin-table.h"
#include "storage/constant-address.h"
#include "storage/expression-shape.h"
#include "storage/member-pointer-value.h"
#include "storage/model-inline.h"
#include "storage/module-units.h"
#include "storage/specialization-keys.h"
#include "storage/deduced-functions.h"
#include "storage/storage.h"
#include "storage/table.h"
#include "storage/type-interner.h"
#include "storage/wide-constants.h"
} // extern "C++"
