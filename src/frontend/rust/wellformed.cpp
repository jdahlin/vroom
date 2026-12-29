/*
 * wellformed.cpp: whether the types that are written in the crate's items are ones there may
 * be: the bounds of each type and trait hold for the arguments given to it
 * (reference.items.generics, reference.trait-bounds.satisfaction).  What
 * their parameters stand for is not looked at: only what is known of any type.
 *
 * What a body writes is not looked at here, nor the target of a `type`, whose
 * bounds count where it is used.
 */
module;

#include <stdint.h>
#include <string_view>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* trait A: B<name = C>, or a supertrait of A's is so */
static bool says_type(Unit &unit, const Trait &of, Name name, uint32_t nested)
{
    constexpr uint32_t deepest = 20;
    for (const Path *super : of.supertraits) {
        for (const TypeBinding &b : super->last().bindings)
            if (b.name == name && b.type)
                return true;
        const Trait *t = unit.trait_of_path(*super);
        if (t && nested < deepest && says_type(unit, *t, name, nested + 1))
            return true;
    }
    return false;
}

/* the types that `dyn A<B = C>` gives have what A asks of its B.  (it is not
   asked of one that A gives itself) */
bool Checker::check_object(Location at, Type *t)
{
    const List<ObjectType> names = program.object_types(*t->trait);
    const TraitRef principal = program.principal_of(*t, t);
    for (uint32_t i = 0; i < names.count; i++) {
        if (says_type(unit, *t->trait, names[i].name, 0))
            continue;
        Type *given = t->arguments[t->trait->generics.count + i];
        const TraitRef owner = program.owner_of(principal, names[i]);
        const Environment of{.outer = owner.trait->generics,
                             .arguments = {.items = owner.arguments.items + 1,
                                           .count = owner.arguments.count - 1},
                             .self = t,
                             .trait = owner,
                             .module = owner.trait->module};
        for (const Alias *declared : owner.trait->types)
            if (declared->name == names[i].name)
                for (const Path *bound : declared->bounds) {
                    Unmet missing;
                    if (program.bound_holds(*bound, given, of, missing))
                        continue;
                    unsatisfied(at, missing);
                    return false;
                }
    }
    return true;
}

/* t's parts, and that t may be; false: it may not, which is reported */
bool Checker::check_written(Location at, Type *t)
{
    t = TypeTable::known(t);
    if (!t->has_parameter && t->arguments.empty() && !t->element)
        return true;
    if (t->element && !check_written(at, t->element))
        return false;
    /* (what an opaque type or a closure is of is not written where it is) */
    if (t->is(Type::Kind::Opaque) || t->is(Type::Kind::Closure) ||
        t->is(Type::Kind::Definition) || t->is(Type::Kind::Parameter) ||
        t->is(Type::Kind::Constant))
        return true;
    for (Type *argument : t->arguments)
        if (!check_written(at, argument))
            return false;
    if (t->is(Type::Kind::Object) && t->trait)
        return check_object(at, t);
    if (!t->is(Type::Kind::Adt))
        return true;
    Unmet missing;
    if (!program.fails(t->adt->generics, 0, Program::environment_of_adt(t),
                       missing))
        return true;
    unsatisfied(at, missing);
    return false;
}

/* ... and what an associated type asks of its own parameters */
void Checker::check_aliases(OwnedArray<Program::WrittenAlias> &all)
{
    for (const Program::WrittenAlias &a : all) {
        Unmet missing;
        if (program.fails(*a.generics, a.first, a.in, missing))
            unsatisfied(a.at, missing);
    }
    all.resize(0);
}

Type *Checker::written_type(const TypeSyntax &syntax)
{
    if (environment.module->in_core)
        return program.convert(syntax, environment);
    program.written_aliases = &written_aliases;
    Type *t = program.convert(syntax, environment);
    program.written_aliases = nullptr;
    written_types.push_back({.at = syntax.at, .type = t});
    return t;
}

