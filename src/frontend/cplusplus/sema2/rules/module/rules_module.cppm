/* the declarations of sema2/rules/module/: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <stdint.h>

module cplusplus:rules_module;

import :internal;
import :context;
import :syntax;

extern "C++" {
#include "modules.h"
} // extern "C++"
