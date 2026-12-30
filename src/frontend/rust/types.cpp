/*
 * types.cpp: making, finding and spelling types (types.h).
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

Bits integer_least(const Type &type)
{
    if (!type.is_signed)
        return 0;
    return ~Bits{0} << (type.bits - 1);
}

Bits integer_greatest(const Type &type)
{
    uint32_t bits = type.bits;
    if (type.is_signed)
        bits--;
    return ~Bits{0} >> (Type::wide_bits - bits);
}

struct IntegerName {
    const char *name;
    uint8_t bits;
    bool is_signed;
    bool is_size;
};
static constexpr auto integer_names = std::to_array<IntegerName>({
    {.name = "i8", .bits = 8, .is_signed = true, .is_size = false},
    {.name = "i16", .bits = 16, .is_signed = true, .is_size = false},
    {.name = "i32", .bits = 32, .is_signed = true, .is_size = false},
    {.name = "i64", .bits = 64, .is_signed = true, .is_size = false},
    {.name = "i128", .bits = 128, .is_signed = true, .is_size = false},
    {.name = "u128", .bits = 128, .is_signed = false, .is_size = false},
    {.name = "isize", .bits = 64, .is_signed = true, .is_size = true},
    {.name = "u8", .bits = 8, .is_signed = false, .is_size = false},
    {.name = "u16", .bits = 16, .is_signed = false, .is_size = false},
    {.name = "u32", .bits = 32, .is_signed = false, .is_size = false},
    {.name = "u64", .bits = 64, .is_signed = false, .is_size = false},
    {.name = "usize", .bits = 64, .is_signed = false, .is_size = true},
});

TypeTable::TypeTable(Unit &crate_unit, Program &crate_program)
    : unit(crate_unit), program(crate_program)
{
    boolean = make({.kind = Type::Kind::Bool});
    character = make({.kind = Type::Kind::Character});
    str = make({.kind = Type::Kind::Str});
    never = make({.kind = Type::Kind::Never});
    unit_type = tuple({});
    i32 = integer(32, true);
    u8 = integer(8, false);
    u32 = integer(32, false);
    isize = integer(64, true, true);
    usize = integer(64, false, true);
    f16 = make({.kind = Type::Kind::Float, .bits = 16});
    f32 = make({.kind = Type::Kind::Float, .bits = 32});
    f64 = make({.kind = Type::Kind::Float, .bits = 64});
    for (const IntegerName &row : integer_names)
        name_type(row.name, integer(row.bits, row.is_signed, row.is_size));
    name_type("bool", boolean);
    name_type("char", character);
    name_type("str", str);
    name_type("f16", f16);
    f128 = make({.kind = Type::Kind::Float, .bits = Type::wide_bits});
    name_type("f128", f128);
    name_type("f32", f32);
    name_type("f64", f64);
}

void TypeTable::name_type(const char *name, Type *type)
{
    named_types.push_back({.name = unit.intern(name), .type = type});
}

/* ---- making ---- */

uint64_t address_of(const void *p)
{
    return std::bit_cast<uintptr_t>(p); /* hashed alone */
}

uint64_t TypeTable::Interned::hashed() const
{
    const Type &t = *type;
    uint64_t hash = common::hash_combine(
        static_cast<uint64_t>(t.kind),
        t.bits + (uint64_t{t.is_signed} << 8) + (uint64_t{t.is_size} << 9) +
            (uint64_t{t.is_mutable} << 10) +
            (uint64_t{t.convention.is_unsafe} << 11) +
            (uint64_t{t.convention.is_c} << 12) +
            (uint64_t{t.convention.is_variadic} << 13) +
            (uint64_t{t.convention.is_unwinding} << 14));
    hash = common::hash_combine(hash, t.length);
    hash = common::hash_combine(hash, t.checks);
    hash = common::hash_combine(hash, static_cast<uint32_t>(t.is_by_lanes));
    hash = common::hash_combine(hash, address_of(t.element));
    hash = common::hash_combine(hash, address_of(t.adt));
    hash = common::hash_combine(hash, address_of(t.function));
    hash = common::hash_combine(hash, address_of(t.closure));
    hash = common::hash_combine(hash, address_of(t.trait));
    for (const Type *argument : t.arguments)
        hash = common::hash_combine(hash, address_of(argument));
    for (const Trait *one : t.autos)
        hash = common::hash_combine(hash, address_of(one));
    return hash;
}

