/* the declarations of sema2/rules/overload/: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <array>
#include <cstdint>
#include <stdint.h>

module cplusplus:rules_overload;

import :internal;
import :context;
import :rules_template;
import :rules_declaration;
import :rules_conversion;
import :model;

extern "C++" {
#include "best-choice.h"
#include "better-function.h"
#include "built-in-candidates.h"
#include "candidate-functions.h"
#include "enable-if.h"
#include "implicit-conversion-sequence.h"
#include "overload-resolution.h"
#include "overloaded-address.h"
#include "user-conversion.h"
} // extern "C++"
