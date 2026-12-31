/*
 * check-patterns.cpp: patterns against the type of what they match, and the
 * variables they make (reference.patterns).
 */
module;

#include <bit>
#include <initializer_list>
#include <stddef.h>
#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* reference.macros-by-example.hygiene: a name that a macro writes is a
   variable of that same call, or one in scope where the macro is defined */
Local *Checker::find_local(Name name, uint32_t expansion) const
{
    expansion = unit.site(expansion);
    for (size_t i = scope.size(); i > 0; i--) {
        Local *local = scope[i - 1];
        if (local->macro) {
            if (expansion && unit.expansions[expansion].macro == local->macro)
                expansion = unit.site(unit.expansions[expansion].outside);
        } else if (local->block) {
            const Definitions *d = unit.definitions(local->block, name);
            if (d && d->has(Namespace::Value))
                return nullptr;
        } else if (local->name == name && local->expansion == expansion) {
            return local;
        }
    }
    return nullptr;
}

bool Checker::names_value(Name name) const
{
    const Definitions *d =
        unit.look_up(environment.block, name, Namespace::Value);
    if (!d)
        return false;
    if (d->constructor)
        return d->constructor->variants[0].shape == Variant::Shape::Unit;
    return (d->constant && !d->constant->is_static) || d->variant;
}

/* what p's name is that no variable may be called; null: nothing such (reference.patterns.ident.scrutinized) */
const char *Checker::shadowed(const Pattern &p) const
{
    if (program.constant_type(p.name, environment))
        return "const parameters";
    const Definitions *d =
        unit.look_up(environment.block, p.name, Namespace::Value);
    if (!d)
        return nullptr;
    if (d->constant && d->constant->is_static)
        return "statics";
    if (d->constant)
        return "constants";
    const bool is_unit = names_value(p.name);
    if (d->constructor && is_unit)
        return "unit structs";
    if (d->constructor)
        return "tuple structs";
    if (d->variant && d->variant->shape == Variant::Shape::Unit)
        return "unit variants";
    if (d->variant && d->variant->shape == Variant::Shape::Tuple)
        return "tuple variants";
    return nullptr;
}

/* whether path is one to an associated constant, not to a variant */
bool Checker::names_associated(const Path &path)
{
    if (program.generic_constant(path, environment))
        return true;
    if (path.segments.count < 2 && !path.of)
        return false;
    if (!path.of) {
        Resolved r =
            unit.resolve(path, path.segments.count, Namespace::Value, false);
        if (r.found && r.next == path.segments.count)
            return false;
        /* (Trait::N, of what is matched) */
        const uint32_t before = path.segments.count - 1;
        r = unit.resolve(path, before, Namespace::Type, false);
        if (!path.as_trait && r.found && r.next == before && r.found->trait)
            for (const Constant *c : r.found->trait->constants)
                if (c->name == path.last().name)
                    return true;
    }
    if (!path.as_trait) {
        Type *of =
            program.type_of_path(path, path.segments.count - 1, environment);
        if (!of)
            return false;
        of = TypeTable::known(of);
        if (of->is(Type::Kind::Adt) && of->adt->is_enum)
            for (const Variant &v : of->adt->variants)
                if (v.name == path.last().name)
                    return false;
    }
    AssociatedConstant found;
    return program.associated_constant(path, environment, found);
}

/* the struct or the enum's variant a path names, type then its type */
/* E::A::<T>: the enum's arguments behind its variant */
Type *Checker::given_arguments(Type *of, const PathSegment &variant)
{
    if (!variant.has_arguments)
        return of;
    Type *given = types.adt(
        of->adt, program.arguments_of(variant, of->adt->generics, environment));
    if (!types.unify(of, given))
        mismatch(variant.at, of, given);
    return of;
}

