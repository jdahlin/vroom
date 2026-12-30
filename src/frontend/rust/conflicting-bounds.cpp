/*
 * conflicting-bounds.cpp: two bounds that say the same of a type but for
 * lifetimes, `T: A<'a> + A<'b>`.  A lifetime does not decide which of them is
 * meant where T: A<'a> is asked for, so neither ever is: E0283 at the first.
 *
 * What is compared is what is written, for types whose lifetimes are left out
 * of a Type.  Where it is not the same in form, nothing is said.
 */
module;

#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

/* type: trait<'a, B>.  a supertrait's lifetimes are what the bound that has it
   gives them */
struct WrittenBound {
    TraitRef trait;
    const TypeSyntax *type = nullptr; /* null: a parameter, or Self */
    List<Lifetime> lifetimes;
    List<TypeSyntax *> arguments;
    Location at;
    bool has_binder = false;
    bool is_supertrait = false;
};

class BoundCheck
{
  public:
    BoundCheck(Program &of, const Environment &around)
        : program(of), unit(of.unit), in(around)
    {
    }
    void add(const Path &bound, Type *self, const TypeSyntax *type,
             bool has_binder);
    void check() const;

  private:
    void add_supertraits(uint32_t of);
    bool are_same(const TraitRef &a, const TraitRef &b) const;
    bool differs(const Lifetime &a, const Lifetime &b) const;
    /* two that are one type but for lifetimes; is_alike: in form */
    bool differs(const TypeSyntax &a, const TypeSyntax &b,
                 bool &is_alike) const;
    bool differs(const List<TypeSyntax *> &a, const List<TypeSyntax *> &b,
                 bool &is_alike) const;
    bool differs(const WrittenBound &a, const WrittenBound &b) const;

    Program &program;
    Unit &unit;
    const Environment &in;
    OwnedArray<WrittenBound> all;
};

void BoundCheck::add(const Path &bound, Type *self, const TypeSyntax *type,
                     bool has_binder)
{
    const TraitRef trait = program.convert_trait(bound, self, in, false);
    if (!trait || trait.trait->is_alias)
        return;
    WrittenBound made;
    made.trait = trait;
    made.type = type;
    made.at = bound.at;
    made.has_binder = has_binder || !bound.binder.empty();
    made.lifetimes = bound.last().lifetimes;
    made.arguments = bound.last().arguments;
    all.push_back(made);
    add_supertraits(all.size() - 1);
}

void BoundCheck::add_supertraits(uint32_t of)
{
    const Trait &trait = *all[of].trait.trait;
    const List<LifetimeParameter> &names = trait.generics.lifetimes;
    if (names.empty() || names.count != all[of].lifetimes.count)
        return;
    for (const Path *super : trait.supertraits) {
        const PathSegment &last = super->last();
        const Trait *is = unit.trait_of_path(*super);
        if (!is || is == &trait || is->is_alias || last.lifetimes.empty() ||
            !last.arguments.empty() || !super->binder.empty() ||
            !is->generics.empty())
            continue;
        WrittenBound made;
        made.trait = program.open_ref(*is, all[of].trait.self());
        made.type = all[of].type;
        made.at = all[of].at;
        made.has_binder = all[of].has_binder;
        made.is_supertrait = true;
        OwnedArray<Lifetime> given;
        for (const Lifetime &one : last.lifetimes) {
            given.push_back(one);
            for (uint32_t i = 0; i < names.count; i++)
                if (names[i].name == one.name)
                    given.back() = all[of].lifetimes[i];
        }
        made.lifetimes = unit.pool.list(given);
        all.push_back(made);
        add_supertraits(all.size() - 1);
    }
}

bool BoundCheck::are_same(const TraitRef &a, const TraitRef &b) const
{
    if (a.trait != b.trait || a.arguments.count != b.arguments.count)
        return false;
    for (uint32_t i = 0; i < a.arguments.count; i++) {
        const Type *one = TypeTable::known(a.arguments[i]);
        if (one != TypeTable::known(b.arguments[i]) || one->has_unknown)
            return false;
    }
    return true;
}

/* (one that is left out may be the other) */
bool BoundCheck::differs(const Lifetime &a, const Lifetime &b) const
{
    return a.name && b.name && !unit.is_named(a.name, "_") &&
           !unit.is_named(b.name, "_") && a.name != b.name;
}

