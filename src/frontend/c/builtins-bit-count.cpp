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
    int fid;
    if (id == cc::CC_BUILTIN_CLZG) {
        if (wide) {
            fid = cc::CC_BUILTIN_CLZLL;
        } else {
            fid = cc::CC_BUILTIN_CLZ;
        }
    } else if (id == cc::CC_BUILTIN_CTZG) {
        if (wide) {
            fid = cc::CC_BUILTIN_CTZLL;
        } else {
            fid = cc::CC_BUILTIN_CTZ;
        }
    } else if (wide) {
        fid = cc::CC_BUILTIN_POPCOUNTLL;
    } else {
        fid = cc::CC_BUILTIN_POPCOUNT;
    }
    cc::id_list_init(&args);
    cc::id_list_append(c, &args, x);
    return cc::builtin_node_new(c, fid, cc::type_basic(cc::AST_TYPE_INT), loc,
                                &args);
}

/* A compact limb loop keeps the AST independent of the integer precision.
 * Explicit declarations preserve operand snapshots across loop iterations. */
CC_PRIVATE uint32_t lowering_local_new(cc::Context *c, cc::IdList *body,
                                       cc::ast_qualified_type t, uint32_t init,
                                       uint32_t loc)
{
    uint32_t sym = cc::symbol_new(c, cc::AST_SYMBOL_VARIABLE, 0, t, loc);
    c->syms[sym].sc = cc::AST_STORAGE_AUTO;
    uint32_t var = cc::node_new(c, cc::AST_NODE_VARIABLE, t, loc);
    AST_NODE(var)->a = sym;
    AST_NODE(var)->flags = cc::AST_NODE_FLAG_LVALUE;
    cc::id_list_append(c, body,
                       cc::node_new_operands(c, cc::AST_NODE_DECLARATION,
                                             cc::type_basic(cc::AST_TYPE_VOID),
                                             loc, sym, init));
    return var;
}

CC_PRIVATE void lowering_statement_append(cc::Context *c, cc::IdList *body,
                                          uint32_t n, uint32_t loc)
{
    cc::id_list_append(
        c, body, cc::statement_new(c, cc::AST_NODE_EXPRESSION, loc, n, 0, 0));
}

