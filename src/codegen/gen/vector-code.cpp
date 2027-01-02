/*
 * vector-code.cpp: include/codegen/vector-code.h.
 */
#include <algorithm>
#include <stdint.h>

#include "codegen/vector-code.h"

import vir;

namespace codegen::gen
{

Vector vector_shape(uint32_t lanes, Scalar scalar, WideKind wide, bool packed,
                    uint64_t size, uint32_t align)
{
    Vector made{.align = align, .lane = scalar, .lanes = lanes, .size = size};
    if (packed) {
        made.lane = Scalar::U8;
        made.packed = true;
    } else if (is_half(wide)) {
        made.lane = Scalar::U16;
        made.half = wide;
    } else if (wide != WideKind::None) {
        made.lane = Scalar::I64;
        made.words = wide;
    }
    made.step = scalar_size(made.lane);
    if (made.words != WideKind::None)
        made.step = 16;
    return made;
}

/* the alignment of what is `offset` past an address aligned to `align` */
static uint32_t alignment_past(uint32_t align, uint64_t offset)
{
    if (!offset)
        return align;
    return static_cast<uint32_t>(
        std::min<uint64_t>(align, offset & (~offset + 1)));
}

X64LaneOperations VectorCode::x64_operations(bool is_optimized) const
{
    uint32_t bytes = 0;
    uint32_t integer_bytes = 0;
    if (target == vir::Target::X8664linux) {
        bytes = registers.bytes;
        integer_bytes = registers.integer_bytes;
    }
    return {b, bytes, integer_bytes, registers.byte_shuffle, is_optimized};
}

/* the x86 register type that holds `bytes`, or Void: the function has none
   so wide */
vir::Type VectorCode::whole_register(uint64_t bytes) const
{
    /* (without SSE2 there is no vector register to use) */
    if (target != vir::Target::X8664linux || !registers.integer_bytes ||
        bytes > registers.bytes)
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
vir::Type VectorCode::integer_register(uint64_t bytes) const
{
    if (bytes > registers.integer_bytes)
        return vir::Type::Void;
    return whole_register(bytes);
}

void VectorCode::copy(Value to, uint32_t to_align, Value from,
                      uint32_t from_align, uint64_t size)
{
    /* (a long one is memcpy's) */
    if (to_align >= 8 && from_align >= 8 &&
        size <= uint64_t{16} * registers.bytes &&
        operations().copy({.address = to, .align = to_align},
                          {.address = from, .align = from_align}, size))
        return;
    b.copy(to, to_align, from, from_align, size);
}

/* by accesses of the widest word the size is a multiple of (a 4-byte vector must not touch what follows it), volatile
   where the object is */
void VectorCode::volatile_copy(const Place &to, const Place &from,
                               uint64_t size)
{
    if (size > vir::VOLATILE_COPY_BYTES) {
        b.copy(to.address, to.align, from.address, from.align, size, true);
        return;
    }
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
        Value v = b.load({.address = b.offset(from.address, offset),
                          .scalar = word,
                          .align = alignment_past(from.align, at),
                          .is_volatile = from.is_volatile});
        b.store({.address = b.offset(to.address, offset),
                 .scalar = word,
                 .align = alignment_past(to.align, at),
                 .is_volatile = to.is_volatile},
                v);
    }
}

Value VectorCode::lane_at(const Vector &x, uint64_t i)
{
    return b.offset(x.at, static_cast<int64_t>(i * x.step));
}

void VectorCode::copy_lane(const Vector &out, uint64_t i, Value from)
{
    uint32_t align = alignment_past(out.align, i * out.step);
    b.copy(lane_at(out, i), align, from, align, out.step);
}

void VectorCode::fill_lane(const Vector &out, uint64_t i, Value truth)
{
    Value bits = mask(truth, Scalar::I64);
    wide().store(lane_at(out, i), bits, bits, false);
}

Value VectorCode::load_as(const Vector &x, Scalar s, uint64_t i)
{
    uint64_t at = i * scalar_size(s);
    return b.load({.address = b.offset(x.at, static_cast<int64_t>(at)),
                   .scalar = s,
                   .align = alignment_past(x.align, at)});
}

Value VectorCode::load(const Vector &x, uint64_t i)
{
    return load_as(x, x.lane, i);
}

void VectorCode::store(const Vector &x, uint64_t i, Value v)
{
    uint64_t at = i * x.step;
    b.store({.address = b.offset(x.at, static_cast<int64_t>(at)),
             .scalar = x.lane,
             .align = alignment_past(x.align, at)},
            v);
}

Value VectorCode::constant(Scalar s, int64_t value)
{
    if (scalar_is_float(s))
        return b.floating(scalar_type(s), static_cast<double>(value));
    return b.integer(scalar_type(s), value);
}

/* an i32 0 or 1 as a lane of all zeros or all ones */
Value VectorCode::mask(Value truth, Scalar to)
{
    return b.negate(b.convert(truth, Scalar::I32, to));
}

/* x where the i32 first_wins (0 or 1) is 1, else y: integers */
Value VectorCode::choose(Value first_wins, Value x, Value y)
{
    Value all = first_wins;
    if (x.type == vir::Type::I64)
        all = b.convert(all, Scalar::U32, Scalar::I64);
    all = b.negate(all);
    return op(Binary::Xor, y, op(Binary::And, op(Binary::Xor, x, y), all));
}

Value VectorCode::word(uint64_t value)
{
    return b.integer(vir::Type::I64, static_cast<int64_t>(value));
}

Value VectorCode::op(Binary o, Value x, Value y)
{
    return b.binary(o, x, y, false, false);
}

void VectorCode::splat(const Vector &out, Value lane)
{
    if (out.plain() &&
        operations().splat(out.lane_operand(), out.lane, out.lanes, lane))
        return;
    if (out.packed) {
        Value all = mask(lane, Scalar::I32);
        for (uint32_t i = 0; i < out.size; i++)
            store(out, i,
                  op(Binary::And, all,
                     b.integer(vir::Type::I32, out.lanes_of_byte(i))));
        return;
    }
    for (uint32_t i = 0; i < out.lanes; i++) {
        if (out.words != WideKind::None)
            copy_lane(out, i, lane);
        else
            store(out, i, lane);
    }
}

/* whether lane `i` is not zero: 0 or 1 */
Value VectorCode::nonzero(const Vector &x, uint32_t i)
{
    if (is_extended(x.words))
        return wide().to_scalar(lane_at(x, i), x.words, Scalar::Bool);
    if (x.words != WideKind::None) {
        Value low = wide().word(lane_at(x, i), 0, false);
        Value high = wide().word(lane_at(x, i), 1, false);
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
void VectorCode::pack(const Vector &out, const Vector &from)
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
void VectorCode::unpack(const Vector &out, const Vector &from)
{
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value byte = load(from, i / 8);
        Value bit = op(Binary::And,
                       op(Binary::Shr, byte, b.integer(vir::Type::I32, i % 8)),
                       b.integer(vir::Type::I32, 1));
        if (out.words != WideKind::None)
            wide().from_scalar(bit, Scalar::I32, lane_at(out, i), out.words);
        else if (out.half != WideKind::None)
            wide().half_from_integer(lane_at(out, i), out.half, bit,
                                     Scalar::I32);
        else
            store(out, i, b.convert(bit, Scalar::I32, out.lane));
    }
}

/* [ext:clang_convertvector] to or from lanes of two words */
void VectorCode::words_convert(const Vector &out, const Vector &from)
{
    WideKind to = out.wide(), of = from.wide();
    for (uint32_t i = 0; i < out.lanes; i++) {
        if (of != WideKind::None && to != WideKind::None)
            wide().convert(lane_at(out, i), to, lane_at(from, i), of);
        else if (of != WideKind::None)
            store(out, i, wide().to_scalar(lane_at(from, i), of, out.lane));
        else
            wide().from_scalar(load(from, i), from.lane, lane_at(out, i), to);
    }
}

void VectorCode::instruction(const Vector &out, vir::Type type, uint32_t code,
                             const Vector &x, const Vector &y)
{
    Value l = b.load_vector(x.at, type, x.align);
    Value r = l;
    if (y.at.id != x.at.id)
        r = b.load_vector(y.at, type, y.align);
    b.store_vector(out.at, b.x86(type, l, r, code), out.align);
}

Value VectorCode::lane_value(Value scalar, const Vector &out)
{
    if (out.half == WideKind::None)
        return scalar;
    return b.convert(wide().half_bits(scalar, false), Scalar::I32, Scalar::U16);
}

Value VectorCode::packed_lane(Value at, Value index)
{
    Value byte =
        b.load({.address = b.offset(at, op(Binary::Shr, index, word(3))),
                .scalar = Scalar::U8,
                .align = 1});
    Value shifted = op(Binary::Shr, b.convert(byte, Scalar::U8, Scalar::U64),
                       op(Binary::And, index, word(7)));
    return op(Binary::And, shifted, word(1));
}

/* ---- operators ---- */

bool VectorCode::whole(LaneOperator which, const Vector &out, const Vector &x,
                       const Vector &y)
{
    if (!out.plain() || !x.plain() || !y.plain() || x.step != out.step ||
        x.step != y.step || x.lanes != out.lanes || y.lanes != out.lanes ||
        scalar_is_float(x.lane) != scalar_is_float(y.lane))
        return false;
    if (auto o = which.arithmetic())
        return operations().binary(out.lane_operand(), *o, x.lane, out.lanes,
                                   x.lane_operand(), y.lane_operand());
    return scalar_is_signed(x.lane) == scalar_is_signed(y.lane) &&
           operations().compare(out.lane_operand(), *which.comparison(), x.lane,
                                out.lanes, x.lane_operand(), y.lane_operand());
}

bool VectorCode::binary(LaneOperator which, const Vector &out, const Vector &x,
                        const Vector &y)
{
    if (x.packed || y.packed || out.packed)
        return packed_binary(which, out, x, y);
    if (x.words != WideKind::None || out.words != WideKind::None)
        return words_binary(which, out, x, y);
    if (x.lanes != out.lanes || y.lanes != out.lanes || x.step != y.step)
        return false;
    auto o = which.arithmetic();
    if (x.half != WideKind::None) {
        of_floats(which, out, float_lanes(x), float_lanes(y));
        return true;
    }
    /* (16 bytes: VIR's own operations first, which its passes know) */
    if (x.step == out.step &&
        ((out.size == 16 && o && in_sixteens(*o, out, x, y)) ||
         whole(which, out, x, y) || (o && in_sixteens(*o, out, x, y))))
        return true;
    bool is_signed = scalar_is_signed(x.lane);
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value l = load(x, i);
        Value r = load(y, i);
        if (o)
            store(out, i, b.binary(*o, l, r, is_signed, false));
        else
            store(out, i,
                  mask(b.compare(*which.comparison(), l, r, is_signed),
                       out.lane));
    }
    return true;
}

/* VIR's operations on 16 bytes (SPEC-vir.md 7.5.2), for each 16 there are */
bool VectorCode::in_sixteens(Binary which, const Vector &out, const Vector &x,
                             const Vector &y)
{
    if (out.size % 16 || !registers.integer_bytes)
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
    case Binary::Add:
    case Binary::Sub:
        built = floating || out.step >= 2;
        break;
    case Binary::Mul:
        built = floating || out.step == 4;
        break;
    case Binary::Div:
        built = floating;
        break;
    case Binary::And:
    case Binary::Or:
    case Binary::Xor:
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
        b.store_vector(b.offset(out.at, offset), op(which, l, r),
                       std::min(out.align, 16U));
    }
    return true;
}

