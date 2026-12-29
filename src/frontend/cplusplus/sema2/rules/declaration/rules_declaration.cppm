/* the declarations of sema2/rules/declaration/: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>
#include <utility>

module cplusplus:rules_declaration;

import :internal;
import :context;
import :syntax;
import :model;

extern "C++" {
#include "atomic-type.h"
#include "attributes.h"
#include "cleanup-attribute.h"
#include "coroutine-definition.h"
#include "decl-specifiers.h"
#include "declaration-place.h"
#include "declaration.h"
#include "declarations.h"
#include "declarator-meaning.h"
#include "enumerations.h"
#include "enumerators.h"
#include "function-definition.h"
#include "functions.h"
#include "nullability.h"
#include "operator-function.h"
#include "placeholder-deduction.h"
#include "simple-type-keywords.h"
#include "static-assert.h"
#include "structured-binding.h"
#include "symbol-pragmas.h"
#include "type-transformation.h"
#include "using-declaration.h"
#include "variables.h"
#include "x86-header-functions.h"
} // extern "C++"
