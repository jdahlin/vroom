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

template <typename Key, typename Value, typename Hasher = common::Hash<Key>>
using HashMap =
    common::OwnedTable<common::HashMap<Key, Value, Hasher, TableAllocator>>;
template <typename Key, typename Hasher = common::Hash<Key>>
using HashSet =
    common::OwnedTable<common::HashSet<Key, Hasher, TableAllocator>>;
using HashIndex = common::OwnedTable<
    common::BasicHashIndex<common::IndexSlot, TableAllocator>>;

/* the value a HashMap has of the key, if any */
template <typename Key, typename Value, typename Hasher>
Optional<Value> kept_in(const HashMap<Key, Value, Hasher> &map,
                        const std::type_identity_t<Key> &key)
{
    auto kept = map.find(key);
    if (kept == map.end())
        return none_value;
    return kept->second;
}

} // namespace cplusplus
#endif
