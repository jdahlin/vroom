/*
 * lower-statics.cpp: the bytes of statics and of constants in memory
 * (reference.items.static, .destructors.scope.const-promotion).
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

bool CrateLowering::ready(Constant &c)
{
    /* (a checker of its own: the crate's is in use by the function being
       lowered, whose annotations it does not touch) */
    if (c.state != Constant::State::Checked) {
        Checker other(program);
        other.check_constant(c);
    }
    return !c.is_refused;
}

void CrateLowering::report_cycle(const Constant &c)
{
    if (c.is_static && c.value) {
        program.unit.error(c.value->at, "E0080",
                           "encountered static that tried to access itself "
                           "during initialization");
        return;
    }
    program.unit.error(c.at, "E0391", "cycle detected when evaluating `%.*s`",
                       program.unit.length_of(c.name),
                       program.unit.text_of(c.name));
}

bool CrateLowering::open(Constant &c)
{
    if (!ready(c))
        return false;
    if (c.is_lowering) {
        report_cycle(c);
        return false;
    }
    c.is_lowering = true;
    return true;
}

void CrateLowering::write_bytes(StaticData &out, uint64_t at, Bits bits,
                                uint64_t size)
{
    constexpr uint32_t bits_per_byte = 8;
    for (uint64_t i = 0; i < size; i++)
        out.bytes[at + i] = static_cast<uint8_t>(bits >> (bits_per_byte * i));
}

/* what tells v of a t at `at` */
void CrateLowering::write_tag(StaticData &out, uint64_t at, Type *t,
                              const Variant &v)
{
    if (!t->adt->is_enum)
        return;
    const Layout &layout = program.layout_of(t);
    if (layout.is_single)
        return;
    if (t->adt->has_wide_tag)
        write_bytes(out, at, v.bits, 2 * sizeof(uint64_t));
    else if (!layout.is_tagless)
        write_bytes(out, at, static_cast<uint64_t>(v.value),
                    codegen::gen::scalar_size(layout.own_tag));
    else if (v.index != layout.largest)
        write_bytes(out, at + layout.tag.offset, layout.value_of(v.index),
                    codegen::gen::scalar_size(layout.tag.scalar));
}

void CrateLowering::write_address(StaticData &out, uint64_t at, Symbol symbol)
{
    out.addresses.push_back({.offset = static_cast<uint32_t>(at),
                             .reference = symbol,
                             .addend = 0,
                             .size = 8,
                             .image_relative = false});
}

/* a constant's data, or nothing if it has none, go to `at` of out */
bool CrateLowering::copy_constant(Symbol constant, StaticData &out, uint64_t at)
{
    cc::RawData data{};
    if (!constant || !object.data(constant, data))
        return true;
    for (uint64_t i = 0; i < data.size; i++)
        out.bytes[at + i] = data.bytes[i];
    for (uint32_t i = 0; i < data.relocation_count; i++) {
        out.addresses.push_back(data.relocations[i]);
        out.addresses[out.addresses.size() - 1].offset +=
            static_cast<uint32_t>(at);
    }
    return true;
}

/* a constant's value is evaluated, whatever it is in */
bool CrateLowering::write_evaluated(Expression &value, Type *t, uint64_t at,
                                    StaticData &out)
{
    const bool is_run = out.is_run, may_fail = out.may_fail;
    out.is_run = true;
    out.may_fail = false;
    bool is_written = write_static(value, t, at, out);
    out.is_run = is_run;
    out.may_fail = may_fail;
    return is_written;
}

/* e names a constant, or not one with a value */
bool CrateLowering::write_constant(Expression &e, Type *t, uint64_t at,
                                   StaticData &out)
{
    Constant *c = e.constant;
    if (c && e.callee) {
        Type *own = program.implementation_of(e.callee);
        if (!own)
            return false;
        /* (one that differs by its impl's arguments is run for them) */
        if (!own->arguments.empty())
            return copy_constant(associated_symbol(own, t), out, at);
        c = own->function->constant;
    }
    if (!c || c->is_static || !open(*c))
        return false;
    bool is_written = write_evaluated(*c->value, t, at, out);
    c->is_lowering = false;
    return is_written;
}

