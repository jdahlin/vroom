/*
 * lower-vectors.cpp: core::intrinsics::simd, what it does with a repr(simd)
 * struct.  Such a vector is in memory, as the array that is its field, and
 * each lane is worked on by itself.
 */
module;

#include <array>
#include <stdint.h>
#include <string_view>

#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

using codegen::gen::scalar_type;

static constexpr auto lane_names = std::to_array<LaneIntrinsic>({
    {.name = "add", .does = OnLanes::Each, .each = Intrinsic::WrappingAdd},
    {.name = "sub", .does = OnLanes::Each, .each = Intrinsic::WrappingSubtract},
    {.name = "mul", .does = OnLanes::Each, .each = Intrinsic::WrappingMultiply},
    {.name = "div", .does = OnLanes::Each, .each = Intrinsic::Divide},
    {.name = "rem", .does = OnLanes::Each, .each = Intrinsic::Remainder},
    {.name = "shl", .does = OnLanes::Each, .each = Intrinsic::ShiftLeft},
    {.name = "shr", .does = OnLanes::Each, .each = Intrinsic::ShiftRight},
    {.name = "saturating_add",
     .does = OnLanes::Each,
     .each = Intrinsic::SaturatingAdd},
    {.name = "saturating_sub",
     .does = OnLanes::Each,
     .each = Intrinsic::SaturatingSubtract},
    {.name = "minimum_number_nsz",
     .does = OnLanes::Each,
     .each = Intrinsic::Lesser},
    {.name = "maximum_number_nsz",
     .does = OnLanes::Each,
     .each = Intrinsic::Greater},
    {.name = "bswap", .does = OnLanes::Each, .each = Intrinsic::SwapBytes},
    {.name = "bitreverse",
     .does = OnLanes::Each,
     .each = Intrinsic::ReverseBits},
    {.name = "ctlz", .does = OnLanes::Each, .each = Intrinsic::LeadingZeros},
    {.name = "cttz", .does = OnLanes::Each, .each = Intrinsic::TrailingZeros},
    {.name = "ctpop", .does = OnLanes::Each, .each = Intrinsic::CountOnes},
    {.name = "fabs", .does = OnLanes::Each, .each = Intrinsic::Absolute},
    {.name = "fsqrt", .does = OnLanes::Each, .each = Intrinsic::SquareRoot},
    /* (an address is no more than its bits here) */
    {.name = "cast_ptr", .does = OnLanes::Each, .each = Intrinsic::Same},
    {.name = "expose_provenance",
     .does = OnLanes::Each,
     .each = Intrinsic::Same},
    {.name = "with_exposed_provenance",
     .does = OnLanes::Each,
     .each = Intrinsic::Same},
    {.name = "and", .does = OnLanes::And},
    {.name = "or", .does = OnLanes::Or},
    {.name = "xor", .does = OnLanes::Xor},
    {.name = "neg", .does = OnLanes::Negate},
    {.name = "funnel_shl", .does = OnLanes::FunnelLeft},
    {.name = "funnel_shr", .does = OnLanes::FunnelRight},
    {.name = "ceil", .does = OnLanes::Library, .function = "ceil"},
    {.name = "floor", .does = OnLanes::Library, .function = "floor"},
    {.name = "round", .does = OnLanes::Library, .function = "round"},
    {.name = "round_ties_even", .does = OnLanes::Library, .function = "rint"},
    {.name = "trunc", .does = OnLanes::Library, .function = "trunc"},
    {.name = "fma", .does = OnLanes::Library, .function = "fma"},
    {.name = "relaxed_fma", .does = OnLanes::Library, .function = "fma"},
    {.name = "fsin", .does = OnLanes::Library, .function = "sin"},
    {.name = "fcos", .does = OnLanes::Library, .function = "cos"},
    {.name = "fexp", .does = OnLanes::Library, .function = "exp"},
    {.name = "fexp2", .does = OnLanes::Library, .function = "exp2"},
    {.name = "flog", .does = OnLanes::Library, .function = "log"},
    {.name = "flog2", .does = OnLanes::Library, .function = "log2"},
    {.name = "flog10", .does = OnLanes::Library, .function = "log10"},
    {.name = "eq", .does = OnLanes::Equal},
    {.name = "ne", .does = OnLanes::NotEqual},
    {.name = "lt", .does = OnLanes::Less},
    {.name = "le", .does = OnLanes::LessEqual},
    {.name = "gt", .does = OnLanes::Greater},
    {.name = "ge", .does = OnLanes::GreaterEqual},
    {.name = "cast", .does = OnLanes::Cast},
    {.name = "as", .does = OnLanes::Cast},
    {.name = "insert", .does = OnLanes::Insert},
    {.name = "insert_dyn", .does = OnLanes::Insert},
    {.name = "extract", .does = OnLanes::Extract},
    {.name = "extract_dyn", .does = OnLanes::Extract},
    {.name = "splat", .does = OnLanes::Splat},
    {.name = "shuffle", .does = OnLanes::Shuffle},
    {.name = "gather", .does = OnLanes::Gather},
    {.name = "scatter", .does = OnLanes::Scatter},
    {.name = "masked_load", .does = OnLanes::MaskedLoad},
    {.name = "masked_store", .does = OnLanes::MaskedStore},
    {.name = "select", .does = OnLanes::Select},
    {.name = "select_bitmask", .does = OnLanes::SelectBits},
    {.name = "bitmask", .does = OnLanes::Bitmask},
    {.name = "arith_offset", .does = OnLanes::OffsetEach},
    {.name = "reduce_add_ordered", .does = OnLanes::ReduceAdd},
    {.name = "reduce_add_unordered", .does = OnLanes::ReduceAdd},
    {.name = "reduce_mul_ordered", .does = OnLanes::ReduceMultiply},
    {.name = "reduce_mul_unordered", .does = OnLanes::ReduceMultiply},
    {.name = "reduce_min", .does = OnLanes::ReduceLesser},
    {.name = "reduce_max", .does = OnLanes::ReduceGreater},
    {.name = "reduce_and", .does = OnLanes::ReduceAnd},
    {.name = "reduce_or", .does = OnLanes::ReduceOr},
    {.name = "reduce_xor", .does = OnLanes::ReduceXor},
    {.name = "reduce_all", .does = OnLanes::ReduceAll},
    {.name = "reduce_any", .does = OnLanes::ReduceAny},
});

