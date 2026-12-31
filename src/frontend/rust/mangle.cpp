/*
 * mangle.cpp: symbol names by Rust's v0 scheme (RFC 2603).  Without back
 * references, which only make a name shorter, and without a crate's
 * disambiguator, which rustc hashes from what cargo tells it.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string_view>

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

class Mangler
{
  public:
    void type(Type *t);
    Mangler(Program &of, OwnedArray<char> &to)
        : program(of), unit(of.unit), out(to)
    {
    }
    void function(Type *definition);
    void closure(const ClosureType &c);
    void item(char name_space, Name name, const Module &in,
              uint32_t number = 0);
    void disambiguator(uint32_t number);

  private:
    void write(const char *text)
    {
        for (const char *c = text; *c; c++)
            out.push_back(*c);
    }
    void base_62(uint64_t number);
    static uint32_t variant_of(const Type &definition);
    void constant(const Type &t);
    void parts(const Type &t);
    void identifier(const char *text, uint32_t length);
    void crate(const Module &root);
    void module(const Module &m);
    void path(Name name, const Module &in, List<Type *> arguments);
    void trait(const TraitRef &t);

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
        out.push_back('_');
    for (uint32_t i = 0; i < length; i++)
        out.push_back(text[i]);
}

/* the crate's name is its file's */
void Mangler::crate(const Module &root)
{
    out.push_back('C');
    /* (a disambiguator: the crate itself may have the same name) */
    if (!root.in_core && root.name)
        write("s_");
    if (root.name && root.crate_name) {
        /* (several may have the one name: two versions of a crate) */
        identifier(program.unit.text_of(root.name),
                   static_cast<uint32_t>(program.unit.length_of(root.name)));
        return;
    }
    OwnedArray<char> name;
    program.unit.write_crate(root, name);
    identifier(name.data(), name.size());
}

/* a module's path.  An item in a function's block is named as one in the n-th
   closure of the module: NC, the module, s, n in base 62, _, no name */
void Mangler::module(const Module &m)
{
    if (!m.parent) {
        crate(m);
        return;
    }
    if (!m.is_block) {
        item('t', m.name, *m.parent);
        return;
    }
    if (!m.number) {
        module(*m.parent);
        return;
    }
    out.push_back('N');
    out.push_back('C');
    module(*m.parent);
    out.push_back('s');
    base_62(m.number);
    write("_0");
}

