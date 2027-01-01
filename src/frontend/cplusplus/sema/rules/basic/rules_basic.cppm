/* the declarations of sema/rules/basic/: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <array>
#include <stdint.h>
#include <type_traits>
#include "frontend/spelling.h"

module cplusplus:rules_basic;

import :internal;
import :syntax;
import :context;
import :model;

extern "C++" {
#include "allocation-functions.h"
#include "argument-dependent-lookup.h"
#include "available.h"
#include "dependent-base-lookup.h"
#include "function-name.h"
#include "linkage.h"
#include "main-function.h"
#include "name-lookup.h"
#include "qualified-lookup.h"
#include "spelling.h"
#include "translation-unit.h"
#include "usual-deallocation.h"
#include "written-type.h"
} // extern "C++"
