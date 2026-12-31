/*
 * objects.cpp: trait objects (reference.types.trait-object,
 * .items.traits.dyn-compatible).
 *
 * A reference to a `dyn Trait` is the value's address and that of a table for
 * the value's type and the trait: 0 (its destructor's place), its size, its
 * alignment, the functions a call can be sent to, those of the supertraits
 * first, and the tables for the supertraits.
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <utility>
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

/* in a table, in words */
static constexpr uint32_t first_function = 3;

/* ---- what the type says ---- */

/* a trait an object has: that of its type, or a supertrait of the by-th as the
   path names it */
struct ObjectTrait {
    const Trait *trait = nullptr;
    uint32_t by = 0;
    const Path *path = nullptr;
};

/* of and its supertraits, each once; one with arguments as often as it is
   named, for they may differ */
static void collect_traits(Unit &unit, const Trait &of,
                           OwnedArray<ObjectTrait> &out)
{
    out.push_back({.trait = &of});
    for (uint32_t at = 0; at < out.size(); at++)
        for (const Path *super : out[at].trait->supertraits) {
            const Trait *t = unit.trait_of_path(*super);
            bool is_new = t != nullptr;
            for (const ObjectTrait &other : out)
                if (other.trait == t && !t->generics.count)
                    is_new = false;
            for (uint32_t up = at; is_new && up; up = out[up].by)
                is_new = out[up].trait != t;
            if (is_new && t != &of)
                out.push_back({.trait = t, .by = at, .path = super});
        }
}

bool Program::is_same_instance(const TraitRef &a, const TraitRef &b)
{
    bool is_same = a.trait == b.trait;
    for (uint32_t i = 1; is_same && i < a.arguments.count; i++)
        is_same = types.resolve(a.arguments[i], false) ==
                  types.resolve(b.arguments[i], false);
    return is_same;
}

/* the supertraits of `from`, each once for what it is of: A: B<u8> + B<u16> */
void Program::add_supers(const TraitRef &from, OwnedArray<TraitRef> &out)
{
    for (const Path *path : from.trait->supertraits) {
        const Trait *t = unit.trait_of_path(*path);
        if (!t || t->marker == Marker::Always || t->marker == Marker::Sized)
            continue;
        const TraitRef super = super_ref(from, *path);
        bool is_new = true;
        for (const TraitRef &other : out)
            is_new = is_new && !is_same_instance(other, super);
        if (!is_new)
            continue;
        out.push_back(super);
        add_supers(super, out);
    }
}

void Program::object_supers(Type *object, OwnedArray<TraitRef> &out)
{
    if (object->trait)
        add_supers(principal_of(*object, object), out);
}

/* (an object, which has no size, has no `type A where Self: Sized`; one with
   parameters makes the trait no object's at all) */
List<ObjectType> Program::object_types(const Trait &of)
{
    OwnedArray<ObjectTrait> all;
    collect_traits(unit, of, all);
    OwnedArray<ObjectType> found;
    for (uint32_t i = 0; i < all.size(); i++)
        for (const Alias *a : all[i].trait->types)
            if (a->generics.empty() && a->generics.lifetimes.empty() &&
                !unit.asks_size(a->generics, unit.intern("Self")))
                found.push_back(
                    {.trait = all[i].trait, .name = a->name, .number = i});
    return unit.pool.list(found);
}

TraitRef Program::owner_of(const TraitRef &from, const ObjectType &which)
{
    OwnedArray<ObjectTrait> all;
    collect_traits(unit, *from.trait, all);
    OwnedArray<const Path *> route;
    for (uint32_t at = which.number; at; at = all[at].by)
        route.push_back(all[at].path);
    TraitRef found = from;
    for (size_t i = route.size(); i-- > 0;)
        found = super_ref(found, *route[i]);
    return found;
}

const Trait *Program::type_owner(const Trait &of, Name name)
{
    const Trait *owner = nullptr;
    OwnedArray<ObjectTrait> all;
    collect_traits(unit, of, all);
    for (const ObjectTrait &t : all)
        for (const Alias *a : t.trait->types) {
            if (a->name != name)
                continue;
            if (t.trait == &of)
                return &of;
            if (owner && owner != t.trait)
                return nullptr;
            owner = t.trait;
        }
    return owner;
}