Variant *Checker::variant_of_path(const Path &path, Namespace n, Type *&type)
{
    const PathSegment &last = path.last();
    uint32_t segments = path.segments.count;
    Type *of = nullptr;
    if (!path.of) {
        Resolved r = unit.resolve(path, segments, n, true);
        Variant *v = nullptr;
        if (r.found && r.next == segments && n == Namespace::Value)
            v = r.found->variant;
        else if (r.found && r.next == segments)
            v = r.found->struct_variant;
        /* (not a type alias of a block that has the struct's name) */
        const bool is_constructor = !v && r.found && r.next == segments &&
                                    n == Namespace::Value &&
                                    r.found->constructor;
        if (is_constructor)
            of = types.adt(r.found->constructor,
                           program.arguments_of(last,
                                                r.found->constructor->generics,
                                                environment));
        if (v) {
            /* (None::<T>: the enum's arguments) */
            type = types.adt(v->adt, program.arguments_of(
                                         last, v->adt->generics, environment));
            return v;
        }
    }
    if (segments < 2 && !path.of) {
        /* (a type's) */
    } else if (Type *owner = program.type_of_path(path, path.segments.count - 1,
                                                  environment)) {
        owner = TypeTable::known(owner);
        if (owner->is(Type::Kind::Adt) && owner->adt->is_enum)
            for (Variant &v : owner->adt->variants)
                if (v.name == last.name) {
                    type = given_arguments(owner, last);
                    if (!path.is_made)
                        unit.require_stable(*environment.module, path.at, v.at,
                                            *v.adt->module);
                    if (n == Namespace::Value &&
                        v.shape != Variant::Shape::Named &&
                        is_open_to(*environment.module, *v.adt, v.is_open))
                        unit.error(last.at, "E0603", "`%.*s` is private",
                                   unit.length_of(v.name),
                                   unit.text_of(v.name));
                    return &v;
                }
    }
    if (!of)
        of = program.type_of_path(path, path.segments.count, environment);
    if (!of || !TypeTable::known(of)->is(Type::Kind::Adt))
        return nullptr;
    type = TypeTable::known(of);
    if (type->adt->is_enum)
        return nullptr;
    Variant &only = type->adt->variants[0];
    /* (names.cpp: `S` of `struct S(T)` may be named where all fields may) */
    bool may_be_named = true;
    if (n == Namespace::Value && only.shape != Variant::Shape::Named)
        for (const FieldSyntax &f : only.fields)
            may_be_named =
                may_be_named && sees(environment.module, f.visibility);
    if (n == Namespace::Value &&
        is_open_to(*environment.module, *only.adt, only.is_open))
        may_be_named = false;
    if (!may_be_named)
        unit.error(last.at, "E0423",
                   "tuple struct `%.*s` has private fields: its constructor "
                   "cannot be used here",
                   unit.length_of(last.name), unit.text_of(last.name));
    return &only;
}

/* `_`, also as `_ | _` */
static bool reads_nothing(const Pattern &p)
{
    bool found = p.kind == Pattern::Kind::Wildcard;
    if (p.kind == Pattern::Kind::Or) {
        found = true;
        for (const Pattern *one : p.alternatives)
            found = found && reads_nothing(*one);
    }
    return found;
}

/* whether p has a `ref mut` to a part of the place it is matched with */
static bool borrows_mutable(const Pattern *p)
{
    if (p->peeled || p->kind == Pattern::Kind::Reference)
        return false;
    bool found = p->kind == Pattern::Kind::Binding && p->by_reference &&
                 p->reference_mutable;
    if (p->element)
        found = found || borrows_mutable(p->element);
    for (const FieldPattern &f : p->fields)
        found = found || borrows_mutable(f.pattern);
    for (const Pattern *alternative : p->alternatives)
        found = found || borrows_mutable(alternative);
    return found;
}

/* box p, deref!(p): what a Box or a type with Deref leads to */
void Checker::check_dereferenced(Pattern *p, Type *type, Binding mode)
{
    if (!type->is_open() && program.is_box(*type)) {
        p->callee = nullptr;
        check_pattern(p->element, type->arguments[0], mode);
        return;
    }
    const bool is_mutable =
        mode == Binding::MutableReference || borrows_mutable(p->element);
    if (dereference_depth > environment.module->root()->recursion_limit) {
        endless_dereference(p->at);
        return;
    }
    Type *target = dereferenced(type, is_mutable, p->callee);
    if (!target) {
        Spelled spelled(types, type);
        unit.error(p->at, "E0614", "type `%s` cannot be dereferenced",
                   spelled.c_str());
        target = types.unknown();
    }
    dereference_depth++;
    check_pattern(p->element, target, mode);
    dereference_depth--;
}

/* whether p, which looks through references, asks for something else than a
   t, which has a Deref (the feature deref_patterns) */
bool Checker::looks_behind(const Pattern &p, const Type &t)
{
    if (!t.is(Type::Kind::Adt) ||
        !environment.module->root()->has_deref_patterns)
        return false;
    switch (p.kind) {
    case Pattern::Kind::Slice:
    case Pattern::Kind::Tuple:
        return true;
    case Pattern::Kind::Literal:
    case Pattern::Kind::Range:
        return !p.first || p.first->kind != Expression::Kind::Path;
    case Pattern::Kind::Path:
    case Pattern::Kind::TupleStruct:
    case Pattern::Kind::Struct: {
        Type *of = nullptr;
        Namespace n = Namespace::Value;
        if (p.kind == Pattern::Kind::Struct)
            n = Namespace::Type;
        if (p.kind == Pattern::Kind::Path && program.constant_of_path(*p.path))
            return false;
        const Variant *v = variant_of_path(*p.path, n, of);
        return v && v->adt != t.adt;
    }
    default:
        return false;
    }
}

