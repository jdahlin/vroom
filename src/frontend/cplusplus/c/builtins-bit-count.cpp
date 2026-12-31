/* vcc front end: popcount, clz and ctz (the generic forms) lowered to ordinary code; see builtin-table.c for where a builtin's other facts live */
module;

#include <bit>
#include <stdint.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* A fixed-width bit operation used by the generic forms. */
static uint32_t builtin_bit_count_fixed(Context *c, BuiltinId id, uint32_t x,
                                        bool wide, uint32_t loc)
{
    IdList args;
    BuiltinId fid{};
    if (id == BuiltinId::Clzg) {
        if (wide) {
            fid = BuiltinId::Clzll;
        } else {
            fid = BuiltinId::Clz;
        }
    } else if (id == BuiltinId::Ctzg) {
        if (wide) {
            fid = BuiltinId::Ctzll;
        } else {
            fid = BuiltinId::Ctz;
        }
    } else if (wide) {
        fid = BuiltinId::Popcountll;
    } else {
        fid = BuiltinId::Popcount;
    }
    id_list_init(c, &args);
    id_list_append(&args, x);
    return builtin_node_new(c, fid, type_basic(AstTypeKind::Int), loc, &args);
}

/* A compact limb loop keeps the AST independent of the integer precision.
 * Explicit declarations preserve operand snapshots across loop iterations. */
uint32_t lowering_local_new(Context *c, IdList *body, AstQualifiedType t,
                            uint32_t init, uint32_t loc)
{
    uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, t, loc);
    c->syms[sym].sc = AstStorageClass::Auto;
    uint32_t var = node_new(c, AstNodeKind::Variable, t, loc);
    node_at(c, var)->a = sym;
    node_at(c, var)->flags = AstNodeFlagLvalue;
    id_list_append(body, node_new_operands(c, AstNodeKind::Declaration,
                                           type_basic(AstTypeKind::Void), loc,
                                           sym, init));
    return var;
}

void lowering_statement_append(Context *c, IdList *body, uint32_t n,
                               uint32_t loc)
{
    id_list_append(body,
                   statement_new(c, AstNodeKind::Expression, loc, n, 0, 0));
}