Type *Program::object_type(Type &object, const TraitRef &of, Name name)
{
    const Trait *owner = type_owner(*of.trait, name);
    const List<ObjectType> all = object_types(*object.trait);
    Type *const *const own =
        object.arguments.items + object.trait->generics.count;
    uint32_t candidates = 0;
    Type *found = nullptr;
    for (uint32_t i = 0; i < all.count; i++)
        if (all[i].trait == owner && all[i].name == name) {
            candidates++;
            found = own[i];
        }
    if (candidates < 2)
        return found;
    const TraitRef wanted = super_named(of, *owner);
    const TraitRef principal = principal_of(object, &object);
    for (uint32_t i = 0; i < all.count; i++)
        if (all[i].trait == owner && all[i].name == name &&
            is_same_instance(owner_of(principal, all[i]), wanted))
            return own[i];
    return nullptr;
}

/* from, or its supertrait `wanted` */
TraitRef Program::super_named(const TraitRef &from, const Trait &wanted)
{
    if (!from || from.trait == &wanted)
        return from;
    TraitRef found;
    for (const Path *super : from.trait->supertraits) {
        const Trait *t = unit.trait_of_path(*super);
        if (!found && t && extends(*t, wanted))
            found = super_named(super_ref(from, *super), wanted);
    }
    return found;
}

TraitRef Program::principal_of(const Type &object, Type *self)
{
    OwnedArray<Type *> arguments;
    arguments.push_back(self);
    for (uint32_t i = 0; i < object.trait->generics.count; i++)
        arguments.push_back(object.arguments[i]);
    return {.trait = object.trait, .arguments = unit.pool.list(arguments)};
}

TraitRef Program::object_ref(Type *object, const Trait &wanted)
{
    if (!object->trait || !extends(*object->trait, wanted))
        return {};
    return super_named(principal_of(*object, object), wanted);
}

/* definition is a trait's function for an object of that trait: the object's
   table says which one is called, whatever impl or body there is */
bool Program::is_through_table(const Type &definition)
{
    const Function &f = *definition.function;
    return f.trait && !f.is_final &&
           definition.arguments[0]->is(Type::Kind::Object) &&
           object_ref(definition.arguments[0], *f.trait);
}

/* the object of a supertrait of this one's */
Type *Program::object_of_super(Type &object, const TraitRef &super)
{
    OwnedArray<Type *> arguments;
    for (uint32_t i = 1; i < super.arguments.count; i++)
        arguments.push_back(super.arguments[i]);
    for (const ObjectType &t : object_types(*super.trait))
        arguments.push_back(object_type(object, owner_of(super, t), t.name));
    return types.object(super.trait, unit.pool.list(arguments));
}

/* ---- which functions can be called ---- */

/* the type names Self itself, not one of its types */
static bool names_self(const Unit &unit, const TypeSyntax *t)
{
    if (!t)
        return false;
    bool found = names_self(unit, t->element);
    for (const TypeSyntax *element : t->elements)
        found = found || names_self(unit, element);
    if (!t->path)
        return found;
    if (t->path->of)
        return found;
    const List<PathSegment> &segments = t->path->segments;
    if (segments.count == 1 && unit.is_named(segments[0].name, "Self"))
        return true;
    for (const PathSegment &s : segments)
        for (const TypeSyntax *argument : s.arguments)
            found = found || names_self(unit, argument);
    return found;
}

/* the type is Self::name, or made of it */
bool names_own_type(const Unit &unit, const TypeSyntax *t, Name name)
{
    if (!t)
        return false;
    bool found = names_own_type(unit, t->element, name);
    for (const TypeSyntax *element : t->elements)
        found = found || names_own_type(unit, element, name);
    if (!t->path)
        return found;
    const List<PathSegment> &segments = t->path->segments;
    if (!t->path->of && segments.count == 2 &&
        unit.is_named(segments[0].name, "Self") && segments[1].name == name)
        return true;
    for (const PathSegment &s : segments)
        found = found || names_own_type(unit, s, name);
    return found;
}

bool names_own_type(const Unit &unit, const PathSegment &s, Name name)
{
    bool found = false;
    for (const TypeSyntax *argument : s.arguments)
        found = found || names_own_type(unit, argument, name);
    for (const TypeBinding &binding : s.bindings)
        found = found || names_own_type(unit, binding.type, name);
    return found;
}

