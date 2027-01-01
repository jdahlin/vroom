/* Wide constant values are constructed only while parsing. Published AST words
 * are immutable, including while emitters concurrently evaluate initializers. */
module;

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "common/big-integer.h"
#include "common/literal.h"
#include "frontend/cplusplus/c/constant-operations.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

static bool bitint_value_is_valid(Context *c, const Value *v)
{
    return v->kind == ValueKind::Bitint && v->nbig && v->big <= c->nlist &&
           v->nbig <= c->nlist - v->big;
}
bool bitint_value_is_nonzero(Context *c, const Value *v)
{
    return bitint_value_is_valid(c, v) &&
           common::vbi_nz(c->lists + v->big, v->nbig);
}

/* the number v, a constant integer of type t, is */
common::BigInteger constant_big_integer(Context *c, const Value *v,
                                        AstQualifiedType t)
{
    const bool is_signed = type_is_signed(c, t);
    if (v->kind == ValueKind::Bitint)
        return common::BigInteger::of_limbs({c->lists + v->big, v->nbig},
                                            is_signed);
    return common::BigInteger::of(v->i, is_signed);
}

/* the node of `number`, wrapped to the wide type t */
static uint32_t bitint_node_new(Context *c, const common::BigInteger &number,
                                AstQualifiedType t, uint32_t loc)
{
    const common::BigInteger wrapped =
        number.wrapped(type_integer_bits(c, t), type_is_signed(c, t));
    const auto count = static_cast<uint32_t>(type_size(c, t) / 4);
    const uint32_t n = node_new(c, AstNodeKind::BitintNumber, t, loc);
    node_at(c, n)->a = c->nlist;
    node_at(c, n)->b = count;
    for (uint32_t i = 0; i < count; i++)
        c->lists[c->nlist++] = wrapped.limb(i);
    return n;
}
uint32_t bitint_node_new_integer(Context *c, I128 value, AstQualifiedType t,
                                 uint32_t loc)
{
    return bitint_node_new(c, common::BigInteger::of(value, true), t, loc);
}
uint32_t bitint_literal_parse(Context *c, const char *s, size_t len,
                              unsigned base, bool unsign, uint32_t loc)
{
    std::string_view digits(s, len);
    if (base == 16 || base == 2)
        digits.remove_prefix(2);
    const common::BigInteger number =
        common::BigInteger::of_digits(digits, base);
    const uint64_t bits = std::max(number.bits(), uint64_t{1}) + !unsign;
    if (bits > 8388608)
        report_fatal(
            c, loc,
            "bit-precise integer literal exceeds maximum supported width");
    return bitint_node_new(
        c, number, type_bitint(c, static_cast<unsigned>(bits), unsign), loc);
}

/* q truncated to a type of `bits` bits; false: it is out of its range, and
   the result the nearest value, as the scalar evaluator has it (of a NaN 0),
   which is no constant expression */
static bool bitint_from_float(common::BigInteger *out, unsigned bits, bool sign,
                              U128 q)
{
    if (common::softfloat_is_nan(q))
        return false;
    *out = common::BigInteger::of_binary128(q);
    if (!common::softfloat_is_infinity(q) && out->fits(bits, sign))
        return true;
    const bool negative = out->is_negative();
    *out = common::BigInteger();
    if (negative && sign)
        *out = common::BigInteger::power_of_two(bits - 1).negated();
    else if (!negative)
        *out = common::BigInteger::power_of_two(bits - sign)
                   .minus(common::BigInteger::of(1, false));
    return false;
}

/* Exactness constraints are checked before implicit constexpr conversion. */
bool bitint_conversion_is_exact(Context *c, const Value *v,
                                AstQualifiedType from, AstQualifiedType to)
{
    if (!bitint_value_is_valid(c, v))
        return false;
    const common::BigInteger number = constant_big_integer(c, v, from);
    if (type_is_float(c, to))
        return number.is_exact_in(constant_float_format(c, to));
    if (type_kind(c, to) == AstTypeKind::Bool)
        return number.fits(1, false);
    return !type_is_integer(c, to) ||
           number.fits(type_integer_bits(c, to), type_is_signed(c, to));
}