/* those of the body, and what it makes by a struct's or a variant's name */
void Checker::check_written()
{
    if (environment.module->in_core || program.is_checking_apart() ||
        (checked && checked->function->is_flow_checked))
        return;
    check_aliases(written_aliases);
    for (const WrittenType &w : written_types)
        check_written(w.at, revealed(w.type));
    for (const Expression *e : expressions) {
        if (e->kind == Expression::Kind::Struct || e->variant)
            check_written(e->at, e->type);
        const Type *named = e->callee;
        if (!named && e->type->is(Type::Kind::Definition))
            named = e->type;
        if (named)
            for (Type *argument : named->arguments)
                check_written(e->at, argument);
    }
}

void Checker::check_written(const TypeSyntax &syntax, const Environment &in)
{
    program.written_aliases = &written_aliases;
    Type *t = program.convert(syntax, in);
    program.written_aliases = nullptr;
    check_aliases(written_aliases);
    check_written(syntax.at, t);
}

/* what a bound or an impl says a type has: the arguments may be, and the
   trait is one for them */
bool Checker::check_written(Location at, const TraitRef &trait)
{
    /* (what an alias asks for comes with it) */
    if (trait.trait->is_alias)
        return true;
    for (uint32_t i = 1; i < trait.arguments.count; i++)
        if (!check_written(at, trait.arguments[i]))
            return false;
    const Environment of{.outer = trait.trait->generics,
                         .arguments = {.items = trait.arguments.items + 1,
                                       .count = trait.arguments.count - 1},
                         .self = trait.self(),
                         .trait = trait,
                         .module = trait.trait->module};
    Unmet missing;
    if (!program.fails(trait.trait->generics, 0, of, missing))
        return true;
    unsatisfied(at, missing);
    return false;
}

void Checker::check_written(const Generics &generics, uint32_t first,
                            const Environment &in)
{
    for (uint32_t i = 0; i < generics.count; i++)
        for (const Path *bound : generics[i].bounds)
            if (const TraitRef trait = program.convert_trait(
                    *bound, in.arguments[first + i], in, false))
                check_written(bound->at, trait);
    for (const Predicate &p : generics.predicates) {
        /* (for<'a> A<'a>: B: what A<'a> asks for is not known to hold for each
           'a, and rustc does not say so) */
        if (p.has_binder)
            continue;
        Type *of = program.convert(*p.type, in);
        check_written(p.type->at, of);
        for (const Path *bound : p.bounds)
            if (const TraitRef trait =
                    program.convert_trait(*bound, of, in, false))
                check_written(bound->at, trait);
    }
}

/* whether the type is written with `name`, or a path that starts with it */
bool names_type(const TypeSyntax &syntax, Name name)
{
    bool names = false;
    if (const Path *path = syntax.path) {
        names = !path->of && path->segments[0].name == name;
        if (path->of)
            names = names_type(*path->of, name);
        for (const PathSegment &s : path->segments)
            for (const TypeSyntax *argument : s.arguments)
                names = names || names_type(*argument, name);
    }
    if (syntax.element)
        names = names || names_type(*syntax.element, name);
    for (const TypeSyntax *element : syntax.elements)
        names = names || names_type(*element, name);
    return names;
}

bool names_self(Unit &unit, const TypeSyntax &syntax)
{
    return names_type(syntax, unit.intern("Self"));
}

static bool is_part_of(Type *parameter, Type *t)
{
    t = TypeTable::known(t);
    if (t == TypeTable::known(parameter))
        return true;
    if (!t->has_parameter)
        return false;
    bool found = t->element && is_part_of(parameter, t->element);
    for (Type *argument : t->arguments)
        found = found || is_part_of(parameter, argument);
    return found;
}

/* how many of the parameters are in what is asked for */
uint32_t Checker::parameters_in(const TraitRef &wanted, const Environment &in)
{
    uint32_t count = 0;
    for (Type *parameter : in.arguments) {
        bool is_there = false;
        for (Type *argument : wanted.arguments)
            is_there = is_there || is_part_of(parameter, argument);
        if (is_there)
            count++;
    }
    return count;
}

