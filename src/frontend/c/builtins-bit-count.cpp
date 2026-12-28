/* vcc front end: popcount, clz and ctz (the generic forms) lowered to ordinary code; see builtin-table.c for where a builtin's other facts live */
#include <bit>
#include "cc-internal.h"

namespace cc
{

/* A fixed-width bit operation used by the generic forms. */
static uint32_t builtin_bit_count_fixed(cc::Context *c, int id, uint32_t x,
                                        bool wide, uint32_t loc)
{
    cc::IdList args;
    int fid = 0;
    if (id == cc::CcBuiltinClzg) {
        if (wide) {
            fid = cc::CcBuiltinClzll;
        } else {
            fid = cc::CcBuiltinClz;
        }
    } else if (id == cc::CcBuiltinCtzg) {
        if (wide) {
            fid = cc::CcBuiltinCtzll;
        } else {
            fid = cc::CcBuiltinCtz;
        }
    } else if (wide) {
        fid = cc::CcBuiltinPopcountll;
    } else {
        fid = cc::CcBuiltinPopcount;
    }
    cc::id_list_init(c, &args);
    cc::id_list_append(&args, x);
    return cc::builtin_node_new(c, fid, cc::type_basic(cc::AstTypeInt), loc,
                                &args);
}

/* A compact limb loop keeps the AST independent of the integer precision.
 * Explicit declarations preserve operand snapshots across loop iterations. */
CC_PRIVATE uint32_t lowering_local_new(cc::Context *c, cc::IdList *body,
                                       cc::AstQualifiedType t, uint32_t init,
                                       uint32_t loc)
{
    uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, loc);
    c->syms[sym].sc = cc::AstStorageAuto;
    uint32_t var = cc::node_new(c, cc::AstNodeVariable, t, loc);
    cc::node_at(c, var)->a = sym;
    cc::node_at(c, var)->flags = cc::AstNodeFlagLvalue;
    cc::id_list_append(body,
                       cc::node_new_operands(c, cc::AstNodeDeclaration,
                                             cc::type_basic(cc::AstTypeVoid),
                                             loc, sym, init));
    return var;
}

CC_PRIVATE void lowering_statement_append(cc::Context *c, cc::IdList *body,
                                          uint32_t n, uint32_t loc)
{
    cc::id_list_append(
        body, cc::statement_new(c, cc::AstNodeExpression, loc, n, 0, 0));
}