/* a tuple's, an array's or a variant's */
bool CrateLowering::write_fields(Expression &e, Type *t, uint64_t at,
                                 StaticData &out)
{
    const Layout &layout = program.layout_of(t);
    if (t->is(Type::Kind::Array)) {
        uint64_t stride = program.layout_of(t->element).size;
        const size_t addresses = out.addresses.size();
        for (uint64_t i = 0; i < t->length; i++) {
            /* ([x; n]: x's bytes, unless there are addresses among them) */
            if (e.kind == Expression::Kind::Repeat && i &&
                out.addresses.size() == addresses) {
                for (uint64_t k = stride; k < t->length * stride; k++)
                    out.bytes[at + k] = out.bytes[at + k - stride];
                return true;
            }
            Expression *item = e.left;
            if (e.kind == Expression::Kind::Array)
                item = e.items[static_cast<uint32_t>(i)];
            if (!write_static(*item, t->element, at + i * stride, out))
                return false;
        }
        return true;
    }
    uint32_t variant = 0;
    if (e.variant) {
        variant = e.variant->index;
        write_tag(out, at, t, *e.variant);
    }
    const List<FieldLayout> &fields = layout.variants[variant];
    const bool is_union = t->is(Type::Kind::Adt) && t->adt->is_union;
    for (uint32_t i = 0; i < fields.count; i++) {
        Expression *item = nullptr;
        if (e.kind == Expression::Kind::Struct) {
            for (const FieldValue &f : e.fields)
                if (f.name == e.variant->fields[i].name)
                    item = f.value;
        } else if (i < e.items.count) {
            item = e.items[i];
        }
        /* (a union has one of them) */
        if (!item && is_union)
            continue;
        if (!item ||
            !write_static(*item, fields[i].type, at + fields[i].offset, out))
            return false;
    }
    return true;
}

/* e's value as t, after its coercion, at `at` in out; false: it is not one
   that can be written as bytes */
bool CrateLowering::write_static(Expression &e, Type *t, uint64_t at,
                                 StaticData &out)
{
    const uint32_t errors = program.unit.failures();
    const size_t addresses = out.addresses.size();
    if (write_adjusted(e, t, at, out))
        return true;
    if (!out.is_run || program.unit.failures() != errors)
        return false;
    out.addresses.resize(addresses);
    for (uint64_t i = 0; i < program.layout_of(t).size; i++)
        out.bytes[at + i] = 0;
    switch (run(&e, nullptr, t, out, at)) {
    case Evaluation::Done:
        break;
    case Evaluation::NotConstant:
        return false;
    case Evaluation::Overflow:
        /* (it panics where it is) */
        if (out.may_fail)
            return false;
        program.unit.error(program.failure_place(e.at), "E0080",
                           "evaluation of constant value failed");
        break;
    }
    return true;
}

/* ... without running it */
bool CrateLowering::write_adjusted(Expression &e, Type *t, uint64_t at,
                                   StaticData &out)
{
    switch (e.adjustment) {
    case Adjustment::None:
        return write_static_value(e, t, at, out);
    case Adjustment::Unsize: {
        /* (a Box, or a trait object as one of a supertrait) */
        if (t->is(Type::Kind::Adt))
            return false;
        Type *from = e.type->element, *to = t->element;
        program.reach_tails(from, to);
        if (from->is(Type::Kind::Object))
            return false;
        if (to->is(Type::Kind::Object))
            write_address(out, at + 8, table_symbol(from, to));
        else
            write_bytes(out, at + 8, from->length, 8);
        return write_static_value(e, e.type, at, out);
    }
    case Adjustment::FunctionValue: {
        Symbol function = 0;
        if (e.type->is(Type::Kind::Closure))
            function = pointed_closure_symbol(e.type);
        else
            function = function_symbol(e.type);
        out.addresses.push_back({.offset = static_cast<uint32_t>(at),
                                 .reference = function,
                                 .addend = 0,
                                 .size = 8,
                                 .image_relative = false});
        return true;
    }
    default:
        return false;
    }
}