/* struct A<T: B = C>: what is known of any A is asked of C */
void Checker::check_defaults(const Generics &generics, const Environment &in)
{
    OwnedArray<Type *> arguments;
    bool has_any = false;
    for (uint32_t i = 0; i < in.arguments.count; i++) {
        arguments.push_back(in.arguments[i]);
        const Generic &g = generics[i];
        if (!g.standard || g.constant)
            continue;
        /* (one that is of others says nothing yet: it need not be) */
        bool is_dependent = names_self(unit, *g.standard);
        for (const Generic &other : generics)
            is_dependent = is_dependent || names_type(*g.standard, other.name);
        if (is_dependent)
            continue;
        /* (one without an end is refused where it is used, as in rustc) */
        program.has_met_itself = false;
        program.allows_itself = true;
        Type *t = program.convert(*g.standard, in);
        program.allows_itself = false;
        if (program.has_met_itself)
            continue;
        if (t->has_parameter || !check_written(g.standard->at, t))
            continue;
        if (!g.may_be_unsized && !require_size(g.standard->at, t))
            continue;
        arguments.back() = t;
        has_any = true;
    }
    if (!has_any)
        return;
    Environment of = in;
    of.arguments = unit.pool.list(arguments);
    for (uint32_t i = 0; i < generics.count; i++) {
        Type *t = of.arguments[i];
        if (t->has_parameter || t->is_constant())
            continue;
        for (const Path *bound : generics[i].bounds) {
            if (!bound->last().lifetimes.empty())
                continue;
            const TraitRef wanted = program.convert_trait(*bound, t, of, false);
            bool is_known = wanted.trait != nullptr;
            for (const Type *argument : wanted.arguments)
                is_known = is_known && !argument->has_parameter;
            Unmet missing;
            if (is_known && !program.bound_holds(*bound, t, of, missing))
                unsatisfied(bound->at, missing);
        }
    }
    for (const Predicate &p : generics.predicates) {
        Type *any = program.convert(*p.type, in);
        if (p.has_binder || !any->has_parameter)
            continue;
        Type *t = program.convert(*p.type, of);
        for (const Path *bound : p.bounds) {
            if (t->has_parameter)
                break;
            /* (of one parameter only, and of no lifetime) */
            const TraitRef wanted =
                program.convert_trait(*bound, any, in, false);
            if (!bound->last().lifetimes.empty() ||
                parameters_in(wanted, in) > 1)
                continue;
            Unmet missing;
            if (!program.bound_holds(*bound, t, of, missing))
                unsatisfied(bound->at, missing);
        }
    }
}

/* what a trait asks of itself: its supertraits, and its types with what they
   are if an impl does not say */
/* trait A: B<Self::C>, where B has a C too: which of them that is needs what
   B is of */
bool Checker::is_cyclic(const Trait &t)
{
    bool found = false;
    for (const Path *super : t.supertraits)
        if (const Trait *of = unit.trait_of_path(*super))
            for (const Trait *one : unit.traits)
                for (const Alias *type : one->types)
                    found = found ||
                            (program.type_owner(*of, type->name) == one &&
                             names_own_type(unit, super->last(), type->name));
    return found;
}

void Checker::check_trait(Trait &t)
{
    if (t.module->root()->has_own_core)
        return;
    if (is_cyclic(t)) {
        unit.error(t.at, "E0391",
                   "cycle detected when computing the super traits of `%.*s`",
                   unit.length_of(t.name), unit.text_of(t.name));
        t.supertraits = {};
        return;
    }
    program.is_for_any = true;
    const Environment in = program.open_trait(t);
    check_written(t.generics, 0, in);
    check_defaults(t.generics, in);
    check_conflicts(t.generics, 0, t.supertraits, in);
    for (const Path *super : t.supertraits)
        if (const TraitRef of =
                program.convert_trait(*super, in.self, in, false))
            check_written(super->at, of);
    for (const Alias *a : t.types) {
        for (const Path *bound : a->bounds) {
            Type *any = nullptr;
            /* (`where Self: Sized`: B<Self> may be asked for) */
            if (a->generics.empty() && a->generics.lifetimes.empty() &&
                !unit.asks_size(a->generics, unit.intern("Self")))
                any = program.associated_type(in.trait, {.name = a->name});
            if (!any)
                break;
            if (const TraitRef of =
                    program.convert_trait(*bound, any, in, false))
                check_written(bound->at, of);
        }
        check_given(*a, in, false);
    }
    program.is_for_any = false;
    program.scope = nullptr;
}

