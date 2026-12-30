/* the typed grammar views: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <array>
#include <stdint.h>

module cplusplus:syntax;

import :internal;

extern "C++" {
#include "lambda-expression.h"
#include "new-expression.h"
#include "packs.h"
#include "syntax.h"
} // extern "C++"