/* packed bits: &, |, ^ and the comparisons, byte by byte; a < b is ~a & b */
bool VectorCode::packed_binary(LaneOperator which, const Vector &out,
                               const Vector &x, const Vector &y)
{
    auto o = which.arithmetic();
    auto c = which.comparison();
    const Vector *l = &x, *r = &y;
    /* (each is one of ^, ~l & r and ~l | r, or its complement) */
    bool is_complement = false;
    if (c) {
        o = Binary::And;
        if (*c == Compare::Eq || *c == Compare::Ne)
            o = Binary::Xor;
        else if (*c == Compare::Le || *c == Compare::Ge)
            o = Binary::Or;
        if (*c == Compare::Gt || *c == Compare::Ge)
            std::swap(l, r);
        is_complement = *c == Compare::Eq;
    }
    if (!o || !x.packed || !y.packed || !out.packed ||
        (*o != Binary::And && *o != Binary::Or && *o != Binary::Xor))
        return false;
    for (uint32_t i = 0; i < out.size; i++) {
        const Value every =
            b.integer(vir::Type::I32, int64_t{out.lanes_of_byte(i)});
        Value left = load(*l, i);
        if (c && *o != Binary::Xor)
            left = op(Binary::Xor, left, every);
        Value made = op(*o, left, load(*r, i));
        if (is_complement)
            made = op(Binary::Xor, made, every);
        store(out, i, made);
    }
    return true;
}