/* what a `self: t` leads to by one more `*`; null: nothing */
Type *Checker::receives(Type *t, Receivers by, const Environment &in)
{
    if (t->is(Type::Kind::Reference) ||
        (t->is(Type::Kind::Pointer) && by == Receivers::Pointers))
        return settled(t->element);
    if (program.is_box(*t))
        return settled(t->arguments[0]);
    const Trait *of = program.dereference_trait;
    if (by != Receivers::Library && program.receiver_trait)
        of = program.receiver_trait;
    if (!of || !program.satisfies(t, *of))
        return nullptr;
    const PathSegment target{.name = unit.intern("Target")};
    return settled(
        program.associated_type(program.standard_ref(*of, t), target, in));
}

/* whether a `self: t` of the method f leads to Self */
bool Checker::is_receiver(const Function &f, Type *t, Receivers by,
                          const Environment &in)
{
    constexpr uint32_t deepest = 100;
    const Trait *of_library = program.library_receiver_trait;
    for (uint32_t n = 0; t && n < deepest; n++) {
        if (t->is(Type::Kind::Unknown))
            return true;
        for (uint32_t i = in.outer.count; i < in.arguments.count; i++)
            if (TypeTable::known(in.arguments[i]) == t) {
                unit.error(f.parameters[0].type->at, "E0801",
                           "invalid generic `self` parameter type: `%s`",
                           Spelled(types, t).c_str());
                return true;
            }
        if (t == TypeTable::known(in.self))
            return true;
        if (by == Receivers::Library && of_library &&
            !program.satisfies(t, *of_library))
            return false;
        t = receives(t, by, in);
    }
    return false;
}

/* reference.items.associated.fn.method.self-ty */
void Checker::check_receiver(const Function &f, const Environment &in)
{
    if (!f.has_self || !in.self || !program.dereference_trait)
        return;
    const TypeSyntax &written = *f.parameters[0].type;
    Type *t = settled(program.convert(written, in));
    if (is_receiver(f, t, Receivers::Library, in))
        return;
    const Module &crate = *f.module->root();
    struct Row {
        Receivers by;
        const char *feature;
    };
    for (const Row &row :
         {Row{.by = Receivers::Traits, .feature = "arbitrary_self_types"},
          Row{.by = Receivers::Pointers,
              .feature = "arbitrary_self_types_pointers"}})
        if (is_receiver(f, t, row.by, in)) {
            if (!unit.has_feature(crate, row.feature))
                unit.error(written.at, "E0658",
                           "`%s` cannot be used as the type of `self` without "
                           "the `%s` feature",
                           Spelled(types, t).c_str(), row.feature);
            return;
        }
    unit.error(written.at, "E0307", "invalid `self` parameter type: `%s`",
               Spelled(types, t).c_str());
}

/* what f says of `type A<T> = impl B` for another type than f's own T says
   nothing of what A is */
void Checker::check_definition(const Function &f, const Type &alias)
{
    const Impl *impl = alias.function->impl;
    if (impl && impl->has_loose_lifetimes) {
        Location at = f.at;
        if (f.body && f.body->tail)
            at = f.body->tail->at;
        unit.error(at, "E0792",
                   "expected generic lifetime parameter, found `'_`");
        return;
    }
    const Environment in = program.environment_of(
        types.definition(alias.function, alias.arguments));
    Unmet missing;
    if (!impl && program.fails(in.inner, in.outer.count, in, missing)) {
        unsatisfied(f.result->at, missing);
        return;
    }
    for (uint32_t i = 0; i < alias.arguments.count; i++) {
        Type *is = alias.arguments[i];
        if (is->is(Type::Kind::Constant) || is->has_unknown)
            continue;
        if (!is->is(Type::Kind::Parameter) || is->parameter->from) {
            if (impl)
                unit.error(f.result->at, "E0792",
                           "non-defining opaque type use in defining scope");
            unit.error(f.at, "E0792",
                       "expected generic type parameter, found `%s`",
                       Spelled(types, is).c_str());
            return;
        }
        for (uint32_t n = 0; n < i; n++)
            if (alias.arguments[n] == is) {
                unit.error(f.at, nullptr,
                           "non-defining opaque type use in defining scope");
                return;
            }
    }
}