bool CrateLowering::write_static_value(Expression &e, Type *t, uint64_t at,
                                       StaticData &out)
{
    uint64_t size = program.layout_of(t).size;
    Bits bits = 0;
    switch (program.evaluate(e, t, {}, bits)) {
    case Evaluation::Done:
        write_bytes(out, at, bits, size);
        return true;
    case Evaluation::Overflow:
        return false;
    case Evaluation::NotConstant:
        break;
    }
    Symbol address = 0;
    switch (e.kind) {
    case Expression::Kind::Float:
    case Expression::Kind::Negate: {
        const Expression *number = &e;
        if (e.kind == Expression::Kind::Negate)
            number = e.left;
        if (!t->is(Type::Kind::Float) ||
            number->kind != Expression::Kind::Float)
            return false;
        if (t->is_quad()) {
            bits = quad_of(*number);
            if (number != &e)
                bits ^= Bits{1} << (Type::wide_bits - 1);
            write_bytes(out, at, bits, size);
            return true;
        }
        double value = number->floating;
        if (t->bits == 32)
            value = double{number->single};
        if (number != &e)
            value = -value;
        bits = std::bit_cast<uint64_t>(value);
        if (t->bits == 32)
            bits = std::bit_cast<uint32_t>(static_cast<float>(value));
        if (t->is_half())
            bits = half_of(value);
        write_bytes(out, at, bits, size);
        return true;
    }
    case Expression::Kind::String:
    case Expression::Kind::CString:
        write_bytes(out, at + 8, e.text.count, 8);
        address = object.string(e.text);
        break;
    case Expression::Kind::ByteString:
        address = object.string(e.text);
        break;
    case Expression::Kind::Borrow:
        /* (a place has an address of its own: the run finds it) */
        if ((e.is_mutable && !out.is_static) || is_place(*e.left))
            return false;
        address =
            promoted(*e.left, used_type(e.left), out.is_run, e.is_mutable);
        if (!address)
            return false;
        break;
    case Expression::Kind::Path:
        if (e.variant) {
            write_tag(out, at, t, *e.variant);
            return true;
        }
        if (e.known)
            return copy_constant(e.known->value_symbol, out, at);
        if (e.is_known && t->is(Type::Kind::Float)) {
            bits = std::bit_cast<uint64_t>(e.floating);
            if (t->bits == 32)
                bits = std::bit_cast<uint32_t>(e.single);
            if (t->is_half())
                bits = half_of(e.floating);
            if (t->is_quad())
                bits = e.value;
            write_bytes(out, at, bits, size);
            return true;
        }
        return write_constant(e, t, at, out);
    case Expression::Kind::Constant:
        return copy_constant(block_symbol(e), out, at);
    case Expression::Kind::Call:
        if (!e.variant)
            return false;
        return write_fields(e, t, at, out);
    case Expression::Kind::Struct:
        if (e.left)
            return false;
        return write_fields(e, t, at, out);
    case Expression::Kind::Tuple:
    case Expression::Kind::Array:
    case Expression::Kind::Repeat:
        return write_fields(e, t, at, out);
    default:
        return false;
    }
    out.addresses.push_back({.offset = static_cast<uint32_t>(at),
                             .reference = address,
                             .addend = 0,
                             .size = 8,
                             .image_relative = false});
    return true;
}

static void append(OwnedArray<char> &out, const char *text)
{
    for (const char *c = text; *c; c++)
        out.push_back(*c);
}

void resize_to_zeros(StaticData &data, uint64_t size)
{
    data.bytes.assign(size, 0);
}

