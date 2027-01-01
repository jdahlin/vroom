/* the declarations of sema/rules/statement/: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <stdint.h>

module cplusplus:rules_statement;

import :internal;
import :context;
import :syntax;
import :rules_declaration;

extern "C++" {
#include "assembly-checks.h"
#include "flow-warnings.h"
#include "range-for.h"
#include "statements.h"
#include "thread-safety.h"
} // extern "C++"
