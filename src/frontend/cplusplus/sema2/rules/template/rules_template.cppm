/* the declarations of sema2/rules/template/: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <string_view>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <type_traits>
#include "common/fail.h"

module cplusplus:rules_template;

import :internal;
import :rules_basic;
import :rules_declaration;
import :context;
import :rules_expression;

extern "C++" {
#include "class-deduction.h"
#include "constraint-expressions.h"
#include "constraint-order.h"
#include "implied-checks.h"
#include "specializations.h"
#include "template-arguments.h"
#include "template-declaration.h"
#include "template-parameters.h"
#include "templates.h"
#include "unexpanded-packs.h"
#include "variable-template.h"
} // extern "C++"