void Mangler::base_62(uint64_t number)
{
    std::array<char, 11> digits{};
    size_t n = 0;
    do {
        digits[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"
                      "ABCDEFGHIJKLMNOPQRSTUVWXYZ"[number % 62];
        number /= 62;
    } while (number);
    while (n)
        out.push_back(digits[--n]);
}

/* NC, the function it is in, its number there, no name */
void Mangler::closure(const ClosureType &c)
{
    write("NC");
    if (c.in)
        function(c.in);
    else
        item('v', c.constant->name, *c.constant->module);
    disambiguator(c.number);
    out.push_back('0');
}

/* the number-th of a name, from 0 */
void Mangler::disambiguator(uint32_t number)
{
    if (!number)
        return;
    out.push_back('s');
    if (number > 1)
        base_62(number - 2);
    out.push_back('_');
}

/* N, a namespace (v a value, t a type), the module, a name */
void Mangler::item(char name_space, Name name, const Module &in,
                   uint32_t number)
{
    out.push_back('N');
    out.push_back(name_space);
    module(in);
    disambiguator(number);
    identifier(unit.text_of(name), static_cast<uint32_t>(unit.length_of(name)));
}

/* a type's path, with the arguments of a generic one */
void Mangler::path(Name name, const Module &in, List<Type *> arguments)
{
    if (!arguments.empty())
        out.push_back('I');
    item('t', name, in);
    for (Type *argument : arguments)
        type(argument);
    if (!arguments.empty())
        out.push_back('E');
}

void Mangler::type(Type *t)
{
    switch (t->kind) {
    case Type::Kind::Bool:
        out.push_back('b');
        return;
    case Type::Kind::Character:
        out.push_back('c');
        return;
    case Type::Kind::Str:
        out.push_back('e');
        return;
    case Type::Kind::Never:
    case Type::Kind::Parameter:
    case Type::Kind::Opaque:
    case Type::Kind::Unknown:
        out.push_back('z');
        return;
    case Type::Kind::Integer: {
        /* by size: i8, i16, i32, i64, i128, isize */
        constexpr auto of_signed =
            std::to_array({'a', 's', 'l', 'x', 'n', 'i'});
        constexpr auto of_unsigned =
            std::to_array({'h', 't', 'm', 'y', 'o', 'j'});
        size_t at = 5;
        for (size_t i = 0; i < 5 && !t->is_size; i++)
            if (t->bits == 8 << i)
                at = i;
        if (t->is_signed)
            out.push_back(of_signed[at]);
        else
            out.push_back(of_unsigned[at]);
        return;
    }
    case Type::Kind::Float:
        if (t->is_half())
            /* (a type of the crate's, as rustc has it) */
            for (const char c : std::string_view("C3f16"))
                out.push_back(c);
        else if (t->is_quad())
            for (const char c : std::string_view("C4f128"))
                out.push_back(c);
        else if (t->bits == 32)
            out.push_back('f');
        else
            out.push_back('d');
        return;
    case Type::Kind::Tuple:
        if (t->is_unit()) {
            out.push_back('u');
            return;
        }
        out.push_back('T');
        for (Type *element : t->arguments)
            type(element);
        out.push_back('E');
        return;
    case Type::Kind::Array: {
        out.push_back('A');
        type(t->element);
        constant(*t->arguments[0]);
        return;
    }
    case Type::Kind::Constant:
        out.push_back('K');
        constant(*t);
        return;
    case Type::Kind::Object: {
        out.push_back('D');
        if (t->trait) {
            const uint32_t given = t->trait->generics.count;
            const List<ObjectType> names = program.object_types(*t->trait);
            path(t->trait->name, *t->trait->module,
                 {.items = t->arguments.items, .count = given});
            for (uint32_t i = given; i < t->arguments.count; i++) {
                const Name name = names[i - given].name;
                out.push_back('p');
                identifier(program.unit.text_of(name),
                           static_cast<uint32_t>(program.unit.length_of(name)));
                type(t->arguments[i]);
            }
        }
        for (const Trait *one : t->autos)
            path(one->name, *one->module, {});
        write("EL_");
        return;
    }
    case Type::Kind::Slice:
        out.push_back('S');
        type(t->element);
        return;
    case Type::Kind::Reference:
        if (t->is_mutable)
            out.push_back('Q');
        else
            out.push_back('R');
        type(t->element);
        return;
    case Type::Kind::Pointer:
        if (t->is_mutable)
            out.push_back('O');
        else
            out.push_back('P');
        type(t->element);
        return;
    case Type::Kind::Function:
        out.push_back('F');
        if (t->convention.is_unsafe)
            out.push_back('U');
        if (t->convention.is_c) {
            out.push_back('K');
            if (t->convention.is_unwinding)
                for (const char c : std::string_view("8C_unwind"))
                    out.push_back(c);
            else
                out.push_back('C');
        }
        for (Type *parameter : t->arguments)
            type(parameter);
        if (t->convention.is_variadic)
            out.push_back('v');
        out.push_back('E');
        type(t->element);
        return;
    case Type::Kind::Adt:
        path(t->adt->name, *t->adt->module, t->arguments);
        return;
    case Type::Kind::Closure:
        closure(*t->closure);
        return;
    case Type::Kind::Definition:
        function(t);
        return;
    }
}

/* its type, then n for a negative one, and its value */
void Mangler::constant(const Type &t)
{
    if (!is_number(*t.element)) {
        parts(t);
        return;
    }
    Bits value = integer_wrapped(TypeTable::bits_of(t), *t.element);
    type(t.element);
    if (t.element->is_signed && static_cast<SignedBits>(value) < 0) {
        out.push_back('n');
        value = Bits{0} - value;
    }
    std::array<char, 40> digits{};
    const auto low = static_cast<unsigned long long>(value);
    const auto high = static_cast<unsigned long long>(value >> 64);
    if (high)
        snprintf(digits.data(), digits.size(), "%llx%016llx_", high, low);
    else
        snprintf(digits.data(), digits.size(), "%llx_", low);
    write(digits.data());
}

/* a constant that is no number */
void Mangler::parts(const Type &t)
{
    const Type &of = *t.element;
    if (of.is(Type::Kind::Reference))
        out.push_back('R');
    if (of.is(Type::Kind::Reference) && of.element->is(Type::Kind::Str)) {
        out.push_back('e');
        for (const Type *byte : t.arguments) {
            std::array<char, 4> digits{};
            snprintf(digits.data(), digits.size(), "%02x",
                     static_cast<unsigned>(byte->length));
            write(digits.data());
        }
        out.push_back('_');
        return;
    }
    if (of.is(Type::Kind::Reference) && !of.element->is(Type::Kind::Slice)) {
        constant(*t.arguments[0]);
        return;
    }
    const Variant *v = nullptr;
    if (of.is(Type::Kind::Tuple)) {
        out.push_back('T');
    } else if (of.is(Type::Kind::Adt)) {
        v = &of.adt->variants[static_cast<uint32_t>(t.length)];
        out.push_back('V');
        type(t.element);
        identifier(unit.text_of(v->name),
                   static_cast<uint32_t>(unit.length_of(v->name)));
        if (v->shape == Variant::Shape::Named)
            out.push_back('S');
        else
            out.push_back('T');
    } else {
        out.push_back('A');
    }
    for (uint32_t i = 0; i < t.arguments.count; i++) {
        if (v && v->shape == Variant::Shape::Named)
            identifier(
                unit.text_of(v->fields[i].name),
                static_cast<uint32_t>(unit.length_of(v->fields[i].name)));
        constant(*t.arguments[i]);
    }
    out.push_back('E');
}

void Mangler::trait(const TraitRef &t)
{
    path(t.trait->name, *t.trait->module,
         {.items = t.arguments.items + 1, .count = t.arguments.count - 1});
}

/* the set of checks that it is made with.  Of what the library has made there
   is one, with the library's own */
uint32_t Mangler::variant_of(const Type &definition)
{
    if (definition.function->module->in_core && !is_made_where_used(definition))
        return 0;
    return definition.checks;
}

/*   M impl type, X impl type trait, Y type trait; then the function in it */
void Mangler::function(Type *definition)
{
    const Function &f = *definition->function;
    uint32_t outer = 0;
    if (f.trait)
        outer = f.trait->generics.count + 1;
    else if (f.impl)
        outer = f.impl->generics.count;
    bool is_generic = definition->arguments.count > outer;
    if (is_generic)
        out.push_back('I');
    if (!f.trait && !f.impl) {
        item('v', f.name, *f.module, variant_of(*definition));
    } else {
        Environment in = program.environment_of(definition);
        write("Nv");
        if (f.trait) {
            out.push_back('Y');
        } else {
            if (in.trait)
                out.push_back('X');
            else
                out.push_back('M');
            module(*f.module);
        }
        type(in.self);
        if (in.trait)
            trait(in.trait);
        disambiguator(variant_of(*definition));
        identifier(unit.text_of(f.name),
                   static_cast<uint32_t>(unit.length_of(f.name)));
    }
    for (uint32_t i = outer; i < definition->arguments.count; i++)
        type(definition->arguments[i]);
    if (is_generic)
        out.push_back('E');
}

void mangle_function(Program &program, Type *definition, OwnedArray<char> &out)
{
    out.push_back('_');
    out.push_back('R');
    Mangler(program, out).function(definition);
}

void mangle_closure(Program &program, const ClosureType &c,
                    OwnedArray<char> &out)
{
    out.push_back('_');
    out.push_back('R');
    Mangler(program, out).closure(c);
}

uint64_t type_number(Program &program, Type *t)
{
    OwnedArray<char> name;
    Mangler(program, name).type(t);
    return common::digest_xxh3(name.data(), name.size());
}

void mangle_static(Program &program, const Constant &c, OwnedArray<char> &out)
{
    out.push_back('_');
    out.push_back('R');
    Mangler(program, out).item('v', c.name, *c.module);
}

} // namespace rust

} // extern "C++"
