/*
 * stable-array.h: the append-only array whose elements never move
 * (common/stable-array.h) with the front end's address space, and the tables
 * of records made of it.
 *
 * Analysis makes types and entities while it holds references to others, so
 * a table that grew with realloc left those references dangling.  The tokens
 * (the parser looks ahead) and the semantic tree's lists (constant evaluation
 * adds nodes) are read the same way.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_STABLE_ARRAY_H
#define VCC_FRONTEND_CPLUSPLUS_STABLE_ARRAY_H

#include <stddef.h>

#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/owned.h"
#include "common/stable-array.h"

namespace cplusplus
{

template <typename T, typename Index = size_t>
using StableArray = common::StableArray<T, Index, port::StableMemory>;

/* a stable_array whose records go by a Ref (record_ref).  A bare number is
   no subscript: a 1-based record number less one would pass for a
   position, so a position is asked for by name (at_index).  The templates
   and instantiations are made while analysis holds references to others,
   so they never move either. */
template <typename T, typename Ref> struct RecordTable : public StableArray<T> {
  public:
    T &operator[](size_t) = delete;
    const T &operator[](size_t) const = delete;
    T &operator[](Ref r)
    {
        return at_index(r.index());
    }
    const T &operator[](Ref r) const
    {
        return at_index(r.index());
    }
    T &at_index(size_t i)
    {
        return StableArray<T>::operator[](i);
    }
    const T &at_index(size_t i) const
    {
        return StableArray<T>::operator[](i);
    }
};

} // namespace cplusplus

#endif
