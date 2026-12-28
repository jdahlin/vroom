/* vcc front end: shuffle, convertvector, lane builtins and elementwise abs; see builtin-table.c for where a builtin's other facts live */
#include "common/nonzero-or.h"
#include <bit>
#include <array>
#include "cc-internal.h"
#include "common/span.h"
#include "frontend/wasm-builtins.h"
#include <math.h>

namespace cc
{

/*
 * convertvector of the low half of a 16-byte integer vector (a shufflevector of its lanes
 * 0..n-1) to lanes twice as wide, which _mm_cvtepu8_epi16 and its like are: the lanes
 * interleaved with zeros, or with themselves and shifted down, so that no 8-byte vector is
 * made.  0 when node is not that.
 */
static uint32_t vector_widen_half_build(cc::Context *c, cc::AstQualifiedType rt,
                                        uint32_t node, uint32_t loc);

uint32_t vector_convert_node(cc::Context *c, cc::AstQualifiedType rt,
                             uint32_t a, uint32_t loc)
{
    uint32_t widened = cc::vector_widen_half_build(c, rt, a, loc);

    if (widened)
        return widened;
    cc::IdList args;
    cc::id_list_init(c, &args);
    cc::id_list_append(&args, a);
    return cc::builtin_node_new(c, cc::CcBuiltinConvertvector, rt, loc, &args);
}

/* a fresh automatic variable holding value; *init is its initialization */
static uint32_t builtin_vector_temporary(cc::Context *c, uint32_t value,
                                         cc::AstQualifiedType t, uint32_t *init,
                                         uint32_t loc)
{
    uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, loc);
    c->syms[sym].sc = cc::AstStorageAuto;
    uint32_t tmp = cc::node_new(c, cc::AstNodeVariable, t, loc);
    cc::node_at(c, tmp)->a = sym;
    cc::node_at(c, tmp)->flags = cc::AstNodeFlagLvalue;
    if (value)
        *init = cc::node_new_operands(c, cc::AstNodeAssign, t, loc, tmp, value);
    return tmp;
}

/* v[index] of a vector lvalue, index evaluated at run time */
static uint32_t builtin_vector_element(cc::Context *c, uint32_t v,
                                       cc::AstQualifiedType et, uint32_t index,
                                       uint32_t loc)
{
    uint32_t p =
        cc::cast_insert(c, cc::node_rvalue(c, v), cc::type_pointer(c, et),
                        cc::AstCastVectorAddress);
    uint32_t n = cc::node_new_operands(c, cc::AstNodeIndex, et, loc, p, index);
    cc::node_at(c, n)->flags = cc::AstNodeFlagLvalue;
    return n;
}

/* clang's __builtin_shufflevector(a, mask), GCC's __builtin_shuffle(a, mask):
 * lane i of the result is lane mask[i] mod N of a */
static uint32_t builtin_vector_mask_shuffle(cc::Context *c, uint32_t a,
                                            uint32_t mask, uint32_t loc)
{
    cc::AstQualifiedType at = cc::ast_type_unqualified(cc::node_at(c, a)->ty),
                         mt =
                             cc::ast_type_unqualified(cc::node_at(c, mask)->ty);

    if (!cc::type_is_vector(c, at) || cc::type_is_bool_vector(c, at) ||
        !cc::type_is_vector(c, mt) ||
        !cc::type_is_integer(c, cc::type_at(c, mt)->base) ||
        common::nonzero_or<uint64_t>(cc::type_at(c, at)->ext,
                                     cc::type_at(c, at)->n) !=
            common::nonzero_or<uint64_t>(cc::type_at(c, mt)->ext,
                                         cc::type_at(c, mt)->n)) {
        cc::report_error(c, loc,
                         "__builtin_shufflevector with two arguments needs a "
                         "vector and an integer vector of as many elements");
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);
    }
    cc::AstQualifiedType et = cc::type_at(c, at)->base,
                         mask_et = cc::type_at(c, mt)->base;
    auto lanes = static_cast<uint32_t>(common::nonzero_or<uint64_t>(
        cc::type_at(c, at)->ext, cc::type_at(c, at)->n));
    uint32_t init_a = 0, init_m = 0;
    uint32_t source = builtin_vector_temporary(c, a, at, &init_a, loc);
    uint32_t index = builtin_vector_temporary(c, mask, mt, &init_m, loc);
    uint32_t result = builtin_vector_temporary(c, 0, at, nullptr, loc);
    uint32_t sequence = cc::lowering_sequence(c, init_a, init_m);

    for (uint32_t i = 0; i < lanes; i++) {
        uint32_t lane = cc::node_rvalue(
            c, builtin_vector_element(
                   c, index, mask_et,
                   cc::node_integer_new(c, i, c->t_ptrdiff, loc), loc));
        uint32_t wrapped = cc::node_binary_new(
            c, lex::LexTokenAmpersand, c->t_ptrdiff,
            cc::cast_insert(c, lane, c->t_ptrdiff, cc::AstCastInteger),
            cc::node_integer_new(c, lanes - 1, c->t_ptrdiff, loc), loc);
        uint32_t picked = cc::node_rvalue(
            c, builtin_vector_element(c, source, et, wrapped, loc));
        uint32_t store = cc::node_new_operands(
            c, cc::AstNodeAssign, et, loc,
            builtin_vector_element(
                c, result, et, cc::node_integer_new(c, i, c->t_ptrdiff, loc),
                loc),
            picked);

        sequence = cc::lowering_sequence(c, sequence, store);
    }
    return cc::lowering_sequence(c, sequence, cc::node_rvalue(c, result));
}

/*
 * __builtin_shufflevector(a, b, i...): lanes of a then b picked by constant
 * indices (-1: undefined, here 0), a vector of as many lanes;
 * __builtin_convertvector(v, T): each lane converted to T's lane type.
 * Both lowered lane by lane in arch/<cpu>/codegen.
 */
CC_PRIVATE uint32_t builtin_vector_build(cc::Context *c, bool shuffle,
                                         uint32_t loc)
{
    cc::IdList args;
    uint32_t a = 0, b = 0;
    cc::AstQualifiedType at = 0, rt = 0;

    cc::id_list_init(c, &args);
    cc::token_expect(c, lex::LexTokenLeftParen, "'('");
    a = cc::node_rvalue(c, cc::assignment_parse(c));
    at = cc::ast_type_unqualified(cc::node_at(c, a)->ty);
    cc::token_expect(c, lex::LexTokenComma, "','");
    if (!shuffle) {
        rt = cc::type_name_parse(c);
        cc::token_expect_here(c, lex::LexTokenRightParen, "')'");
        if (!cc::type_is_vector(c, at) || !cc::type_is_vector(c, rt) ||
            common::nonzero_or<uint64_t>(cc::type_at(c, at)->ext,
                                         cc::type_at(c, at)->n) !=
                common::nonzero_or<uint64_t>(cc::type_at(c, rt)->ext,
                                             cc::type_at(c, rt)->n)) {
            cc::report_error(c, loc,
                             "first two arguments to __builtin_convertvector "
                             "must have the same number of elements");
            return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt),
                                        loc);
        }
        return cc::vector_convert_node(c, rt, a, loc);
    }
    b = cc::node_rvalue(c, cc::assignment_parse(c));
    cc::id_list_append(&args, a);
    cc::id_list_append(&args, b);
    if (cc::token_accept(c, lex::LexTokenRightParen)) {
        return builtin_vector_mask_shuffle(c, a, b, loc);
    }
    if (!cc::type_is_vector(c, at) ||
        !cc::type_is_compatible(
            c, at, cc::ast_type_unqualified(cc::node_at(c, b)->ty))) {
        cc::report_error(
            c, loc,
            "first two arguments to '__builtin_shufflevector' must "
            "have the same type");
        while (cc::token_accept(c, lex::LexTokenComma))
            cc::assignment_parse(c);
        cc::token_expect_here(c, lex::LexTokenRightParen, "')'");
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);
    }
    {
        cc::AstQualifiedType et = cc::type_at(c, at)->base;
        uint64_t n = common::nonzero_or<uint64_t>(cc::type_at(c, at)->ext,
                                                  cc::type_at(c, at)->n),
                 k = 0;

        while (cc::token_accept(c, lex::LexTokenComma)) {
            uint32_t ix = cc::assignment_parse(c);
            I128 v = 0;

            if (!cc::constant_integer(c, ix, &v) || v < -1 ||
                v >= static_cast<I128>(2 * n))
                cc::report_error(c, cc::node_at(c, ix)->loc,
                                 "index for __builtin_shufflevector must be a "
                                 "constant integer in range");
            cc::id_list_append(&args, cc::node_integer_new(
                                          c, v, cc::type_basic(cc::AstTypeInt),
                                          cc::node_at(c, ix)->loc));
            k++;
        }
        cc::token_expect_here(c, lex::LexTokenRightParen, "')'");
        bool bad = k == 0;
        if (cc::type_is_bool_vector(c, at))
            bad = bad || k > 4096;
        else
            bad =
                bad || !std::has_single_bit(k) || k * cc::type_size(c, et) > 64;
        if (bad) {
            cc::report_error(c, loc,
                             "__builtin_shufflevector: the number of indices "
                             "must be a power of two");
            return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt),
                                        loc);
        }
        if (cc::type_is_bool_vector(c, at)) {
            uint32_t size = 1;
            while (size < (k + 7) / 8)
                size *= 2;
            cc::Ctype t = *cc::type_at(c, cc::type_vector(c, et, size));
            t.ext = static_cast<uint16_t>(k), t.n = static_cast<uint32_t>(k);
            rt = cc::ast_qualified_type(cc::type_intern(c, &t), 0);
        } else
            rt = cc::type_vector(
                c, et, static_cast<uint32_t>(k * cc::type_size(c, et)));
    }
    return cc::builtin_node_new(c, cc::CcBuiltinShufflevector, rt, loc, &args);
}

