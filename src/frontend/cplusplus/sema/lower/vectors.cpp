/*
 * vectors.cpp: vectors.h (ported from vir-build/vectors.cpp and
 * initialize.cpp).
 */
module;

#include <algorithm>
#include <array>
#include <limits>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::scalar_is_float;
using codegen::gen::scalar_is_signed;
using codegen::gen::scalar_type;
using codegen::gen::Value;

bool VectorLowering::refuse(Expression e, const char *what)
{
    lowering.refuse(e.where(), "ext:gnu_vector_size", what);
    return true;
}

Optional<VectorLowering::Vector> VectorLowering::vector(Type type, Value at)
{
    auto shape = type.as_vector();
    auto layout = lowering.context.layout(type);
    if (!shape || !layout)
        return none_value;
    if (is_bool_vector(*shape))
        return Vector{.at = at,
                      .align = layout->alignment,
                      .lane = Scalar::U8,
                      .lanes = shape->lanes(),
                      .step = 1,
                      .size = layout->size,
                      .packed = true};
    if (WideKind half = lowering.wide_kind(shape->element()); is_half(half))
        return Vector{.at = at,
                      .align = layout->alignment,
                      .lane = Scalar::U16,
                      .lanes = shape->lanes(),
                      .step = 2,
                      .size = layout->size,
                      .half = half};
    if (WideKind words = lowering.wide_kind(shape->element());
        is_int128(words) || is_extended(words))
        return Vector{.at = at,
                      .align = layout->alignment,
                      .lane = Scalar::I64,
                      .lanes = shape->lanes(),
                      .step = 16,
                      .size = layout->size,
                      .words = words};
    auto lane = lowering.scalar_of(shape->element());
    if (!lane)
        return none_value;
    return Vector{.at = at,
                  .align = layout->alignment,
                  .lane = *lane,
                  .lanes = shape->lanes(),
                  .step = scalar_bytes(*lane),
                  .size = layout->size};
}

/* (its value is an object of its own: what is evaluated after it changes
   nothing) */
Optional<VectorLowering::Vector> VectorLowering::operand(Expression e)
{
    Value at = lowering.expression(e, b);
    auto held = vector(e.type(), at);
    if (!held)
        refuse(e, "lowering a vector of these elements");
    return held;
}

Optional<VectorLowering::Vector> VectorLowering::operand_or_splat(Expression e)
{
    if (e.kind() != ExpressionKind::Conversion ||
        e.conversion() != ConversionKind::VectorSplat)
        return operand(e);
    auto shape = vector(e.type(), Value{});
    if (!shape || !shape->plain())
        return operand(e);
    Vector made = *shape;
    made.every = lane_value(e.operand(), made);
    return made;
}

/* x, of type `type`, in memory */
VectorLowering::Vector VectorLowering::object(const Vector &x, Type type)
{
    if (!x.every)
        return x;
    Vector made = x;
    made.every = Value{};
    made.at = lowering.temporary(type, b);
    fill_lanes(made, x.every);
    return made;
}

/* ---- registers ---- */

/* the operators of vectors in whole registers: each is false, with nothing
   built, where the function has no instruction for it */
codegen::gen::LaneOperations &VectorLowering::operations()
{
    if (lowering.vectors.is_wasm)
        return wasm_lanes;
    return x64_lanes;
}

codegen::gen::X64LaneOperations VectorLowering::x64_operations() const
{
    uint32_t bytes = 0;
    uint32_t integer_bytes = 0;
    if (lowering.back_end.target() == vir::Target::X8664linux) {
        bytes = lowering.vectors.bytes;
        integer_bytes = lowering.vectors.integer_bytes;
    }
    return {b,
            lowering.back_end,
            bytes,
            integer_bytes,
            lowering.vectors.byte_shuffle,
            !lowering.back_end.is_unoptimized()};
}

/* the x86 register type that holds `bytes`, or Void: the function has none
   so wide */
vir::Type VectorLowering::whole_register(uint64_t bytes) const
{
    /* (without SSE2 there is no vector register to use) */
    if (lowering.back_end.target() != vir::Target::X8664linux ||
        !lowering.vectors.integer_bytes || bytes > lowering.vectors.bytes)
        return vir::Type::Void;
    if (bytes == 16)
        return vir::Type::I64x2;
    if (bytes == 32)
        return vir::Type::I64x4;
    if (bytes == 64)
        return vir::Type::I64x8;
    return vir::Type::Void;
}

/* ... and with the integer instructions of its width: AVX2's, AVX-512BW's */
vir::Type VectorLowering::integer_register(uint64_t bytes) const
{
    if (bytes > lowering.vectors.integer_bytes)
        return vir::Type::Void;
    return whole_register(bytes);
}

void VectorLowering::copy(Value to, uint32_t to_align, Value from,
                          uint32_t from_align, uint64_t size)
{
    /* (a long one is memcpy's) */
    if (to_align >= 8 && from_align >= 8 &&
        size <= uint64_t{4} * lowering.vectors.bytes &&
        operations().copy({.address = to, .align = to_align},
                          {.address = from, .align = from_align}, size))
        return;
    b.copy(to, to_align, from, from_align, size);
}

/* by volatile accesses of the widest word the size is a multiple of (a
   4-byte vector must not touch what follows it) */
void VectorLowering::volatile_copy(Value to, uint32_t to_align, Value from,
                                   uint32_t from_align, uint64_t size)
{
    Scalar word = Scalar::U64;
    uint32_t bytes = 8;
    if (size % 8 != 0) {
        word = Scalar::U32;
        bytes = 4;
    }
    if (size % 4 != 0) {
        word = Scalar::U16;
        bytes = 2;
    }
    if (size % 2 != 0) {
        word = Scalar::U8;
        bytes = 1;
    }
    for (uint64_t at = 0; at < size; at += bytes) {
        auto offset = static_cast<int64_t>(at);
        Value v = b.load({.address = b.offset(from, offset),
                          .scalar = word,
                          .align = alignment_past(from_align, at),
                          .is_volatile = true});
        b.store({.address = b.offset(to, offset),
                 .scalar = word,
                 .align = alignment_past(to_align, at),
                 .is_volatile = true},
                v);
    }
}

/* ---- lanes ---- */

VectorLowering::Value VectorLowering::lane_at(const Vector &x, uint64_t i)
{
    return b.offset(x.at, static_cast<int64_t>(i * x.step));
}

void VectorLowering::copy_lane(const Vector &out, uint64_t i, Value from)
{
    uint32_t align = alignment_past(out.align, i * out.step);
    b.copy(lane_at(out, i), align, from, align, out.step);
}

void VectorLowering::fill_lane(const Vector &out, uint64_t i, Value truth)
{
    Value bits = mask(truth, Scalar::I64);
    lowering.store_wide(lane_at(out, i), bits, bits, false, b);
}

VectorLowering::Value VectorLowering::load_as(const Vector &x, Scalar s,
                                              uint64_t i)
{
    uint64_t at = i * scalar_bytes(s);
    return b.load({.address = b.offset(x.at, static_cast<int64_t>(at)),
                   .scalar = s,
                   .align = alignment_past(x.align, at)});
}

VectorLowering::Value VectorLowering::load(const Vector &x, uint64_t i)
{
    return load_as(x, x.lane, i);
}

void VectorLowering::store(const Vector &x, uint64_t i, Value v)
{
    uint64_t at = i * x.step;
    b.store({.address = b.offset(x.at, static_cast<int64_t>(at)),
             .scalar = x.lane,
             .align = alignment_past(x.align, at)},
            v);
}

VectorLowering::Value VectorLowering::constant(Scalar s, int64_t value)
{
    if (scalar_is_float(s))
        return b.floating(scalar_type(s), static_cast<double>(value));
    return b.integer(scalar_type(s), value);
}

/* an i32 0 or 1 as a lane of all zeros or all ones */
VectorLowering::Value VectorLowering::mask(Value truth, Scalar to)
{
    return b.negate(b.convert(truth, Scalar::I32, to));
}

/* x where the i32 first_wins (0 or 1) is 1, else y: integers */
VectorLowering::Value VectorLowering::choose(Value first_wins, Value x, Value y)
{
    Value all = first_wins;
    if (x.type == vir::Type::I64)
        all = b.convert(all, Scalar::U32, Scalar::I64);
    all = b.negate(all);
    return op(Binary::Xor, y, op(Binary::And, op(Binary::Xor, x, y), all));
}

VectorLowering::Value VectorLowering::word(uint64_t value)
{
    return b.integer(vir::Type::I64, static_cast<int64_t>(value));
}

VectorLowering::Value VectorLowering::op(Binary o, Value x, Value y)
{
    return b.binary(o, x, y, false, false);
}

/* ---- the values only vectors have ---- */