uint32_t builtin_bit_count_bitint(Context *c, BuiltinId id, uint32_t x,
                                  uint32_t fallback, unsigned bits,
                                  uint32_t loc)
{
    Value cv{};
    unsigned limbs = (bits + 63) / 64;
    if (eval(c, x, &cv) && cv.kind == ValueKind::Bitint && cv.ice) {
        unsigned count = 0, words = (bits + 31) / 32;
        bool nonzero = false;
        for (unsigned j = 0; j < words; j++) {
            unsigned i = id == BuiltinId::Clzg ? words - 1 - j : j;
            uint32_t w = c->lists[cv.big + i];
            if (i == words - 1 && (bits & 31))
                w &= UINT32_MAX >> (32 - (bits & 31));
            nonzero |= w != 0;
            if (id == BuiltinId::Popcountg)
                count += static_cast<unsigned>(std::popcount(w));
            else if (w) {
                count += id == BuiltinId::Clzg
                             ? static_cast<unsigned int>(std::countl_zero(w))
                             : static_cast<unsigned int>(std::countr_zero(w));
                break;
            } else
                count += 32;
        }
        if (!nonzero && fallback)
            return fallback;
        if (id == BuiltinId::Clzg)
            count -= words * 32 - bits;
        return lowering_sequence(
            c, fallback,
            node_integer_new(c, count, type_basic(AstTypeKind::Int), loc));
    }
    IdList body, loop, found;
    id_list_init(c, &body);
    id_list_init(c, &loop);
    id_list_init(c, &found);
    uint32_t value = lowering_local_new(
        c, &body, ast_type_unqualified(node_at(c, x)->ty), x, loc);
    uint32_t fb =
        fallback ? lowering_local_new(c, &body, type_basic(AstTypeKind::Int),
                                      fallback, loc)
                 : 0;
    uint32_t result = lowering_local_new(
        c, &body, type_basic(AstTypeKind::Int),
        node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc), loc);
    uint32_t index = lowering_local_new(
        c, &body, type_basic(AstTypeKind::Int),
        node_integer_new(c, id == BuiltinId::Clzg ? limbs - 1 : 0,
                         type_basic(AstTypeKind::Int), loc),
        loc);
    uint32_t address = node_new(c, AstNodeKind::Address,
                                type_pointer(c, node_at(c, value)->ty), loc);
    node_at(c, address)->a = value;
    address = cast_insert(
        c, address, type_pointer(c, type_basic(AstTypeKind::UnsignedLongLong)),
        AstCastKind::Nop);
    uint32_t word = node_rvalue(
        c, dereference_build(c,
                             binary_build(c, lex::LexTokenPlus, address,
                                          node_rvalue(c, index), loc),
                             loc));
    if (bits & 63) {
        uint32_t top = binary_build(
            c, lex::LexTokenEqualEqual, node_rvalue(c, index),
            node_integer_new(c, limbs - 1, type_basic(AstTypeKind::Int), loc),
            loc);
        uint32_t mask = node_integer_new(
            c, static_cast<I128>(UINT64_MAX >> (64 - (bits & 63))),
            type_basic(AstTypeKind::UnsignedLongLong), loc);
        word = conditional_build(
            c, top, binary_build(c, lex::LexTokenAmpersand, word, mask, loc),
            word, loc);
    }
    word = lowering_local_new(
        c, &loop, type_basic(AstTypeKind::UnsignedLongLong), word, loc);
    uint32_t count =
        builtin_bit_count_fixed(c, id, node_rvalue(c, word), true, loc);
    if (id == BuiltinId::Popcountg) {
        lowering_statement_append(
            c, &loop,
            assignment_build(c, lex::LexTokenPlus, result, count, loc), loc);
    } else {
        lowering_statement_append(
            c, &found,
            assignment_build(c, lex::LexTokenPlus, result, count, loc), loc);
        id_list_append(&found,
                       statement_new(c, AstNodeKind::Break, loc, 0, 0, 0));
        uint32_t block = statement_new(c, AstNodeKind::Block, loc, 0,
                                       id_list_freeze(c, &found), found.size());
        id_list_append(&loop, statement_new(c, AstNodeKind::If, loc,
                                            node_rvalue(c, word), block, 0));
        lowering_statement_append(
            c, &loop,
            assignment_build(
                c, lex::LexTokenPlus, result,
                node_integer_new(c, 64, type_basic(AstTypeKind::Int), loc),
                loc),
            loc);
    }
    lowering_statement_append(
        c, &loop,
        assignment_build(
            c, id == BuiltinId::Clzg ? lex::LexTokenMinus : lex::LexTokenPlus,
            index, node_integer_new(c, 1, type_basic(AstTypeKind::Int), loc),
            loc),
        loc);
    uint32_t cond = binary_build(
        c,
        id == BuiltinId::Clzg ? lex::LexTokenGreaterEqual : lex::LexTokenLess,
        node_rvalue(c, index),
        node_integer_new(c, id == BuiltinId::Clzg ? 0 : limbs,
                         type_basic(AstTypeKind::Int), loc),
        loc);
    uint32_t block = statement_new(c, AstNodeKind::Block, loc, 0,
                                   id_list_freeze(c, &loop), loop.size());
    id_list_append(&body,
                   statement_new(c, AstNodeKind::While, loc, cond, block, 0));
    uint32_t out = node_rvalue(c, result);
    if (id == BuiltinId::Clzg && (bits & 63))
        out = binary_build(c, lex::LexTokenMinus, out,
                           node_integer_new(c, limbs * 64 - bits,
                                            type_basic(AstTypeKind::Int), loc),
                           loc);
    if (fb) {
        uint32_t zero = binary_build(
            c, lex::LexTokenEqualEqual, node_rvalue(c, result),
            node_integer_new(c, limbs * 64, type_basic(AstTypeKind::Int), loc),
            loc);
        out = conditional_build(c, zero, node_rvalue(c, fb), out, loc);
    }
    lowering_statement_append(c, &body, out, loc);
    block = statement_new(c, AstNodeKind::Block, loc, 0,
                          id_list_freeze(c, &body), body.size());
    out = node_new(c, AstNodeKind::StatementExpression,
                   type_basic(AstTypeKind::Int), loc);
    node_at(c, out)->a = block;
    return out;
}

/* Generic bit counts use the operand's precision, without integer promotion.
 * Save effectful operands before selecting a half or the zero fallback; both
 * arguments to a builtin call are evaluated even when the fallback is unused. */