const LaneIntrinsic *lanes_named(std::string_view name)
{
    for (const LaneIntrinsic &row : lane_names)
        if (row.name == name)
            return &row;
    return nullptr;
}

/* no lanes: t is no vector */
FunctionLowering::Lanes FunctionLowering::lanes_of(Type *t, Value v)
{
    if (!t->is(Type::Kind::Adt) || !t->adt->representation.is_simd)
        return {};
    const Layout &layout = program.layout_of(t);
    if (layout.variants[0].count != 1)
        return {};
    Type *array = layout.variants[0][0].type;
    if (!array->is(Type::Kind::Array))
        return {};
    return {.element = array->element,
            .count = array->length,
            .size = program.layout_of(array->element).size,
            .address = v};
}

Value FunctionLowering::lane_address(const Lanes &of, uint64_t at)
{
    return b.offset(of.address, static_cast<int64_t>(at * of.size));
}

Value FunctionLowering::lane(const Lanes &of, uint64_t at)
{
    return load(of.element, lane_address(of, at));
}

/* the one of a u32's number */
Value FunctionLowering::lane_at(const Lanes &of, Value index)
{
    return b.offset(of.address,
                    combine(Binary::Mul,
                            b.convert(index, Scalar::U32, Scalar::U64),
                            size_constant(of.size)));
}

/* a mask's lane is 0 or all ones */
Value FunctionLowering::is_set(const Lanes &mask, uint64_t at)
{
    return compare_numbers(Compare::Ne, mask.element, lane(mask, at),
                           number(mask.element, 0));
}

Value FunctionLowering::bit_of(Value bytes, uint64_t at)
{
    constexpr uint64_t byte_bits = 8;
    const Value byte = b.convert(
        load_scalar(Scalar::U8,
                    b.offset(bytes, static_cast<int64_t>(at / byte_bits))),
        Scalar::U8, Scalar::U32);
    const Value bit =
        combine(Binary::And, byte,
                b.integer(vir::Type::I32, int64_t{1} << (at % byte_bits)));
    return b.compare(Compare::Ne, bit, b.integer(vir::Type::I32, 0), false);
}