bool VectorLowering::initialize(Expression e, Value at)
{
    switch (e.kind()) {
    case ExpressionKind::Aggregate:
    case ExpressionKind::Unary:
    case ExpressionKind::Binary:
    case ExpressionKind::VectorOperation:
        break;
    case ExpressionKind::Conversion:
        if (e.conversion() == ConversionKind::VectorSplat)
            break;
        /* the same bytes */
        if (e.operand().type().as_vector()) {
            lowering.initialize_object(e.operand(), at, false, b);
            return true;
        }
        if (e.operand().type().is_int128()) {
            lowering.initialize_object(e.operand(), at, false, b);
            return true;
        }
        if (auto from = lowering.scalar_of(e.operand().type())) {
            b.store({.address = at,
                     .scalar = *from,
                     .align = lowering.context.layout(e.type())->alignment},
                    lowering.expression(e.operand(), b));
            return true;
        }
        return refuse(e, "lowering this conversion to a vector");
    default:
        return false;
    }
    auto out = vector(e.type(), at);
    if (!out)
        return refuse(e, "lowering a vector of these elements");
    switch (e.kind()) {
    case ExpressionKind::Aggregate:
        return list(e, *out);
    case ExpressionKind::Unary:
        return unary(e, *out);
    case ExpressionKind::Binary:
        return binary(e, *out);
    case ExpressionKind::Conversion:
        return splat(e, *out);
    default:
        return operation(e, *out);
    }
}

/* the lanes in order, the rest zero */
bool VectorLowering::list(Expression e, const Vector &out)
{
    if (out.packed) {
        Value held = word(0);
        uint32_t i = 0;
        for (Expression lane : e.arguments()) {
            Value bit = b.convert(lowering.expression(lane, b), Scalar::Bool,
                                  Scalar::U64);
            held = op(Binary::Or, held, op(Binary::Shl, bit, word(i++)));
        }
        if (out.lanes > 64)
            return refuse(e, "lowering a boolean vector this wide");
        for (uint32_t k = 0; k < out.size; k++)
            store(out, k,
                  b.convert(op(Binary::Shr, held, word(uint64_t{k} * 8)),
                            Scalar::U64, Scalar::U8));
        return true;
    }
    /* (the lanes that are zero constants are one store of the whole vector:
       a load of it is not forwarded from stores of its lanes) */
    uint32_t given = e.arguments().size();
    bool all_zero = true;
    for (Expression lane : e.arguments()) {
        auto known = lowering.constant(lane);
        all_zero = all_zero && known && !*known;
    }
    if (all_zero || given < out.lanes)
        b.fill(out.at, out.align, 0, out.size);
    if (all_zero)
        return true;
    if (out.words != WideKind::None) {
        uint32_t i = 0;
        for (Expression lane : e.arguments())
            copy_lane(out, i++, lowering.expression(lane, b));
        return true;
    }
    /* (four or two lanes are put together in a register, for the same
       reason) */
    if (out.size == 16 && out.step >= 4 &&
        (lowering.vectors.is_wasm || integer_register(16) != vir::Type::Void)) {
        vir::Type type = vir::Type::I32x4;
        if (out.lane == Scalar::F32)
            type = vir::Type::F32x4;
        else if (out.lane == Scalar::F64)
            type = vir::Type::F64x2;
        else if (out.step == 8)
            type = vir::Type::I64x2;
        Value held = b.splat_lanes(type, constant(out.lane, 0));
        uint32_t i = 0;
        for (Expression lane : e.arguments())
            held = b.insert_lane(type, held, lowering.expression(lane, b), i++);
        b.store_vector(out.at, held, out.align);
        return true;
    }
    uint32_t i = 0;
    for (Expression lane : e.arguments())
        store(out, i++, lane_value(lane, out));
    return true;
}

/* a scalar as the lanes of `out` hold it */
VectorLowering::Value VectorLowering::lane_value(Expression lane,
                                                 const Vector &out)
{
    Value v = lowering.expression(lane, b);
    if (out.half == WideKind::None)
        return v;
    return b.convert(lowering.half_bits(v, false, b), Scalar::I32, Scalar::U16);
}

bool VectorLowering::splat(Expression e, const Vector &out)
{
    Value scalar = lane_value(e.operand(), out);
    if (out.packed) {
        Value all = mask(scalar, Scalar::I32);
        for (uint32_t i = 0; i < out.size; i++) {
            uint32_t rest = out.lanes - i * 8;
            uint32_t kept = 0xff;
            if (rest < 8)
                kept = (1U << rest) - 1;
            store(out, i,
                  op(Binary::And, all, b.integer(vir::Type::I32, kept)));
        }
        return true;
    }
    if (out.words == WideKind::None) {
        fill_lanes(out, scalar);
        return true;
    }
    for (uint32_t i = 0; i < out.lanes; i++)
        copy_lane(out, i, scalar);
    return true;
}

/* the scalar v in every lane of `out` */
void VectorLowering::fill_lanes(const Vector &out, Value v)
{
    if (out.plain() &&
        operations().splat(out.lane_operand(), out.lane, out.lanes, v))
        return;
    for (uint32_t i = 0; i < out.lanes; i++)
        store(out, i, v);
}

/* whether lane `i` is not zero: 0 or 1 */
VectorLowering::Value VectorLowering::nonzero(const Vector &x, uint32_t i)
{
    if (is_extended(x.words))
        return lowering.float_truth(lane_at(x, i), x.words, b);
    if (x.words != WideKind::None) {
        Value low = lowering.wide_word(lane_at(x, i), 0, false, b);
        Value high = lowering.wide_word(lane_at(x, i), 1, false, b);
        return b.compare(Compare::Ne, op(Binary::Or, low, high), word(0),
                         false);
    }
    Value v = load(x, i);
    /* (-0.0 is zero) */
    if (x.half != WideKind::None)
        v = op(Binary::And, v, b.integer(v.type, 0x7fff));
    return b.compare(Compare::Ne, v, constant(x.lane, 0), false);
}

/* [ext:clang_ext_vector_type] to a boolean vector: a bit per lane, set where
   it is not zero */
void VectorLowering::pack(const Vector &out, const Vector &from)
{
    for (uint32_t i = 0; i < out.size; i++) {
        Value byte = b.integer(vir::Type::I32, 0);
        for (uint32_t k = 0; k < 8 && i * 8 + k < out.lanes; k++)
            byte = op(Binary::Or, byte,
                      op(Binary::Shl, nonzero(from, i * 8 + k),
                         b.integer(vir::Type::I32, k)));
        store(out, i, byte);
    }
}

/* ... from one: each lane 0 or 1 */
void VectorLowering::unpack(const Vector &out, const Vector &from)
{
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value byte = load(from, i / 8);
        Value bit = op(Binary::And,
                       op(Binary::Shr, byte, b.integer(vir::Type::I32, i % 8)),
                       b.integer(vir::Type::I32, 1));
        if (out.words != WideKind::None)
            lowering.wide_from_scalar(bit, Scalar::I32, lane_at(out, i),
                                      out.words, b);
        else if (out.half != WideKind::None)
            lowering.half_from_integer(lane_at(out, i), out.half, bit,
                                       Scalar::I32, b);
        else
            store(out, i, b.convert(bit, Scalar::I32, out.lane));
    }
}

/* [ext:clang_convertvector]: each lane converted */
bool VectorLowering::convert(const Vector &out, const Vector &from,
                             Expression e)
{
    if (from.lanes != out.lanes)
        return refuse(e, "lowering this conversion of a vector");
    if (out.packed && from.packed)
        return copy_bytes(out.at, from.at, out.size);
    if (out.packed) {
        pack(out, from);
        return true;
    }
    if (from.packed) {
        unpack(out, from);
        return true;
    }
    if (from.words != WideKind::None || out.words != WideKind::None) {
        words_convert(out, from);
        return true;
    }
    if (from.half != WideKind::None || out.half != WideKind::None)
        return half_convert_lanes(out, from, e);
    if (out.align >= std::min<uint64_t>(8, uint64_t{out.lanes} * out.step) &&
        from.align >= std::min<uint64_t>(8, uint64_t{out.lanes} * from.step) &&
        operations().convert(out.lane_operand(), out.lane, out.lanes,
                             from.lane_operand(), from.lane))
        return true;
    uint32_t code = 0;
    if (lowering.back_end.target() == vir::Target::X8664linux &&
        from.step == 1 && out.step == 2 && !scalar_is_signed(from.lane) &&
        out.size == 16 && integer_register(16) != vir::Type::Void &&
        ::codegen::x64_operator_named("punpcklbw", -1, &code)) {
        /* (punpcklbw reads the low halves: the splat's) */
        Value low = b.splat(b.load(
            {.address = from.at, .scalar = Scalar::U64, .align = from.align}));
        b.store_vector(out.at,
                       b.x86(vir::Type::I64x2, low, b.splat(word(0)), code),
                       out.align);
        return true;
    }
    for (uint32_t i = 0; i < out.lanes; i++)
        store(out, i, b.convert(load(from, i), from.lane, out.lane));
    return true;
}

/* ---- operators ---- */

/* the operation of an operator that is no comparison */
static Optional<codegen::gen::Binary> arithmetic(BinaryOperator op)
{
    using codegen::gen::Binary;
    switch (op) {
    case BinaryOperator::Multiply:
        return Binary::Mul;
    case BinaryOperator::Divide:
        return Binary::Div;
    case BinaryOperator::Remainder:
        return Binary::Rem;
    case BinaryOperator::Add:
        return Binary::Add;
    case BinaryOperator::Subtract:
        return Binary::Sub;
    case BinaryOperator::ShiftLeft:
        return Binary::Shl;
    case BinaryOperator::ShiftRight:
        return Binary::Shr;
    case BinaryOperator::BitAnd:
        return Binary::And;
    case BinaryOperator::BitXor:
        return Binary::Xor;
    case BinaryOperator::BitOr:
        return Binary::Or;
    default:
        return none_value;
    }
}

