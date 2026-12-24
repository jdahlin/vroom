/*
 * check-patterns.cpp: patterns against the type of what they match, and the
 * variables they make (reference.patterns).
 */
#include "checker.h"

namespace rust
{

Local *Checker::find_local(Name name) const
{
    for (size_t i = scope.size(); i > 0; i--)
        if (scope[i - 1]->name == name)
            return scope[i - 1];
    return nullptr;
}

bool Checker::names_value(Name name) const
{
    const NameEntry &entry = unit.entry(name);
    if (entry.crate.constant || entry.crate.function)
        return entry.crate.constant != nullptr;
    const Adt *a = program.item_named(name, &Definitions::adt);
    if (a)
        return !a->is_enum && a->variants[0].shape == Variant::Shape::Unit;
    return entry.crate.variant || entry.prelude.variant;
}

/* the struct or the enum's variant a path names, type then its type */
Variant *Checker::variant_of_path(const Path &path, Type *&type)
{
    const PathSegment &last = path.last();
    if (path.segments.count == 1 && !path.of) {
        const NameEntry &entry = unit.entry(last.name);
        Variant *v = entry.crate.variant;
        /* (the crate's own names hide the prelude's) */
        if (!v && !entry.prelude.adt)
            v = entry.prelude.variant;
        if (v && !entry.crate.adt) {
            /* (None::<T>: the enum's arguments) */
            type = types.adt(v->adt, program.arguments_of(
                                         last, v->adt->generics, environment));
            return v;
        }
    } else if (Type *of = program.type_of_path(path, path.segments.count - 1,
                                               environment)) {
        of = TypeTable::known(of);
        if (of->is(Type::Kind::Adt) && of->adt->is_enum)
            for (Variant &v : of->adt->variants)
                if (v.name == last.name) {
                    type = of;
                    return &v;
                }
    }
    Type *of = program.type_of_path(path, path.segments.count, environment);
    if (!of || !TypeTable::known(of)->is(Type::Kind::Adt))
        return nullptr;
    type = TypeTable::known(of);
    if (type->adt->is_enum)
        return nullptr;
    return &type->adt->variants[0];
}

void Checker::check_binding(Pattern *p, Type *type, Binding mode)
{
    p->binds_reference = p->by_reference || mode != Binding::Value;
    bool is_mutable = p->reference_mutable || mode == Binding::MutableReference;
    if (p->element)
        check_pattern(p->element, type, mode);
    if (p->binds_reference)
        type = types.reference(type, is_mutable);
    Local *same = nullptr;
    for (size_t i = pattern_scope; i < scope.size(); i++)
        if (scope[i]->name == p->name)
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
    p->local->is_mutable = p->is_mutable;
    p->local->type = type;
    scope.append(p->local);
    locals.append(p->local);
}

/* a | b: each binds the same variables */
void Checker::check_alternatives(Pattern *p, Type *type, Binding mode)
{
    size_t from = scope.size();
    bool outer = in_alternative;
    size_t wanted = 0;
    for (uint32_t i = 0; i < p->alternatives.count; i++) {
        size_t seen = patterns.size();
        in_alternative = outer || i > 0;
        check_pattern(p->alternatives[i], type, mode);
        in_alternative = outer;
        size_t bound = 0;
        for (size_t k = seen; k < patterns.size(); k++)
            if (patterns[k]->kind == Pattern::Kind::Binding)
                bound++;
        if (!i)
            wanted = bound;
        if (bound != wanted || (i > 0 && scope.size() - from > wanted))
            unit.error(p->alternatives[i]->at, "E0408",
                       "a variable is not bound in all patterns");
    }
}

void Checker::check_variant_pattern(Pattern *p, Type *type, Binding mode)
{
    Type *of = nullptr;
    p->variant = variant_of_path(*p->path, of);
    if (!p->variant) {
        const PathSegment &last = p->path->last();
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
    uint32_t matched = 0;
    for (FieldPattern &f : p->fields) {
        if (f.from_end && f.from_end <= v.fields.count)
            f.position = v.fields.count - f.from_end;
        if (f.name) {
            f.position = 0;
            while (f.position < v.fields.count &&
                   v.fields[f.position].name != f.name)
                f.position++;
        }
        if (f.position < v.fields.count) {
            matched++;
            check_pattern(f.pattern, program.field_type(of, v, f.position),
                          mode);
            continue;
        }
        if (f.name)
            unit.error(f.at, "E0026",
                       "`%.*s` does not have a field named `%.*s`",
                       unit.length_of(v.name), unit.text_of(v.name),
                       unit.length_of(f.name), unit.text_of(f.name));
        check_pattern(f.pattern, types.unknown(), mode);
    }
    if (p->kind == Pattern::Kind::Struct && !p->has_rest &&
        matched < v.fields.count)
        unit.error(p->at, "E0027", "pattern does not mention all fields");
}

/* reference.patterns.ident.binding: a pattern that is no reference looks
   through the references of what it matches, and its variables borrow */
void Checker::check_pattern(Pattern *p, Type *type, Binding mode)
{
    patterns.append(p);
    p->peeled = 0;
    p->local = nullptr;
    p->variant = nullptr;
    p->constant = nullptr;
    Type *written = type;
    type = TypeTable::known(type);
    Pattern::Kind kind = p->kind;
    if (kind == Pattern::Kind::Binding && !p->element && !p->by_reference &&
        !p->is_mutable && names_value(p->name)) {
        /* a constant or a unit variant of the name */
        PathSegment s{.name = p->name, .at = p->at};
        p->path = unit.pool.make<Path>();
        p->path->at = p->at;
        p->path->segments = unit.pool.list(&s, 1);
        p->kind = kind = Pattern::Kind::Path;
    }
    bool is_string = p->first && p->first->kind == Expression::Kind::String;
    bool looks_through =
        kind != Pattern::Kind::Wildcard && kind != Pattern::Kind::Binding &&
        kind != Pattern::Kind::Reference && kind != Pattern::Kind::Or;
    while (looks_through && type->is(Type::Kind::Reference)) {
        Type *element = TypeTable::known(type->element);
        if (is_string && !element->is(Type::Kind::Reference))
            break;
        if (!type->is_mutable)
            mode = Binding::Reference;
        else if (mode == Binding::Value)
            mode = Binding::MutableReference;
        type = element;
        p->peeled++;
    }
    p->type = type;
    switch (kind) {
    case Pattern::Kind::Wildcard:
        return;
    case Pattern::Kind::Binding:
        check_binding(p, written, mode);
        return;
    case Pattern::Kind::Reference: {
        Type *element = types.unknown();
        if (type->is(Type::Kind::Reference))
            element = type->element;
        else if (!types.unify(type, types.reference(element, p->is_mutable)))
            mismatch(p->at, type, types.reference(element, p->is_mutable));
        check_pattern(p->element, element, Binding::Value);
        return;
    }
    case Pattern::Kind::Literal:
    case Pattern::Kind::Range:
        for (Expression *end : {p->first, p->last}) {
            if (!end)
                continue;
            check(end, type);
            if (!types.unify(type, end->type))
                mismatch(end->at, type, end->type);
        }
        return;
    case Pattern::Kind::Tuple: {
        if (type->is(Type::Kind::Unknown) && !p->has_rest) {
            OwnedArray<Type *> elements;
            for (uint32_t i = 0; i < p->fields.count; i++)
                elements.append(types.unknown());
            types.unify(type, types.tuple(unit.pool.list(elements)));
            type = TypeTable::known(type);
            p->type = type;
        }
        uint32_t count = type->arguments.count;
        bool fits = type->is(Type::Kind::Tuple) &&
                    (p->fields.count == count ||
                     (p->has_rest && p->fields.count < count));
        if (!fits) {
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
        if (p->path->segments.count == 1 && !p->path->of) {
            p->constant = program.item_named(p->path->last().name,
                                             &Definitions::constant);
            if (p->constant) {
                Type *of = program.constant_type(*p->constant);
                if (!types.unify(type, of))
                    mismatch(p->at, type, of);
                return;
            }
        }
        [[fallthrough]];
    case Pattern::Kind::TupleStruct:
    case Pattern::Kind::Struct:
        check_variant_pattern(p, type, mode);
        return;
    case Pattern::Kind::Or:
        check_alternatives(p, written, mode);
        return;
    }
}

/* ---- after inference ---- */

uint64_t Checker::pattern_value(Expression *e, Type *type)
{
    uint64_t bits = 0;
    if (program.evaluate(*e, type, environment, bits) ==
        Evaluation::NotConstant)
        unit.unsupported(e->at, "this pattern's value");
    return bits;
}

/* the values a literal, a constant or a range matches */
void Checker::finish_pattern(Pattern *p)
{
    Type *t = p->type;
    bool is_literal = p->kind == Pattern::Kind::Literal;
    if (!is_literal && p->kind != Pattern::Kind::Range && !p->constant)
        return;
    bool is_scalar = t->is(Type::Kind::Integer) || t->is(Type::Kind::Bool) ||
                     t->is(Type::Kind::Character);
    if (!is_scalar) {
        /* (a string or a float is compared as == does) */
        if (!is_literal)
            unit.unsupported(p->at, "a constant or range pattern of this type");
        return;
    }
    if (p->constant) {
        if (!p->constant->value || program.evaluate(*p->constant->value, t, {},
                                                    p->low) != Evaluation::Done)
            unit.unsupported(p->at, "this constant as a pattern");
        p->high = p->low;
        return;
    }
    constexpr uint64_t last_character = 0x10ffff;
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
        is_empty = static_cast<int64_t>(p->low) > static_cast<int64_t>(p->high);
    if (p->last && p->excludes_last) {
        is_empty = is_empty || p->low == p->high;
        p->high--;
    }
    if (is_empty)
        unit.error(p->at, "E0030",
                   "lower range bound must be less than or equal to upper");
}

} // namespace rust
