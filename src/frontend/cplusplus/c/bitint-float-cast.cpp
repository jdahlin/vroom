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
    Context *c = nullptr;
    uint32_t loc = 0;
    IdList body;
};
static uint32_t bitint_cast_int_node(BitintCastBuilder *b, I128 v)
{
    return node_integer_new(b->c, v, type_basic(AstTypeInt), b->loc);
}
static uint32_t bitint_cast_u128_node(BitintCastBuilder *b, U128 v)
{
    return node_integer_new(b->c, static_cast<I128>(v),
                            type_basic(AstTypeUint128), b->loc);
}
static uint32_t bitint_cast_rvalue(BitintCastBuilder *b, uint32_t v)
{
    return node_rvalue(b->c, v);
}
static uint32_t bitint_cast_binary(BitintCastBuilder *b, int op, uint32_t a,
                                   uint32_t d)
{
    return binary_build(b->c, op, bitint_cast_rvalue(b, a),
                        bitint_cast_rvalue(b, d), b->loc);
}
static uint32_t bitint_cast_conditional(BitintCastBuilder *b, uint32_t a,
                                        uint32_t y, uint32_t n)
{
    return conditional_build(b->c, bitint_cast_rvalue(b, a),
                             bitint_cast_rvalue(b, y), bitint_cast_rvalue(b, n),
                             b->loc);
}
static void bitint_cast_statement_append(BitintCastBuilder *b, uint32_t n)
{
    id_list_append(&b->body,
                   statement_new(b->c, AstNodeExpression, b->loc, n, 0, 0));
}
static uint32_t bitint_cast_local_new(BitintCastBuilder *b, AstQualifiedType t,
                                      uint32_t init)
{
    Context *c = b->c;
    uint32_t s = symbol_new(c, AstSymbolVariable, 0, t, b->loc);
    c->syms[s].sc = AstStorageAuto;
    uint32_t n = node_new(c, AstNodeVariable, t, b->loc);
    node_at(c, n)->a = s;
    node_at(c, n)->flags = AstNodeFlagLvalue;
    id_list_append(&b->body,
                   node_new_operands(c, AstNodeDeclaration,
                                     type_basic(AstTypeVoid), b->loc, s, init));
    return n;
}
static void bitint_cast_assignment_append(BitintCastBuilder *b, uint32_t v,
                                          uint32_t x)
{
    bitint_cast_statement_append(b, assignment_build(b->c, 0, v, x, b->loc));
}
static uint32_t bitint_cast_convert(BitintCastBuilder *b, uint32_t v,
                                    AstQualifiedType t)
{
    return conversion_apply(b->c, bitint_cast_rvalue(b, v), t);
}
static uint32_t bitint_cast_view(BitintCastBuilder *b, uint32_t v,
                                 AstQualifiedType t)
{
    Context *c = b->c;
    uint32_t a =
        node_new(c, AstNodeAddress, type_pointer(c, node_at(c, v)->ty), b->loc);
    node_at(c, a)->a = v;
    return dereference_build(
        c, cast_insert(c, a, type_pointer(c, t), AstCastNop), b->loc);
}
static uint32_t bitint_cast_finish(BitintCastBuilder *b, uint32_t result,
                                   AstQualifiedType t)
{
    Context *c = b->c;
    bitint_cast_statement_append(b, bitint_cast_rvalue(b, result));
    uint32_t block = statement_new(c, AstNodeBlock, b->loc, 0,
                                   id_list_freeze(c, &b->body), b->body.size());
    uint32_t n = node_new(c, AstNodeStatementExpression, t, b->loc);
    node_at(c, n)->a = block;
    return n;
}