/* the bound says Self of what the trait's parameters are, or leaves one to
   its default, which does */
static bool names_self_beside(const Unit &unit, const Path &bound,
                              const Trait &trait)
{
    const PathSegment &last = bound.last();
    bool found = false;
    for (const TypeSyntax *argument : last.arguments)
        found = found || names_self(unit, argument);
    for (uint32_t i = last.arguments.count; i < trait.generics.count; i++)
        found = found || names_self(unit, trait.generics[i].standard);
    return found;
}

/* `where` something of Self but that it is Send or the like, or outlives a
   lifetime */
static bool asks_of_self(Unit &unit, const Generics &of)
{
    bool asks = false;
    for (const Predicate &p : of.predicates) {
        const bool is_self = p.type->kind == TypeSyntax::Kind::Path &&
                             !p.type->path->of &&
                             p.type->path->segments.count == 1;
        const bool names = names_self(unit, p.type);
        for (const Path *bound : p.bounds) {
            const Trait *t = unit.trait_of_path(*bound);
            /* (one of core's that is not there: Iterator's functions have) */
            if (!t)
                continue;
            const bool is_marker = t->marker == Marker::Always;
            asks = asks || (names && !(is_self && is_marker));
            for (const TypeSyntax *argument : bound->last().arguments)
                asks = asks || names_self(unit, argument);
        }
    }
    return asks;
}

/* &Rc<Self>, not `&T` of a parameter that derefs to Self */
static bool is_of_pointer(const TypeSyntax &t)
{
    return t.kind == TypeSyntax::Kind::Reference && t.element->path &&
           t.element->path->last().has_arguments;
}

/* self: Box<Self>, self: Pin<&mut Self>, self: &Rc<Self>: not Self or a
   reference to it */
bool Program::is_wrapped(const Function &f) const
{
    const TypeSyntax *whole = f.parameters[0].type;
    if (whole->kind == TypeSyntax::Kind::Reference)
        whole = whole->element;
    const TypeSyntax &t = *whole;
    return !t.path || (t.path->of || t.path->segments.count != 1 ||
                       !unit.is_named(t.path->segments[0].name, "Self"));
}

/* self, not &self */
bool Program::takes_value(const Function &f) const
{
    return f.parameters[0].type->kind != TypeSyntax::Kind::Reference &&
           !is_wrapped(f);
}

/* (one `where Self: Sized` is not called through an object, and a self by
   value has no size: only FnOnce's is given by its address) */

bool Program::is_dispatched(const Function &f)
{
    if (!f.constant && f.has_self && is_wrapped(f) &&
        f.parameters[0].type->kind == TypeSyntax::Kind::Reference)
        return false;
    return !f.constant && !f.is_final && f.has_self && f.generics.empty() &&
           (!takes_value(f) || f.trait->marker == Marker::Callable) &&
           !unit.asks_size(f.generics, unit.intern("Self"));
}

void Program::require_dispatched(const Trait &of, Location at)
{
    const char *why = nullptr;
    const Function *which = nullptr;
    for (const Constant *c : of.constants)
        if (!c->is_of_type)
            why = "it has associated constants";
    for (const Alias *type : of.types)
        if ((!type->generics.empty() || !type->generics.lifetimes.empty()) &&
            !unit.asks_size(type->generics, unit.intern("Self")))
            why = "it has generic associated types";
    for (const Predicate &p : of.generics.predicates)
        for (const Path *bound : p.bounds)
            for (const TypeSyntax *argument : bound->last().arguments)
                if (!p.is_implied && names_self(unit, argument))
                    why = "it uses `Self` as a type parameter";
    for (const Path *super : of.supertraits) {
        const Trait *t = unit.trait_of_path(*super);
        if (t && names_self_beside(unit, *super, *t))
            why = "it uses `Self` as a type parameter";
        if (super->constness == Constness::Always)
            why = "it has a `const` supertrait";
        if (t && t->marker == Marker::Sized)
            why = "it requires `Self: Sized`";
        else if (t && t->marker != Marker::Always)
            require_dispatched(*t, at);
    }
    for (const Function *f : of.functions) {
        if (f->constant || f->is_final ||
            unit.asks_size(f->generics, unit.intern("Self")) ||
            of.marker == Marker::Callable)
            continue;
        bool names = names_self(unit, f->result);
        for (uint32_t i = 1; i < f->parameters.count; i++)
            names = names || names_self(unit, f->parameters[i].type);
        const char *own = nullptr;
        if (!f->has_self)
            own = "has no `self` parameter";
        else if (!f->generics.empty())
            own = "has generic type parameters";
        else if (f->is_variadic)
            own = "is C-variadic";
        else if (!f->opaques.empty())
            own = "has an `impl Trait` result";
        else if (names)
            own = "references the `Self` type in its signature";
        else if (asks_of_self(unit, f->generics))
            own = "references the `Self` type in its `where` clause";
        else if (is_wrapped(*f) && is_of_pointer(*f->parameters[0].type))
            own = "has a `self` parameter that cannot be dispatched on";
        if (own) {
            why = own;
            which = f;
        }
    }
    if (is_of_alias)
        return;
    if (which)
        unit.error(at, "E0038",
                   "the trait `%.*s` is not dyn compatible: its function "
                   "`%.*s` %s",
                   unit.length_of(of.name), unit.text_of(of.name),
                   unit.length_of(which->name), unit.text_of(which->name), why);
    else if (why)
        unit.error(at, "E0038", "the trait `%.*s` is not dyn compatible: %s",
                   unit.length_of(of.name), unit.text_of(of.name), why);
}