/* SSE operations expressed in ordinary vector lanes, preserving argument
 * evaluation and the instruction's second-operand choice for NaNs and ties. */
CC_PRIVATE uint32_t builtin_vector_lane(cc::Context *c, uint32_t v,
                                        cc::AstQualifiedType et, unsigned i,
                                        uint32_t loc)
{
    uint32_t p =
        cc::cast_insert(c, cc::node_rvalue(c, v), cc::type_pointer(c, et),
                        cc::AstCastVectorAddress);
    uint32_t n =
        cc::node_new_operands(c, cc::AstNodeIndex, et, loc, p,
                              cc::node_integer_new(c, i, c->t_ptrdiff, loc));
    cc::node_at(c, n)->flags = cc::AstNodeFlagLvalue;
    return n;
}

/* abs has no integer promotions and INT_MIN maps to itself. Do the
 * negation in the unsigned type so that the generated operation cannot
 * acquire signed-overflow semantics. */
static uint32_t builtin_elementwise_abs_lane(cc::Context *c, uint32_t a,
                                             cc::AstQualifiedType et,
                                             uint32_t loc)
{
    if (cc::type_is_integer(c, et)) {
        cc::AstQualifiedType u = cc::type_unsigned(c, et);
        uint32_t neg = cc::conversion_apply(
            c,
            cc::node_binary_new(c, lex::LexTokenMinus, u,
                                cc::node_integer_new(c, 0, u, loc),
                                cc::conversion_apply(c, a, u), loc),
            et);
        uint32_t cond = cc::node_binary_new(
            c, lex::LexTokenLess, cc::type_basic(cc::AstTypeInt), a,
            cc::node_integer_new(c, 0, et, loc), loc);
        return cc::conversion_apply(
            c, cc::conditional_build(c, cond, neg, a, loc), et);
    }
    if (cc::type_size(c, et) == 2) {
        /* Clearing the sign bit directly also preserves signaling NaNs;
		 * converting through float would quiet them. */
        uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, et, loc);
        c->syms[sym].sc = cc::AstStorageAuto;
        uint32_t tmp = cc::node_new(c, cc::AstNodeVariable, et, loc);
        cc::node_at(c, tmp)->a = sym;
        cc::node_at(c, tmp)->flags = cc::AstNodeFlagLvalue;
        uint32_t p = cc::cast_insert(
            c, cc::address_of_build(c, tmp, loc),
            cc::type_pointer(c, cc::type_basic(cc::AstTypeUnsignedShort)),
            cc::AstCastPointerToPointer);
        uint32_t bits =
            cc::node_new(c, cc::AstNodeDereference,
                         cc::type_basic(cc::AstTypeUnsignedShort), loc);
        cc::node_at(c, bits)->a = p;
        cc::node_at(c, bits)->flags = cc::AstNodeFlagLvalue;
        uint32_t masked = cc::node_binary_new(
            c, lex::LexTokenAmpersand, cc::type_basic(cc::AstTypeUnsignedShort),
            cc::node_rvalue(c, bits),
            cc::node_integer_new(c, 0x7fff,
                                 cc::type_basic(cc::AstTypeUnsignedShort), loc),
            loc);
        uint32_t write = cc::node_new_operands(
            c, cc::AstNodeAssign, cc::type_basic(cc::AstTypeUnsignedShort), loc,
            bits, masked);
        return cc::lowering_sequence(
            c, cc::node_new_operands(c, cc::AstNodeAssign, et, loc, tmp, a),
            cc::lowering_sequence(c, write, cc::node_rvalue(c, tmp)));
    }
    const char *name =
        cc::type_kind(c, et) == cc::AstTypeFloat    ? "__builtin_fabsf"
        : cc::type_kind(c, et) == cc::AstTypeDouble ? "__builtin_fabs"
                                                    : "__builtin_fabsl";
    const cc::Builtin *b = cc::builtin_table_get();
    while (strcmp(b->name, name))
        b++;
    cc::AstQualifiedType ft = cc::builtin_type(c, b);
    uint32_t sym = cc::symbol_new(c, cc::AstSymbolBuiltin, 0, ft, loc);
    c->syms[sym].val = b - cc::builtin_table_get();
    uint32_t fn = cc::node_new(c, cc::AstNodeVariable, ft, loc);
    cc::node_at(c, fn)->a = sym;
    cc::IdList args;
    cc::id_list_init(c, &args);
    cc::id_list_append(&args, a);
    uint32_t n = cc::node_new(c, cc::AstNodeCall, et, loc);
    cc::node_at(c, n)->a = cc::conversion_decay(c, fn);
    cc::node_at(c, n)->b = cc::id_list_freeze(c, &args);
    cc::node_at(c, n)->c = 1;
    return n;
}

/* A folded argument may still contain evaluated comma operands. This
 * check includes volatile/atomic reads and respects short-circuiting, while
 * leaving genuinely constant arguments free of synthetic comma expressions
 * (which would make a C23 constexpr initializer nonconstant). */