bool CrateLowering::is_place(const Expression &e)
{
    switch (e.kind) {
    case Expression::Kind::Path:
        return e.local || (e.constant && e.constant->is_static);
    case Expression::Kind::Dereference:
    case Expression::Kind::Field:
    case Expression::Kind::Index:
        return true;
    default:
        return false;
    }
}

/* whether a t may have such a part, and whether t is one itself */
bool CrateLowering::type_has(Type *t, Part part)
{
    if (part == Part::Cell)
        return program.has_cell(t);
    return program.needs_drop(t);
}

bool CrateLowering::type_is(Type *t, Part part)
{
    if (part == Part::Cell)
        return program.is_lang(*t, "unsafe_cell");
    return program.has_destructor(t);
}

/* whether the t at `at` of a constant's data has such a part: None of an
   Option<D> has no destructor to run */
bool CrateLowering::data_has(Type *t, uint64_t at, const cc::RawData &data,
                             Part part)
{
    if (!type_has(t, part))
        return false;
    if (type_is(t, part))
        return true;
    const Layout &layout = program.layout_of(t);
    bool found = false;
    if (t->is(Type::Kind::Array)) {
        const uint64_t stride = program.layout_of(t->element).size;
        for (uint64_t i = 0; i < t->length && !found; i++)
            found = data_has(t->element, at + i * stride, data, part);
        return found;
    }
    const bool has_fields = t->is(Type::Kind::Tuple) ||
                            t->is(Type::Kind::Closure) ||
                            (t->is(Type::Kind::Adt) && !t->adt->is_union);
    if (!has_fields)
        return true;
    uint32_t variant = 0;
    if (t->is(Type::Kind::Adt) && t->adt->is_enum) {
        const uint32_t count = t->adt->variants.count;
        /* (one without bytes has one variant or none) */
        if (layout.size)
            variant = variant_in(t, at, data);
        if (variant >= count)
            return true;
    }
    for (const FieldLayout &f : layout.variants[variant])
        found = found || data_has(f.type, at + f.offset, data, part);
    return found;
}

/* the data of a const { }, which is evaluated once in each instance of the
   function it is in */
Symbol CrateLowering::block_symbol(Expression &e)
{
    ExpressionMore &made = e.add_more(program.unit.pool);
    if (!made.is_evaluated || made.evaluated_for != instance) {
        made.evaluated = evaluated(*e.left, e.type);
        made.evaluated_for = instance;
        made.is_evaluated = true;
    }
    return made.evaluated;
}

/* the data of the constant that e names or is; 0: it is none, or one that has
   no bytes or no value */
Symbol CrateLowering::symbol_named(Expression &e)
{
    if (e.kind == Expression::Kind::Constant)
        return block_symbol(e);
    if (e.kind != Expression::Kind::Path || !e.constant ||
        e.constant->is_static)
        return 0;
    if (!e.callee)
        return constant_symbol(*e.constant);
    Type *own = program.implementation_of(e.callee);
    if (!own)
        return 0;
    return associated_symbol(own, e.type);
}

/* where e's value is among the data of the constant that it is, or is a part
   of; false: it is of none, or that has no known value */
bool CrateLowering::known_data(Expression &e, cc::RawData &data, uint64_t &at)
{
    if (e.kind == Expression::Kind::Path ||
        e.kind == Expression::Kind::Constant) {
        const Symbol symbol = symbol_named(e);
        at = 0;
        if (!symbol)
            return !program.layout_of(e.type).size;
        return object.data(symbol, data);
    }
    if ((e.kind != Expression::Kind::Field &&
         e.kind != Expression::Kind::Index) ||
        e.peeled || e.callee || !known_data(*e.left, data, at))
        return false;
    Type *whole = TypeTable::known(e.left->type);
    if (e.kind == Expression::Kind::Field) {
        at += program.layout_of(whole).variants[0][e.field].offset;
        return true;
    }
    Bits index = 0;
    if (!whole->is(Type::Kind::Array) ||
        program.evaluate(*e.right, program.types.usize, {}, index) !=
            Evaluation::Done ||
        index >= whole->length)
        return false;
    at += static_cast<uint64_t>(index) * program.layout_of(e.type).size;
    return true;
}