bool VectorCode::words_binary(LaneOperator which, const Vector &out,
                              const Vector &x, const Vector &y)
{
    if (x.words == WideKind::None || y.words == WideKind::None ||
        out.words == WideKind::None || x.lanes != out.lanes ||
        y.lanes != out.lanes)
        return false;
    bool is_signed = is_signed_wide(x.words);
    auto o = which.arithmetic();
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value l = lane_at(x, i);
        Value r = lane_at(y, i);
        if (!o) {
            fill_lane(out, i,
                      wide().compare(*which.comparison(), l, r, x.words));
        } else if (is_extended(x.words)) {
            wide().float_arithmetic(*o, x.words, lane_at(out, i), l, r);
        } else if (*o == Binary::Shl || *o == Binary::Shr) {
            Value count =
                b.convert(wide().word(r, 0, false), Scalar::U64, Scalar::I32);
            wide().shift(lane_at(out, i), *o == Binary::Shl, is_signed, l,
                         count);
        } else {
            wide().operate(*o, is_signed, lane_at(out, i), l, r, out.words);
        }
    }
    return true;
}

Value VectorCode::float_lane(Value slot, uint32_t i)
{
    return b.load({.address = b.offset(slot, b.integer(vir::Type::I64, i * 4)),
                   .scalar = Scalar::F32,
                   .align = 4});
}

