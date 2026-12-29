/* the module `obj`: what src/include/obj/obj.h declares (doc/PLAN-modules.md, MO9) */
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
#include "common/hash-table.h"
#include "common/attributes.h"
#include "port/job-regions.h"
#include "common/region.h"
#include "arch/a64/reloc.h"
#include "arch/x64/reloc.h"
#include "common/fail.h"

export module obj;

export extern "C++" {
#include "obj/obj.h"
}