void Program::object_functions(const TraitRef &of, OwnedArray<Type *> &out)
{
    for (const Path *super : of.trait->supertraits)
        if (unit.trait_of_path(*super))
            object_functions(super_ref(of, *super), out);
    for (Function *f : of.trait->functions)
        if (is_dispatched(*f))
            out.push_back(types.definition(f, of.arguments));
}

/* ---- the type ---- */

/* t as a bound of an object: itself, or what an alias stands for */
void Program::traits_meant(const Trait &t, OwnedArray<const Trait *> &autos,
                           uint32_t &others)
{
    if (t.is_auto)
        autos.push_back(&t);
    else if (t.marker != Marker::Always && !t.is_alias)
        others++;
    if (t.is_alias)
        for (const Path *super : t.supertraits)
            if (const Trait *of = unit.trait_of_path(*super))
                traits_meant(*of, autos, others);
}

Type *Program::converted_object(const TypeSyntax &syntax, const Environment &in)
{
    const Path *principal = nullptr;
    const Trait *trait = nullptr;
    OwnedArray<const Trait *> autos;
    uint32_t others = 0;
    for (const Path *bound : syntax.bounds) {
        const Trait *t = unit.trait_of_path(*bound);
        const uint32_t before = others;
        if (t)
            traits_meant(*t, autos, others);
        if (others > 1 && before < 2)
            unit.error(bound->last().at, "E0225",
                       "only auto traits can be used as additional traits in a "
                       "trait object");
        /* (Send and the like say nothing of how it is used) */
        if (t && t->marker == Marker::Always)
            continue;
        trait = t;
        principal = bound;
    }
    const List<const Trait *> its{.items = autos.data(), .count = autos.size()};
    if (!principal)
        return types.object(nullptr, {}, its);
    if (trait)
        require_dispatched(*trait, principal->last().at);
    /* (what stands for Self is not a type yet) */
    Type *self = types.object(nullptr, {});
    const TraitRef from = convert_trait(*principal, self, in, false);
    if (!from || !trait)
        return types.unknown();
    OwnedArray<Type *> arguments;
    for (uint32_t i = 1; i < from.arguments.count; i++)
        arguments.push_back(from.arguments[i]);
    const List<TypeBinding> &bindings = principal->last().bindings;
    /* (what the bindings say of their generics) */
    for (const TypeBinding &binding : bindings)
        static_cast<void>(associated(from, binding, in));
    const List<ObjectType> all = object_types(*trait);
    for (const ObjectType &t : all) {
        const Name name = t.name;
        uint32_t owners = 0;
        for (const ObjectType &other : all)
            if (other.trait == t.trait && other.name == name)
                owners++;
        TraitRef owner;
        if (owners > 1)
            owner = owner_of(from, t);
        Type *found = nullptr;
        for (const TypeBinding &binding : bindings)
            if (binding.name == name && type_owner(*trait, name) == t.trait)
                found = convert(*binding.type, in);
        if (!found)
            found = bound_by_super(from, t, owner);
        if (!found) {
            unit.error(principal->last().at, "E0191",
                       "the value of the associated type `%.*s` in `%.*s` must "
                       "be specified",
                       unit.length_of(name), unit.text_of(name),
                       unit.length_of(trait->name), unit.text_of(trait->name));
            found = types.unknown();
        }
        arguments.push_back(found);
    }
    return types.object(trait, unit.pool.list(arguments), its);
}