/* two objects' */
static bool same_autos(const Type &a, const Type &b)
{
    bool is_same = a.autos.count == b.autos.count;
    for (uint32_t i = 0; is_same && i < a.autos.count; i++)
        is_same = a.autos[i] == b.autos[i];
    return is_same;
}

/* but for the types in them */
static bool same_outside(const Type &a, const Type &b)
{
    return a.kind == b.kind && a.bits == b.bits && a.is_signed == b.is_signed &&
           a.is_size == b.is_size && a.is_mutable == b.is_mutable &&
           a.convention == b.convention && a.length == b.length &&
           a.adt == b.adt && a.function == b.function &&
           a.closure == b.closure && a.trait == b.trait &&
           a.checks == b.checks && a.is_by_lanes == b.is_by_lanes &&
           a.arguments.count == b.arguments.count && same_autos(a, b);
}

bool TypeTable::Interned::operator==(const Interned &other) const
{
    const Type &a = *type, &b = *other.type;
    if (!same_outside(a, b) || a.element != b.element)
        return false;
    for (uint32_t i = 0; i < a.arguments.count; i++)
        if (a.arguments[i] != b.arguments[i])
            return false;
    return true;
}

Type *TypeTable::make(const Type &given)
{
    Type from = given;
    if (from.is(Type::Kind::Array))
        from.length = known(from.arguments[0])->length;
    bool has_unknown = from.element && from.element->has_unknown;
    bool has_parameter = from.is(Type::Kind::Opaque) ||
                         (from.element && from.element->has_parameter);
    bool has_closure =
        from.closure || (from.element && from.element->has_closure);
    uint64_t parts = 1;
    /* (its name has its function's) */
    if (from.closure && from.closure->in)
        parts += from.closure->in->parts;
    if (from.element)
        parts += from.element->parts;
    for (const Type *argument : from.arguments) {
        has_unknown = has_unknown || argument->has_unknown;
        has_parameter = has_parameter || argument->has_parameter;
        has_closure = has_closure || argument->has_closure;
        parts += argument->parts;
    }
    if (!has_unknown)
        if (auto known = interned.find({&from}); known != interned.end())
            return known->type;
    Pool *pool = &unit.pool;
    if (has_unknown) {
        pool = &open_types;
        open_count++;
    }
    Type *made = pool->make<Type>();
    *made = from;
    /* (the caller's list may be its own, short-lived one) */
    made->arguments = pool->list(from.arguments.items, from.arguments.count);
    made->autos = pool->list(from.autos.items, from.autos.count);
    made->has_unknown = has_unknown;
    made->has_parameter = has_parameter;
    made->has_closure = has_closure;
    made->layout = nullptr;
    made->symbol = 0;
    made->asked_by = nullptr;
    made->has_asker = false;
    made->drops_endlessly.reset();
    made->inhabited = Type::Inhabited::Unasked;
    made->hidden = {};
    made->unerased = {};
    made->bounds_in = nullptr;
    made->parts =
        static_cast<uint32_t>(std::min<uint64_t>(parts, Type::most_parts));
    if (!has_unknown)
        interned.insert({made});
    return made;
}

Type *TypeTable::integer(uint8_t bits, bool is_signed, bool is_size)
{
    return make({.kind = Type::Kind::Integer,
                 .is_signed = is_signed,
                 .is_size = is_size,
                 .bits = bits});
}

Type *TypeTable::named(Name name)
{
    for (const NamedType &row : named_types)
        if (row.name == name)
            return row.type;
    return nullptr;
}

Type *TypeTable::tuple(List<Type *> elements)
{
    return make({.kind = Type::Kind::Tuple, .arguments = elements});
}

Type *TypeTable::array(Type *element, Type *length)
{
    return make({.kind = Type::Kind::Array,
                 .element = element,
                 .arguments = {.items = &length, .count = 1}});
}

Type *TypeTable::constant_of_parts(Type *of, uint64_t number,
                                   List<Type *> parts)
{
    return make({.kind = Type::Kind::Constant,
                 .length = number,
                 .element = of,
                 .arguments = parts});
}

Bits TypeTable::bits_of(const Type &constant)
{
    Bits value = constant.length;
    if (constant.element->is_wide())
        value |= Bits{constant.arguments[0]->length} << 64;
    return value;
}

Type *TypeTable::constant(Type *of, Bits value)
{
    if (of->is_wide()) {
        /* (its high half is a part of it) */
        Type *high = constant(usize, value >> 64);
        return constant_of_parts(of, static_cast<uint64_t>(value),
                                 {.items = &high, .count = 1});
    }
    return make({.kind = Type::Kind::Constant,
                 .length = static_cast<uint64_t>(value),
                 .element = of});
}

