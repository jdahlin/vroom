/* Wide integer/floating runtime casts. Build target-independent integer
 * operations, retaining guard/sticky bits until one destination rounding.
 * No floating intermediate or runtime helper can discard high integer limbs. */
module;

#include <stdint.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

struct BitintCastBuilder {
    cc::Context *c = nullptr;
    uint32_t loc = 0;
    cc::IdList body;
};
static uint32_t bitint_cast_int_node(cc::BitintCastBuilder *b, I128 v)
{
    return cc::node_integer_new(b->c, v, cc::type_basic(cc::AstTypeInt),
                                b->loc);
}
static uint32_t bitint_cast_u128_node(cc::BitintCastBuilder *b, U128 v)
{
    return cc::node_integer_new(b->c, static_cast<I128>(v),
                                cc::type_basic(cc::AstTypeUint128), b->loc);
}
static uint32_t bitint_cast_rvalue(cc::BitintCastBuilder *b, uint32_t v)
{
    return cc::node_rvalue(b->c, v);
}
static uint32_t bitint_cast_binary(cc::BitintCastBuilder *b, int op, uint32_t a,
                                   uint32_t d)
{
    return cc::binary_build(b->c, op, cc::bitint_cast_rvalue(b, a),
                            cc::bitint_cast_rvalue(b, d), b->loc);
}
static uint32_t bitint_cast_conditional(cc::BitintCastBuilder *b, uint32_t a,
                                        uint32_t y, uint32_t n)
{
    return cc::conditional_build(b->c, cc::bitint_cast_rvalue(b, a),
                                 cc::bitint_cast_rvalue(b, y),
                                 cc::bitint_cast_rvalue(b, n), b->loc);
}
static void bitint_cast_statement_append(cc::BitintCastBuilder *b, uint32_t n)
{
    cc::id_list_append(&b->body, cc::statement_new(b->c, cc::AstNodeExpression,
                                                   b->loc, n, 0, 0));
}
static uint32_t bitint_cast_local_new(cc::BitintCastBuilder *b,
                                      cc::AstQualifiedType t, uint32_t init)
{
    cc::Context *c = b->c;
    uint32_t s = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, b->loc);
    c->syms[s].sc = cc::AstStorageAuto;
    uint32_t n = cc::node_new(c, cc::AstNodeVariable, t, b->loc);
    cc::node_at(c, n)->a = s;
    cc::node_at(c, n)->flags = cc::AstNodeFlagLvalue;
    cc::id_list_append(&b->body,
                       cc::node_new_operands(c, cc::AstNodeDeclaration,
                                             cc::type_basic(cc::AstTypeVoid),
                                             b->loc, s, init));
    return n;
}
static void bitint_cast_assignment_append(cc::BitintCastBuilder *b, uint32_t v,
                                          uint32_t x)
{
    cc::bitint_cast_statement_append(
        b, cc::assignment_build(b->c, 0, v, x, b->loc));
}
static uint32_t bitint_cast_convert(cc::BitintCastBuilder *b, uint32_t v,
                                    cc::AstQualifiedType t)
{
    return cc::conversion_apply(b->c, cc::bitint_cast_rvalue(b, v), t);
}
static uint32_t bitint_cast_view(cc::BitintCastBuilder *b, uint32_t v,
                                 cc::AstQualifiedType t)
{
    cc::Context *c = b->c;
    uint32_t a =
        cc::node_new(c, cc::AstNodeAddress,
                     cc::type_pointer(c, cc::node_at(c, v)->ty), b->loc);
    cc::node_at(c, a)->a = v;
    return cc::dereference_build(
        c, cc::cast_insert(c, a, cc::type_pointer(c, t), cc::AstCastNop),
        b->loc);
}
static uint32_t bitint_cast_finish(cc::BitintCastBuilder *b, uint32_t result,
                                   cc::AstQualifiedType t)
{
    cc::Context *c = b->c;
    cc::bitint_cast_statement_append(b, cc::bitint_cast_rvalue(b, result));
    uint32_t block =
        cc::statement_new(c, cc::AstNodeBlock, b->loc, 0,
                          cc::id_list_freeze(c, &b->body), b->body.size());
    uint32_t n = cc::node_new(c, cc::AstNodeStatementExpression, t, b->loc);
    cc::node_at(c, n)->a = block;
    return n;
}