uint32_t builtin_bit_count_generic(Context *c, BuiltinId id, uint32_t loc)
{
    IdList args;
    uint32_t x = 0, fb = 0;

    unsigned maxargs = 2;
    if (id == BuiltinId::Popcountg)
        maxargs = 1;
    builtin_arguments_parse(c, &args);
    if (args.empty() || args.size() > maxargs) {
        const bool many = !args.empty();
        builtin_arity_check(c, loc, many ? maxargs : 1, &args,
                            many && maxargs == 2 ? "at most " : "");
        return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
    }
    x = conversion_decay(c, args[0]);
    AstQualifiedType xt = ast_type_unqualified(node_at(c, x)->ty);
    if (!type_is_integer(c, xt) || type_is_signed(c, xt)) {
        report_error(c, node_at(c, x)->loc,
                     "%s argument must be a scalar unsigned integer type (was "
                     "'%s')",
                     "1st", tyname(c, node_at(c, x)->ty));
        return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
    }
    if (args.size() == 2) {
        uint32_t y = conversion_decay(c, args[1]);
        AstQualifiedType ft = node_promoted_type(c, y);
        if (type_kind(c, ft) != AstTypeKind::Int || type_at(c, ft)->n) {
            report_error(c, node_at(c, y)->loc,
                         "2nd argument must be a scalar 'int' type (was '%s')",
                         tyname(c, node_at(c, y)->ty));
            return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
        }
        fb = conversion_apply(c, y, type_basic(AstTypeKind::Int));
    }
    return builtin_bit_count_lower(c, id, x, fb, loc);
}

/* the generic bit count of x (an unsigned integer, decayed), fb its value for 0 (0: none; an int), from
   nodes: C's builtin call above, C++'s */
uint32_t builtin_bit_count_lower(Context *c, BuiltinId id, uint32_t x,
                                 uint32_t fb, uint32_t loc)
{
    AstQualifiedType xt = ast_type_unqualified(node_at(c, x)->ty);
    unsigned bits = type_kind(c, xt) == AstTypeKind::Bool
                        ? 1
                        : type_integer_bits(c, xt),
             width = bits > 64   ? 128
                     : bits > 32 ? 64
                                 : 32;
    uint32_t r = 0, pre = 0, fbpre = 0;

    if (bits > 128) {
        return builtin_bit_count_bitint(c, id, x, fb, bits, loc);
    }
    x = lowering_once(c, x, &pre);
    if (fb)
        fb = lowering_once(c, fb, &fbpre);
    if (width == 128) {
        uint32_t w = conversion_apply(c, x, type_basic(AstTypeKind::Uint128));
        uint32_t lo =
            conversion_apply(c, w, type_basic(AstTypeKind::UnsignedLongLong));
        uint32_t hi = conversion_apply(
            c,
            binary_build(
                c, lex::LexTokenGreaterGreater, w,
                node_integer_new(c, 64, type_basic(AstTypeKind::Int), loc),
                loc),
            type_basic(AstTypeKind::UnsignedLongLong));
        uint32_t low = builtin_bit_count_fixed(c, id, lo, true, loc);
        uint32_t high = builtin_bit_count_fixed(c, id, hi, true, loc);
        if (id == BuiltinId::Popcountg)
            r = binary_build(c, lex::LexTokenPlus, low, high, loc);
        else {
            uint32_t first = id == BuiltinId::Clzg ? hi : lo;
            uint32_t count = id == BuiltinId::Clzg ? high : low;
            uint32_t other = id == BuiltinId::Clzg ? low : high;
            uint32_t cond = binary_build(
                c, lex::LexTokenExclamationEqual, first,
                node_integer_new(
                    c, 0, type_basic(AstTypeKind::UnsignedLongLong), loc),
                loc);
            r = conditional_build(
                c, cond, count,
                binary_build(
                    c, lex::LexTokenPlus,
                    node_integer_new(c, 64, type_basic(AstTypeKind::Int), loc),
                    other, loc),
                loc);
        }
    } else {
        uint32_t w = conversion_apply(
            c, x,
            type_basic(width == 64 ? AstTypeKind::UnsignedLongLong
                                   : AstTypeKind::UnsignedInt));
        r = builtin_bit_count_fixed(c, id, w, width == 64, loc);
    }
    if (id == BuiltinId::Clzg && bits < width)
        r = binary_build(c, lex::LexTokenMinus, r,
                         node_integer_new(c, width - bits,
                                          type_basic(AstTypeKind::Int), loc),
                         loc);
    if (fb)
        r = conditional_build(c,
                              binary_build(c, lex::LexTokenExclamationEqual, x,
                                           node_integer_new(c, 0, xt, loc),
                                           loc),
                              r, fb, loc);
    return lowering_sequence(c, pre, lowering_sequence(c, fbpre, r));
}

