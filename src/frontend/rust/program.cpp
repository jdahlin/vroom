/*
 * program.cpp: the types that syntax means and the functions that names
 * stand for (program.h).
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include <utility>
#include "common/fail.h"

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

struct MarkerRow {
    const char *name;
    Marker marker;
};
/* by what core calls them */
static constexpr auto lang_markers = std::to_array<MarkerRow>({
    {.name = "sized", .marker = Marker::Sized},
    {.name = "send_trait", .marker = Marker::Always},
    {.name = "sync", .marker = Marker::Always},
    {.name = "freeze", .marker = Marker::Always},
    {.name = "destruct", .marker = Marker::Always},
    {.name = "pointee_trait", .marker = Marker::Always},
    {.name = "try_as_dyn", .marker = Marker::Reflected},
    {.name = "tuple_trait", .marker = Marker::Tuple},
    {.name = "unsize", .marker = Marker::Unsize},
    {.name = "field", .marker = Marker::Field},
    {.name = "fn_ptr_trait", .marker = Marker::FunctionPointer},
    {.name = "transmute_trait", .marker = Marker::Transmutable},
    {.name = "copy", .marker = Marker::Copy},
    {.name = "discriminant_kind", .marker = Marker::Always},
    {.name = "fn", .marker = Marker::Callable},
    {.name = "fn_mut", .marker = Marker::Callable},
    {.name = "fn_once", .marker = Marker::Callable},
    {.name = "async_fn", .marker = Marker::AsyncCallable},
    {.name = "async_fn_mut", .marker = Marker::AsyncCallable},
    {.name = "async_fn_once", .marker = Marker::AsyncCallable},
});
/* the stand-in's own */
static constexpr auto markers = std::to_array<MarkerRow>({
    {.name = "__Integer", .marker = Marker::Integer},
    {.name = "__Signed", .marker = Marker::Signed},
    {.name = "__Unsigned", .marker = Marker::Unsigned},
    {.name = "__Float", .marker = Marker::Float},
    {.name = "__Primitive", .marker = Marker::Primitive},
    {.name = "__EqualParts", .marker = Marker::EqualParts},
    {.name = "__TotalParts", .marker = Marker::TotalParts},
    {.name = "__CompareParts", .marker = Marker::CompareParts},
    {.name = "__OrderParts", .marker = Marker::OrderParts},
    {.name = "__CloneParts", .marker = Marker::CloneParts},
    {.name = "__DebugParts", .marker = Marker::DebugParts},
});

/* by Operator */
struct OperatorRow {
    const char *name, *assigning;
};
static constexpr auto operator_names = std::to_array<OperatorRow>({
    {.name = "add", .assigning = "add_assign"},
    {.name = "sub", .assigning = "sub_assign"},
    {.name = "mul", .assigning = "mul_assign"},
    {.name = "div", .assigning = "div_assign"},
    {.name = "rem", .assigning = "rem_assign"},
    {.name = "bitand", .assigning = "bitand_assign"},
    {.name = "bitor", .assigning = "bitor_assign"},
    {.name = "bitxor", .assigning = "bitxor_assign"},
    {.name = "shl", .assigning = "shl_assign"},
    {.name = "shr", .assigning = "shr_assign"},
});

const Definitions &Program::library_item(const char *name) const
{
    const Definitions *d = unit.definitions(unit.library, unit.intern(name));
    VCHECK(d);
    return *d;
}

/* what 1.101 calls some of 1.49's */
struct NewerName {
    const char *name, *newer;
};
static constexpr auto newer_names = std::to_array<NewerName>({
    {.name = "option_type", .newer = "Option"},
    {.name = "result_type", .newer = "Result"},
    {.name = "debug_trait", .newer = "Debug"},
    {.name = "send_trait", .newer = "Send"},
    {.name = "try", .newer = "Try"},
});

static bool is_item_called(const Unit &unit, const LangItem &item,
                           const char *name)
{
    if (unit.is_named(item.name, name))
        return true;
    for (const NewerName &row : newer_names)
        if (!strcmp(row.name, name))
            return unit.is_named(item.name, row.newer);
    return false;
}

Trait *Program::lang_trait(const char *name) const
{
    Trait *found = nullptr;
    for (const LangItem &item : unit.lang_items)
        if (is_item_called(unit, item, name) && item.trait)
            found = item.trait;
    return found;
}

Function *Program::lang_function(const char *name) const
{
    Function *found = nullptr;
    for (const LangItem &item : unit.lang_items)
        if (is_item_called(unit, item, name) && item.function)
            found = item.function;
    VCHECK(found);
    return found;
}

/* t is a struct that CoerceUnsized has an impl for: around one pointer, in its
   first type argument */
bool Program::is_coercible(const Type &t) const
{
    if (!t.is(Type::Kind::Adt) || t.arguments.empty() || !coerce_trait)
        return false;
    for (Impl *i = coerce_trait->first_impl; i; i = i->next_of_trait) {
        const Path *path = i->self_type->path;
        if (i->self_type->kind != TypeSyntax::Kind::Path || path->of)
            continue;
        const Resolved r =
            unit.resolve(*path, path->segments.count, Namespace::Type, false);
        if (r.found && r.found->adt == t.adt)
            return true;
    }
    return false;
}

/* Box<content>, of alloc's own allocator */
Type *Program::box_of(Type *content)
{
    std::array<Type *, 2> arguments = {content, nullptr};
    VCHECK(box->generics.count == 2);
    arguments[1] = convert(*box->generics[1].standard, {.module = box->module});
    return types.adt(box, unit.pool.list(arguments.data(), arguments.size()));
}

Trait *Program::core_trait(const char *name) const
{
    for (Trait *t : unit.traits)
        if (t->module->in_core && unit.is_named(t->name, name))
            return t;
    return nullptr;
}