static codegen::gen::Compare compared(BinaryOperator op)
{
    using codegen::gen::Compare;
    switch (op) {
    case BinaryOperator::Less:
        return Compare::Lt;
    case BinaryOperator::Greater:
        return Compare::Gt;
    case BinaryOperator::LessEqual:
        return Compare::Le;
    case BinaryOperator::GreaterEqual:
        return Compare::Ge;
    case BinaryOperator::NotEqual:
        return Compare::Ne;
    default:
        return Compare::Eq;
    }
}

/* [ext:clang_convertvector] to or from lanes of two words */
void VectorLowering::words_convert(const Vector &out, const Vector &from)
{
    WideKind to = out.wide(), of = from.wide();
    for (uint32_t i = 0; i < out.lanes; i++) {
        if (of != WideKind::None && to != WideKind::None)
            lowering.wide_convert(lane_at(out, i), to, lane_at(from, i), of, b);
        else if (of != WideKind::None)
            store(out, i,
                  lowering.wide_to_scalar(lane_at(from, i), of, out.lane, b));
        else
            lowering.wide_from_scalar(load(from, i), from.lane, lane_at(out, i),
                                      to, b);
    }
}

bool VectorLowering::words_unary(Expression e, const Vector &out,
                                 const Vector &x)
{
    UnaryOperator which = e.unary_operator();
    if (x.words == WideKind::None)
        return refuse(e, "lowering this operator of these vectors");
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value from = lane_at(x, i);
        if (which == UnaryOperator::Plus) {
            copy_lane(out, i, from);
            continue;
        }
        if (which == UnaryOperator::Minus && is_extended(x.words)) {
            lowering.float_negate(lane_at(out, i), from, x.words, b);
            continue;
        }
        if (which == UnaryOperator::Not) {
            fill_lane(out, i,
                      b.compare(Compare::Eq, nonzero(x, i),
                                b.integer(vir::Type::I32, 0), false));
            continue;
        }
        Value low = lowering.wide_word(from, 0, false, b);
        Value high = lowering.wide_word(from, 1, false, b);
        Value all = word(~uint64_t{0});
        Value inverted_low = op(Binary::Xor, low, all);
        Value inverted_high = op(Binary::Xor, high, all);
        if (which == UnaryOperator::Minus) {
            /* (the complement and one) */
            Value carried =
                b.convert(b.compare(Compare::Eq, low, word(0), false),
                          Scalar::U32, Scalar::U64);
            inverted_low = op(Binary::Add, inverted_low, word(1));
            inverted_high = op(Binary::Add, inverted_high, carried);
        }
        lowering.store_wide(lane_at(out, i), inverted_low, inverted_high, false,
                            b);
    }
    return true;
}

/* [ext:gnu_vector_size]: the operator of the two lanes at each place */
bool VectorLowering::words_binary(Expression e, const Vector &out,
                                  const Vector &x, const Vector &y)
{
    BinaryOperator which = e.binary_operator();
    if (x.words == WideKind::None || y.words == WideKind::None ||
        out.words == WideKind::None || x.lanes != out.lanes ||
        y.lanes != out.lanes)
        return refuse(e, "lowering an operator of these vectors");
    bool is_signed = x.words == WideKind::Signed128;
    bool comparison = !arithmetic(which);
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value l = lane_at(x, i);
        Value r = lane_at(y, i);
        if (comparison) {
            fill_lane(out, i,
                      lowering.wide_compare(
                          compared(which), l, r,
                          e.left().type().as_vector()->element(), b));
        } else if (is_extended(x.words)) {
            lowering.float_arithmetic(which, x.words, lane_at(out, i), l, r, b);
        } else if (which == BinaryOperator::ShiftLeft ||
                   which == BinaryOperator::ShiftRight) {
            Value count = b.convert(lowering.wide_word(r, 0, false, b),
                                    Scalar::U64, Scalar::I32);
            lowering.wide_shift(lane_at(out, i),
                                which == BinaryOperator::ShiftLeft, is_signed,
                                l, count, b);
        } else {
            lowering.wide_operation(e, which, is_signed, lane_at(out, i), l, r,
                                    out.words, b);
        }
    }
    return true;
}

/* [ext:clang_convertvector] to or from half lanes */
bool VectorLowering::half_convert_lanes(const Vector &out, const Vector &from,
                                        Expression e)
{
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value at = b.offset(from.at,
                            b.integer(vir::Type::I64, int64_t{i} * from.step));
        Value to =
            b.offset(out.at, b.integer(vir::Type::I64, int64_t{i} * out.step));
        if (from.half != WideKind::None && out.half == from.half) {
            store(out, i, load(from, i));
        } else if (from.half != WideKind::None) {
            if (out.half != WideKind::None || !scalar_is_float(out.lane))
                return refuse(e, "lowering this conversion of a vector");
            Value v = lowering.half_to_float(at, from.half, out.lane, b);
            store(out, i, v);
        } else if (scalar_is_float(from.lane)) {
            lowering.half_from_float(to, out.half, load(from, i), from.lane, b);
        } else {
            lowering.half_from_integer(to, out.half, load(from, i), from.lane,
                                       b);
        }
    }
    return true;
}

bool VectorLowering::unary(Expression e, const Vector &out)
{
    auto held = operand(e.operand());
    if (!held)
        return true;
    const Vector &x = *held;
    UnaryOperator which = e.unary_operator();
    if (x.words != WideKind::None || out.words != WideKind::None)
        return words_unary(e, out, x);
    if (x.packed || out.packed) {
        if (which == UnaryOperator::Plus || which == UnaryOperator::Minus ||
            !x.packed || !out.packed)
            return refuse(e, "lowering this operator of a boolean vector");
        for (uint32_t i = 0; i < out.size; i++) {
            uint32_t rest = out.lanes - i * 8;
            uint32_t kept = 0xff;
            if (rest < 8)
                kept = (1U << rest) - 1;
            store(out, i,
                  op(Binary::Xor, load(x, i), b.integer(vir::Type::I32, kept)));
        }
        return true;
    }
    if (unary_operation(which, out, x))
        return true;
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value v = load(x, i);
        if (x.half != WideKind::None) {
            if (which == UnaryOperator::Minus) {
                v = op(Binary::Xor, v, b.integer(v.type, 0x8000));
            } else if (which == UnaryOperator::Not) {
                Value magnitude = op(Binary::And, v, b.integer(v.type, 0x7fff));
                v = mask(b.compare(Compare::Eq, magnitude, constant(x.lane, 0),
                                   false),
                         out.lane);
            }
            store(out, i, v);
            continue;
        }
        switch (which) {
        case UnaryOperator::Plus:
            break;
        case UnaryOperator::Minus:
            v = b.negate(v);
            break;
        case UnaryOperator::Complement:
            v = op(Binary::Xor, v, b.integer(v.type, -1));
            break;
        case UnaryOperator::Not:
            v = mask(b.compare(Compare::Eq, v, constant(x.lane, 0), false),
                     out.lane);
            break;
        /* (no vector has parts) */
        case UnaryOperator::Real:
        case UnaryOperator::Imag:
            break;
        }
        store(out, i, v);
    }
    return true;
}

VectorLowering::Value VectorLowering::float_lane(Value slot, uint32_t i)
{
    return b.load({.address = b.offset(slot, b.integer(vir::Type::I64, i * 4)),
                   .scalar = Scalar::F32,
                   .align = 4});
}

/* [impl.clang]: the lanes of a half vector operand as floats,
   in a slot: an operation that keeps excess precision unrounded */
VectorLowering::Value VectorLowering::float_lanes(Expression e,
                                                  const Vector &shape)
{
    const auto &assigning = lowering.assignment;
    if (assigning && assigning->operand == e && assigning->right_float)
        return *assigning->right_float;
    Value out = b.slot(uint64_t{shape.lanes} * 4, 16);
    auto put = [&](uint32_t i, Value v) {
        b.store({.address = b.offset(out, b.integer(vir::Type::I64, i * 4)),
                 .scalar = Scalar::F32,
                 .align = 4},
                v);
    };
    bool kept = lowering.excess_precision(shape.half) && excess_operation(e) &&
                !(lowering.common && lowering.common->operand == e);
    if (kept && e.kind() == ExpressionKind::Binary) {
        Value l = float_lanes(e.left(), shape);
        Value r = float_lanes(e.right(), shape);
        auto o = arithmetic(e.binary_operator());
        for (uint32_t i = 0; i < shape.lanes; i++)
            put(i,
                b.binary(*o, float_lane(l, i), float_lane(r, i), true, false));
        return out;
    }
    if (kept) {
        Value v = float_lanes(e.operand(), shape);
        bool minus = e.unary_operator() == UnaryOperator::Minus;
        for (uint32_t i = 0; i < shape.lanes; i++) {
            Value lane = float_lane(v, i);
            if (minus)
                lane = b.negate(lane);
            put(i, lane);
        }
        return out;
    }
    auto held = operand(e);
    if (!held)
        return out;
    for (uint32_t i = 0; i < shape.lanes; i++)
        put(i, lowering.half_to_float(
                   b.offset(held->at, b.integer(vir::Type::I64, i * 2)),
                   shape.half, Scalar::F32, b));
    return out;
}

