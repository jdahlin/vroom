/*
 * vtable-slots.cpp: the primary base class of a class, whose virtual table
 * it extends ([abi:class-types] I), and the slots of its virtual functions
 * ([abi:vtable-components]).  Context records both.
 */
#include "class-layout.h"
#include "overriders.h"

namespace cplusplus::sema2
{

/* `v` is a base class subobject's primary base along `c`'s chain of
   primary bases */
static bool primary_chain_has(Class c, Class v)
{
    auto shared = c.primary_virtual_base();
    return shared && Declaration(*shared) == Declaration(v);
}

/* [abi:class-types] I, the primary base of `c`: its first non-virtual
   dynamic base in declaration order; without one the first nearly empty
   virtual base, depth first, that is no other base's primary base
   already, or else the first of them */
Optional<PrimaryBase> primary_base_of(Class c, uint64_t pointer_size)
{
    for (BaseClass base : c.bases())
        if (!base.virtual_ && base.base.is_dynamic())
            return PrimaryBase{.base = base.base};
    Optional<PrimaryBase> first;
    for (BaseClass each : c.virtual_bases()) {
        Class v = each.base;
        /* (nearly empty: its virtual table pointer alone) */
        if (!v.is_dynamic() || v.nonvirtual_size() != pointer_size)
            continue;
        if (!first)
            first = PrimaryBase{.base = v, .virtual_ = true};
        bool indirect = false;
        for (BaseClass other : c.virtual_bases())
            indirect =
                indirect || (!(Declaration(other.base) == Declaration(v)) &&
                             primary_chain_has(other.base, v));
        for (BaseClass other : c.bases())
            indirect =
                indirect || (!(Declaration(other.base) == Declaration(v)) &&
                             primary_chain_has(other.base, v));
        if (!indirect)
            return PrimaryBase{.base = v, .virtual_ = true};
    }
    return first;
}

/* the virtual function of a primary base of `c` that `f` overrides, whose
   slot is its own too */
static Optional<Function> shares_slot(Class c, Function f)
{
    for (auto base = c.primary_base(); base; base = base->primary_base())
        for (Declaration d : base->members()) {
            auto candidate = d.as_function();
            if (candidate && candidate->is_virtual() &&
                same_virtual_signature(*candidate, f) &&
                !return_adjustment(f, *candidate).needed)
                return candidate;
        }
    return none_value;
}

VtableSlots assign_vtable_slots(Context &context, Class defined)
{
    uint32_t next = 0;
    Optional<uint32_t> inherited;
    if (auto primary = defined.primary_base()) {
        next = primary->vtable_functions();
        inherited = primary->virtual_destructor_slot();
    }
    /* [class.dtor]/13: a base's virtual destructor makes the class's own,
       implicit too, virtual */
    bool destructor = false;
    for (BaseClass base : defined.bases())
        destructor =
            destructor || base.base.virtual_destructor_slot().has_value();
    Optional<uint32_t> destructor_slot = inherited;
    for (Declaration d : defined.members()) {
        auto declared = d.as_function();
        if (!declared || !declared->is_virtual())
            continue;
        Function f = *declared;
        if (f.name().is_destructor()) {
            /* (two: complete and deleting, [abi:vtable-components]) */
            if (!destructor_slot) {
                destructor_slot = next;
                next += 2;
            }
            f.assign_vtable_slot(context, *destructor_slot);
            continue;
        }
        if (auto shared = shares_slot(defined, f)) {
            f.assign_vtable_slot(context, shared->vtable_slot());
            continue;
        }
        f.assign_vtable_slot(context, next++);
    }
    /* [abi:vtable-components]: the implicit one's after the declared
       functions' */
    if (destructor && !destructor_slot) {
        destructor_slot = next;
        next += 2;
    }
    return {.functions = next, .destructor = destructor_slot};
}

} // namespace cplusplus::sema2