/* Read-only cases: these may run in parallel data emitters. Arithmetic that
 * needs new words is folded by cc_bitint_node_fold during parser construction. */
bool bitint_read_eval(Context *c, uint32_t n, Value *v)
{
    const Node *x = node_at(c, n);
    Value a{}, b{};
    if (x->op == AstNodeKind::BitintNumber) {
        if (!x->b || x->a > c->nlist || x->b > c->nlist - x->a)
            return false;
        memset(v, 0, sizeof(*v));
        v->kind = ValueKind::Bitint;
        v->ice = !(x->aux & AstNumberNotIce);
        v->big = x->a;
        v->nbig = x->b;
        for (uint32_t i = 0; i < x->b && i < 4; i++)
            v->i = static_cast<I128>(
                static_cast<U128>(v->i) |
                (static_cast<U128>(c->lists[x->a + i]) << (i * 32)));
        return true;
    }
    if (x->op == AstNodeKind::Cast && constant_eval(c, x->a, &a) &&
        a.kind == ValueKind::Bitint) {
        if (x->cast_kind() == AstCastKind::Nop && type_is_bitint(c, x->ty) &&
            node_at(c, x->a)->ty == x->ty) {
            *v = a;
            return true;
        }
        if (x->cast_kind() == AstCastKind::IntegerToFloat &&
            type_is_float(c, x->ty)) {
            *v = a;
            return constant_number_convert(c, v, node_at(c, x->a)->ty, x->ty);
        }
        if (x->cast_kind() == AstCastKind::Bool) {
            *v = VCC_LITERAL(Value, .kind = ValueKind::Integer, .ice = a.ice,
                             .i = bitint_value_is_nonzero(c, &a));
            return true;
        }
        if (type_is_integer(c, x->ty) && !type_is_bitint(c, x->ty)) {
            *v = VCC_LITERAL(Value, .kind = ValueKind::Integer, .ice = a.ice,
                             .i = constant_truncate(c, a.i, x->ty));
            return true;
        }
    }
    if (x->op == AstNodeKind::Unary && x->aux == lex::LexTokenExclamation &&
        constant_eval(c, x->a, &a) && a.kind == ValueKind::Bitint) {
        *v = VCC_LITERAL(Value, .kind = ValueKind::Integer, .ice = a.ice,
                         .i = !bitint_value_is_nonzero(c, &a));
        return true;
    }
    if (x->op == AstNodeKind::Binary && !type_is_bitint(c, x->ty) &&
        constant_eval(c, x->a, &a) && constant_eval(c, x->b, &b) &&
        a.kind == ValueKind::Bitint && b.kind == ValueKind::Bitint) {
        common::Comparison comparison{};
        if (!comparison_of(x->aux, &comparison))
            return false;
        const int order =
            constant_big_integer(c, &a, node_at(c, x->a)->ty)
                .compare(constant_big_integer(c, &b, node_at(c, x->b)->ty));
        *v = VCC_LITERAL(
            Value, .kind = ValueKind::Integer, .ice = a.ice && b.ice,
            .i = common::integer_compare(comparison, true, order, 0));
        return true;
    }
    return false;
}