CC_PRIVATE bool builtin_has_effects(cc::Context *c, uint32_t n, bool load)
{
    if (!n)
        return false;
    const cc::Node *x = cc::node_at(c, n);
    if (load && (x->flags & cc::AstNodeFlagLvalue) &&
        ((cc::ast_type_qualifiers(x->ty) & cc::AstQualifierVolatile) ||
         (cc::type_at(c, x->ty)->flags & cc::AstTypeFlagAtomic)))
        return true;
    switch (x->op) {
    case cc::AstNodeNumber:
    case cc::AstNodeFloatNumber:
    case cc::AstNodeZero:
    case cc::AstNodeString:
    case cc::AstNodeVariable:
    case cc::AstNodeLabelAddress:
        return false;
    case cc::AstNodeAddress:
    case cc::AstNodeMember:
        return cc::builtin_has_effects(c, x->a, false);
    case cc::AstNodeCast:
        return cc::builtin_has_effects(c, x->a,
                                       x->aux != cc::AstCastArrayDecay &&
                                           x->aux != cc::AstCastFunctionDecay);
    case cc::AstNodeUnary:
    case cc::AstNodeDereference:
        return cc::builtin_has_effects(c, x->a, true);
    case cc::AstNodeIndex:
    case cc::AstNodeBinary:
    case cc::AstNodeComma:
    case cc::AstNodeComplex:
        return cc::builtin_has_effects(c, x->a, true) ||
               cc::builtin_has_effects(c, x->b, true);
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr:
    case cc::AstNodeConditional: {
        cc::Value cv{};
        if (cc::builtin_has_effects(c, x->a, true))
            return true;
        if (cc::eval(c, x->a, &cv)) {
            bool truth = false;
            if (cv.kind == cc::CcValueInteger) {
                truth = cv.i != 0;
            } else if (cv.kind == cc::CcValueFloat) {
                if (cv.ld) {
                    truth = common::softfloat_is_nonzero(cv.q);
                } else {
                    truth = cv.f != 0;
                }
            } else {
                truth = true;
            }
            if (x->op == cc::AstNodeConditional) {
                uint32_t selected = 0;
                if (truth) {
                    selected = x->b;
                } else {
                    selected = x->c;
                }
                return cc::builtin_has_effects(c, selected, true);
            }
            return (x->op == cc::AstNodeLogicalAnd ? truth : !truth) &&
                   cc::builtin_has_effects(c, x->b, true);
        }
        return cc::builtin_has_effects(c, x->b, true) ||
               cc::builtin_has_effects(c, x->c, true);
    }
    case cc::AstNodeBuiltin:
    case cc::AstNodeCall: {
        if (x->op == cc::AstNodeBuiltin && x->aux == cc::CcBuiltinConstantP)
            return false;
        cc::Value value{};
        if (!cc::eval(c, n, &value))
            return true;
        if (x->op == cc::AstNodeCall) {
            uint32_t fn = x->a;
            while (cc::node_at(c, fn)->op == cc::AstNodeCast)
                fn = cc::node_at(c, fn)->a;
            if (cc::node_at(c, fn)->op != cc::AstNodeVariable ||
                c->syms[cc::node_at(c, fn)->a].kind != cc::AstSymbolBuiltin)
                return true;
        }
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::builtin_has_effects(c, c->lists[x->b + i], true))
                return true;
        return false;
    }
    default:
        return true;
    }
}

CC_PRIVATE uint32_t vector_abs(cc::Context *c, uint32_t arg, uint32_t loc)
{
    cc::AstQualifiedType t = cc::ast_type_unqualified(cc::node_at(c, arg)->ty),
                         et = cc::type_is_vector(c, t) ? cc::type_at(c, t)->base
                                                       : t;
    int k = cc::type_kind(c, et);
    if ((!cc::type_is_float(c, et) &&
         (!cc::type_is_integer(c, et) || !cc::type_is_signed(c, et))) ||
        k == cc::AstTypeEnum || k == cc::AstTypeBool) {
        cc::report_error(c, loc,
                         "argument to '__builtin_elementwise_abs' must be a "
                         "scalar or vector of signed integer or floating-point "
                         "type");
        return cc::node_error_new(c, loc);
    }
    /* Retain constant-expression support for scalar integer/floating args. */
    cc::Value cv{};
    if (!cc::type_is_vector(c, t) && cc::eval(c, arg, &cv) &&
        (cv.kind == cc::CcValueFloat || cv.kind == cc::CcValueInteger)) {
        /* A known value need not be a pure expression: constant evaluation
		 * of a comma expression may ignore an observable left operand.
		 * Evaluate the original exactly once, then return only its folded
		 * magnitude. Reusing arg in the integer select would evaluate it twice. */
        uint32_t folded = 0;
        if (cv.kind == cc::CcValueFloat) {
            if (cv.ld) {
                folded = cc::node_float128_new(
                    c, cv.q & ~(static_cast<U128>(1) << 127), et, loc);
            } else {
                folded = cc::node_float_new(c, fabs(cv.f), et, loc);
            }
        } else
            folded = cc::node_integer_new(
                c,
                cc::constant_truncate(
                    c,
                    cv.i < 0 ? static_cast<I128>(0 - static_cast<U128>(cv.i))
                             : cv.i,
                    et),
                et, loc);
        if (cc::builtin_has_effects(c, arg, true)) {
            return cc::lowering_sequence(c, arg, folded);
        }
        return folded;
    }
    uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, loc);
    c->syms[sym].sc = cc::AstStorageAuto;
    uint32_t saved = cc::node_new(c, cc::AstNodeVariable, t, loc);
    cc::node_at(c, saved)->a = sym;
    cc::node_at(c, saved)->flags = cc::AstNodeFlagLvalue;
    uint32_t pre =
        cc::node_new_operands(c, cc::AstNodeAssign, t, loc, saved, arg);
    if (!cc::type_is_vector(c, t))
        return cc::lowering_sequence(
            c, pre,
            cc::builtin_elementwise_abs_lane(c, cc::node_rvalue(c, saved), et,
                                             loc));
    sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, loc);
    c->syms[sym].sc = cc::AstStorageAuto;
    uint32_t out = cc::node_new(c, cc::AstNodeVariable, t, loc);
    cc::node_at(c, out)->a = sym;
    cc::node_at(c, out)->flags = cc::AstNodeFlagLvalue;
    uint32_t result = cc::node_rvalue(c, out);
    for (auto i =
             static_cast<unsigned>(cc::type_size(c, t) / cc::type_size(c, et));
         i--;) {
        uint32_t lane =
            cc::node_rvalue(c, cc::builtin_vector_lane(c, saved, et, i, loc));
        uint32_t value = cc::builtin_elementwise_abs_lane(c, lane, et, loc);
        uint32_t dst = cc::builtin_vector_lane(c, out, et, i, loc);
        result = cc::lowering_sequence(
            c, cc::node_new_operands(c, cc::AstNodeAssign, et, loc, dst, value),
            result);
    }
    return cc::lowering_sequence(c, pre, result);
}

CC_PRIVATE uint32_t builtin_elementwise_abs_build(cc::Context *c,
                                                  const cc::Builtin *b,
                                                  uint32_t loc)
{
    cc::IdList args;
    cc::builtin_arguments_parse(c, &args);
    if (args.size() != 1) {
        cc::builtin_arity_check(c, loc, 1, &args);
        return cc::node_error_new(c, loc);
    }
    (void)b;
    return cc::vector_abs(c, cc::conversion_decay(c, args[0]), loc);
}

static uint32_t scalar_elementwise(cc::Context *c, int what, uint32_t a,
                                   uint32_t b, uint32_t loc);

/* the lane-wise operation SSE2 has one instruction for, its mnemonic by the
   lanes' size and sign ("": none), on two vectors of vt; 0: none */
struct X86LaneOperation {
    const char *signed_bytes, *unsigned_bytes, *signed_words, *unsigned_words;
};
static uint32_t vector_x86_operator(cc::Context *c, const X86LaneOperation &of,
                                    uint32_t a, uint32_t b,
                                    cc::AstQualifiedType vt, uint32_t loc)
{
    /* (32 bytes: one AVX2 instruction or one a half, as the function's
       features say; 64 bytes stay vector operations) */
    const uint64_t size = cc::type_size(c, vt);
    const cc::AstQualifiedType element = AST_TYPE(c, vt)->base;
    const uint64_t lane = cc::type_size(c, element);
    if (!CC_X86_64(c) || (size != 16 && size != 32) || lane > 2)
        return 0;
    const char *name = of.unsigned_bytes;
    if (lane == 2)
        name = of.unsigned_words;
    if (cc::type_is_signed(c, element)) {
        name = of.signed_bytes;
        if (lane == 2)
            name = of.signed_words;
    }
    if (!*name)
        return 0;
    cc::IdList args;
    cc::id_list_init(c, &args);
    cc::id_list_append(&args, a);
    cc::id_list_append(&args, b);
    const cc::Builtin instruction = {.name = name};
    return cc::builtin_x86_instruction_build(c, &instruction, &args, vt, loc);
}