/* trait A: Iterator<Item = u8>.  owner: which of several of its trait */
Type *Program::bound_by_super(const TraitRef &from, const ObjectType &which,
                              const TraitRef &owner)
{
    Type *found = nullptr;
    const Environment in{.outer = from.trait->generics,
                         .arguments = {.items = from.arguments.items + 1,
                                       .count = from.arguments.count - 1},
                         .self = from.self()};
    for (const Path *super : from.trait->supertraits) {
        const Trait *t = unit.trait_of_path(*super);
        if (!t)
            continue;
        for (const TypeBinding &binding : super->last().bindings)
            if (!found && binding.name == which.name &&
                type_owner(*t, binding.name) == which.trait &&
                (!owner || is_same_instance(super_named(super_ref(from, *super),
                                                        *which.trait),
                                            owner)))
                found = convert(*binding.type, in);
        if (!found)
            found = bound_by_super(super_ref(from, *super), which, owner);
    }
    return found;
}

/* ---- its table ---- */

Symbol CrateLowering::table_symbol(Type *of, Type *as)
{
    as = program.types.without_autos(as);
    for (const Table &t : tables)
        if (t.of == of && t.object == as)
            return t.symbol;
    /* (one table for all crates) */
    const uint32_t outer = std::exchange(checks, 0);
    const Layout &layout = program.layout_of(of);
    constexpr uint64_t word = 8, first = first_function;
    OwnedArray<Type *> functions;
    OwnedArray<TraitRef> supers;
    program.object_supers(as, supers);
    if (as->trait)
        program.object_functions(program.principal_of(*as, of), functions);
    StaticData data = {};
    data.bytes.resize((first + functions.size() + supers.size()) * word);
    if (program.needs_drop(of))
        write_address(data, 0, drop_symbol(of));
    write_bytes(data, word, layout.size, word);
    write_bytes(data, 2 * word, std::max(layout.align, 1u), word);
    for (uint32_t i = 0; i < functions.size(); i++) {
        const Function &f = *functions[i]->function;
        Type *own = program.implementation_of(functions[i]);
        /* (its impl is of ever larger types: no answer is found) */
        if (!own && of->is(Type::Kind::Adt)) {
            if (!is_too_deep)
                program.unit.error(
                    program.working_at, nullptr,
                    "reached the recursion limit while instantiating `%.*s`",
                    program.unit.length_of(f.name),
                    program.unit.text_of(f.name));
            is_too_deep = true;
            checks = outer;
            return 0;
        }
        /* (no one can call it: its `where` does not hold) */
        if (own && checker.is_impossible(program.environment_of(own), false))
            continue;
        Symbol symbol = 0;
        if (own && functions[i]->function->is_tracked)
            symbol = called_symbol(own);
        else if (own && !program.takes_value(*functions[i]->function))
            symbol = function_symbol(own);
        else
            symbol = callable_symbol(functions[i]);
        write_address(data, (first + i) * word, symbol);
    }
    for (uint32_t i = 0; i < supers.size(); i++)
        write_address(
            data, (first + functions.size() + i) * word,
            table_symbol(of, program.object_of_super(*as, supers[i])));
    checks = outer;
    const Symbol made = constant_data(data, static_cast<uint32_t>(word));
    tables.push_back({.of = of, .object = as, .symbol = made});
    return made;
}

/* a function of the Fn traits, with its self's address in place of a self by
   value */
SignatureTypes Program::callable_signature(Type *definition)
{
    SignatureTypes made = lowered_signature(definition);
    if (!takes_value(*definition->function))
        return made;
    OwnedArray<Type *> parameters;
    for (Type *t : made.parameters)
        parameters.push_back(t);
    parameters[0] = types.pointer(types.unit_type, true);
    made.parameters = unit.pool.list(parameters);
    return made;
}

/* the function `call`, `call_mut` or `call_once` of what is called without an
   impl: a function, a pointer to one, a closure or a reference to one of
   these; or call_once of an impl, by its self's address */