/* p against e, which has been checked and is of type t */
void Checker::check_matched(Expression *e, Pattern *p, Type *t)
{
    check_whole_pattern(p, t);
    if (e->adjustment == Adjustment::None && is_place(e) && borrows_mutable(p))
        require_mutable(e, p->at, false);
}

void Checker::check_binding(Pattern *p, Type *type, Binding mode)
{
    if (p->by_reference && mode != Binding::Value)
        not_implicit(p->at, explicit_parts.borrows);
    /* (reference.patterns.ident.binding: `mut` makes it one by value) */
    if (p->is_mutable && !p->by_reference && mode != Binding::Value &&
        eats_reference() &&
        unit.edition_at(p->at, *environment.module) >= 2024) {
        if (!unit.has_feature(*environment.module->root(), "mut_ref"))
            unit.error(p->at, "E0658",
                       "binding cannot be both mutable and by-reference");
    } else if (p->is_mutable && !p->by_reference && mode != Binding::Value) {
        not_implicit(p->at, explicit_parts.is_mutable);
        mode = Binding::Value;
    }
    p->binds_reference = p->by_reference || mode != Binding::Value;
    /* (one that is written, `ref` in what a `&mut` leads to, is as it says) */
    bool is_mutable = p->reference_mutable;
    if (!p->by_reference)
        is_mutable = mode == Binding::MutableReference;
    if (p->reference_mutable && is_behind_and)
        unit.error(p->at, "E0596",
                   "cannot borrow as mutable inside an `&` pattern");
    else if (p->reference_mutable && mode == Binding::Reference)
        unit.error(p->at, "E0596",
                   "cannot borrow as mutable what is behind a `&` reference");
    if (p->element)
        check_pattern(p->element, type, mode);
    if (p->binds_reference)
        type = types.reference(type, is_mutable);
    Local *same = nullptr;
    const uint32_t site = unit.site(p->name_at.expansion);
    for (size_t i = pattern_scope; i < scope.size(); i++)
        if (scope[i]->name == p->name && scope[i]->expansion == site)
            same = scope[i];
    if (same && in_alternative) {
        p->local = same;
        if (!types.unify(same->type, type))
            mismatch(p->at, same->type, type);
        return;
    }
    if (same)
        unit.error(p->at, "E0416",
                   "identifier `%.*s` is bound more than once in the same "
                   "pattern",
                   unit.length_of(p->name), unit.text_of(p->name));
    p->local = unit.pool.make<Local>();
    p->local->name = p->name;
    p->local->at = p->at;
    p->local->expansion = site;
    p->local->is_mutable = p->is_mutable;
    p->local->is_moved_in = p->is_moved_in;
    p->local->is_of_field = p->is_of_field;
    p->local->is_plain = !p->element && !p->by_reference;
    p->local->type = type;
    p->local->closure = closure;
    scope.push_back(p->local);
    locals.push_back(p->local);
}

/* a | b: each binds the same variables */
void Checker::check_alternatives(Pattern *p, Type *type, Binding mode)
{
    size_t from = scope.size();
    bool outer = in_alternative;
    size_t wanted = 0;
    bool has_bound = false; /* an alternative that binds what the others do */
    for (uint32_t i = 0; i < p->alternatives.count; i++) {
        size_t seen = patterns.size();
        in_alternative = outer || has_bound;
        check_pattern(p->alternatives[i], type, mode);
        in_alternative = outer;
        /* (one that has alternatives itself binds a variable in each) */
        size_t bound = 0;
        for (size_t k = seen; k < patterns.size(); k++) {
            bool is_new = patterns[k]->kind == Pattern::Kind::Binding;
            for (size_t before = seen; is_new && before < k; before++)
                is_new = patterns[before]->kind != Pattern::Kind::Binding ||
                         patterns[before]->local != patterns[k]->local;
            if (is_new)
                bound++;
        }
        if (matches_nothing(*p->alternatives[i]))
            continue;
        if (!has_bound)
            wanted = bound;
        has_bound = true;
        if (bound != wanted || scope.size() - from > wanted)
            unit.error(p->alternatives[i]->at, "E0408",
                       "a variable is not bound in all patterns");
    }
}