Type *TypeTable::slice(Type *element)
{
    return make({.kind = Type::Kind::Slice, .element = element});
}

Type *TypeTable::reference(Type *element, bool is_mutable)
{
    return make({.kind = Type::Kind::Reference,
                 .is_mutable = is_mutable,
                 .element = element});
}

Type *TypeTable::pointer(Type *element, bool is_mutable)
{
    return make({.kind = Type::Kind::Pointer,
                 .is_mutable = is_mutable,
                 .element = element});
}

Type *TypeTable::adt(Adt *of, List<Type *> arguments)
{
    return make({.kind = Type::Kind::Adt, .arguments = arguments, .adt = of});
}

Type *TypeTable::function(List<Type *> parameters, Type *result,
                          Convention convention)
{
    return make({.kind = Type::Kind::Function,
                 .convention = convention,
                 .element = result,
                 .arguments = parameters});
}

Type *TypeTable::definition(Function *of, List<Type *> arguments)
{
    return make({.kind = Type::Kind::Definition,
                 .arguments = arguments,
                 .function = of});
}

Type *TypeTable::with_checks(const Type &definition, uint32_t checks)
{
    return make({.kind = Type::Kind::Definition,
                 .checks = checks,
                 .is_by_lanes = definition.is_by_lanes,
                 .arguments = definition.arguments,
                 .function = definition.function});
}

Type *TypeTable::by_lanes(const Type &definition)
{
    return make({.kind = Type::Kind::Definition,
                 .checks = definition.checks,
                 .is_by_lanes = true,
                 .arguments = definition.arguments,
                 .function = definition.function});
}

Type *TypeTable::closure(const ClosureType &of)
{
    auto *kept = unit.pool.make<ClosureType>();
    *kept = of;
    return make({.kind = Type::Kind::Closure, .closure = kept});
}

Type *TypeTable::object(const Trait *of, List<Type *> arguments,
                        List<const Trait *> autos)
{
    OwnedArray<const Trait *> sorted;
    for (const Trait *one : autos) {
        size_t at = 0;
        while (at < sorted.size() && sorted[at]->name.id < one->name.id)
            at++;
        bool is_there = false;
        for (const Trait *other : sorted)
            is_there = is_there || other == one;
        if (is_there)
            continue;
        sorted.push_back(one);
        for (size_t i = sorted.size() - 1; i > at; i--) {
            sorted[i] = sorted[i - 1];
            sorted[i - 1] = one;
        }
    }
    return make({.kind = Type::Kind::Object,
                 .arguments = arguments,
                 .trait = of,
                 .autos = {.items = sorted.data(), .count = sorted.size()}});
}

Type *TypeTable::without_autos(Type *object)
{
    if (object->autos.empty())
        return object;
    return this->object(object->trait, object->arguments);
}

Type *TypeTable::opaque(Function *of, List<Type *> arguments, uint32_t number)
{
    return make({.kind = Type::Kind::Opaque,
                 .length = number,
                 .arguments = arguments,
                 .function = of});
}

Type *TypeTable::unknown(Type::Unknown kind)
{
    open_count++;
    Type *made = open_types.make<Type>();
    made->kind = Type::Kind::Unknown;
    made->unknown = kind;
    made->has_unknown = true;
    made->serial = next_serial++;
    return made;
}

/* a and b, which are resolved, are the same type with the same unknowns */
bool TypeTable::is_same(const Type *a, const Type *b)
{
    if (a == b)
        return true;
    if (!a->has_unknown || !b->has_unknown || a->is(Type::Kind::Unknown) ||
        b->is(Type::Kind::Unknown) || !same_outside(*a, *b) ||
        !a->element != !b->element)
        return false;
    if (a->element && !is_same(a->element, b->element))
        return false;
    for (uint32_t i = 0; i < a->arguments.count; i++)
        if (!is_same(a->arguments[i], b->arguments[i]))
            return false;
    return true;
}

bool TypeTable::is_renamed(const Type *a, const Type *b,
                           OwnedArray<const Type *> &names)
{
    if (!a->has_unknown || !b->has_unknown)
        return a == b;
    if (a->is(Type::Kind::Unknown) || b->is(Type::Kind::Unknown)) {
        if (a->kind != b->kind || a->unknown != b->unknown)
            return false;
        for (size_t i = 0; i < names.size(); i += 2)
            if (names[i] == a || names[i + 1] == b)
                return names[i] == a && names[i + 1] == b;
        names.push_back(a);
        names.push_back(b);
        return true;
    }
    if (!same_outside(*a, *b) || !a->element != !b->element ||
        (a->element && !is_renamed(a->element, b->element, names)))
        return false;
    for (uint32_t i = 0; i < a->arguments.count; i++)
        if (!is_renamed(a->arguments[i], b->arguments[i], names))
            return false;
    return true;
}