Symbol CrateLowering::callable_symbol(Type *definition, bool is_tracked)
{
    uint32_t *kept = &definition->symbol;
    if (is_tracked)
        kept = &definition->tracked_symbol;
    if (*kept)
        return *kept;
    vir::ContextScope inner;
    const Symbol symbol = private_function(".Lcall.%u");
    *kept = symbol;
    Role role = Role::Callable;
    SignatureTypes types;
    if (program.is_resuming(*definition)) {
        role = Role::Resuming;
        types = program.lowered_signature(definition);
    } else {
        types = program.callable_signature(definition);
    }
    if (is_tracked)
        types.parameters = with_location(program, types.parameters);
    lower_body(definition, symbol, role, types, definition->function->at);
    return symbol;
}

void FunctionLowering::run_callable(Type *definition,
                                    const SignatureTypes &signature)
{
    OwnedArray<Value> received;
    receive(signature, received);
    Value at = load_scalar(Scalar::Ptr, received[0]);
    Type *of = definition->arguments[0];
    current = definition->function->starts;
    constexpr size_t own_parameters = 2;
    if (received.size() > own_parameters)
        caller = load_scalar(Scalar::Ptr, received[own_parameters]);
    if (Type *own = program.implementation_of(definition)) {
        const std::array<Value, 2> arguments = {
            load(of, at), load(signature.parameters[1], received[1])};
        return_value(call_function(own, arguments.data(), result_address));
        return;
    }
    /* (a closure that is moved out of when it is called drops the rest) */
    Type *dropped = nullptr;
    if (program.takes_value(*definition->function) &&
        of->is(Type::Kind::Closure) && of->closure->use != Use::Move)
        dropped = of;
    const Value self_address = at;
    while (of->is(Type::Kind::Reference)) {
        at = load(of, at);
        of = of->element;
    }
    Type *tuple = signature.parameters[1];
    const Layout &layout = program.layout_of(tuple);
    OwnedArray<Value> arguments;
    List<Type *> parameters = tuple->arguments;
    Value callee;
    const bool is_async =
        definition->function->trait->marker == Marker::AsyncCallable;
    if (is_async && program.takes_value(*definition->function) &&
        of->is(Type::Kind::Closure) &&
        program.once_made(of) != of->closure->result) {
        dropped = nullptr;
        callee = b.symbol_address(crate.once_symbol(of));
        parameters = program.closure_signature(of).parameters;
        arguments.push_back(at);
    } else if (of->is(Type::Kind::Closure)) {
        callee = b.symbol_address(crate.closure_symbol(of));
        const SignatureTypes own = program.closure_signature(of);
        parameters = own.parameters;
        if (!of->closure->captures.empty())
            arguments.push_back(at);
    } else if (of->is(Type::Kind::Definition)) {
        callee = b.symbol_address(crate.function_symbol(of));
    } else {
        VCHECK(of->is(Type::Kind::Function));
        callee = load(of, at);
    }
    for (const FieldLayout &field : layout.variants[0])
        arguments.push_back(
            load(field.type,
                 b.offset(received[1], static_cast<int64_t>(field.offset))));
    if (of->is(Type::Kind::Closure) && program.is_tracked_closure(*of)) {
        if (definition->arguments[0]->is(Type::Kind::Reference))
            current = referring();
        arguments.push_back(location());
        parameters = with_location(program, parameters);
    }
    if (dropped)
        own(dropped, self_address);
    const Value made = call(callee, parameters, signature.result,
                            arguments.data(), result_address, nullptr);
    end_scope(0);
    if (!b.is_terminated())
        return_value(made);
}

/* ---- calls ---- */

/* what a pointer to `to` has beside the address is of these, where one to
   `from` becomes one: of what is at the ends of two structs */
void Program::reach_tails(Type *&from, Type *&to)
{
    while (to->is(Type::Kind::Adt)) {
        const uint32_t last = to->adt->variants[0].fields.count - 1;
        from = layout_of(from).variants[0][last].type;
        to = layout_of(to).variants[0][last].type;
    }
}