Optional<VectorLowering::Value> VectorLowering::excess_lanes(Expression e)
{
    auto shape = vector(e.type(), Value{});
    if (!shape || shape->half == WideKind::None ||
        !lowering.excess_precision(shape->half) || !excess_operation(e))
        return none_value;
    return float_lanes(e, *shape);
}

/* an operator of two half vectors: computed in float and rounded, a
   comparison a mask */
bool VectorLowering::half_binary(Expression e, const Vector &out)
{
    auto shape = vector(e.left().type(), Value{});
    if (!shape || shape->lanes != out.lanes)
        return refuse(e, "lowering an operator of these vectors");
    Value l = float_lanes(e.left(), *shape);
    Value r = float_lanes(e.right(), *shape);
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value x = float_lane(l, i);
        Value y = float_lane(r, i);
        if (out.half == WideKind::None) {
            store(out, i,
                  mask(b.compare(compared(e.binary_operator()), x, y, true),
                       out.lane));
            continue;
        }
        auto o = arithmetic(e.binary_operator());
        if (!o)
            return refuse(e, "lowering this operator of these vectors");
        lowering.half_from_float(
            b.offset(out.at, b.integer(vir::Type::I64, i * 2)), out.half,
            b.binary(*o, x, y, true, false), Scalar::F32, b);
    }
    return true;
}

bool VectorLowering::binary(Expression e, const Vector &out)
{
    if (auto operands = e.left().type().as_vector();
        operands && is_half(lowering.wide_kind(operands->element())))
        return half_binary(e, out);
    auto left = operand_or_splat(e.left());
    if (!left)
        return true;
    auto right = operand_or_splat(e.right());
    if (!right)
        return true;
    /* (16 bytes of two objects: VIR's own operations first, which its passes
       know) */
    BinaryOperator which = e.binary_operator();
    if ((out.size != 16 || left->every || right->every) &&
        lane_operation(which, out, *left, *right))
        return true;
    Vector x = object(*left, e.left().type());
    Vector y = object(*right, e.right().type());
    if (x.packed || y.packed || out.packed)
        return packed_binary(e, out, x, y);
    if (x.words != WideKind::None || out.words != WideKind::None)
        return words_binary(e, out, x, y);
    if (x.lanes != out.lanes || y.lanes != out.lanes || x.step != y.step)
        return refuse(e, "lowering an operator of these vectors");
    if (x.step == out.step &&
        ((out.size == 16 && registers(which, out, x, y)) ||
         lane_operation(which, out, x, y) || registers(which, out, x, y)))
        return true;
    auto o = arithmetic(which);
    bool is_signed = scalar_is_signed(x.lane);
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value l = load(x, i);
        Value r = load(y, i);
        if (o)
            store(out, i, b.binary(*o, l, r, is_signed, false));
        else
            store(out, i,
                  mask(b.compare(compared(which), l, r, is_signed), out.lane));
    }
    return true;
}

/* x op y in whole registers; false, with nothing built: not with the
   function's instructions */
bool VectorLowering::lane_operation(BinaryOperator which, const Vector &out,
                                    const Vector &x, const Vector &y)
{
    if (!out.plain() || !x.plain() || !y.plain() || x.step != out.step ||
        x.step != y.step || x.lanes != out.lanes || y.lanes != out.lanes ||
        scalar_is_float(x.lane) != scalar_is_float(y.lane))
        return false;
    if (auto o = arithmetic(which))
        return operations().binary(out.lane_operand(), *o, x.lane, out.lanes,
                                   x.lane_operand(), y.lane_operand());
    return scalar_is_signed(x.lane) == scalar_is_signed(y.lane) &&
           operations().compare(out.lane_operand(), compared(which), x.lane,
                                out.lanes, x.lane_operand(), y.lane_operand());
}

bool VectorLowering::unary_operation(UnaryOperator which, const Vector &out,
                                     const Vector &x)
{
    if (!out.plain() || !x.plain() || x.step != out.step)
        return false;
    switch (which) {
    case UnaryOperator::Minus:
        return operations().negate(out.lane_operand(), x.lane, out.lanes,
                                   x.lane_operand());
    case UnaryOperator::Complement:
        return operations().complement(out.lane_operand(), x.lane, out.lanes,
                                       x.lane_operand());
    case UnaryOperator::Not:
        return operations().compare(out.lane_operand(), Compare::Eq, x.lane,
                                    out.lanes, x.lane_operand(),
                                    {.every = constant(x.lane, 0)});
    default:
        return false;
    }
}

void VectorLowering::instruction(const Vector &out, vir::Type type,
                                 uint32_t code, const Vector &x,
                                 const Vector &y)
{
    Value l = b.load_vector(x.at, type, x.align);
    Value r = l;
    if (y.at.id != x.at.id)
        r = b.load_vector(y.at, type, y.align);
    b.store_vector(out.at, b.x86(type, l, r, code), out.align);
}

/* VIR's operations on 16 bytes (SPEC-vir.md 7.5.2), for each 16 there are */
bool VectorLowering::registers(BinaryOperator which, const Vector &out,
                               const Vector &x, const Vector &y)
{
    auto o = arithmetic(which);
    if (!o || out.size % 16)
        return false;
    bool floating = scalar_is_float(out.lane);
    bool built = false;
    vir::Type type = vir::Type::I64x2;
    if (floating && out.step == 4)
        type = vir::Type::F32x4;
    else if (floating)
        type = vir::Type::F64x2;
    else if (out.step == 4)
        type = vir::Type::I32x4;
    else if (out.step == 2)
        type = vir::Type::I16x8;
    switch (which) {
    case BinaryOperator::Add:
    case BinaryOperator::Subtract:
        built = floating || out.step >= 2;
        break;
    case BinaryOperator::Multiply:
        built = floating || out.step == 4;
        break;
    case BinaryOperator::Divide:
        built = floating;
        break;
    case BinaryOperator::BitAnd:
    case BinaryOperator::BitOr:
    case BinaryOperator::BitXor:
        built = !floating;
        type = vir::Type::I64x2;
        break;
    default:
        break;
    }
    if (!built)
        return false;
    for (uint64_t at = 0; at < out.size; at += 16) {
        auto offset = static_cast<int64_t>(at);
        Value l =
            b.load_vector(b.offset(x.at, offset), type, std::min(x.align, 16U));
        Value r =
            b.load_vector(b.offset(y.at, offset), type, std::min(y.align, 16U));
        b.store_vector(b.offset(out.at, offset), op(*o, l, r),
                       std::min(out.align, 16U));
    }
    return true;
}

/* packed bits: &, |, ^ and the comparisons == and !=, byte by byte */
bool VectorLowering::packed_binary(Expression e, const Vector &out,
                                   const Vector &x, const Vector &y)
{
    BinaryOperator which = e.binary_operator();
    Optional<Binary> o = none_value;
    if (which == BinaryOperator::BitAnd)
        o = Binary::And;
    else if (which == BinaryOperator::BitOr)
        o = Binary::Or;
    else if (which == BinaryOperator::BitXor ||
             which == BinaryOperator::Equal ||
             which == BinaryOperator::NotEqual)
        o = Binary::Xor;
    if (!o || !x.packed || !y.packed || !out.packed)
        return refuse(e, "lowering this operator of boolean vectors");
    for (uint32_t i = 0; i < out.size; i++) {
        Value made = op(*o, load(x, i), load(y, i));
        uint32_t rest = out.lanes - i * 8;
        uint32_t kept = 0xff;
        if (rest < 8)
            kept = (1U << rest) - 1;
        if (which == BinaryOperator::Equal)
            made = op(Binary::Xor, made, b.integer(vir::Type::I32, kept));
        store(out, i, made);
    }
    return true;
}

/* ---- lanes read and written ---- */

VectorLowering::Value VectorLowering::lane_address(Expression e)
{
    Type type = e.left().type();
    Value at = lowering.accessed_address(e.left(), b);
    auto x = vector(type, at);
    if (!x || x->packed) {
        refuse(e, "lowering a lane of this vector");
        return at;
    }
    if (auto known = lowering.constant(e.right()))
        return b.offset(at, *known * static_cast<int64_t>(x->step));
    auto from = lowering.scalar_of(e.right().type());
    Value index = b.convert(lowering.expression(e.right(), b),
                            from.value_or(Scalar::I32), Scalar::I64);
    lowering.check_index(index, word(type.as_vector()->lanes()), true, b);
    return b.offset(at, op(Binary::Mul, index, word(x->step)));
}

VectorLowering::Value VectorLowering::packed_lane(Expression e, Scalar to)
{
    Value at = lowering.address(e.left(), b);
    auto from = lowering.scalar_of(e.right().type());
    Value index = b.convert(lowering.expression(e.right(), b),
                            from.value_or(Scalar::I32), Scalar::U64);
    Value byte =
        b.load({.address = b.offset(at, op(Binary::Shr, index, word(3))),
                .scalar = Scalar::U8,
                .align = 1});
    Value shifted = op(Binary::Shr, b.convert(byte, Scalar::U8, Scalar::U64),
                       op(Binary::And, index, word(7)));
    return b.convert(op(Binary::And, shifted, word(1)), Scalar::U64, to);
}