/* whether what a struct expression takes from its base has such a part */
bool CrateLowering::base_has(Expression &e, Part part)
{
    cc::RawData data{};
    uint64_t at = 0;
    if (!known_data(*e.left, data, at))
        return value_has(*e.left, part);
    const List<FieldLayout> &fields = program.layout_of(e.type).variants[0];
    bool found = false;
    for (uint32_t i = 0; i < fields.count; i++) {
        bool is_given = false;
        for (const FieldValue &f : e.fields)
            is_given = is_given || f.name == e.variant->fields[i].name;
        found = found ||
                (!is_given &&
                 data_has(fields[i].type, at + fields[i].offset, data, part));
    }
    return found;
}

/* whether e's value has such a part, for all that is known */
bool CrateLowering::value_has(Expression &e, Part part)
{
    Type *t = e.type;
    if (!type_has(t, part) || (t->is(Type::Kind::Array) && !t->length))
        return false;
    if (type_is(t, part) || (t->is(Type::Kind::Adt) && t->adt->is_union))
        return true;
    bool found = false;
    cc::RawData data{};
    uint64_t at = 0;
    switch (e.kind) {
    case Expression::Kind::Path:
        if (!e.constant)
            return !e.variant;
        return !known_data(e, data, at) || data_has(t, at, data, part);
    case Expression::Kind::Constant:
        return value_has(*e.left, part) &&
               (!known_data(e, data, at) || data_has(t, at, data, part));
    case Expression::Kind::Field:
        /* ((None, 4).0) */
        if (!e.peeled &&
            (e.left->kind == Expression::Kind::Tuple ||
             (e.left->kind == Expression::Kind::Call && e.left->variant)))
            return value_has(*e.left->items[e.field], part);
        return !known_data(e, data, at) || data_has(t, at, data, part);
    case Expression::Kind::Index:
        return !known_data(e, data, at) || data_has(t, at, data, part);
    case Expression::Kind::Repeat:
        return value_has(*e.left, part);
    case Expression::Kind::Struct:
        for (const FieldValue &f : e.fields)
            found = found || value_has(*f.value, part);
        return found || (e.left && base_has(e, part));
    case Expression::Kind::Block:
        return !e.block->statements.empty() || !e.block->tail ||
               value_has(*e.block->tail, part);
    case Expression::Kind::Call:
        found = !e.variant;
        break;
    case Expression::Kind::Tuple:
    case Expression::Kind::Array:
        break;
    default:
        return true;
    }
    for (Expression *item : e.items)
        found = found || value_has(*item, part);
    return found;
}

/* whether one e in memory does for all: none is dropped or changed */
bool CrateLowering::is_shareable(Expression &e)
{
    return !value_has(e, Part::Destructor) && !value_has(e, Part::Cell);
}

/* whether &e lives as long as the program in any function
   (reference.destructors.scope.const-promotion): nothing in it is called, may
   panic or is a variable, and no destructor runs behind it */