Value FunctionLowering::unsize(Value v, Type *from, Type *to, Value into)
{
    program.reach_tails(from, to);
    if (!to->is(Type::Kind::Object))
        return make_fat(v, size_constant(from->length), into);
    Value table;
    if (!from->is(Type::Kind::Object)) {
        table = b.symbol_address(crate.table_symbol(from, to));
    } else if (program.types.without_autos(from) ==
               program.types.without_autos(to)) {
        table = b.convert(open_fat(v).length, Scalar::U64, Scalar::Ptr);
        v = open_fat(v).address;
    } else {
        /* (every table starts with what a trait that is none has) */
        table = b.convert(open_fat(v).length, Scalar::U64, Scalar::Ptr);
        OwnedArray<Type *> functions;
        OwnedArray<TraitRef> supers;
        program.object_functions(program.principal_of(*from, from), functions);
        program.object_supers(from, supers);
        for (uint32_t i = 0; i < supers.size(); i++)
            if (supers[i].trait == to->trait &&
                program.object_of_super(*from, supers[i]) ==
                    program.types.without_autos(to))
                table = table_part(Scalar::Ptr, v,
                                   first_function + functions.size() + i);
        v = open_fat(v).address;
    }
    return make_fat(v, b.convert(table, Scalar::Ptr, Scalar::U64), into);
}

/* a struct around a pointer, as the same around one with a length or table:
   the other fields are as they were */
Value FunctionLowering::unsize_struct(Value v, Type *from, Type *to, Value into)
{
    if (b.is_terminated())
        return anything(to, into);
    if (!into.id)
        into = slot_of(to);
    const List<FieldLayout> &old = program.layout_of(from).variants[0];
    const List<FieldLayout> &made = program.layout_of(to).variants[0];
    for (uint32_t i = 0; i < old.count; i++) {
        const Value part = b.offset(v, static_cast<int64_t>(old[i].offset));
        const Value at = b.offset(into, static_cast<int64_t>(made[i].offset));
        Type *type = old[i].type;
        if (type == made[i].type || !program.layout_of(type).size)
            store(type, at, load(type, part));
        else if (type->is(Type::Kind::Adt))
            unsize_struct(part, type, made[i].type, at);
        else
            unsize(load(type, part), type->element, made[i].type->element, at);
    }
    return into;
}

/* the how manieth word of the table that the reference `object` has */
Value FunctionLowering::table_part(Scalar s, Value object, uint32_t part)
{
    return table_word(s, open_fat(object).length, part);
}

Value FunctionLowering::table_word(Scalar s, Value table, uint32_t part)
{
    constexpr int64_t word = 8;
    return load_scalar(s, b.offset(b.convert(table, Scalar::U64, Scalar::Ptr),
                                   word * static_cast<int64_t>(part)));
}

/* ---- what has no size ---- */

/* n as the next multiple of a power of two */
Value FunctionLowering::rounded_up(Value n, Value align)
{
    const Value most =
        combine(Binary::Sub, combine(Binary::Add, n, align), size_constant(1));
    return combine(Binary::And, most,
                   combine(Binary::Sub, size_constant(0), align));
}

/* the smaller of an alignment and what a packed type has */
Value FunctionLowering::no_more_than(Value align, uint32_t packed)
{
    return b.select(b.compare(Compare::Gt, align, size_constant(packed), false),
                    size_constant(packed), align);
}

/* the size and alignment of a t, whose pointers have `length` beside the
   address if it has no size itself */
Extent FunctionLowering::extent_of(Type *t, Value length)
{
    const Layout &layout = program.layout_of(t);
    const Value align = size_constant(std::max(layout.align, 1u));
    if (!program.unsized_tail(t))
        return {.size = size_constant(layout.size), .align = align};
    if (t->is(Type::Kind::Str))
        return {.size = length, .align = align};
    if (t->is(Type::Kind::Slice)) {
        const uint64_t stride = program.layout_of(t->element).size;
        return {.size = combine(Binary::Mul, length, size_constant(stride)),
                .align = align};
    }
    if (t->is(Type::Kind::Object))
        return {.size = table_word(Scalar::U64, length, 1),
                .align = table_word(Scalar::U64, length, 2)};
    const List<FieldLayout> &fields = layout.variants[0];
    const FieldLayout &last = fields[fields.count - 1];
    Extent end = extent_of(last.type, length);
    if (layout.packed)
        end.align = no_more_than(end.align, layout.packed);
    const Value size =
        combine(Binary::Add, rounded_up(size_constant(last.offset), end.align),
                end.size);
    /* (the larger of two powers of two) */
    const Value most = rounded_up(align, end.align);
    return {.size = rounded_up(size, most), .align = most};
}