VectorLowering::Value VectorLowering::bits(Expression e, Scalar to)
{
    Value at = lowering.expression(e, b);
    return b.load({.address = at,
                   .scalar = to,
                   .align = lowering.context.layout(e.type())->alignment});
}

/* ---- the builtins ---- */

/* x86-64: the elementwise builtins of floating-point values that are the
   back end's code */
static const char *stencil_name(VectorOperator op, bool floating)
{
    if (!floating)
        return "";
    switch (op) {
    case VectorOperator::MultiplyAdd:
        return "__builtin_elementwise_fma";
    case VectorOperator::SquareRoot:
        return "__builtin_elementwise_sqrt";
    case VectorOperator::Minimum:
        return "__builtin_elementwise_min";
    case VectorOperator::Maximum:
        return "__builtin_elementwise_max";
    default:
        return "";
    }
}

/* an elementwise builtin of _Float16 scalars, made at `at` by the back
   end's code; false: it has none */
bool VectorLowering::half_scalar(Expression e, Value at)
{
    const char *name = stencil_name(e.vector_operator(), true);
    return *name && X86Builtins(lowering, b).generic(name, e, at);
}

/* whether each lane of the vector `e` is 0 or all ones whatever it is made
   of: a comparison, and the logic of such */
static bool lanes_are_masks(Expression e)
{
    if (!e.type().as_vector())
        return false;
    if (e.kind() == ExpressionKind::Unary)
        return e.unary_operator() == UnaryOperator::Complement &&
               lanes_are_masks(e.operand());
    if (e.kind() != ExpressionKind::Binary)
        return false;
    switch (e.binary_operator()) {
    case BinaryOperator::Less:
    case BinaryOperator::Greater:
    case BinaryOperator::LessEqual:
    case BinaryOperator::GreaterEqual:
    case BinaryOperator::Equal:
    case BinaryOperator::NotEqual:
        return true;
    case BinaryOperator::BitAnd:
    case BinaryOperator::BitXor:
    case BinaryOperator::BitOr:
        return lanes_are_masks(e.left()) && lanes_are_masks(e.right());
    default:
        return false;
    }
}

bool VectorLowering::operation(Expression e, const Vector &out)
{
    VectorOperator which = e.vector_operator();
    if (const char *name =
            stencil_name(which, !out.packed && (scalar_is_float(out.lane) ||
                                                out.half != WideKind::None));
        *name && X86Builtins(lowering, b).generic(name, e, out.at))
        return true;
    bool moves =
        which == VectorOperator::Shuffle || which == VectorOperator::Swizzle;
    Operands from;
    uint32_t count = 0;
    OwnedArray<int64_t> lanes;
    for (Expression given : e.arguments()) {
        if (moves && !given.type().as_vector()) {
            lanes.append(static_cast<int64_t>(given.value().low));
            continue;
        }
        /* [ext:gnu_conditional_omitted]: v ?: w has v twice, evaluated
           once */
        if (which == VectorOperator::Select && count == 1 &&
            given == *e.arguments().begin()) {
            from[count] = from[0];
            count++;
            continue;
        }
        auto held = operand(given);
        if (!held || lowering.failed)
            return true;
        from[count++] = *held;
    }
    if (moves && count == 1)
        from[1] = from[0];
    if (moves)
        return shuffle(e, out, from, lanes);
    if (which == VectorOperator::Logical) {
        b.copy(out.at, out.align, from[0].at, std::min(from[0].align, 16U),
               out.size);
        return true;
    }
    if (which == VectorOperator::Convert)
        return convert(out, from[0], e);
    bool packed = out.packed;
    for (uint32_t k = 0; k < count; k++)
        packed = packed || from[k].packed;
    if (packed)
        return refuse(e, "lowering this operation of a boolean vector");
    if (out.words != WideKind::None || from[0].words != WideKind::None) {
        if (out.words == WideKind::None || from[0].words == WideKind::None)
            return refuse(e, "lowering this elementwise builtin of 16-byte "
                             "lanes");
        for (uint32_t i = 0; which != VectorOperator::Select && i < out.lanes;
             i++) {
            std::array<Value, 3> given{};
            for (uint32_t k = 0; k < count; k++)
                given[k] = lane_at(from[k], i);
            if (!words_elementwise(which, out.words, lane_at(out, i),
                                   {given.data(), count}))
                return refuse(e, "lowering this elementwise builtin of 16-byte "
                                 "lanes");
        }
        if (which != VectorOperator::Select)
            return true;
        bool by_sign =
            (*e.arguments().begin()).type().as_vector()->is_extended();
        for (uint32_t i = 0; i < out.lanes; i++) {
            Value low = lowering.wide_word(lane_at(from[0], i), 0, false, b);
            Value high = lowering.wide_word(lane_at(from[0], i), 1, false, b);
            Value first = b.compare(Compare::Ne, op(Binary::Or, low, high),
                                    word(0), false);
            if (by_sign)
                first = b.compare(Compare::Lt, high, word(0), true);
            std::array<Value, 2> words;
            for (uint32_t k = 0; k < 2; k++)
                words[k] = choose(
                    first, lowering.wide_word(lane_at(from[1], i), k, false, b),
                    lowering.wide_word(lane_at(from[2], i), k, false, b));
            lowering.store_wide(lane_at(out, i), words[0], words[1], false, b);
        }
        return true;
    }
    if (which == VectorOperator::Select) {
        /* [impl.clang]: a lane of an extended vector chooses by its sign
           bit, another by being not zero */
        bool by_sign =
            (*e.arguments().begin()).type().as_vector()->is_extended();
        Scalar as = Scalar::I64;
        if (out.step == 1)
            as = Scalar::I8;
        else if (out.step == 2)
            as = Scalar::I16;
        else if (out.step == 4)
            as = Scalar::I32;
        Compare c = Compare::Ne;
        if (by_sign)
            c = Compare::Lt;
        if (select_registers(out, from, *e.arguments().begin(), c, as))
            return true;
        bool masks = lanes_are_masks(*e.arguments().begin());
        Vector to = out;
        to.lane = as;
        for (uint32_t i = 0; i < out.lanes; i++) {
            Value lane = load_as(from[0], as, i);
            Value first = load_as(from[1], as, i);
            Value second = load_as(from[2], as, i);
            if (masks) {
                store(
                    to, i,
                    op(Binary::Xor, second,
                       op(Binary::And, op(Binary::Xor, first, second), lane)));
                continue;
            }
            /* (signed: the sign bit chooses in unsigned lanes too) */
            store(to, i,
                  choose(b.compare(c, lane, constant(as, 0), true), first,
                         second));
        }
        return true;
    }
    if (elementwise_instruction(which, out, from))
        return true;
    for (uint32_t i = 0; i < out.lanes; i++) {
        std::array<Value, 3> given{};
        for (uint32_t k = 0; k < count; k++)
            given[k] = load(from[k], i);
        auto made =
            elementwise(e, out.lane, given[0], given[1], given[2], count);
        if (!made)
            return true;
        store(out, i, *made);
    }
    return true;
}

/* from[1]'s lanes where from[0]'s, the vector `condition`, are `chosen` to
   zero as `lane`s (signed ones: the sign bit chooses in unsigned lanes too),
   else from[2]'s: (x & m) | (y & ~m), which VIR's passes know as one choice */
bool VectorLowering::select_registers(const Vector &out, const Operands &from,
                                      Expression condition, Compare chosen,
                                      Scalar lane)
{
    const Vector &truth = from[0];
    if (!out.plain() || !truth.plain() || !from[1].plain() ||
        !from[2].plain() || truth.step != out.step ||
        scalar_is_float(truth.lane))
        return false;
    Type mask = condition.type();
    auto &held = operations();
    Vector bits = truth;
    if (!lanes_are_masks(condition)) {
        bits.at = lowering.temporary(mask, b);
        if (!held.compare(bits.lane_operand(), chosen, lane, truth.lanes,
                          truth.lane_operand(), {.every = constant(lane, 0)}))
            return false;
    }
    Vector kept = truth;
    Vector clear = truth;
    kept.at = lowering.temporary(mask, b);
    clear.at = lowering.temporary(mask, b);
    uint64_t lanes = out.size / out.step;
    return held.binary(kept.lane_operand(), Binary::And, lane, lanes,
                       from[1].lane_operand(), bits.lane_operand()) &&
           held.binary(clear.lane_operand(), Binary::Xor, lane, lanes,
                       bits.lane_operand(), {.every = constant(lane, -1)}) &&
           held.binary(clear.lane_operand(), Binary::And, lane, lanes,
                       clear.lane_operand(), from[2].lane_operand()) &&
           held.binary(out.lane_operand(), Binary::Or, lane, lanes,
                       kept.lane_operand(), clear.lane_operand());
}