CC_PRIVATE uint32_t builtin_bit_count_bitint(cc::Context *c, int id, uint32_t x,
                                             uint32_t fallback, unsigned bits,
                                             uint32_t loc)
{
    cc::Value cv{};
    unsigned limbs = (bits + 63) / 64;
    if (cc::eval(c, x, &cv) && cv.kind == cc::CcValueBitint && cv.ice) {
        unsigned count = 0, words = (bits + 31) / 32;
        bool nonzero = false;
        for (unsigned j = 0; j < words; j++) {
            unsigned i = 0;
            if (id == cc::CcBuiltinClzg) {
                i = words - 1 - j;
            } else {
                i = j;
            }
            uint32_t w = c->lists[cv.big + i];
            if (i == words - 1 && (bits & 31))
                w &= UINT32_MAX >> (32 - (bits & 31));
            nonzero |= w != 0;
            if (id == cc::CcBuiltinPopcountg)
                count += static_cast<unsigned>(std::popcount(w));
            else if (w) {
                unsigned int selected = 0;
                if (id == cc::CcBuiltinClzg) {
                    selected = static_cast<unsigned int>(std::countl_zero(w));
                } else {
                    selected = static_cast<unsigned int>(std::countr_zero(w));
                }
                count += selected;
                break;
            } else
                count += 32;
        }
        if (!nonzero && fallback)
            return fallback;
        if (id == cc::CcBuiltinClzg)
            count -= words * 32 - bits;
        return cc::lowering_sequence(
            c, fallback,
            cc::node_integer_new(c, count, cc::type_basic(cc::AstTypeInt),
                                 loc));
    }
    cc::IdList body, loop, found;
    cc::id_list_init(c, &body);
    cc::id_list_init(c, &loop);
    cc::id_list_init(c, &found);
    uint32_t value = cc::lowering_local_new(
        c, &body, cc::ast_type_unqualified(cc::node_at(c, x)->ty), x, loc);
    uint32_t fb = 0;
    if (fallback) {
        fb = cc::lowering_local_new(c, &body, cc::type_basic(cc::AstTypeInt),
                                    fallback, loc);
    } else {
        fb = 0;
    }
    uint32_t result = cc::lowering_local_new(
        c, &body, cc::type_basic(cc::AstTypeInt),
        cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc), loc);
    uint32_t index = cc::lowering_local_new(
        c, &body, cc::type_basic(cc::AstTypeInt),
        cc::node_integer_new(c, id == cc::CcBuiltinClzg ? limbs - 1 : 0,
                             cc::type_basic(cc::AstTypeInt), loc),
        loc);
    uint32_t address =
        cc::node_new(c, cc::AstNodeAddress,
                     cc::type_pointer(c, cc::node_at(c, value)->ty), loc);
    cc::node_at(c, address)->a = value;
    address = cc::cast_insert(
        c, address,
        cc::type_pointer(c, cc::type_basic(cc::AstTypeUnsignedLongLong)),
        cc::AstCastNop);
    uint32_t word = cc::node_rvalue(
        c,
        cc::dereference_build(c,
                              cc::binary_build(c, lex::LexTokenPlus, address,
                                               cc::node_rvalue(c, index), loc),
                              loc));
    if (bits & 63) {
        uint32_t top = cc::binary_build(
            c, lex::LexTokenEqualEqual, cc::node_rvalue(c, index),
            cc::node_integer_new(c, limbs - 1, cc::type_basic(cc::AstTypeInt),
                                 loc),
            loc);
        uint32_t mask = cc::node_integer_new(
            c, static_cast<I128>(UINT64_MAX >> (64 - (bits & 63))),
            cc::type_basic(cc::AstTypeUnsignedLongLong), loc);
        word = cc::conditional_build(
            c, top,
            cc::binary_build(c, lex::LexTokenAmpersand, word, mask, loc), word,
            loc);
    }
    word = cc::lowering_local_new(
        c, &loop, cc::type_basic(cc::AstTypeUnsignedLongLong), word, loc);
    uint32_t count =
        cc::builtin_bit_count_fixed(c, id, cc::node_rvalue(c, word), true, loc);
    if (id == cc::CcBuiltinPopcountg) {
        cc::lowering_statement_append(
            c, &loop,
            cc::assignment_build(c, lex::LexTokenPlus, result, count, loc),
            loc);
    } else {
        cc::lowering_statement_append(
            c, &found,
            cc::assignment_build(c, lex::LexTokenPlus, result, count, loc),
            loc);
        cc::id_list_append(
            &found, cc::statement_new(c, cc::AstNodeBreak, loc, 0, 0, 0));
        uint32_t block =
            cc::statement_new(c, cc::AstNodeBlock, loc, 0,
                              cc::id_list_freeze(c, &found), found.size());
        cc::id_list_append(&loop, cc::statement_new(c, cc::AstNodeIf, loc,
                                                    cc::node_rvalue(c, word),
                                                    block, 0));
        cc::lowering_statement_append(
            c, &loop,
            cc::assignment_build(
                c, lex::LexTokenPlus, result,
                cc::node_integer_new(c, 64, cc::type_basic(cc::AstTypeInt),
                                     loc),
                loc),
            loc);
    }
    cc::lowering_statement_append(
        c, &loop,
        cc::assignment_build(
            c, id == cc::CcBuiltinClzg ? lex::LexTokenMinus : lex::LexTokenPlus,
            index,
            cc::node_integer_new(c, 1, cc::type_basic(cc::AstTypeInt), loc),
            loc),
        loc);
    uint32_t cond = cc::binary_build(
        c,
        id == cc::CcBuiltinClzg ? lex::LexTokenGreaterEqual : lex::LexTokenLess,
        cc::node_rvalue(c, index),
        cc::node_integer_new(c, id == cc::CcBuiltinClzg ? 0 : limbs,
                             cc::type_basic(cc::AstTypeInt), loc),
        loc);
    uint32_t block = cc::statement_new(
        c, cc::AstNodeBlock, loc, 0, cc::id_list_freeze(c, &loop), loop.size());
    cc::id_list_append(
        &body, cc::statement_new(c, cc::AstNodeWhile, loc, cond, block, 0));
    uint32_t out = cc::node_rvalue(c, result);
    if (id == cc::CcBuiltinClzg && (bits & 63))
        out = cc::binary_build(
            c, lex::LexTokenMinus, out,
            cc::node_integer_new(c, limbs * 64 - bits,
                                 cc::type_basic(cc::AstTypeInt), loc),
            loc);
    if (fb) {
        uint32_t zero = cc::binary_build(
            c, lex::LexTokenEqualEqual, cc::node_rvalue(c, result),
            cc::node_integer_new(c, limbs * 64, cc::type_basic(cc::AstTypeInt),
                                 loc),
            loc);
        out = cc::conditional_build(c, zero, cc::node_rvalue(c, fb), out, loc);
    }
    cc::lowering_statement_append(c, &body, out, loc);
    block = cc::statement_new(c, cc::AstNodeBlock, loc, 0,
                              cc::id_list_freeze(c, &body), body.size());
    out = cc::node_new(c, cc::AstNodeStatementExpression,
                       cc::type_basic(cc::AstTypeInt), loc);
    cc::node_at(c, out)->a = block;
    return out;
}

