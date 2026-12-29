/* the declarations of sema2/rules/initialization/: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <stdint.h>

module cplusplus:rules_initialization;

import :internal;
import :context;
import :rules_expression;
import :rules_overload;
import :syntax;

extern "C++" {
#include "dangling.h"
#include "initialization.h"
} // extern "C++"