/* the t at one of two addresses to `into`; only that one is read */
void FunctionLowering::choose(Type *t, Value condition, Value yes, Value no,
                              Value into)
{
    Label is_yes = b.label(), is_no = b.label(), end = b.label();
    b.branch_if(condition, is_yes, is_no);
    b.place(is_yes);
    store(t, into, load(t, yes));
    b.branch(end);
    b.place(is_no);
    store(t, into, load(t, no));
    b.branch(end);
    b.place(end);
}

/* ---- the lanes one by one ---- */

Value FunctionLowering::lane_binary(Binary op, Type *t, Value x, Value y)
{
    if (!t->is(Type::Kind::Float))
        return integer_arithmetic(op, t, x, y, nullptr);
    if (t->is_quad())
        return quad_arithmetic(op, x, y);
    if (op == Binary::Rem)
        return arithmetic(Operator::Remainder, t, x, y, t);
    if (t->is_half())
        return half_of_float(
            b.binary(op, single_of_half(x), single_of_half(y), true, false),
            Scalar::F32);
    return b.binary(op, x, y, true, false);
}

/* of[0] and of[1] as one number of twice the bits, shifted by of[2]: its high
   half, or the low one if to the right */
Value FunctionLowering::lane_funnel(bool is_left, Type *t, const Value *of)
{
    Type *bits = types.integer(t->bits, false);
    const Value last = number(bits, t->bits - 1u);
    const Value one = number(bits, 1);
    const Value by =
        integer_arithmetic(Binary::And, bits, of[2], last, nullptr);
    const Value rest = integer_arithmetic(Binary::Sub, bits, last, by, nullptr);
    /* (in two steps: the rest of 0 would be all bits) */
    Value high, low;
    if (is_left) {
        high = shift(Operator::ShiftLeft, bits, of[0], by, bits);
        low = shift(Operator::ShiftRight, bits,
                    shift(Operator::ShiftRight, bits, of[1], one, bits), rest,
                    bits);
    } else {
        high = shift(Operator::ShiftLeft, bits,
                     shift(Operator::ShiftLeft, bits, of[0], one, bits), rest,
                     bits);
        low = shift(Operator::ShiftRight, bits, of[1], by, bits);
    }
    return convert_number(
        integer_arithmetic(Binary::Or, bits, high, low, nullptr), bits, t);
}

Value FunctionLowering::lane_library(const char *name, Type *t, const Value *of,
                                     uint32_t count)
{
    if (t->is_half()) {
        std::array<Value, 3> wider;
        VCHECK(count <= wider.size());
        for (uint32_t i = 0; i < count; i++)
            wider[i] =
                b.convert(single_of_half(of[i]), Scalar::F32, Scalar::F64);
        return half_of_float(lane_library(name, types.f64, wider.data(), count),
                             Scalar::F64);
    }
    constexpr uint32_t single = 32;
    OwnedArray<char> symbol;
    for (const char *c = name; *c; c++)
        symbol.push_back(*c);
    if (t->is_quad()) {
        for (const char c : std::string_view("f128"))
            symbol.push_back(c);
        symbol.push_back('\0');
        std::array<Type *, 3> parameters = {t, t, t};
        return call(b.symbol_address(crate.c_function(symbol.data())),
                    {.items = parameters.data(), .count = count}, t, of, {},
                    nullptr);
    }
    if (t->bits == single)
        symbol.push_back('f');
    symbol.push_back('\0');
    const Scalar s = scalar_of(*t);
    Signature signature;
    signature.result(s);
    for (uint32_t i = 0; i < count; i++)
        signature.parameter(s);
    if (crate.object.is_windows())
        signature.microsoft();
    return b.call(b.symbol_address(crate.c_function(symbol.data())), signature,
                  of, count, s, true);
}

