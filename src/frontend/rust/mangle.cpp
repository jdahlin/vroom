/*
 * mangle.cpp: symbol names by Rust's v0 scheme (RFC 2603).  Without back
 * references, which only make a name shorter, and without a crate's
 * disambiguator, which rustc hashes from what cargo tells it.
 */
#include <stdio.h>

#include <array>

#include "lower.h"

namespace rust
{

class Mangler
{
  public:
    Mangler(Program &of, OwnedArray<char> &to)
        : program(of), unit(of.unit), out(to)
    {
    }
    void function(Type *definition);
    void item(char name_space, Name name, bool in_prelude);

  private:
    void write(const char *text)
    {
        for (const char *c = text; *c; c++)
            out.append(*c);
    }
    void identifier(const char *text, uint32_t length);
    void crate(bool in_prelude);
    void type(Type *t);
    void path(Name name, bool in_prelude, List<Type *> arguments);

    Program &program;
    Unit &unit;
    OwnedArray<char> &out;
};

/* its length, and _ between a digit or _ and that */
void Mangler::identifier(const char *text, uint32_t length)
{
    std::array<char, 16> number{};
    snprintf(number.data(), number.size(), "%u", length);
    write(number.data());
    if (length && ((*text >= '0' && *text <= '9') || *text == '_'))
        out.append('_');
    for (uint32_t i = 0; i < length; i++)
        out.append(text[i]);
}

/* the crate's name is its file's */
void Mangler::crate(bool in_prelude)
{
    out.append('C');
    if (in_prelude) {
        identifier("core", 4);
        return;
    }
    const char *base = unit.crate.path;
    for (const char *c = base; *c; c++)
        if (*c == '/')
            base = c + 1;
    OwnedArray<char> name;
    for (const char *c = base; *c && *c != '.'; c++) {
        bool is_word = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
                       (*c >= '0' && *c <= '9');
        if (is_word)
            name.append(*c);
        else
            name.append('_');
    }
    identifier(name.data(), name.size());
}

/* N, a namespace (v a value, t a type), the crate, a name */
void Mangler::item(char name_space, Name name, bool in_prelude)
{
    out.append('N');
    out.append(name_space);
    crate(in_prelude);
    identifier(unit.text_of(name), static_cast<uint32_t>(unit.length_of(name)));
}

/* a type's path, with the arguments of a generic one */
void Mangler::path(Name name, bool in_prelude, List<Type *> arguments)
{
    if (!arguments.empty())
        out.append('I');
    item('t', name, in_prelude);
    for (Type *argument : arguments)
        type(argument);
    if (!arguments.empty())
        out.append('E');
}

void Mangler::type(Type *t)
{
    switch (t->kind) {
    case Type::Kind::Bool:
        out.append('b');
        return;
    case Type::Kind::Character:
        out.append('c');
        return;
    case Type::Kind::Str:
        out.append('e');
        return;
    case Type::Kind::Never:
    case Type::Kind::Unknown:
        out.append('z');
        return;
    case Type::Kind::Integer: {
        /* by size: i8, i16, i32, i64, isize */
        constexpr auto of_signed = std::to_array({'a', 's', 'l', 'x', 'i'});
        constexpr auto of_unsigned = std::to_array({'h', 't', 'm', 'y', 'j'});
        size_t at = 4;
        for (size_t i = 0; i < 4 && !t->is_size; i++)
            if (t->bits == 8 << i)
                at = i;
        if (t->is_signed)
            out.append(of_signed[at]);
        else
            out.append(of_unsigned[at]);
        return;
    }
    case Type::Kind::Float:
        if (t->bits == 32)
            out.append('f');
        else
            out.append('d');
        return;
    case Type::Kind::Tuple:
        if (t->is_unit()) {
            out.append('u');
            return;
        }
        out.append('T');
        for (Type *element : t->arguments)
            type(element);
        out.append('E');
        return;
    case Type::Kind::Array: {
        std::array<char, 32> length{};
        snprintf(length.data(), length.size(), "j%llx_",
                 static_cast<unsigned long long>(t->length));
        out.append('A');
        type(t->element);
        write(length.data());
        return;
    }
    case Type::Kind::Slice:
        out.append('S');
        type(t->element);
        return;
    case Type::Kind::Reference:
        if (t->is_mutable)
            out.append('Q');
        else
            out.append('R');
        type(t->element);
        return;
    case Type::Kind::Pointer:
        if (t->is_mutable)
            out.append('O');
        else
            out.append('P');
        type(t->element);
        return;
    case Type::Kind::Function:
        out.append('F');
        for (Type *parameter : t->arguments)
            type(parameter);
        out.append('E');
        type(t->element);
        return;
    case Type::Kind::Adt:
        path(t->adt->name, t->adt->in_prelude, t->arguments);
        return;
    case Type::Kind::Definition:
        path(t->function->name, t->function->in_prelude, {});
        return;
    }
}

/* M impl type, X impl type trait, Y type trait; then the function in it */
void Mangler::function(Type *definition)
{
    const Function &f = *definition->function;
    uint32_t outer = 0;
    if (f.trait)
        outer = 1;
    else if (f.impl)
        outer = f.impl->generics.count;
    bool is_generic = definition->arguments.count > outer;
    if (is_generic)
        out.append('I');
    if (!f.trait && !f.impl) {
        item('v', f.name, f.in_prelude);
    } else {
        Type *self = program.environment_of(definition).self;
        const Trait *trait = f.trait;
        write("Nv");
        if (f.trait) {
            out.append('Y');
        } else {
            trait = f.impl->trait;
            if (trait)
                out.append('X');
            else
                out.append('M');
            crate(f.in_prelude);
        }
        type(self);
        if (trait)
            item('t', trait->name, unit.in_prelude(trait->at));
        identifier(unit.text_of(f.name),
                   static_cast<uint32_t>(unit.length_of(f.name)));
    }
    for (uint32_t i = outer; i < definition->arguments.count; i++)
        type(definition->arguments[i]);
    if (is_generic)
        out.append('E');
}

void mangle_function(Program &program, Type *definition, OwnedArray<char> &out)
{
    out.append('_');
    out.append('R');
    Mangler(program, out).function(definition);
}

void mangle_static(Program &program, const Constant &c, OwnedArray<char> &out)
{
    out.append('_');
    out.append('R');
    Mangler(program, out).item('v', c.name, c.in_prelude);
}

} // namespace rust