void VectorCode::store_float_lane(Value slot, uint32_t i, Value v)
{
    b.store({.address = b.offset(slot, b.integer(vir::Type::I64, i * 4)),
             .scalar = Scalar::F32,
             .align = 4},
            v);
}

Value VectorCode::float_lanes(const Vector &x)
{
    Value out = b.slot(uint64_t{x.lanes} * 4, 16);
    for (uint32_t i = 0; i < x.lanes; i++)
        store_float_lane(out, i,
                         wide().half_to_float(
                             b.offset(x.at, b.integer(vir::Type::I64, i * 2)),
                             x.half, Scalar::F32));
    return out;
}

Value VectorCode::float_arithmetic(Binary which, uint32_t lanes, Value x,
                                   Value y)
{
    Value out = b.slot(uint64_t{lanes} * 4, 16);
    for (uint32_t i = 0; i < lanes; i++)
        store_float_lane(
            out, i,
            b.binary(which, float_lane(x, i), float_lane(y, i), true, false));
    return out;
}

Value VectorCode::float_negated(uint32_t lanes, Value x)
{
    Value out = b.slot(uint64_t{lanes} * 4, 16);
    for (uint32_t i = 0; i < lanes; i++)
        store_float_lane(out, i, b.negate(float_lane(x, i)));
    return out;
}

void VectorCode::of_floats(LaneOperator which, const Vector &out, Value x,
                           Value y)
{
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value l = float_lane(x, i);
        Value r = float_lane(y, i);
        if (auto c = which.comparison())
            store(out, i, mask(b.compare(*c, l, r, true), out.lane));
        else
            wide().half_from_float(
                b.offset(out.at, b.integer(vir::Type::I64, i * 2)), out.half,
                b.binary(*which.arithmetic(), l, r, true, false), Scalar::F32);
    }
}