uint32_t bitint_float_cast_build(Context *c, uint32_t input,
                                 AstQualifiedType to)
{
    AstQualifiedType from = ast_type_unqualified(node_at(c, input)->ty),
                     fp = type_is_float(c, to) ? to : from;
    bool into = type_is_float(c, to),
         x87 = type_kind(c, fp) == AstTypeLongDouble && target_is_x86_64(c) &&
               type_size(c, fp) == 16,
         binary64 = type_size(c, fp) == 8;
    int k = type_kind(c, fp), p = k == AstTypeFloat16    ? 10
                                  : k == AstTypeBfloat16 ? 7
                                  : k == AstTypeFloat    ? 23
                                  : binary64             ? 52
                                  : x87                  ? 63
                                                         : 112;
    int bias = 0;
    if (k == AstTypeFloat16) {
        bias = 15;
    } else if (k == AstTypeBfloat16 || k == AstTypeFloat) {
        bias = 127;
    } else if (binary64) {
        bias = 1023;
    } else {
        bias = 16383;
    }
    int eb = 0;
    if (k == AstTypeFloat16) {
        eb = 5;
    } else if (k == AstTypeBfloat16 || k == AstTypeFloat) {
        eb = 8;
    } else if (binary64) {
        eb = 11;
    } else {
        eb = 15;
    }
    AstQualifiedType selected = 0;
    if (into) {
        selected = from;
    } else {
        selected = to;
    }
    unsigned bits = type_integer_bits(c, selected);
    AstQualifiedType ut = type_bitint(c, bits, true),
                     rawty = type_size(c, fp) == 2
                                 ? type_basic(AstTypeUnsignedShort)
                             : type_size(c, fp) == 4
                                 ? type_basic(AstTypeUnsignedInt)
                             : type_size(c, fp) == 8
                                 ? type_basic(AstTypeUnsignedLongLong)
                                 : type_basic(AstTypeUint128);
    BitintCastBuilder b = {.c = c, .loc = node_at(c, input)->loc};
    id_list_init(c, &b.body);
    uint32_t saved = bitint_cast_local_new(&b, from, input);
    if (into) {
        uint32_t neg = bitint_cast_local_new(
            &b, type_basic(AstTypeInt),
            type_is_signed(c, from)
                ? bitint_cast_binary(&b, lex::LexTokenLess, saved,
                                     node_integer_new(c, 0, from, b.loc))
                : bitint_cast_int_node(&b, 0));
        uint32_t unsigned_value = bitint_cast_convert(&b, saved, ut);
        uint32_t magnitude = bitint_cast_local_new(
            &b, ut,
            bitint_cast_conditional(
                &b, neg,
                bitint_cast_binary(&b, lex::LexTokenMinus,
                                   node_integer_new(c, 0, ut, b.loc),
                                   unsigned_value),
                unsigned_value));
        /* Count at the declared precision; signed padding is removed by the
   * unsigned magnitude conversion. The zero fallback gives length zero. */
        uint32_t count = builtin_bit_count_bitint(
            c, CcBuiltinClzg, bitint_cast_rvalue(&b, magnitude),
            bitint_cast_int_node(&b, bits), bits, b.loc);
        uint32_t length = bitint_cast_local_new(
            &b, type_basic(AstTypeInt),
            bitint_cast_binary(&b, lex::LexTokenMinus,
                               bitint_cast_int_node(&b, bits), count));
        /* Keep the leading significand and two rounding bits. Any lower limb
   * contributes to sticky; no floating intermediate can double-round. */
        uint32_t shift = bitint_cast_local_new(
            &b, type_basic(AstTypeInt),
            bitint_cast_conditional(
                &b,
                bitint_cast_binary(&b, lex::LexTokenGreater, length,
                                   bitint_cast_int_node(&b, p + 3)),
                bitint_cast_binary(&b, lex::LexTokenMinus, length,
                                   bitint_cast_int_node(&b, p + 3)),
                bitint_cast_int_node(&b, 0)));
        uint32_t sig = bitint_cast_local_new(
            &b, type_basic(AstTypeUint128),
            bitint_cast_convert(&b,
                                bitint_cast_binary(&b,
                                                   lex::LexTokenGreaterGreater,
                                                   magnitude, shift),
                                type_basic(AstTypeUint128)));
        uint32_t sticky = bitint_cast_binary(
            &b, lex::LexTokenExclamationEqual, magnitude,
            bitint_cast_binary(&b, lex::LexTokenLessLess,
                               bitint_cast_convert(&b, sig, ut), shift));
        bitint_cast_assignment_append(
            &b, sig,
            bitint_cast_binary(
                &b, lex::LexTokenPipe, sig,
                bitint_cast_convert(&b, sticky, type_basic(AstTypeUint128))));
        bitint_cast_assignment_append(
            &b, sig,
            bitint_cast_conditional(
                &b,
                bitint_cast_binary(&b, lex::LexTokenLess, length,
                                   bitint_cast_int_node(&b, p + 3)),
                bitint_cast_binary(
                    &b, lex::LexTokenLessLess, sig,
                    bitint_cast_binary(&b, lex::LexTokenMinus,
                                       bitint_cast_int_node(&b, p + 3),
                                       length)),
                sig));
        uint32_t guard = bitint_cast_local_new(
            &b, type_basic(AstTypeInt),
            bitint_cast_convert(
                &b,
                bitint_cast_binary(&b, lex::LexTokenAmpersand, sig,
                                   bitint_cast_u128_node(&b, 3)),
                type_basic(AstTypeInt)));
        bitint_cast_assignment_append(
            &b, sig,
            bitint_cast_binary(&b, lex::LexTokenGreaterGreater, sig,
                               bitint_cast_int_node(&b, 2)));
        uint32_t up = bitint_cast_binary(
            &b, lex::LexTokenPipe,
            bitint_cast_binary(&b, lex::LexTokenGreater, guard,
                               bitint_cast_int_node(&b, 2)),
            bitint_cast_binary(
                &b, lex::LexTokenAmpersand,
                bitint_cast_binary(&b, lex::LexTokenEqualEqual, guard,
                                   bitint_cast_int_node(&b, 2)),
                bitint_cast_convert(
                    &b,
                    bitint_cast_binary(&b, lex::LexTokenAmpersand, sig,
                                       bitint_cast_u128_node(&b, 1)),
                    type_basic(AstTypeInt))));
        bitint_cast_assignment_append(
            &b, sig,
            bitint_cast_binary(
                &b, lex::LexTokenPlus, sig,
                bitint_cast_convert(&b, up, type_basic(AstTypeUint128))));
        /* Rounding may carry into a new exponent, including overflow to infinity. */
        uint32_t carry = bitint_cast_local_new(
            &b, type_basic(AstTypeInt),
            bitint_cast_convert(
                &b,
                bitint_cast_binary(&b, lex::LexTokenGreaterGreater, sig,
                                   bitint_cast_int_node(&b, p + 1)),
                type_basic(AstTypeInt)));
        bitint_cast_assignment_append(
            &b, sig,
            bitint_cast_binary(&b, lex::LexTokenGreaterGreater, sig, carry));
        uint32_t exp = bitint_cast_local_new(
            &b, type_basic(AstTypeInt),
            bitint_cast_binary(
                &b, lex::LexTokenPlus,
                bitint_cast_binary(&b, lex::LexTokenPlus, length,
                                   bitint_cast_int_node(&b, bias - 1)),
                carry));
        uint32_t overflow = bitint_cast_local_new(
            &b, type_basic(AstTypeInt),
            bitint_cast_binary(&b, lex::LexTokenGreaterEqual, exp,
                               bitint_cast_int_node(&b, 2 * bias + 1)));
        bitint_cast_assignment_append(
            &b, exp,
            bitint_cast_conditional(
                &b,
                bitint_cast_binary(&b, lex::LexTokenEqualEqual, length,
                                   bitint_cast_int_node(&b, 0)),
                bitint_cast_int_node(&b, 0),
                bitint_cast_conditional(&b, overflow,
                                        bitint_cast_int_node(&b, 2 * bias + 1),
                                        exp)));
        U128 selected_2 = 0;
        if (x87) {
            selected_2 = static_cast<U128>(1) << 63;
        } else {
            selected_2 = 0;
        }
        bitint_cast_assignment_append(
            &b, sig,
            bitint_cast_conditional(
                &b, overflow, bitint_cast_u128_node(&b, selected_2), sig));
        uint32_t fraction = 0;
        if (x87) {
            fraction = sig;
        } else {
            fraction = bitint_cast_binary(
                &b, lex::LexTokenAmpersand, sig,
                bitint_cast_u128_node(&b, (static_cast<U128>(1) << p) - 1));
        }
        uint32_t raw = bitint_cast_binary(
            &b, lex::LexTokenPipe, fraction,
            bitint_cast_binary(
                &b, lex::LexTokenLessLess,
                bitint_cast_convert(&b, exp, type_basic(AstTypeUint128)),
                bitint_cast_int_node(&b, x87 ? 64 : p)));
        raw = bitint_cast_binary(
            &b, lex::LexTokenPipe, raw,
            bitint_cast_binary(
                &b, lex::LexTokenLessLess,
                bitint_cast_convert(&b, neg, type_basic(AstTypeUint128)),
                bitint_cast_int_node(&b, x87 ? 79 : p + eb)));
        uint32_t storage = bitint_cast_local_new(
            &b, rawty, bitint_cast_convert(&b, raw, rawty));
        return bitint_cast_finish(&b, bitint_cast_view(&b, storage, to), to);
    }
    /* Interpret the actual target format: x87 has an explicit integer bit,
  * while every IEEE format has an implicit one for normal values. */
    uint32_t raw = bitint_cast_local_new(
        &b, type_basic(AstTypeUint128),
        bitint_cast_convert(&b, bitint_cast_view(&b, saved, rawty),
                            type_basic(AstTypeUint128)));
    uint32_t neg = bitint_cast_local_new(
        &b, type_basic(AstTypeInt),
        bitint_cast_convert(
            &b,
            bitint_cast_binary(
                &b, lex::LexTokenAmpersand,
                bitint_cast_binary(&b, lex::LexTokenGreaterGreater, raw,
                                   bitint_cast_int_node(&b, x87 ? 79 : p + eb)),
                bitint_cast_u128_node(&b, 1)),
            type_basic(AstTypeInt)));
    uint32_t encoded = bitint_cast_local_new(
        &b, type_basic(AstTypeInt),
        bitint_cast_convert(
            &b,
            bitint_cast_binary(
                &b, lex::LexTokenAmpersand,
                bitint_cast_binary(&b, lex::LexTokenGreaterGreater, raw,
                                   bitint_cast_int_node(&b, x87 ? 64 : p)),
                bitint_cast_u128_node(&b, static_cast<U128>(2 * bias + 1))),
            type_basic(AstTypeInt)));
    uint32_t exp = bitint_cast_local_new(
        &b, type_basic(AstTypeInt),
        bitint_cast_binary(&b, lex::LexTokenMinus, encoded,
                           bitint_cast_int_node(&b, bias)));
    uint32_t sig = bitint_cast_local_new(
        &b, type_basic(AstTypeUint128),
        bitint_cast_binary(
            &b, lex::LexTokenAmpersand, raw,
            bitint_cast_u128_node(&b, (static_cast<U128>(1) << (x87 ? 64 : p)) -
                                          1)));
    if (!x87)
        bitint_cast_assignment_append(
            &b, sig,
            bitint_cast_binary(
                &b, lex::LexTokenPipe, sig,
                bitint_cast_u128_node(&b, static_cast<U128>(1) << p)));
    uint32_t value =
        bitint_cast_local_new(&b, ut, node_integer_new(c, 0, ut, b.loc));
    /* A conditional keeps every generated shift bounded. Invalid conversions
  * have no C value requirement; return zero, without allocating by exponent. */
    uint32_t valid =
        bitint_cast_binary(&b, lex::LexTokenAmpersand,
                           bitint_cast_binary(&b, lex::LexTokenGreaterEqual,
                                              exp, bitint_cast_int_node(&b, 0)),
                           bitint_cast_binary(&b, lex::LexTokenLess, exp,
                                              bitint_cast_int_node(&b, bits)));
    valid = bitint_cast_binary(
        &b, lex::LexTokenAmpersand, valid,
        bitint_cast_binary(&b, lex::LexTokenExclamationEqual, encoded,
                           bitint_cast_int_node(&b, 2 * bias + 1)));
    uint32_t converted = bitint_cast_conditional(
        &b,
        bitint_cast_binary(&b, lex::LexTokenGreaterEqual, exp,
                           bitint_cast_int_node(&b, p)),
        bitint_cast_binary(&b, lex::LexTokenLessLess,
                           bitint_cast_convert(&b, sig, ut),
                           bitint_cast_binary(&b, lex::LexTokenMinus, exp,
                                              bitint_cast_int_node(&b, p))),
        bitint_cast_convert(
            &b,
            bitint_cast_binary(&b, lex::LexTokenGreaterGreater, sig,
                               bitint_cast_binary(&b, lex::LexTokenMinus,
                                                  bitint_cast_int_node(&b, p),
                                                  exp)),
            ut));
    bitint_cast_assignment_append(
        &b, value,
        bitint_cast_conditional(&b, valid, converted,
                                node_integer_new(c, 0, ut, b.loc)));
    bitint_cast_assignment_append(
        &b, value,
        bitint_cast_conditional(
            &b, neg,
            bitint_cast_binary(&b, lex::LexTokenMinus,
                               node_integer_new(c, 0, ut, b.loc), value),
            value));
    return bitint_cast_finish(&b, bitint_cast_convert(&b, value, to), to);
}

} // namespace cc

} // extern "C++"
