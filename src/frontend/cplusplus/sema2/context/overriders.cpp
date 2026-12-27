/*
 * overriders.cpp: the final overriders of a class (overriders.h).
 */
#include "overriders.h"
#include "../model/index-set.h"
#include "../model/lookup.h"
#include "../storage/storage.h"

namespace cplusplus::sema2
{

Optional<SubobjectPlace> primary_place(const SubobjectPlace &of)
{
    auto primary = of.of.primary_base();
    if (!primary)
        return none_value;
    /* (a non-virtual primary base is at offset 0) */
    if (of.of.primary_base_is_virtual())
        return SubobjectPlace{.of = *primary, .in = *primary, .within = 0};
    return SubobjectPlace{.of = *primary, .in = of.in, .within = of.within};
}

void virtual_members(const SubobjectPlace &at, OwnedArray<VirtualMember> &out)
{
    for (Declaration d : at.of.members()) {
        auto f = d.as_function();
        if (!f || !f->is_virtual())
            continue;
        out.append({.function = f,
                    .destructor = f->name().is_destructor(),
                    .slot = f->vtable_slot(),
                    .at = at});
    }
    auto slot = at.of.virtual_destructor_slot();
    if (slot && !at.of.destructor())
        out.append({.function = none_value,
                    .destructor = true,
                    .slot = *slot,
                    .at = at});
}

/* ([class.conv.fct]/1: a conversion function's name is its type too) */
bool same_virtual_signature(Function a, Function b)
{
    if (a.name().is_destructor() || b.name().is_destructor())
        return a.name().is_destructor() && b.name().is_destructor();
    CvQualifiers ca = a.object_qualifiers();
    CvQualifiers cb = b.object_qualifiers();
    return a.name() == b.name() && a.parameters() == b.parameters() &&
           ca.const_ == cb.const_ && ca.volatile_ == cb.volatile_ &&
           (!a.name().is_conversion() || a.return_type() == b.return_type());
}

/* ... or would have, were the static one of them not static */
static bool overrides_alike(Function a, Function b)
{
    if (a.is_static_member() || b.is_static_member())
        return a.name() == b.name() &&
               a.parameters().same_types(b.parameters());
    return same_virtual_signature(a, b);
}

static bool differs_by_ref_qualifier(Function a, Function b)
{
    ParameterList mine = a.parameters();
    ParameterList theirs = b.parameters();
    bool unqualified = mine.object_qualifiers().ref == RefQualifier::None;
    return unqualified !=
               (theirs.object_qualifiers().ref == RefQualifier::None) &&
           theirs.same_types(mine);
}

/* `refused`: also functions that are not virtual, as an error left them */
static VirtualNamesakes namesakes(Class c, Function f, bool refused)
{
    VirtualNamesakes found;
    LookupResult named = LookupResult::in(c.members(), f.name());
    for (auto at = named.begin(); at != named.end(); ++at) {
        if (at.entry().is_using())
            continue;
        auto candidate = (*at).as_function();
        if (!candidate || (!refused && !candidate->is_virtual()))
            continue;
        if (overrides_alike(*candidate, f))
            return {.same = candidate, .hidden = none_value};
        if (!found.hidden && differs_by_ref_qualifier(*candidate, f))
            found.hidden = candidate;
    }
    return found;
}

VirtualNamesakes virtual_namesakes(Class c, Function f)
{
    if (!f.name().is_destructor())
        return namesakes(c, f, false);
    auto destructor = c.destructor();
    if (destructor && destructor->is_virtual())
        return {.same = destructor, .hidden = none_value};
    return {};
}

Optional<Function> same_virtual_function(Class c, Function f)
{
    return virtual_namesakes(c, f).same;
}

/* the class a return type points or refers to */
static Optional<Class> covariant_class(Type type)
{
    if (auto pointer = type.as_pointer())
        return pointer->pointee().as_class();
    if (auto reference = type.as_reference())
        return reference->referred().as_class();
    return none_value;
}

ReturnAdjustment return_adjustment(Function f, Function overridden)
{
    ReturnAdjustment none;
    if (f.return_type() == overridden.return_type())
        return none;
    auto from = covariant_class(f.return_type());
    auto to = covariant_class(overridden.return_type());
    if (!from || !to || Declaration(*from) == Declaration(*to))
        return none;
    Class::BaseSubobjects found = from->find_base(*to);
    none.repeated = found.count > 1;
    if (!found.virtual_base && !found.first_offset)
        return none;
    return {.needed = true,
            .from = from,
            .found = found,
            .repeated = none.repeated};
}

Optional<uint64_t> constant_return_offset(Function f, Function overridden)
{
    ReturnAdjustment direct = return_adjustment(f, overridden);
    if (direct.found.virtual_base)
        return none_value;
    if (!direct.repeated)
        return direct.found.first_offset;
    for (BaseClass base : f.object_class()->bases()) {
        Class first = *overridden.object_class();
        SubobjectPlace at{.of = first, .in = none_value, .within = 0};
        if (Declaration(base.base) != Declaration(first)) {
            Class::BaseSubobjects found = base.base.find_base(first);
            if (found.count != 1 || found.virtual_base)
                continue;
            at.within = found.first_offset;
        }
        Optional<Function> between =
            final_overrider(base.base, {.function = overridden,
                                        .destructor = false,
                                        .slot = overridden.vtable_slot(),
                                        .at = at})
                .function;
        if (!between || *between == f)
            continue;
        auto outer = constant_return_offset(f, *between);
        auto inner = constant_return_offset(*between, overridden);
        if (outer && inner)
            return *outer + *inner;
    }
    return none_value;
}

/* the virtual base classes a walk of the subobjects has been in: each is
   one subobject, however many paths lead to it ([class.mi]/4) */
using VirtualBasesMet = IndexSet<DeclarationIndex>;

/* the subobject at `inner` is in the one at `outer`, or is it */
static bool contains(const SubobjectPlace &outer, const SubobjectPlace &inner,
                     VirtualBasesMet &met)
{
    bool found = outer == inner;
    for (BaseClass base : outer.of.bases())
        if (!found && (!base.virtual_ || met.insert(base.base.index())))
            found = contains(base_place(outer, base), inner, met);
    return found;
}

/* the search for the overrider of one virtual function */
class OverriderSearch
{
  public:
    explicit OverriderSearch(const VirtualMember &member) : member(member)
    {
    }
    /* the overrider in the subobject at `at`, when that one has the
       subobject of `member`: the declaration of the most derived class on
       the way; of two along different bases, the one that hides the
       other */
    Optional<VirtualMember> in(const SubobjectPlace &at)
    {
        if (at == member.at)
            return member;
        Optional<VirtualMember> found;
        for (BaseClass base : at.of.bases()) {
            auto below = in_base(at, base);
            if (!below)
                continue;
            VirtualBasesMet met;
            if (!found || contains(below->at, found->at, met))
                found = below;
        }
        if (!found)
            return none_value;
        if (auto f = same_virtual_function(at.of, *member.function))
            return VirtualMember{.function = f,
                                 .destructor = false,
                                 .slot = f->vtable_slot(),
                                 .at = at};
        return found;
    }