bool CrateLowering::is_promotable(Expression &e)
{
    if (e.adjustment != Adjustment::None &&
        e.adjustment != Adjustment::Unsize &&
        e.adjustment != Adjustment::FunctionValue)
        return false;
    bool are_parts = true;
    switch (e.kind) {
    case Expression::Kind::Integer:
    case Expression::Kind::Float:
    case Expression::Kind::Bool:
    case Expression::Kind::Character:
    case Expression::Kind::String:
    case Expression::Kind::ByteString:
    case Expression::Kind::CString:
    case Expression::Kind::Constant:
        return true;
    case Expression::Kind::Path:
        return !e.local && !(e.constant && e.constant->is_static);
    case Expression::Kind::Borrow:
        return !e.is_mutable && is_promotable(*e.left) && is_shareable(*e.left);
    case Expression::Kind::Block:
        return e.block->statements.empty() && e.block->tail &&
               is_promotable(*e.block->tail);
    case Expression::Kind::Negate:
    case Expression::Kind::Not:
    case Expression::Kind::Cast:
        return !e.callee && is_promotable(*e.left);
    case Expression::Kind::Field:
        return !e.peeled && is_promotable(*e.left) &&
               !(e.left->type->is(Type::Kind::Adt) &&
                 e.left->type->adt->is_union) &&
               !value_has(*e.left, Part::Destructor);
    case Expression::Kind::Index:
        return !e.peeled && !e.callee && is_promotable(*e.left) &&
               is_promotable(*e.right) && !value_has(*e.left, Part::Destructor);
    case Expression::Kind::Closure:
        return e.type->closure->captures.empty() && !e.type->is_coroutine();
    case Expression::Kind::Binary:
        return !e.callee && is_promotable(*e.left) && is_promotable(*e.right);
    case Expression::Kind::Repeat:
        return is_promotable(*e.left);
    case Expression::Kind::Struct:
        for (const FieldValue &f : e.fields)
            are_parts = are_parts && is_promotable(*f.value);
        /* (the fields taken from a base leave the others to be dropped) */
        return are_parts &&
               (!e.left || (is_promotable(*e.left) &&
                            !value_has(*e.left, Part::Destructor)));
    case Expression::Kind::Call:
        are_parts =
            e.variant || (e.callee && e.callee->function->is_promotable);
        break;
    case Expression::Kind::Tuple:
    case Expression::Kind::Array:
        break;
    default:
        return false;
    }
    for (Expression *item : e.items)
        are_parts = are_parts && is_promotable(*item);
    return are_parts;
}

/* all that a constant is made of, as a key */
static void append_bytes(OwnedArray<char> &out, uint64_t value)
{
    for (const char byte : std::bit_cast<std::array<char, sizeof value>>(value))
        out.push_back(byte);
}

/* is_changed: by what has its address.  Constants that are equal are one, as
   rustc's are: a program may see it, though none may rely on it */
Symbol CrateLowering::constant_data(const StaticData &data, uint32_t align,
                                    bool is_changed)
{
    /* (large ones are seldom equal) */
    constexpr size_t most = 1024;
    if (is_changed || data.bytes.size() > most)
        return numbered_data(data, align, is_changed);
    OwnedArray<char> made;
    append_bytes(made, align);
    append_bytes(made, data.bytes.size());
    for (const uint8_t byte : data.bytes)
        made.push_back(static_cast<char>(byte));
    for (const cc::RawRelocation &address : data.addresses) {
        append_bytes(made, address.offset);
        append_bytes(made, address.reference);
        append_bytes(made, static_cast<uint64_t>(address.addend));
        append_bytes(made, address.size);
        append_bytes(made, static_cast<uint64_t>(address.image_relative));
    }
    const List<char> kept = program.unit.pool.list(made);
    const auto [known, is_new] = constants_by_data.try_emplace(
        common::string_key(kept.items, kept.count), Symbol{0});
    if (is_new)
        known->second = numbered_data(data, align, false);
    return known->second;
}

Symbol CrateLowering::numbered_data(const StaticData &data, uint32_t align,
                                    bool is_changed)
{
    std::array<char, 32> number{};
    snprintf(number.data(), number.size(), ".Lconstant.%u", promoted_count++);
    OwnedArray<char> name;
    append(name, number.data());
    return object.define_data(name, data, align, false, !is_changed);
}

Symbol CrateLowering::promoted(Expression &e, Type *t, bool is_run,
                               bool is_changed)
{
    const Layout &layout = program.layout_of(t);
    /* (what has no bytes needs no memory; one that is dropped or
       changed is not a constant, except in one) */
    if (!layout.size || (!is_run && !is_shareable(e)))
        return 0;
    StaticData data = {};
    data.is_run = is_run || is_promotable(e);
    data.may_fail = !is_run;
    data.is_static = is_changed;
    resize_to_zeros(data, layout.size);
    if (!write_static(e, t, 0, data))
        return 0;
    return constant_data(data, layout.align,
                         is_changed || (is_run && program.has_cell(t)));
}