/* __builtin_elementwise_min and _max of two vectors of one integer type:
 * each lane the smaller (larger) of the two, as the vector operations
 * b ^ ((a ^ b) & (a < b)) with the comparison's -1 / 0 lanes as the mask;
 * both operands are evaluated once (floating-point lanes, whose NaN rules
 * minnum has, and scalars are not done). */
CC_PRIVATE uint32_t vector_minmax(cc::Context *c, bool max, uint32_t a,
                                  uint32_t b, uint32_t loc)
{
    {
        /* scalars of one integer type: in their own type, unpromoted */
        uint32_t da = cc::conversion_decay(c, a),
                 db = cc::conversion_decay(c, b);
        cc::AstQualifiedType st =
            cc::ast_type_unqualified(cc::node_at(c, da)->ty);
        if (!cc::type_is_vector(c, st) && cc::type_is_integer(c, st) &&
            cc::type_is_compatible(
                c, st, cc::ast_type_unqualified(cc::node_at(c, db)->ty))) {
            int what = 0;
            if (max) {
                what = 1;
            } else {
                what = 0;
            }
            return cc::scalar_elementwise(c, what, da, db, loc);
        }
    }
    a = cc::node_rvalue(c, a), b = cc::node_rvalue(c, b);
    cc::AstQualifiedType vt = cc::ast_type_unqualified(cc::node_at(c, a)->ty);
    if (!cc::type_is_vector(c, vt) ||
        !cc::type_is_compatible(
            c, vt, cc::ast_type_unqualified(cc::node_at(c, b)->ty)) ||
        !cc::type_is_integer(c, cc::type_at(c, vt)->base)) {
        const char *selected = nullptr;
        if (max) {
            selected = "max";
        } else {
            selected = "min";
        }
        cc::report_error(c, loc,
                         "arguments to '__builtin_elementwise_%s' must be "
                         "vectors of one integer type",
                         selected);
        return cc::node_error_new(c, loc);
    }
    X86LaneOperation x86 = {.signed_bytes = "",
                            .unsigned_bytes = " pminub",
                            .signed_words = " pminsw",
                            .unsigned_words = ""};
    if (max) {
        x86.unsigned_bytes = " pmaxub";
        x86.signed_words = " pmaxsw";
    }
    if (const uint32_t made = cc::vector_x86_operator(c, x86, a, b, vt, loc))
        return made;
    uint32_t pre[2], saved[2], values[2] = {a, b};
    for (int i = 0; i < 2; i++) {
        uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, vt, loc);
        c->syms[sym].sc = cc::AstStorageAuto;
        saved[i] = cc::node_new(c, cc::AstNodeVariable, vt, loc);
        cc::node_at(c, saved[i])->a = sym;
        cc::node_at(c, saved[i])->flags = cc::AstNodeFlagLvalue;
        pre[i] = cc::node_new_operands(c, cc::AstNodeAssign, vt, loc, saved[i],
                                       values[i]);
    }
    uint32_t x = cc::node_rvalue(c, saved[0]), y = cc::node_rvalue(c, saved[1]);
    uint32_t mask =
        cc::node_binary_new(c, max ? lex::LexTokenGreater : lex::LexTokenLess,
                            cc::type_vector_mask(c, vt), x, y, loc);
    mask = cc::cast_insert(c, mask, vt, cc::AstCastNop);
    uint32_t diff = cc::node_binary_new(c, lex::LexTokenCaret, vt, x, y, loc);
    diff = cc::node_binary_new(c, lex::LexTokenAmpersand, vt, diff, mask, loc);
    uint32_t result = cc::node_binary_new(
        c, lex::LexTokenCaret, vt, cc::node_rvalue(c, saved[1]), diff, loc);
    return cc::lowering_sequence(c, pre[0],
                                 cc::lowering_sequence(c, pre[1], result));
}

/* __builtin_reduce_{add,max,min,and,or,xor}(v): horizontal reduction across
 * the lanes of an integer vector, op = 0..5. */
CC_PRIVATE uint32_t vector_reduce(cc::Context *c, int op, uint32_t arg,
                                  uint32_t loc)
{
    arg = cc::node_rvalue(c, arg);
    cc::AstQualifiedType vt = cc::ast_type_unqualified(cc::node_at(c, arg)->ty);
    if (!cc::type_is_vector(c, vt) ||
        !cc::type_is_integer(c, cc::type_at(c, vt)->base))
        return cc::node_error_new(c, loc);
    cc::AstQualifiedType et = cc::type_at(c, vt)->base;
    uint32_t n = cc::type_at(c, vt)->n;
    uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, vt, loc);
    c->syms[sym].sc = cc::AstStorageAuto;
    uint32_t saved = cc::node_new(c, cc::AstNodeVariable, vt, loc);
    cc::node_at(c, saved)->a = sym;
    cc::node_at(c, saved)->flags = cc::AstNodeFlagLvalue;
    uint32_t seq =
        cc::node_new_operands(c, cc::AstNodeAssign, vt, loc, saved, arg);
    uint32_t acc_sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, et, loc);
    c->syms[acc_sym].sc = cc::AstStorageAuto;
    uint32_t acc = cc::node_new(c, cc::AstNodeVariable, et, loc);
    cc::node_at(c, acc)->a = acc_sym;
    cc::node_at(c, acc)->flags = cc::AstNodeFlagLvalue;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t idx =
            cc::node_integer_new(c, i, cc::type_basic(cc::AstTypeInt), loc);
        uint32_t lane =
            cc::node_new_operands(c, cc::AstNodeIndex, et, loc, saved, idx);
        cc::node_at(c, lane)->flags = cc::AstNodeFlagLvalue;
        /* (the vector's type, as a subscript has it: a vector of bool's
           lanes are bits) */
        cc::node_at(c, lane)->c = vt;
        if (cc::type_is_bool_vector(c, vt))
            cc::node_at(c, lane)->aux = 1;
        uint32_t val = cc::node_rvalue(c, lane);
        uint32_t next = val;
        if (i > 0) {
            uint32_t cur = cc::node_rvalue(c, acc);
            if (op == 0)
                next = cc::node_binary_new(c, lex::LexTokenPlus, et, cur, val,
                                           loc);
            else if (op == 1 || op == 2) {
                int cmp_tok = 0;
                if (op == 1) {
                    cmp_tok = lex::LexTokenGreater;
                } else {
                    cmp_tok = lex::LexTokenLess;
                }
                uint32_t cond = cc::node_binary_new(
                    c, cmp_tok, cc::type_basic(cc::AstTypeInt), cur, val, loc);
                next = cc::conversion_apply(
                    c, cc::conditional_build(c, cond, cur, val, loc), et);
            } else if (op == 3)
                next = cc::node_binary_new(c, lex::LexTokenAmpersand, et, cur,
                                           val, loc);
            else if (op == 4)
                next = cc::node_binary_new(c, lex::LexTokenPipe, et, cur, val,
                                           loc);
            else
                next = cc::node_binary_new(c, lex::LexTokenCaret, et, cur, val,
                                           loc);
        }
        uint32_t assign =
            cc::node_new_operands(c, cc::AstNodeAssign, et, loc, acc, next);
        seq = cc::lowering_sequence(c, seq, assign);
    }
    return cc::lowering_sequence(c, seq, cc::node_rvalue(c, acc));
}