Adt *Program::lang_adt(const char *name) const
{
    Adt *found = nullptr;
    for (const LangItem &item : unit.lang_items)
        if (is_item_called(unit, item, name) && item.adt)
            found = item.adt;
    VCHECK(found);
    return found;
}

Program::Program(Unit &crate_unit) : unit(crate_unit), types(crate_unit, *this)
{
    for (const MarkerRow &row : lang_markers)
        if (Trait *t = lang_trait(row.name))
            t->marker = row.marker;
    for (const MarkerRow &row : markers)
        library_item(row.name).trait->marker = row.marker;
    copy_trait = lang_trait("copy");
    sized_trait = lang_trait("sized");
    call_trait = lang_trait("fn_once");
    call_mutable_trait = lang_trait("fn_mut");
    call_shared_trait = lang_trait("fn");
    try_trait = lang_trait("try");
    dereference_trait = lang_trait("deref");
    library_receiver_trait = lang_trait("legacy_receiver");
    receiver_trait = lang_trait("receiver");
    /* (1.49's name for it) */
    if (!library_receiver_trait)
        library_receiver_trait = std::exchange(receiver_trait, nullptr);
    dereference_mutable_trait = lang_trait("deref_mut");
    drop_trait = lang_trait("drop");
    destruct_trait = lang_trait("destruct");
    for (const LangItem &item : unit.lang_items) {
        if (unit.is_named(item.name, "owned_box"))
            box = item.adt;
        else if (unit.is_named(item.name, "box_free"))
            box_free = item.function;
        else if (unit.is_named(item.name, "exchange_malloc"))
            box_allocate = item.function;
    }
    for (Adt *a : unit.adts)
        if (a->module->in_core && unit.is_named(a->name, "CStr"))
            c_string = a;
    coerce_trait = lang_trait("coerce_unsized");
    unsize_trait = lang_trait("unsize");
    reborrow_trait = lang_trait("reborrow");
    share_trait = lang_trait("coerce_shared");
    index_trait = lang_trait("index");
    index_mutable_trait = lang_trait("index_mut");
    discriminant_trait = lang_trait("discriminant_kind");
    into_iterator_trait = core_trait("IntoIterator");
    from_trait = core_trait("From");
    future_trait = lang_trait("future_trait");
    async_drop_trait = lang_trait("async_drop");
    if (async_drop_trait)
        async_drop = lang_function("async_drop_in_place");
    into_future_trait = core_trait("IntoFuture");
    async_iterator_trait = lang_trait("async_iterator");
    fused_iterator_trait = lang_trait("fused_iterator");
    coroutine_trait = lang_trait("coroutine");
    unpin_trait = lang_trait("unpin");
    sync_trait = lang_trait("sync");
    async_calls = {lang_trait("async_fn"), lang_trait("async_fn_mut"),
                   lang_trait("async_fn_once")};
    equal_trait = lang_trait("eq");
    structural_trait = lang_trait("structural_peq");
    compare_trait = lang_trait("partial_ord");
    clone_trait = lang_trait("clone");
    debug_trait = lang_trait("debug_trait");
    pointee_trait = lang_trait("pointee_trait");
    static_assert(operator_names.size() == operator_count);
    for (size_t i = 0; i < operator_count; i++) {
        operators[i] = lang_trait(operator_names[i].name);
        assigning[i] = lang_trait(operator_names[i].assigning);
        VCHECK(operators[i] && assigning[i]);
    }
    negate_trait = lang_trait("neg");
    not_trait = lang_trait("not");
    /* (1.49 has no such name for these) */
    total_trait = library_item("Eq").trait;
    order_trait = library_item("Ord").trait;
    display_trait = library_item("Display").trait;
    iterator_trait = library_item("Iterator").trait;
    VCHECK(copy_trait && sized_trait && call_trait && equal_trait &&
           compare_trait && clone_trait && debug_trait && negate_trait &&
           not_trait);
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
        const Trait *of = unit.trait_of_path(*super);
        found = found || (of && extends(*of, wanted));
    }
    depth--;
    return found;
}

Type *Program::prelude_type(const char *name, List<Type *> arguments)
{
    Adt *a = library_item(name).adt;
    VCHECK(a);
    return types.adt(a, arguments);
}

Function *Program::prelude_function(const char *name) const
{
    Function *f = library_item(name).function;
    VCHECK(f);
    return f;
}

/* t is written at `at`: an f16 or an f128 is for who asks for it */
void Program::require_type(const Type &t, const Module &in, Location at)
{
    if (t.is_half())
        unit.require_feature(in, at, "f16", "the type `f16` is unstable");
    if (t.is_quad())
        unit.require_feature(in, at, "f128", "the type `f128` is unstable");
}

/* ---- the types syntax means ---- */

/* A<Item = B> is for the bounds that a trait makes */
void Program::refuse_bindings(const PathSegment &s)
{
    for (const TypeBinding &b : s.bindings)
        unit.error(b.at, "E0229",
                   "associated item constraints are not allowed here");
}

/* what s names has no generics */
void Program::refuse_arguments(const PathSegment &s)
{
    if (!s.arguments.empty() || !s.lifetimes.empty())
        unit.error(s.at, "E0109", "generic arguments are not allowed on `%.*s`",
                   unit.length_of(s.name), unit.text_of(s.name));
    refuse_bindings(s);
}