Value FunctionLowering::lane_each(Intrinsic does, Type *t, const Value *of)
{
    switch (does) {
    case Intrinsic::WrappingAdd:
        return lane_binary(Binary::Add, t, of[0], of[1]);
    case Intrinsic::WrappingSubtract:
        return lane_binary(Binary::Sub, t, of[0], of[1]);
    case Intrinsic::WrappingMultiply:
        return lane_binary(Binary::Mul, t, of[0], of[1]);
    case Intrinsic::Divide:
        return lane_binary(Binary::Div, t, of[0], of[1]);
    case Intrinsic::Remainder:
        return lane_binary(Binary::Rem, t, of[0], of[1]);
    case Intrinsic::ShiftLeft:
        return shift(Operator::ShiftLeft, t, of[0], of[1], t);
    case Intrinsic::ShiftRight:
        return shift(Operator::ShiftRight, t, of[0], of[1], t);
    case Intrinsic::SaturatingAdd:
        return call_generic_of("__saturating_add", t, of, {});
    case Intrinsic::SaturatingSubtract:
        return call_generic_of("__saturating_sub", t, of, {});
    case Intrinsic::Lesser:
        return call_generic_of("__lesser", t, of, {});
    case Intrinsic::Greater:
        return call_generic_of("__greater", t, of, {});
    case Intrinsic::SwapBytes:
        return swap_bytes(t, of[0]);
    case Intrinsic::ReverseBits:
        return call_generic_of("__reverse_bits", t, of, {});
    case Intrinsic::LeadingZeros:
    case Intrinsic::TrailingZeros:
    case Intrinsic::CountOnes:
        return convert_number(count_bits(does, t, of[0]), types.u32, t);
    case Intrinsic::Absolute:
        return absolute(t, of[0]);
    case Intrinsic::SquareRoot:
        return square_root(t, of[0]);
    default:
        return of[0];
    }
}

/* a lane of type `made` from the vectors' lanes of type t */
Value FunctionLowering::lane_result(const LaneIntrinsic &row, Type *t,
                                    Type *made, const Value *of, uint32_t count)
{
    Compare how = Compare::Eq;
    switch (row.does) {
    case OnLanes::Each:
        if (row.each == Intrinsic::Same)
            return convert_number(of[0], t, made);
        return lane_each(row.each, t, of);
    case OnLanes::And:
        return lane_binary(Binary::And, t, of[0], of[1]);
    case OnLanes::Or:
        return lane_binary(Binary::Or, t, of[0], of[1]);
    case OnLanes::Xor:
        return lane_binary(Binary::Xor, t, of[0], of[1]);
    case OnLanes::Negate:
        if (t->is(Type::Kind::Float))
            return negate_float(t, of[0]);
        return lane_binary(Binary::Sub, t, number(t, 0), of[0]);
    case OnLanes::FunnelLeft:
    case OnLanes::FunnelRight:
        return lane_funnel(row.does == OnLanes::FunnelLeft, t, of);
    case OnLanes::Library:
        return lane_library(row.function, t, of, count);
    case OnLanes::Cast:
        return cast_number(of[0], t, made);
    case OnLanes::NotEqual:
        how = Compare::Ne;
        break;
    case OnLanes::Less:
        how = Compare::Lt;
        break;
    case OnLanes::LessEqual:
        how = Compare::Le;
        break;
    case OnLanes::Greater:
        how = Compare::Gt;
        break;
    case OnLanes::GreaterEqual:
        how = Compare::Ge;
        break;
    default:
        break;
    }
    const Value holds = compare_numbers(how, t, of[0], of[1]);
    return integer_arithmetic(Binary::Sub, made, number(made, 0),
                              convert_number(holds, types.boolean, made),
                              nullptr);
}

/* ---- of all lanes ---- */

