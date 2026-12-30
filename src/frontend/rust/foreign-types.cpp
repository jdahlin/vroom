/*
 * foreign-types.cpp: the lints improper_ctypes and
 * improper_ctypes_definitions: a type that C has no equivalent of, in what an
 * `extern` block declares, a function that C calls or a pointer to one.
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

class ForeignTypes
{
  public:
    ForeignTypes(Program &of, const Environment &at, bool defines)
        : program(of), unit(of.unit), in(at), is_definition(defines)
    {
    }
    void function(const Function &f, const SignatureTypes &types);
    void value(const TypeSyntax &written, Type *t, bool is_inside,
               bool is_result);
    void pointers(const TypeSyntax *t);

  private:
    enum class Answer : uint8_t { Safe, Phantom, Unsafe };

    Answer refuse(Type *t)
    {
        found = t;
        return Answer::Unsafe;
    }
    bool is_phantom(const Type &t) const
    {
        return t.is(Type::Kind::Adt) &&
               (t.adt->is_phantom || program.is_lang(t, "phantom_data"));
    }
    bool has_size(Type *t) const
    {
        return !t->is_unsized() && !program.unsized_tail(t);
    }
    /* (Program's shows what is behind an opaque one) */
    Type *field_type(Type *of, const Variant &v, uint32_t i) const
    {
        return program.types.resolve(
            program.convert(*v.fields[i].type, Program::environment_of_adt(of)),
            false);
    }
    bool is_empty(Type *t, uint32_t depth) const;
    bool is_never_null(Type *t, uint32_t depth) const;
    bool may_be_left_out(const Variant &v, Type *of) const;
    Type *nullable(Type *t) const;
    Type *one_field(Type *t, const Variant &v) const;
    Answer pointee(Type *t);
    Answer fields(Type *t, const Variant &v);
    Answer enumeration(Type *t);
    Answer structure(Type *t);
    Answer type(Type *t);

    Program &program;
    Unit &unit;
    const Environment &in;
    bool is_definition;
    OwnedArray<const Type *> seen;
    Type *found = nullptr;
};

/* whether it has only one value, as it is written */
bool ForeignTypes::is_empty(Type *t, uint32_t depth) const
{
    constexpr uint32_t deepest = 20;
    if (depth > deepest)
        return false;
    if (t->is(Type::Kind::Tuple)) {
        bool are_empty = true;
        for (Type *element : t->arguments)
            are_empty = are_empty && is_empty(element, depth + 1);
        return are_empty;
    }
    if (!t->is(Type::Kind::Adt))
        return false;
    if (is_phantom(*t))
        return true;
    if (t->adt->is_enum || t->adt->is_union || t->adt->is_external)
        return false;
    const Variant &v = t->adt->variants[0];
    for (uint32_t i = 0; i < v.fields.count; i++)
        if (!is_empty(field_type(t, v, i), depth + 1))
            return false;
    return true;
}

bool names_generic(const Adt &a, const TypeSyntax &written)
{
    if (written.kind != TypeSyntax::Kind::Path || !written.path ||
        written.path->segments.count != 1)
        return false;
    bool is_one = false;
    for (const Generic &g : a.generics)
        is_one = is_one || g.name == written.path->segments[0].name;
    return is_one;
}

/* a transparent type's only field with something in it; null: there is none */
Type *ForeignTypes::one_field(Type *t, const Variant &v) const
{
    for (uint32_t i = 0; i < v.fields.count; i++) {
        Type *field = field_type(t, v, i);
        /* (a T, though it is a () here) */
        if (names_generic(*t->adt, *v.fields[i].type) || !is_empty(field, 0))
            return field;
    }
    return nullptr;
}

/* whether the language says that no value of it is all zeros */
bool ForeignTypes::is_never_null(Type *t, uint32_t depth) const
{
    constexpr uint32_t deepest = 20;
    if (depth > deepest)
        return false;
    if (t->is(Type::Kind::Reference) || t->is(Type::Kind::Function))
        return true;
    if (!t->is(Type::Kind::Adt))
        return false;
    if (t->adt->is_never_null || t->adt->values || program.is_box(*t))
        return true;
    if (!t->adt->representation.is_transparent || t->adt->is_union ||
        program.is_lang(*t, "unsafe_cell") || t->adt->variants.empty())
        return false;
    Type *field = one_field(t, t->adt->variants[0]);
    return field && is_never_null(field, depth + 1);
}

