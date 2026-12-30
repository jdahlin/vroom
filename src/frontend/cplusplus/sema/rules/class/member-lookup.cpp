/*
 * member-lookup.cpp: [class.member.lookup] Member name lookup, see
 * member-lookup.h.
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_class;
import :rules_basic;

extern "C++" {

namespace cplusplus::sema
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
            non_static || d.as_data_member() || (f && f->is_called_on_object());
    }
    return non_static;
}

/* the subobjects a name was found in, before the hidden ones are left out:
   the first inline (one is the rule) */
struct MemberLookupRules::LookupSet {
    struct Subobject {
        Class in;
        LookupResult found;
        /* the virtual base of the class looked in that it is, or is in */
        Optional<Class> shared;
    };
    Optional<Subobject> first;
    OwnedArray<Subobject> others;

    uint32_t size() const
    {
        if (!first)
            return 0;
        return others.size() + 1;
    }
    Subobject operator[](uint32_t i) const
    {
        if (i == 0)
            return *first;
        return others[i - 1];
    }
    /* (one shared subobject is one, however often it is reached) */
    void add(const Subobject &added)
    {
        if (!first) {
            first = added;
            return;
        }
        for (uint32_t i = 0; added.shared && i < size(); i++) {
            Subobject had = (*this)[i];
            if (had.shared && had.in == added.in &&
                *had.shared == *added.shared)
                return;
        }
        others.append(added);
    }
};

/* [class.member.lookup]/6.1: whether `hidden` is "a base class subobject of
   at least one of the subobject members" of the set.  A subobject in a
   virtual base is one of a class derived from that base; two in unshared
   subobjects of different direct bases have nothing in common */
bool MemberLookupRules::is_hidden(const LookupSet &set, uint32_t hidden)
{
    Optional<Class> shared = set[hidden].shared;
    for (uint32_t i = 0; shared && i < set.size(); i++)
        if (i != hidden && set[i].in.virtual_base(*shared))
            return true;
    return false;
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
   the declaration set contains every declaration of f declared in C" */
LookupResult MemberLookupRules::declared_in(Class c, Name name)
{
    /* [class.copy.assign]/8: the implicit ones hide a base's */
    if (name == Name::operator_of(PreprocessingOpOrPunc::Equal))
        SpecialMemberRules(context).declare_copies(c);
    LookupResult here = context.lookup_in(c.members(), name);
    if (by && !here.empty() && !by->considered(c.members(), name))
        here = LookupResult();
    /* [class.pre]/2: "The class-name is also inserted into the scope of the
       class itself; this is known as the injected-class-name." */
    if (here.empty() && Declaration(c).name() == name)
        here = LookupResult::injected_class_name(c);
    return here;
}

/* /5: "Otherwise (i.e., C does not contain a declaration of f or the
   resulting declaration set is empty), S(f,C) is initially empty.
   Calculate the lookup set for f in each direct base class subobject
   Bi, and merge each such lookup set S(f,Bi) in turn into S(f,C)" */
void MemberLookupRules::lookup_set(Class c, Name name, LookupSet &set,
                                   IndexSet<DeclarationIndex> &shared)
{
    LookupResult here = declared_in(c, name);
    if (!here.empty()) {
        set.add({.in = c, .found = here, .shared = none_value});
        return;
    }
    for (BaseClass base : c.bases()) {
        if (base.virtual_ && !shared.insert(base.base.index()))
            continue;
        LookupSet from;
        lookup_set(base.base, name, from, shared);
        for (uint32_t i = 0; i < from.size(); i++) {
            LookupSet::Subobject one = from[i];
            if (base.virtual_ && !one.shared)
                one.shared = base.base;
            set.add(one);
        }
    }
}

/* /6: the sets merged.  /6.1 leaves out a set whose subobjects are all
   hidden; /6.2: "if the declaration sets ... differ, the merge is
   ambiguous".  [impl.clang]: the hidden subobjects are left out before any
   two sets are compared, so the order of the bases does not matter where
   by /6 a base hides one of two sets already found ambiguous */
Analysed<ClassLookup> MemberLookupRules::lookup(Class c, Name name, Location at)
{
    auto members = introduced(c, name, at);
    if (!members)
        return members;
    if (auto usable = NameLookup::resolved(context, members->found, name, at);
        !usable)
        return usable.failure();
    return members;
}

Analysed<ClassLookup> MemberLookupRules::introduced(Class c, Name name,
                                                    Location at)
{
    ClassLookup result;
    /* OPTIMIZATION: /4: declared in C itself, that is the whole set: most
       members named are, and no set of subobjects is made */
    if (LookupResult own = declared_in(c, name); !own.empty()) {
        result = {.found = own, .in = c, .shared = none_value};
        result.found.named_in(c);
        return result;
    }
    LookupSet set;
    IndexSet<DeclarationIndex> searched;
    lookup_set(c, name, set, searched);
    bool several = false;
    for (uint32_t i = 0; i < set.size(); i++) {
        if (is_hidden(set, i))
            continue;
        LookupSet::Subobject one = set[i];
        if (!result.in) {
            result = {.found = one.found, .in = one.in, .shared = one.shared};
            continue;
        }
        several = true;
        if (*result.in == one.in ||
            one_declaration_set(result.found, one.found))
            continue;
        /* (an ambiguity only when a type is named) */
        if (specializations_of_one_template(result.found, one.found)) {
            result.found.also_injected(*one.found.first());
            continue;
        }
        Failed failed = context.ill_formed(
            at, "class.member.lookup",
            "member '{}' found in multiple base classes of different types",
            name);
        context.note(result.found.first()->where(),
                     "member found by ambiguous name lookup");
        context.note(one.found.first()->where(),
                     "member found by ambiguous name lookup");
        return failed;
    }
    if (!result.in)
        return result;
    if (several)
        result.shared = none_value;
    /* the same declarations in several subobjects of one class */
    if (*result.in != c && c.find_base(*result.in).count > 1 &&
        any_non_static(result.found))
        return context.ill_formed(
            at, "class.member.lookup",
            "non-static member '{}' found in multiple base-class subobjects "
            "of type '{}'",
            name, Declaration(*result.in));
    result.found.named_in(c);
    return result;
}

} // namespace cplusplus::sema

} // extern "C++"
