/*
 * lower-statics.cpp: the bytes of statics and of constants in memory
 * (reference.items.static, .destructors.scope.const-promotion).
 */
#include <stdio.h>

#include <algorithm>
#include <array>
#include <bit>

#include "lower.h"

namespace rust
{

bool CrateLowering::ready(Constant &c)
{
    /* (a checker of its own: the crate's is in use by the function being
       lowered, whose annotations it does not touch) */
    if (c.state == Constant::State::Checked)
        return true;
    Checker other(program);
    return other.check_constant(c);
}

bool CrateLowering::open(Constant &c)
{
    if (!ready(c))
        return false;
    if (c.is_lowering) {
        program.unit.error(
            c.at, "E0391", "cycle detected when evaluating `%.*s`",
            program.unit.length_of(c.name), program.unit.text_of(c.name));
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

/* e names a constant, or not one with a value */
bool CrateLowering::write_constant(Expression &e, Type *t, uint64_t at,
                                   StaticData &out)
{
    Constant *c = e.constant;
    if (c && e.callee) {
        const Type *own = program.implementation_of(e.callee);
        /* (one that differs by its impl's arguments is a function's
           result) */
        if (!own || !own->arguments.empty())
            return false;
        c = own->function->constant;
    }
    if (!c || c->is_static || !open(*c))
        return false;
    /* (a constant is evaluated, whatever it is in) */
    const bool is_run = out.is_run;
    out.is_run = true;
    bool is_written = write_static(*c->value, t, at, out);
    out.is_run = is_run;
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
        for (uint64_t i = 0; i < t->length; i++) {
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
        if (t->adt->is_enum && !layout.is_tagless)
            write_bytes(out, at, static_cast<uint64_t>(e.variant->value),
                        codegen::gen::scalar_size(t->adt->tag));
    }
    const List<FieldLayout> &fields = layout.variants[variant];
    for (uint32_t i = 0; i < fields.count; i++) {
        Expression *item = nullptr;
        if (e.kind == Expression::Kind::Struct) {
            for (const FieldValue &f : e.fields)
                if (f.name == e.variant->fields[i].name)
                    item = f.value;
        } else if (i < e.items.count) {
            item = e.items[i];
        }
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
    const uint32_t errors = program.unit.errors;
    const size_t addresses = out.addresses.size();
    if (write_adjusted(e, t, at, out))
        return true;
    if (!out.is_run || program.unit.errors != errors)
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
        program.unit.error(e.at, "E0080",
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
    case Adjustment::Unsize:
        write_bytes(out, at + 8, e.type->element->length, 8);
        return write_static_value(e, e.type, at, out);
    case Adjustment::FunctionValue: {
        Symbol function = 0;
        if (e.type->is(Type::Kind::Closure))
            function = closure_symbol(e.type);
        else
            function = function_symbol(e.type);
        out.addresses.append({.offset = static_cast<uint32_t>(at),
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
        double value = number->floating;
        if (number != &e)
            value = -value;
        bits = std::bit_cast<uint64_t>(value);
        if (t->bits == 32)
            bits = std::bit_cast<uint32_t>(static_cast<float>(value));
        write_bytes(out, at, bits, size);
        return true;
    }
    case Expression::Kind::String:
        write_bytes(out, at + 8, e.text.count, 8);
        address = object.string(e.text);
        break;
    case Expression::Kind::ByteString:
        address = object.string(e.text);
        break;
    case Expression::Kind::Borrow:
        if (e.is_mutable)
            return false;
        address = promoted(*e.left, used_type(e.left), out.is_run);
        if (!address)
            return false;
        break;
    case Expression::Kind::Path:
        if (e.variant) {
            if (t->adt->is_enum && !program.layout_of(t).is_tagless)
                write_bytes(out, at, static_cast<uint64_t>(e.variant->value),
                            codegen::gen::scalar_size(t->adt->tag));
            return true;
        }
        if (e.is_known && t->is(Type::Kind::Float)) {
            bits = std::bit_cast<uint64_t>(e.floating);
            if (t->bits == 32)
                bits = std::bit_cast<uint32_t>(static_cast<float>(e.floating));
            write_bytes(out, at, bits, size);
            return true;
        }
        return write_constant(e, t, at, out);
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
    out.addresses.append({.offset = static_cast<uint32_t>(at),
                          .reference = address,
                          .addend = 0,
                          .size = 8,
                          .image_relative = false});
    return true;
}

static void append(OwnedArray<char> &out, const char *text)
{
    for (const char *c = text; *c; c++)
        out.append(*c);
}

static void resize_to_zeros(StaticData &data, uint64_t size)
{
    data.bytes.resize(size);
    for (uint8_t &b : data.bytes)
        b = 0;
}

Symbol CrateLowering::promoted(Expression &e, Type *t, bool is_run)
{
    const Layout &layout = program.layout_of(t);
    /* (what has no bytes needs no memory) */
    if (!layout.size)
        return 0;
    StaticData data;
    data.is_run = is_run;
    resize_to_zeros(data, layout.size);
    if (!write_static(e, t, 0, data))
        return 0;
    std::array<char, 32> number{};
    snprintf(number.data(), number.size(), ".Lconstant.%u", promoted_count++);
    OwnedArray<char> name;
    append(name, number.data());
    return object.define_data(name, data, layout.align, false, true);
}

Symbol CrateLowering::static_symbol(Constant &c)
{
    if (c.symbol)
        return c.symbol;
    const Unit &unit = program.unit;
    const Layout &layout = program.layout_of(program.constant_type(c));
    OwnedArray<char> name;
    if (c.keeps_name)
        for (int i = 0; i < unit.length_of(c.name); i++)
            name.append(unit.text_of(c.name)[i]);
    else
        mangle_static(program, c, name);
    if (c.is_external) {
        c.symbol = object.declare_data(name, layout.size, layout.align);
        return c.symbol;
    }
    StaticData data;
    data.is_run = true;
    resize_to_zeros(data, std::max<uint64_t>(layout.size, 1));
    if (!ready(c) || !write_static(*c.value, c.type, 0, data))
        program.unit.unsupported(c.value->at,
                                 "this expression as a static's value");
    c.symbol = object.define_data(name, data, layout.align,
                                  c.visibility.is_public() || c.keeps_name,
                                  !c.is_mutable);
    return c.symbol;
}

} // namespace rust