/* equal for what is_same() */
uint64_t TypeTable::hash_of(const Type *t)
{
    if (!t->has_unknown || t->is(Type::Kind::Unknown))
        return address_of(t);
    uint64_t hash = common::hash_combine(static_cast<uint64_t>(t->kind),
                                         address_of(t->adt));
    if (t->element)
        hash = common::hash_combine(hash, hash_of(t->element));
    for (const Type *argument : t->arguments)
        hash = common::hash_combine(hash, hash_of(argument));
    return hash;
}

/* ---- finding ---- */

Type *TypeTable::known(Type *t)
{
    while (t->kind == Type::Kind::Unknown && t->found)
        t = t->found;
    return t;
}

Type *TypeTable::parameter(const TypeParameter &of)
{
    Type *made = unit.pool.make<Type>();
    made->kind = Type::Kind::Parameter;
    made->has_parameter = true;
    made->parameter = unit.pool.make<TypeParameter>();
    *made->parameter = of;
    return made;
}

Type *TypeTable::erase(Type *t)
{
    t = known(t);
    if (t->is(Type::Kind::Parameter)) {
        TypeParameter &p = *t->parameter;
        /* (the body's closures are not finished while its flow is made: what
           a call of one gives may be another type later) */
        if (!p.stands_for && program.unit.quiet)
            return program.projected(p);
        if (!p.stands_for)
            p.stands_for = program.projected(p);
        return p.stands_for;
    }
    if (!t->has_parameter && !t->has_unknown)
        return t;
    if (t->is(Type::Kind::Unknown))
        return t;
    Type made = *t;
    if (t->element)
        made.element = erase(t->element);
    OwnedArray<Type *> arguments;
    for (Type *argument : t->arguments)
        arguments.push_back(erase(argument));
    made.arguments = {.items = arguments.data(), .count = arguments.size()};
    if (t->is(Type::Kind::Opaque))
        return program.hidden_type(make(made));
    return make(made);
}

Type *TypeTable::replaced(Type *t, const Type *from, Type *to)
{
    t = known(t);
    if (t == from)
        return to;
    if (!t->element && t->arguments.empty())
        return t;
    Type made = *t;
    if (t->element)
        made.element = replaced(t->element, from, to);
    OwnedArray<Type *> arguments;
    for (Type *argument : t->arguments)
        arguments.push_back(replaced(argument, from, to));
    made.arguments = {.items = arguments.data(), .count = arguments.size()};
    return make(made);
}

Type *TypeTable::resolve(Type *t, bool defaults)
{
    t = known(t);
    if (!t->has_unknown)
        return t;
    if (t->kind == Type::Kind::Unknown) {
        if (!defaults || t->unknown == Type::Unknown::Any)
            return t;
        Type *chosen = i32;
        if (t->unknown == Type::Unknown::Float)
            chosen = f64;
        bind(t, chosen);
        return chosen;
    }
    Type made = *t;
    if (t->element)
        made.element = resolve(t->element, defaults);
    bool is_same = made.element == t->element;
    OwnedArray<Type *> arguments;
    for (Type *argument : t->arguments) {
        arguments.push_back(resolve(argument, defaults));
        is_same = is_same && arguments.back() == argument;
    }
    /* (nothing was found: one with unknowns is not interned, and this is asked
       of each part of a type that was just resolved) */
    if (is_same)
        return t;
    made.arguments = {.items = arguments.data(), .count = arguments.size()};
    return make(made);
}

void TypeTable::bind(Type *variable, Type *to)
{
    variable->found = to;
    trail.push_back(variable);
}

void TypeTable::forget_open()
{
    constexpr uint32_t many = 1u << 14;
    if (open_count <= many)
        return;
    open_count = 0;
    trail.resize(0);
    open_types.release();
}

void TypeTable::undo(size_t to)
{
    for (size_t i = trail.size(); i > to; i--)
        trail[i - 1]->found = nullptr;
    trail.resize(to);
}

List<TypeTable::Found> TypeTable::found_since(size_t since)
{
    OwnedArray<Found> found;
    for (size_t i = since; i < trail.size(); i++)
        found.push_back({.variable = trail[i], .to = trail[i]->found});
    return unit.pool.list(found);
}

