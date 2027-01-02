/*
 * wide.cpp: C's operators on the types that VIR has no scalar of: __int128, x87's and binary128 long double,
 * __float128, _Float16 and __bf16 (codegen::gen::WideValues), and _BitInt of any width (gen::BigIntegers beyond 128
 * bits).  The value of a wide one is the address of an object that has it, as a record's is.  A _BitInt is extended
 * from its width wherever a value is made: what an object has above it, another compiler's code may have left.
 */
#include <algorithm>
#include <optional>
#include <stdint.h>
#include <string.h>

#include "common/big-integer.h"
#include "common/softfloat.h"
#include "frontend/lex/lex.h"
#include "lowering.h"

namespace cc::lower
{

using codegen::gen::BigIntegers;
using codegen::gen::Binary;
using codegen::gen::is_big;
using codegen::gen::is_extended;
using codegen::gen::is_half;
using codegen::gen::is_int128;
using codegen::gen::is_signed_wide;
using codegen::gen::scalar_is_float;
using codegen::gen::scalar_is_signed;
using codegen::gen::scalar_size;
using codegen::gen::wide_bytes;
using codegen::gen::WideValues;
using codegen::gen::Words;
using Kind = AstNodeKind;

/* an integer, not a floating-point number */
static bool is_integer(WideKind kind)
{
    return is_int128(kind) || is_big(kind);
}

WideKind Lowering::wide_kind(AstQualifiedType t) const
{
    const Ctype &type = type_of(value_type(t));
    switch (type.kind) {
    case AstTypeKind::Int128:
        return type.n ? WideKind::SignedBits : WideKind::Signed128;
    case AstTypeKind::Uint128:
        return type.n ? WideKind::UnsignedBits : WideKind::Unsigned128;
    case AstTypeKind::Bitint:
    case AstTypeKind::UnsignedBitint:
        return WideKind::Big;
    case AstTypeKind::Float16:
        return WideKind::Half;
    case AstTypeKind::Bfloat16:
        return WideKind::Bfloat;
    case AstTypeKind::Float128:
        return WideKind::Binary128;
    case AstTypeKind::LongDouble:
        if (type.size == 8)
            return WideKind::None;
        if (target == vir::Target::X8664linux)
            return WideKind::X87;
        return WideKind::Binary128;
    default:
        return WideKind::None;
    }
}

/* none: of a type that is no number here */
std::optional<Lowering::Number> Lowering::number_of(AstQualifiedType t) const
{
    const Ctype &type = type_of(value_type(t));
    if (const WideKind kind = wide_kind(t); kind != WideKind::None) {
        const Scalar sign = is_signed(t) ? Scalar::I64 : Scalar::U64;
        return Number{.scalar = sign,
                      .wide = kind,
                      .width =
                          is_integer(kind) ? static_cast<uint32_t>(type.n) : 0};
    }
    const auto s = scalar_of(t);
    if (!s)
        return {};
    return Number{.scalar = *s, .width = bit_precise_width(type)};
}

uint32_t Lowering::Number::bits() const
{
    if (width)
        return width;
    if (!is_wide() && scalar == Scalar::Bool)
        return 1;
    return is_wide() ? 128 : 8 * scalar_size(scalar);
}

bool Lowering::Number::has_padding() const
{
    if (is_wide())
        return width % 64 != 0;
    /* (one of 8 or 16 bits is computed in 32) */
    return width && width != 32 && width != 64;
}

/* the words of an integer's object */
Words Lowering::words_of(Value at, Number n)
{
    return {.at = at,
            .count = (n.bits() + 63) / 64,
            .is_signed = scalar_is_signed(n.scalar)};
}

WideValues Lowering::wide()
{
    /* (a helper of the run-time library has the target's convention, whatever this function's is) */
    return {*b, rules()};
}

BigIntegers Lowering::big()
{
    return {*b, rules()};
}

static uint64_t object_bytes(WideKind kind, uint32_t width)
{
    if (is_big(kind))
        return (uint64_t{width} + 63) / 64 * 8;
    return wide_bytes(kind);
}

/* what the code of the kind needs of an object that it reads (the words of a _BitInt are read one by one) */
static uint32_t object_align(WideKind kind, uint32_t width)
{
    return width ? 8 : wide_bytes(kind);
}

Value Lowering::wide_slot(Number n)
{
    const uint64_t bytes = object_bytes(n.wide, n.width);
    return slot(bytes, static_cast<uint32_t>(std::min<uint64_t>(bytes, 16)));
}

/* the object at `at`, just made, extended from its type's width */
Value Lowering::extend_object(Value at, Number n)
{
    if (n.has_padding())
        big().extend(words_of(at, n), n.width);
    return at;
}

/* the scalar v extended from its type's width */
Value Lowering::extended(Value v, Number n)
{
    if (!n.has_padding())
        return v;
    const uint32_t held = v.type == vir::Type::I64 ? 64 : 32;
    const Value above = b->integer(v.type, held - n.width);
    return b->binary(Binary::Shr,
                     b->binary(Binary::Shl, v, above, false, false), above,
                     scalar_is_signed(n.scalar), false);
}

/* C23 6.3.1.8: of two integers, of which a _BitInt is not promoted, and is below another type as wide */
Lowering::Number Lowering::common_integer(Number x, Number y)
{
    const auto promoted = [](Number n) {
        if (!n.is_wide() && !n.width && scalar_size(n.scalar) < 4)
            return Number{.scalar = Scalar::I32};
        return n;
    };
    x = promoted(x);
    y = promoted(y);
    const auto rank = [](Number n) { return 2 * n.bits() + (n.width ? 0 : 1); };
    const bool x_signed = scalar_is_signed(x.scalar);
    if (x_signed == scalar_is_signed(y.scalar))
        return rank(x) >= rank(y) ? x : y;
    const Number with_sign = x_signed ? x : y;
    const Number without = x_signed ? y : x;
    if (rank(without) >= rank(with_sign))
        return without;
    if (with_sign.bits() > without.bits())
        return with_sign;
    Number made = with_sign;
    made.scalar = scalar_size(made.scalar) == 8 ? Scalar::U64 : Scalar::U32;
    if (made.wide == WideKind::SignedBits)
        made.wide = WideKind::UnsignedBits;
    else if (made.wide == WideKind::Signed128)
        made.wide = WideKind::Unsigned128;
    else if (made.width && made.width <= 8)
        made.scalar = Scalar::U8;
    else if (made.width && made.width <= 16)
        made.scalar = Scalar::U16;
    return made;
}

/* C11 6.3.1.8: the type that two numbers are computed in */
Lowering::Number Lowering::common_number(Number x, Number y)
{
    const auto is_float = [](Number n) {
        return n.is_wide() ? !is_integer(n.wide) : scalar_is_float(n.scalar);
    };
    if (!is_float(x) && !is_float(y))
        return common_integer(x, y);
    if (!x.is_wide() && !y.is_wide())
        return {.scalar = common_scalar(x.scalar, y.scalar)};
    /* (the greater floating type) */
    const auto rank = [&is_float](Number n) {
        if (!is_float(n))
            return 0;
        if (is_half(n.wide))
            return 1;
        if (n.wide == WideKind::X87)
            return 4;
        if (n.wide == WideKind::Binary128)
            return 5;
        return n.scalar == Scalar::F64 ? 3 : 2;
    };
    return rank(x) >= rank(y) ? x : y;
}

/* whether the value v is not zero, as an i32 */
Value Lowering::is_nonzero(Value v, Number n)
{
    if (is_big(n.wide))
        return big().to_scalar(words_of(v, n), Scalar::Bool);
    if (n.is_wide())
        return wide().to_scalar(v, n.wide, Scalar::Bool);
    return is_nonzero(v, n.scalar);
}

/* C11 6.3.1.3: an integer as one of another type, one of them wide */
Value Lowering::integer_converted(Value v, Number from, Number to)
{
    const bool is_same_sign =
        scalar_is_signed(from.scalar) == scalar_is_signed(to.scalar);
    const Words made = words_of({}, to);
    if (from.is_wide() && words_of(v, from).count == made.count &&
        (!to.has_padding() || (is_same_sign && from.bits() <= to.width)))
        return v;
    const Value object = wide_slot(to);
    if (from.is_wide())
        big().widen(object, made.count, words_of(v, from));
    else if (is_big(to.wide))
        big().from_scalar(words_of(object, to), v, from.scalar);
    else
        wide().from_scalar(v, from.scalar, object, to.wide);
    return extend_object(object, to);
}

/* C11 6.3.1: a number as one of another type */
Value Lowering::converted(Value v, Number from, Number to)
{
    if (!to.is_wide()) {
        if (to.scalar == Scalar::Bool &&
            (from.is_wide() || from.scalar != Scalar::Bool))
            return is_nonzero(v, from);
        if (is_big(from.wide))
            v = big().to_scalar(words_of(v, from), to.scalar);
        else if (from.is_wide())
            v = wide().to_scalar(v, from.wide, to.scalar);
        else if (from.scalar != to.scalar)
            v = b->convert(v, from.scalar, to.scalar);
        return extended(v, to);
    }
    const bool is_integral = is_integer(to.wide);
    if (is_integral && (from.is_wide() ? is_integer(from.wide)
                                       : !scalar_is_float(from.scalar)))
        return integer_converted(v, from, to);
    if (from.wide == to.wide)
        return v;
    const Value made = wide_slot(to);
    if (is_big(from.wide))
        big().to_floating(made, to.wide, words_of(v, from));
    else if (is_big(to.wide) && from.is_wide())
        big().from_floating(words_of(made, to), v, from.wide);
    else if (is_big(to.wide))
        big().from_scalar(words_of(made, to), v, from.scalar);
    else if (from.is_wide())
        wide().convert(made, to.wide, v, from.wide);
    else
        wide().from_scalar(v, from.scalar, made, to.wide);
    return extend_object(made, to);
}

/* the value of a constant of a wide type, if that is all of e */
bool Lowering::wide_constant(Tree e, Number n, Value &out)
{
    const WideKind kind = n.wide;
    cc::Value v{};
    const bool is_literal = e.kind() == Kind::Number ||
                            e.kind() == Kind::FloatNumber ||
                            e.kind() == Kind::BitintNumber;
    if (e.kind() == Kind::Assign || (unit->o->fp_environment && !is_literal) ||
        !eval(unit, e.number(), &v) || !is_only_its_value(e))
        return false;
    uint64_t low = 0, high = 0;
    if (n.width) {
        if (v.kind != ValueKind::Integer && v.kind != ValueKind::Bitint)
            return false;
        const bool is_signed = scalar_is_signed(n.scalar);
        common::BigInteger number = common::BigInteger::of(v.i, true);
        if (v.kind == ValueKind::Bitint)
            number = common::BigInteger::of_limbs({unit->lists + v.big, v.nbig},
                                                  is_signed);
        out = wide_slot(n);
        big().store_constant(out, number.wrapped(n.width, is_signed),
                             words_of(out, n).count);
        return true;
    }
    if (v.kind == ValueKind::Integer && is_int128(kind)) {
        low = static_cast<uint64_t>(v.i);
        high = static_cast<uint64_t>(static_cast<U128>(v.i) >> 64);
    } else if (v.kind == ValueKind::Float && !is_int128(kind)) {
        const U128 q = v.ld ? v.q : common::softfloat_of_double(v.f);
        if (kind == WideKind::Binary128) {
            low = static_cast<uint64_t>(q);
            high = static_cast<uint64_t>(q >> 64);
        } else if (kind == WideKind::X87) {
            std::array<uint8_t, 16> bytes{};
            common::softfloat_to_x87(q, bytes.data());
            memcpy(&low, bytes.data(), 8);
            memcpy(&high, &bytes[8], 8);
        } else if (common::softfloat_is_nan(q)) {
            const bool is_bfloat = kind == WideKind::Bfloat;
            low = common::softfloat_nan_storage(q, is_bfloat ? 7 : 10,
                                                is_bfloat ? 8 : 5);
        } else if (kind == WideKind::Bfloat) {
            low = common::softfloat_to_bfloat16(q);
        } else {
            low = common::softfloat_to_half(q);
        }
    } else {
        return false;
    }
    out = wide_slot(n);
    if (is_half(kind))
        wide().store_half_bits(
            out, b->integer(vir::Type::I32, static_cast<int64_t>(low)), false);
    else
        wide().store(out, b->integer(vir::Type::I64, static_cast<int64_t>(low)),
                     b->integer(vir::Type::I64, static_cast<int64_t>(high)),
                     false);
    return true;
}

/* the number 1 */
Value Lowering::wide_one(Number n)
{
    return converted(b->integer(vir::Type::I32, 1), {.scalar = Scalar::I32}, n);
}

/* the object at p copied, of which all is read or written here if it is volatile (C11 6.7.3p7); either a bit-field */
void Lowering::wide_copy(const Place &to, const Place &from, Number n)
{
    const WideKind kind = n.wide;
    if (to.width) {
        wide().store_bit_field(to.address,
                               {.shift = to.shift, .width = to.width},
                               from.address, to.is_volatile);
        return;
    }
    if (from.width) {
        const Words made = words_of(to.address, n);
        wide().load_bit_field(made.at, made.count, from.address,
                              {.shift = from.shift,
                               .width = from.width,
                               .is_signed = made.is_signed},
                              from.is_volatile);
        return;
    }
    if (!to.is_volatile && !from.is_volatile) {
        b->copy(to.address, to.align, from.address, from.align,
                object_bytes(kind, n.width));
        return;
    }
    if (is_half(kind)) {
        wide().store_half_bits(to.address,
                               wide().half_bits(from.address, from.is_volatile),
                               to.is_volatile);
        return;
    }
    if (is_big(kind)) {
        big().copy(to.address, words_of(from.address, n), to.is_volatile,
                   from.is_volatile);
        return;
    }
    const Value low = wide().word(from.address, 0, from.is_volatile);
    const Value high = wide().word(from.address, 1, from.is_volatile);
    wide().store(to.address, low, high, to.is_volatile);
}

/* the object at `made` stored at p: the address of an object that has what p then holds */
Value Lowering::wide_stored(const Place &p, Value made, Number n)
{
    const Place from = {.address = made,
                        .align = object_align(n.wide, n.width)};
    wide_copy(p, from, n);
    /* (a volatile object is not read again) */
    if (!p.width)
        return p.is_volatile ? made : p.address;
    const Value held = wide_slot(n);
    Place low = from;
    low.width = p.width;
    wide_copy({.address = held, .align = from.align}, low, n);
    return held;
}

/* the address of an aligned object that has the value of the one at p */
Value Lowering::wide_load(const Place &p, Number n)
{
    const uint32_t align = object_align(n.wide, n.width);
    if (!p.is_volatile && p.align >= align && !p.width && !n.has_padding())
        return p.address;
    const Value made = wide_slot(n);
    wide_copy({.address = made, .align = align}, p, n);
    return p.width ? made : extend_object(made, n);
}

/* [impl.clang]: operands of a half that are results of + - * / themselves stay in float until something else needs the
   value, where the processor computes in float */
bool Lowering::keeps_excess(Tree e, WideKind kind) const
{
    if (!is_half(kind) ||
        (kind == WideKind::Half && target != vir::Target::X8664linux))
        return false;
    if (kind == WideKind::Half &&
        x86_feature_has(x86_features_get(unit, static_cast<uint32_t>(function)),
                        X86_FEATURE_AVX512FP16))
        return false;
    if (e.kind() == Kind::Unary)
        return as<UnaryTree>(e).token() == lex::LexTokenMinus ||
               as<UnaryTree>(e).token() == lex::LexTokenPlus;
    if (e.kind() != Kind::Binary)
        return false;
    const int token = as<BinaryTree>(e).token();
    return token == lex::LexTokenPlus || token == lex::LexTokenMinus ||
           token == lex::LexTokenStar || token == lex::LexTokenSlash;
}

/* the float that an operand e of an operation on halves stands for */
Value Lowering::half_operand(Tree e)
{
    const WideKind kind = wide_kind(e.type());
    if (!keeps_excess(e, kind)) {
        const Value v = value(e);
        if (is_declined())
            return {};
        return wide().half_to_float(v, kind, Scalar::F32);
    }
    if (e.kind() == Kind::Binary)
        return half_arithmetic(as<BinaryTree>(e));
    const Value v = half_operand(as<UnaryTree>(e).operand());
    if (is_declined() || as<UnaryTree>(e).token() == lex::LexTokenPlus)
        return v;
    return b->negate(v);
}

Value Lowering::half_arithmetic(BinaryTree e)
{
    const Value x = half_operand(e.left());
    if (is_declined())
        return {};
    const Value y = half_operand(e.right());
    if (is_declined())
        return {};
    return b->binary(operation(e.token()), x, y, true, false);
}

/* x op y of two objects of the kind */
Value Lowering::wide_arithmetic(Binary op, Number n, Value x, Value y)
{
    const WideKind kind = n.wide;
    const Value made = wide_slot(n);
    if (is_half(kind)) {
        const Value l = wide().half_to_float(x, kind, Scalar::F32);
        const Value r = wide().half_to_float(y, kind, Scalar::F32);
        wide().half_from_float(made, kind, b->binary(op, l, r, true, false),
                               Scalar::F32);
    } else if (is_extended(kind)) {
        wide().float_arithmetic(op, kind, made, x, y);
    } else if (is_big(kind)) {
        big().operation(op, made, words_of(x, n), y);
    } else {
        wide().operate(op, is_signed_wide(kind), made, x, y, kind);
    }
    return extend_object(made, n);
}

/* what a shift of a number of the type x counts in */
Lowering::Number Lowering::count_type(Number shifted)
{
    if (is_big(shifted.wide) ||
        (!shifted.is_wide() && scalar_size(shifted.scalar) == 8))
        return {.scalar = Scalar::I64};
    return {.scalar = Scalar::I32};
}

/* an operator one of whose operands is wide */
Value Lowering::wide_binary(BinaryTree e, Number left, Number right)
{
    const Binary op = operation(e.token());
    const auto how = comparison(e.token());
    if (is_half(left.wide) && !how) {
        const Value sum = half_arithmetic(e);
        if (is_declined())
            return {};
        const Value made = wide_slot(left);
        wide().half_from_float(made, left.wide, sum, Scalar::F32);
        return made;
    }
    const Value x = value(e.left());
    if (is_declined())
        return {};
    const Value y = value(e.right());
    if (is_declined())
        return {};
    if (is_shift(e.token())) {
        return shifted(op, left, x, converted(y, right, count_type(left)));
    }
    if (left.is_wide() != right.is_wide() ||
        (left.wide != right.wide &&
         !(is_int128(left.wide) && is_int128(right.wide))) ||
        (is_big(left.wide) &&
         words_of(x, left).count != words_of(y, right).count)) {
        decline("operands of two types");
        return {};
    }
    if (!left.is_wide()) {
        const bool is_signed = scalar_is_signed(left.scalar);
        if (how)
            return b->compare(*how, x, y, is_signed);
        return extended(b->binary(op, x, y, is_signed, is_signed), left);
    }
    if (how && is_big(left.wide))
        return big().compare(*how, words_of(x, left), words_of(y, right));
    if (how)
        return wide().compare(*how, x, y, left.wide);
    return wide_arithmetic(op, left, x, y);
}

Value Lowering::shifted(Binary op, Number n, Value x, Value count)
{
    if (!n.is_wide())
        return extended(b->binary(op, x, count, scalar_is_signed(n.scalar),
                                  scalar_is_signed(n.scalar)),
                        n);
    if (is_big(n.wide))
        return wide_arithmetic(op, n, x, count);
    const Value made = wide_slot(n);
    wide().shift(made, op == Binary::Shl, is_signed_wide(n.wide), x, count);
    return extend_object(made, n);
}

/* l op= r, one of them wide or a _BitInt (C11 6.5.16.2) */
Value Lowering::wide_compound(AssignTree e, Number left, Number right)
{
    const bool in_float = keeps_excess(e.right(), right.wide);
    /* (as clang: the right side, then the left's address and value) */
    Value v = in_float ? half_operand(e.right()) : value(e.right());
    if (is_declined())
        return {};
    const Place to = lvalue(e.left());
    if (is_declined())
        return {};
    if (in_float)
        right = {.scalar = Scalar::F32};
    const Value old =
        left.is_wide() ? wide_load(to, left) : extended(b->load(to), left);
    const Value made = wide_compounded(e, left, right, to.width, old, v);
    if (!left.is_wide())
        return stored(to, made);
    return wide_stored(to, made, left);
}

/* (right: the type v has; of a half, maybe the float it was computed in) */
Value Lowering::wide_compounded(AssignTree e, Number left, Number right,
                                uint32_t bits, Value old, Value v)
{
    const Binary op = operation(e.token());
    /* (a bit-field of fewer bits than int is promoted to int) */
    Number promoted = left;
    if (!left.is_wide() && !left.width && bits && bits < 32 &&
        scalar_size(left.scalar) <= 4)
        promoted = {.scalar = Scalar::I32};
    Value made;
    Number in;
    if (is_shift(e.token())) {
        in = left;
        if (!in.is_wide() && !in.width)
            in.scalar = common_scalar(promoted.scalar, Scalar::I32);
        v = converted(v, right, count_type(in));
        made = shifted(op, in, converted(old, left, in), v);
    } else {
        in = common_number(promoted,
                           number_of(e.right().type()).value_or(right));
        if (is_half(in.wide)) {
            /* (rounded once, to the type of the object) */
            const Number single = {.scalar = Scalar::F32};
            made = b->binary(op, converted(old, left, single),
                             converted(v, right, single), true, false);
            in = single;
        } else if (in.is_wide()) {
            made = wide_arithmetic(op, in, converted(old, left, in),
                                   converted(v, right, in));
        } else {
            made = extended(b->binary(op, converted(old, left, in),
                                      converted(v, right, in),
                                      scalar_is_signed(in.scalar),
                                      scalar_is_signed(in.scalar)),
                            in);
        }
    }
    return converted(made, in, left);
}

Value Lowering::wide_increment(OperandTree e, Number n)
{
    const Place p = lvalue(e.operand());
    if (is_declined())
        return {};
    Value old = wide_load(p, n);
    const bool is_post =
        e.kind() == Kind::PostIncrement || e.kind() == Kind::PostDecrement;
    if (is_post && old.id == p.address.id) {
        old = wide_slot(n);
        wide_copy({.address = old, .align = object_align(n.wide, n.width)}, p,
                  n);
    }
    const bool back =
        e.kind() == Kind::PreDecrement || e.kind() == Kind::PostDecrement;
    const Value made =
        wide_arithmetic(back ? Binary::Sub : Binary::Add, n, old, wide_one(n));
    const Value held = wide_stored(p, made, n);
    return is_post ? old : held;
}

/* the value of e, of a wide type, by an operator that a record has not; none: another expression */
std::optional<Value> Lowering::wide_value(Tree e, Number n)
{
    const WideKind kind = n.wide;
    Value known;
    if (wide_constant(e, n, known))
        return known;
    switch (e.kind()) {
    case Kind::Cast: {
        const auto c = as<CastTree>(e);
        const auto from = number_of(c.operand().type());
        if (!from)
            return {};
        const Value v = value(c.operand());
        if (is_declined())
            return v;
        return converted(v, *from, n);
    }
    case Kind::Unary: {
        const auto u = as<UnaryTree>(e);
        if (keeps_excess(e, kind)) {
            const Value v = half_operand(e);
            if (is_declined())
                return v;
            const Value made = wide_slot(n);
            wide().half_from_float(made, kind, v, Scalar::F32);
            return made;
        }
        const Value v = value(u.operand());
        if (is_declined() || u.token() == lex::LexTokenPlus)
            return v;
        const Value made = wide_slot(n);
        const uint32_t count = words_of(v, n).count;
        if (u.token() == lex::LexTokenMinus && is_big(kind))
            big().negate_where(made, v, b->integer(vir::Type::I64, -1), count);
        else if (u.token() == lex::LexTokenMinus)
            wide().negate(made, v, kind);
        else if (u.token() == lex::LexTokenTilde && is_big(kind))
            big().complement(made, v, count);
        else if (u.token() == lex::LexTokenTilde)
            wide().complement(made, v);
        else
            return {};
        return extend_object(made, n);
    }
    case Kind::Binary: {
        const auto pair = as<BinaryTree>(e);
        const auto left = number_of(pair.left().type());
        const auto right = number_of(pair.right().type());
        if (!left || !right)
            return {};
        return wide_binary(pair, *left, *right);
    }
    case Kind::Builtin:
        return builtin(as<BuiltinTree>(e));
    default:
        return {};
    }
}

} // namespace cc::lower