/* the value of x, a cast or an operation of the wide type x->ty on a and b */
struct WideResult {
    common::BigInteger value; /* before it is wrapped to the type */
    bool folded = false;
    bool ice = false;
    bool overflowed = false; /* as -Winteger-overflow understands it */
};
static WideResult bitint_operate(Context *c, const Node *x, const Value &a)
{
    WideResult made;
    made.ice = a.ice;
    const unsigned bits = type_integer_bits(c, x->ty);
    const bool is_signed = type_is_signed(c, x->ty);
    if (x->op == AstNodeKind::Cast && a.kind == ValueKind::Float) {
        made.folded = true;
        const bool valid =
            bitint_from_float(&made.value, bits, is_signed,
                              a.ld ? a.q : common::softfloat_of_double(a.f));
        made.ice = node_at(c, x->a)->op == AstNodeKind::FloatNumber && valid;
        made.overflowed = !valid;
        return made;
    }
    made.value = constant_big_integer(c, &a, node_at(c, x->a)->ty);
    if (x->op == AstNodeKind::Cast ||
        (x->op == AstNodeKind::Unary && x->aux == lex::LexTokenPlus)) {
        made.folded = true;
        return made;
    }
    common::IntegerOperation operation{};
    common::BigInteger by;
    if (x->op == AstNodeKind::Unary) {
        if (x->aux != lex::LexTokenMinus && x->aux != lex::LexTokenTilde)
            return made;
        operation = common::IntegerOperation::Complement;
        if (x->aux == lex::LexTokenMinus)
            operation = common::IntegerOperation::Negate;
    } else {
        Value b{};
        if (!integer_operation_of(x->aux, &operation) ||
            !constant_eval(c, x->b, &b) ||
            (b.kind != ValueKind::Integer && b.kind != ValueKind::Bitint))
            return made;
        made.ice = made.ice && b.ice;
        by = constant_big_integer(c, &b, node_at(c, x->b)->ty);
    }
    const bool shift = operation == common::IntegerOperation::ShiftLeft ||
                       operation == common::IntegerOperation::ShiftRight;
    const bool divides = operation == common::IntegerOperation::Divide ||
                         operation == common::IntegerOperation::Remainder;
    if (shift && (by.is_negative() || by.saturated() >= bits))
        return made;
    /* (the least value divided by -1 is no constant, as 0 is no divisor) */
    if (divides &&
        (by.is_zero() ||
         (is_signed && !made.value.divided(by, false).fits(bits, true))))
        return made;
    made.folded = true;
    made.value = made.value.operate(operation, by);
    made.overflowed = is_signed && !shift && !made.value.fits(bits, true);
    return made;
}
uint32_t bitint_node_fold(Context *c, uint32_t node_index)
{
    const Node *x = node_at(c, node_index);
    AstQualifiedType to = x->ty;
    bool large = type_is_bitint(c, to);
    Value a{}, v{};
    if (x->op != AstNodeKind::Cast && x->op != AstNodeKind::Unary &&
        x->op != AstNodeKind::Binary)
        return node_index;
    if (!large && !type_is_bitint(c, node_at(c, x->a)->ty) &&
        (x->op != AstNodeKind::Binary ||
         !type_is_bitint(c, node_at(c, x->b)->ty)))
        return node_index;
    bool grammar =
        constexpr_initializer_is_ok(c, x->a) &&
        (x->op != AstNodeKind::Binary || constexpr_initializer_is_ok(c, x->b));
    if (bitint_read_eval(c, node_index, &v) && v.kind == ValueKind::Integer) {
        uint32_t result = node_integer_new(c, v.i, to, x->loc);
        node_at(c, result)->aux |= (!v.ice ? AstNumberNotIce : 0) |
                                   (!grammar ? AstNumberNotConstexpr : 0);
        return result;
    }
    if (!large || !constant_eval(c, x->a, &a) ||
        (a.kind != ValueKind::Integer && a.kind != ValueKind::Bitint &&
         !(x->op == AstNodeKind::Cast && a.kind == ValueKind::Float)))
        return node_index;
    const WideResult made = bitint_operate(c, x, a);
    if (!made.folded)
        return node_index;
    const bool overflowed = made.overflowed && x->op != AstNodeKind::Cast;
    const uint32_t result = bitint_node_new(c, made.value, to, x->loc);
    node_at(c, result)->aux =
        (!made.ice || made.overflowed ? AstNumberNotIce : 0) |
        (!grammar || made.overflowed ? AstNumberNotConstexpr : 0);
    if (!overflowed)
        return result;
    node_at(c, result)->flags |= AstNodeFlagOverflowReported;
    if (!c->dead && !c->unevaluated &&
        !(node_at(c, x->a)->flags & AstNodeFlagOverflowReported) &&
        (x->op != AstNodeKind::Binary ||
         !(node_at(c, x->b)->flags & AstNodeFlagOverflowReported))) {
        common::OwnedBuffer value;
        made.value.wrapped(type_integer_bits(c, to), true)
            .append_decimal(value.get(), true);
        report_warning(c, diag::warning_of("integer-overflow"), x->loc, {}, {},
                       "overflow in expression; result is %s with type '%s'",
                       value.data(), tyname(c, to));
    }
    return result;
}

} // namespace cc

} // extern "C++"