void TypeTable::find_again(const List<Found> &found)
{
    for (const Found &f : found)
        bind(f.variable, f.to);
}

bool TypeTable::contains(Type *t, const Type *variable)
{
    t = known(t);
    if (t == variable)
        return true;
    if (!t->has_unknown)
        return false;
    if (t->element && contains(t->element, variable))
        return true;
    bool found = false;
    for (Type *argument : t->arguments)
        found = found || contains(argument, variable);
    return found;
}

bool TypeTable::found_older(size_t since, uint32_t serial) const
{
    bool is_found = false;
    for (size_t i = since; i < trail.size(); i++) {
        const Type *variable = trail[i];
        const Type *now = known(variable->found);
        is_found = is_found ||
                   (variable->serial < serial &&
                    (!now->is(Type::Kind::Unknown) || now->serial < serial ||
                     now->unknown != variable->unknown));
    }
    return is_found;
}

/* one of them is what an opaque type stands for, which may be another one: in a
   function that calls itself they may stand for each other */
bool TypeTable::unify_revealed(Type *a, Type *b)
{
    constexpr uint32_t most = 64;
    if (revealed_in_a_row >= most)
        return false;
    revealed_in_a_row++;
    const bool is_same = unify(a, b);
    revealed_in_a_row--;
    return is_same;
}

bool TypeTable::unify(Type *a, Type *b)
{
    a = known(a);
    b = known(b);
    if (a == b)
        return true;
    /* (an unknown of any type is found to be the other one, a number) */
    if (b->is(Type::Kind::Unknown) &&
        (!a->is(Type::Kind::Unknown) || b->unknown == Type::Unknown::Any)) {
        Type *swapped = a;
        a = b;
        b = swapped;
    }
    /* (the older one stands for both: what was asked of it is still that) */
    if (a->is(Type::Kind::Unknown) && b->is(Type::Kind::Unknown) &&
        a->unknown == b->unknown && a->serial < b->serial)
        std::swap(a, b);
    if (a->is(Type::Kind::Unknown)) {
        /* (a function that calls itself: its `impl A` is what is found for it,
           and that the type to be found is that `impl A` says nothing) */
        if (b->is(Type::Kind::Opaque)) {
            Type *own = program.opened_type(b);
            if (own && known(own) == a)
                return true;
            if (own && !known(own)->is_open())
                b = known(own);
        }
        bool fits = !contains(b, a);
        if (a->unknown == Type::Unknown::Integer)
            fits = b->is_integral();
        else if (a->unknown == Type::Unknown::Float)
            fits = b->is_number() && !b->is_integral();
        if (!fits && b->is(Type::Kind::Opaque))
            if (Type *found = program.revealed_type(b))
                return unify_revealed(a, found);
        if (fits)
            bind(a, b);
        return fits;
    }
    if (a->is(Type::Kind::Opaque) != b->is(Type::Kind::Opaque) ||
        (a->is(Type::Kind::Opaque) &&
         (a->function != b->function || a->length != b->length))) {
        if (Type *found = program.revealed_type(a))
            return unify_revealed(found, b);
        if (Type *found = program.revealed_type(b))
            return unify_revealed(a, found);
    }
    /* (an alias's opaque type may be in them) */
    if (!a->has_unknown && !b->has_unknown &&
        ((!a->has_parameter && !b->has_parameter) ||
         !program.has_revealed_types()))
        return false;
    if (a->parameter != b->parameter || a->closure != b->closure ||
        (a->is(Type::Kind::Opaque) && a->length != b->length))
        return false;
    if (a->kind != b->kind || a->adt != b->adt || a->function != b->function ||
        a->trait != b->trait || a->is_mutable != b->is_mutable ||
        a->convention != b->convention ||
        a->arguments.count != b->arguments.count || !same_autos(*a, *b))
        return false;
    if (a->element && !unify(a->element, b->element))
        return false;
    for (uint32_t i = 0; i < a->arguments.count; i++)
        if (!unify(a->arguments[i], b->arguments[i]))
            return false;
    return true;
}

/* ---- spelling ---- */

void TypeTable::write(OwnedArray<char> &out, const char *text)
{
    for (const char *c = text; *c; c++)
        out.push_back(*c);
}

void TypeTable::write(OwnedArray<char> &out, Name name)
{
    for (int i = 0; i < unit.length_of(name); i++)
        out.push_back(unit.text_of(name)[i]);
}