CC_PRIVATE uint32_t builtin_bit_count_bitint(cc::Context *c, int id, uint32_t x,
                                             uint32_t fallback, unsigned bits,
                                             uint32_t loc)
{
    cc::Value cv;
    unsigned limbs = (bits + 63) / 64;
    if (cc::eval(c, x, &cv) && cv.kind == cc::CC_VALUE_BITINT && cv.ice) {
        unsigned count = 0, words = (bits + 31) / 32;
        bool nonzero = false;
        for (unsigned j = 0; j < words; j++) {
            unsigned i;
            if (id == cc::CC_BUILTIN_CLZG) {
                i = words - 1 - j;
            } else {
                i = j;
            }
            uint32_t w = c->lists[cv.big + i];
            if (i == words - 1 && (bits & 31))
                w &= UINT32_MAX >> (32 - (bits & 31));
            nonzero |= w != 0;
            if (id == cc::CC_BUILTIN_POPCOUNTG)
                count += static_cast<unsigned>(
                    std::popcount(static_cast<unsigned>(w)));
            else if (w) {
                unsigned int selected;
                if (id == cc::CC_BUILTIN_CLZG) {
                    selected = static_cast<unsigned int>(
                        std::countl_zero(static_cast<unsigned>(w)));
                } else {
                    selected = static_cast<unsigned int>(
                        std::countr_zero(static_cast<unsigned>(w)));
                }
                count += static_cast<unsigned>(selected);
                break;
            } else
                count += 32;
        }
        if (!nonzero && fallback)
            return fallback;
        if (id == cc::CC_BUILTIN_CLZG)
            count -= words * 32 - bits;
        return cc::lowering_sequence(
            c, fallback,
            cc::node_integer_new(c, count, cc::type_basic(cc::AST_TYPE_INT),
                                 loc));
    }
    cc::IdList body, loop, found;
    cc::id_list_init(&body);
    cc::id_list_init(&loop);
    cc::id_list_init(&found);
    uint32_t value = cc::lowering_local_new(
        c, &body, AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(x)->ty), x, loc);
    uint32_t fb;
    if (fallback) {
        fb = cc::lowering_local_new(c, &body, cc::type_basic(cc::AST_TYPE_INT),
                                    fallback, loc);
    } else {
        fb = 0;
    }
    uint32_t result = cc::lowering_local_new(
        c, &body, cc::type_basic(cc::AST_TYPE_INT),
        cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc), loc);
    uint32_t index = cc::lowering_local_new(
        c, &body, cc::type_basic(cc::AST_TYPE_INT),
        cc::node_integer_new(c, id == cc::CC_BUILTIN_CLZG ? limbs - 1 : 0,
                             cc::type_basic(cc::AST_TYPE_INT), loc),
        loc);
    uint32_t address = cc::node_new(
        c, cc::AST_NODE_ADDRESS, cc::type_pointer(c, AST_NODE(value)->ty), loc);
    AST_NODE(address)->a = value;
    address = cc::cast_insert(
        c, address,
        cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG)),
        cc::AST_CAST_NOP);
    uint32_t word = cc::node_rvalue(
        c,
        cc::dereference_build(c,
                              cc::binary_build(c, lex::LEX_TOKEN_PLUS, address,
                                               cc::node_rvalue(c, index), loc),
                              loc));
    if (bits & 63) {
        uint32_t top = cc::binary_build(
            c, lex::LEX_TOKEN_EQUAL_EQUAL, cc::node_rvalue(c, index),
            cc::node_integer_new(c, limbs - 1, cc::type_basic(cc::AST_TYPE_INT),
                                 loc),
            loc);
        uint32_t mask = cc::node_integer_new(
            c, static_cast<i128>(UINT64_MAX >> (64 - (bits & 63))),
            cc::type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG), loc);
        word = cc::conditional_build(
            c, top,
            cc::binary_build(c, lex::LEX_TOKEN_AMPERSAND, word, mask, loc),
            word, loc);
    }
    word = cc::lowering_local_new(
        c, &loop, cc::type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG), word, loc);
    uint32_t count =
        cc::builtin_bit_count_fixed(c, id, cc::node_rvalue(c, word), true, loc);
    if (id == cc::CC_BUILTIN_POPCOUNTG) {
        cc::lowering_statement_append(
            c, &loop,
            cc::assignment_build(c, lex::LEX_TOKEN_PLUS, result, count, loc),
            loc);
    } else {
        cc::lowering_statement_append(
            c, &found,
            cc::assignment_build(c, lex::LEX_TOKEN_PLUS, result, count, loc),
            loc);
        cc::id_list_append(
            c, &found, cc::statement_new(c, cc::AST_NODE_BREAK, loc, 0, 0, 0));
        uint32_t block =
            cc::statement_new(c, cc::AST_NODE_BLOCK, loc, 0,
                              cc::id_list_freeze(c, &found), found.n);
        cc::id_list_append(c, &loop,
                           cc::statement_new(c, cc::AST_NODE_IF, loc,
                                             cc::node_rvalue(c, word), block,
                                             0));
        cc::lowering_statement_append(
            c, &loop,
            cc::assignment_build(
                c, lex::LEX_TOKEN_PLUS, result,
                cc::node_integer_new(c, 64, cc::type_basic(cc::AST_TYPE_INT),
                                     loc),
                loc),
            loc);
    }
    cc::lowering_statement_append(
        c, &loop,
        cc::assignment_build(
            c,
            id == cc::CC_BUILTIN_CLZG ? lex::LEX_TOKEN_MINUS
                                      : lex::LEX_TOKEN_PLUS,
            index,
            cc::node_integer_new(c, 1, cc::type_basic(cc::AST_TYPE_INT), loc),
            loc),
        loc);
    uint32_t cond = cc::binary_build(
        c,
        id == cc::CC_BUILTIN_CLZG ? lex::LEX_TOKEN_GREATER_EQUAL
                                  : lex::LEX_TOKEN_LESS,
        cc::node_rvalue(c, index),
        cc::node_integer_new(c, id == cc::CC_BUILTIN_CLZG ? 0 : limbs,
                             cc::type_basic(cc::AST_TYPE_INT), loc),
        loc);
    uint32_t block = cc::statement_new(c, cc::AST_NODE_BLOCK, loc, 0,
                                       cc::id_list_freeze(c, &loop), loop.n);
    cc::id_list_append(
        c, &body,
        cc::statement_new(c, cc::AST_NODE_WHILE, loc, cond, block, 0));
    uint32_t out = cc::node_rvalue(c, result);
    if (id == cc::CC_BUILTIN_CLZG && (bits & 63))
        out = cc::binary_build(
            c, lex::LEX_TOKEN_MINUS, out,
            cc::node_integer_new(c, limbs * 64 - bits,
                                 cc::type_basic(cc::AST_TYPE_INT), loc),
            loc);
    if (fb) {
        uint32_t zero = cc::binary_build(
            c, lex::LEX_TOKEN_EQUAL_EQUAL, cc::node_rvalue(c, result),
            cc::node_integer_new(c, limbs * 64,
                                 cc::type_basic(cc::AST_TYPE_INT), loc),
            loc);
        out = cc::conditional_build(c, zero, cc::node_rvalue(c, fb), out, loc);
    }
    cc::lowering_statement_append(c, &body, out, loc);
    block = cc::statement_new(c, cc::AST_NODE_BLOCK, loc, 0,
                              cc::id_list_freeze(c, &body), body.n);
    out = cc::node_new(c, cc::AST_NODE_STATEMENT_EXPRESSION,
                       cc::type_basic(cc::AST_TYPE_INT), loc);
    AST_NODE(out)->a = block;
    return out;
}

