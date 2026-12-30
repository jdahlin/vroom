/*
 * object-symbols.h: the names that an object file defines for others.
 *
 * Purpose: an archive's symbol table, from which a linker picks members.
 * Boundary: knows where each format keeps its symbols and nothing else of it.
 * Every place in the file is checked, so a damaged one is an answer, never a
 * read outside of it.
 */
#ifndef VCC_VROOM_OBJECT_SYMBOLS_H
#define VCC_VROOM_OBJECT_SYMBOLS_H

#include <stdint.h>
#include <string_view>

#include "common/allocator.h"
#include "common/vector.h"
#include "vroom/storage.h"

namespace vroom
{

enum class ObjectReading : uint8_t {
    Read,
    NoObject,   /* another file, which an archive may hold too */
    Damaged,    /* a place in it is outside of it */
    Unsupported /* an object of a kind that is not read here */
};

/* Appends the names in the file's order.  They point into `file`; those that
   are not written out there (an import's) are made in `storage` */
[[nodiscard]] ObjectReading
object_symbols_read(std::string_view file, Storage &storage,
                    common::Owned<common::vector<std::string_view>> &to);

} // namespace vroom
#endif
