/*
 * member-lookup.cpp: [class.member.lookup] Member name lookup, see
 * member-lookup.h.
 */
#include "member-lookup.h"
#include "special-members.h"

namespace cplusplus::sema2
{

/* [class.member.lookup]/7: "If the name of an overloaded function is
   unambiguously found, overload resolution also takes place before access
   control.  Ambiguities can often be resolved by qualifying a name with
   its class name": a non-static member (a data member or a non-static
   member function) found in more than one subobject of its class; a
   static member, a type or an enumerator is not ambiguous so
   ([class.member.lookup]/note: "A static member, a nested type or an
   enumerator defined in a base class T can unambiguously be found even if
   an object has more than one base class subobject of type T") */
static bool any_non_static(const LookupResult &found)
{
    bool non_static = false;
    for (Declaration d : found) {
        auto f = d.as_function();
        non_static =
            non_static || d.as_data_member() || (f && f->object_class());
    }
    return non_static;
}

/* [class.member.lookup]/6.1: "each of the subobject members of S(f, Bi) is
   a base class subobject of at least one of the subobject members of
   S(f, C)": `hidden`'s one subobject is in a virtual base of the class
   `over` was found in, so is `over`'s own (two sets in unshared
   subobjects of different direct bases have nothing in common) */
static bool hides(const ClassLookup &over, const ClassLookup &hidden)
{
    if (!hidden.shared)
        return false;
    if (over.shared && Declaration(*over.shared) == Declaration(*hidden.shared))
        return false;
    return over.in->virtual_base(*hidden.shared).has_value();
}

/* the type the type declaration `found` alone declares */
static Optional<Type> designated_type(const LookupResult &found)
{
    auto it = found.begin();
    if (it == found.end())
        return none_value;
    Declaration only = *it;
    if (++it != found.end())
        return none_value;
    if (auto aliased = only.as_type_alias())
        return aliased;
    if (only.as_class())
        return Type::of_class(*only.as_class());
    if (only.as_enumeration())
        return Type::of_enumeration(*only.as_enumeration());
    return none_value;
}

/* [class.member.lookup]/3: "In the declaration set, using-declarations are
   replaced by the set of designated members ... and type declarations
   (including injected-class-names) are replaced by the types they
   designate."  Whether the two sets, found in two classes, are one type or
   the same static members and enumerators (a non-static member would be of
   subobjects of two types: ambiguous, [impl.clang]) */
static bool one_declaration_set(const LookupResult &a, const LookupResult &b)
{
    auto one = designated_type(a);
    auto other = designated_type(b);
    if (one || other)
        return one && other && *one == *other;
    if (any_non_static(a) || a.has_non_static_member_function())
        return false;
    auto x = a.begin();
    auto y = b.begin();
    while (x != a.end() && y != b.end() && *x == *y) {
        ++x;
        ++y;
    }
    return x == a.end() && y == b.end();
}

/* [temp.local]/4: "If all of the injected-class-names that are found refer
   to specializations of the same class template, and if the name is used as
   a template-name, the reference refers to the class template itself and
   not a specialization thereof, and is not ambiguous." */
static bool specializations_of_one_template(const LookupResult &a,
                                            const LookupResult &b)
{
    if (!a.is_injected() || !b.is_injected())
        return false;
    auto one = a.first()->as_class()->specialization();
    auto other = b.first()->as_class()->specialization();
    return one && other && Declaration(one->of()) == Declaration(other->of());
}

/* [class.member.lookup]/4: "If C contains a declaration of the name f,
   the declaration set contains every declaration of f declared in C";
   /5: "Otherwise (i.e., C does not contain a declaration of f or the
   resulting declaration set is empty), S(f,C) is initially empty.
   Calculate the lookup set for f in each direct base class subobject
   Bi, and merge each such lookup set S(f,Bi) in turn into S(f,C)"; /6:
   merging: an empty set is replaced, and one whose subobjects the other's
   contain; the same declaration set from other subobjects joins them;
   another is "ambiguous", unless a later base hides both */
Analysed<ClassLookup> MemberLookupRules::lookup(Class c, Name name, Location at)
{
    /* [class.copy.assign]/8: the implicit ones hide a base's */
    if (name == Name::operator_of(PreprocessingOpOrPunc::Equal))
        SpecialMemberRules(context).declare_copies(c);
    LookupResult here = context.lookup_in(c.members(), name);
    /* [class.pre]/2: "The class-name is also inserted into the scope of the
       class itself; this is known as the injected-class-name." */
    if (here.empty() && Declaration(c).name() == name)
        here = LookupResult::injected_class_name(c);
    if (!here.empty()) {
        here.named_in(c);
        return ClassLookup{.found = here, .in = c, .shared = none_value};
    }
    ClassLookup merged;
    Optional<ClassLookup> conflict;
    for (BaseClass base : c.bases()) {
        auto looked_up = lookup(base.base, name, at);
        if (!looked_up)
            return looked_up.failure();
        ClassLookup from = *looked_up;
        if (from.found.empty())
            continue;
        if (base.virtual_ && !from.shared)
            from.shared = base.base;
        if (!merged.in ||
            (hides(from, merged) && (!conflict || hides(from, *conflict)))) {
            merged = from;
            conflict = none_value;
            continue;
        }
        if (hides(merged, from))
            continue;
        if (Declaration(*merged.in) != Declaration(*from.in)) {
            if (one_declaration_set(merged.found, from.found)) {
                /* (one shared subobject no more: nothing hides both) */
                merged.shared = none_value;
                continue;
            }
            conflict = from;
            continue;
        }
        if (!merged.shared || !from.shared ||
            Declaration(*merged.shared) != Declaration(*from.shared))
            merged.shared = none_value;
    }
    /* (which use this is, the lookup is not told) */
    if (conflict &&
        specializations_of_one_template(merged.found, conflict->found))
        return context.not_yet(at, "temp.local",
                               "an injected-class-name of two "
                               "specializations of one template");
    if (conflict) {
        Failed failed = context.ill_formed(
            at, "class.member.lookup",
            "member '{}' found in multiple base classes of different types",
            name);
        context.note(merged.found.first()->where(),
                     "member found by ambiguous name lookup");
        context.note(conflict->found.first()->where(),
                     "member found by ambiguous name lookup");
        return failed;
    }
    /* /6.2: the same declarations in several subobjects of one class */
    if (merged.in && c.find_base(*merged.in).count > 1 &&
        any_non_static(merged.found))
        return context.ill_formed(
            at, "class.member.lookup",
            "non-static member '{}' found in multiple base-class subobjects "
            "of type '{}'",
            name, Declaration(*merged.in));
    if (merged.in)
        merged.found.named_in(c);
    return merged;
}

} // namespace cplusplus::sema2