bool VectorCode::whole_unary(LaneUnary which, const Vector &out,
                             const Vector &x)
{
    if (!out.plain() || !x.plain() || x.step != out.step)
        return false;
    switch (which) {
    case LaneUnary::Negate:
        return operations().negate(out.lane_operand(), x.lane, out.lanes,
                                   x.lane_operand());
    case LaneUnary::Complement:
        return operations().complement(out.lane_operand(), x.lane, out.lanes,
                                       x.lane_operand());
    case LaneUnary::Not:
        return operations().compare(out.lane_operand(), Compare::Eq, x.lane,
                                    out.lanes, x.lane_operand(),
                                    {.every = constant(x.lane, 0)});
    }
    return false;
}

bool VectorCode::words_unary(LaneUnary which, const Vector &out,
                             const Vector &x)
{
    if (x.words == WideKind::None)
        return false;
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value from = lane_at(x, i);
        if (which == LaneUnary::Negate && is_extended(x.words)) {
            wide().negate(lane_at(out, i), from, x.words);
            continue;
        }
        if (which == LaneUnary::Not) {
            fill_lane(out, i,
                      b.compare(Compare::Eq, nonzero(x, i),
                                b.integer(vir::Type::I32, 0), false));
            continue;
        }
        Value low = wide().word(from, 0, false);
        Value high = wide().word(from, 1, false);
        Value all = word(~uint64_t{0});
        Value inverted_low = op(Binary::Xor, low, all);
        Value inverted_high = op(Binary::Xor, high, all);
        if (which == LaneUnary::Negate) {
            /* (the complement and one) */
            Value carried =
                b.convert(b.compare(Compare::Eq, low, word(0), false),
                          Scalar::U32, Scalar::U64);
            inverted_low = op(Binary::Add, inverted_low, word(1));
            inverted_high = op(Binary::Add, inverted_high, carried);
        }
        wide().store(lane_at(out, i), inverted_low, inverted_high, false);
    }
    return true;
}

bool VectorCode::unary(LaneUnary which, const Vector &out, const Vector &x)
{
    if (x.words != WideKind::None || out.words != WideKind::None)
        return words_unary(which, out, x);
    if (x.packed || out.packed) {
        if (which == LaneUnary::Negate || !x.packed || !out.packed)
            return false;
        for (uint32_t i = 0; i < out.size; i++)
            store(out, i,
                  op(Binary::Xor, load(x, i),
                     b.integer(vir::Type::I32, out.lanes_of_byte(i))));
        return true;
    }
    if (whole_unary(which, out, x))
        return true;
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value v = load(x, i);
        if (which == LaneUnary::Not) {
            /* (-0.0 is zero) */
            if (x.half != WideKind::None)
                v = op(Binary::And, v, b.integer(v.type, 0x7fff));
            v = mask(b.compare(Compare::Eq, v, constant(x.lane, 0), false),
                     out.lane);
        } else if (which == LaneUnary::Complement) {
            v = op(Binary::Xor, v, b.integer(v.type, -1));
        } else if (x.half != WideKind::None) {
            v = op(Binary::Xor, v, b.integer(v.type, 0x8000));
        } else {
            v = b.negate(v);
        }
        store(out, i, v);
    }
    return true;
}

/* ---- conversions and shuffles ---- */

/* to or from half lanes */
void VectorCode::half_convert(const Vector &out, const Vector &from)
{
    for (uint32_t i = 0; i < out.lanes; i++) {
        Value at = b.offset(from.at,
                            b.integer(vir::Type::I64, int64_t{i} * from.step));
        Value to =
            b.offset(out.at, b.integer(vir::Type::I64, int64_t{i} * out.step));
        if (from.half != WideKind::None && out.half == from.half) {
            store(out, i, load(from, i));
        } else if (from.half != WideKind::None && out.half != WideKind::None) {
            /* (a float has every value of both) */
            wide().half_from_float(
                to, out.half, wide().half_to_float(at, from.half, Scalar::F32),
                Scalar::F32);
        } else if (from.half != WideKind::None && !scalar_is_float(out.lane)) {
            store(out, i,
                  b.convert(wide().half_to_float(at, from.half, Scalar::F32),
                            Scalar::F32, out.lane));
        } else if (from.half != WideKind::None) {
            store(out, i, wide().half_to_float(at, from.half, out.lane));
        } else if (scalar_is_float(from.lane)) {
            wide().half_from_float(to, out.half, load(from, i), from.lane);
        } else {
            wide().half_from_integer(to, out.half, load(from, i), from.lane);
        }
    }
}

