/*
 * wide.cpp: C's operators on the types that VIR has no scalar of: __int128, x87's and binary128 long double,
 * __float128, _Float16 and __bf16 (codegen::gen::WideValues, doc/PLAN-c-lowering.md).  The value of one is the
 * address of an object that has it, as a record's is.
 */
#include <algorithm>
#include <optional>
#include <stdint.h>
#include <string.h>

#include "common/softfloat.h"
#include "frontend/lex/lex.h"
#include "lowering.h"

namespace cc::lower
{

using codegen::gen::Binary;
using codegen::gen::is_extended;
using codegen::gen::is_half;
using codegen::gen::is_int128;
using codegen::gen::is_signed_wide;
using codegen::gen::scalar_is_float;
using codegen::gen::scalar_is_signed;
using codegen::gen::scalar_size;
using codegen::gen::wide_bytes;
using codegen::gen::WideValues;
using Kind = AstNodeKind;

WideKind Lowering::wide_kind(AstQualifiedType t) const
{
    const Ctype &type = type_of(t);
    /* (n: a _BitInt's width) */
    if ((type.flags & AstTypeFlagAtomic) || type.n)
        return WideKind::None;
    switch (type.kind) {
    case AstTypeKind::Int128:
        return WideKind::Signed128;
    case AstTypeKind::Uint128:
        return WideKind::Unsigned128;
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
    if (const WideKind kind = wide_kind(t); kind != WideKind::None)
        return Number{.wide = kind};
    if (const auto s = scalar_of(t))
        return Number{.scalar = *s};
    return {};
}

WideValues Lowering::wide()
{
    return {*b, {.target = target}};
}

Value Lowering::wide_slot(WideKind kind)
{
    return slot(wide_bytes(kind), wide_bytes(kind));
}

/* C11 6.3.1.8: the type that two numbers are computed in */
Lowering::Number Lowering::common_number(Number x, Number y)
{
    if (!x.is_wide() && !y.is_wide())
        return {.scalar = common_scalar(x.scalar, y.scalar)};
    /* (the greater is the type: __int128, then the floating types by their size) */
    const auto rank = [](Number n) {
        switch (n.wide) {
        case WideKind::Binary128:
            return 7;
        case WideKind::X87:
            return 6;
        case WideKind::Half:
        case WideKind::Bfloat:
            return 3;
        case WideKind::Unsigned128:
            return 2;
        case WideKind::Signed128:
            return 1;
        default:
            break;
        }
        if (n.scalar == Scalar::F64)
            return 5;
        if (n.scalar == Scalar::F32)
            return 4;
        return 0;
    };
    return rank(x) >= rank(y) ? x : y;
}

/* whether the value v is not zero, as an i32 */
Value Lowering::is_nonzero(Value v, Number n)
{
    if (n.is_wide())
        return wide().to_scalar(v, n.wide, Scalar::Bool);
    return is_nonzero(v, n.scalar);
}

/* C11 6.3.1: a number as one of another type */
Value Lowering::converted(Value v, Number from, Number to)
{
    if (!to.is_wide()) {
        if (to.scalar == Scalar::Bool &&
            (from.is_wide() || from.scalar != Scalar::Bool))
            return is_nonzero(v, from);
        if (from.is_wide())
            return wide().to_scalar(v, from.wide, to.scalar);
        if (from.scalar == to.scalar)
            return v;
        return b->convert(v, from.scalar, to.scalar);
    }
    if (from.wide == to.wide || (is_int128(from.wide) && is_int128(to.wide)))
        return v;
    const Value made = wide_slot(to.wide);
    if (from.is_wide())
        wide().convert(made, to.wide, v, from.wide);
    else
        wide().from_scalar(v, from.scalar, made, to.wide);
    return made;
}

/* the value of a constant of a wide type, if that is all of e */
bool Lowering::wide_constant(Tree e, WideKind kind, Value &out)
{
    cc::Value v{};
    if (e.kind() == Kind::Assign || unit->o->fp_environment ||
        !eval(unit, e.number(), &v) || !is_only_its_value(e))
        return false;
    uint64_t low = 0, high = 0;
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
    out = wide_slot(kind);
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
Value Lowering::wide_one(WideKind kind)
{
    const Value made = wide_slot(kind);
    wide().from_scalar(b->integer(vir::Type::I32, 1), Scalar::I32, made, kind);
    return made;
}

/* the object at p copied, of which all is read or written here if it is volatile (C11 6.7.3p7) */
void Lowering::wide_copy(const Place &to, const Place &from, WideKind kind)
{
    if (!to.is_volatile && !from.is_volatile) {
        b->copy(to.address, to.align, from.address, from.align,
                wide_bytes(kind));
        return;
    }
    if (is_half(kind)) {
        wide().store_half_bits(to.address,
                               wide().half_bits(from.address, from.is_volatile),
                               to.is_volatile);
        return;
    }
    const Value low = wide().word(from.address, 0, from.is_volatile);
    const Value high = wide().word(from.address, 1, from.is_volatile);
    wide().store(to.address, low, high, to.is_volatile);
}

/* the address of an aligned object that has the value of the one at p */
Value Lowering::wide_load(const Place &p, WideKind kind)
{
    const uint32_t align = wide_bytes(kind);
    if (!p.is_volatile && p.align >= align)
        return p.address;
    const Value made = wide_slot(kind);
    wide_copy({.address = made, .align = align}, p, kind);
    return made;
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
Value Lowering::wide_arithmetic(Binary op, WideKind kind, Value x, Value y)
{
    const Value made = wide_slot(kind);
    if (is_half(kind)) {
        const Value l = wide().half_to_float(x, kind, Scalar::F32);
        const Value r = wide().half_to_float(y, kind, Scalar::F32);
        wide().half_from_float(made, kind, b->binary(op, l, r, true, false),
                               Scalar::F32);
    } else if (is_extended(kind)) {
        wide().float_arithmetic(op, kind, made, x, y);
    } else {
        wide().operate(op, is_signed_wide(kind), made, x, y, kind);
    }
    return made;
}

/* what a shift of a number of the type x counts in */
static Scalar count_type(Scalar shifted, bool is_wide)
{
    if (!is_wide && scalar_size(shifted) == 8)
        return Scalar::I64;
    return Scalar::I32;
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
        const Value made = wide_slot(left.wide);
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
        const Value count = converted(
            y, right, {.scalar = count_type(left.scalar, left.is_wide())});
        return shifted(op, left, x, count);
    }
    if (left.wide != right.wide &&
        !(is_int128(left.wide) && is_int128(right.wide))) {
        decline("operands of two types");
        return {};
    }
    if (how)
        return wide().compare(*how, x, y, left.wide);
    return wide_arithmetic(op, left.wide, x, y);
}

Value Lowering::shifted(Binary op, Number n, Value x, Value count)
{
    if (!n.is_wide())
        return b->binary(op, x, count, scalar_is_signed(n.scalar),
                         scalar_is_signed(n.scalar));
    const Value made = wide_slot(n.wide);
    wide().shift(made, op == Binary::Shl, is_signed_wide(n.wide), x, count);
    return made;
}

/* l op= r, one of them wide (C11 6.5.16.2) */
Value Lowering::wide_compound(AssignTree e, Number left, Number right)
{
    const Binary op = operation(e.token());
    const bool in_float = keeps_excess(e.right(), right.wide);
    /* (as clang: the right side, then the left's address and value) */
    Value v = in_float ? half_operand(e.right()) : value(e.right());
    if (is_declined())
        return {};
    const Place to = lvalue(e.left());
    if (is_declined())
        return {};
    const Value old = left.is_wide() ? wide_load(to, left.wide) : b->load(to);
    Value made;
    Number in;
    if (is_shift(e.token())) {
        in = common_number(left, {.scalar = Scalar::I32});
        v = converted(v, right,
                      {.scalar = count_type(in.scalar, in.is_wide())});
        made = shifted(op, in, converted(old, left, in), v);
    } else {
        in = common_number(left, right);
        if (in_float)
            right = {.scalar = Scalar::F32};
        if (is_half(in.wide)) {
            /* (rounded once, to the type of the object) */
            const Number single = {.scalar = Scalar::F32};
            made = b->binary(op, converted(old, left, single),
                             converted(v, right, single), true, false);
            in = single;
        } else if (in.is_wide()) {
            made = wide_arithmetic(op, in.wide, converted(old, left, in),
                                   converted(v, right, in));
        } else {
            made = b->binary(
                op, converted(old, left, in), converted(v, right, in),
                scalar_is_signed(in.scalar), scalar_is_signed(in.scalar));
        }
    }
    made = converted(made, in, left);
    if (!left.is_wide())
        return stored(to, made);
    wide_copy(to, {.address = made, .align = wide_bytes(left.wide)}, left.wide);
    return to.address;
}

Value Lowering::wide_increment(OperandTree e, WideKind kind)
{
    const Place p = lvalue(e.operand());
    if (is_declined())
        return {};
    Place old = {.address = wide_load(p, kind), .align = wide_bytes(kind)};
    const bool is_post =
        e.kind() == Kind::PostIncrement || e.kind() == Kind::PostDecrement;
    if (is_post && old.address.id == p.address.id) {
        old.address = wide_slot(kind);
        wide_copy(old, p, kind);
    }
    const bool back =
        e.kind() == Kind::PreDecrement || e.kind() == Kind::PostDecrement;
    const Value made = wide_arithmetic(back ? Binary::Sub : Binary::Add, kind,
                                       old.address, wide_one(kind));
    wide_copy(p, {.address = made, .align = wide_bytes(kind)}, kind);
    return is_post ? old.address : p.address;
}

/* the value of e, of a wide type, by an operator that a record has not; none: another expression */
std::optional<Value> Lowering::wide_value(Tree e, WideKind kind)
{
    Value known;
    if (wide_constant(e, kind, known))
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
        return converted(v, *from, {.wide = kind});
    }
    case Kind::Unary: {
        const auto u = as<UnaryTree>(e);
        if (keeps_excess(e, kind)) {
            const Value v = half_operand(e);
            if (is_declined())
                return v;
            const Value made = wide_slot(kind);
            wide().half_from_float(made, kind, v, Scalar::F32);
            return made;
        }
        const Value v = value(u.operand());
        if (is_declined() || u.token() == lex::LexTokenPlus)
            return v;
        const Value made = wide_slot(kind);
        if (u.token() == lex::LexTokenMinus)
            wide().negate(made, v, kind);
        else if (u.token() == lex::LexTokenTilde)
            wide().complement(made, v);
        else
            return {};
        return made;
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