void TypeTable::write_list(List<Type *> list, OwnedArray<char> &out)
{
    for (uint32_t i = 0; i < list.count; i++) {
        if (i)
            write(out, ", ");
        spell(list[i], out);
    }
}

/* a constant that is no number, as an expression */
void TypeTable::spell_parts(const Type &constant, OwnedArray<char> &out)
{
    const Type &of = *constant.element;
    const char *after = "]";
    if (of.is(Type::Kind::Reference) && of.element->is(Type::Kind::Str)) {
        out.push_back('"');
        for (const Type *byte : constant.arguments)
            out.push_back(static_cast<char>(byte->length));
        out.push_back('"');
        return;
    }
    if (of.is(Type::Kind::Reference))
        out.push_back('&');
    if (of.is(Type::Kind::Adt)) {
        const Variant &v =
            of.adt->variants[static_cast<uint32_t>(constant.length)];
        write(out, of.adt->name);
        if (of.adt->is_enum) {
            write(out, "::");
            write(out, v.name);
        }
        if (v.shape == Variant::Shape::Unit)
            return;
        if (v.shape == Variant::Shape::Named) {
            write(out, " { ");
            for (uint32_t i = 0; i < constant.arguments.count; i++) {
                if (i)
                    write(out, ", ");
                write(out, v.fields[i].name);
                write(out, ": ");
                spell(constant.arguments[i], out);
            }
            write(out, " }");
            return;
        }
    }
    if (of.is(Type::Kind::Adt) || of.is(Type::Kind::Tuple)) {
        out.push_back('(');
        after = ")";
    } else if (!of.is(Type::Kind::Reference) ||
               of.element->is(Type::Kind::Slice)) {
        out.push_back('[');
    } else {
        after = "";
    }
    write_list(constant.arguments, out);
    write(out, after);
}

/* '_, '_: which they are is not known */
void TypeTable::write_lifetimes(uint32_t count, OwnedArray<char> &out)
{
    for (uint32_t i = 0; i < count; i++) {
        if (i)
            write(out, ", ");
        write(out, "'_");
    }
}

/* the arguments of a type's path, but for the last ones that are its generics'
   own defaults: Vec<A>, not Vec<A, Global> */
List<Type *> TypeTable::without_defaults(const Type &t)
{
    List<Type *> given = t.arguments;
    while (t.adt && !given.empty()) {
        const uint32_t last = given.count - 1;
        const Generic &g = t.adt->generics[last];
        if (!g.standard || g.constant)
            break;
        Environment before{.arguments = {.items = given.items, .count = last},
                           .module = t.adt->module};
        static_cast<List<Generic> &>(before.inner) = {
            .items = t.adt->generics.items, .count = last};
        if (known(program.convert(*g.standard, before)) != known(given[last]))
            break;
        given.count = last;
    }
    return given;
}

/* `A<u8, Item = u8>` of a `dyn` of it */
void TypeTable::spell_principal(const Type &t, OwnedArray<char> &out)
{
    if (!t.trait)
        return;
    write_module(t.trait->module, out);
    write(out, t.trait->name);
    const uint32_t given = t.trait->generics.count;
    if (t.trait->marker == Marker::Callable && t.arguments.count == 2 &&
        known(t.arguments[0])->is(Type::Kind::Tuple)) {
        out.push_back('(');
        write_list(known(t.arguments[0])->arguments, out);
        out.push_back(')');
        if (known(t.arguments[1])->is_unit())
            return;
        write(out, " -> ");
        spell(t.arguments[1], out);
        return;
    }
    const List<ObjectType> names = program.object_types(*t.trait);
    uint32_t lifetimes = 0;
    if (writes_paths)
        lifetimes = t.trait->generics.lifetimes.count;
    if (lifetimes || !t.arguments.empty())
        out.push_back('<');
    write_lifetimes(lifetimes, out);
    for (uint32_t i = 0; i < t.arguments.count; i++) {
        if (i || lifetimes)
            write(out, ", ");
        if (i >= given) {
            write(out, names[i - given].name);
            write(out, " = ");
        }
        spell(t.arguments[i], out);
    }
    if (lifetimes || !t.arguments.empty())
        out.push_back('>');
}

void TypeTable::spell(const TraitRef &t, OwnedArray<char> &out)
{
    OwnedArray<Type *> given;
    for (uint32_t i = 1; i < t.arguments.count; i++)
        given.push_back(resolve(t.arguments[i], false));
    /* (the default ones are not written) */
    while (!given.empty() && t.trait->generics[given.size() - 1].standard &&
           known(given[given.size() - 1]) == known(t.self()))
        given.pop_back();
    spell(resolve(t.self(), false), out);
    write(out, ": ");
    write(out, t.trait->name);
    if (given.empty())
        return;
    out.push_back('<');
    write_list({.items = given.data(), .count = given.size()}, out);
    out.push_back('>');
}

