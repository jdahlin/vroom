/*
 * vir.cppm: the module `vir`, what src/include/vir/ declares (doc/PLAN-modules.md, MO7).
 *
 * The declarations stay the global module's ([module.unit]/7: a linkage-specification
 * attaches to no named module), so `import vir;` and an #include of the headers name the same entities
 * and the symbols are the same.  A file that has both has its #includes first: a compiler
 * need not merge what a header defines after the import.
 *
 * What the headers of vir include themselves is read before the module-declaration; else
 * the module would export it.  Macros are not exported: vir's headers offer none.
 */
module;

#include <array>
#include <bit>
#include <concepts>
#include <cstdint>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <type_traits>
#include <utility>
#include "common/block-arena.h"
#include "common/buffer.h"
#include "common/fail.h"
#include "common/int128.h"
#include "common/literal.h"
#include "common/span.h"
#include "common/vector.h"
#include "port/fd.h"

export module vir;

export extern "C++" {
#include "vir/all.h"
}
