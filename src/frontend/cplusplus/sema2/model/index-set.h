/*
 * index-set.h: which of the program's entities a walk has met: a base
 * class reached along several paths, a function found in several
 * namespaces.  Each is asked for in constant time, however many there are;
 * a few are kept in place, without an allocation.
 */
#pragma once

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
            return table.contains(index.hashed());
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
            for (Optional<I> earlier : few)
                table.insert((*earlier).hashed());
        }
        return table.insert(index.hashed()).second;
    }

  private:
    /* (`{}`, here and at other members of this module's classes: GCC 14
       fails internally on a member that a constructor in another unit
       initializes by default, when a third has its type's constructor) */
    std::array<Optional<I>, 8> few{};
    /* (of `few`; all are in the table when it has any) */
    uint32_t count = 0;
    unordered_set<uint32_t> table;
};

} // namespace cplusplus::sema2