/* what None is to a Some(&a) */
bool ForeignTypes::may_be_left_out(const Variant &v, Type *of) const
{
    if (v.fields.empty())
        return true;
    if (v.fields.count > 1)
        return false;
    const Type *t = field_type(of, v, 0);
    if (t->is_unit() || is_phantom(*t))
        return true;
    if (!t->is(Type::Kind::Adt) || t->adt->is_open || t->adt->is_union)
        return false;
    if (t->adt->is_enum)
        return t->adt->variants.empty();
    return !t->adt->variants[0].is_open && t->adt->variants[0].fields.empty();
}

/* Option<&A>: the reference, for which a null stands for the other variant;
   null if t is no such enum */
Type *ForeignTypes::nullable(Type *t) const
{
    if (t->adt->variants.count != 2)
        return nullptr;
    for (uint32_t i = 0; i < 2; i++) {
        const Variant &v = t->adt->variants[i];
        if (v.fields.count != 1 || !may_be_left_out(t->adt->variants[1 - i], t))
            continue;
        Type *field = field_type(t, v, 0);
        if (is_never_null(field, 0))
            return field;
    }
    return nullptr;
}

ForeignTypes::Answer ForeignTypes::pointee(Type *t)
{
    if (is_definition && has_size(t))
        return Answer::Safe;
    return type(t);
}

/* nothing that C cannot have in v; all of it may be phantoms */
ForeignTypes::Answer ForeignTypes::fields(Type *t, const Variant &v)
{
    if (t->adt->representation.is_transparent) {
        if (Type *field = one_field(t, v)) {
            const Answer answer = type(field);
            if (answer != Answer::Unsafe || !found->is_unit())
                return answer;
            return Answer::Safe;
        }
    }
    bool is_all_phantom = !v.fields.empty();
    for (uint32_t i = 0; i < v.fields.count; i++) {
        const Answer answer = type(field_type(t, v, i));
        if (answer == Answer::Unsafe && !found->is_unit())
            return answer;
        is_all_phantom = is_all_phantom && answer == Answer::Phantom;
    }
    if (is_all_phantom) {
        found = t;
        return Answer::Phantom;
    }
    if (t->adt->representation.is_transparent)
        return refuse(t);
    return Answer::Safe;
}

ForeignTypes::Answer ForeignTypes::enumeration(Type *t)
{
    const Adt &a = *t->adt;
    if (a.variants.empty())
        return Answer::Safe;
    if (!a.representation.is_c && !a.representation.is_transparent &&
        !a.representation.number) {
        Type *field = nullable(t);
        if (!field)
            return refuse(t);
        if (field->is(Type::Kind::Function))
            return type(field);
        /* (a pointer in it is that; a number is always one of C's) */
        Type *inner = field;
        while (inner && inner->is(Type::Kind::Adt) &&
               !inner->adt->is_never_null && !inner->adt->values &&
               !program.is_box(*inner))
            inner = one_field(inner, inner->adt->variants[0]);
        Type *to = nullptr;
        if (inner && inner->is(Type::Kind::Reference))
            to = inner->element;
        else if (inner && inner->is(Type::Kind::Adt) &&
                 inner->adt->is_never_null && !inner->arguments.empty())
            to = inner->arguments[0];
        if (!to || to->is_number())
            return Answer::Safe;
        if (!has_size(to))
            return refuse(t);
        if (program.is_box(*inner))
            return Answer::Safe;
        return pointee(to);
    }
    if (!Program::is_plain_enum(*t) && is_open_to(*in.module, a, a.is_open))
        return refuse(t);
    for (const Variant &v : a.variants) {
        if (is_open_to(*in.module, a, v.is_open))
            return refuse(t);
        const Answer answer = fields(t, v);
        if (answer != Answer::Safe && !v.fields.empty())
            return answer;
    }
    return Answer::Safe;
}

ForeignTypes::Answer ForeignTypes::structure(Type *t)
{
    const Adt &a = *t->adt;
    const Variant &v = a.variants[0];
    if (!a.representation.is_c && !a.representation.is_transparent)
        return refuse(t);
    if (is_open_to(*in.module, a, v.is_open) || v.fields.empty())
        return refuse(t);
    return fields(t, v);
}