void TypeTable::spell_paths(Type *t, OwnedArray<char> &out)
{
    writes_paths = true;
    spell(t, out);
    writes_paths = false;
}

void TypeTable::spell_in_crate(Type *t, OwnedArray<char> &out)
{
    omits_own_crate = true;
    spell_paths(t, out);
    omits_own_crate = false;
}

/* a function that has items in its body, a::A<_>::f */
void TypeTable::write_function(const Function &f, OwnedArray<char> &out)
{
    if (!f.impl) {
        write_module(f.module, out);
        if (f.trait) {
            write(out, f.trait->name);
            write(out, "::");
        }
        write(out, f.name);
        return;
    }
    OwnedArray<Type *> open;
    for (uint32_t i = 0; i < f.impl->generics.count; i++)
        open.push_back(unknown());
    Type *self = program.convert(
        *f.impl->self_type,
        {.inner = f.impl->generics,
         .arguments = {.items = open.data(), .count = open.size()},
         .module = f.impl->module});
    if (f.impl->trait) {
        out.push_back('<');
        spell(self, out);
        write(out, " as ");
        write_module(f.impl->trait->module, out);
        write(out, f.impl->trait->name);
        out.push_back('>');
    } else {
        spell(self, out);
    }
    write(out, "::");
    write(out, f.name);
}

/* a constant that is the least or the greatest of its type, as rustc writes it:
   usize::MAX */
static const char *end_of(const Type &t)
{
    const Type &of = *t.element;
    if (!of.is(Type::Kind::Integer) || of.bits > 64)
        return nullptr;
    uint64_t most = UINT64_MAX >> (64 - of.bits);
    if (of.is_signed)
        most >>= 1;
    if (t.length == most)
        return "MAX";
    if (of.is_signed && t.length == ~most)
        return "MIN";
    return nullptr;
}

/* a::b:: */
void TypeTable::write_module(const Module *m, OwnedArray<char> &out)
{
    if (!writes_paths)
        return;
    while (m->is_block && !m->function)
        m = m->parent;
    if (m->function) {
        write_function(*m->function, out);
    } else if (m->parent) {
        write_module(m->parent, out);
        write(out, m->name);
    } else if (omits_own_crate && m == unit.root) {
        return;
    } else {
        unit.write_crate(*m, out);
    }
    write(out, "::");
}

void TypeTable::write_closure(const Type &t, OwnedArray<char> &out)
{
    const ClosureType &c = *t.closure;
    if (writes_paths) {
        if (c.outer) {
            spell(c.outer, out);
        } else if (c.in) {
            spell(c.in, out);
        } else {
            write_module(c.constant->module, out);
            write(out, c.constant->name);
        }
        write(out, "::{{closure}}");
        if (c.is_once)
            write(out, "::{{call_once}}");
        return;
    }
    const Place place = unit.place_of(c.expression->at);
    std::array<char, 32> at{};
    snprintf(at.data(), at.size(), ":%u:%u}", place.line, place.column);
    write(out, "{closure@");
    write(out, unit.path_in_message(*place.source));
    write(out, at.data());
}