/* begin: what an ordered one starts with */
Value FunctionLowering::reduce(const LaneIntrinsic &row, const Lanes &of,
                               const Value *begin)
{
    Type *t = of.element;
    if (row.does == OnLanes::ReduceAll || row.does == OnLanes::ReduceAny) {
        Binary op = Binary::And;
        if (row.does == OnLanes::ReduceAny)
            op = Binary::Or;
        Value all = is_set(of, 0);
        for (uint64_t i = 1; i < of.count; i++)
            all = combine(op, all, is_set(of, i));
        return all;
    }
    Value made;
    uint64_t first = 0;
    if (begin)
        made = *begin;
    else
        made = lane(of, first++);
    for (uint64_t i = first; i < of.count; i++) {
        const std::array<Value, 2> both = {made, lane(of, i)};
        switch (row.does) {
        case OnLanes::ReduceAdd:
            made = lane_binary(Binary::Add, t, both[0], both[1]);
            break;
        case OnLanes::ReduceMultiply:
            made = lane_binary(Binary::Mul, t, both[0], both[1]);
            break;
        case OnLanes::ReduceAnd:
            made = lane_binary(Binary::And, t, both[0], both[1]);
            break;
        case OnLanes::ReduceOr:
            made = lane_binary(Binary::Or, t, both[0], both[1]);
            break;
        case OnLanes::ReduceXor:
            made = lane_binary(Binary::Xor, t, both[0], both[1]);
            break;
        default: {
            if (t->is(Type::Kind::Float)) {
                Intrinsic does = Intrinsic::Lesser;
                if (row.does == OnLanes::ReduceGreater)
                    does = Intrinsic::Greater;
                made = lane_each(does, t, both.data());
                break;
            }
            Compare how = Compare::Lt;
            if (row.does == OnLanes::ReduceGreater)
                how = Compare::Gt;
            const Value chosen = slot_of(t);
            choose(t, compare_numbers(how, t, both[0], both[1]),
                   spill(t, both[0]), spill(t, both[1]), chosen);
            made = load(t, chosen);
            break;
        }
        }
    }
    return made;
}

/* those that a mask says whether a lane is read or written */
void FunctionLowering::lane_memory(const LaneIntrinsic &row, Type *definition,
                                   const Value *arguments, const Lanes &to)
{
    const List<Type *> &of = definition->arguments;
    const List<Type *> parameters = program.signature_of(definition).parameters;
    switch (row.does) {
    case OnLanes::Gather:
    case OnLanes::Scatter: {
        const Lanes values = lanes_of(of[0], arguments[0]);
        const Lanes pointers = lanes_of(of[1], arguments[1]);
        const Lanes mask = lanes_of(of[2], arguments[2]);
        for (uint64_t i = 0; i < values.count; i++) {
            const Value at = lane(pointers, i);
            if (row.does == OnLanes::Gather)
                choose(values.element, is_set(mask, i), at,
                       lane_address(values, i), lane_address(to, i));
            else
                store_where(values, is_set(mask, i), i, at);
        }
        return;
    }
    default:
        break;
    }
    /* (mask, pointer, vector) */
    const Lanes mask = lanes_of(parameters[0], arguments[0]);
    const Lanes values = lanes_of(parameters[2], arguments[2]);
    for (uint64_t i = 0; i < values.count; i++) {
        const Value at =
            b.offset(arguments[1], static_cast<int64_t>(i * values.size));
        if (row.does == OnLanes::MaskedLoad)
            choose(values.element, is_set(mask, i), at, lane_address(values, i),
                   lane_address(to, i));
        else
            store_where(values, is_set(mask, i), i, at);
    }
}

/* the lane to an address, if the condition holds */
void FunctionLowering::store_where(const Lanes &of, Value condition,
                                   uint64_t at, Value address)
{
    Label stores = b.label(), end = b.label();
    b.branch_if(condition, stores, end);
    b.place(stores);
    store(of.element, address, lane(of, at));
    b.branch(end);
    b.place(end);
}