bool BoundCheck::differs(const List<TypeSyntax *> &a,
                         const List<TypeSyntax *> &b, bool &is_alike) const
{
    bool found = false;
    is_alike = is_alike && a.count == b.count;
    for (uint32_t i = 0; i < a.count && is_alike; i++)
        found = differs(*a[i], *b[i], is_alike) || found;
    return found;
}

bool BoundCheck::differs(const TypeSyntax &a, const TypeSyntax &b,
                         bool &is_alike) const
{
    is_alike = is_alike && a.kind == b.kind && !a.element == !b.element;
    if (!is_alike)
        return false;
    bool found = false;
    switch (a.kind) {
    case TypeSyntax::Kind::Reference:
        found = differs(a.lifetime, b.lifetime);
        break;
    case TypeSyntax::Kind::Pointer:
    case TypeSyntax::Kind::Slice:
    case TypeSyntax::Kind::Array:
    case TypeSyntax::Kind::Tuple:
    case TypeSyntax::Kind::Never:
    case TypeSyntax::Kind::Field:
        break;
    case TypeSyntax::Kind::Path: {
        const List<PathSegment> &x = a.path->segments, &y = b.path->segments;
        is_alike = !a.path->of && !b.path->of && x.count == y.count;
        for (uint32_t i = 0; i < x.count && is_alike; i++) {
            is_alike = x[i].name == y[i].name &&
                       x[i].lifetimes.count == y[i].lifetimes.count &&
                       x[i].bindings.empty() && y[i].bindings.empty();
            for (uint32_t n = 0; n < x[i].lifetimes.count && is_alike; n++)
                found = found || differs(x[i].lifetimes[n], y[i].lifetimes[n]);
            found = differs(x[i].arguments, y[i].arguments, is_alike) || found;
        }
        return found && is_alike;
    }
    default:
        is_alike = false;
        return false;
    }
    if (a.element)
        found = differs(*a.element, *b.element, is_alike) || found;
    found = differs(a.elements, b.elements, is_alike) || found;
    return found && is_alike;
}

bool BoundCheck::differs(const WrittenBound &a, const WrittenBound &b) const
{
    if (a.lifetimes.count != b.lifetimes.count || !a.type != !b.type)
        return false;
    bool found = false, is_alike = true;
    for (uint32_t i = 0; i < a.lifetimes.count; i++)
        found = found || differs(a.lifetimes[i], b.lifetimes[i]);
    if (a.type)
        found = differs(*a.type, *b.type, is_alike) || found;
    if (a.is_supertrait || b.is_supertrait)
        is_alike = is_alike && a.arguments.empty() && b.arguments.empty();
    found = differs(a.arguments, b.arguments, is_alike) || found;
    return found && is_alike;
}

void BoundCheck::check() const
{
    for (const WrittenBound &asked : all) {
        if (asked.has_binder || asked.is_supertrait)
            continue;
        for (const WrittenBound &other : all) {
            if (&asked == &other || !are_same(asked.trait, other.trait) ||
                !differs(asked, other))
                continue;
            unit.error(asked.at, "E0283",
                       "type annotations needed: two bounds that differ in "
                       "lifetimes only satisfy `%s: %.*s`",
                       Spelled(program.types, asked.trait.self()).c_str(),
                       unit.length_of(asked.trait.trait->name),
                       unit.text_of(asked.trait.trait->name));
            return;
        }
    }
}

} // namespace

void Checker::check_conflicts(const Generics &generics, uint32_t first,
                              const List<Path *> &supertraits,
                              const Environment &in)
{
    BoundCheck check(program, in);
    for (const Path *super : supertraits)
        check.add(*super, in.self, nullptr, false);
    for (uint32_t i = 0; i < generics.count; i++)
        for (const Path *bound : generics[i].bounds)
            check.add(*bound, in.arguments[first + i], nullptr, false);
    for (const Predicate &p : generics.predicates) {
        Type *of = program.convert(*p.type, in);
        const TypeSyntax *type = p.type;
        /* (`where T: A`, as T's own) */
        if (type->kind == TypeSyntax::Kind::Path && !type->path->of &&
            type->path->segments.count == 1 &&
            TypeTable::known(of)->is(Type::Kind::Parameter))
            type = nullptr;
        for (const Path *bound : p.bounds)
            check.add(*bound, of, type, p.has_binder);
    }
    check.check();
}

} // namespace rust

} // extern "C++"
