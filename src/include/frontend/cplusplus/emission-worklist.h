#ifndef VCC_CPLUSPLUS_EMISSION_WORKLIST_H
#define VCC_CPLUSPLUS_EMISSION_WORKLIST_H

/*
 * The unit's emission order (doc/PLAN-cxx-emit.md U4): functions that wait
 * for a use are defined once something used them, which may use further
 * ones, until none is left; the others have no code.  Structor variants
 * that are made once called follow the same way.  Both lowerings drive
 * their definitions through this one class, so the order of the symbols in
 * the object is decided here.
 *
 * The order is that of a repeated scan of the waiting list from its start:
 * a pass defines the used entries in the order they were put there, one
 * marked during the pass at a later place in it too, one at an earlier place
 * in the next pass.  Two heaps of positions give that order without
 * rescanning the list, so a chain of n uses costs n log n, not n squared.
 */

#include <algorithm>
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* the positions of a list that are ready (used and not yet defined), the
   smallest first; `cursor` is where the current pass is, so a position from
   it on is for this pass and an earlier one for the next */
class ReadyPositions
{
    /* a min-heap: the smallest position at the front */
    static bool after(uint32_t a, uint32_t b)
    {
        return a > b;
    }

  public:
    void add(uint32_t position)
    {
        OwnedArray<uint32_t> *heap = &later;
        if (position >= cursor)
            heap = &current;
        heap->append(position);
        std::push_heap(heap->data(), heap->data() + heap->size(), after);
    }
    bool empty() const
    {
        return current.size() == 0 && later.size() == 0;
    }
    /* the next position to define, false when none is left */
    bool next(uint32_t &position)
    {
        if (current.size() == 0) {
            if (later.size() == 0)
                return false;
            std::swap(current, later);
            cursor = 0;
        }
        uint32_t *h = current.data();
        std::pop_heap(h, h + current.size(), after);
        position = h[current.size() - 1];
        current.resize(current.size() - 1);
        cursor = position + 1;
        return true;
    }
    /* a new drain starts at the front of the list: every position still
       waiting is for the first pass of it, those kept for "the next pass"
       of the last drain too */
    void restart()
    {
        cursor = 0;
        for (uint32_t position : later)
            current.append(position);
        later.clear();
        std::make_heap(current.data(), current.data() + current.size(), after);
    }

  private:
    OwnedArray<uint32_t> current, later;
    uint32_t cursor = 0;
};

class EmissionWorklist
{
  public:
    /* a use made e's symbol */
    void use(EntityIndex e)
    {
        cover(used_flags, e);
        if (used_flags[e])
            return;
        used_flags[e] = 1;
        cover(waiting_slot, e);
        if (waiting_slot[e])
            waiting_ready.add(waiting_slot[e] - 1);
    }
    bool used(EntityIndex e) const
    {
        return e.index() < used_flags.size() && used_flags[e];
    }

    /* e waits for a use: false if it is waiting already.  Not for one
       already used (it is defined at once) */
    bool wait(EntityIndex e)
    {
        cover(waiting_slot, e);
        if (waiting_slot[e])
            return false;
        waiting.append(e);
        waiting_slot[e] = static_cast<uint32_t>(waiting.size());
        return true;
    }
    /* whether a waiting function is used and not yet defined */
    bool waiting_used() const
    {
        return !waiting_ready.empty();
    }
    /* defines each waiting function that is used, until no used one is
       left; define(e) returns false to stop (a refusal).  A definition may
       make further functions wait and mark more used. */
    template <class Define> bool drain_waiting(Define define)
    {
        waiting_ready.restart();
        uint32_t position;
        while (waiting_ready.next(position)) {
            EntityIndex e = waiting[position];
            waiting_slot[e] = 0;
            waiting[position] = EntityIndex{};
            if (!define(e))
                return false;
        }
        return true;
    }

    /* a structor whose complete object variant is made once wanted */
    void queue_variant(EntityIndex e)
    {
        cover(variant_slot, e);
        if (variant_slot[e])
            return;
        structors.append(e);
        variant_slot[e] = static_cast<uint32_t>(structors.size());
        if (variant_wanted(e))
            variants_ready.add(variant_slot[e] - 1);
    }
    /* e's complete object variant has a symbol now: wanted */
    void want_variant(EntityIndex e)
    {
        cover(wanted_flags, e);
        if (wanted_flags[e])
            return;
        wanted_flags[e] = 1;
        cover(variant_slot, e);
        if (variant_slot[e])
            variants_ready.add(variant_slot[e] - 1);
    }
    bool variants_wanted() const
    {
        return !variants_ready.empty();
    }
    /* defines the complete object variant of each queued structor that is
       wanted, until none is left; a definition may queue more */
    template <class Define> bool drain_variants(Define define)
    {
        variants_ready.restart();
        uint32_t position;
        while (variants_ready.next(position)) {
            EntityIndex e = structors[position];
            variant_slot[e] = 0;
            structors[position] = EntityIndex{};
            if (!define(e))
                return false;
        }
        return true;
    }

  private:
    template <class T>
    static void cover(OwnedArray<T, EntityIndex> &a, EntityIndex e)
    {
        while (a.size() <= e.index())
            a.append(0);
    }
    bool variant_wanted(EntityIndex e) const
    {
        return e.index() < wanted_flags.size() && wanted_flags[e];
    }
    OwnedArray<uint8_t, EntityIndex> used_flags, wanted_flags;
    /* by entity: its position + 1 in the list, 0 if not in it now */
    OwnedArray<uint32_t, EntityIndex> waiting_slot, variant_slot;
    OwnedArray<EntityIndex> waiting, structors;
    ReadyPositions waiting_ready, variants_ready;
};

} // namespace cplusplus

#endif