/* ... of those in t that f defines */
void Checker::check_defining(const Function &f, const Type &t)
{
    if (t.is(Type::Kind::Opaque) && t.function->is_alias &&
        program.defines(&f, nullptr, *t.function))
        check_definition(f, t);
    if (t.element)
        check_defining(f, *t.element);
    for (const Type *argument : t.arguments)
        check_defining(f, *argument);
}

/* the first lifetime that a type gives an `impl A` which f is to define, and
   which f does not itself have: 'static, or one that a `for<'a>` or `Fn(&u8)`
   binds (reference: an opaque type is defined for any lifetimes) */
class BoundLifetime
{
  public:
    BoundLifetime(const Program &of, const Function &by)
        : program(of), unit(of.unit), f(by)
    {
    }
    void type(const TypeSyntax &t);
    bool found = false;
    std::string_view name;

  private:
    void path(const Path &p);
    void given(const PathSegment &s, uint32_t count);
    void bind(const List<LifetimeParameter> &names);
    void take(std::string_view of)
    {
        if (!found)
            name = of;
        found = true;
    }

    const Program &program;
    Unit &unit;
    const Function &f;
    OwnedArray<Name> bound;
    uint32_t signatures = 0; /* around it, whose lifetimes may have no name */
};

void BoundLifetime::bind(const List<LifetimeParameter> &names)
{
    for (const LifetimeParameter &p : names)
        bound.push_back(p.name);
}

/* what the alias, which has `count` of them, gets */
void BoundLifetime::given(const PathSegment &s, uint32_t count)
{
    if (s.lifetimes.count < count && signatures)
        take("_");
    for (const Lifetime &one : s.lifetimes) {
        if (unit.is_named(one.name, "static") ||
            (signatures && unit.is_named(one.name, "_")))
            take(unit.written(one.name));
        for (const Name inner : bound)
            if (inner == one.name)
                take(unit.written(one.name));
    }
}

void BoundLifetime::path(const Path &p)
{
    const uint32_t before = bound.size();
    bind(p.binder);
    if (p.of)
        type(*p.of);
    else if (const Resolved r =
                 unit.resolve(p, p.segments.count, Namespace::Type, true);
             r.found && r.next == p.segments.count && r.found->alias &&
             r.found->alias->opaque &&
             program.defines(&f, nullptr, *r.found->alias->opaque))
        given(p.last(), r.found->alias->generics.lifetimes.count);
    for (const PathSegment &s : p.segments) {
        signatures += static_cast<uint32_t>(s.is_parenthesized);
        for (const TypeSyntax *argument : s.arguments)
            type(*argument);
        for (const TypeBinding &binding : s.bindings)
            if (binding.type)
                type(*binding.type);
        signatures -= static_cast<uint32_t>(s.is_parenthesized);
    }
    bound.resize(before);
}

void BoundLifetime::type(const TypeSyntax &t)
{
    const uint32_t before = bound.size();
    const bool is_signature = t.kind == TypeSyntax::Kind::Function;
    bind(t.binder);
    signatures += static_cast<uint32_t>(is_signature);
    if (t.kind == TypeSyntax::Kind::Opaque && signatures)
        for (const Lifetime &one : t.outlives)
            if (unit.is_named(one.name, "_"))
                take("_");
    if (t.path)
        path(*t.path);
    for (const Path *b : t.bounds)
        path(*b);
    if (t.element)
        type(*t.element);
    for (const TypeSyntax *element : t.elements)
        type(*element);
    signatures -= static_cast<uint32_t>(is_signature);
    bound.resize(before);
}

void Checker::check_defining_lifetimes(const Function &f)
{
    BoundLifetime check(program, f);
    check.type(*f.result);
    if (!check.found)
        return;
    Location at = f.at;
    if (f.body->tail)
        at = f.body->tail->at;
    unit.error(at, "E0792",
               "expected generic lifetime parameter, found `'%.*s`",
               static_cast<int>(check.name.size()), check.name.data());
}