void Checker::check_variant_pattern(Pattern *p, Type *type, Binding mode)
{
    Type *of = nullptr;
    Namespace n = Namespace::Value;
    if (p->kind == Pattern::Kind::Struct)
        n = Namespace::Type;
    const uint32_t failures = unit.failures();
    p->variant = variant_of_path(*p->path, n, of);
    if (!p->variant) {
        const PathSegment &last = p->path->last();
        if (p->is_assigned)
            unit.error(p->at, "E0070", "invalid left-hand side of assignment");
        else if (const char *what = unit.type_kind(*p->path);
                 what && unit.failures() == failures)
            unit.error(p->at, "E0532",
                       "expected unit struct, unit variant or constant, found "
                       "%s `%.*s`",
                       what, unit.length_of(last.name),
                       unit.text_of(last.name));
        else if (unit.failures() == failures)
            unit.error(p->at, "E0531",
                       "cannot find struct, variant or constant `%.*s`",
                       unit.length_of(last.name), unit.text_of(last.name));
        for (const FieldPattern &f : p->fields)
            check_pattern(f.pattern, types.unknown(), mode);
        return;
    }
    if (!types.unify(type, of))
        mismatch(p->at, type, of);
    const Variant &v = *p->variant;
    bool is_tuple = p->kind == Pattern::Kind::TupleStruct;
    if (is_tuple != (v.shape == Variant::Shape::Tuple) &&
        (is_tuple || p->kind == Pattern::Kind::Path)) {
        unit.error(p->at, "E0532", "`%.*s` does not have fields of this form",
                   unit.length_of(v.name), unit.text_of(v.name));
    } else if (is_tuple && (p->fields.count > v.fields.count ||
                            (!p->has_rest && p->fields.count < v.fields.count)))
        unit.error(p->at, "E0023",
                   "this pattern has %u fields, but the tuple variant has %u",
                   p->fields.count, v.fields.count);
    if (p->kind == Pattern::Kind::Struct && !p->has_rest &&
        is_open_to(*environment.module, *v.adt, v.is_open))
        unit.error(p->at, "E0638",
                   "`..` required with what is marked as non-exhaustive");
    const bool is_union = v.adt->is_union;
    if (is_union && p->kind == Pattern::Kind::Struct &&
        (p->fields.count != 1 || p->has_rest))
        unit.error(p->at, nullptr,
                   "union patterns should have exactly one field");
    OwnedArray<bool> given;
    given.resize(v.fields.count);
    bool has_unknown = false;
    for (FieldPattern &f : p->fields) {
        if (is_union && !reads_nothing(*f.pattern))
            require_unsafe(p->at, "access to union field");
        if (f.from_end && f.from_end <= v.fields.count)
            f.position = v.fields.count - f.from_end;
        if (f.name) {
            f.position = 0;
            while (f.position < v.fields.count &&
                   v.fields[f.position].name != f.name)
                f.position++;
        }
        if (f.position < v.fields.count) {
            if (given[f.position])
                unit.error(f.at, "E0025",
                           "field `%.*s` bound multiple times in the pattern",
                           unit.length_of(f.name), unit.text_of(f.name));
            given[f.position] = true;
            const FieldSyntax &field = v.fields[f.position];
            require_field(f.at, "E0451", v, field);
            check_pattern(f.pattern, program.field_type(of, v, f.position),
                          mode);
            continue;
        }
        if (v.is_unfinished)
            unit.hushed++;
        else if (f.name)
            unit.error(f.at, "E0026",
                       "`%.*s` does not have a field named `%.*s`",
                       unit.length_of(v.name), unit.text_of(v.name),
                       unit.length_of(f.name), unit.text_of(f.name));
        has_unknown = true;
        check_pattern(f.pattern, types.unknown(), mode);
    }
    if (p->kind != Pattern::Kind::Struct || p->has_rest || is_union)
        return;
    uint32_t missing = 0;
    for (const bool g : given)
        missing += static_cast<uint32_t>(!g);
    /* (one unknown and one missing: a name that is misspelled) */
    if (!missing || (has_unknown && missing == 1))
        return;
    const char *what = "field";
    if (missing > 1)
        what = "fields";
    OwnedArray<char> names;
    for (uint32_t i = 0; i < v.fields.count; i++) {
        if (given[i])
            continue;
        names.push_back('`');
        types.write(names, v.fields[i].name);
        names.push_back('`');
        const char *between = "";
        if (--missing == 1)
            between = " and ";
        else if (missing)
            between = ", ";
        for (; *between; between++)
            names.push_back(*between);
    }
    names.push_back('\0');
    unit.error(p->at, "E0027", "pattern does not mention %s %s", what,
               names.data());
}