/* Generic bit counts use the operand's precision, without integer promotion.
 * Save effectful operands before selecting a half or the zero fallback; both
 * arguments to a builtin call are evaluated even when the fallback is unused. */
CC_PRIVATE uint32_t builtin_bit_count_generic(cc::Context *c, int id,
                                              uint32_t loc)
{
    cc::IdList args;
    uint32_t x = 0, fb = 0;
    cc::AstQualifiedType xt = 0;

    unsigned maxargs = 2;
    if (id == cc::CcBuiltinPopcountg)
        maxargs = 1;
    cc::builtin_arguments_parse(c, &args);
    if (args.empty() || args.size() > maxargs) {
        unsigned int want = 0;
        if (!args.empty()) {
            want = maxargs;
        } else {
            want = 1;
        }
        cc::builtin_arity_check(c, loc, want, &args);
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);
    }
    x = cc::conversion_decay(c, args[0]);
    xt = cc::ast_type_unqualified(cc::node_at(c, x)->ty);
    if (!cc::type_is_integer(c, xt) || cc::type_is_signed(c, xt)) {
        cc::report_error(c, cc::node_at(c, x)->loc,
                         "1st argument must be a scalar unsigned integer type");
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);
    }
    if (args.size() == 2) {
        uint32_t y = cc::conversion_decay(c, args[1]);
        cc::AstQualifiedType ft = cc::node_promoted_type(c, y);
        if (cc::type_kind(c, ft) != cc::AstTypeInt || cc::type_at(c, ft)->n) {
            cc::report_error(
                c, cc::node_at(c, y)->loc,
                "2nd argument must have type int after integer promotion");
            return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt),
                                        loc);
        }
        fb = cc::conversion_apply(c, y, cc::type_basic(cc::AstTypeInt));
    }
    return cc::builtin_bit_count_lower(c, id, x, fb, loc);
}

/* the generic bit count of x (an unsigned integer, decayed), fb its value for 0 (0: none; an int), from
   nodes: C's builtin call above, C++'s */