/* e's value as a t, which must be known now; 0 as constant_symbol() */
Symbol CrateLowering::evaluated(Expression &e, Type *t)
{
    const Layout &layout = program.layout_of(t);
    /* (which is said; what is made of it has no layout) */
    if (program.has_infinite_type) {
        program.unit.hushed++;
        return 0;
    }
    StaticData data = {};
    data.is_run = true;
    resize_to_zeros(data, layout.size);
    const uint32_t errors = program.unit.failures();
    if (!write_static(e, t, 0, data) && program.unit.failures() == errors)
        program.unit.unsupported(e.at, "this expression as a constant's value");
    if (!layout.size)
        return 0;
    return constant_data(data, layout.align);
}

/* the value of c, whose uses are copies of it; 0: it has no bytes, or it is
   none, which is reported */
Symbol CrateLowering::constant_symbol(Constant &c)
{
    if (c.is_written || !open(c))
        return c.symbol;
    program.working_at = c.at;
    program.works_on_constant = true;
    program.has_refused_size = false;
    c.symbol = evaluated(*c.value, c.type);
    c.is_lowering = false;
    c.is_written = true;
    return c.symbol;
}

/* the constants that a constant names are evaluated before it: one of them may
   be of the same impl, whose tree then has the types of its instance; false:
   there were none to evaluate */
bool CrateLowering::evaluate_used(const Checker &by)
{
    bool is_new = false;
    OwnedArray<Type *> used;
    by.used_constants(used);
    for (Type *definition : used) {
        Type *own = program.implementation_of(definition);
        if (!own || own->arguments.empty() || own->value == Type::Value::Known)
            continue;
        is_new = true;
        associated_symbol(own,
                          TypeTable::known(program.signature_of(own).result));
    }
    return is_new;
}

Evaluation CrateLowering::run_checked(Type *own, Type *t, StaticData &out)
{
    Function &f = *own->function;
    const uint32_t errors = program.unit.failures();
    Checker with(program);
    if (!with.check_function(own))
        return Evaluation::Done;
    with.mark_unreached();
    if (evaluate_used(with)) {
        if (program.unit.failures() != errors)
            return Evaluation::Done;
        Checker again(program);
        if (!again.check_function(own))
            return Evaluation::Done;
        again.mark_unreached();
        vir::ContextScope inner;
        make_closures(again);
    } else {
        vir::ContextScope inner;
        make_closures(with);
    }
    if (f.is_being_made) {
        program.unit.unsupported(f.at, "a constant run for its own body");
        return Evaluation::Done;
    }
    f.is_being_made = true;
    /* (its own frame is the run's: what it borrows stays) */
    const Evaluation done = run(f.body->tail, own, t, out, 0);
    f.is_being_made = false;
    return done;
}

/* the value of own, an associated constant of an impl with arguments; that it
   is none is reported */
void CrateLowering::run_associated(Type *own, Type *t, StaticData &out)
{
    constexpr uint32_t deepest = 64;
    Unit &unit = program.unit;
    const Function &f = *own->function;
    if (run_depth >= deepest) {
        if (!is_too_deep)
            unit.error(f.at, nullptr,
                       "reached the recursion limit while evaluating `%.*s`",
                       unit.length_of(f.name), unit.text_of(f.name));
        is_too_deep = true;
        return;
    }
    const uint32_t errors = unit.failures();
    const Type *outer = instance;
    note_asker(own);
    instance = own;
    run_depth++;
    const Evaluation done = run_checked(own, t, out);
    run_depth--;
    instance = outer;
    if (unit.failures() != errors)
        return;
    if (done == Evaluation::NotConstant)
        unit.unsupported(f.body->at, "this expression as a constant's value");
    if (done == Evaluation::Overflow)
        unit.error(program.failure_place(f.body->at), "E0080",
                   "evaluation of constant value failed");
}

