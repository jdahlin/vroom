/*
 * The identifiers of a translation unit, numbered from 0 in the order first
 * seen: what parsing, analysis and mangling name one by.  Apart from the
 * preprocessor, which only adds to it.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_IDENTIFIER_TABLE_H
#define VCC_FRONTEND_CPLUSPLUS_IDENTIFIER_TABLE_H

#include <cstddef>
#include <cstdint>

#include "frontend/cplusplus/owned.h"

namespace cplusplus
{

class IdentifierTable
{
    struct Entry {
        uint32_t spelling_offset, length, hash;
    };
    OwnedArray<Entry> entries;
    OwnedArray<char> spellings;
    OwnedArray<uint32_t> slots; /* number + 1, 0 free */

  public:
    /* the number of the identifier spelled s[0, n), a new one if not seen */
    uint32_t intern(const char *s, size_t n);
    /* ... of an identifier as written: a universal-character-name names its
       character ([lex.name]) */
    uint32_t intern_written(const char *s, size_t n);
    /* its spelling, NUL terminated; good until the next intern */
    const char *spelling(uint32_t id, size_t *n) const
    {
        *n = entries[id].length;
        return spellings.data() + entries[id].spelling_offset;
    }
    size_t size() const
    {
        return entries.size();
    }
    /* a prefix member starts from the prefix's identifiers */
    void clone_from(const IdentifierTable &base)
    {
        entries.clone_from(base.entries);
        spellings.clone_from(base.spellings);
        slots.clone_from(base.slots);
    }
};

} // namespace cplusplus

#endif