/* a #[panic_handler] is a fn(&PanicInfo) -> !, an #[alloc_error_handler] a
   fn(Layout) -> ! */
void Checker::check_handler(const Function &f, const Environment &in)
{
    if (&f == unit.panic_handler && !unit.root->has_no_standard &&
        !unit.root->has_own_core) {
        unit.error(f.at, "E0152", "found duplicate lang item `panic_impl`");
        return;
    }
    if (f.generics.count) {
        unit.error(f.at, nullptr, "should have no type parameters");
        return;
    }
    bool is_right = f.parameters.count == 1 && f.result &&
                    program.convert(*f.result, in)->is(Type::Kind::Never);
    std::string_view what = "`#[panic_handler]`";
    std::string_view name = "PanicInfo";
    const Type *of = nullptr;
    if (f.parameters.count == 1)
        of = program.convert(*f.parameters[0].type, in);
    if (&f == unit.allocation_handler) {
        what = "`#[alloc_error_handler]`";
        name = "Layout";
    } else if (is_right) {
        is_right = of->is(Type::Kind::Reference) && !of->is_mutable;
        if (is_right)
            of = of->element;
    }
    if (is_right)
        is_right = of->is(Type::Kind::Adt) && of->adt->module->in_core &&
                   unit.is_named(of->adt->name, name.data());
    if (!is_right)
        unit.error(f.at, "E0308", "%.*s function has wrong type",
                   static_cast<int>(what.size()), what.data());
}

/* f's signature, as any type its parameters stand for has it */
void Checker::check_signature(Function &f)
{
    program.is_for_any = true;
    const Environment in = program.environment_of(
        program.with_parameters(program.any_instance(f)));
    const uint32_t errors = unit.failures();
    check_written(f.generics, in.outer.count, in);
    check_conflicts(f.generics, in.outer.count, {}, in);
    for (const Parameter &p : f.parameters)
        check_written(*p.type, in);
    if (f.result && !f.opaques.count)
        check_written(*f.result, in);
    if (f.body && f.result && unit.failures() == errors)
        check_defining(f, *program.convert(*f.result, in));
    if (f.body && f.result && unit.failures() == errors)
        check_defining_lifetimes(f);
    if (unit.failures() == errors)
        check_receiver(f, in);
    if (unit.failures() == errors)
        check_foreign_types(f, in);
    if (unit.failures() == errors &&
        (&f == unit.panic_handler || &f == unit.allocation_handler))
        check_handler(f, in);
    program.is_for_any = false;
    program.scope = nullptr;
}

/* a static's type: all threads see it */
void Checker::check_static(Constant &c)
{
    const Trait *allocator = nullptr;
    if (unit.allocator == &c)
        allocator = program.core_trait("GlobalAlloc");
    if (allocator) {
        const Environment in{.module = c.module};
        const TraitRef wanted =
            program.open_ref(*allocator, program.convert(*c.annotation, in));
        if (program.satisfies(wanted, false) == Match::None)
            unsatisfied(c.at, {.trait = wanted});
    }
    if (c.function && c.annotation)
        check_signature(*c.function);
    else if (c.annotation)
        check_written(*c.annotation, {.module = c.module});
    if (c.annotation && !c.function) {
        if (c.is_external)
            check_foreign_static(c, program.constant_type(c));
        else
            check_foreign_pointers(c.annotation, {.module = c.module});
    }
    if (c.is_external && c.annotation) {
        Type *of = program.constant_type(c);
        const Type *tail = program.unsized_tail(of);
        if (tail && !tail->is(Type::Kind::Adt))
            require_size(c.annotation->at, of);
    }
    if (!c.is_static || c.is_mutable || c.is_external ||
        c.placement.is_thread || !program.sync_trait)
        return;
    Unmet missing{.trait = program.standard_ref(*program.sync_trait,
                                                program.constant_type(c))};
    if (program.satisfies(missing.trait, false) == Match::None)
        unsatisfied(c.annotation->at, missing);
}

