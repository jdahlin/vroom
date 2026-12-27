/*
 * overriders.h: [class.virtual]/2: the final overrider of a virtual
 * function in an object of a class: which declaration a call finds, and
 * in which base class subobject.  Asked where the class is complete
 * (whether it is abstract, [class.abstract]/4) and where its virtual
 * tables are laid out (lower/vtable-layout.h).
 */
#pragma once

#include "../model/class.h"
#include "../model/function.h"
#include "../model/index-set.h"

namespace cplusplus::sema2
{

/* a base class subobject of an object of a most derived class (or that
   object itself): where it is without a layout of the most derived class,
   which alone places a virtual base */
struct SubobjectPlace {
    Class of;
    /* [class.mi]/4: the virtual base class it is in, or is */
    Optional<Class> in;
    /* its offset in that virtual base, or in the most derived object */
    uint64_t within = 0;
    bool operator==(const SubobjectPlace &other) const
    {
        bool same = Declaration(of) == Declaration(other.of) &&
                    within == other.within &&
                    in.has_value() == other.in.has_value();
        return same && (!in || Declaration(*in) == Declaration(*other.in));
    }
};

/* the subobject the base-specifier `base` of `of`'s class is */
inline SubobjectPlace base_place(const SubobjectPlace &of,
                                 const BaseClass &base)
{
    if (base.virtual_)
        return {.of = base.base, .in = base.base, .within = 0};
    return {.of = base.base, .in = of.in, .within = of.within + base.offset};
}

/* ... and the one its primary base is ([abi:class-types]) */
Optional<SubobjectPlace> primary_place(const SubobjectPlace &of);

/* a virtual member function: declared, or (`function` none) the
   implicitly-declared destructor of `at`'s class, virtual by a base's
   ([class.dtor]/13) */
struct VirtualMember {
    Optional<Function> function;
    bool destructor = false;
    uint32_t slot = 0;
    SubobjectPlace at;
};

/* the virtual base classes a walk of the subobjects has been in: each is
   one subobject, however many paths lead to it ([class.mi]/4) */
using VirtualBasesMet = IndexSet<DeclarationIndex>;

/* the virtual member functions the class of `at` declares, in the order
   of its virtual table: the implicit destructor last */
void virtual_members(const SubobjectPlace &at, OwnedArray<VirtualMember> &out);

/* [class.virtual]/2: the same name, parameter-type-list, cv-qualification
   and ref-qualifier: one overrides the other when their classes are a
   base and a derived class; destructors all are one function (/13) */
bool same_virtual_signature(Function a, Function b);

/* the virtual function `c` itself declares that has the signature of `f`,
   found by its name (of a static `f`, its parameter types alone) */
Optional<Function> same_virtual_function(Class c, Function f);
/* the virtual functions of `c` with `f`'s name that matter to it, by one
   lookup: the one with its signature (then alone), or the one it differs
   from in having a ref-qualifier, or in having none, alone
   ([over.load]/2.3) */
struct VirtualNamesakes {
    Optional<Function> same;
    Optional<Function> hidden;
};
VirtualNamesakes virtual_namesakes(Class c, Function f);

/* [class.virtual]/8: how the result of the overrider `f` becomes that of
   the function `overridden`: a pointer or reference to a class, to one of
   its base classes, at `found` in the class `from` */
struct ReturnAdjustment {
    bool needed = false;
    Optional<Class> from;
    Class::BaseSubobjects found;
    /* (a base met twice, needed or not: which, the overriders between
       say) */
    bool repeated = false;
};
ReturnAdjustment return_adjustment(Function f, Function overridden);
/* the bytes from the result of `f` to that of `overridden`, by the overriders
   between them where the base is met twice (none: the object says) */
Optional<uint64_t> constant_return_offset(Function f, Function overridden);

/* the final overrider of `member` in an object of class `most_derived` */
VirtualMember final_overrider(Class most_derived, const VirtualMember &member);

/* [class.virtual]/2: "in a derived class, if a virtual member function of a
   base class subobject has more than one final overrider, the program is
   ill-formed": what overrides `member` in the base classes of `most_derived`
   and is not overridden there, when several do and it has none of its own */
void final_overriders(Class most_derived, const VirtualMember &member,
                      OwnedArray<VirtualMember> &out);

/* [class.abstract]/4: "A class is abstract if it contains or inherits at
   least one pure virtual function for which the final overrider is pure
   virtual" */
bool contains_pure_overrider(Class c);

} // namespace cplusplus::sema2