/* a generic item's arguments as s gives them */
List<Type *> Program::arguments_of(const PathSegment &s,
                                   const List<Generic> &of,
                                   const Environment &in)
{
    const bool is_type = std::exchange(is_written_type, false);
    refuse_bindings(s);
    OwnedArray<Type *> arguments;
    for (uint32_t i = 0; i < s.arguments.count && i < of.count; i++) {
        const Location at = s.arguments[i]->at;
        if (of[i].unstable && unit.is_of_library(of[i].at) &&
            !unit.is_of_library(at))
            unit.gate(*unit.root, at, unit.written(of[i].unstable),
                      unit.joined("use of unstable library feature `",
                                  unit.written(of[i].unstable), "`"));
        arguments.push_back(
            convert_argument(*s.arguments[i], of[i], in,
                             constant_kind(of[i], of,
                                           {.items = arguments.data(),
                                            .count = arguments.size()})));
    }
    /* (Vec::new(), but not `Vec` as a type of its own) */
    const bool left_out = !s.has_arguments && in.allows_unknown && !is_type;
    /* struct S<T = i32> */
    for (uint32_t i = arguments.size(); i < of.count && !left_out; i++) {
        if (!of[i].standard)
            break;
        Environment before;
        static_cast<List<Generic> &>(before.inner) = {.items = of.items,
                                                      .count = i};
        before.arguments = {.items = arguments.data(), .count = i};
        arguments.push_back(convert_argument(*of[i].standard, of[i], before));
    }
    if ((arguments.size() != of.count && !left_out) ||
        s.arguments.count > of.count)
        unit.error(s.at, "E0107",
                   "`%.*s` takes %u generic arguments but %u were supplied",
                   unit.length_of(s.name), unit.text_of(s.name), of.count,
                   std::max(arguments.size(), s.arguments.count));
    while (arguments.size() < of.count)
        arguments.push_back(types.unknown());
    return unit.pool.list(arguments);
}

Type *Program::constant_parameter(const Path &path, const Environment &in)
{
    if (path.of || path.is_global || path.segments.count != 1)
        return nullptr;
    Type *t = type_of_segment(path.segments[0], in);
    if (t && !constant_type(path.segments[0].name, in))
        return nullptr;
    return t;
}

Type *Program::constant_kind(const Generic &g)
{
    if (g.is_dependent)
        return types.unknown();
    return convert(*g.constant, {});
}

/* one of `of`, where those before it are `before` */
Type *Program::constant_kind(const Generic &g, const List<Generic> &of,
                             const List<Type *> &before)
{
    if (!g.constant || !g.is_dependent)
        return nullptr;
    OwnedArray<Type *> arguments;
    for (uint32_t i = 0; i < of.count; i++) {
        if (i < before.count)
            arguments.push_back(before[i]);
        else
            arguments.push_back(types.unknown());
    }
    Environment in;
    static_cast<List<Generic> &>(in.inner) = of;
    in.arguments = {.items = arguments.data(), .count = arguments.size()};
    return convert(*g.constant, in);
}

Type *Program::convert_argument(const TypeSyntax &syntax, const Generic &g,
                                const Environment &in, Type *kind)
{
    if (!g.constant) {
        if (syntax.kind != TypeSyntax::Kind::Constant) {
            is_argument = true;
            Type *t = convert(syntax, in);
            is_argument = false;
            return t;
        }
        provides_constant(syntax);
        return types.unknown();
    }
    if (g.constant->is_wrong) {
        unit.hushed++;
        return types.unknown();
    }
    if (!kind)
        kind = constant_kind(g);
    return constant_from(syntax, kind, in);
}

/* syntax, a path, as the value it may name: the same one each time, which
   constants_found and open_constants keep */
Expression &Program::value_named(const TypeSyntax &syntax)
{
    Expression *&named = values_named[syntax.path];
    if (!named) {
        named = unit.pool.make<Expression>();
        named->kind = Expression::Kind::Path;
        named->at = syntax.at;
        named->path = syntax.path;
    }
    return *named;
}

/* the constant of the type `of` that syntax says */
Type *Program::constant_from(const TypeSyntax &syntax, Type *of,
                             const Environment &in)
{
    if (syntax.kind == TypeSyntax::Kind::Constant)
        return constant_of(*syntax.length, of, in);
    if (syntax.kind == TypeSyntax::Kind::Inferred)
        return convert(syntax, in);
    if (syntax.kind == TypeSyntax::Kind::Path) {
        const bool may_be_any =
            in.module && in.module->root()->has_generic_constants;
        if (may_be_any || constant_parameter(*syntax.path, in) ||
            constant_of_path(*syntax.path))
            return constant_of(value_named(syntax), of, in);
        Type *owner = nullptr;
        if (syntax.path->segments.count > 1)
            owner =
                type_of_path(*syntax.path, syntax.path->segments.count - 1, in);
        if (const char *what = kind_named(*syntax.path, owner)) {
            const PathSegment &last = syntax.path->last();
            unit.error(last.at, "E0573", "expected type, found %s `%.*s`", what,
                       unit.length_of(last.name), unit.text_of(last.name));
        }
    }
    unit.error(syntax.at, "E0747",
               "type provided when a constant was expected");
    return types.unknown();
}

/* path names a trait (in 2021 it is no type without a `dyn`:
   reference.types.trait-object.syntax-edition2021) */
static bool names_trait(Unit &unit, const Path &path)
{
    const Resolved r =
        unit.resolve(path, path.segments.count, Namespace::Type, false);
    return r.found && r.found->trait;
}

/* path names no type */
void Program::refuse_type(const Path &path)
{
    const PathSegment &last = path.last();
    /* (there was a syntax error) */
    if (!last.name) {
        unit.hushed++;
        return;
    }
    if (path.segments.count > 1 && !path.is_global &&
        unit.is_named(path.segments[0].name, "Self"))
        unit.error(path.segments[0].at, "E0433",
                   "cannot find `Self` in this scope");
    else if (unit.is_named(last.name, "Self"))
        unit.error(last.at, "E0411", "cannot find type `Self` in this scope");
    else if (names_trait(unit, path))
        unit.error(path.segments[0].at, "E0782",
                   "expected a type, found a trait");
    else
        unit.error(last.at, "E0425", "cannot find type `%.*s` in this scope",
                   unit.length_of(last.name), unit.text_of(last.name));
}

