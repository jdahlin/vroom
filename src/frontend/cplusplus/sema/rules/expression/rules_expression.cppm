/* the declarations of sema/rules/expression/: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <array>
#include <optional>
#include <string_view>
#include <stddef.h>
#include <stdint.h>

module cplusplus:rules_expression;

import :internal;
import :context;
import :model;
import :rules_basic;
import :syntax;
import :rules_declaration;

extern "C++" {
#include "builtin-signatures.h"
#include "class-traits.h"
#include "comparison-category.h"
#include "constant-expression.h"
#include "decltype-operand.h"
#include "decltype-type.h"
#include "dump-struct.h"
#include "expressions.h"
#include "lambda-escape.h"
#include "lambda.h"
#include "literal-type.h"
#include "source-location.h"
} // extern "C++"