/* a type that an impl gives, against what its trait asks of it */
/* is_constant: ... of an `impl const` */
void Checker::check_given(const Alias &given, const Environment &in,
                          bool is_constant)
{
    if (!given.type || !given.generics.empty())
        return;
    Type *t = program.convert(*given.type, in);
    bool may_be_unsized = false;
    for (const Alias *declared : in.trait.trait->types)
        may_be_unsized = may_be_unsized || (declared->name == given.name &&
                                            declared->may_be_unsized);
    if (!may_be_unsized && !require_size(given.type->at, t))
        return;
    if (!check_written(given.type->at, t))
        return;
    const Environment of{.outer = in.trait.trait->generics,
                         .arguments = {.items = in.trait.arguments.items + 1,
                                       .count = in.trait.arguments.count - 1},
                         .self = in.self,
                         .trait = in.trait,
                         .module = in.trait.trait->module};
    for (const Alias *declared : in.trait.trait->types)
        if (declared->name == given.name)
            for (const Path *bound : declared->bounds) {
                Unmet missing;
                if (program.bound_holds(*bound, t, of, missing) &&
                    supertraits_hold(*bound, t, of, missing) &&
                    (!is_constant ||
                     program.condition_holds(*bound, t, of, Constness::Maybe,
                                             missing)))
                    continue;
                unsatisfied(given.type->at, missing);
                return;
            }
}

/* what the bound's own supertraits ask of `of`: an impl for all that have a
   trait below them says nothing of them */
bool Checker::supertraits_hold(const Path &bound, Type *of,
                               const Environment &in, Unmet &missing)
{
    constexpr uint32_t deepest = 20;
    const TraitRef trait = program.convert_trait(bound, of, in, false);
    if (!trait || supertraits_depth > deepest)
        return true;
    const Environment inner{.outer = trait.trait->generics,
                            .arguments = {.items = trait.arguments.items + 1,
                                          .count = trait.arguments.count - 1},
                            .self = of,
                            .trait = trait,
                            .module = trait.trait->module};
    supertraits_depth++;
    bool hold = true;
    for (const Path *super : trait.trait->supertraits)
        hold = hold && program.bound_holds(*super, of, inner, missing) &&
               supertraits_hold(*super, of, inner, missing);
    supertraits_depth--;
    return hold;
}

/* ... and what the trait asks of what has it.  A trait of a crate's own core
   may ask for less than the library's */
void Checker::check_supertraits(const Impl &i, const Environment &in)
{
    if (i.module->root()->has_own_core)
        return;
    const Environment of{.outer = i.trait->generics,
                         .arguments = {.items = in.trait.arguments.items + 1,
                                       .count = in.trait.arguments.count - 1},
                         .self = in.self,
                         .trait = in.trait,
                         .module = i.trait->module};
    Unmet missing;
    Location at = i.self_type->at;
    const Type *self = TypeTable::known(in.self);
    if (i.is_derived && self->is(Type::Kind::Adt))
        at = self->adt->at;
    /* (of any other it has been asked, check_implementer) */
    if (i.trait == program.copy_trait && !i.generics.empty() &&
        self->is(Type::Kind::Adt) && !i.is_negative &&
        !program.fails(self->adt->generics, 0,
                       Program::environment_of_adt(in.self), missing) &&
        !may_be_copy(at, in.self))
        return;
    for (const Path *super : i.trait->supertraits)
        if (!program.bound_holds(*super, in.self, of, missing) ||
            !supertraits_hold(*super, in.self, of, missing) ||
            (i.is_constant &&
             !program.condition_holds(*super, in.self, of, Constness::Maybe,
                                      missing)))
            unsatisfied(at, missing);
}

void Checker::lacks_item(const Impl &i, Name name)
{
    /* (a more general one has it: specialization) */
    if (i.module->in_core || i.trait->is_specialized)
        return;
    unit.error(i.at, "E0046",
               "not all trait items implemented, missing: `%.*s`",
               unit.length_of(name), unit.text_of(name));
}

/* i has all that its trait asks for, once all impls are known.  What is only
   there for a Self with a size is the checker's (check_impl) */
