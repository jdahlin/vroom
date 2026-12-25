/*
 * The identifiers of a translation unit, numbered from 0 in the order first
 * seen: what parsing, analysis and mangling name one by.  Apart from the
 * preprocessor, which only adds to it.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_IDENTIFIER_TABLE_H
#define VCC_FRONTEND_CPLUSPLUS_IDENTIFIER_TABLE_H

#include <array>
#include <cstddef>
#include <cstdint>

#include "frontend/cplusplus/hash-table.h"
#include "frontend/cplusplus/owned.h"

namespace cplusplus
{

class IdentifierTable
{
    struct Entry {
        uint32_t spelling_offset, length;
    };
    OwnedArray<Entry> entries;
    OwnedArray<char> spellings;
    HashIndex index; /* of entries, by spelling */
    /* OPTIMIZATION: the numbers of the names met last, by the preprocessor's
       id of their spelling (common/intern.h; 0: a free entry), so that few
       uses of a name hash it again.  A fixed size: an array by id would grow
       with every name of every header */
    struct Recent {
        uint32_t id, number;
    };
    static constexpr size_t recent_count = 1024;
    std::array<Recent, recent_count> recent{};

  public:
    /* the number of the identifier spelled s[0, n), a new one if not seen */
    uint32_t intern(const char *s, size_t n);
    /* ... of an identifier as written: a universal-character-name names its
       character ([lex.name]) */
    uint32_t intern_written(const char *s, size_t n);
    /* ... whose spelling, s[0, n), the preprocessor interned as id */
    uint32_t intern_written(uint32_t id, const char *s, size_t n)
    {
        Recent &known = recent[id % recent_count];
        if (known.id != id)
            known = {.id = id, .number = intern_written(s, n)};
        return known.number;
    }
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
        index.clone_from(base.index);
    }
};

} // namespace cplusplus

#endif