/* the `extern { type A; }` that t is or ends with; null: none */
Type *FunctionLowering::external_tail(Type *t) const
{
    while (t->is(Type::Kind::Adt) && !t->adt->is_external) {
        const List<List<FieldLayout>> &variants = program.layout_of(t).variants;
        if (t->adt->is_enum || variants.empty() || variants[0].empty())
            return nullptr;
        t = TypeTable::known(variants[0][variants[0].count - 1].type);
    }
    if (t->is(Type::Kind::Adt))
        return t;
    return nullptr;
}

/* the index-th field of the t at whole.  An object's place in what it ends
   depends on its alignment */
Reached FunctionLowering::field_of(Type *t, const Reached &whole,
                                   uint32_t index)
{
    const FieldLayout &field = program.layout_of(t).variants[0][index];
    const Type *tail = program.unsized_tail(field.type);
    Type *external = nullptr;
    if (field.offset)
        external = external_tail(field.type);
    if (external && !b.is_terminated()) {
        /* (where it is depends on how it is aligned, which nobody knows) */
        const Spelled name(types, external);
        std::array<char, 200> message{};
        snprintf(message.data(), message.size(),
                 "attempted to compute the size or alignment of extern type "
                 "`%s`",
                 name.c_str());
        const Value said = text(message.data());
        call_function(
            types.definition(program.lang_function("panic_nounwind"), {}),
            &said, {});
        if (!b.is_terminated())
            b.trap();
        b.place(b.label());
    }
    if (!tail)
        return {.address = b.offset(whole.address,
                                    static_cast<int64_t>(field.offset))};
    if (!tail->is(Type::Kind::Object))
        return {.address =
                    b.offset(whole.address, static_cast<int64_t>(field.offset)),
                .length = whole.length};
    Value align = extent_of(field.type, whole.length).align;
    if (const uint32_t packed = program.layout_of(t).packed)
        align = no_more_than(align, packed);
    return {.address = b.offset(whole.address,
                                rounded_up(size_constant(field.offset), align)),
            .length = whole.length};
}

Value FunctionLowering::call_dispatched(Type *definition,
                                        const Value *arguments, Value into)
{
    Type *object = definition->arguments[0];
    OwnedArray<Type *> functions;
    program.object_functions(program.principal_of(*object, object), functions);
    /* (one of a supertrait that is there twice: that of its arguments) */
    uint32_t slot = 0, candidates = 0;
    bool is_exact = false;
    for (uint32_t i = 0; i < functions.size(); i++) {
        if (functions[i]->function != definition->function)
            continue;
        candidates++;
        if (!is_exact)
            slot = i;
        is_exact =
            is_exact || types.erase(functions[i]) == types.erase(definition);
    }
    if (!candidates || (candidates > 1 && !is_exact)) {
        unit.unsupported(definition->function->at,
                         "a call of this function of a trait object");
        return anything(program.lowered_signature(definition).result, into);
    }
    SignatureTypes signature = program.lowered_signature(definition);
    OwnedArray<Type *> parameters;
    OwnedArray<Value> given;
    for (uint32_t i = 0; i < signature.parameters.count; i++) {
        parameters.push_back(signature.parameters[i]);
        given.push_back(arguments[i]);
    }
    /* (a Box<Self> is given as the address in it, as a Box of what has a size
       is) */
    Value object_address, table;
    if (program.is_wrapped(*definition->function)) {
        constexpr int64_t word = 8;
        object_address = load_scalar(Scalar::Ptr, arguments[0]);
        table = load_scalar(Scalar::U64, b.offset(arguments[0], word));
    } else {
        const Reached fat = open_fat(arguments[0]);
        object_address = fat.address;
        table = fat.length;
    }
    parameters[0] = types.pointer(types.unit_type, false);
    given[0] = object_address;
    /* (each impl's asks for it, as the trait's does: is_tracked) */
    if (definition->function->is_tracked) {
        parameters.push_back(types.pointer(types.unit_type, false));
        given.push_back(location());
    }
    const Value callee = table_word(Scalar::Ptr, table, first_function + slot);
    return call(callee,
                {.items = parameters.data(), .count = parameters.size()},
                signature.result, given.data(), into, nullptr);
}

} // namespace rust

} // extern "C++"