/* the const parameter's type; null: name is none, or a type's */
Type *Program::constant_type(Name name, const Environment &in)
{
    for (const Generics *generics : {&in.inner, &in.outer})
        for (const Generic &g : *generics)
            if (g.name == name) {
                if (!g.constant)
                    return nullptr;
                return constant_kind(g);
            }
    return nullptr;
}

/* whether a block of the function's body around has a type of that name, which
   hides the function's parameter (reference.names.scopes) */
bool Program::is_hidden(Name name, const Environment &in) const
{
    bool found = false;
    for (const Module *m = in.block; m && m != in.module && m->is_block;
         m = m->parent) {
        const Definitions *d = unit.definitions(m, name);
        found = found || (d && d->has(Namespace::Type));
    }
    return found;
}

/* Self, or a generic parameter in scope; null: s names an item, if anything */
Type *Program::type_of_segment(const PathSegment &s, const Environment &in)
{
    if (unit.is_named(s.name, "Self")) {
        if (!in.self && in.adt)
            return types.adt(in.adt, in.arguments);
        return in.self;
    }
    /* (a function's generic hides its impl's) */
    uint32_t which = in.arguments.count;
    for (uint32_t i = in.outer.count; i-- > 0;)
        if (in.outer[i].name == s.name)
            which = i;
    bool is_generic = which < in.arguments.count;
    for (uint32_t i = in.inner.count; i-- > 0;)
        if (in.inner[i].name == s.name) {
            which = in.outer.count + i;
            is_generic = true;
        }
    if (!is_generic || is_hidden(s.name, in))
        return nullptr;
    /* (one that is not given has been reported) */
    if (which >= in.arguments.count)
        return types.unknown();
    return in.arguments[which];
}

/* the struct, enum or alias d names, with the arguments s gives it, or null */
Type *Program::type_of_item(const Definitions &d, const PathSegment &s,
                            const Environment &in)
{
    if (d.adt)
        return types.adt(d.adt, arguments_of(s, d.adt->generics, in));
    if (!d.alias)
        return nullptr;
    Alias &a = *d.alias;
    /* (its arguments may name it: Pair<Pair<A>>) */
    Environment of{.inner = a.generics,
                   .arguments = arguments_of(s, a.generics, in),
                   .module = a.module};
    /* (a predicate may name it that is looked at to know its type; and an impl
       may, that is looked for, for other arguments:
       type Product<A, B> = <A as Mul<B>>::Output) */
    constexpr uint32_t deepest = 64;
    const Alias::Conversion outer = a.converting;
    bool is_same = outer.arguments.count == of.arguments.count;
    bool is_open = false;
    for (uint32_t i = 0; i < of.arguments.count; i++) {
        const Type *t = TypeTable::known(of.arguments[i]);
        is_open = is_open || t->is_open();
        is_same = is_same && TypeTable::known(outer.arguments[i]) == t;
    }
    /* (not known yet: nor is what it is of them) */
    if (matching && is_open && outer.count)
        return types.unknown();
    if (outer.depth == predicate_depth + 1 &&
        (is_same || a.is_endless || outer.count > deepest)) {
        if (!a.is_endless)
            unit.error(a.at, "E0391", "cycle when expanding type alias");
        a.is_endless = true;
        return types.unknown();
    }
    a.converting = {.depth = predicate_depth + 1,
                    .count = outer.count + 1,
                    .arguments = of.arguments};
    Type *t = convert(*a.type, of);
    a.converting = outer;
    return t;
}

/* path.segments[at] is a type of `of`, which is written as no parameter and
   no Self that has a trait: only <of as A>::B says which it is
   (reference.items.associated.type) */
bool Program::is_ambiguous(const Path &path, uint32_t at, const Type &of,
                           const Environment &in)
{
    if (path.is_made || !path.scope || path.scope->in_core || of.is_open())
        return false;
    if (of.is(Type::Kind::Adt))
        for (const Variant &v : of.adt->variants)
            if (v.name == path.segments[at].name)
                return false;
    const PathSegment *first = nullptr;
    if (path.of && !at && path.of->kind == TypeSyntax::Kind::Path &&
        !path.of->path->of && path.of->path->segments.count == 1)
        first = &path.of->path->segments[0];
    else if (!path.of && !path.is_global && at == 1)
        first = &path.segments[0];
    if (!first)
        return true;
    if (unit.is_named(first->name, "Self"))
        return in.is_inherent;
    return !type_of_segment(*first, in);
}

/* <T as Trait>::A, which is no type of the trait's */
void Program::refuse_named(const Path &path, const PathSegment &s)
{
    const Trait *t = unit.trait_of_path(path);
    const char *what = nullptr;
    if (t)
        for (const Function *f : t->functions)
            if (f->name == s.name)
                what = "function";
    if (t)
        for (const Constant *c : t->constants)
            if (c->name == s.name)
                what = "constant";
    const Name of = path.last().name;
    if (what)
        unit.error(s.at, "E0575",
                   "expected associated type, found associated %s `%.*s::%.*s`",
                   what, unit.length_of(of), unit.text_of(of),
                   unit.length_of(s.name), unit.text_of(s.name));
    else
        unit.error(s.at, "E0576",
                   "cannot find associated type `%.*s` in trait `%.*s`",
                   unit.length_of(s.name), unit.text_of(s.name),
                   unit.length_of(of), unit.text_of(of));
}

/* Trait::Type */
bool Program::names_trait_item(const Path &path)
{
    if (path.of || path.segments.count < 2)
        return false;
    Path before = path;
    before.segments.count--;
    const uint32_t outer = unit.quiet++;
    const Trait *t = unit.trait_of_path(before);
    unit.quiet = outer;
    return t && has_type(*t, path.last().name);
}

