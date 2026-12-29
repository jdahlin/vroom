/* the declarations of sema2/rules/class/: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <stdint.h>

module cplusplus:rules_class;

import :internal;
import :context;
import :model;
import :rules_declaration;
import :rules_expression;
import :syntax;

extern "C++" {
#include "abstract-classes.h"
#include "access.h"
#include "anonymous-unions.h"
#include "base-classes.h"
#include "bit-fields.h"
#include "class-completion.h"
#include "classes.h"
#include "constructor-initializer.h"
#include "conversion-functions.h"
#include "defaulted-comparison.h"
#include "deferred-members.h"
#include "friends.h"
#include "local-class.h"
#include "member-lookup.h"
#include "members.h"
#include "special-members.h"
#include "virtual-functions.h"
} // extern "C++"