uint32_t bitint_float_cast_build(cc::Context *c, uint32_t input,
                                 cc::AstQualifiedType to)
{
    cc::AstQualifiedType from = cc::ast_type_unqualified(
                             cc::node_at(c, input)->ty),
                         fp = cc::type_is_float(c, to) ? to : from;
    bool into = cc::type_is_float(c, to),
         x87 = cc::type_kind(c, fp) == cc::AstTypeLongDouble &&
               cc::target_is_x86_64(c) && cc::type_size(c, fp) == 16,
         binary64 = cc::type_size(c, fp) == 8;
    int k = cc::type_kind(c, fp), p = k == cc::AstTypeFloat16    ? 10
                                      : k == cc::AstTypeBfloat16 ? 7
                                      : k == cc::AstTypeFloat    ? 23
                                      : binary64                 ? 52
                                      : x87                      ? 63
                                                                 : 112;
    int bias = 0;
    if (k == cc::AstTypeFloat16) {
        bias = 15;
    } else if (k == cc::AstTypeBfloat16 || k == cc::AstTypeFloat) {
        bias = 127;
    } else if (binary64) {
        bias = 1023;
    } else {
        bias = 16383;
    }
    int eb = 0;
    if (k == cc::AstTypeFloat16) {
        eb = 5;
    } else if (k == cc::AstTypeBfloat16 || k == cc::AstTypeFloat) {
        eb = 8;
    } else if (binary64) {
        eb = 11;
    } else {
        eb = 15;
    }
    cc::AstQualifiedType selected = 0;
    if (into) {
        selected = from;
    } else {
        selected = to;
    }
    unsigned bits = cc::type_integer_bits(c, selected);
    cc::AstQualifiedType ut = cc::type_bitint(c, bits, true),
                         rawty =
                             cc::type_size(c, fp) == 2
                                 ? cc::type_basic(cc::AstTypeUnsignedShort)
                             : cc::type_size(c, fp) == 4
                                 ? cc::type_basic(cc::AstTypeUnsignedInt)
                             : cc::type_size(c, fp) == 8
                                 ? cc::type_basic(cc::AstTypeUnsignedLongLong)
                                 : cc::type_basic(cc::AstTypeUint128);
    cc::BitintCastBuilder b = {.c = c, .loc = cc::node_at(c, input)->loc};
    cc::id_list_init(c, &b.body);
    uint32_t saved = cc::bitint_cast_local_new(&b, from, input);
    if (into) {
        uint32_t neg = cc::bitint_cast_local_new(
            &b, cc::type_basic(cc::AstTypeInt),
            cc::type_is_signed(c, from)
                ? cc::bitint_cast_binary(
                      &b, lex::LexTokenLess, saved,
                      cc::node_integer_new(c, 0, from, b.loc))
                : cc::bitint_cast_int_node(&b, 0));
        uint32_t unsigned_value = cc::bitint_cast_convert(&b, saved, ut);
        uint32_t magnitude = cc::bitint_cast_local_new(
            &b, ut,
            cc::bitint_cast_conditional(
                &b, neg,
                cc::bitint_cast_binary(&b, lex::LexTokenMinus,
                                       cc::node_integer_new(c, 0, ut, b.loc),
                                       unsigned_value),
                unsigned_value));
        /* Count at the declared precision; signed padding is removed by the
   * unsigned magnitude conversion. The zero fallback gives length zero. */
        uint32_t count = cc::builtin_bit_count_bitint(
            c, cc::CcBuiltinClzg, cc::bitint_cast_rvalue(&b, magnitude),
            cc::bitint_cast_int_node(&b, bits), bits, b.loc);
        uint32_t length = cc::bitint_cast_local_new(
            &b, cc::type_basic(cc::AstTypeInt),
            cc::bitint_cast_binary(&b, lex::LexTokenMinus,
                                   cc::bitint_cast_int_node(&b, bits), count));
        /* Keep the leading significand and two rounding bits. Any lower limb
   * contributes to sticky; no floating intermediate can double-round. */
        uint32_t shift = cc::bitint_cast_local_new(
            &b, cc::type_basic(cc::AstTypeInt),
            cc::bitint_cast_conditional(
                &b,
                cc::bitint_cast_binary(&b, lex::LexTokenGreater, length,
                                       cc::bitint_cast_int_node(&b, p + 3)),
                cc::bitint_cast_binary(&b, lex::LexTokenMinus, length,
                                       cc::bitint_cast_int_node(&b, p + 3)),
                cc::bitint_cast_int_node(&b, 0)));
        uint32_t sig = cc::bitint_cast_local_new(
            &b, cc::type_basic(cc::AstTypeUint128),
            cc::bitint_cast_convert(
                &b,
                cc::bitint_cast_binary(&b, lex::LexTokenGreaterGreater,
                                       magnitude, shift),
                cc::type_basic(cc::AstTypeUint128)));
        uint32_t sticky = cc::bitint_cast_binary(
            &b, lex::LexTokenExclamationEqual, magnitude,
            cc::bitint_cast_binary(&b, lex::LexTokenLessLess,
                                   cc::bitint_cast_convert(&b, sig, ut),
                                   shift));
        cc::bitint_cast_assignment_append(
            &b, sig,
            cc::bitint_cast_binary(
                &b, lex::LexTokenPipe, sig,
                cc::bitint_cast_convert(&b, sticky,
                                        cc::type_basic(cc::AstTypeUint128))));
        cc::bitint_cast_assignment_append(
            &b, sig,
            cc::bitint_cast_conditional(
                &b,
                cc::bitint_cast_binary(&b, lex::LexTokenLess, length,
                                       cc::bitint_cast_int_node(&b, p + 3)),
                cc::bitint_cast_binary(
                    &b, lex::LexTokenLessLess, sig,
                    cc::bitint_cast_binary(&b, lex::LexTokenMinus,
                                           cc::bitint_cast_int_node(&b, p + 3),
                                           length)),
                sig));
        uint32_t guard = cc::bitint_cast_local_new(
            &b, cc::type_basic(cc::AstTypeInt),
            cc::bitint_cast_convert(
                &b,
                cc::bitint_cast_binary(&b, lex::LexTokenAmpersand, sig,
                                       cc::bitint_cast_u128_node(&b, 3)),
                cc::type_basic(cc::AstTypeInt)));
        cc::bitint_cast_assignment_append(
            &b, sig,
            cc::bitint_cast_binary(&b, lex::LexTokenGreaterGreater, sig,
                                   cc::bitint_cast_int_node(&b, 2)));
        uint32_t up = cc::bitint_cast_binary(
            &b, lex::LexTokenPipe,
            cc::bitint_cast_binary(&b, lex::LexTokenGreater, guard,
                                   cc::bitint_cast_int_node(&b, 2)),
            cc::bitint_cast_binary(
                &b, lex::LexTokenAmpersand,
                cc::bitint_cast_binary(&b, lex::LexTokenEqualEqual, guard,
                                       cc::bitint_cast_int_node(&b, 2)),
                cc::bitint_cast_convert(
                    &b,
                    cc::bitint_cast_binary(&b, lex::LexTokenAmpersand, sig,
                                           cc::bitint_cast_u128_node(&b, 1)),
                    cc::type_basic(cc::AstTypeInt))));
        cc::bitint_cast_assignment_append(
            &b, sig,
            cc::bitint_cast_binary(
                &b, lex::LexTokenPlus, sig,
                cc::bitint_cast_convert(&b, up,
                                        cc::type_basic(cc::AstTypeUint128))));
        /* Rounding may carry into a new exponent, including overflow to infinity. */
        uint32_t carry = cc::bitint_cast_local_new(
            &b, cc::type_basic(cc::AstTypeInt),
            cc::bitint_cast_convert(
                &b,
                cc::bitint_cast_binary(&b, lex::LexTokenGreaterGreater, sig,
                                       cc::bitint_cast_int_node(&b, p + 1)),
                cc::type_basic(cc::AstTypeInt)));
        cc::bitint_cast_assignment_append(
            &b, sig,
            cc::bitint_cast_binary(&b, lex::LexTokenGreaterGreater, sig,
                                   carry));
        uint32_t exp = cc::bitint_cast_local_new(
            &b, cc::type_basic(cc::AstTypeInt),
            cc::bitint_cast_binary(
                &b, lex::LexTokenPlus,
                cc::bitint_cast_binary(&b, lex::LexTokenPlus, length,
                                       cc::bitint_cast_int_node(&b, bias - 1)),
                carry));
        uint32_t overflow = cc::bitint_cast_local_new(
            &b, cc::type_basic(cc::AstTypeInt),
            cc::bitint_cast_binary(&b, lex::LexTokenGreaterEqual, exp,
                                   cc::bitint_cast_int_node(&b, 2 * bias + 1)));
        cc::bitint_cast_assignment_append(
            &b, exp,
            cc::bitint_cast_conditional(
                &b,
                cc::bitint_cast_binary(&b, lex::LexTokenEqualEqual, length,
                                       cc::bitint_cast_int_node(&b, 0)),
                cc::bitint_cast_int_node(&b, 0),
                cc::bitint_cast_conditional(
                    &b, overflow, cc::bitint_cast_int_node(&b, 2 * bias + 1),
                    exp)));
        U128 selected_2 = 0;
        if (x87) {
            selected_2 = static_cast<U128>(1) << 63;
        } else {
            selected_2 = 0;
        }
        cc::bitint_cast_assignment_append(
            &b, sig,
            cc::bitint_cast_conditional(
                &b, overflow, cc::bitint_cast_u128_node(&b, selected_2), sig));
        uint32_t fraction = 0;
        if (x87) {
            fraction = sig;
        } else {
            fraction = cc::bitint_cast_binary(
                &b, lex::LexTokenAmpersand, sig,
                cc::bitint_cast_u128_node(&b, (static_cast<U128>(1) << p) - 1));
        }
        uint32_t raw = cc::bitint_cast_binary(
            &b, lex::LexTokenPipe, fraction,
            cc::bitint_cast_binary(
                &b, lex::LexTokenLessLess,
                cc::bitint_cast_convert(&b, exp,
                                        cc::type_basic(cc::AstTypeUint128)),
                cc::bitint_cast_int_node(&b, x87 ? 64 : p)));
        raw = cc::bitint_cast_binary(
            &b, lex::LexTokenPipe, raw,
            cc::bitint_cast_binary(
                &b, lex::LexTokenLessLess,
                cc::bitint_cast_convert(&b, neg,
                                        cc::type_basic(cc::AstTypeUint128)),
                cc::bitint_cast_int_node(&b, x87 ? 79 : p + eb)));
        uint32_t storage = cc::bitint_cast_local_new(
            &b, rawty, cc::bitint_cast_convert(&b, raw, rawty));
        return cc::bitint_cast_finish(&b, cc::bitint_cast_view(&b, storage, to),
                                      to);
    }
    /* Interpret the actual target format: x87 has an explicit integer bit,
  * while every IEEE format has an implicit one for normal values. */
    uint32_t raw = cc::bitint_cast_local_new(
        &b, cc::type_basic(cc::AstTypeUint128),
        cc::bitint_cast_convert(&b, cc::bitint_cast_view(&b, saved, rawty),
                                cc::type_basic(cc::AstTypeUint128)));
    uint32_t neg = cc::bitint_cast_local_new(
        &b, cc::type_basic(cc::AstTypeInt),
        cc::bitint_cast_convert(
            &b,
            cc::bitint_cast_binary(
                &b, lex::LexTokenAmpersand,
                cc::bitint_cast_binary(
                    &b, lex::LexTokenGreaterGreater, raw,
                    cc::bitint_cast_int_node(&b, x87 ? 79 : p + eb)),
                cc::bitint_cast_u128_node(&b, 1)),
            cc::type_basic(cc::AstTypeInt)));
    uint32_t encoded = cc::bitint_cast_local_new(
        &b, cc::type_basic(cc::AstTypeInt),
        cc::bitint_cast_convert(
            &b,
            cc::bitint_cast_binary(
                &b, lex::LexTokenAmpersand,
                cc::bitint_cast_binary(
                    &b, lex::LexTokenGreaterGreater, raw,
                    cc::bitint_cast_int_node(&b, x87 ? 64 : p)),
                cc::bitint_cast_u128_node(&b, static_cast<U128>(2 * bias + 1))),
            cc::type_basic(cc::AstTypeInt)));
    uint32_t exp = cc::bitint_cast_local_new(
        &b, cc::type_basic(cc::AstTypeInt),
        cc::bitint_cast_binary(&b, lex::LexTokenMinus, encoded,
                               cc::bitint_cast_int_node(&b, bias)));
    uint32_t sig = cc::bitint_cast_local_new(
        &b, cc::type_basic(cc::AstTypeUint128),
        cc::bitint_cast_binary(
            &b, lex::LexTokenAmpersand, raw,
            cc::bitint_cast_u128_node(
                &b, (static_cast<U128>(1) << (x87 ? 64 : p)) - 1)));
    if (!x87)
        cc::bitint_cast_assignment_append(
            &b, sig,
            cc::bitint_cast_binary(
                &b, lex::LexTokenPipe, sig,
                cc::bitint_cast_u128_node(&b, static_cast<U128>(1) << p)));
    uint32_t value = cc::bitint_cast_local_new(
        &b, ut, cc::node_integer_new(c, 0, ut, b.loc));
    /* A conditional keeps every generated shift bounded. Invalid conversions
  * have no C value requirement; return zero, without allocating by exponent. */
    uint32_t valid = cc::bitint_cast_binary(
        &b, lex::LexTokenAmpersand,
        cc::bitint_cast_binary(&b, lex::LexTokenGreaterEqual, exp,
                               cc::bitint_cast_int_node(&b, 0)),
        cc::bitint_cast_binary(&b, lex::LexTokenLess, exp,
                               cc::bitint_cast_int_node(&b, bits)));
    valid = cc::bitint_cast_binary(
        &b, lex::LexTokenAmpersand, valid,
        cc::bitint_cast_binary(&b, lex::LexTokenExclamationEqual, encoded,
                               cc::bitint_cast_int_node(&b, 2 * bias + 1)));
    uint32_t converted = cc::bitint_cast_conditional(
        &b,
        cc::bitint_cast_binary(&b, lex::LexTokenGreaterEqual, exp,
                               cc::bitint_cast_int_node(&b, p)),
        cc::bitint_cast_binary(
            &b, lex::LexTokenLessLess, cc::bitint_cast_convert(&b, sig, ut),
            cc::bitint_cast_binary(&b, lex::LexTokenMinus, exp,
                                   cc::bitint_cast_int_node(&b, p))),
        cc::bitint_cast_convert(
            &b,
            cc::bitint_cast_binary(
                &b, lex::LexTokenGreaterGreater, sig,
                cc::bitint_cast_binary(&b, lex::LexTokenMinus,
                                       cc::bitint_cast_int_node(&b, p), exp)),
            ut));
    cc::bitint_cast_assignment_append(
        &b, value,
        cc::bitint_cast_conditional(&b, valid, converted,
                                    cc::node_integer_new(c, 0, ut, b.loc)));
    cc::bitint_cast_assignment_append(
        &b, value,
        cc::bitint_cast_conditional(
            &b, neg,
            cc::bitint_cast_binary(&b, lex::LexTokenMinus,
                                   cc::node_integer_new(c, 0, ut, b.loc),
                                   value),
            value));
    return cc::bitint_cast_finish(&b, cc::bitint_cast_convert(&b, value, to),
                                  to);
}

} // namespace cc

} // extern "C++"