CC_PRIVATE uint32_t builtin_bit_count_lower(cc::Context *c, int id, uint32_t x,
                                            uint32_t fb, uint32_t loc)
{
    cc::AstQualifiedType xt = cc::ast_type_unqualified(cc::node_at(c, x)->ty);
    unsigned bits = cc::type_kind(c, xt) == cc::AstTypeBool
                        ? 1
                        : cc::type_integer_bits(c, xt),
             width = bits > 64   ? 128
                     : bits > 32 ? 64
                                 : 32;
    uint32_t r = 0, pre = 0, fbpre = 0;

    if (bits > 128) {
        return cc::builtin_bit_count_bitint(c, id, x, fb, bits, loc);
    }
    x = cc::lowering_once(c, x, &pre);
    if (fb)
        fb = cc::lowering_once(c, fb, &fbpre);
    if (width == 128) {
        uint32_t w =
            cc::conversion_apply(c, x, cc::type_basic(cc::AstTypeUint128));
        uint32_t lo = cc::conversion_apply(
            c, w, cc::type_basic(cc::AstTypeUnsignedLongLong));
        uint32_t hi = cc::conversion_apply(
            c,
            cc::binary_build(c, lex::LexTokenGreaterGreater, w,
                             cc::node_integer_new(
                                 c, 64, cc::type_basic(cc::AstTypeInt), loc),
                             loc),
            cc::type_basic(cc::AstTypeUnsignedLongLong));
        uint32_t low = cc::builtin_bit_count_fixed(c, id, lo, true, loc);
        uint32_t high = cc::builtin_bit_count_fixed(c, id, hi, true, loc);
        if (id == cc::CcBuiltinPopcountg)
            r = cc::binary_build(c, lex::LexTokenPlus, low, high, loc);
        else {
            uint32_t first = 0;
            if (id == cc::CcBuiltinClzg) {
                first = hi;
            } else {
                first = lo;
            }
            uint32_t count = 0;
            if (id == cc::CcBuiltinClzg) {
                count = high;
            } else {
                count = low;
            }
            uint32_t other = 0;
            if (id == cc::CcBuiltinClzg) {
                other = low;
            } else {
                other = high;
            }
            uint32_t cond = cc::binary_build(
                c, lex::LexTokenExclamationEqual, first,
                cc::node_integer_new(
                    c, 0, cc::type_basic(cc::AstTypeUnsignedLongLong), loc),
                loc);
            r = cc::conditional_build(
                c, cond, count,
                cc::binary_build(
                    c, lex::LexTokenPlus,
                    cc::node_integer_new(c, 64, cc::type_basic(cc::AstTypeInt),
                                         loc),
                    other, loc),
                loc);
        }
    } else {
        int selected = 0;
        if (width == 64) {
            selected = cc::AstTypeUnsignedLongLong;
        } else {
            selected = cc::AstTypeUnsignedInt;
        }
        uint32_t w = cc::conversion_apply(c, x, cc::type_basic(selected));
        r = cc::builtin_bit_count_fixed(c, id, w, width == 64, loc);
    }
    if (id == cc::CcBuiltinClzg && bits < width)
        r = cc::binary_build(
            c, lex::LexTokenMinus, r,
            cc::node_integer_new(c, width - bits,
                                 cc::type_basic(cc::AstTypeInt), loc),
            loc);
    if (fb)
        r = cc::conditional_build(
            c,
            cc::binary_build(c, lex::LexTokenExclamationEqual, x,
                             cc::node_integer_new(c, 0, xt, loc), loc),
            r, fb, loc);
    return cc::lowering_sequence(c, pre, cc::lowering_sequence(c, fbpre, r));
}

/* Generic rotations preserve the first operand's type and evaluate each
 * operand once. Normalize the count before narrowing it: the caller may pass
 * a 64/128-bit count even when rotating a small integer. */