/* the lanes numbered through both operands; -1: any value */
bool VectorLowering::shuffle(Expression e, const Vector &out,
                             const Operands &from,
                             const OwnedArray<int64_t> &lanes)
{
    if (out.packed || from[0].packed || from[1].packed)
        return refuse(e, "lowering a shuffle of a boolean vector");
    bool in_order = lanes.size() <= from[0].lanes;
    for (uint32_t i = 0; i < lanes.size(); i++)
        in_order = in_order && lanes[i] == int64_t{i};
    if (in_order && out.size == lanes.size() * uint64_t{out.step}) {
        b.copy(out.at, out.align, from[0].at, std::min(from[0].align, 16U),
               out.size);
        return true;
    }
    if (shuffle_instruction(out, from, lanes))
        return true;
    for (uint32_t i = 0; i < lanes.size(); i++) {
        if (lanes[i] < 0) {
            if (out.words != WideKind::None)
                b.fill(lane_at(out, i), 16, 0, 16);
            else
                store(out, i, constant(out.lane, 0));
            continue;
        }
        auto lane = static_cast<uint64_t>(lanes[i]);
        size_t side = 0;
        if (lane >= from[0].lanes) {
            lane -= from[0].lanes;
            side = 1;
        }
        if (out.words != WideKind::None)
            copy_lane(out, i, lane_at(from[side], lane));
        else
            store(out, i, load(from[side], lane));
    }
    /* (a vector of three lanes has a fourth that is no lane) */
    return true;
}

bool VectorLowering::shuffle_instruction(const Vector &out,
                                         const Operands &from,
                                         const OwnedArray<int64_t> &lanes)
{
    constexpr uint32_t MAX = codegen::gen::LaneOperations::SHUFFLE_LANES_MAX;
    if (lanes.size() > MAX || lanes.size() != out.lanes ||
        !out.has_scalar_lanes() || !from[0].has_scalar_lanes() ||
        !from[1].has_scalar_lanes() || from[0].step != out.step ||
        from[1].lanes != from[0].lanes)
        return false;
    std::array<int32_t, MAX> numbered{};
    for (uint32_t i = 0; i < lanes.size(); i++)
        numbered[i] = static_cast<int32_t>(lanes[i]);
    return operations().shuffle(out.lane_operand(), out.step, out.lanes,
                                numbered.data(), from[0].lane_operand(),
                                from[1].lane_operand(),
                                uint64_t{from[0].lanes} * out.step);
}

bool VectorLowering::elementwise_instruction(VectorOperator which,
                                             const Vector &out,
                                             const Operands &from)
{
    if (out.plain() && from[0].plain()) {
        auto &made = operations();
        auto to = out.lane_operand();
        auto x = from[0].lane_operand();
        auto y = from[1].lane_operand();
        if ((which == VectorOperator::Minimum &&
             made.least(to, out.lane, out.lanes, x, y)) ||
            (which == VectorOperator::Maximum &&
             made.greatest(to, out.lane, out.lanes, x, y)) ||
            (which == VectorOperator::Absolute &&
             made.magnitude(to, out.lane, out.lanes, x)) ||
            (which == VectorOperator::AddSaturated &&
             made.saturated(to, false, out.lane, out.lanes, x, y)) ||
            (which == VectorOperator::SubtractSaturated &&
             made.saturated(to, true, out.lane, out.lanes, x, y)) ||
            (which == VectorOperator::PopulationCount &&
             made.population(to, out.lane, out.lanes, x)))
            return true;
    }
    vir::Type type = integer_register(out.size);
    if (type == vir::Type::Void || scalar_is_float(out.lane) || out.step > 2)
        return false;
    bool is_signed = scalar_is_signed(out.lane);
    /* (the least and the largest: of signed words and unsigned bytes
       alone) */
    bool baseline = (out.step == 2) == is_signed;
    size_t wide = out.step - 1;
    auto of_signed = static_cast<size_t>(is_signed);
    static constexpr std::array<const char *, 2> least = {"pminub", "pminsw"};
    static constexpr std::array<const char *, 2> largest = {"pmaxub", "pmaxsw"};
    static constexpr std::array<std::array<const char *, 2>, 2> sums = {
        {{"paddusb", "paddsb"}, {"paddusw", "paddsw"}}};
    static constexpr std::array<std::array<const char *, 2>, 2> differences = {
        {{"psubusb", "psubsb"}, {"psubusw", "psubsw"}}};
    const char *mnemonic = "";
    if (which == VectorOperator::Minimum && baseline)
        mnemonic = least[wide];
    else if (which == VectorOperator::Maximum && baseline)
        mnemonic = largest[wide];
    else if (which == VectorOperator::AddSaturated)
        mnemonic = sums[wide][of_signed];
    else if (which == VectorOperator::SubtractSaturated)
        mnemonic = differences[wide][of_signed];
    uint32_t code = 0;
    if (!*mnemonic || !::codegen::x64_operator_named(mnemonic, -1, &code))
        return false;
    instruction(out, type, code, from[0], from[1]);
    return true;
}

VectorLowering::Value VectorLowering::saturated(Expression e, Scalar s, Value x,
                                                Value y)
{
    bool subtract = e.vector_operator() == VectorOperator::SubtractSaturated;
    Binary o = Binary::Add;
    if (subtract)
        o = Binary::Sub;
    bool is_signed = scalar_is_signed(s);
    /* ([ext:clang_bit_int]: one's own width) */
    uint32_t width = 8 * scalar_bytes(s);
    if (!e.type().as_vector())
        width = lowering.padded_width(e.type()).value_or(width);
    if (width < 64) {
        /* exact in 64 bits, then clamped to the type's range */
        Value wide = b.binary(o, b.convert(x, s, Scalar::I64),
                              b.convert(y, s, Scalar::I64), true, false);
        int64_t high = (int64_t{1} << width) - 1;
        int64_t low = 0;
        if (is_signed) {
            high = (int64_t{1} << (width - 1)) - 1;
            low = -high - 1;
        }
        Value top = b.integer(vir::Type::I64, high);
        Value bottom = b.integer(vir::Type::I64, low);
        wide = choose(b.compare(Compare::Gt, wide, top, true), top, wide);
        wide = choose(b.compare(Compare::Lt, wide, bottom, true), bottom, wide);
        return b.convert(wide, Scalar::I64, s);
    }
    Value made = op(o, x, y);
    if (!is_signed) {
        if (!subtract)
            return choose(b.compare(Compare::Lt, made, x, false), word(~0ULL),
                          made);
        return choose(b.compare(Compare::Lt, x, y, false), word(0), made);
    }
    /* overflow: the operands' signs agree (add) or differ (subtract) and
       the result's is not the first's */
    Value other = op(Binary::Xor, y, made);
    if (subtract)
        other = op(Binary::Xor, x, y);
    Value overflowed = op(Binary::And, op(Binary::Xor, x, made), other);
    Value bound =
        op(Binary::Xor, b.binary(Binary::Shr, x, word(63), true, false),
           b.integer(vir::Type::I64, std::numeric_limits<int64_t>::max()));
    return choose(b.compare(Compare::Lt, overflowed, word(0), true), bound,
                  made);
}

/* the high (left) or low (right) half of x:y shifted by z, "taken modulo
   the bit width" */
VectorLowering::Value VectorLowering::funnel(bool right, Scalar s, Value x,
                                             Value y, Value z)
{
    uint32_t width = 8 * scalar_bytes(s);
    Value all = word(~uint64_t{0} >> (64 - width));
    Value high = op(Binary::And, b.convert(x, s, Scalar::I64), all);
    Value low = op(Binary::And, b.convert(y, s, Scalar::I64), all);
    Value by = op(Binary::And, b.convert(z, s, Scalar::I64), word(width - 1));
    Value inverse = op(Binary::Sub, word(width - 1), by);
    Value joined;
    Value kept = high;
    if (right) {
        /* (in two shifts: by the width, a shift has no value) */
        joined = op(Binary::Or, op(Binary::Shr, low, by),
                    op(Binary::Shl, op(Binary::Shl, high, word(1)), inverse));
        kept = low;
    } else {
        joined = op(Binary::Or, op(Binary::Shl, high, by),
                    op(Binary::Shr, op(Binary::Shr, low, word(1)), inverse));
    }
    joined = op(Binary::And, joined, all);
    return b.convert(
        choose(b.compare(Compare::Ne, by, word(0), false), joined, kept),
        Scalar::I64, s);
}

/* the C math library's function of double that `op` is */
static std::string_view math_function(VectorOperator op)
{
    static constexpr std::array<std::string_view, 30> functions{
        "floor",     "ceil",     "trunc", "rint",  "nearbyint", "round",
        "roundeven", "sin",      "cos",   "tan",   "asin",      "acos",
        "atan",      "sinh",     "cosh",  "tanh",  "exp",       "exp2",
        "exp10",     "log",      "log2",  "log10", "pow",       "atan2",
        "fmod",      "copysign", "fmax",  "fmin",  "fmaximum",  "fminimum"};
    return functions[static_cast<size_t>(op) -
                     static_cast<size_t>(VectorOperator::Floor)];
}

/* the least or the greatest of the __int128 (`kind`) at x and y, or their
   saturated sum or difference, made at `at`; false: another operation */