/* Generic rotations preserve the first operand's type and evaluate each
 * operand once. Normalize the count before narrowing it: the caller may pass
 * a 64/128-bit count even when rotating a small integer. */
uint32_t builtin_rotate_build(Context *c, const Builtin *b, uint32_t loc)
{
    IdList args;
    uint32_t prex = 0, precount = 0, pren = 0;

    builtin_arguments_parse(c, &args);
    if (args.size() != 2) {
        builtin_arity_check(c, loc, 2, &args);
        return node_error_new(c, loc);
    }
    args[0] = conversion_decay(c, args[0]);
    args[1] = conversion_decay(c, args[1]);
    AstQualifiedType t = ast_type_unqualified(node_at(c, args[0])->ty),
                     ct = node_at(c, args[1])->ty;
    if (!type_is_integer(c, t) || type_is_signed(c, t)) {
        report_error(c, node_at(c, args[0])->loc,
                     "%s argument must be a scalar unsigned integer type (was "
                     "'%s')",
                     "1st", tyname(c, node_at(c, args[0])->ty));
        return node_error_new(c, loc);
    }
    if (!type_is_integer(c, ct)) {
        report_error(c, node_at(c, args[1])->loc,
                     "2nd argument must be a scalar integer type (was '%s')",
                     tyname(c, ct));
        return node_error_new(c, loc);
    }
    unsigned bits =
        type_kind(c, t) == AstTypeKind::Bool ? 1 : type_integer_bits(c, t);
    AstQualifiedType work =
        bits > 128 ? t
                   : type_basic(bits <= 32   ? AstTypeKind::UnsignedInt
                                : bits <= 64 ? AstTypeKind::UnsignedLongLong
                                             : AstTypeKind::Uint128);
    unsigned countbits = type_integer_bits(c, ct);
    if (countbits > 128) {
        ct = type_unsigned(c, ct);
    } else {
        ct = type_basic(countbits <= 32   ? AstTypeKind::UnsignedInt
                        : countbits <= 64 ? AstTypeKind::UnsignedLongLong
                                          : AstTypeKind::Uint128);
    }
    uint32_t x = lowering_once(
        c, conversion_apply(c, node_rvalue(c, args[0]), work), &prex);
    uint32_t count = lowering_once(
        c, conversion_apply(c, node_rvalue(c, args[1]), ct), &precount);
    uint32_t n = binary_build(c, lex::LexTokenPercent, node_rvalue(c, count),
                              node_integer_new(c, bits, ct, loc), loc);
    n = lowering_once(
        c, conversion_apply(c, n, type_basic(AstTypeKind::UnsignedInt)), &pren);
    uint32_t reverse = binary_build(
        c, lex::LexTokenMinus,
        node_integer_new(c, bits, type_basic(AstTypeKind::UnsignedInt), loc),
        node_rvalue(c, n), loc);
    reverse = binary_build(
        c, lex::LexTokenPercent, reverse,
        node_integer_new(c, bits, type_basic(AstTypeKind::UnsignedInt), loc),
        loc);
    bool left = b->id == BuiltinId::StdcRotl;
    uint32_t a = binary_build(
        c, left ? lex::LexTokenLessLess : lex::LexTokenGreaterGreater,
        node_rvalue(c, x), node_rvalue(c, n), loc);
    uint32_t z = binary_build(
        c, left ? lex::LexTokenGreaterGreater : lex::LexTokenLessLess,
        node_rvalue(c, x), reverse, loc);
    uint32_t value =
        conversion_apply(c, binary_build(c, lex::LexTokenPipe, a, z, loc), t);
    return lowering_sequence(
        c, prex,
        lowering_sequence(c, precount, lowering_sequence(c, pren, value)));
}

} // namespace cc

} // extern "C++"