/* reference.patterns.slice */
void Checker::check_slice_pattern(Pattern *p, Type *type, Binding mode)
{
    uint32_t count = p->fields.count;
    for (const FieldPattern &f : p->fields)
        if (f.is_rest)
            count--;
    /* (let [a, b] = ... of what is not known is an array of two) */
    const bool is_unknown =
        (type->is(Type::Kind::Unknown) && (is_in_let || p->is_assigned)) ||
        (type->is(Type::Kind::Array) && settled(type->arguments[0])->is_open());
    if (is_unknown && !p->has_rest &&
        types.unify(type, types.array(types.unknown(), count)))
        p->type = type = TypeTable::known(type);
    const bool is_array = type->is(Type::Kind::Array);
    uint32_t length = count;
    Type *element = types.unknown(), *rest = types.unknown();
    if (type->is(Type::Kind::Slice)) {
        element = type->element;
        rest = type;
    } else if (!is_array) {
        Spelled spelled(types, type);
        if (type->is_open())
            needs_annotation(p->at, type);
        else
            unit.error(p->at, "E0529", "expected an array or slice, found `%s`",
                       spelled.c_str());
    } else if (settled(type->arguments[0])->kind != Type::Kind::Constant) {
        unit.error(p->at, "E0730",
                   "cannot pattern-match on an array without a fixed length");
    } else {
        element = type->element;
        const uint64_t has = settled(type->arguments[0])->length;
        if (p->has_rest && has < count)
            unit.error(p->at, "E0528",
                       "pattern requires at least %u elements but array has "
                       "%llu",
                       count, static_cast<unsigned long long>(has));
        else if (!p->has_rest && has != count)
            unit.error(p->at, "E0527",
                       "pattern requires %u elements but array has %llu", count,
                       static_cast<unsigned long long>(has));
        else
            rest = types.array(element, has - count);
        length = static_cast<uint32_t>(has);
    }
    for (FieldPattern &f : p->fields) {
        if (f.is_rest) {
            check_pattern(f.pattern, rest, mode);
            if (rest->is(Type::Kind::Slice) && !f.pattern->binds_reference)
                unit.error(f.at, "E0277",
                           "the size of a slice cannot be known at compile "
                           "time: bind it with `ref`");
            continue;
        }
        if (is_array && f.from_end)
            f.position = length - f.from_end;
        check_pattern(f.pattern, element, mode);
    }
}

/* p, a & or &mut, matches a reference of type t */
bool Checker::fits_mutability(const Pattern &p, const Type &t,
                              Binding mode) const
{
    if (p.is_mutable == t.is_mutable)
        return true;
    /* (a & then does for either, and may be for what is behind one already) */
    return (!p.is_mutable || mode != Binding::Value) && eats_reference();
}

/* a & in a pattern is for the reference that it borrows by, too */
bool Checker::eats_reference() const
{
    const Module &root = *environment.module->root();
    return unit.has_feature(root, "ref_pat_eat_one_layer_2024") ||
           unit.has_feature(root, "ref_pat_eat_one_layer_2024_structural");
}

/* which references p, a & that matches a t, is for */
Checker::Layers Checker::eaten_by(const Pattern &p, const Type &t,
                                  Binding mode) const
{
    if (mode == Binding::Value || !eats_reference())
        return Layers::Both;
    const bool is_reference = t.is(Type::Kind::Reference);
    if (unit.edition_at(p.at, *environment.module) < 2024) {
        if (is_reference || (p.is_mutable && mode == Binding::Reference))
            return Layers::Both;
        return Layers::Inherited;
    }
    const bool eats_outer = unit.has_feature(*environment.module->root(),
                                             "ref_pat_eat_one_layer_2024");
    if (!eats_outer && is_reference && (!p.is_mutable || t.is_mutable))
        return Layers::Written;
    return Layers::Inherited;
}

/* `ref`, `mut` or & is written at `at`, where the pattern borrows already
   (edition-guide.rust-2024.match-ergonomics) */
void Checker::not_implicit(Location at, bool &what)
{
    if (unit.edition_at(at, *environment.module) < 2024)
        return;
    const bool is_first = !explicit_parts.borrows &&
                          !explicit_parts.dereferences &&
                          !explicit_parts.is_mutable;
    if (is_first)
        explicit_parts.at = at;
    what = true;
}

void Checker::check_whole_pattern(Pattern *p, Type *type)
{
    explicit_parts = {};
    is_behind_and = is_behind_shared = false;
    check_pattern(p, type, Binding::Value);
    const auto [at, borrows, dereferences, is_mutable] = explicit_parts;
    const char *what = nullptr;
    if (borrows && is_mutable && dereferences)
        what = "write explicit binding modifiers or explicitly dereference";
    else if (borrows && is_mutable)
        what = "write explicit binding modifiers";
    else if (is_mutable && dereferences)
        what = "mutably bind by value or explicitly dereference";
    else if (is_mutable)
        what = "mutably bind by value";
    else if (borrows && dereferences)
        what = "explicitly borrow or dereference";
    else if (borrows)
        what = "explicitly borrow";
    else if (dereferences)
        what = "explicitly dereference";
    if (what)
        implicit_patterns.push_back({.at = at, .what = what});
}