ForeignTypes::Answer ForeignTypes::type(Type *t)
{
    t = program.types.resolve(t, false);
    for (const Type *before : seen)
        if (before == t)
            return Answer::Safe;
    /* (struct A<T> { a: *const A<A<T>> } has no end) */
    constexpr uint32_t most = 500;
    if (seen.size() == most)
        return Answer::Safe;
    seen.push_back(t);
    switch (t->kind) {
    case Type::Kind::Character:
    case Type::Kind::Str:
    case Type::Kind::Slice:
    case Type::Kind::Object:
    case Type::Kind::Tuple:
    case Type::Kind::Opaque:
        return refuse(t);
    case Type::Kind::Array:
        return type(t->element);
    case Type::Kind::Pointer:
        if (t->element->is_unit())
            return Answer::Safe;
        return pointee(t->element);
    case Type::Kind::Reference:
        return pointee(t->element);
    case Type::Kind::Function: {
        if (!t->convention.is_c)
            return refuse(t);
        for (Type *argument : t->arguments)
            if (const Answer a = type(argument); a != Answer::Safe)
                return a;
        if (!t->element || t->element->is_unit())
            return Answer::Safe;
        return type(t->element);
    }
    case Type::Kind::Adt:
        break;
    default:
        return Answer::Safe;
    }
    if (t->adt->is_external)
        return Answer::Safe;
    if (program.is_box(*t) && is_definition) {
        if (t->arguments.empty() || has_size(t->arguments[0]))
            return Answer::Safe;
        return refuse(t);
    }
    if (is_phantom(*t)) {
        found = t;
        return Answer::Phantom;
    }
    if (t->adt->is_enum)
        return enumeration(t);
    return structure(t);
}

/* is_inside: it may be an array, which is not passed as one */
void ForeignTypes::value(const TypeSyntax &written, Type *t, bool is_inside,
                         bool is_result)
{
    t = program.types.resolve(t, false);
    if (is_result && t->is_unit())
        return;
    found = nullptr;
    seen.clear();
    Answer answer = Answer::Safe;
    if (!is_inside && t->is(Type::Kind::Array))
        answer = refuse(t);
    else
        answer = type(t);
    if (answer == Answer::Safe || !found)
        return;
    Lint lint = Lint::ImproperForeign;
    const char *what = "block";
    if (is_definition) {
        lint = Lint::ImproperDefined;
        what = "fn";
    }
    unit.lint(lint, written.at,
              "`extern` %s uses type `%s`, which is not FFI-safe", what,
              Spelled(program.types, found).c_str());
}

void ForeignTypes::function(const Function &f, const SignatureTypes &types)
{
    for (uint32_t i = 0; i < f.parameters.count && i < types.parameters.count;
         i++)
        value(*f.parameters[i].type, types.parameters[i], false, false);
    if (f.result && types.result)
        value(*f.result, types.result, false, true);
}

/* those to functions of C that are written in t */
void ForeignTypes::pointers(const TypeSyntax *t)
{
    if (!t)
        return;
    if (t->kind == TypeSyntax::Kind::Function && t->convention.is_c) {
        const Type *pointer =
            program.types.resolve(program.convert(*t, in), false);
        if (!pointer->is(Type::Kind::Function))
            return;
        /* (rustc shows all of them where the pointer's type begins) */
        for (Type *argument : pointer->arguments)
            value(*t, argument, true, false);
        value(*t, pointer->element, false, true);
        return;
    }
    pointers(t->element);
    for (const TypeSyntax *element : t->elements)
        pointers(element);
    if (t->kind != TypeSyntax::Kind::Path || !t->path)
        return;
    pointers(t->path->of);
    for (const PathSegment &s : t->path->segments)
        for (const TypeSyntax *argument : s.arguments)
            pointers(argument);
}

} // namespace

/* f, whose signature is right */
void Checker::check_foreign_types(Function &f, const Environment &in)
{
    if (!unit.has_levels || f.module->in_core)
        return;
    const bool is_declared = !f.body && !f.trait;
    if (f.is_c && f.intrinsic == Intrinsic::None) {
        const SignatureTypes own = program.signature_of(
            program.with_parameters(program.any_instance(f)));
        ForeignTypes(program, in, !is_declared).function(f, own);
        return;
    }
    ForeignTypes of(program, in, true);
    for (const Parameter &p : f.parameters)
        of.pointers(p.type);
    of.pointers(f.result);
}

void Checker::check_foreign_pointers(const TypeSyntax *t, const Environment &in)
{
    if (unit.has_levels && !in.module->in_core)
        ForeignTypes(program, in, true).pointers(t);
}

void Checker::check_foreign_static(const Constant &c, Type *t)
{
    if (!unit.has_levels || c.module->in_core)
        return;
    ForeignTypes(program, {.module = c.module}, false)
        .value(*c.annotation, t, true, false);
}

} // namespace rust

} // extern "C++"