void TypeTable::spell(Type *t, OwnedArray<char> &out)
{
    t = known(t);
    switch (t->kind) {
    case Type::Kind::Bool:
        write(out, "bool");
        return;
    case Type::Kind::Character:
        write(out, "char");
        return;
    case Type::Kind::Str:
        write(out, "str");
        return;
    case Type::Kind::Never:
        write(out, "!");
        return;
    case Type::Kind::Integer:
        for (const IntegerName &row : integer_names)
            if (row.bits == t->bits && row.is_signed == t->is_signed &&
                row.is_size == t->is_size)
                write(out, row.name);
        return;
    case Type::Kind::Float:
        if (t->is_half())
            write(out, "f16");
        else if (t->is_quad())
            write(out, "f128");
        else if (t->bits == 32)
            write(out, "f32");
        else
            write(out, "f64");
        return;
    case Type::Kind::Tuple:
        out.push_back('(');
        write_list(t->arguments, out);
        if (t->arguments.count == 1)
            out.push_back(',');
        out.push_back(')');
        return;
    case Type::Kind::Array: {
        out.push_back('[');
        spell(t->element, out);
        write(out, "; ");
        spell(t->arguments[0], out);
        out.push_back(']');
        return;
    }
    case Type::Kind::Constant: {
        std::array<char, 32> value{};
        if (!is_number(*t->element)) {
            spell_parts(*t, out);
            return;
        }
        if (t->element->is(Type::Kind::Bool)) {
            if (t->length)
                write(out, "true");
            else
                write(out, "false");
            return;
        }
        if (t->element->is(Type::Kind::Character))
            snprintf(value.data(), value.size(), "'\\u{%llx}'",
                     static_cast<unsigned long long>(t->length));
        else if (const char *end = end_of(*t))
            snprintf(value.data(), value.size(), "%s::%s",
                     Spelled(*this, t->element).c_str(), end);
        else if (t->element->is_signed)
            snprintf(value.data(), value.size(), "%lld",
                     static_cast<long long>(t->length));
        else
            snprintf(value.data(), value.size(), "%llu",
                     static_cast<unsigned long long>(t->length));
        write(out, value.data());
        return;
    }
    case Type::Kind::Slice:
        out.push_back('[');
        spell(t->element, out);
        out.push_back(']');
        return;
    case Type::Kind::Reference:
        out.push_back('&');
        if (t->is_mutable)
            write(out, "mut ");
        spell(t->element, out);
        return;
    case Type::Kind::Pointer:
        if (t->is_mutable)
            write(out, "*mut ");
        else
            write(out, "*const ");
        spell(t->element, out);
        return;
    case Type::Kind::Adt:
    case Type::Kind::Definition: {
        Name name;
        if (t->adt) {
            name = t->adt->name;
            write_module(t->adt->module, out);
        } else {
            name = t->function->name;
            if (!writes_paths)
                write(out, "fn item ");
            write_module(t->function->module, out);
        }
        for (int i = 0; i < unit.length_of(name); i++)
            out.push_back(unit.text_of(name)[i]);
        uint32_t lifetimes = 0;
        if (writes_paths && t->adt)
            lifetimes = t->adt->generics.lifetimes.count;
        const List<Type *> given = without_defaults(*t);
        if (!given.empty() || lifetimes) {
            out.push_back('<');
            write_lifetimes(lifetimes, out);
            if (lifetimes && !given.empty())
                write(out, ", ");
            write_list(given, out);
            out.push_back('>');
        }
        return;
    }
    case Type::Kind::Function:
        if (t->convention.is_unsafe)
            write(out, "unsafe ");
        if (t->convention.is_unwinding)
            write(out, "extern \"C-unwind\" ");
        else if (t->convention.is_c)
            write(out, "extern \"C\" ");
        write(out, "fn(");
        write_list(t->arguments, out);
        if (t->convention.is_variadic)
            write(out, ", ...");
        out.push_back(')');
        if (!t->element->is_unit()) {
            write(out, " -> ");
            spell(t->element, out);
        }
        return;
    case Type::Kind::Parameter:
        if (t->parameter->from) {
            out.push_back('<');
            spell(t->parameter->from.self(), out);
            write(out, " as ");
            write(out, t->parameter->from.trait->name);
            write(out, ">::");
        }
        write(out, t->parameter->name);
        if (!t->parameter->own.empty()) {
            out.push_back('<');
            write_list(t->parameter->own, out);
            out.push_back('>');
        }
        return;
    case Type::Kind::Closure:
        write_closure(*t, out);
        return;
    case Type::Kind::Object: {
        write(out, "dyn ");
        if (!t->autos.empty()) {
            const Type *principal = without_autos(t);
            for (const Trait *one : t->autos) {
                if (principal->trait && one == t->autos[0])
                    spell_principal(*principal, out);
                if (principal->trait || one != t->autos[0])
                    write(out, " + ");
                write_module(one->module, out);
                write(out, one->name);
            }
            return;
        }
        spell_principal(*t, out);
        return;
    }
    case Type::Kind::Opaque: {
        const List<Path *> &bounds = t->opaque_syntax().bounds;
        write(out, "impl ");
        for (uint32_t i = 0; i < bounds.count; i++) {
            if (i)
                write(out, " + ");
            write(out, bounds[i]->last().name);
        }
        return;
    }
    case Type::Kind::Unknown:
        if (t->unknown == Type::Unknown::Integer)
            write(out, "{integer}");
        else if (t->unknown == Type::Unknown::Float)
            write(out, "{float}");
        else
            write(out, "_");
        return;
    }
}

} // namespace rust

} // extern "C++"
