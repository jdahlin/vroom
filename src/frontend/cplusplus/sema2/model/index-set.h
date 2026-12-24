/*
 * index-set.h: which of the program's entities a walk has met: a base
 * class reached along several paths, a function found in several
 * namespaces.  Each is asked for in constant time, however many there are;
 * a few are kept in place, without an allocation.
 */
#pragma once

#include <array>
#include <bit>

#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/optional.h"

namespace cplusplus::sema2
{

template <typename I> class IndexSet
{
  public:
    IndexSet() = default;
    IndexSet(const IndexSet &) = delete;
    IndexSet &operator=(const IndexSet &) = delete;
    bool contains(I index) const
    {
        if (!table.empty())
            return table[place(index)].has_value();
        for (uint32_t i = 0; i < count; i++)
            if (*few[i] == index)
                return true;
        return false;
    }
    /* `index` is in the set from now on; whether it was not before */
    bool insert(I index)
    {
        if (table.empty()) {
            if (contains(index))
                return false;
            if (count < few.size()) {
                few[count++] = index;
                return true;
            }
            rehash(few.size() * 4);
            for (Optional<I> earlier : few)
                table[place(*earlier)] = earlier;
        }
        /* (at most half full: a free place ends each search) */
        if (count * 2 >= table.size())
            grow();
        uint32_t at = place(index);
        if (table[at])
            return false;
        table[at] = index;
        count++;
        return true;
    }

  private:
    /* where `index` is in the table, or the free place it would take */
    uint32_t place(I index) const
    {
        uint32_t mask = static_cast<uint32_t>(table.size()) - 1;
        uint32_t at = (index.hashed() * 0x9e3779b1u) >> shift;
        while (table[at] && !(*table[at] == index))
            at = (at + 1) & mask;
        return at;
    }
    /* an empty table of `room` places, a power of two */
    void rehash(size_t room)
    {
        table.clear();
        for (size_t i = 0; i < room; i++)
            table.append(none_value);
        shift = 32 - static_cast<uint32_t>(std::countr_zero(room));
    }
    void grow()
    {
        OwnedArray<Optional<I>> old = std::move(table);
        rehash(size_t{old.size()} * 2);
        for (Optional<I> earlier : old)
            if (earlier)
                table[place(*earlier)] = earlier;
    }
    std::array<Optional<I>, 8> few;
    OwnedArray<Optional<I>> table;
    uint32_t count = 0;
    uint32_t shift = 0;
};

} // namespace cplusplus::sema2
