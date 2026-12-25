/*
 * name-index.h: the declarations of a scope by name (doc/PLAN-sema2.md,
 * "Lookup"): one table for the whole translation unit, keyed by scope and
 * name, whose value is the first declaration of the name in the scope;
 * the rest follow it through DeclarationRecord::same_name, in declaration
 * order.  A lookup in one scope costs a hash and a probe, not a walk of
 * the scope's members, and a small block scope costs no table of its own.
 * Open addressing, linear probing, the room doubled at 3/4 full.
 */
#pragma once

#include <stdint.h>
#include <utility>

#include "../model/index.h"
#include "../model/name.h"
#include "frontend/cplusplus/owned.h"

namespace cplusplus::sema2
{

/* `Declared`: the index of the first declaration of the name there */
template <typename Declared> class RegionNames
{
  public:
    /* the first declaration of `name` in `scope`, if any */
    Optional<Declared> first(ScopeIndex scope, Name name) const
    {
        if (slots.empty())
            return none_value;
        uint32_t mask = slots.size() - 1;
        for (uint32_t at = hash(scope, name) & mask;; at = (at + 1) & mask) {
            const Slot &slot = slots[at];
            if (!slot.first)
                return none_value;
            if (slot.scope == scope && slot.name == name.identifier)
                return slot.first;
        }
    }
    /* `declared` is the first declaration of `name` in `scope` (no other
       is there yet) */
    void add(ScopeIndex scope, Name name, Declared declared)
    {
        if ((used + 1) * 4 > slots.size() * 3)
            grow();
        place({.scope = scope, .name = name.identifier, .first = declared});
        used++;
    }
    /* `declared` in place of the first declaration of `name` in `scope` */
    void replace(ScopeIndex scope, Name name, DeclarationIndex declared)
    {
        uint32_t mask = slots.size() - 1;
        uint32_t at = hash(scope, name) & mask;
        while (!(slots[at].scope == scope) || slots[at].name != name.identifier)
            at = (at + 1) & mask;
        slots[at].first = declared;
    }
    /* the name's bit in a scope's set of the names it may have */
    static uint32_t bit(Name name)
    {
        return uint32_t{1} << (name.identifier * 0x9e3779b1u >> 27);
    }
    /* the slots there is room for (-fcxx-analysis-statistics) */
    uint32_t room() const
    {
        return slots.size();
    }
    uint32_t size() const
    {
        return used;
    }

  private:
    struct Slot {
        ScopeIndex scope;
        uint32_t name = 0;
        /* none: an empty slot */
        Optional<Declared> first;
    };
    static uint32_t hash(ScopeIndex scope, Name name)
    {
        uint64_t key = uint64_t{scope.number} << 32 | name.identifier;
        key *= 0x9e3779b97f4a7c15ULL;
        return static_cast<uint32_t>(key >> 32);
    }
    void place(Slot slot)
    {
        uint32_t mask = slots.size() - 1;
        uint32_t at = hash(slot.scope, Name(slot.name)) & mask;
        while (slots[at].first)
            at = (at + 1) & mask;
        slots[at] = slot;
    }
    void grow()
    {
        OwnedArray<Slot> old = std::move(slots);
        uint32_t room = 64;
        if (!old.empty())
            room = old.size() * 2;
        slots.resize_zeroed(room);
        for (const Slot &slot : old)
            if (slot.first)
                place(slot);
    }
    OwnedArray<Slot> slots;
    uint32_t used = 0;
};
using NameIndex = RegionNames<DeclarationIndex>;
/* [stmt.label]/1: "Labels have their own name space" */
using LabelNames = RegionNames<LabelIndex>;

} // namespace cplusplus::sema2
