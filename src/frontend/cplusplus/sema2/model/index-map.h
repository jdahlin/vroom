/*
 * index-map.h: what is kept of one record, or of a pair of records,
 * found by their indexes in constant time: the check an initializer keeps,
 * the variable a function's body has for a pattern's.  Open addressing,
 * linear probing, the room doubled at 3/4 full, as name-index.h.
 */
#pragma once

#include <stdint.h>
#include <utility>

#include "index.h"
#include "frontend/cplusplus/owned.h"

namespace cplusplus::sema2
{

/* `Value`: trivially copyable (an index is best: its Optional needs no
   flag) */
template <typename Value> class IndexMap
{
  public:
    template <typename A> Optional<Value> find(A a) const
    {
        return found(key_of(a));
    }
    template <typename A, typename B> Optional<Value> find(A a, B b) const
    {
        return found(key_of(a, b));
    }
    /* the value kept of `a`, `value` from now on */
    template <typename A> void replace(A a, Value value)
    {
        place(key_of(a), value, true);
    }
    /* the value kept of the pair, `value` from now on */
    template <typename A, typename B> void replace(A a, B b, Value value)
    {
        place(key_of(a, b), value, true);
    }
    /* nothing kept of the pair */
    template <typename A, typename B> void forget(A a, B b)
    {
        if (!slots.empty())
            slots[slot_of(key_of(a, b))].value = none_value;
    }
    /* nothing kept */
    void clear()
    {
        slots.clear();
        used = 0;
    }
    /* `value` kept of the pair, unless one is already */
    template <typename A, typename B> void add(A a, B b, Value value)
    {
        place(key_of(a, b), value, false);
    }

  private:
    struct Slot {
        uint64_t key = 0; /* 0: empty */
        Optional<Value> value;
    };
    template <typename A> static uint64_t key_of(A a)
    {
        return a.number;
    }
    template <typename A, typename B> static uint64_t key_of(A a, B b)
    {
        return uint64_t{a.number} << 32 | b.number;
    }
    static uint32_t hash(uint64_t key)
    {
        return static_cast<uint32_t>((key * 0x9e3779b97f4a7c15ULL) >> 32);
    }
    /* the slot of `key`, or the empty one it goes in */
    uint32_t slot_of(uint64_t key) const
    {
        uint32_t mask = slots.size() - 1;
        uint32_t at = hash(key) & mask;
        while (slots[at].key && slots[at].key != key)
            at = (at + 1) & mask;
        return at;
    }
    Optional<Value> found(uint64_t key) const
    {
        if (slots.empty())
            return none_value;
        return slots[slot_of(key)].value;
    }
    void place(uint64_t key, Value value, bool replacing)
    {
        if ((used + 1) * 4 > slots.size() * 3)
            grow();
        Slot &slot = slots[slot_of(key)];
        /* (a forgotten one has its key still, and no value) */
        if (slot.value && !replacing)
            return;
        used += static_cast<uint32_t>(!slot.key);
        slot = {.key = key, .value = value};
    }
    void grow()
    {
        OwnedArray<Slot> old = std::move(slots);
        uint32_t room = 64;
        if (!old.empty())
            room = old.size() * 2;
        slots.resize_zeroed(room);
        for (const Slot &slot : old)
            if (slot.key)
                slots[slot_of(slot.key)] = slot;
    }
    OwnedArray<Slot> slots;
    uint32_t used = 0;
};

} // namespace cplusplus::sema2
