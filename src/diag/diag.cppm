/* the module `diag`: what src/include/diag/diag.h declares (doc/PLAN-modules.md, MO9) */
module;

#include <string_view>
#include <array>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include "common/attributes.h"
#include "common/buffer.h"
#include "common/region.h"
#include "frontend/lex/lex.h"

export module diag;

export extern "C++" {
#include "diag/diag.h"
#include "diag/warning-choice.h"
#include "diag/warning-policy.h"
}