    /* the overriders in the base classes of `whole`, none of them in the
       subobject of another */
    void maximal(const SubobjectPlace &whole, OwnedArray<VirtualMember> &out)
    {
        for (BaseClass base : whole.of.bases()) {
            auto below = in_base(whole, base);
            bool overridden = !below;
            for (const VirtualMember &earlier : out) {
                VirtualBasesMet met;
                overridden = overridden || contains(earlier.at, below->at, met);
            }
            if (overridden)
                continue;
            OwnedArray<VirtualMember> kept;
            for (const VirtualMember &earlier : out)
                if (VirtualBasesMet met; !contains(below->at, earlier.at, met))
                    kept.append(earlier);
            kept.append(*below);
            out = std::move(kept);
        }
    }

  private:
    struct Known {
        DeclarationIndex base;
        Optional<VirtualMember> found;
    };
    Optional<VirtualMember> in_base(const SubobjectPlace &at,
                                    const BaseClass &base)
    {
        if (!base.virtual_)
            return in(base_place(at, base));
        for (const Known &each : known)
            if (each.base == base.base.index())
                return each.found;
        auto found = in(base_place(at, base));
        known.append({.base = base.base.index(), .found = found});
        return found;
    }
    const VirtualMember &member;
    /* the virtual base classes searched, each one subobject */
    OwnedArray<Known> known;
};

VirtualMember final_overrider(Class most_derived, const VirtualMember &member)
{
    SubobjectPlace whole{.of = most_derived, .in = none_value, .within = 0};
    if (!member.destructor)
        return *OverriderSearch(member).in(whole);
    /* (each class has a destructor, which overrides its bases') */
    Optional<Function> declared = most_derived.destructor();
    return {.function = declared,
            .destructor = true,
            .slot = *most_derived.virtual_destructor_slot(),
            .at = whole};
}

void final_overriders(Class most_derived, const VirtualMember &member,
                      OwnedArray<VirtualMember> &out)
{
    SubobjectPlace whole{.of = most_derived, .in = none_value, .within = 0};
    /* (nor an overrider that was refused: that error is enough) */
    if (!namesakes(most_derived, *member.function, true).same)
        OverriderSearch(member).maximal(whole, out);
}

/* each class subobject of `at`, once */
static bool any_pure(Class most_derived, const SubobjectPlace &at,
                     VirtualBasesMet &met)
{
    OwnedArray<VirtualMember> members;
    virtual_members(at, members);
    for (const VirtualMember &member : members) {
        if (!member.function || !member.function->is_pure())
            continue;
        auto last = final_overrider(most_derived, member);
        if (last.function && last.function->is_pure())
            return true;
    }
    bool pure = false;
    for (BaseClass base : at.of.bases())
        if (!pure && base.base.is_polymorphic() &&
            (!base.virtual_ || met.insert(base.base.index())))
            pure = any_pure(most_derived, base_place(at, base), met);
    return pure;
}

bool contains_pure_overrider(Class c)
{
    VirtualBasesMet met;
    return any_pure(c, {.of = c, .in = none_value, .within = 0}, met);
}

} // namespace cplusplus::sema2
