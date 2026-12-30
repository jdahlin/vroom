/* the module `as`: what src/include/as/as.h declares (doc/PLAN-modules.md, MO9) */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <limits>
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <type_traits>
#include <utility>
#include "common/message.h"
#include "obj/obj.h"

export module as;

export extern "C++" {
#include "as/as.h"
}