CC_PRIVATE uint32_t builtin_rotate_build(cc::Context *c, const cc::Builtin *b,
                                         uint32_t loc)
{
    cc::IdList args;
    uint32_t prex = 0, precount = 0, pren = 0;

    cc::builtin_arguments_parse(c, &args);
    if (args.size() != 2) {
        cc::builtin_arity_check(c, loc, 2, &args);
        return cc::node_error_new(c, loc);
    }
    args[0] = cc::conversion_decay(c, args[0]);
    args[1] = cc::conversion_decay(c, args[1]);
    cc::AstQualifiedType t = cc::ast_type_unqualified(
                             cc::node_at(c, args[0])->ty),
                         ct = cc::node_at(c, args[1])->ty;
    if (!cc::type_is_integer(c, t) || cc::type_is_signed(c, t)) {
        cc::report_error(c, cc::node_at(c, args[0])->loc,
                         "rotation operand must have unsigned integer type");
        return cc::node_error_new(c, loc);
    }
    if (!cc::type_is_integer(c, ct)) {
        cc::report_error(c, cc::node_at(c, args[1])->loc,
                         "rotation count must have integer type");
        return cc::node_error_new(c, loc);
    }
    unsigned bits = cc::type_kind(c, t) == cc::AstTypeBool
                        ? 1
                        : cc::type_integer_bits(c, t);
    cc::AstQualifiedType work = 0;
    if (bits > 128) {
        work = t;
    } else {
        work = cc::type_basic(bits <= 32   ? cc::AstTypeUnsignedInt
                              : bits <= 64 ? cc::AstTypeUnsignedLongLong
                                           : cc::AstTypeUint128);
    }
    unsigned countbits = cc::type_integer_bits(c, ct);
    if (countbits > 128) {
        ct = cc::type_unsigned(c, ct);
    } else {
        ct = cc::type_basic(countbits <= 32   ? cc::AstTypeUnsignedInt
                            : countbits <= 64 ? cc::AstTypeUnsignedLongLong
                                              : cc::AstTypeUint128);
    }
    uint32_t x = cc::lowering_once(
        c, cc::conversion_apply(c, cc::node_rvalue(c, args[0]), work), &prex);
    uint32_t count = cc::lowering_once(
        c, cc::conversion_apply(c, cc::node_rvalue(c, args[1]), ct), &precount);
    uint32_t n =
        cc::binary_build(c, lex::LexTokenPercent, cc::node_rvalue(c, count),
                         cc::node_integer_new(c, bits, ct, loc), loc);
    n = cc::lowering_once(
        c, cc::conversion_apply(c, n, cc::type_basic(cc::AstTypeUnsignedInt)),
        &pren);
    uint32_t reverse = cc::binary_build(
        c, lex::LexTokenMinus,
        cc::node_integer_new(c, bits, cc::type_basic(cc::AstTypeUnsignedInt),
                             loc),
        cc::node_rvalue(c, n), loc);
    reverse = cc::binary_build(
        c, lex::LexTokenPercent, reverse,
        cc::node_integer_new(c, bits, cc::type_basic(cc::AstTypeUnsignedInt),
                             loc),
        loc);
    bool left = b->id == cc::CcBuiltinStdcRotl;
    uint32_t a = cc::binary_build(
        c, left ? lex::LexTokenLessLess : lex::LexTokenGreaterGreater,
        cc::node_rvalue(c, x), cc::node_rvalue(c, n), loc);
    uint32_t z = cc::binary_build(
        c, left ? lex::LexTokenGreaterGreater : lex::LexTokenLessLess,
        cc::node_rvalue(c, x), reverse, loc);
    uint32_t value = cc::conversion_apply(
        c, cc::binary_build(c, lex::LexTokenPipe, a, z, loc), t);
    return cc::lowering_sequence(
        c, prex,
        cc::lowering_sequence(c, precount,
                              cc::lowering_sequence(c, pren, value)));
}

} // namespace cc
