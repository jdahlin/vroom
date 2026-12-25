/*
 * hash-table.h: the hash tables of common/hash-table.h with the C++ front
 * end's memory: freed at the end of their scope, and counted (owned.h).
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_HASH_TABLE_H
#define VCC_FRONTEND_CPLUSPLUS_HASH_TABLE_H

#include "common/hash-table.h"
#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/owned.h"

namespace cplusplus
{

struct TableAllocator {
    static void *allocate(size_t bytes)
    {
        void *p = heap_malloc(bytes);
        if (!p)
            common::out_of_memory();
        return p;
    }
    static void *allocate_zeroed(size_t bytes)
    {
        void *p = heap_calloc(1, bytes);
        if (!p)
            common::out_of_memory();
        return p;
    }
    static void release(void *p)
    {
        heap_free(p);
    }
};

template <typename Key, typename Value, typename Hasher = common::hash<Key>,
          typename KeyEqual = common::equal_to<Key>>
using unordered_map = common::Owned<
    common::unordered_map<Key, Value, Hasher, KeyEqual, TableAllocator>>;
template <typename Key, typename Hasher = common::hash<Key>,
          typename KeyEqual = common::equal_to<Key>>
using unordered_set =
    common::Owned<common::unordered_set<Key, Hasher, KeyEqual, TableAllocator>>;
using HashIndex =
    common::Owned<common::BasicHashIndex<common::IndexSlot, TableAllocator>>;

/* the value a unordered_map has of the key, if any */
template <typename Key, typename Value, typename Hasher>
Optional<Value> kept_in(const unordered_map<Key, Value, Hasher> &map,
                        const std::type_identity_t<Key> &key)
{
    auto kept = map.find(key);
    if (kept == map.end())
        return none_value;
    return kept->second;
}

} // namespace cplusplus
#endif