Value FunctionLowering::lanes_intrinsic(Type *definition,
                                        const Value *arguments, Value into)
{
    constexpr uint64_t byte_bits = 8;
    const LaneIntrinsic &row = *definition->function->lanes;
    const SignatureTypes signature = program.signature_of(definition);
    Type *made_type = signature.result;
    if (!lanes_fit(row, signature) || !numbers_fit(row, signature, arguments))
        return anything(made_type, into);
    const Lanes x = lanes_of(signature.parameters[0], arguments[0]);
    switch (row.does) {
    case OnLanes::Extract:
        if (x.count)
            return load(x.element, lane_at(x, arguments[1]));
        break;
    case OnLanes::ReduceAdd:
    case OnLanes::ReduceMultiply:
    case OnLanes::ReduceLesser:
    case OnLanes::ReduceGreater:
    case OnLanes::ReduceAnd:
    case OnLanes::ReduceOr:
    case OnLanes::ReduceXor:
    case OnLanes::ReduceAll:
    case OnLanes::ReduceAny: {
        const Value *begin = nullptr;
        if (signature.parameters.count > 1)
            begin = &arguments[1];
        if (x.count)
            return reduce(row, x, begin);
        break;
    }
    case OnLanes::Scatter:
    case OnLanes::MaskedStore:
        if (x.count) {
            lane_memory(row, definition, arguments, {});
            return {};
        }
        break;
    case OnLanes::Bitmask: {
        if (!x.count)
            break;
        /* (an integer or an array of bytes: the same, as the low bits are
           first) */
        if (const Value bits = bits_in_registers(x, made_type); bits.id)
            return bits;
        const uint64_t size = program.layout_of(made_type).size;
        const Value made = slot_of(made_type);
        for (uint64_t at = 0; at < size; at++) {
            Value byte = b.integer(vir::Type::I32, 0);
            for (uint64_t bit = 0; bit < byte_bits; bit++) {
                const uint64_t i = at * byte_bits + bit;
                if (i < x.count)
                    byte =
                        combine(Binary::Or, byte,
                                combine(Binary::Shl, is_set(x, i),
                                        b.integer(vir::Type::I32,
                                                  static_cast<int64_t>(bit))));
            }
            store_scalar(Scalar::U8, b.offset(made, static_cast<int64_t>(at)),
                         b.convert(byte, Scalar::U32, Scalar::U8));
        }
        return load(made_type, made);
    }
    default:
        break;
    }
    if (!into.id)
        into = slot_of(made_type);
    if (lanes_in_registers(row, signature, arguments, into))
        return into;
    const Lanes to = lanes_of(made_type, into);
    switch (row.does) {
    case OnLanes::Insert:
        store(made_type, into, arguments[0]);
        store(to.element, lane_at(to, arguments[1]), arguments[2]);
        return into;
    case OnLanes::Splat:
        for (uint64_t i = 0; i < to.count; i++)
            store(to.element, lane_address(to, i), arguments[0]);
        return into;
    case OnLanes::Shuffle: {
        /* (the numbers go on in the second vector) */
        Type *both = types.array(x.element, 2 * x.count);
        const Lanes from{.element = x.element,
                         .count = 2 * x.count,
                         .size = x.size,
                         .address = slot_of(both)};
        const Lanes second = lanes_of(signature.parameters[1], arguments[1]);
        for (uint64_t i = 0; i < x.count; i++) {
            store(x.element, lane_address(from, i), lane(x, i));
            store(x.element, lane_address(from, x.count + i), lane(second, i));
        }
        const Lanes numbers = lanes_of(signature.parameters[2], arguments[2]);
        for (uint64_t i = 0; i < to.count; i++)
            store(to.element, lane_address(to, i),
                  load(to.element, lane_at(from, lane(numbers, i))));
        return into;
    }
    case OnLanes::Gather:
    case OnLanes::MaskedLoad:
        lane_memory(row, definition, arguments, to);
        return into;
    case OnLanes::Select:
    case OnLanes::SelectBits: {
        const Lanes yes = lanes_of(made_type, arguments[1]);
        const Lanes no = lanes_of(made_type, arguments[2]);
        Value bits;
        if (row.does == OnLanes::SelectBits)
            bits = spill(signature.parameters[0], arguments[0]);
        for (uint64_t i = 0; i < to.count; i++) {
            Value condition;
            if (bits.id)
                condition = bit_of(bits, i);
            else
                condition = is_set(x, i);
            choose(to.element, condition, lane_address(yes, i),
                   lane_address(no, i), lane_address(to, i));
        }
        return into;
    }
    case OnLanes::OffsetEach: {
        const Lanes by = lanes_of(signature.parameters[1], arguments[1]);
        const uint64_t size = program.layout_of(x.element->element).size;
        for (uint64_t i = 0; i < to.count; i++)
            store(to.element, lane_address(to, i),
                  b.offset(lane(x, i), combine(Binary::Mul, lane(by, i),
                                               size_constant(size))));
        return into;
    }
    default:
        break;
    }
    const uint32_t count = signature.parameters.count;
    for (uint64_t i = 0; i < to.count; i++) {
        std::array<Value, 3> of;
        for (uint32_t k = 0; k < count; k++)
            of[k] = lane(lanes_of(signature.parameters[k], arguments[k]), i);
        store(to.element, lane_address(to, i),
              lane_result(row, x.element, to.element, of.data(), count));
    }
    return into;
}

} // namespace rust

} // extern "C++"