/* Generic bit counts use the operand's precision, without integer promotion.
 * Save effectful operands before selecting a half or the zero fallback; both
 * arguments to a builtin call are evaluated even when the fallback is unused. */
CC_PRIVATE uint32_t builtin_bit_count_generic(cc::Context *c, int id,
                                              uint32_t loc)
{
    cc::IdList args;
    uint32_t x, fb = 0;
    cc::ast_qualified_type xt;

    unsigned maxargs = 2;
    if (id == cc::CC_BUILTIN_POPCOUNTG)
        maxargs = 1;
    cc::builtin_arguments_parse(c, &args);
    if (!args.n || args.n > maxargs) {
        unsigned int want;
        if (args.n) {
            want = maxargs;
        } else {
            want = 1;
        }
        cc::builtin_arity_check(c, loc, want, &args);
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT),
                                    loc);
    }
    x = cc::conversion_decay(c, args.v[0]);
    xt = AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(x)->ty);
    if (!cc::type_is_integer(c, xt) || cc::type_is_signed(c, xt)) {
        cc::report_error(c, AST_NODE(x)->loc,
                         "1st argument must be a scalar unsigned integer type");
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT),
                                    loc);
    }
    if (args.n == 2) {
        uint32_t y = cc::conversion_decay(c, args.v[1]);
        cc::ast_qualified_type ft = cc::node_promoted_type(c, y);
        if (AST_TYPE_KIND(c, ft) != cc::AST_TYPE_INT || AST_TYPE(c, ft)->n) {
            cc::report_error(
                c, AST_NODE(y)->loc,
                "2nd argument must have type int after integer promotion");
            return cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT),
                                        loc);
        }
        fb = cc::conversion_apply(c, y, cc::type_basic(cc::AST_TYPE_INT));
    }
    return cc::builtin_bit_count_lower(c, id, x, fb, loc);
}