bool VectorLowering::integer_elementwise(VectorOperator which, WideKind kind,
                                         Value at, Value x, Value y)
{
    bool is_signed = kind == WideKind::Signed128;
    std::array<Value, 2> l, r, made;
    for (uint32_t k = 0; k < 2; k++) {
        l[k] = lowering.wide_word(x, k, false, b);
        r[k] = lowering.wide_word(y, k, false, b);
    }
    if (which == VectorOperator::Minimum || which == VectorOperator::Maximum) {
        Compare chooses = Compare::Lt;
        if (which == VectorOperator::Maximum)
            chooses = Compare::Gt;
        Type integer = Type::fundamental(FundamentalType::UnsignedInt128);
        if (is_signed)
            integer = Type::fundamental(FundamentalType::Int128);
        Value first = lowering.wide_compare(chooses, x, y, integer, b);
        lowering.store_wide(at, choose(first, l[0], r[0]),
                            choose(first, l[1], r[1]), false, b);
        return true;
    }
    bool adds = which == VectorOperator::AddSaturated;
    if (!adds && which != VectorOperator::SubtractSaturated)
        return false;
    /* (the carry or the borrow of the low words) */
    Binary o = Binary::Sub;
    if (adds)
        o = Binary::Add;
    made[0] = op(o, l[0], r[0]);
    Value carried = b.compare(Compare::Lt, l[0], r[0], false);
    if (adds)
        carried = b.compare(Compare::Lt, made[0], l[0], false);
    made[1] =
        op(o, op(o, l[1], r[1]), b.convert(carried, Scalar::U32, Scalar::U64));
    std::array<Value, 2> end;
    Value passes;
    if (is_signed) {
        /* (past the end on the first operand's side: its sign repeated is
           the low word, that with the sign bit turned over the high one) */
        Value changed = op(Binary::And, op(Binary::Xor, l[1], made[1]),
                           op(Binary::Xor, l[1], r[1]));
        if (adds)
            changed = op(Binary::And, op(Binary::Xor, l[1], made[1]),
                         op(Binary::Xor, r[1], made[1]));
        passes = b.compare(Compare::Lt, changed, word(0), true);
        Value sign =
            b.negate(b.convert(b.compare(Compare::Lt, l[1], word(0), true),
                               Scalar::U32, Scalar::I64));
        end[0] = op(Binary::Xor, sign, word(~uint64_t{0}));
        end[1] = op(Binary::Xor, sign, word(~uint64_t{0} >> 1));
    } else {
        /* (the high words decide unless they are equal) */
        Value equal = b.compare(Compare::Eq, l[1], r[1], false);
        Value low = carried;
        passes = b.compare(Compare::Lt, l[1], r[1], false);
        end[0] = end[1] = word(0);
        if (adds) {
            equal = b.compare(Compare::Eq, made[1], l[1], false);
            passes = b.compare(Compare::Lt, made[1], l[1], false);
            /* (the high words' sum is the first one's: the second is zero,
               or all ones and a carry) */
            low = b.compare(Compare::Ne, r[1], word(0), false);
            end[0] = end[1] = word(~uint64_t{0});
        }
        passes = op(Binary::Or, passes, op(Binary::And, equal, low));
    }
    lowering.store_wide(at, choose(passes, end[0], made[0]),
                        choose(passes, end[1], made[1]), false, b);
    return true;
}

bool VectorLowering::words_elementwise(VectorOperator which, WideKind kind,
                                       Value at, CheckedSpan<const Value> given)
{
    if (kind == WideKind::X87 ||
        (kind == WideKind::Binary128 &&
         lowering.context.float_format(FundamentalType::LongDouble) ==
             common::FloatFormat::Binary128))
        return long_double_elementwise(which, kind, at, given);
    return is_int128(kind) && given.size() == 2 &&
           integer_elementwise(which, kind, at, given[0], given[1]);
}

bool VectorLowering::words_scalar(Expression e, Value at)
{
    std::array<Value, 3> given{};
    uint32_t count = 0;
    for (Expression argument : e.arguments()) {
        if (argument.type().as_vector()) {
            auto x = operand(argument);
            return !x || words_reduction(e, *x, at);
        }
        given[count++] = lowering.expression(argument, b);
    }
    return words_elementwise(e.vector_operator(), lowering.wide_kind(e.type()),
                             at, {given.data(), count});
}

/* __builtin_reduce_add and the others: the first lane, then each of the rest
   with what is made so far */
bool VectorLowering::words_reduction(Expression e, const Vector &x, Value at)
{
    VectorOperator lane = VectorOperator::Minimum;
    BinaryOperator which = BinaryOperator::Add;
    switch (e.vector_operator()) {
    case VectorOperator::ReduceAdd:
        break;
    case VectorOperator::ReduceMultiply:
        which = BinaryOperator::Multiply;
        break;
    case VectorOperator::ReduceAnd:
        which = BinaryOperator::BitAnd;
        break;
    case VectorOperator::ReduceOr:
        which = BinaryOperator::BitOr;
        break;
    case VectorOperator::ReduceXor:
        which = BinaryOperator::BitXor;
        break;
    case VectorOperator::ReduceMaximum:
        lane = VectorOperator::Maximum;
        [[fallthrough]];
    case VectorOperator::ReduceMinimum:
        which = BinaryOperator::Less;
        break;
    default:
        return false;
    }
    Value made = b.slot(16, 16);
    b.copy(at, 16, x.at, 16, 16);
    for (uint32_t i = 1; i < x.lanes; i++) {
        std::array<Value, 2> given{at, lane_at(x, i)};
        if (which != BinaryOperator::Less)
            lowering.wide_operation(e, which, false, made, given[0], given[1],
                                    x.words, b);
        else if (!words_elementwise(lane, x.words, made, {given.data(), 2}))
            return false;
        b.copy(at, 16, made, 16, 16);
    }
    return true;
}

/* ... of long doubles, in x87's format or in binary128 */
bool VectorLowering::long_double_elementwise(VectorOperator which,
                                             WideKind kind, Value at,
                                             CheckedSpan<const Value> given)
{
    std::string_view function;
    if (which >= VectorOperator::Floor && which < VectorOperator::Canonicalize)
        function = math_function(which);
    else if (which == VectorOperator::MultiplyAdd)
        function = "fma";
    else if (which == VectorOperator::Minimum)
        function = "fmin";
    else if (which == VectorOperator::Maximum)
        function = "fmax";
    else if (which == VectorOperator::SquareRoot)
        function = "sqrt";
    else if (which != VectorOperator::Absolute)
        return false;
    if (which == VectorOperator::SquareRoot && kind == WideKind::X87) {
        b.x87(vir::Type::Void, at, given[0],
              vir::x87_operand(vir::X87Op::SquareRoot));
        return true;
    }
    if (which == VectorOperator::Absolute) {
        /* (the sign is bit 15 of the second word, binary128's bit 63) */
        uint64_t rest = 0x7fff;
        if (kind == WideKind::Binary128)
            rest = INT64_MAX;
        Value x = given[0];
        Value high =
            op(Binary::And, lowering.wide_word(x, 1, false, b), word(rest));
        lowering.store_wide(at, lowering.wide_word(x, 0, false, b), high, false,
                            b);
        return true;
    }
    std::array<char, 16> name{};
    memcpy(name.data(), function.data(), function.size());
    name[function.size()] = 'l';
    codegen::gen::Signature signature;
    signature.result(lowering.wide_passing(kind, true));
    Symbol library =
        lowering.back_end.declared_function(name.data(), function.size() + 1);
    OwnedArray<Lowering::WideOperand> operands;
    for (Value x : given)
        operands.append({.kind = kind, .value = x});
    (void)lowering.helper_call(b.symbol_address(library.reference()),
                               {operands.data(), operands.size()}, signature,
                               none_value, kind, at, b);
    return true;
}

/* one lane of the C math library's: the call of its function of float or
   double */
VectorLowering::Value VectorLowering::math_call(VectorOperator op, Scalar s,
                                                Value x, Value y)
{
    std::string_view function = math_function(op);
    std::array<char, 16> name{};
    size_t length = function.size();
    memcpy(name.data(), function.data(), length);
    if (s == Scalar::F32)
        name[length++] = 'f';
    uint32_t count = 1;
    if (op >= VectorOperator::Power)
        count = 2;
    codegen::gen::Signature signature;
    signature.result(s);
    std::array<Value, 2> given{x, y};
    for (uint32_t i = 0; i < count; i++)
        signature.parameter(s);
    Symbol library = lowering.back_end.library_function({name.data(), length});
    return b.call(b.symbol_address(library.reference()), signature,
                  given.data(), count, s, true);
}