/* reference.patterns.ident.binding: a pattern that is no reference looks
   through the references of what it matches, and its variables borrow */
void Checker::check_pattern(Pattern *p, Type *type, Binding mode)
{
    if (p->kind == Pattern::Kind::Dereferenced && p->is_implicit) {
        /* (another instance may have another type here) */
        const Pattern written = *p->element;
        *p = written;
    }
    if (p->kind == Pattern::Kind::Or && p->is_implicit) {
        p->kind = Pattern::Kind::Reference;
        p->element = p->alternatives[0];
        p->alternatives = {};
        p->is_implicit = false;
    }
    patterns.push_back(p);
    p->peeled = 0;
    p->local = nullptr;
    p->variant = nullptr;
    p->constant = nullptr;
    p->known = nullptr;
    p->callee = nullptr;
    Type *written = type;
    p->whole = type;
    type = settled(type);
    Pattern::Kind kind = p->kind;
    if (kind == Pattern::Kind::Binding && !p->element && !p->by_reference &&
        !p->is_mutable && names_value(p->name)) {
        /* a constant or a unit variant of the name */
        PathSegment s{.name = p->name, .at = p->at};
        p->path = unit.pool.make<Path>();
        p->path->at = p->at;
        p->path->scope = environment.block;
        p->path->segments = unit.pool.list(&s, 1);
        p->kind = kind = Pattern::Kind::Path;
    }
    if (kind == Pattern::Kind::Binding && !p->is_assigned) {
        const bool is_alone = !p->element && !p->by_reference && !p->is_mutable;
        if (is_alone && program.constant_type(p->name, environment))
            unit.error(p->at, "E0158",
                       "constant parameters cannot be referenced in patterns");
        else if (const char *what = shadowed(*p))
            unit.error(p->at, "E0530", "bindings cannot shadow %s", what);
    }
    if (kind == Pattern::Kind::Path && names_associated(*p->path)) {
        /* T::N: matched as the literal it stands for */
        p->first = unit.pool.make<Expression>();
        p->first->kind = Expression::Kind::Path;
        p->first->at = p->at;
        p->first->path = p->path;
        p->kind = kind = Pattern::Kind::Literal;
    }
    const bool is_string =
        p->first && p->first->kind == Expression::Kind::String;
    /* (a literal that is a reference is otherwise one of what it matches) */
    const bool derefs_literals = environment.module->root()->has_deref_patterns;
    const bool is_bytes =
        p->first && p->first->kind == Expression::Kind::ByteString;
    /* (a constant may be a reference itself) */
    const bool names_constant =
        (kind == Pattern::Kind::Path && program.constant_of_path(*p->path)) ||
        (kind == Pattern::Kind::Literal && p->first &&
         p->first->kind == Expression::Kind::Path);
    const bool may_look_behind = !names_constant && !p->is_assigned;
    bool looks_through = !names_constant && kind != Pattern::Kind::Wildcard &&
                         kind != Pattern::Kind::Binding &&
                         kind != Pattern::Kind::Reference &&
                         kind != Pattern::Kind::Or && !p->is_assigned &&
                         ((!is_string && !is_bytes) || derefs_literals);
    if (looks_through)
        type = opened(type);
    while (looks_through && type->is(Type::Kind::Reference)) {
        Type *element = opened(type->element);
        if (is_string && !element->is(Type::Kind::Reference) &&
            (element->is(Type::Kind::Str) || !looks_behind(*p, *element))) {
            /* (what a `&mut str` leads to is only read) */
            if (type->is_mutable && element->is(Type::Kind::Str))
                type = types.reference(element, false);
            break;
        }
        /* (b"." is a slice where one is matched) */
        if (is_bytes &&
            (element->is(Type::Kind::Slice) ||
             element->is(Type::Kind::Array)) &&
            !type->is_mutable)
            break;
        if (!type->is_mutable)
            mode = Binding::Reference;
        else if (mode == Binding::Value)
            mode = Binding::MutableReference;
        /* (what is mutable behind a & is not: RFC 3627, rule 3) */
        if (is_behind_shared && mode == Binding::MutableReference &&
            unit.has_feature(*environment.module->root(),
                             "ref_pat_eat_one_layer_2024_structural"))
            mode = Binding::Reference;
        type = element;
        p->peeled++;
    }
    if (may_look_behind && looks_behind(*p, *type)) {
        auto *inner = unit.pool.make<Pattern>();
        *inner = *p;
        inner->peeled = 0;
        p->element = inner;
        p->is_implicit = true;
        p->kind = kind = Pattern::Kind::Dereferenced;
        p->fields = {};
    }
    p->type = type;
    switch (kind) {
    case Pattern::Kind::Dereferenced:
        check_dereferenced(p, type, mode);
        return;
    case Pattern::Kind::Wildcard:
        return;
    case Pattern::Kind::Binding:
        check_binding(p, written, mode);
        return;
    case Pattern::Kind::Reference: {
        Type *element = types.unknown();
        if (mode != Binding::Value && !eats_reference())
            not_implicit(p->at, explicit_parts.dereferences);
        const Layers eaten = eaten_by(*p, *type, mode);
        const bool was_shared = is_behind_shared, was_changed = is_behind_and;
        if (!p->is_mutable && eats_reference()) {
            is_behind_shared = true;
            is_behind_and =
                is_behind_and ||
                (type->is(Type::Kind::Reference) && type->is_mutable) ||
                (eaten == Layers::Inherited &&
                 mode == Binding::MutableReference);
        }
        if (eaten == Layers::Inherited) {
            if (p->is_mutable && mode == Binding::Reference)
                mismatch(p->at, type, types.reference(element, true));
            check_pattern(p->element, type, Binding::Value);
            /* (no reference is read: it is its element alone) */
            p->alternatives = unit.pool.list(&p->element, 1);
            p->element = nullptr;
            p->kind = Pattern::Kind::Or;
            p->is_implicit = true;
            is_behind_shared = was_shared;
            is_behind_and = was_changed;
            return;
        }
        if (type->is(Type::Kind::Reference)) {
            element = type->element;
            if (!fits_mutability(*p, *type, mode))
                mismatch(p->at, type, types.reference(element, p->is_mutable));
        } else if (!types.unify(type, types.reference(element, p->is_mutable)))
            mismatch(p->at, type, types.reference(element, p->is_mutable));
        if (eaten == Layers::Both)
            mode = Binding::Value;
        if (mode == Binding::MutableReference && is_behind_shared)
            mode = Binding::Reference;
        check_pattern(p->element, element, mode);
        is_behind_shared = was_shared;
        is_behind_and = was_changed;
        return;
    }
    case Pattern::Kind::Literal:
    case Pattern::Kind::Range:
        /* (a place without a size is reached by the reference to it) */
        if (is_string && type->is(Type::Kind::Str) && derefs_literals) {
            type = types.reference(type, false);
            p->type = type;
        }
        if (is_bytes && derefs_literals &&
            (type->is(Type::Kind::Slice) || type->is(Type::Kind::Array))) {
            p->known = bytes_pattern(unit, *p);
            check_pattern(p->known, type, mode);
            return;
        }
        for (Expression *end : {p->first, p->last}) {
            if (!end)
                continue;
            check(end, type);
            /* (a constant is of its own type: b"ab" may be a slice, a
               reference to an array is none) */
            bool fits = false;
            if (end->kind == Expression::Kind::Path)
                fits = types.unify(type, end->type);
            else
                fits = coerce(end, type);
            if (!fits)
                mismatch(end->at, type, end->type);
        }
        return;
    case Pattern::Kind::Tuple: {
        if (type->is(Type::Kind::Unknown) && !p->has_rest) {
            OwnedArray<Type *> elements;
            for (uint32_t i = 0; i < p->fields.count; i++)
                elements.push_back(types.unknown());
            static_cast<void>(
                types.unify(type, types.tuple(unit.pool.list(elements))));
            type = TypeTable::known(type);
            p->type = type;
        }
        uint32_t count = type->arguments.count;
        bool fits = type->is(Type::Kind::Tuple) &&
                    (p->fields.count == count ||
                     (p->has_rest && p->fields.count < count));
        if (type->is_open()) {
            needs_annotation(p->at, type);
        } else if (!fits) {
            Spelled spelled(types, type);
            unit.error(p->at, "E0308",
                       "mismatched types: expected `%s`, found a tuple of %u "
                       "elements",
                       spelled.c_str(), p->fields.count);
        }
        for (FieldPattern &f : p->fields) {
            Type *element = types.unknown();
            if (fits) {
                if (f.from_end)
                    f.position = count - f.from_end;
                element = type->arguments[f.position];
            }
            check_pattern(f.pattern, element, mode);
        }
        return;
    }
    case Pattern::Kind::Path:
        p->constant = program.constant_of_path(*p->path);
        if (p->constant) {
            Type *of = program.constant_type(*p->constant);
            if (!types.unify(type, of))
                mismatch(p->at, type, of);
            if (p->path->segments.count == 1)
                report_not_upper(unit, "constant in pattern",
                                 p->path->last().name, p->at);
            return;
        }
        [[fallthrough]];
    case Pattern::Kind::TupleStruct:
    case Pattern::Kind::Struct:
        check_variant_pattern(p, type, mode);
        return;
    case Pattern::Kind::Slice:
        check_slice_pattern(p, type, mode);
        return;
    case Pattern::Kind::Or:
        check_alternatives(p, written, mode);
        return;
    }
}