CC_PRIVATE uint32_t builtin_elementwise_minmax_build(cc::Context *c,
                                                     const cc::Builtin *b,
                                                     uint32_t loc)
{
    cc::IdList args;
    cc::builtin_arguments_parse(c, &args);
    if (args.size() != 2) {
        cc::builtin_arity_check(c, loc, 2, &args);
        return cc::node_error_new(c, loc);
    }
    if (cc::target_is_x86_64(c) && (b->id == cc::CcBuiltinElementwiseMin ||
                                    b->id == cc::CcBuiltinElementwiseMax)) {
        uint32_t values[2] = {cc::conversion_decay(c, args[0]),
                              cc::conversion_decay(c, args[1])};
        cc::AstQualifiedType t = cc::node_at(c, values[0])->ty;
        if (cc::type_is_vector(c, t))
            t = cc::type_at(c, t)->base;
        if (!cc::type_is_integer(c, t))
            return cc::lane_generic_build(c, b->name, values, 2, loc);
    }
    if (b->id == cc::CcBuiltinElementwiseAddSat ||
        b->id == cc::CcBuiltinElementwiseSubSat)
        return cc::vector_saturate(c, b->id == cc::CcBuiltinElementwiseSubSat,
                                   cc::conversion_decay(c, args[0]),
                                   cc::conversion_decay(c, args[1]), loc);
    return cc::vector_minmax(c, b->id == cc::CcBuiltinElementwiseMax,
                             cc::conversion_decay(c, args[0]),
                             cc::conversion_decay(c, args[1]), loc);
}

/* ---- vector helpers of the builtins below, in the AST's vector operations */

/* WebAssembly's instruction for lanes of 8 or 16 bits of the 16-byte vectors
   `values`: the row of wasm_builtins that begins with `name`; 0: none */
CC_PRIVATE uint32_t vector_wasm_operator(cc::Context *c, const char *name,
                                         const uint32_t *values, uint32_t n,
                                         cc::AstQualifiedType vt, uint32_t loc)
{
    if (!pp::target_is_wasm(c->o->target) ||
        !(c->o->wasm_features & ::wasm::FeatureSimd128) ||
        cc::type_size(c, vt) != 16)
        return 0;
    const cc::AstQualifiedType element = cc::type_at(c, vt)->base;
    const char *shape = "i8x16";
    if (cc::type_size(c, element) == 2)
        shape = "i16x8";
    else if (cc::type_size(c, element) != 1)
        return 0;
    const char *sign = "u_";
    if (n == 1)
        sign = "";
    else if (cc::type_is_signed(c, element))
        sign = "s_";
    std::array<char, 32> row{};
    snprintf(row.data(), row.size(), "%s%s%s", name, sign, shape);
    const frontend::WasmBuiltin *found =
        frontend::wasm_builtin_named(row.data());
    if (!found)
        return 0;
    cc::IdList args;
    cc::id_list_init(c, &args);
    for (const uint32_t value : common::vspan(values, n))
        cc::id_list_append(&args, value);
    cc::id_list_append(
        &args, cc::node_integer_new(c, found - frontend::wasm_builtins.data(),
                                    cc::type_basic(cc::AstTypeInt), loc));
    return cc::builtin_node_new(c, cc::CcBuiltinWasm, vt, loc, &args);
}

/* value held in an automatic temporary: *pre assigns it, the result reads it */
static uint32_t vector_hold(cc::Context *c, uint32_t value,
                            cc::AstQualifiedType t, uint32_t *pre, uint32_t loc)
{
    uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, loc);
    c->syms[sym].sc = cc::AstStorageAuto;
    uint32_t var = cc::node_new(c, cc::AstNodeVariable, t, loc);
    cc::node_at(c, var)->a = sym;
    cc::node_at(c, var)->flags = cc::AstNodeFlagLvalue;
    uint32_t assign =
        cc::node_new_operands(c, cc::AstNodeAssign, t, loc, var, value);
    if (*pre) {
        *pre = cc::lowering_sequence(c, *pre, assign);
    } else {
        *pre = assign;
    }
    return var;
}

static uint32_t vector_op(cc::Context *c, int op, cc::AstQualifiedType t,
                          uint32_t l, uint32_t r, uint32_t loc)
{
    return cc::node_binary_new(c, op, t, l, r, loc);
}

/* a vector's lanes picked from a and b by indices (a, then b), of type rt */
static uint32_t vector_pick(cc::Context *c, cc::AstQualifiedType rt, uint32_t a,
                            uint32_t b, common::VspanRange<const int> indices,
                            uint32_t loc)
{
    cc::IdList list;
    cc::id_list_init(c, &list);
    cc::id_list_append(&list, a);
    cc::id_list_append(&list, b);
    for (auto indice : indices)
        cc::id_list_append(
            &list, cc::node_integer_new(c, indice,
                                        cc::type_basic(cc::AstTypeInt), loc));
    return cc::builtin_node_new(c, cc::CcBuiltinShufflevector, rt, loc, &list);
}

static uint32_t vector_widen_half_build(cc::Context *c, cc::AstQualifiedType rt,
                                        uint32_t node, uint32_t loc)
{
    const struct cc::Node *x = cc::node_at(c, node);

    if (!cc::target_is_x86_64(c) || x->op != cc::AstNodeBuiltin ||
        x->aux != cc::CcBuiltinShufflevector || x->c < 2)
        return 0;
    uint32_t first = c->lists[x->b];
    uint32_t second = c->lists[x->b + 1];
    uint32_t lanes = x->c - 2;
    cc::AstQualifiedType from =
        cc::ast_type_unqualified(cc::node_at(c, first)->ty);

    if (!cc::type_is_vector(c, from) || !cc::type_is_vector(c, rt) ||
        cc::type_size(c, from) != 16 || cc::type_size(c, rt) != 16 ||
        cc::expression_has_side_effects(c, second))
        return 0;
    cc::AstQualifiedType narrow = cc::type_at(c, from)->base;
    cc::AstQualifiedType wide = cc::type_at(c, rt)->base;
    auto width = static_cast<uint32_t>(cc::type_size(c, narrow));

    if (!cc::type_is_integer(c, narrow) || !cc::type_is_integer(c, wide) ||
        cc::type_size(c, wide) != 2 * width || lanes * width != 8 || width > 4)
        return 0;
    for (uint32_t i = 0; i < lanes; i++) {
        I128 index = 0;

        if (!cc::constant_integer(c, c->lists[x->b + 2 + i], &index) ||
            index != static_cast<I128>(i))
            return 0;
    }
    bool zero = !cc::type_is_signed(c, narrow);
    uint32_t pre = 0;
    uint32_t held = cc::vector_hold(c, first, from, &pre, loc);
    uint32_t other = cc::node_rvalue(c, held);

    if (zero)
        other =
            cc::vector_op(c, lex::LexTokenCaret, from, cc::node_rvalue(c, held),
                          cc::node_rvalue(c, held), loc);
    std::array<int, 16> picked;

    for (uint32_t i = 0; i < lanes; i++) {
        picked[2 * i] = static_cast<int>(i);
        picked[2 * i + 1] = static_cast<int>(i);
        if (zero)
            picked[2 * i + 1] = static_cast<int>(2 * lanes + i);
    }
    uint32_t mixed =
        cc::vector_pick(c, from, cc::node_rvalue(c, held), other,
                        common::vspan(picked.data(), 2 * lanes), loc);
    if (!zero) { /* each wide lane holds its narrow one twice: shift one out */
        cc::AstQualifiedType shorts = cc::type_basic(cc::AstTypeShort);

        if (width == 2)
            shorts = cc::type_basic(cc::AstTypeInt);
        if (width == 4)
            shorts = cc::type_basic(cc::AstTypeLongLong);
        cc::AstQualifiedType work = cc::type_vector(c, shorts, 16);

        mixed =
            cc::vector_op(c, lex::LexTokenGreaterGreater, work,
                          cc::cast_insert(c, mixed, work, cc::AstCastNop),
                          cc::node_integer_new(c, 8 * width, shorts, loc), loc);
    }
    return cc::lowering_sequence(c, pre,
                                 cc::cast_insert(c, mixed, rt, cc::AstCastNop));
}

/* __builtin_elementwise_min, _max, _add_sat and _sub_sat of two scalars of
 * one integer type (clang takes them as it takes vectors): the operands held
 * once, the result by comparisons and conditionals, in the operands' type.
 * what: 0 min, 1 max, 2 add_sat, 3 sub_sat. */