Symbol CrateLowering::associated_symbol(Type *own, Type *t)
{
    if (own->arguments.empty())
        return constant_symbol(*own->function->constant);
    if (own->value == Type::Value::Known)
        return own->value_symbol;
    if (own->value == Type::Value::Running) {
        report_cycle(*own->function->constant);
        return 0;
    }
    const Layout &layout = program.layout_of(t);
    StaticData data = {};
    resize_to_zeros(data, layout.size);
    own->value = Type::Value::Running;
    run_associated(own, t, data);
    own->value = Type::Value::Known;
    if (layout.size)
        own->value_symbol = constant_data(data, layout.align);
    return own->value_symbol;
}

void CrateLowering::has_symbol(Constant &a_static, Symbol symbol)
{
    a_static.symbol = symbol;
    while (statics.size() <= symbol)
        statics.push_back(nullptr);
    statics[symbol] = &a_static;
}

Symbol CrateLowering::static_symbol(Constant &c)
{
    if (c.symbol)
        return c.symbol;
    if (c.implementable && c.implementable->implementation) {
        has_symbol(c,
                   static_symbol(*c.implementable->implementation->constant));
        return c.symbol;
    }
    const Layout &layout = program.layout_of(program.constant_type(c));
    OwnedArray<char> name;
    if (c.link_name)
        program.types.write(name, c.link_name);
    else
        mangle_static(program, c, name);
    if (c.is_weak) {
        /* (the static is ours: the address of what has its name) */
        StaticData weak = {};
        resize_to_zeros(weak, layout.size);
        weak.addresses.push_back(
            {.offset = 0,
             .reference = object.declare_function(name, true),
             .addend = 0,
             .size = 8,
             .image_relative = false});
        name.clear();
        mangle_static(program, c, name);
        has_symbol(c,
                   object.define_data(name, weak, layout.align, false, true));
        return c.symbol;
    }
    const uint32_t align = std::max(layout.align, c.placement.align);
    if (c.is_external) {
        has_symbol(c, object.declare_data(name, layout.size, align));
        if (c.placement.is_thread)
            object.make_thread(c.symbol);
        return c.symbol;
    }
    const bool is_constant =
        !c.is_mutable && !c.placement.is_thread && !program.has_cell(c.type);
    StaticData data = {};
    data.is_run = true;
    data.is_static = true;
    resize_to_zeros(data, std::max<uint64_t>(layout.size, 1));
    /* (a constant's data may be asked for: the program has its own) */
    const bool is_ours = c.module->is_compiled(program.unit.root);
    if (!is_constant && !is_ours && library.has(name)) {
        has_symbol(c, object.declare_data(name, layout.size, align));
        if (c.placement.is_thread)
            object.make_thread(c.symbol);
        return c.symbol;
    }
    /* (two of it would be two values) */
    if (!is_constant && library.has_crate(c.module->root()))
        program.unit.unsupported(c.at,
                                 "a static that its crate's object is without");
    const bool is_global =
        c.link_name || c.placement.is_weak ||
        is_for_others(program.unit, *c.module) ||
        (c.visibility.is_public() && c.module->root() == program.unit.root);
    /* (its value may have its own address, but not read it) */
    has_symbol(c, object.begin_data(name, data.bytes.size(), align, is_global,
                                    is_constant));
    place(c.symbol, c.placement);
    if (c.placement.is_thread)
        object.make_thread(c.symbol);
    open_statics.push_back(&c);
    if (!ready(c) || !write_static(*c.value, c.type, 0, data))
        program.unit.unsupported(c.value->at,
                                 "this expression as a static's value");
    open_statics.pop_back();
    object.end_data(c.symbol, data, is_constant);
    return c.symbol;
}

} // namespace rust

} // extern "C++"
