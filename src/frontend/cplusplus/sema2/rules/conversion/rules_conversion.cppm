/* the declarations of sema2/rules/conversion/: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <stdint.h>

module cplusplus:rules_conversion;

import :internal;
import :context;

extern "C++" {
#include "composite-types.h"
#include "standard-conversions.h"
} // extern "C++"