void Checker::check_all_given(const Impl *i)
{
    if (!i->trait)
        return;
    for (const Constant *wanted : i->trait->constants) {
        bool given = wanted->value != nullptr;
        for (const Constant *c : i->constants)
            given = given || wanted->name == c->name;
        if (!given)
            lacks_item(*i, wanted->name);
    }
    for (const Alias *wanted : i->trait->types) {
        bool given = wanted->type != nullptr;
        for (const Alias *a : i->types)
            given = given || wanted->name == a->name;
        if (!given && !unit.asks_size(wanted->generics, unit.intern("Self")))
            lacks_item(*i, wanted->name);
    }
    for (const Function *wanted : i->trait->functions) {
        bool given = wanted->body != nullptr;
        for (const Function *f : i->functions)
            given = given || wanted->name == f->name;
        if (!given && !unit.asks_size(wanted->generics, unit.intern("Self")))
            lacks_item(*i, wanted->name);
    }
}

/* what i is for, its trait, and the types that it gives */
/* type A = B, used or not: B is a type.  (what B asks for is not looked at:
   reference.items.type.generics) */
void Checker::check_alias(const Alias &a)
{
    program.is_for_any = true;
    program.is_of_alias = true;
    Environment in{.module = a.module};
    program.open_generics(a.generics, in);
    static_cast<void>(program.convert(*a.type, in));
    program.is_of_alias = false;
    program.scope = nullptr;
    program.is_for_any = false;
}

/* whether an `impl A {}` may be of the type
   (reference.items.impl.inherent.coherence) */
void Checker::check_inherent(const Impl &i, const Type &self)
{
    const Module &root = *i.module->root();
    /* (rustc_attrs: a type may let others have some) */
    if (root.in_core || root.has_own_core ||
        unit.has_feature(root, "rustc_attrs") || self.is(Type::Kind::Unknown))
        return;
    if (self.is(Type::Kind::Object) && !self.trait) {
        unit.error(i.at, "E0785",
                   "cannot define inherent `impl` for a dyn auto trait");
        return;
    }
    /* (`<A as B>::C`, whatever it is) */
    if (self.is(Type::Kind::Parameter) || self.is(Type::Kind::Opaque) ||
        (i.self_type->path && i.self_type->path->as_trait)) {
        unit.error(i.self_type->at, "E0118",
                   "no nominal type found for inherent implementation");
        return;
    }
    if (is_own_type(self, root))
        return;
    if (self.is(Type::Kind::Adt) || self.is(Type::Kind::Object))
        unit.error(i.at, "E0116",
                   "cannot define inherent `impl` for a type outside of the "
                   "crate where the type is defined");
    else
        unit.error(i.at, "E0390",
                   "cannot define inherent `impl` for primitive types");
}

void Checker::check_header(Impl &i)
{
    if (names_self(unit, *i.self_type)) {
        unit.error(i.self_type->at, nullptr,
                   "`Self` is not valid in the self type of an impl block");
        return;
    }
    if (i.trait &&
        (i.trait == program.call_trait ||
         i.trait == program.call_mutable_trait ||
         i.trait == program.call_shared_trait) &&
        !unit.has_feature(*i.module->root(), "unboxed_closures"))
        unit.error(i.trait_path->at, "E0183",
                   "manual implementations of `%.*s` are experimental",
                   unit.length_of(i.trait->name), unit.text_of(i.trait->name));
    const uint32_t errors = unit.errors;
    Environment in{.module = i.module};
    program.open_generics(i.generics, in);
    in.self = program.self_of(i, in);
    program.scope->in.self = in.self;
    check_written(i.generics, 0, in);
    check_conflicts(i.generics, 0, {}, in);
    check_written(i.self_type->at, in.self);
    if (!i.trait && unit.errors == errors)
        check_inherent(i, *TypeTable::known(in.self));
    if (i.trait && unit.errors == errors)
        in.trait = program.convert_trait(*i.trait_path, in.self, in, false);
    if (in.trait && check_written(i.trait_path->at, in.trait)) {
        program.scope->in.trait = in.trait;
        check_supertraits(i, in);
        for (const Alias *given : i.types)
            check_given(*given, in, i.is_constant);
    }
    program.scope = nullptr;
}

} // namespace rust

} // extern "C++"