/* ---- after inference ---- */

Bits Checker::pattern_value(Expression *e, Type *type)
{
    Bits bits = 0;
    if (program.evaluate(*e, type, environment, bits) ==
        Evaluation::NotConstant)
        unit.unsupported(e->at, "this pattern's value");
    return bits;
}

/* the number that a literal or a constant's literal is; false: not known here */
static bool literal_number(Unit &unit, const Expression *e, Bits &value)
{
    bool is_negated = false;
    while (e) {
        if (e->kind == Expression::Kind::Negate) {
            is_negated = !is_negated;
            e = e->left;
        } else if (e->kind == Expression::Kind::Path && e->constant &&
                   !e->constant->is_static) {
            e = read_value(unit, *e->constant);
        } else {
            break;
        }
    }
    if (!e || (e->kind != Expression::Kind::Float &&
               (e->kind != Expression::Kind::Path || !e->is_known)))
        return false;
    if (e->type && TypeTable::known(e->type)->is_quad())
        value = quad_of(*e);
    else
        value = common::softfloat_of_double(e->floating);
    if (is_negated)
        value ^= Bits{1} << (Type::wide_bits - 1);
    return true;
}

void Checker::check_float_range(const Pattern &p)
{
    Bits first = 0, last = 0;
    const bool has_first = literal_number(unit, p.first, first);
    const bool has_last = literal_number(unit, p.last, last);
    if ((has_first && common::softfloat_is_nan(first)) ||
        (has_last && common::softfloat_is_nan(last))) {
        unit.error(p.at, nullptr, "cannot use NaN in patterns");
        return;
    }
    if (!has_first || !has_last)
        return;
    const int order = common::softfloat_compare(first, last);
    if (p.excludes_last && order >= 0)
        unit.error(p.at, "E0579", "lower range bound must be less than upper");
    else if (order > 0)
        unit.error(p.at, "E0030",
                   "lower range bound must be less than or equal to upper");
}