/* the generic bit count of x (an unsigned integer, decayed), fb its value for 0 (0: none; an int), from
   nodes: C's builtin call above, C++'s */
CC_PRIVATE uint32_t builtin_bit_count_lower(cc::Context *c, int id, uint32_t x,
                                            uint32_t fb, uint32_t loc)
{
    cc::ast_qualified_type xt = AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(x)->ty);
    unsigned bits = AST_TYPE_KIND(c, xt) == cc::AST_TYPE_BOOL
                        ? 1
                        : cc::type_integer_bits(c, xt),
             width = bits > 64   ? 128
                     : bits > 32 ? 64
                                 : 32;
    uint32_t r, pre, fbpre = 0;

    if (bits > 128) {
        return cc::builtin_bit_count_bitint(c, id, x, fb, bits, loc);
    }
    x = cc::lowering_once(c, x, &pre);
    if (fb)
        fb = cc::lowering_once(c, fb, &fbpre);
    if (width == 128) {
        uint32_t w =
            cc::conversion_apply(c, x, cc::type_basic(cc::AST_TYPE_UINT128));
        uint32_t lo = cc::conversion_apply(
            c, w, cc::type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG));
        uint32_t hi = cc::conversion_apply(
            c,
            cc::binary_build(c, lex::LEX_TOKEN_GREATER_GREATER, w,
                             cc::node_integer_new(
                                 c, 64, cc::type_basic(cc::AST_TYPE_INT), loc),
                             loc),
            cc::type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG));
        uint32_t low = cc::builtin_bit_count_fixed(c, id, lo, true, loc);
        uint32_t high = cc::builtin_bit_count_fixed(c, id, hi, true, loc);
        if (id == cc::CC_BUILTIN_POPCOUNTG)
            r = cc::binary_build(c, lex::LEX_TOKEN_PLUS, low, high, loc);
        else {
            uint32_t first;
            if (id == cc::CC_BUILTIN_CLZG) {
                first = hi;
            } else {
                first = lo;
            }
            uint32_t count;
            if (id == cc::CC_BUILTIN_CLZG) {
                count = high;
            } else {
                count = low;
            }
            uint32_t other;
            if (id == cc::CC_BUILTIN_CLZG) {
                other = low;
            } else {
                other = high;
            }
            uint32_t cond = cc::binary_build(
                c, lex::LEX_TOKEN_EXCLAMATION_EQUAL, first,
                cc::node_integer_new(
                    c, 0, cc::type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG), loc),
                loc);
            r = cc::conditional_build(
                c, cond, count,
                cc::binary_build(
                    c, lex::LEX_TOKEN_PLUS,
                    cc::node_integer_new(c, 64,
                                         cc::type_basic(cc::AST_TYPE_INT), loc),
                    other, loc),
                loc);
        }
    } else {
        int selected;
        if (width == 64) {
            selected = cc::AST_TYPE_UNSIGNED_LONG_LONG;
        } else {
            selected = cc::AST_TYPE_UNSIGNED_INT;
        }
        uint32_t w = cc::conversion_apply(c, x, cc::type_basic(selected));
        r = cc::builtin_bit_count_fixed(c, id, w, width == 64, loc);
    }
    if (id == cc::CC_BUILTIN_CLZG && bits < width)
        r = cc::binary_build(
            c, lex::LEX_TOKEN_MINUS, r,
            cc::node_integer_new(c, width - bits,
                                 cc::type_basic(cc::AST_TYPE_INT), loc),
            loc);
    if (fb)
        r = cc::conditional_build(
            c,
            cc::binary_build(c, lex::LEX_TOKEN_EXCLAMATION_EQUAL, x,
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
    uint32_t prex, precount, pren;

    cc::builtin_arguments_parse(c, &args);
    if (args.n != 2) {
        cc::builtin_arity_check(c, loc, 2, &args);
        return cc::node_error_new(c, loc);
    }
    args.v[0] = cc::conversion_decay(c, args.v[0]);
    args.v[1] = cc::conversion_decay(c, args.v[1]);
    cc::ast_qualified_type t = AST_QUALIFIED_TYPE_UNQUALIFIED(
                               AST_NODE(args.v[0])->ty),
                           ct = AST_NODE(args.v[1])->ty;
    if (!cc::type_is_integer(c, t) || cc::type_is_signed(c, t)) {
        cc::report_error(c, AST_NODE(args.v[0])->loc,
                         "rotation operand must have unsigned integer type");
        return cc::node_error_new(c, loc);
    }
    if (!cc::type_is_integer(c, ct)) {
        cc::report_error(c, AST_NODE(args.v[1])->loc,
                         "rotation count must have integer type");
        return cc::node_error_new(c, loc);
    }
    unsigned bits = AST_TYPE_KIND(c, t) == cc::AST_TYPE_BOOL
                        ? 1
                        : cc::type_integer_bits(c, t);
    cc::ast_qualified_type work;
    if (bits > 128) {
        work = t;
    } else {
        work = cc::type_basic(bits <= 32   ? cc::AST_TYPE_UNSIGNED_INT
                              : bits <= 64 ? cc::AST_TYPE_UNSIGNED_LONG_LONG
                                           : cc::AST_TYPE_UINT128);
    }
    unsigned countbits = cc::type_integer_bits(c, ct);
    if (countbits > 128) {
        ct = cc::type_unsigned(c, ct);
    } else {
        ct = cc::type_basic(countbits <= 32   ? cc::AST_TYPE_UNSIGNED_INT
                            : countbits <= 64 ? cc::AST_TYPE_UNSIGNED_LONG_LONG
                                              : cc::AST_TYPE_UINT128);
    }
    uint32_t x = cc::lowering_once(
        c, cc::conversion_apply(c, cc::node_rvalue(c, args.v[0]), work), &prex);
    uint32_t count = cc::lowering_once(
        c, cc::conversion_apply(c, cc::node_rvalue(c, args.v[1]), ct),
        &precount);
    uint32_t n =
        cc::binary_build(c, lex::LEX_TOKEN_PERCENT, cc::node_rvalue(c, count),
                         cc::node_integer_new(c, bits, ct, loc), loc);
    n = cc::lowering_once(
        c,
        cc::conversion_apply(c, n, cc::type_basic(cc::AST_TYPE_UNSIGNED_INT)),
        &pren);
    uint32_t reverse = cc::binary_build(
        c, lex::LEX_TOKEN_MINUS,
        cc::node_integer_new(c, bits, cc::type_basic(cc::AST_TYPE_UNSIGNED_INT),
                             loc),
        cc::node_rvalue(c, n), loc);
    reverse = cc::binary_build(
        c, lex::LEX_TOKEN_PERCENT, reverse,
        cc::node_integer_new(c, bits, cc::type_basic(cc::AST_TYPE_UNSIGNED_INT),
                             loc),
        loc);
    bool left = b->id == cc::CC_BUILTIN_STDC_ROTL;
    uint32_t a = cc::binary_build(
        c, left ? lex::LEX_TOKEN_LESS_LESS : lex::LEX_TOKEN_GREATER_GREATER,
        cc::node_rvalue(c, x), cc::node_rvalue(c, n), loc);
    uint32_t z = cc::binary_build(
        c, left ? lex::LEX_TOKEN_GREATER_GREATER : lex::LEX_TOKEN_LESS_LESS,
        cc::node_rvalue(c, x), reverse, loc);
    uint32_t value = cc::conversion_apply(
        c, cc::binary_build(c, lex::LEX_TOKEN_PIPE, a, z, loc), t);
    return cc::lowering_sequence(
        c, prex,
        cc::lowering_sequence(c, precount,
                              cc::lowering_sequence(c, pren, value)));
}

} // namespace cc
