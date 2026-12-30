/* the analysis' entry point, which the driver calls (doc/PLAN-modules.md, MO9) */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus:sema;

import :internal;
import :context;

extern "C++" {
#include "sema.h"
} // extern "C++"