static uint32_t scalar_elementwise(cc::Context *c, int what, uint32_t a,
                                   uint32_t b, uint32_t loc)
{
    cc::AstQualifiedType et = cc::ast_type_unqualified(cc::node_at(c, a)->ty);
    int bits = static_cast<int>(cc::type_size(c, et)) * 8;
    uint32_t pre = 0;
    uint32_t x = cc::vector_hold(c, a, et, &pre, loc);
    uint32_t y = cc::vector_hold(c, b, et, &pre, loc);
    uint32_t result = 0;
    if (what < 2) {
        uint32_t cmp =
            cc::binary_build(c, what ? lex::LexTokenGreater : lex::LexTokenLess,
                             cc::node_rvalue(c, x), cc::node_rvalue(c, y), loc);
        result = cc::conditional_build(c, cmp, cc::node_rvalue(c, x),
                                       cc::node_rvalue(c, y), loc);
        result = cc::cast_insert(c, result, et, cc::AstCastInteger);
        return cc::lowering_sequence(c, pre, result);
    }
    bool sub = what == 3;
    uint32_t sum = cc::cast_insert(
        c,
        cc::binary_build(c, sub ? lex::LexTokenMinus : lex::LexTokenPlus,
                         cc::node_rvalue(c, x), cc::node_rvalue(c, y), loc),
        et, cc::AstCastInteger);
    uint32_t held = cc::vector_hold(c, sum, et, &pre, loc);
    if (!cc::type_is_signed(c, et)) {
        I128 top = (static_cast<I128>(1) << bits) - 1;
        uint32_t wrapped = 0;
        if (sub) {
            wrapped =
                cc::binary_build(c, lex::LexTokenLess, cc::node_rvalue(c, x),
                                 cc::node_rvalue(c, y), loc);
            top = 0;
        } else {
            wrapped =
                cc::binary_build(c, lex::LexTokenLess, cc::node_rvalue(c, held),
                                 cc::node_rvalue(c, x), loc);
        }
        result = cc::conditional_build(c, wrapped,
                                       cc::node_integer_new(c, top, et, loc),
                                       cc::node_rvalue(c, held), loc);
    } else {
        I128 top = (static_cast<I128>(1) << (bits - 1)) - 1;
        uint32_t zero = cc::node_integer_new(c, 0, et, loc);
        /* overflow: add ((x ^ r) & (y ^ r)) < 0, sub ((x ^ y) & (x ^ r)) < 0 */
        uint32_t left = cc::binary_build(
            c, lex::LexTokenCaret, cc::node_rvalue(c, x),
            sub ? cc::node_rvalue(c, y) : cc::node_rvalue(c, held), loc);
        uint32_t right = cc::binary_build(c, lex::LexTokenCaret,
                                          sub ? cc::node_rvalue(c, x)
                                              : cc::node_rvalue(c, y),
                                          cc::node_rvalue(c, held), loc);
        uint32_t overflow = cc::binary_build(
            c, lex::LexTokenLess,
            cc::binary_build(c, lex::LexTokenAmpersand, left, right, loc), zero,
            loc);
        uint32_t negative = cc::binary_build(c, lex::LexTokenLess,
                                             cc::node_rvalue(c, x), zero, loc);
        uint32_t clamp = cc::conditional_build(
            c, negative, cc::node_integer_new(c, -top - 1, et, loc),
            cc::node_integer_new(c, top, et, loc), loc);
        result = cc::conditional_build(c, overflow, clamp,
                                       cc::node_rvalue(c, held), loc);
    }
    return cc::lowering_sequence(
        c, pre, cc::cast_insert(c, result, et, cc::AstCastInteger));
}

/* __builtin_elementwise_add_sat and _sub_sat of two vectors of one integer
 * type: the result clamped to the element's range, by vector operations
 * only.  Unsigned: a + b | (r < a), a - b & (a >= b); signed: the lanes
 * whose sign overflowed take INT_MAX or INT_MIN by a's sign. */
CC_PRIVATE uint32_t vector_saturate(cc::Context *c, bool sub, uint32_t a,
                                    uint32_t b, uint32_t loc)
{
    {
        /* scalars of one integer type: in their own type, unpromoted */
        uint32_t da = cc::conversion_decay(c, a),
                 db = cc::conversion_decay(c, b);
        cc::AstQualifiedType st =
            cc::ast_type_unqualified(cc::node_at(c, da)->ty);
        if (!cc::type_is_vector(c, st) && cc::type_is_integer(c, st) &&
            cc::type_is_compatible(
                c, st, cc::ast_type_unqualified(cc::node_at(c, db)->ty))) {
            int what = 0;
            if (sub) {
                what = 3;
            } else {
                what = 2;
            }
            return cc::scalar_elementwise(c, what, da, db, loc);
        }
    }
    a = cc::node_rvalue(c, a), b = cc::node_rvalue(c, b);
    cc::AstQualifiedType vt = cc::ast_type_unqualified(cc::node_at(c, a)->ty);
    if (!cc::type_is_vector(c, vt) ||
        !cc::type_is_compatible(
            c, vt, cc::ast_type_unqualified(cc::node_at(c, b)->ty)) ||
        !cc::type_is_integer(c, cc::type_at(c, vt)->base)) {
        const char *selected = nullptr;
        if (sub) {
            selected = "sub";
        } else {
            selected = "add";
        }
        cc::report_error(c, loc,
                         "arguments to '__builtin_elementwise_%s_sat' must be "
                         "vectors of one integer type",
                         selected);
        return cc::node_error_new(c, loc);
    }
    cc::AstQualifiedType et = cc::type_at(c, vt)->base;
    int bits = static_cast<int>(cc::type_size(c, et)) * 8;
    const char *wasm = " add_sat_";
    if (sub)
        wasm = " sub_sat_";
    const std::array<uint32_t, 2> operands = {a, b};
    if (const uint32_t made = cc::vector_wasm_operator(
            c, wasm, operands.data(), operands.size(), vt, loc))
        return made;
    X86LaneOperation x86 = {.signed_bytes = " paddsb",
                            .unsigned_bytes = " paddusb",
                            .signed_words = " paddsw",
                            .unsigned_words = " paddusw"};
    if (sub)
        x86 = {.signed_bytes = " psubsb",
               .unsigned_bytes = " psubusb",
               .signed_words = " psubsw",
               .unsigned_words = " psubusw"};
    if (const uint32_t made = cc::vector_x86_operator(c, x86, a, b, vt, loc))
        return made;
    uint32_t pre = 0;
    uint32_t x = cc::vector_hold(c, a, vt, &pre, loc);
    uint32_t y = cc::vector_hold(c, b, vt, &pre, loc);
    uint32_t xr = cc::node_rvalue(c, x), yr = cc::node_rvalue(c, y);
    int selected_2 = 0;
    if (sub) {
        selected_2 = lex::LexTokenMinus;
    } else {
        selected_2 = lex::LexTokenPlus;
    }
    uint32_t r = cc::vector_op(c, selected_2, vt, xr, yr, loc);
    cc::AstQualifiedType mask_type = cc::type_vector_mask(c, vt);
    uint32_t result = 0;
    if (!cc::type_is_signed(c, et)) {
        uint32_t held = cc::vector_hold(c, r, vt, &pre, loc);
        uint32_t m = 0;
        if (sub)
            m = cc::vector_op(c, lex::LexTokenGreaterEqual, mask_type,
                              cc::node_rvalue(c, x), cc::node_rvalue(c, y),
                              loc);
        else
            m = cc::vector_op(c, lex::LexTokenLess, mask_type,
                              cc::node_rvalue(c, held), cc::node_rvalue(c, x),
                              loc);
        m = cc::cast_insert(c, m, vt, cc::AstCastNop);
        result =
            cc::vector_op(c, sub ? lex::LexTokenAmpersand : lex::LexTokenPipe,
                          vt, cc::node_rvalue(c, held), m, loc);
    } else {
        uint32_t rr = 0;
        uint32_t held = cc::vector_hold(c, r, vt, &pre, loc);
        rr = cc::node_rvalue(c, held);
        uint32_t ovf = 0;
        if (sub)
            ovf = cc::vector_op(c, lex::LexTokenAmpersand, vt,
                                cc::vector_op(c, lex::LexTokenCaret, vt,
                                              cc::node_rvalue(c, x),
                                              cc::node_rvalue(c, y), loc),
                                cc::vector_op(c, lex::LexTokenCaret, vt,
                                              cc::node_rvalue(c, x), rr, loc),
                                loc);
        else
            ovf = cc::vector_op(c, lex::LexTokenAmpersand, vt,
                                cc::vector_op(c, lex::LexTokenCaret, vt,
                                              cc::node_rvalue(c, x), rr, loc),
                                cc::vector_op(c, lex::LexTokenCaret, vt,
                                              cc::node_rvalue(c, y),
                                              cc::node_rvalue(c, held), loc),
                                loc);
        ovf = cc::vector_op(c, lex::LexTokenGreaterGreater, vt, ovf,
                            cc::node_integer_new(c, bits - 1, et, loc), loc);
        I128 top = (static_cast<I128>(1) << (bits - 1)) - 1;
        uint32_t sat = cc::vector_op(
            c, lex::LexTokenCaret, vt,
            cc::vector_op(c, lex::LexTokenGreaterGreater, vt,
                          cc::node_rvalue(c, x),
                          cc::node_integer_new(c, bits - 1, et, loc), loc),
            cc::node_integer_new(c, top, et, loc), loc);
        uint32_t diff =
            cc::vector_op(c, lex::LexTokenAmpersand, vt,
                          cc::vector_op(c, lex::LexTokenCaret, vt,
                                        cc::node_rvalue(c, held), sat, loc),
                          ovf, loc);
        result = cc::vector_op(c, lex::LexTokenCaret, vt,
                               cc::node_rvalue(c, held), diff, loc);
    }
    return cc::lowering_sequence(c, pre, result);
}