Type *Program::ambiguous_type(Type *of, const PathSegment &s,
                              const Environment &in)
{
    if (Type *own = inherent_type(of, s, in))
        return own;
    unit.error(s.at, "E0223", "ambiguous associated type `%.*s`",
               unit.length_of(s.name), unit.text_of(s.name));
    return types.unknown();
}

Type *Program::type_of_path(const Path &path, uint32_t segments,
                            const Environment &in)
{
    const bool is_type = std::exchange(is_written_type, false);
    Type *t = nullptr;
    uint32_t next = 0;
    if (path.as_trait) {
        t = convert(*path.of, in);
        if (!segments)
            return t;
        next = 1;
        TraitRef from = convert_trait(*path.as_trait, t, in, false);
        if (!from)
            return types.unknown();
        t = associated_type(from, path.segments[0], in);
    } else if (path.of) {
        t = convert(*path.of, in);
    } else {
        if (!segments)
            return nullptr;
        if (!path.is_global)
            t = type_of_segment(path.segments[0], in);
        next = 1;
        if (t)
            refuse_arguments(path.segments[0]);
        if (!t) {
            Resolved r = unit.resolve(path, segments, Namespace::Type, true);
            if (r.found) {
                next = r.next;
                is_written_type = is_type && next == segments;
                t = type_of_item(*r.found, path.segments[next - 1], in);
                is_written_type = false;
                for (uint32_t i = 0; t && i + 1 < next; i++)
                    refuse_arguments(path.segments[i]);
            }
            /* (a module may have the name of one) */
            if (!t && r.next <= 1 && !path.is_global) {
                next = 1;
                t = types.named(path.segments[0].name);
                if (t && in.module)
                    require_type(*t, *in.module, path.segments[0].at);
                if (t)
                    refuse_arguments(path.segments[0]);
            }
        }
    }
    for (; t && next < segments; next++) {
        const Name name = path.segments[next].name;
        TraitRef from;
        if (next == 1 && !path.of)
            from = trait_declaring(path.segments[0], name, in);
        if (from)
            t = associated_type(from, path.segments[next], in);
        else if (is_ambiguous(path, next, *TypeTable::known(t), in))
            t = ambiguous_type(t, path.segments[next], in);
        else
            t = associated_type(t, path.segments[next], in);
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

/* reference.types.trait-object.syntax-edition2021: until then a trait's path
   may be the type `dyn` makes of it; null: it names no trait */
Type *Program::bare_object(const TypeSyntax &syntax, const Environment &in)
{
    const Path &path = *syntax.path;
    if (path.of || path.as_trait || !path.scope ||
        path.scope->edition >= 2021 || !unit.trait_of_path(path))
        return nullptr;
    TypeSyntax object;
    object.kind = TypeSyntax::Kind::Object;
    object.at = syntax.at;
    object.bounds = unit.pool.list(&syntax.path, 1);
    return converted_object(object, in);
}

void Program::provides_constant(const TypeSyntax &syntax)
{
    unit.error(syntax.at, "E0747",
               "constant provided when a type was expected");
}

const char *Program::kind_named(const Path &path, Type *of)
{
    if (of && TypeTable::known(of)->is(Type::Kind::Adt)) {
        const Adt &adt = *TypeTable::known(of)->adt;
        for (const Variant &v : adt.variants)
            if (adt.is_enum && v.name == path.last().name)
                return "variant";
    }
    if (of || path.of || path.as_trait)
        return nullptr;
    const uint32_t segments = path.segments.count;
    const Resolved module = unit.resolve(path, segments, Namespace::Type, true);
    if (module.found && module.next == segments && module.found->submodule)
        return "module";
    const Resolved r = unit.resolve(path, segments, Namespace::Value, true);
    if (!r.found || r.next != segments)
        return nullptr;
    if (r.found->variant)
        return "variant";
    if (r.found->function)
        return "function";
    if (r.found->constant && r.found->constant->is_static)
        return "static";
    if (r.found->constant)
        return "constant";
    return nullptr;
}

Type *Program::converted(const TypeSyntax &syntax, const Environment &in)
{
    const bool as_argument = std::exchange(is_argument, false);
    switch (syntax.kind) {
    case TypeSyntax::Kind::Path: {
        const Path &path = *syntax.path;
        is_written_type = true;
        Type *t = type_of_path(path, path.segments.count, in);
        /* (`struct N;` beside `const N: usize`) */
        const bool is_constant = t && constant_parameter(path, in);
        if (is_constant) {
            Environment items = in;
            static_cast<List<Generic> &>(items.inner) = {};
            static_cast<List<Generic> &>(items.outer) = {};
            t = type_of_path(path, path.segments.count, items);
        }
        if (is_constant && !t && as_argument) {
            provides_constant(syntax);
            return types.unknown();
        }
        if (is_constant && !t) {
            unit.error(syntax.at, "E0573",
                       "expected type, found const parameter `%.*s`",
                       unit.length_of(path.last().name),
                       unit.text_of(path.last().name));
            return types.unknown();
        }
        if (t)
            return t;
        /* (an associated type of a type not found yet) */
        const PathSegment &last = path.last();
        if (Type *object = bare_object(syntax, in))
            return object;
        Type *of = nullptr;
        if (!path.as_trait && (path.segments.count > 1 || path.of))
            of = type_of_path(path, path.segments.count - 1, in);
        if (of && TypeTable::known(of)->is(Type::Kind::Unknown))
            return types.unknown();
        /* (an impl of core's for a type of a file that is not there yet) */
        if (matching && path.scope->in_core) {
            names_missing = true;
            return types.unknown();
        }
        if (path.as_trait && path.of) {
            Type *self = convert(*path.of, in);
            const TraitRef wanted =
                convert_trait(*path.as_trait, self, in, false);
            bool is_named = false;
            if (wanted)
                for (const Alias *a : wanted.trait->types)
                    is_named = is_named || a->name == last.name;
            if (is_named && !self->has_unknown &&
                satisfies(wanted, false) == Match::None) {
                /* (what an impl is for is asked without its bounds, and may
                   need that impl itself) */
                if (is_of_alias || matching)
                    return types.unknown();
                const Name name = wanted.trait->name;
                unit.error(path.as_trait->last().at, "E0277",
                           "the trait bound `%s: %.*s` is not satisfied",
                           Spelled(types, self).c_str(), unit.length_of(name),
                           unit.text_of(name));
                return types.unknown();
            }
            /* (the impl does not have it: E0046) */
            if (is_named && !self->has_unknown) {
                unit.hushed++;
                return types.unknown();
            }
        }
        if (const char *what = kind_named(path, of)) {
            /* (a path there that names no type may be a constant's) */
            const std::string_view kind = what;
            if (as_argument && (kind == "constant" || kind == "static")) {
                provides_constant(syntax);
                return types.unknown();
            }
            unit.error(last.at, "E0573", "expected type, found %s `%.*s`", what,
                       unit.length_of(last.name), unit.text_of(last.name));
            return types.unknown();
        }
        /* (Checker::open_impl: of any generics, whose bounds are not known) */
        bool is_open = false;
        for (const Type *argument : in.arguments)
            is_open = is_open || argument->is(Type::Kind::Unknown);
        /* (Self::A in an impl that does not have it: E0046) */
        if (in.trait && of == in.self)
            is_open = is_open || has_type(*in.trait.trait, last.name);
        if ((of || path.as_trait) && is_open)
            unit.hushed++;
        else if (names_trait_item(path))
            unit.error(last.at, "E0223", "ambiguous associated type `%.*s`",
                       unit.length_of(last.name), unit.text_of(last.name));
        else if (path.as_trait && path.segments.count == 1)
            refuse_named(*path.as_trait, last);
        else if (of || path.as_trait)
            unit.error(last.at, "E0220", "associated type `%.*s` not found",
                       unit.length_of(last.name), unit.text_of(last.name));
        else if (!unit.refuse_outer_generic(path))
            refuse_type(path);
        return types.unknown();
    }
    case TypeSyntax::Kind::Primitive:
        return types.named(syntax.path->last().name);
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
    case TypeSyntax::Kind::Field:
        return converted_field(*syntax.field, in);
    case TypeSyntax::Kind::Tuple:
    case TypeSyntax::Kind::Function: {
        OwnedArray<Type *> elements;
        for (const TypeSyntax *element : syntax.elements)
            elements.push_back(convert(*element, in));
        if (syntax.kind == TypeSyntax::Kind::Tuple)
            return types.tuple(unit.pool.list(elements));
        Type *result = types.unit_type;
        if (syntax.element)
            result = convert(*syntax.element, in);
        return types.function(unit.pool.list(elements), result,
                              syntax.convention);
    }
    case TypeSyntax::Kind::Object:
        return converted_object(syntax, in);
    case TypeSyntax::Kind::Opaque:
        if (!syntax.function && checker)
            return bound_type(syntax, in);
        if (!syntax.function)
            break;
        if (syntax.function->is_alias)
            return types.opaque(syntax.function, in.arguments, syntax.number);
        if (!in.opened.empty())
            return in.opened[syntax.number];
        return types.opaque(syntax.function, in.function->arguments,
                            syntax.number);
    case TypeSyntax::Kind::Constant:
        break;
    case TypeSyntax::Kind::Inferred:
        if (syntax.is_wrong)
            unit.hushed++;
        else if (!in.allows_unknown)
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
        count += f.trait->generics.count + 1;
    return count;
}

const Environment *Program::kept(const Environment &in)
{
    auto *made = unit.pool.make<Environment>();
    *made = in;
    return made;
}

/* the stand-in says T: __Integer of what is one of the numbers' own types:
   T is no more than a name for it */
bool Program::is_transparent(const List<Path *> &bounds) const
{
    bool is_marked = false;
    for (const Path *bound : bounds) {
        const Trait *t = unit.trait_of_path(*bound);
        is_marked = is_marked || (t && t->marker >= Marker::Integer);
    }
    return is_marked;
}

/* in the trait t: Self is any type that has it */
Environment Program::open_trait(Trait &t)
{
    const Name name = unit.intern("Self");
    const bool is_sized =
        extends(t, *sized_trait) || unit.asks_size(t.generics, name);
    Environment in{.module = t.module};
    open_generics(t.generics, in);
    in.self = types.parameter(
        {.name = name, .is_self = true, .may_be_unsized = !is_sized});
    OwnedArray<Type *> all;
    all.push_back(in.self);
    for (Type *argument : in.arguments)
        all.push_back(argument);
    in.trait = {.trait = &t, .arguments = unit.pool.list(all)};
    scope->in.self = in.self;
    scope->in.trait = in.trait;
    in.self->parameter->bounds_in = &scope->in;
    return in;
}

void Program::open_scope(const Environment &in)
{
    scope = unit.pool.make<GenericScope>();
    scope->in = in;
    OwnedArray<Type *> subjects;
    subjects.resize(in.outer.predicates.count + in.inner.predicates.count);
    scope->subjects = unit.pool.list(subjects);
}

/* `where T: Sized` of a method, whose impl is for T: ?Sized */
Type *Program::parameter_for(const Generic &g, Type *argument)
{
    TypeParameter made{.name = g.name,
                       .stands_for = argument,
                       .may_be_unsized = g.may_be_unsized,
                       .bounds = g.bounds};
    if (g.constant)
        made.constant = constant_kind(g);
    return types.parameter(made);
}

Type *Program::some_argument(const Generic &g)
{
    if (g.constant)
        return types.constant(constant_kind(g), 0);
    return types.unit_type;
}

void Program::open_generics(const Generics &of, Environment &in)
{
    OwnedArray<Type *> arguments;
    for (const Generic &g : of)
        arguments.push_back(parameter_for(g, some_argument(g)));
    in.outer = of;
    in.arguments = unit.pool.list(arguments);
    open_scope(in);
    scope->is_for_any = true;
    for (Type *argument : in.arguments)
        argument->parameter->bounds_in = &scope->in;
}

Type *Program::with_parameters(Type *definition)
{
    scope = nullptr;
    if (definition->arguments.empty()) {
        open_scope(environment_of(definition));
        return definition;
    }
    const Function &f = *definition->function;
    OwnedArray<const Generic *> generics;
    if (f.trait) {
        generics.push_back(nullptr); /* Self */
        for (const Generic &g : f.trait->generics)
            generics.push_back(&g);
    } else if (f.impl) {
        for (const Generic &g : f.impl->generics)
            generics.push_back(&g);
    }
    for (const Generic &g : f.generics)
        generics.push_back(&g);
    OwnedArray<Type *> arguments;
    for (uint32_t i = 0; i < generics.size(); i++) {
        Type *argument = definition->arguments[i];
        const Generic *g = generics[i];
        if (g && is_transparent(g->bounds)) {
            arguments.push_back(argument);
            continue;
        }
        if (!g) {
            const Name self = unit.intern("Self");
            const bool is_sized = extends(*f.trait, *sized_trait) ||
                                  unit.asks_size(f.trait->generics, self) ||
                                  unit.asks_size(f.generics, self);
            arguments.push_back(types.parameter({.name = self,
                                                 .stands_for = argument,
                                                 .is_self = true,
                                                 .may_be_unsized = !is_sized}));
            continue;
        }
        argument = parameter_for(*g, argument);
        if (unit.asks_size(f.generics, g->name))
            argument->parameter->may_be_unsized = false;
        arguments.push_back(argument);
    }
    Type *viewed =
        types.definition(definition->function, unit.pool.list(arguments));
    auto *made = unit.pool.make<GenericScope>();
    scope = made;
    /* (an impl's own trait and Self may need the bounds) */
    made->in = {.inner = f.generics, .arguments = viewed->arguments};
    if (f.trait) {
        made->in.outer = f.trait->generics;
        made->in.self = viewed->arguments[0];
        made->in.arguments.items++;
        made->in.arguments.count--;
    } else if (f.impl) {
        made->in.outer = f.impl->generics;
    }
    for (Type *argument : viewed->arguments)
        if (argument->is(Type::Kind::Parameter))
            argument->parameter->bounds_in = &made->in;
    OwnedArray<Type *> subjects;
    subjects.resize(made->in.outer.predicates.count +
                    made->in.inner.predicates.count);
    made->subjects = unit.pool.list(subjects);
    if (f.impl) {
        /* (as in environment_of()) */
        made->in.inner = {};
        made->in.self = nullptr;
        made->in.self = self_of(*f.impl, made->in);
        made->in.inner = f.generics;
        made->in.is_inherent = !f.impl->trait_path;
    }
    made->in = environment_of(viewed);
    made->known_subjects = 0;
    return viewed;
}

Environment Program::environment_of(Type *definition)
{
    const Function &f = *definition->function;
    Environment in{.arguments = definition->arguments,
                   .module = f.module,
                   .function = definition};
    if (f.trait) {
        in.outer = f.trait->generics;
        in.self = in.arguments[0];
        in.trait = {.trait = f.trait,
                    .arguments = {.items = in.arguments.items,
                                  .count = in.outer.count + 1}};
        in.arguments.items++;
        in.arguments.count--;
    } else if (f.impl) {
        in.outer = f.impl->generics;
        in.self = self_of(*f.impl, in);
        in.is_inherent = !f.impl->trait_path;
        if (f.impl->trait)
            in.trait = convert_trait(*f.impl->trait_path, in.self, in, false);
    }
    /* (an impl's header says nothing of its functions' generics, which may have
       a name that is in it: impl A for V { fn f<V>(self) }) */
    in.inner = f.generics;
    return in;
}

SignatureTypes Program::signature_of(Type *definition)
{
    const Function &f = *definition->function;
    Environment in = environment_of(definition);
    OwnedArray<Type *> parameters;
    for (const Parameter &p : f.parameters)
        parameters.push_back(convert(*p.type, in));
    SignatureTypes signature{.parameters = unit.pool.list(parameters),
                             .result = types.unit_type};
    if (f.result)
        signature.result = convert(*f.result, in);
    if (is_result_known(*definition, *signature.result))
        signature.result = types.erase(signature.result);
    return signature;
}

/* (types nested as deep as a chain of iterators are) */
static bool has_part(Type *t, const Type &part)
{
    t = TypeTable::known(t);
    if (t == &part || (t->element && has_part(t->element, part)))
        return true;
    for (Type *argument : t->arguments)
        if (has_part(argument, part))
            return true;
    return false;
}

/* an `impl A` that the function returns is what is behind it: where a program
   runs, and in the instance of a function that is made for this one, whose
   other arguments were found with that */
bool Program::is_result_known(const Type &definition, const Type &result) const
{
    if (!result.has_parameter || definition.has_unknown || is_for_any)
        return false;
    if (is_erased)
        return true;
    if (!checker || !checker->checked_instance())
        return false;
    for (Type *argument : checker->checked_instance()->arguments)
        if (has_part(argument, definition))
            return true;
    return false;
}

/* f's result with a type to be found in place of each `impl A` */
Type *Program::opened_result(const Function &f, Environment &in)
{
    if (!f.result)
        return types.unit_type;
    OwnedArray<Type *> unknown;
    for (uint32_t i = 0; i < f.opaques.count; i++)
        unknown.push_back(types.unknown());
    in.opened = unit.pool.list(unknown);
    return convert(*f.result, in);
}

/* `of` has the trait `super` above it */
static bool is_below(Unit &unit, const Trait &of, const Trait &super,
                     uint32_t nested)
{
    constexpr uint32_t deepest = 32;
    if (nested > deepest)
        return false;
    for (const Path *path : of.supertraits) {
        const Trait *one = unit.trait_of_path(*path);
        if (one && (one == &super || is_below(unit, *one, super, nested + 1)))
            return true;
    }
    return false;
}

bool Program::is_below(const Trait &of, const Trait &super) const
{
    return rust::is_below(unit, of, super, 0);
}

const Trait *Program::nearest_of(const OwnedArray<const Trait *> &traits,
                                 const Environment &in)
{
    if (traits.size() == 1)
        return traits[0];
    if (!unit.has_feature(*in.module->root(), "supertrait_item_shadowing"))
        return nullptr;
    for (const Trait *one : traits) {
        bool is_nearest = true;
        for (const Trait *other : traits)
            is_nearest = is_nearest && (one == other || is_below(*one, *other));
        if (is_nearest)
            return one;
    }
    return nullptr;
}

/* `call` or the like of what is called itself, a closure or a function */
bool Program::is_callable_without_impl(Type *definition)
{
    const Trait *t = definition->function->trait;
    return t &&
           (t->marker == Marker::Callable ||
            t->marker == Marker::AsyncCallable) &&
           !implementation_of(definition);
}

/* the function of a closure, or of a coroutine, is told where its call is, or
   what goes on with it.  An async function's has the attribute of that,
   and an async closure's */
bool Program::is_tracked_closure(const Type &closure) const
{
    const ClosureType &c = *closure.closure;
    if (c.expression->is_tracked)
        return true;
    if (!c.in || (!c.expression->is_whole_body && !c.outer))
        return false;
    const Function &around = *c.in->function;
    bool is_tracked = around.is_tracked;
    if (!c.expression->is_whole_body)
        is_tracked =
            c.expression->has_parameters_of && is_tracked_closure(*c.outer);
    return is_tracked &&
           unit.has_feature(*around.module->root(), "async_fn_track_caller");
}

bool Program::is_tracked(Type *definition)
{
    const Function *f = definition->function;
    if (is_resuming(*definition))
        return is_tracked_closure(*TypeTable::known(definition->arguments[0]));
    if (is_callable_without_impl(definition)) {
        /* (not core's impls for a reference to one) */
        const Type *of = TypeTable::known(definition->arguments[0]);
        return of->is(Type::Kind::Closure) && is_tracked_closure(*of);
    }
    if (f->trait)
        if (const Type *own = implementation_of(definition))
            f = own->function;
    /* (one of C's is told nothing) */
    if (!f->body)
        return f->is_tracked && !f->is_c && f->link_name;
    if (f->is_tracked || !f->impl || !f->impl->trait)
        return f->is_tracked;
    for (const Function *declared : f->impl->trait->functions)
        if (declared->name == f->name)
            return declared->is_tracked;
    return false;
}

SignatureTypes Program::lowered_signature(Type *definition)
{
    SignatureTypes signature = signature_of(definition);
    for (Type *&t : signature.parameters)
        t = types.erase(t);
    signature.result = types.erase(signature.result);
    return signature;
}

SignatureTypes Program::closure_signature(Type *closure)
{
    const ClosureType &c = *closure->closure;
    OwnedArray<Type *> parameters;
    if (!c.captures.empty())
        parameters.push_back(types.reference(closure, false));
    for (Type *t : c.parameters)
        parameters.push_back(t);
    return {.parameters = unit.pool.list(parameters), .result = c.result};
}

/* the impl's own item for the trait's wanted, or null */
static Function *function_in(const Impl &i, const Function &wanted)
{
    if (wanted.constant) {
        for (const Constant *c : i.constants)
            if (c->name == wanted.name)
                return c->function;
        return nullptr;
    }
    for (Function *other : i.functions)
        if (other->name == wanted.name)
            return other;
    return nullptr;
}

Type *Program::implementation_of(Type *definition)
{
    const Function &f = *definition->function;
    if (!f.trait)
        return definition;
    uint32_t outer = f.trait->generics.count + 1;
    FoundImpl found;
    TraitRef wanted{
        .trait = f.trait,
        .arguments = {.items = definition->arguments.items, .count = outer}};
    if (const Type *of = TypeTable::known(wanted.self());
        of->is_coroutine() && is_resumed_by(*of, *f.trait)) {
        /* (a function that the trait gives) */
        if (is_resuming(*definition))
            return nullptr;
        return definition;
    }
    if (f.trait->marker == Marker::Field &&
        satisfies(wanted, false) == Match::One)
        return definition;
    if (find_impl(wanted, false, found) != Match::One)
        return nullptr;
    Function *own = function_in(*found.impl, f);
    for (const MatchedImpl &general : found.general) {
        if (own)
            break;
        own = function_in(*general.impl, f);
        found.arguments = general.arguments;
    }
    if (!own)
        return definition;
    OwnedArray<Type *> arguments;
    for (Type *argument : found.arguments)
        arguments.push_back(argument);
    for (uint32_t i = outer; i < definition->arguments.count; i++)
        arguments.push_back(definition->arguments[i]);
    /* (E0049, found where the impl is checked) */
    if (arguments.size() != generic_count(*own))
        return nullptr;
    return types.definition(own, unit.pool.list(arguments));
}

} // namespace rust

} // extern "C++"