/* the values a literal, a constant or a range matches */
void Checker::finish_pattern(Pattern *p)
{
    Type *t = p->type;
    if (p->known)
        return;
    bool is_literal = p->kind == Pattern::Kind::Literal;
    if (!is_literal && p->kind != Pattern::Kind::Range && !p->constant)
        return;
    bool is_scalar = t->is(Type::Kind::Integer) || t->is(Type::Kind::Bool) ||
                     t->is(Type::Kind::Character);
    /* (its ends are compared with when it runs) */
    if (t->is(Type::Kind::Float) && p->kind == Pattern::Kind::Range) {
        check_float_range(*p);
        return;
    }
    if (!is_scalar) {
        /* (a string or a float is compared as == does) */
        const bool names_constant =
            is_literal && p->first->kind == Expression::Kind::Path;
        if (is_literal && !names_constant)
            return;
        /* (f64::MAX, whose value the compiler has) */
        if (names_constant && p->first->is_known) {
            Bits value = 0;
            if (literal_number(unit, p->first, value) &&
                common::softfloat_is_nan(value))
                unit.error(p->at, nullptr, "cannot use NaN in patterns");
            return;
        }
        const uint32_t errors = unit.errors;
        if (p->constant || names_constant) {
            Type *definition = nullptr;
            if (names_constant)
                definition = p->first->callee;
            p->known =
                program.constant_pattern(p->constant, definition, t, p->at);
        }
        if (!p->known && unit.errors == errors)
            unit.unsupported(p->at, "a constant or range pattern of this type");
        return;
    }
    if (p->constant) {
        if (program.evaluate_constant(*p->constant, p->low) != Evaluation::Done)
            unit.unsupported(p->at, "this constant as a pattern");
        p->high = p->low;
        return;
    }
    constexpr uint32_t last_character = 0x10ffff;
    p->low = 0;
    p->high = last_character;
    if (t->is(Type::Kind::Integer)) {
        p->low = integer_least(*t);
        p->high = integer_greatest(*t);
    }
    if (p->first)
        p->low = pattern_value(p->first, t);
    if (is_literal) {
        p->high = p->low;
        return;
    }
    if (p->last)
        p->high = pattern_value(p->last, t);
    bool is_empty = p->low > p->high;
    if (t->is_signed)
        is_empty =
            static_cast<SignedBits>(p->low) > static_cast<SignedBits>(p->high);
    if (p->last && p->excludes_last) {
        is_empty = is_empty || p->low == p->high;
        p->high--;
    }
    if (is_empty)
        unit.error(p->at, "E0030",
                   "lower range bound must be less than or equal to upper");
}

} // namespace rust

} // extern "C++"