static bool x86_constant(cc::Context *c, uint32_t n, const char *name,
                         uint32_t loc, I128 *v)
{
    if (cc::expression_has_side_effects(c, n) ||
        !cc::constant_integer(c, n, v)) {
        cc::report_error(c, loc, "argument to '%s' must be a constant integer",
                         name);
        return false;
    }
    return true;
}

/* the SSE2 builtins that are shuffles, shifts and conversions: ordinary
 * vector operations (a shuffle, a shift by a splat, a converted vector), so
 * that code generation picks the instructions; true when name is one */
CC_PRIVATE bool builtin_x86_sse2_build(cc::Context *c, const char *name,
                                       cc::IdList *args,
                                       cc::AstQualifiedType rt, uint32_t loc,
                                       uint32_t *out)
{
    cc::AstQualifiedType bytes =
        cc::type_vector(c, cc::type_basic(cc::AstTypeChar), 16);
    cc::AstQualifiedType it = cc::type_basic(cc::AstTypeInt);
    I128 imm = 0;
    std::array<int, 16> idx;
    if (!strcmp(name, "emms")) {
        *out =
            cc::cast_insert(c, cc::node_integer_new(c, 0, it, loc),
                            cc::type_basic(cc::AstTypeVoid), cc::AstCastVoid);
        return true;
    }
    if (!strcmp(name, "minps") || !strcmp(name, "maxps")) {
        /* a < b (a > b) ? a : b per lane, as the instruction (b when either is
           a NaN): a vector compare's mask selects a's bits, b ^ ((a ^ b) & m) */
        if (args->size() != 2) {
            *out = cc::node_error_new(c, loc);
            return true;
        }
        cc::AstQualifiedType ft =
            cc::type_vector(c, cc::type_basic(cc::AstTypeFloat), 16);
        cc::AstQualifiedType wt = cc::type_vector(c, it, 16);
        uint32_t pre = 0;
        uint32_t a =
            cc::vector_hold(c,
                            cc::cast_insert(c, cc::node_rvalue(c, (*args)[0]),
                                            ft, cc::AstCastNop),
                            ft, &pre, loc);
        uint32_t b =
            cc::vector_hold(c,
                            cc::cast_insert(c, cc::node_rvalue(c, (*args)[1]),
                                            ft, cc::AstCastNop),
                            ft, &pre, loc);
        int op = lex::LexTokenLess;
        if (name[1] == 'a')
            op = lex::LexTokenGreater;
        uint32_t mask = cc::node_binary_new(c, op, cc::type_vector_mask(c, ft),
                                            cc::node_rvalue(c, a),
                                            cc::node_rvalue(c, b), loc);
        mask = cc::cast_insert(c, mask, wt, cc::AstCastNop);
        uint32_t ai =
            cc::cast_insert(c, cc::node_rvalue(c, a), wt, cc::AstCastNop);
        uint32_t bi =
            cc::cast_insert(c, cc::node_rvalue(c, b), wt, cc::AstCastNop);
        uint32_t diff = cc::vector_op(c, lex::LexTokenCaret, wt, ai, bi, loc);
        diff = cc::vector_op(c, lex::LexTokenAmpersand, wt, diff, mask, loc);
        uint32_t result = cc::vector_op(
            c, lex::LexTokenCaret, wt,
            cc::cast_insert(c, cc::node_rvalue(c, b), wt, cc::AstCastNop), diff,
            loc);
        *out = cc::lowering_sequence(
            c, pre, cc::cast_insert(c, result, rt, cc::AstCastNop));
        return true;
    }
    if (!strcmp(name, "undef128")) {
        /* any value: a fresh automatic variable's */
        uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, rt, loc);
        c->syms[sym].sc = cc::AstStorageAuto;
        uint32_t var = cc::node_new(c, cc::AstNodeVariable, rt, loc);
        cc::node_at(c, var)->a = sym;
        cc::node_at(c, var)->flags = cc::AstNodeFlagLvalue;
        *out = cc::node_rvalue(c, var);
        return true;
    }
    if (!strcmp(name, "pshufd") || !strcmp(name, "pshuflw") ||
        !strcmp(name, "pshufhw")) {
        if (args->size() != 2 ||
            !cc::x86_constant(c, (*args)[1], name, loc, &imm)) {
            *out = cc::node_error_new(c, loc);
            return true;
        }
        unsigned n = name[5] == 'd' ? 4 : 8, lo = name[5] == 'l',
                 hi = name[5] == 'h';
        for (unsigned i = 0; i < n; i++) {
            unsigned pick = static_cast<unsigned>(imm >> (2 * (i & 3))) & 3;
            idx[i] = static_cast<int>(i);
            if (n == 4 || (lo && i < 4))
                idx[i] = static_cast<int>(pick);
            else if (hi && i >= 4)
                idx[i] = static_cast<int>(4 + pick);
        }
        uint32_t pre = 0;
        uint32_t v = cc::vector_hold(c, (*args)[0], rt, &pre, loc);
        *out = cc::lowering_sequence(
            c, pre,
            cc::vector_pick(c, rt, cc::node_rvalue(c, v), cc::node_rvalue(c, v),
                            common::vspan(idx.data(), n), loc));
        return true;
    }
    if (!strcmp(name, "pslldqi128_byteshift") ||
        !strcmp(name, "psrldqi128_byteshift")) {
        if (args->size() != 2 ||
            !cc::x86_constant(c, (*args)[1], name, loc, &imm)) {
            *out = cc::node_error_new(c, loc);
            return true;
        }
        bool left = name[2] == 'l';
        long n = 0;
        if (imm < 0 || imm > 16) {
            n = 16;
        } else {
            n = static_cast<long>(imm);
        }
        for (int i = 0; i < 16; i++) {
            long from = 0;
            if (left) {
                from = i - n;
            } else {
                from = i + n;
            }
            /* index 0..15: the zero vector (first operand), 16..31: the data.  Any zero byte will do:
               this one makes the result 16 bytes in a row of the two, which has instructions */
            auto byte = static_cast<int>(from & 15);
            if (from >= 0 && from < 16)
                byte += 16;
            idx[static_cast<size_t>(i)] = byte;
        }
        uint32_t pre = 0;
        uint32_t v =
            cc::vector_hold(c,
                            cc::cast_insert(c, cc::node_rvalue(c, (*args)[0]),
                                            bytes, cc::AstCastNop),
                            bytes, &pre, loc);
        uint32_t zero =
            cc::vector_op(c, lex::LexTokenCaret, bytes, cc::node_rvalue(c, v),
                          cc::node_rvalue(c, v), loc);
        uint32_t shifted =
            cc::vector_pick(c, bytes, zero, cc::node_rvalue(c, v),
                            common::vspan(idx.data(), idx.size()), loc);
        *out = cc::lowering_sequence(
            c, pre, cc::cast_insert(c, shifted, rt, cc::AstCastNop));
        return true;
    }
    if (!strcmp(name, "cvttps2dq")) {
        cc::IdList one;
        cc::id_list_init(c, &one);
        cc::id_list_append(&one, (*args)[0]);
        *out =
            cc::builtin_node_new(c, cc::CcBuiltinConvertvector, rt, loc, &one);
        return true;
    }
    if (!strcmp(name, "cvttpd2dq")) {
        cc::AstQualifiedType pair = cc::type_vector(c, it, 8);
        cc::IdList one;
        cc::id_list_init(c, &one);
        cc::id_list_append(&one, (*args)[0]);
        uint32_t pre = 0;
        uint32_t narrowed =
            cc::vector_hold(c,
                            cc::builtin_node_new(c, cc::CcBuiltinConvertvector,
                                                 pair, loc, &one),
                            pair, &pre, loc);
        for (int i = 0; i < 4; i++)
            idx[static_cast<size_t>(i)] = i;
        uint32_t zero = cc::vector_op(c, lex::LexTokenCaret, pair,
                                      cc::node_rvalue(c, narrowed),
                                      cc::node_rvalue(c, narrowed), loc);
        *out = cc::lowering_sequence(
            c, pre,
            cc::vector_pick(c, rt, cc::node_rvalue(c, narrowed), zero,
                            common::vspan(idx.data(), 4), loc));
        return true;
    }
    if (!strncmp(name, "vec_ext_v", 9) || !strncmp(name, "vec_set_v", 9)) {
        bool set = name[4] == 's';
        int selected = 0;
        if (set) {
            selected = 2;
        } else {
            selected = 1;
        }
        uint32_t index = (*args)[selected];
        cc::AstQualifiedType vt =
            cc::ast_type_unqualified(cc::node_at(c, (*args)[0])->ty);
        cc::AstQualifiedType et = cc::type_at(c, vt)->base;
        /* clang takes the lane modulo the lanes' number */
        if (args->size() != (set ? 3u : 2u) ||
            !cc::x86_constant(c, index, name, loc, &imm)) {
            *out = cc::node_error_new(c, loc);
            return true;
        }
        imm &= 16 / cc::type_size(c, et) - 1;
        uint32_t pre = 0;
        uint32_t v = cc::vector_hold(c, (*args)[0], vt, &pre, loc);
        if (!set) {
            *out = cc::lowering_sequence(
                c, pre,
                cc::node_rvalue(
                    c, cc::builtin_vector_lane(
                           c, v, et, static_cast<unsigned>(imm), loc)));
            return true;
        }
        uint32_t store = cc::node_new_operands(
            c, cc::AstNodeAssign, et, loc,
            cc::builtin_vector_lane(c, v, et, static_cast<unsigned>(imm), loc),
            (*args)[1]);
        *out = cc::lowering_sequence(
            c, pre, cc::lowering_sequence(c, store, cc::node_rvalue(c, v)));
        return true;
    }
    /* shifts of every lane by one count: pslliw.. as left shifts, psrli.. as
       logical (unsigned lanes) and psrai.. as arithmetic right shifts; a
       count at or past the lane's width gives 0 (sign bits for psra) */
    if (name[0] == 'p' && name[1] == 's' && strlen(name) == 9 &&
        !strcmp(name + 5, "i128") && (name[2] == 'l' || name[2] == 'r') &&
        (name[3] == 'l' || name[3] == 'a')) {
        char width = name[4];
        if (args->size() != 2 ||
            (width != 'w' && width != 'd' && width != 'q')) {
            *out = cc::node_error_new(c, loc);
            return true;
        }
        bool left = name[2] == 'l', arithmetic = name[3] == 'a';
        cc::AstQualifiedType vt =
            cc::ast_type_unqualified(cc::node_at(c, (*args)[0])->ty);
        cc::AstQualifiedType et = cc::type_at(c, vt)->base;
        cc::AstQualifiedType work = vt;
        if (!arithmetic)
            work = cc::type_vector(c, cc::type_unsigned(c, et), 16);
        cc::AstQualifiedType wet = cc::type_at(c, work)->base;
        int bits = static_cast<int>(cc::type_size(c, et)) * 8;
        int op = 0;
        if (left) {
            op = lex::LexTokenLessLess;
        } else {
            op = lex::LexTokenGreaterGreater;
        }
        uint32_t pre = 0;
        uint32_t v =
            cc::vector_hold(c,
                            cc::cast_insert(c, cc::node_rvalue(c, (*args)[0]),
                                            work, cc::AstCastNop),
                            work, &pre, loc);
        uint32_t count =
            cc::conversion_apply(c, cc::node_rvalue(c, (*args)[1]),
                                 cc::type_basic(cc::AstTypeUnsignedInt));
        uint32_t held = cc::vector_hold(
            c, count, cc::type_basic(cc::AstTypeUnsignedInt), &pre, loc);
        uint32_t cnt = cc::node_rvalue(c, held);
        cc::AstQualifiedType ut = cc::type_basic(cc::AstTypeUnsignedInt);
        uint32_t valid =
            cc::node_binary_new(c, lex::LexTokenLess, it, cnt,
                                cc::node_integer_new(c, bits, ut, loc), loc);
        /* all ones where the count is below the width, else 0; without a branch, so that a
           count that is constant after inlining folds away (the shift takes an immediate) */
        uint32_t mask = cc::node_binary_new(
            c, lex::LexTokenMinus, ut, cc::node_integer_new(c, 0, ut, loc),
            cc::conversion_apply(c, valid, ut), loc);
        uint32_t result = 0;
        if (arithmetic) {
            /* the count clamped to bits - 1 */
            uint32_t apart = cc::node_binary_new(
                c, lex::LexTokenCaret, ut, cc::node_rvalue(c, held),
                cc::node_integer_new(c, bits - 1, ut, loc), loc);
            uint32_t clamped = cc::node_binary_new(
                c, lex::LexTokenCaret, ut,
                cc::node_binary_new(c, lex::LexTokenAmpersand, ut, apart, mask,
                                    loc),
                cc::node_integer_new(c, bits - 1, ut, loc), loc);
            result = cc::vector_op(c, op, work, cc::node_rvalue(c, v),
                                   cc::conversion_apply(c, clamped, wet), loc);
        } else {
            uint32_t low = cc::node_binary_new(
                c, lex::LexTokenAmpersand, ut, cc::node_rvalue(c, held),
                cc::node_integer_new(c, bits - 1, ut, loc), loc);
            uint32_t moved =
                cc::vector_op(c, op, work, cc::node_rvalue(c, v),
                              cc::conversion_apply(c, low, wet), loc);
            uint32_t keep =
                cc::conversion_apply(c, cc::conversion_apply(c, mask, it), wet);
            result = cc::vector_op(c, lex::LexTokenAmpersand, work, moved, keep,
                                   loc);
        }
        *out = cc::lowering_sequence(
            c, pre, cc::cast_insert(c, result, rt, cc::AstCastNop));
        return true;
    }
    return false;
}

} // namespace cc