Optional<VectorLowering::Value> VectorLowering::elementwise(Expression e,
                                                            Scalar s, Value x,
                                                            Value y, Value z,
                                                            uint32_t count)
{
    bool is_signed = scalar_is_signed(s);
    if (scalar_is_float(s)) {
        if (e.vector_operator() >= VectorOperator::Floor &&
            e.vector_operator() < VectorOperator::Canonicalize)
            return math_call(e.vector_operator(), s, x, y);
        switch (e.vector_operator()) {
        case VectorOperator::Minimum:
        case VectorOperator::Maximum:
        case VectorOperator::ReduceMinimum:
        case VectorOperator::ReduceMaximum: {
            /* the lane that is a number, when the other is none */
            if (s != Scalar::F32 && s != Scalar::F64)
                break;
            Compare wins = Compare::Lt;
            if (e.vector_operator() == VectorOperator::ReduceMaximum ||
                e.vector_operator() == VectorOperator::Maximum)
                wins = Compare::Gt;
            Value first = op(Binary::Or, b.compare(wins, x, y, true),
                             b.compare(Compare::Ne, y, y, true));
            vir::Type bits = vir::Type::I64;
            if (s == Scalar::F32)
                bits = vir::Type::I32;
            return b.bitcast(
                choose(first, b.bitcast(x, bits), b.bitcast(y, bits)),
                codegen::gen::scalar_type(s));
        }
        case VectorOperator::Absolute:
            return b.absolute(x);
        case VectorOperator::SquareRoot:
            return b.square_root(x);
        case VectorOperator::MultiplyAdd:
            /* (x86-64's instruction is an extension's; the library's is a
               call) */
            if (lowering.back_end.target() != vir::Target::X8664linux)
                return b.fused_multiply_add(x, y, z);
            break;
        default:
            break;
        }
        refuse(e, "lowering a floating-point elementwise builtin");
        return none_value;
    }
    BuiltinCode code(b, lowering.back_end.target());
    BuiltinOperand of{.value = x, .scalar = s};
    switch (e.vector_operator()) {
    case VectorOperator::Minimum:
    case VectorOperator::ReduceMinimum:
        return choose(b.compare(Compare::Lt, x, y, is_signed), x, y);
    case VectorOperator::Maximum:
    case VectorOperator::ReduceMaximum:
        return choose(b.compare(Compare::Gt, x, y, is_signed), x, y);
    case VectorOperator::Absolute: {
        if (!is_signed)
            return x;
        int64_t sign_bit = 31;
        if (x.type == vir::Type::I64)
            sign_bit = 63;
        Value sign =
            b.binary(Binary::Shr, x, b.integer(x.type, sign_bit), true, false);
        return op(Binary::Sub, op(Binary::Xor, x, sign), sign);
    }
    case VectorOperator::AddSaturated:
    case VectorOperator::SubtractSaturated:
        return saturated(e, s, x, y);
    /* (a narrow lane wraps in its own width) */
    case VectorOperator::ReduceAdd:
    case VectorOperator::ReduceMultiply: {
        Binary o = Binary::Add;
        if (e.vector_operator() == VectorOperator::ReduceMultiply)
            o = Binary::Mul;
        Scalar held = Scalar::I32;
        if (x.type == vir::Type::I64)
            held = Scalar::I64;
        return b.convert(op(o, x, y), held, s);
    }
    case VectorOperator::ReduceAnd:
        return op(Binary::And, x, y);
    case VectorOperator::ReduceOr:
        return op(Binary::Or, x, y);
    case VectorOperator::ReduceXor:
        return op(Binary::Xor, x, y);
    case VectorOperator::PopulationCount:
        return code.bits(BuiltinId::Popcountg, of, s);
    case VectorOperator::BitReverse:
        return code.bits(BuiltinId::Bitreverseg, of, s);
    case VectorOperator::LeadingZeros:
        if (count == 2)
            return code.bits_or(BuiltinId::Clzg, of, y, s);
        return code.bits(BuiltinId::Clzg, of, s);
    case VectorOperator::TrailingZeros:
        if (count == 2)
            return code.bits_or(BuiltinId::Ctzg, of, y, s);
        return code.bits(BuiltinId::Ctzg, of, s);
    case VectorOperator::FunnelLeft:
        return funnel(false, s, x, y, z);
    case VectorOperator::FunnelRight:
        return funnel(true, s, x, y, z);
    default:
        refuse(e, "lowering this elementwise builtin");
        return none_value;
    }
}

/* __builtin_reduce_and, _or and _xor of packed bits */
Optional<VectorLowering::Value>
VectorLowering::packed_reduction(Expression e, const Vector &x)
{
    VectorOperator which = e.vector_operator();
    if (x.lanes > 64 || (which != VectorOperator::ReduceAnd &&
                         which != VectorOperator::ReduceOr &&
                         which != VectorOperator::ReduceXor)) {
        refuse(e, "lowering this reduction of a boolean vector");
        return none_value;
    }
    Value held = word(0);
    for (uint32_t i = 0; i < x.size; i++)
        held =
            op(Binary::Or, held,
               op(Binary::Shl, b.convert(load(x, i), Scalar::U8, Scalar::U64),
                  word(uint64_t{i} * 8)));
    Value all = word(~uint64_t{0} >> (64 - x.lanes));
    held = op(Binary::And, held, all);
    if (which == VectorOperator::ReduceAnd)
        return b.compare(Compare::Eq, held, all, false);
    if (which == VectorOperator::ReduceOr)
        return b.compare(Compare::Ne, held, word(0), false);
    for (uint32_t shift = 32; shift; shift /= 2)
        held = op(Binary::Xor, held, op(Binary::Shr, held, word(shift)));
    return b.convert(op(Binary::And, held, word(1)), Scalar::U64, Scalar::I32);
}

VectorLowering::Value VectorLowering::scalar(Expression e)
{
    auto to = lowering.scalar_of(e.type());
    Value none = b.integer(vir::Type::I32, 0);
    if (!to) {
        refuse(e, "lowering a vector builtin of this type");
        return none;
    }
    if (const char *name =
            stencil_name(e.vector_operator(), scalar_is_float(*to));
        *name)
        if (auto made = X86Builtins(lowering, b).generic(name, e, none_value))
            return *made;
    none = constant(*to, 0);
    std::array<Value, 3> given{};
    uint32_t count = 0;
    for (Expression argument : e.arguments()) {
        if (!argument.type().as_vector()) {
            given[count++] = lowering.expression(argument, b);
            continue;
        }
        auto x = operand(argument);
        if (!x)
            return none;
        if (x->words != WideKind::None) {
            refuse(e, "lowering a reduction of __int128 lanes");
            return none;
        }
        if (x->packed) {
            auto made = packed_reduction(e, *x);
            if (!made)
                return none;
            return b.convert(*made, Scalar::I32, *to);
        }
        Value folded = load(*x, 0);
        for (uint32_t i = 1; i < x->lanes; i++) {
            auto next = elementwise(e, x->lane, folded, load(*x, i), folded, 2);
            if (!next)
                return none;
            folded = *next;
        }
        return folded;
    }
    return elementwise(e, *to, given[0], given[1], given[2], count)
        .value_or(none);
}

/* [expr.ass]/1, /6: the right operand, then the object, then of E1 op= E2
   E1's value and the operation, whose result is apart from the object until
   it is whole */
Value Lowering::assign_vector(Expression e, FunctionBuilder &b)
{
    Expression object = e.assigned_object();
    ObjectLayout layout = *context.layout(object.type());
    VectorLowering code(*this, b);
    Expression given = e.assigned_operand();
    /* [impl.clang]: a half vector's compound operand kept in
       float */
    Optional<Value> right_float;
    Value right;
    if (e.compound_operator())
        right_float = code.excess_lanes(given);
    if (right_float)
        right = b.integer(vir::Type::Ptr, 0);
    else
        right = expression(given, b);
    Value left = accessed_address(object, b);
    uint32_t alignment = alignment_of(object, layout.alignment);
    Value assigned = right;
    if (!(e.assigned_value() == e.assigned_operand())) {
        Optional<Value> old_left;
        if (e.compound_operator()) {
            old_left = temporary(object.type(), b);
            if (object.type().is_volatile())
                code.volatile_copy(*old_left, layout.alignment, left, alignment,
                                   layout.size);
            else
                code.copy(*old_left, layout.alignment, left, alignment,
                          layout.size);
        }
        Restore<Optional<AssignmentState>> active(
            assignment, AssignmentState{.operand = e.assigned_operand(),
                                        .right = right,
                                        .old_left = old_left,
                                        .right_float = right_float});
        assigned = expression(e.assigned_value(), b);
    }
    if (object.type().is_volatile())
        code.volatile_copy(left, alignment, assigned, layout.alignment,
                           layout.size);
    else
        code.copy(left, alignment, assigned, layout.alignment, layout.size);
    return left;
}

/* ---- how a vector is passed ---- */

bool Lowering::vector_passed_as(VectorType vector, bool atomic, bool result,
                                codegen::gen::Passing &out) const
{
    using Lane = codegen::gen::VectorShape::Lane;
    auto layout = context.layout(vector.type());
    if (!layout)
        return false;
    /* [impl.clang]: one long double is passed as itself; more, which LLVM
       puts in the x87 stack where AVX is on, in memory always here */
    if (WideKind kind = wide_kind(vector.element());
        is_extended(kind) && !atomic) {
        if (layout->size == 16)
            out = wide_passing(kind, result);
        else
            out = codegen::gen::PassingRules::in_memory(
                {.size = layout->size,
                 .align = layout->alignment,
                 .natural_align = layout->alignment},
                result);
        return true;
    }
    auto scalar = scalar_of(vector.element());
    Lane lane = Lane::Integer;
    if (is_bool_vector(vector))
        lane = Lane::Bit;
    else if (vector.element().is_int128())
        lane = Lane::Int128;
    else if (scalar == Scalar::F64)
        lane = Lane::Double;
    else if (!scalar || scalar_is_float(*scalar))
        lane = Lane::Floating;
    const codegen::gen::VectorShape shape = {
        .size = layout->size,
        .align = layout->alignment,
        .lanes = static_cast<uint32_t>(vector.lanes()),
        .lane = lane};
    if (!atomic)
        return passing_rules().vector(shape, result, out);
    /* (one lane of integers is LLVM's integer: not yet) */
    auto element = context.layout(vector.element());
    if (lane == Lane::Integer && element && element->size == layout->size)
        return false;
    return passing_rules().atomic_vector(shape, result, out);
}

} // namespace cplusplus::sema

} // extern "C++"
