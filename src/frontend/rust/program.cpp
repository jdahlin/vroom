/*
 * program.cpp: the types that syntax means and the functions that names
 * stand for (program.h).
 */
#include "program.h"

#include <array>

#include "intrinsics.h"

namespace rust
{

struct MarkerRow {
    const char *name;
    Marker marker;
};
static constexpr auto markers = std::to_array<MarkerRow>({
    {.name = "Sized", .marker = Marker::Always},
    {.name = "Send", .marker = Marker::Always},
    {.name = "Sync", .marker = Marker::Always},
    {.name = "Copy", .marker = Marker::Copy},
    {.name = "Eq", .marker = Marker::Eq},
    {.name = "__Integer", .marker = Marker::Integer},
    {.name = "__Signed", .marker = Marker::Signed},
    {.name = "__Unsigned", .marker = Marker::Unsigned},
    {.name = "__Float", .marker = Marker::Float},
    {.name = "__Primitive", .marker = Marker::Primitive},
    {.name = "__EqualParts", .marker = Marker::EqualParts},
    {.name = "__CloneParts", .marker = Marker::CloneParts},
    {.name = "__DebugParts", .marker = Marker::DebugParts},
});

Trait *Program::required_trait(const char *name, Marker marker)
{
    Trait *t = unit.entry(unit.intern(name)).prelude.trait;
    VCHECK(t);
    t->marker = marker;
    return t;
}

Program::Program(Unit &crate_unit) : unit(crate_unit), types(crate_unit)
{
    for (const MarkerRow &row : markers)
        required_trait(row.name, row.marker);
    copy_trait = trait_named(unit.intern("Copy"));
    equal_trait = required_trait("PartialEq", Marker::None);
    compare_trait = required_trait("PartialOrd", Marker::None);
    clone_trait = required_trait("Clone", Marker::None);
    debug_trait = required_trait("Debug", Marker::None);
    display_trait = required_trait("Display", Marker::None);
    iterator_trait = required_trait("Iterator", Marker::None);
}

Trait *Program::trait_named(Name name) const
{
    return item_named(name, &Definitions::trait);
}

Type *Program::prelude_type(const char *name, List<Type *> arguments)
{
    Adt *a = unit.entry(unit.intern(name)).prelude.adt;
    VCHECK(a);
    return types.adt(a, arguments);
}

Function *Program::prelude_function(const char *name) const
{
    Function *f = unit.entry(unit.intern(name)).prelude.function;
    VCHECK(f);
    return f;
}

/* ---- the types syntax means ---- */

/* a generic item's arguments as s gives them */
List<Type *> Program::arguments_of(const PathSegment &s,
                                   const List<Generic> &of,
                                   const Environment &in)
{
    OwnedArray<Type *> arguments;
    for (TypeSyntax *argument : s.arguments)
        arguments.append(convert(*argument, in));
    bool left_out = !s.has_arguments && in.allows_unknown;
    if (arguments.size() != of.count && !left_out)
        unit.error(s.at, "E0107",
                   "`%.*s` takes %u generic arguments but %zu were supplied",
                   unit.length_of(s.name), unit.text_of(s.name), of.count,
                   static_cast<size_t>(arguments.size()));
    while (arguments.size() < of.count)
        arguments.append(types.unknown());
    arguments.resize(of.count);
    return unit.pool.list(arguments);
}

Type *Program::type_of_segment(const PathSegment &s, const Environment &in)
{
    if (unit.is_named(s.name, "Self"))
        return in.self;
    /* (a function's generic hides its impl's) */
    for (uint32_t i = 0; i < in.inner.count; i++)
        if (in.inner[i].name == s.name)
            return in.arguments[in.outer.count + i];
    for (uint32_t i = 0; i < in.outer.count; i++)
        if (in.outer[i].name == s.name)
            return in.arguments[i];
    if (Adt *a = item_named(s.name, &Definitions::adt))
        return types.adt(a, arguments_of(s, a->generics, in));
    if (Alias *a = item_named(s.name, &Definitions::alias)) {
        if (a->converting) {
            unit.error(a->at, "E0391", "cycle when expanding type alias");
            return types.unknown();
        }
        a->converting = true;
        Environment of{.inner = a->generics,
                       .arguments = arguments_of(s, a->generics, in)};
        Type *t = convert(*a->type, of);
        a->converting = false;
        return t;
    }
    return types.named(s.name);
}

static bool declares_type(const Trait &t, Name name)
{
    bool declares = false;
    for (const Alias *a : t.types)
        declares = declares || a->name == name;
    return declares;
}

const Trait *Program::trait_declaring(const PathSegment &s, Name name,
                                      const Environment &in) const
{
    if (unit.is_named(s.name, "Self")) {
        if (in.trait && declares_type(*in.trait, name))
            return in.trait;
        return nullptr;
    }
    for (List<Generic> generics : {in.inner, in.outer})
        for (const Generic &g : generics) {
            if (g.name != s.name)
                continue;
            for (const Path *bound : g.bounds) {
                const Trait *t = trait_named(bound->last().name);
                if (t && declares_type(*t, name))
                    return t;
            }
            return nullptr;
        }
    return nullptr;
}

Type *Program::associated_type(Type *of, Name name, const Trait *only)
{
    of = TypeTable::known(of);
    if (of->is(Type::Kind::Unknown))
        return nullptr;
    for (Trait *t : unit.traits) {
        if ((only && t != only) || !declares_type(*t, name))
            continue;
        FoundImpl found;
        if (!find_impl(*t, of, false, found))
            continue;
        for (const Alias *a : found.impl->types)
            if (a->name == name) {
                Environment in{.outer = found.impl->generics,
                               .arguments = found.arguments,
                               .self = of,
                               .trait = t};
                return convert(*a->type, in);
            }
    }
    return nullptr;
}

Type *Program::type_of_path(const Path &path, uint32_t segments,
                            const Environment &in)
{
    Type *t = nullptr;
    uint32_t next = 0;
    if (path.of) {
        t = convert(*path.of, in);
    } else {
        if (!segments)
            return nullptr;
        t = type_of_segment(path.segments[next++], in);
    }
    for (; t && next < segments; next++) {
        const Trait *only = nullptr;
        if (next == 1 && !path.of)
            only = trait_declaring(path.segments[0], path.segments[1].name, in);
        t = associated_type(t, path.segments[next].name, only);
    }
    return t;
}

Type *Program::convert(const TypeSyntax &syntax, const Environment &in)
{
    constexpr uint32_t deepest = 200;
    if (depth > deepest) {
        unit.unsupported(syntax.at, "a type nested this deep");
        return types.unknown();
    }
    depth++;
    Type *t = converted(syntax, in);
    depth--;
    return t;
}

Type *Program::converted(const TypeSyntax &syntax, const Environment &in)
{
    switch (syntax.kind) {
    case TypeSyntax::Kind::Path: {
        const Path &path = *syntax.path;
        Type *t = type_of_path(path, path.segments.count, in);
        if (t)
            return t;
        /* (an associated type of a type not found yet) */
        const PathSegment &last = path.last();
        if (path.segments.count > 1) {
            Type *of = type_of_path(path, path.segments.count - 1, in);
            if (of && TypeTable::known(of)->is(Type::Kind::Unknown))
                return types.unknown();
        }
        if (path.segments.count > 1 || path.of)
            unit.error(last.at, "E0220", "associated type `%.*s` not found",
                       unit.length_of(last.name), unit.text_of(last.name));
        else
            unit.error(last.at, "E0412", "cannot find type `%.*s`",
                       unit.length_of(last.name), unit.text_of(last.name));
        return types.unknown();
    }
    case TypeSyntax::Kind::Reference:
        return types.reference(convert(*syntax.element, in), syntax.is_mutable);
    case TypeSyntax::Kind::Pointer:
        return types.pointer(convert(*syntax.element, in), syntax.is_mutable);
    case TypeSyntax::Kind::Array: {
        Type *element = convert(*syntax.element, in);
        return types.array(element, length_of(*syntax.length, in));
    }
    case TypeSyntax::Kind::Slice:
        return types.slice(convert(*syntax.element, in));
    case TypeSyntax::Kind::Never:
        return types.never;
    case TypeSyntax::Kind::Tuple:
    case TypeSyntax::Kind::Function: {
        OwnedArray<Type *> elements;
        for (const TypeSyntax *element : syntax.elements)
            elements.append(convert(*element, in));
        if (syntax.kind == TypeSyntax::Kind::Tuple)
            return types.tuple(unit.pool.list(elements));
        Type *result = types.unit_type;
        if (syntax.element)
            result = convert(*syntax.element, in);
        return types.function(unit.pool.list(elements), result);
    }
    case TypeSyntax::Kind::Inferred:
        if (!in.allows_unknown)
            unit.error(syntax.at, "E0121",
                       "the placeholder `_` is not allowed in an item's "
                       "signature");
        return types.unknown();
    }
    return types.unknown();
}

/* ---- functions ---- */

uint32_t Program::generic_count(const Function &f)
{
    uint32_t count = f.generics.count;
    if (f.impl)
        count += f.impl->generics.count;
    if (f.trait)
        count++;
    return count;
}

bool Program::extends(const Trait &t, const Trait &wanted)
{
    if (&t == &wanted)
        return true;
    constexpr uint32_t deepest = 100;
    if (depth > deepest)
        return false;
    depth++;
    bool found = false;
    for (const Path *super : t.supertraits) {
        const Trait *of = trait_named(super->last().name);
        found = found || (of && extends(*of, wanted));
    }
    depth--;
    return found;
}

bool Program::is_bounded(const Type &parameter, const Trait &t)
{
    bool found = parameter.self_trait && extends(*parameter.self_trait, t);
    for (const Path *bound : parameter.bounds) {
        const Trait *of = trait_named(bound->last().name);
        found = found || (of && extends(*of, t));
    }
    return found;
}

Type *Program::with_parameters(Type *definition)
{
    const Function &f = *definition->function;
    OwnedArray<Type *> arguments;
    for (Type *argument : definition->arguments) {
        Type *made = types.unknown();
        made->found = argument;
        made->is_parameter = true;
        arguments.append(made);
    }
    uint32_t next = 0;
    if (f.trait)
        arguments[next++]->self_trait = f.trait;
    else if (f.impl)
        for (const Generic &g : f.impl->generics)
            arguments[next++]->bounds = g.bounds;
    for (const Generic &g : f.generics)
        arguments[next++]->bounds = g.bounds;
    return types.definition(definition->function, unit.pool.list(arguments));
}

Environment Program::environment_of(Type *definition)
{
    const Function &f = *definition->function;
    Environment in{.inner = f.generics, .arguments = definition->arguments};
    if (f.trait) {
        in.self = in.arguments[0];
        in.trait = f.trait;
        in.arguments.items++;
        in.arguments.count--;
    } else if (f.impl) {
        in.outer = f.impl->generics;
        in.self = convert(*f.impl->self_type, in);
        in.trait = f.impl->trait;
    }
    return in;
}

SignatureTypes Program::signature_of(Type *definition)
{
    const Function &f = *definition->function;
    Environment in = environment_of(definition);
    OwnedArray<Type *> parameters;
    for (const Parameter &p : f.parameters)
        parameters.append(convert(*p.type, in));
    SignatureTypes signature{.parameters = unit.pool.list(parameters),
                             .result = types.unit_type};
    if (f.result)
        signature.result = convert(*f.result, in);
    return signature;
}

Type *Program::implementation_of(Type *definition)
{
    const Function &f = *definition->function;
    if (!f.trait)
        return definition;
    FoundImpl found;
    if (!find_impl(*f.trait, definition->arguments[0], false, found))
        return nullptr;
    for (Function *own : found.impl->functions) {
        if (own->name != f.name)
            continue;
        OwnedArray<Type *> arguments;
        for (Type *argument : found.arguments)
            arguments.append(argument);
        for (uint32_t i = 1; i < definition->arguments.count; i++)
            arguments.append(definition->arguments[i]);
        /* (E0049, found where the impl is checked) */
        if (arguments.size() != generic_count(*own))
            return nullptr;
        return types.definition(own, unit.pool.list(arguments));
    }
    return definition;
}

} // namespace rust