bool VectorCode::convert(const Vector &out, const Vector &from)
{
    if (from.lanes != out.lanes)
        return false;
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
    if (from.half != WideKind::None || out.half != WideKind::None) {
        half_convert(out, from);
        return true;
    }
    if (out.align >= std::min<uint64_t>(8, uint64_t{out.lanes} * out.step) &&
        from.align >= std::min<uint64_t>(8, uint64_t{out.lanes} * from.step) &&
        operations().convert(out.lane_operand(), out.lane, out.lanes,
                             from.lane_operand(), from.lane))
        return true;
    uint32_t code = 0;
    if (target == vir::Target::X8664linux && from.step == 1 && out.step == 2 &&
        !scalar_is_signed(from.lane) && out.size == 16 &&
        integer_register(16) != vir::Type::Void &&
        x64_operator_named("punpcklbw", -1, &code)) {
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

/* of packed bits, a byte at a time; a lane of any value is 0 */
void VectorCode::shuffle_bits(const Vector &out, const Pair &from,
                              common::VspanRange<const int64_t> lanes)
{
    for (uint32_t i = 0; i < out.size; i++) {
        Value byte = b.integer(vir::Type::I32, 0);
        for (uint32_t k = 0; k < 8 && i * 8 + k < lanes.size(); k++) {
            int64_t lane = lanes.begin()[i * 8 + k];
            if (lane < 0)
                continue;
            size_t side = 0;
            if (lane >= from[0].lanes) {
                lane -= from[0].lanes;
                side = 1;
            }
            const auto at = static_cast<uint32_t>(lane);
            Value bit = op(Binary::And,
                           op(Binary::Shr, load(from[side], at / 8),
                              b.integer(vir::Type::I32, at % 8)),
                           b.integer(vir::Type::I32, 1));
            byte = op(Binary::Or, byte,
                      op(Binary::Shl, bit, b.integer(vir::Type::I32, k)));
        }
        store(out, i, byte);
    }
}

bool VectorCode::shuffle(const Vector &out, const Pair &from,
                         common::VspanRange<const int64_t> lanes)
{
    if (out.packed != from[0].packed || out.packed != from[1].packed)
        return false;
    if (out.packed) {
        shuffle_bits(out, from, lanes);
        return true;
    }
    const auto count = static_cast<uint32_t>(lanes.size());
    bool in_order = count <= from[0].lanes;
    for (uint32_t i = 0; i < count; i++)
        in_order = in_order && lanes.begin()[i] == int64_t{i};
    if (in_order && out.size == count * uint64_t{out.step}) {
        b.copy(out.at, out.align, from[0].at, std::min(from[0].align, 16U),
               out.size);
        return true;
    }
    if (whole_shuffle(out, from, lanes))
        return true;
    for (uint32_t i = 0; i < count; i++) {
        const int64_t from_lane = lanes.begin()[i];
        if (from_lane < 0) {
            if (out.words != WideKind::None)
                b.fill(lane_at(out, i), 16, 0, 16);
            else
                store(out, i, constant(out.lane, 0));
            continue;
        }
        auto lane = static_cast<uint64_t>(from_lane);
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

bool VectorCode::whole_shuffle(const Vector &out, const Pair &from,
                               common::VspanRange<const int64_t> lanes)
{
    constexpr uint32_t MAX = LaneOperations::SHUFFLE_LANES_MAX;
    if (lanes.size() > MAX || lanes.size() != out.lanes ||
        !out.has_scalar_lanes() || !from[0].has_scalar_lanes() ||
        !from[1].has_scalar_lanes() || from[0].step != out.step ||
        from[1].lanes != from[0].lanes)
        return false;
    std::array<int32_t, MAX> numbered{};
    uint32_t i = 0;
    for (const int64_t lane : lanes)
        numbered[i++] = static_cast<int32_t>(lane);
    return operations().shuffle(out.lane_operand(), out.step, out.lanes,
                                numbered.data(), from[0].lane_operand(),
                                from[1].lane_operand(),
                                uint64_t{from[0].lanes} * out.step);
}

} // namespace codegen::gen
