/* the module `ld`: what src/include/ld/ld.h declares (doc/PLAN-modules.md, MO9) */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <errno.h>
#include <limits.h>
#include <optional>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <type_traits>
#include <string_view>
#include <variant>
#include "port/fd.h"
#include "common/attributes.h"
#include "common/hash-table.h"
#include "common/message.h"
#include "common/span.h"
#include "port/file.h"

export module ld;

export extern "C++" {
#include "ld/ld.h"
#include "ld/link-host.h"
#include "ld/link-options.h"
#include "ld/usage.h"
}
