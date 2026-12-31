/* vcc front end: shuffle, convertvector, lane builtins and elementwise abs; see builtin-table.c for where a builtin's other facts live */
module;

#include <math.h>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/*
 * convertvector of the low half of a 16-byte integer vector (a shufflevector of its lanes
 * 0..n-1) to lanes twice as wide, which _mm_cvtepu8_epi16 and its like are: the lanes
 * interleaved with zeros, or with themselves and shifted down, so that no 8-byte vector is
 * made.  0 when node is not that.
 */
static uint32_t vector_widen_half_build(Context *c, AstQualifiedType rt,
                                        uint32_t node, uint32_t loc);

uint32_t vector_convert_node(Context *c, AstQualifiedType rt, uint32_t a,
                             uint32_t loc)
{
    uint32_t widened = vector_widen_half_build(c, rt, a, loc);

    if (widened)
        return widened;
    IdList args;
    id_list_init(c, &args);
    id_list_append(&args, a);
    return builtin_node_new(c, BuiltinId::Convertvector, rt, loc, &args);
}

/* a fresh automatic variable holding value; *init is its initialization */
static uint32_t builtin_vector_temporary(Context *c, uint32_t value,
                                         AstQualifiedType t, uint32_t *init,
                                         uint32_t loc)
{
    uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, t, loc);
    c->syms[sym].sc = AstStorageClass::Auto;
    uint32_t tmp = node_new(c, AstNodeKind::Variable, t, loc);
    node_at(c, tmp)->a = sym;
    node_at(c, tmp)->flags = AstNodeFlagLvalue;
    if (value)
        *init = node_new_operands(c, AstNodeKind::Assign, t, loc, tmp, value);
    return tmp;
}

/* v[index] of a vector lvalue, index evaluated at run time */
static uint32_t builtin_vector_element(Context *c, uint32_t v,
                                       AstQualifiedType et, uint32_t index,
                                       uint32_t loc)
{
    uint32_t p = cast_insert(c, node_rvalue(c, v), type_pointer(c, et),
                             AstCastKind::VectorAddress);
    uint32_t n = node_new_operands(c, AstNodeKind::Index, et, loc, p, index);
    node_at(c, n)->flags = AstNodeFlagLvalue;
    return n;
}

/* clang's __builtin_shufflevector(a, mask), GCC's __builtin_shuffle(a, mask):
 * lane i of the result is lane mask[i] mod N of a */
static uint32_t builtin_vector_mask_shuffle(Context *c, uint32_t a,
                                            uint32_t mask, uint32_t loc)
{
    AstQualifiedType at = ast_type_unqualified(node_at(c, a)->ty),
                     mt = ast_type_unqualified(node_at(c, mask)->ty);

    if (!type_is_vector(c, at) || type_is_bool_vector(c, at) ||
        !type_is_vector(c, mt) || !type_is_integer(c, type_at(c, mt)->base) ||
        common::nonzero_or<uint64_t>(type_at(c, at)->ext, type_at(c, at)->n) !=
            common::nonzero_or<uint64_t>(type_at(c, mt)->ext,
                                         type_at(c, mt)->n)) {
        report_error(c, loc,
                     "__builtin_shufflevector with two arguments needs a "
                     "vector and an integer vector of as many elements");
        return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
    }
    AstQualifiedType et = type_at(c, at)->base, mask_et = type_at(c, mt)->base;
    auto lanes = static_cast<uint32_t>(
        common::nonzero_or<uint64_t>(type_at(c, at)->ext, type_at(c, at)->n));
    uint32_t init_a = 0, init_m = 0;
    uint32_t source = builtin_vector_temporary(c, a, at, &init_a, loc);
    uint32_t index = builtin_vector_temporary(c, mask, mt, &init_m, loc);
    uint32_t result = builtin_vector_temporary(c, 0, at, {}, loc);
    uint32_t sequence = lowering_sequence(c, init_a, init_m);

    for (uint32_t i = 0; i < lanes; i++) {
        uint32_t lane =
            node_rvalue(c, builtin_vector_element(
                               c, index, mask_et,
                               node_integer_new(c, i, c->t_ptrdiff, loc), loc));
        uint32_t wrapped = node_binary_new(
            c, lex::LexTokenAmpersand, c->t_ptrdiff,
            cast_insert(c, lane, c->t_ptrdiff, AstCastKind::Integer),
            node_integer_new(c, lanes - 1, c->t_ptrdiff, loc), loc);
        uint32_t picked =
            node_rvalue(c, builtin_vector_element(c, source, et, wrapped, loc));
        uint32_t store = node_new_operands(
            c, AstNodeKind::Assign, et, loc,
            builtin_vector_element(
                c, result, et, node_integer_new(c, i, c->t_ptrdiff, loc), loc),
            picked);

        sequence = lowering_sequence(c, sequence, store);
    }
    return lowering_sequence(c, sequence, node_rvalue(c, result));
}

/*
 * __builtin_shufflevector(a, b, i...): lanes of a then b picked by constant
 * indices (-1: undefined, here 0), a vector of as many lanes;
 * __builtin_convertvector(v, T): each lane converted to T's lane type.
 * Both lowered lane by lane in arch/<cpu>/codegen.
 */
uint32_t builtin_vector_build(Context *c, bool shuffle, uint32_t loc)
{
    IdList args;
    uint32_t a = 0, b = 0;
    AstQualifiedType at = 0, rt = 0;

    id_list_init(c, &args);
    token_expect(c, lex::LexTokenLeftParen, "'('");
    a = node_rvalue(c, assignment_parse(c));
    at = ast_type_unqualified(node_at(c, a)->ty);
    token_expect(c, lex::LexTokenComma, "','");
    if (!shuffle) {
        rt = type_name_parse(c);
        token_expect_here(c, lex::LexTokenRightParen, "')'");
        if (!type_is_vector(c, at) || !type_is_vector(c, rt) ||
            common::nonzero_or<uint64_t>(type_at(c, at)->ext,
                                         type_at(c, at)->n) !=
                common::nonzero_or<uint64_t>(type_at(c, rt)->ext,
                                             type_at(c, rt)->n)) {
            report_error(c, loc,
                         "first two arguments to __builtin_convertvector "
                         "must have the same number of elements");
            return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
        }
        return vector_convert_node(c, rt, a, loc);
    }
    b = node_rvalue(c, assignment_parse(c));
    id_list_append(&args, a);
    id_list_append(&args, b);
    if (token_accept(c, lex::LexTokenRightParen)) {
        return builtin_vector_mask_shuffle(c, a, b, loc);
    }
    if (!type_is_vector(c, at) ||
        !type_is_compatible(c, at, ast_type_unqualified(node_at(c, b)->ty))) {
        report_error(c, loc,
                     "first two arguments to '__builtin_shufflevector' must "
                     "have the same type");
        while (token_accept(c, lex::LexTokenComma))
            assignment_parse(c);
        token_expect_here(c, lex::LexTokenRightParen, "')'");
        return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
    }
    {
        AstQualifiedType et = type_at(c, at)->base;
        uint64_t n = common::nonzero_or<uint64_t>(type_at(c, at)->ext,
                                                  type_at(c, at)->n),
                 k = 0;

        while (token_accept(c, lex::LexTokenComma)) {
            uint32_t ix = assignment_parse(c);
            I128 v = 0;

            if (!constant_integer(c, ix, &v) || v < -1 ||
                v >= static_cast<I128>(2 * n))
                report_error(c, node_at(c, ix)->loc,
                             "index for __builtin_shufflevector must be a "
                             "constant integer in range");
            id_list_append(&args,
                           node_integer_new(c, v, type_basic(AstTypeKind::Int),
                                            node_at(c, ix)->loc));
            k++;
        }
        token_expect_here(c, lex::LexTokenRightParen, "')'");
        bool bad = k == 0;
        if (type_is_bool_vector(c, at))
            bad = bad || k > 4096;
        else
            bad = bad || !std::has_single_bit(k) || k * type_size(c, et) > 64;
        if (bad) {
            report_error(c, loc,
                         "__builtin_shufflevector: the number of indices "
                         "must be a power of two");
            return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
        }
        if (type_is_bool_vector(c, at)) {
            uint32_t size = 1;
            while (size < (k + 7) / 8)
                size *= 2;
            Ctype t = *type_at(c, type_vector(c, et, size));
            t.ext = static_cast<uint16_t>(k), t.n = static_cast<uint32_t>(k);
            rt = ast_qualified_type(type_intern(c, &t), 0);
        } else
            rt =
                type_vector(c, et, static_cast<uint32_t>(k * type_size(c, et)));
    }
    return builtin_node_new(c, BuiltinId::Shufflevector, rt, loc, &args);
}

/* SSE operations expressed in ordinary vector lanes, preserving argument
 * evaluation and the instruction's second-operand choice for NaNs and ties. */
uint32_t builtin_vector_lane(Context *c, uint32_t v, AstQualifiedType et,
                             unsigned i, uint32_t loc)
{
    uint32_t p = cast_insert(c, node_rvalue(c, v), type_pointer(c, et),
                             AstCastKind::VectorAddress);
    uint32_t n = node_new_operands(c, AstNodeKind::Index, et, loc, p,
                                   node_integer_new(c, i, c->t_ptrdiff, loc));
    node_at(c, n)->flags = AstNodeFlagLvalue;
    return n;
}

/* abs has no integer promotions and INT_MIN maps to itself. Do the
 * negation in the unsigned type so that the generated operation cannot
 * acquire signed-overflow semantics. */
static uint32_t builtin_elementwise_abs_lane(Context *c, uint32_t a,
                                             AstQualifiedType et, uint32_t loc)
{
    if (type_is_integer(c, et)) {
        AstQualifiedType u = type_unsigned(c, et);
        uint32_t neg =
            conversion_apply(c,
                             node_binary_new(c, lex::LexTokenMinus, u,
                                             node_integer_new(c, 0, u, loc),
                                             conversion_apply(c, a, u), loc),
                             et);
        uint32_t cond =
            node_binary_new(c, lex::LexTokenLess, type_basic(AstTypeKind::Int),
                            a, node_integer_new(c, 0, et, loc), loc);
        return conversion_apply(c, conditional_build(c, cond, neg, a, loc), et);
    }
    if (type_size(c, et) == 2) {
        /* Clearing the sign bit directly also preserves signaling NaNs;
		 * converting through float would quiet them. */
        uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, et, loc);
        c->syms[sym].sc = AstStorageClass::Auto;
        uint32_t tmp = node_new(c, AstNodeKind::Variable, et, loc);
        node_at(c, tmp)->a = sym;
        node_at(c, tmp)->flags = AstNodeFlagLvalue;
        uint32_t p =
            cast_insert(c, address_of_build(c, tmp, loc),
                        type_pointer(c, type_basic(AstTypeKind::UnsignedShort)),
                        AstCastKind::PointerToPointer);
        uint32_t bits = node_new(c, AstNodeKind::Dereference,
                                 type_basic(AstTypeKind::UnsignedShort), loc);
        node_at(c, bits)->a = p;
        node_at(c, bits)->flags = AstNodeFlagLvalue;
        uint32_t masked = node_binary_new(
            c, lex::LexTokenAmpersand, type_basic(AstTypeKind::UnsignedShort),
            node_rvalue(c, bits),
            node_integer_new(c, 0x7fff, type_basic(AstTypeKind::UnsignedShort),
                             loc),
            loc);
        uint32_t write = node_new_operands(
            c, AstNodeKind::Assign, type_basic(AstTypeKind::UnsignedShort), loc,
            bits, masked);
        return lowering_sequence(
            c, node_new_operands(c, AstNodeKind::Assign, et, loc, tmp, a),
            lowering_sequence(c, write, node_rvalue(c, tmp)));
    }
    const char *name =
        type_kind(c, et) == AstTypeKind::Float    ? "__builtin_fabsf"
        : type_kind(c, et) == AstTypeKind::Double ? "__builtin_fabs"
                                                  : "__builtin_fabsl";
    const Builtin *b = builtin_table_get();
    while (strcmp(b->name, name))
        b++;
    AstQualifiedType ft = builtin_type(c, b);
    uint32_t sym = symbol_new(c, AstSymbolKind::Builtin, 0, ft, loc);
    c->syms[sym].val = b - builtin_table_get();
    uint32_t fn = node_new(c, AstNodeKind::Variable, ft, loc);
    node_at(c, fn)->a = sym;
    IdList args;
    id_list_init(c, &args);
    id_list_append(&args, a);
    uint32_t n = node_new(c, AstNodeKind::Call, et, loc);
    node_at(c, n)->a = conversion_decay(c, fn);
    node_at(c, n)->b = id_list_freeze(c, &args);
    node_at(c, n)->c = 1;
    return n;
}

/* A folded argument may still contain evaluated comma operands. This
 * check includes volatile/atomic reads and respects short-circuiting, while
 * leaving genuinely constant arguments free of synthetic comma expressions
 * (which would make a C23 constexpr initializer nonconstant). */
bool builtin_has_effects(Context *c, uint32_t n, bool load)
{
    if (!n)
        return false;
    const Node *x = node_at(c, n);
    if (load && (x->flags & AstNodeFlagLvalue) &&
        ((ast_type_qualifiers(x->ty) & AstQualifierVolatile) ||
         (type_at(c, x->ty)->flags & AstTypeFlagAtomic)))
        return true;
    switch (x->op) {
    case AstNodeKind::Number:
    case AstNodeKind::FloatNumber:
    case AstNodeKind::Zero:
    case AstNodeKind::String:
    case AstNodeKind::Variable:
    case AstNodeKind::LabelAddress:
        return false;
    case AstNodeKind::Address:
    case AstNodeKind::Member:
        return builtin_has_effects(c, x->a, false);
    case AstNodeKind::Cast:
        return builtin_has_effects(c, x->a,
                                   x->cast_kind() != AstCastKind::ArrayDecay &&
                                       x->cast_kind() !=
                                           AstCastKind::FunctionDecay);
    case AstNodeKind::Unary:
    case AstNodeKind::Dereference:
        return builtin_has_effects(c, x->a, true);
    case AstNodeKind::Index:
    case AstNodeKind::Binary:
    case AstNodeKind::Comma:
    case AstNodeKind::Complex:
        return builtin_has_effects(c, x->a, true) ||
               builtin_has_effects(c, x->b, true);
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr:
    case AstNodeKind::Conditional: {
        Value cv{};
        if (builtin_has_effects(c, x->a, true))
            return true;
        if (eval(c, x->a, &cv)) {
            bool truth = false;
            if (cv.kind == ValueKind::Integer) {
                truth = cv.i != 0;
            } else if (cv.kind == ValueKind::Float) {
                if (cv.ld) {
                    truth = common::softfloat_is_nonzero(cv.q);
                } else {
                    truth = cv.f != 0;
                }
            } else {
                truth = true;
            }
            if (x->op == AstNodeKind::Conditional) {
                return builtin_has_effects(c, truth ? x->b : x->c, true);
            }
            return (x->op == AstNodeKind::LogicalAnd ? truth : !truth) &&
                   builtin_has_effects(c, x->b, true);
        }
        return builtin_has_effects(c, x->b, true) ||
               builtin_has_effects(c, x->c, true);
    }
    case AstNodeKind::Builtin:
    case AstNodeKind::Call: {
        if (x->op == AstNodeKind::Builtin &&
            x->builtin_id() == BuiltinId::ConstantP)
            return false;
        Value value{};
        if (!eval(c, n, &value))
            return true;
        if (x->op == AstNodeKind::Call) {
            uint32_t fn = x->a;
            while (node_at(c, fn)->op == AstNodeKind::Cast)
                fn = node_at(c, fn)->a;
            if (node_at(c, fn)->op != AstNodeKind::Variable ||
                c->syms[node_at(c, fn)->a].kind != AstSymbolKind::Builtin)
                return true;
        }
        for (uint32_t i = 0; i < x->c; i++)
            if (builtin_has_effects(c, c->lists[x->b + i], true))
                return true;
        return false;
    }
    default:
        return true;
    }
}

uint32_t vector_abs(Context *c, uint32_t arg, uint32_t loc)
{
    AstQualifiedType t = ast_type_unqualified(node_at(c, arg)->ty),
                     et = type_is_vector(c, t) ? type_at(c, t)->base : t;
    AstTypeKind k = type_kind(c, et);
    if ((!type_is_float(c, et) &&
         (!type_is_integer(c, et) || !type_is_signed(c, et))) ||
        k == AstTypeKind::Enum || k == AstTypeKind::Bool) {
        report_error(c, loc,
                     "argument to '__builtin_elementwise_abs' must be a "
                     "scalar or vector of signed integer or floating-point "
                     "type");
        return node_error_new(c, loc);
    }
    /* Retain constant-expression support for scalar integer/floating args. */
    Value cv{};
    if (!type_is_vector(c, t) && eval(c, arg, &cv) &&
        (cv.kind == ValueKind::Float || cv.kind == ValueKind::Integer)) {
        /* A known value need not be a pure expression: constant evaluation
		 * of a comma expression may ignore an observable left operand.
		 * Evaluate the original exactly once, then return only its folded
		 * magnitude. Reusing arg in the integer select would evaluate it twice. */
        uint32_t folded = 0;
        if (cv.kind == ValueKind::Float) {
            if (cv.ld) {
                folded = node_float128_new(
                    c, cv.q & ~(static_cast<U128>(1) << 127), et, loc);
            } else {
                folded = node_float_new(c, fabs(cv.f), et, loc);
            }
        } else
            folded = node_integer_new(
                c,
                constant_truncate(
                    c,
                    cv.i < 0 ? static_cast<I128>(0 - static_cast<U128>(cv.i))
                             : cv.i,
                    et),
                et, loc);
        if (builtin_has_effects(c, arg, true)) {
            return lowering_sequence(c, arg, folded);
        }
        return folded;
    }
    uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, t, loc);
    c->syms[sym].sc = AstStorageClass::Auto;
    uint32_t saved = node_new(c, AstNodeKind::Variable, t, loc);
    node_at(c, saved)->a = sym;
    node_at(c, saved)->flags = AstNodeFlagLvalue;
    uint32_t pre =
        node_new_operands(c, AstNodeKind::Assign, t, loc, saved, arg);
    if (!type_is_vector(c, t))
        return lowering_sequence(
            c, pre,
            builtin_elementwise_abs_lane(c, node_rvalue(c, saved), et, loc));
    sym = symbol_new(c, AstSymbolKind::Variable, 0, t, loc);
    c->syms[sym].sc = AstStorageClass::Auto;
    uint32_t out = node_new(c, AstNodeKind::Variable, t, loc);
    node_at(c, out)->a = sym;
    node_at(c, out)->flags = AstNodeFlagLvalue;
    uint32_t result = node_rvalue(c, out);
    for (auto i = static_cast<unsigned>(type_size(c, t) / type_size(c, et));
         i--;) {
        uint32_t lane =
            node_rvalue(c, builtin_vector_lane(c, saved, et, i, loc));
        uint32_t value = builtin_elementwise_abs_lane(c, lane, et, loc);
        uint32_t dst = builtin_vector_lane(c, out, et, i, loc);
        result = lowering_sequence(
            c, node_new_operands(c, AstNodeKind::Assign, et, loc, dst, value),
            result);
    }
    return lowering_sequence(c, pre, result);
}

uint32_t builtin_elementwise_abs_build(Context *c, const Builtin *b,
                                       uint32_t loc)
{
    IdList args;
    builtin_arguments_parse(c, &args);
    if (args.size() != 1) {
        builtin_arity_check(c, loc, 1, &args);
        return node_error_new(c, loc);
    }
    (void)b;
    return vector_abs(c, conversion_decay(c, args[0]), loc);
}

static uint32_t scalar_elementwise(Context *c, int what, uint32_t a, uint32_t b,
                                   uint32_t loc);

/* the lane-wise operation SSE2 has one instruction for, its mnemonic by the
   lanes' size and sign ("": none), on two vectors of vt; 0: none */
struct X86LaneOperation {
    const char *signed_bytes, *unsigned_bytes, *signed_words, *unsigned_words;
};
static uint32_t vector_x86_operator(Context *c, const X86LaneOperation &of,
                                    uint32_t a, uint32_t b, AstQualifiedType vt,
                                    uint32_t loc)
{
    /* (32 bytes: one AVX2 instruction or one a half, as the function's
       features say; 64 bytes stay vector operations) */
    const uint64_t size = type_size(c, vt);
    const AstQualifiedType element = type_at(c, vt)->base;
    const uint64_t lane = type_size(c, element);
    if (!target_is_x86_64(c) || (size != 16 && size != 32) || lane > 2)
        return 0;
    const char *name = of.unsigned_bytes;
    if (lane == 2)
        name = of.unsigned_words;
    if (type_is_signed(c, element)) {
        name = of.signed_bytes;
        if (lane == 2)
            name = of.signed_words;
    }
    if (!*name)
        return 0;
    IdList args;
    id_list_init(c, &args);
    id_list_append(&args, a);
    id_list_append(&args, b);
    const Builtin instruction = {.name = name};
    return builtin_x86_instruction_build(c, &instruction, &args, vt, loc);
}

/* __builtin_elementwise_min and _max of two vectors of one integer type:
 * each lane the smaller (larger) of the two, as the vector operations
 * b ^ ((a ^ b) & (a < b)) with the comparison's -1 / 0 lanes as the mask;
 * both operands are evaluated once (floating-point lanes, whose NaN rules
 * minnum has, and scalars are not done). */
uint32_t vector_minmax(Context *c, bool max, uint32_t a, uint32_t b,
                       uint32_t loc)
{
    {
        /* scalars of one integer type: in their own type, unpromoted */
        uint32_t da = conversion_decay(c, a), db = conversion_decay(c, b);
        AstQualifiedType st = ast_type_unqualified(node_at(c, da)->ty);
        if (!type_is_vector(c, st) && type_is_integer(c, st) &&
            type_is_compatible(c, st,
                               ast_type_unqualified(node_at(c, db)->ty))) {
            int what = max ? 1 : 0;
            return scalar_elementwise(c, what, da, db, loc);
        }
    }
    a = node_rvalue(c, a), b = node_rvalue(c, b);
    AstQualifiedType vt = ast_type_unqualified(node_at(c, a)->ty);
    if (!type_is_vector(c, vt) ||
        !type_is_compatible(c, vt, ast_type_unqualified(node_at(c, b)->ty)) ||
        !type_is_integer(c, type_at(c, vt)->base)) {
        report_error(c, loc,
                     "arguments to '__builtin_elementwise_%s' must be "
                     "vectors of one integer type",
                     max ? "max" : "min");
        return node_error_new(c, loc);
    }
    X86LaneOperation x86 = {.signed_bytes = "",
                            .unsigned_bytes = " pminub",
                            .signed_words = " pminsw",
                            .unsigned_words = ""};
    if (max) {
        x86.unsigned_bytes = " pmaxub";
        x86.signed_words = " pmaxsw";
    }
    if (const uint32_t made = vector_x86_operator(c, x86, a, b, vt, loc))
        return made;
    std::array<uint32_t, 2> pre;
    std::array<uint32_t, 2> saved;
    std::array<uint32_t, 2> values = {a, b};
    for (uint32_t i = 0; i < 2; i++) {
        uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, vt, loc);
        c->syms[sym].sc = AstStorageClass::Auto;
        saved[i] = node_new(c, AstNodeKind::Variable, vt, loc);
        node_at(c, saved[i])->a = sym;
        node_at(c, saved[i])->flags = AstNodeFlagLvalue;
        pre[i] = node_new_operands(c, AstNodeKind::Assign, vt, loc, saved[i],
                                   values[i]);
    }
    uint32_t x = node_rvalue(c, saved[0]), y = node_rvalue(c, saved[1]);
    uint32_t mask =
        node_binary_new(c, max ? lex::LexTokenGreater : lex::LexTokenLess,
                        type_vector_mask(c, vt), x, y, loc);
    mask = cast_insert(c, mask, vt, AstCastKind::Nop);
    uint32_t diff = node_binary_new(c, lex::LexTokenCaret, vt, x, y, loc);
    diff = node_binary_new(c, lex::LexTokenAmpersand, vt, diff, mask, loc);
    uint32_t result = node_binary_new(c, lex::LexTokenCaret, vt,
                                      node_rvalue(c, saved[1]), diff, loc);
    return lowering_sequence(c, pre[0], lowering_sequence(c, pre[1], result));
}

/* __builtin_reduce_{add,max,min,and,or,xor}(v): horizontal reduction across
 * the lanes of an integer vector, op = 0..5. */
uint32_t vector_reduce(Context *c, int op, uint32_t arg, uint32_t loc)
{
    arg = node_rvalue(c, arg);
    AstQualifiedType vt = ast_type_unqualified(node_at(c, arg)->ty);
    if (!type_is_vector(c, vt) || !type_is_integer(c, type_at(c, vt)->base)) {
        if (!node_is_error(c, arg))
            report_error(c, node_range(c, arg).b,
                         "1st argument must be a vector of integer types (was "
                         "'%s')",
                         tyname(c, vt));
        return node_error_new(c, loc);
    }
    AstQualifiedType et = type_at(c, vt)->base;
    uint32_t n = type_at(c, vt)->n;
    uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, vt, loc);
    c->syms[sym].sc = AstStorageClass::Auto;
    uint32_t saved = node_new(c, AstNodeKind::Variable, vt, loc);
    node_at(c, saved)->a = sym;
    node_at(c, saved)->flags = AstNodeFlagLvalue;
    uint32_t seq =
        node_new_operands(c, AstNodeKind::Assign, vt, loc, saved, arg);
    uint32_t acc_sym = symbol_new(c, AstSymbolKind::Variable, 0, et, loc);
    c->syms[acc_sym].sc = AstStorageClass::Auto;
    uint32_t acc = node_new(c, AstNodeKind::Variable, et, loc);
    node_at(c, acc)->a = acc_sym;
    node_at(c, acc)->flags = AstNodeFlagLvalue;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t idx =
            node_integer_new(c, i, type_basic(AstTypeKind::Int), loc);
        uint32_t lane =
            node_new_operands(c, AstNodeKind::Index, et, loc, saved, idx);
        node_at(c, lane)->flags = AstNodeFlagLvalue;
        /* (the vector's type, as a subscript has it: a vector of bool's
           lanes are bits) */
        node_at(c, lane)->c = vt;
        if (type_is_bool_vector(c, vt))
            node_at(c, lane)->aux = 1;
        uint32_t val = node_rvalue(c, lane);
        uint32_t next = val;
        if (i > 0) {
            uint32_t cur = node_rvalue(c, acc);
            if (op == 0)
                next = node_binary_new(c, lex::LexTokenPlus, et, cur, val, loc);
            else if (op == 1 || op == 2) {
                int cmp_tok =
                    op == 1 ? lex::LexTokenGreater : lex::LexTokenLess;
                uint32_t cond = node_binary_new(
                    c, cmp_tok, type_basic(AstTypeKind::Int), cur, val, loc);
                next = conversion_apply(
                    c, conditional_build(c, cond, cur, val, loc), et);
            } else if (op == 3)
                next = node_binary_new(c, lex::LexTokenAmpersand, et, cur, val,
                                       loc);
            else if (op == 4)
                next = node_binary_new(c, lex::LexTokenPipe, et, cur, val, loc);
            else
                next =
                    node_binary_new(c, lex::LexTokenCaret, et, cur, val, loc);
        }
        uint32_t assign =
            node_new_operands(c, AstNodeKind::Assign, et, loc, acc, next);
        seq = lowering_sequence(c, seq, assign);
    }
    return lowering_sequence(c, seq, node_rvalue(c, acc));
}

uint32_t builtin_elementwise_minmax_build(Context *c, const Builtin *b,
                                          uint32_t loc)
{
    IdList args;
    builtin_arguments_parse(c, &args);
    if (args.size() != 2) {
        builtin_arity_check(c, loc, 2, &args);
        return node_error_new(c, loc);
    }
    const bool saturates = b->id == BuiltinId::ElementwiseAddSat ||
                           b->id == BuiltinId::ElementwiseSubSat;
    std::array<AstQualifiedType, 2> types;
    for (uint32_t i = 0; i < 2; i++) {
        if (node_is_error(c, args[i]))
            return args[i];
        types[i] =
            ast_type_unqualified(node_at(c, conversion_decay(c, args[i]))->ty);
    }
    AstQualifiedType lane = types[0];
    if (type_is_vector(c, lane))
        lane = type_at(c, lane)->base;
    if (saturates ? !type_is_integer(c, lane) : !type_is_arithmetic(c, lane)) {
        report_error(c, node_range(c, args[0]).b,
                     "%s argument must be a %s (was '%s')", "1st",
                     saturates ? "scalar or vector of integer types"
                               : "vector, integer or floating-point type",
                     tyname(c, types[0]));
        return node_error_new(c, loc);
    }
    if (!type_is_compatible(c, types[0], types[1])) {
        report_error(c, node_range(c, args[0]).b,
                     "arguments are of different types ('%s' vs '%s')",
                     tyname(c, types[0]), tyname(c, types[1]));
        return node_error_new(c, loc);
    }
    if (target_is_x86_64(c) && (b->id == BuiltinId::ElementwiseMin ||
                                b->id == BuiltinId::ElementwiseMax)) {
        std::array<uint32_t, 2> values = {conversion_decay(c, args[0]),
                                          conversion_decay(c, args[1])};
        AstQualifiedType t = node_at(c, values[0])->ty;
        if (type_is_vector(c, t))
            t = type_at(c, t)->base;
        if (!type_is_integer(c, t))
            return lane_generic_build(c, b->name, values.data(), 2, loc);
    }
    if (b->id == BuiltinId::ElementwiseAddSat ||
        b->id == BuiltinId::ElementwiseSubSat)
        return vector_saturate(c, b->id == BuiltinId::ElementwiseSubSat,
                               conversion_decay(c, args[0]),
                               conversion_decay(c, args[1]), loc);
    return vector_minmax(c, b->id == BuiltinId::ElementwiseMax,
                         conversion_decay(c, args[0]),
                         conversion_decay(c, args[1]), loc);
}

/* ---- vector helpers of the builtins below, in the AST's vector operations */

/* WebAssembly's instruction for lanes of 8 or 16 bits of the 16-byte vectors
   `values`: the row of wasm_builtins that begins with `name`; 0: none */
uint32_t vector_wasm_operator(Context *c, const char *name,
                              const uint32_t *values, uint32_t n,
                              AstQualifiedType vt, uint32_t loc)
{
    if (!pp::target_is_wasm(c->o->target) ||
        !(c->o->wasm_features & ::wasm::FeatureSimd128) ||
        type_size(c, vt) != 16)
        return 0;
    const AstQualifiedType element = type_at(c, vt)->base;
    const char *shape = "i8x16";
    if (type_size(c, element) == 2)
        shape = "i16x8";
    else if (type_size(c, element) != 1)
        return 0;
    const char *sign = "u_";
    if (n == 1)
        sign = "";
    else if (type_is_signed(c, element))
        sign = "s_";
    std::array<char, 32> row{};
    snprintf(row.data(), row.size(), "%s%s%s", name, sign, shape);
    const frontend::WasmBuiltin *found =
        frontend::wasm_builtin_named(row.data());
    if (!found)
        return 0;
    IdList args;
    id_list_init(c, &args);
    for (const uint32_t value : common::vspan(values, n))
        id_list_append(&args, value);
    id_list_append(&args,
                   node_integer_new(c, found - frontend::wasm_builtins.data(),
                                    type_basic(AstTypeKind::Int), loc));
    return builtin_node_new(c, BuiltinId::Wasm, vt, loc, &args);
}

/* value held in an automatic temporary: *pre assigns it, the result reads it */
static uint32_t vector_hold(Context *c, uint32_t value, AstQualifiedType t,
                            uint32_t *pre, uint32_t loc)
{
    uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, t, loc);
    c->syms[sym].sc = AstStorageClass::Auto;
    uint32_t var = node_new(c, AstNodeKind::Variable, t, loc);
    node_at(c, var)->a = sym;
    node_at(c, var)->flags = AstNodeFlagLvalue;
    uint32_t assign =
        node_new_operands(c, AstNodeKind::Assign, t, loc, var, value);
    if (*pre) {
        *pre = lowering_sequence(c, *pre, assign);
    } else {
        *pre = assign;
    }
    return var;
}

static uint32_t vector_op(Context *c, int op, AstQualifiedType t, uint32_t l,
                          uint32_t r, uint32_t loc)
{
    return node_binary_new(c, op, t, l, r, loc);
}

/* a vector's lanes picked from a and b by indices (a, then b), of type rt */
static uint32_t vector_pick(Context *c, AstQualifiedType rt, uint32_t a,
                            uint32_t b, common::VspanRange<const int> indices,
                            uint32_t loc)
{
    IdList list;
    id_list_init(c, &list);
    id_list_append(&list, a);
    id_list_append(&list, b);
    for (auto indice : indices)
        id_list_append(
            &list,
            node_integer_new(c, indice, type_basic(AstTypeKind::Int), loc));
    return builtin_node_new(c, BuiltinId::Shufflevector, rt, loc, &list);
}

static uint32_t vector_widen_half_build(Context *c, AstQualifiedType rt,
                                        uint32_t node, uint32_t loc)
{
    const struct Node *x = node_at(c, node);

    if (!target_is_x86_64(c) || x->op != AstNodeKind::Builtin ||
        x->builtin_id() != BuiltinId::Shufflevector || x->c < 2)
        return 0;
    uint32_t first = c->lists[x->b];
    uint32_t second = c->lists[x->b + 1];
    uint32_t lanes = x->c - 2;
    AstQualifiedType from = ast_type_unqualified(node_at(c, first)->ty);

    if (!type_is_vector(c, from) || !type_is_vector(c, rt) ||
        type_size(c, from) != 16 || type_size(c, rt) != 16 ||
        expression_has_side_effects(c, second))
        return 0;
    AstQualifiedType narrow = type_at(c, from)->base;
    AstQualifiedType wide = type_at(c, rt)->base;
    auto width = static_cast<uint32_t>(type_size(c, narrow));

    if (!type_is_integer(c, narrow) || !type_is_integer(c, wide) ||
        type_size(c, wide) != 2 * width || lanes * width != 8 || width > 4)
        return 0;
    for (uint32_t i = 0; i < lanes; i++) {
        I128 index = 0;

        if (!constant_integer(c, c->lists[x->b + 2 + i], &index) ||
            index != static_cast<I128>(i))
            return 0;
    }
    bool zero = !type_is_signed(c, narrow);
    uint32_t pre = 0;
    uint32_t held = vector_hold(c, first, from, &pre, loc);
    uint32_t other = node_rvalue(c, held);

    if (zero)
        other = vector_op(c, lex::LexTokenCaret, from, node_rvalue(c, held),
                          node_rvalue(c, held), loc);
    std::array<int, 16> picked;

    for (uint32_t i = 0; i < lanes; i++) {
        picked[2 * i] = static_cast<int>(i);
        picked[2 * i + 1] = static_cast<int>(i);
        if (zero)
            picked[2 * i + 1] = static_cast<int>(2 * lanes + i);
    }
    uint32_t mixed = vector_pick(c, from, node_rvalue(c, held), other,
                                 common::vspan(picked.data(), 2 * lanes), loc);
    if (!zero) { /* each wide lane holds its narrow one twice: shift one out */
        AstQualifiedType shorts = type_basic(AstTypeKind::Short);

        if (width == 2)
            shorts = type_basic(AstTypeKind::Int);
        if (width == 4)
            shorts = type_basic(AstTypeKind::LongLong);
        AstQualifiedType work = type_vector(c, shorts, 16);

        mixed = vector_op(c, lex::LexTokenGreaterGreater, work,
                          cast_insert(c, mixed, work, AstCastKind::Nop),
                          node_integer_new(c, 8 * width, shorts, loc), loc);
    }
    return lowering_sequence(c, pre,
                             cast_insert(c, mixed, rt, AstCastKind::Nop));
}

/* __builtin_elementwise_min, _max, _add_sat and _sub_sat of two scalars of
 * one integer type (clang takes them as it takes vectors): the operands held
 * once, the result by comparisons and conditionals, in the operands' type.
 * what: 0 min, 1 max, 2 add_sat, 3 sub_sat. */
static uint32_t scalar_elementwise(Context *c, int what, uint32_t a, uint32_t b,
                                   uint32_t loc)
{
    AstQualifiedType et = ast_type_unqualified(node_at(c, a)->ty);
    int bits = static_cast<int>(type_size(c, et)) * 8;
    uint32_t pre = 0;
    uint32_t x = vector_hold(c, a, et, &pre, loc);
    uint32_t y = vector_hold(c, b, et, &pre, loc);
    uint32_t result = 0;
    if (what < 2) {
        uint32_t cmp =
            binary_build(c, what ? lex::LexTokenGreater : lex::LexTokenLess,
                         node_rvalue(c, x), node_rvalue(c, y), loc);
        result = conditional_build(c, cmp, node_rvalue(c, x), node_rvalue(c, y),
                                   loc);
        result = cast_insert(c, result, et, AstCastKind::Integer);
        return lowering_sequence(c, pre, result);
    }
    bool sub = what == 3;
    uint32_t sum = cast_insert(
        c,
        binary_build(c, sub ? lex::LexTokenMinus : lex::LexTokenPlus,
                     node_rvalue(c, x), node_rvalue(c, y), loc),
        et, AstCastKind::Integer);
    uint32_t held = vector_hold(c, sum, et, &pre, loc);
    if (!type_is_signed(c, et)) {
        I128 top = (static_cast<I128>(1) << bits) - 1;
        uint32_t wrapped = 0;
        if (sub) {
            wrapped = binary_build(c, lex::LexTokenLess, node_rvalue(c, x),
                                   node_rvalue(c, y), loc);
            top = 0;
        } else {
            wrapped = binary_build(c, lex::LexTokenLess, node_rvalue(c, held),
                                   node_rvalue(c, x), loc);
        }
        result =
            conditional_build(c, wrapped, node_integer_new(c, top, et, loc),
                              node_rvalue(c, held), loc);
    } else {
        I128 top = (static_cast<I128>(1) << (bits - 1)) - 1;
        uint32_t zero = node_integer_new(c, 0, et, loc);
        /* overflow: add ((x ^ r) & (y ^ r)) < 0, sub ((x ^ y) & (x ^ r)) < 0 */
        uint32_t left =
            binary_build(c, lex::LexTokenCaret, node_rvalue(c, x),
                         sub ? node_rvalue(c, y) : node_rvalue(c, held), loc);
        uint32_t right = binary_build(
            c, lex::LexTokenCaret, sub ? node_rvalue(c, x) : node_rvalue(c, y),
            node_rvalue(c, held), loc);
        uint32_t overflow = binary_build(
            c, lex::LexTokenLess,
            binary_build(c, lex::LexTokenAmpersand, left, right, loc), zero,
            loc);
        uint32_t negative =
            binary_build(c, lex::LexTokenLess, node_rvalue(c, x), zero, loc);
        uint32_t clamp = conditional_build(
            c, negative, node_integer_new(c, -top - 1, et, loc),
            node_integer_new(c, top, et, loc), loc);
        result =
            conditional_build(c, overflow, clamp, node_rvalue(c, held), loc);
    }
    return lowering_sequence(c, pre,
                             cast_insert(c, result, et, AstCastKind::Integer));
}

/* __builtin_elementwise_add_sat and _sub_sat of two vectors of one integer
 * type: the result clamped to the element's range, by vector operations
 * only.  Unsigned: a + b | (r < a), a - b & (a >= b); signed: the lanes
 * whose sign overflowed take INT_MAX or INT_MIN by a's sign. */
uint32_t vector_saturate(Context *c, bool sub, uint32_t a, uint32_t b,
                         uint32_t loc)
{
    {
        /* scalars of one integer type: in their own type, unpromoted */
        uint32_t da = conversion_decay(c, a), db = conversion_decay(c, b);
        AstQualifiedType st = ast_type_unqualified(node_at(c, da)->ty);
        if (!type_is_vector(c, st) && type_is_integer(c, st) &&
            type_is_compatible(c, st,
                               ast_type_unqualified(node_at(c, db)->ty))) {
            int what = sub ? 3 : 2;
            return scalar_elementwise(c, what, da, db, loc);
        }
    }
    a = node_rvalue(c, a), b = node_rvalue(c, b);
    AstQualifiedType vt = ast_type_unqualified(node_at(c, a)->ty);
    if (!type_is_vector(c, vt) ||
        !type_is_compatible(c, vt, ast_type_unqualified(node_at(c, b)->ty)) ||
        !type_is_integer(c, type_at(c, vt)->base)) {
        report_error(c, loc,
                     "arguments to '__builtin_elementwise_%s_sat' must be "
                     "vectors of one integer type",
                     sub ? "sub" : "add");
        return node_error_new(c, loc);
    }
    AstQualifiedType et = type_at(c, vt)->base;
    int bits = static_cast<int>(type_size(c, et)) * 8;
    const char *wasm = " add_sat_";
    if (sub)
        wasm = " sub_sat_";
    const std::array<uint32_t, 2> operands = {a, b};
    if (const uint32_t made = vector_wasm_operator(c, wasm, operands.data(),
                                                   operands.size(), vt, loc))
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
    if (const uint32_t made = vector_x86_operator(c, x86, a, b, vt, loc))
        return made;
    uint32_t pre = 0;
    uint32_t x = vector_hold(c, a, vt, &pre, loc);
    uint32_t y = vector_hold(c, b, vt, &pre, loc);
    uint32_t xr = node_rvalue(c, x), yr = node_rvalue(c, y);
    uint32_t r = vector_op(c, sub ? lex::LexTokenMinus : lex::LexTokenPlus, vt,
                           xr, yr, loc);
    AstQualifiedType mask_type = type_vector_mask(c, vt);
    uint32_t result = 0;
    if (!type_is_signed(c, et)) {
        uint32_t held = vector_hold(c, r, vt, &pre, loc);
        uint32_t m =
            sub ? vector_op(c, lex::LexTokenGreaterEqual, mask_type,
                            node_rvalue(c, x), node_rvalue(c, y), loc)
                : vector_op(c, lex::LexTokenLess, mask_type,
                            node_rvalue(c, held), node_rvalue(c, x), loc);
        m = cast_insert(c, m, vt, AstCastKind::Nop);
        result = vector_op(c, sub ? lex::LexTokenAmpersand : lex::LexTokenPipe,
                           vt, node_rvalue(c, held), m, loc);
    } else {
        uint32_t held = vector_hold(c, r, vt, &pre, loc);
        uint32_t rr = node_rvalue(c, held);
        uint32_t ovf = sub ? vector_op(c, lex::LexTokenAmpersand, vt,
                                       vector_op(c, lex::LexTokenCaret, vt,
                                                 node_rvalue(c, x),
                                                 node_rvalue(c, y), loc),
                                       vector_op(c, lex::LexTokenCaret, vt,
                                                 node_rvalue(c, x), rr, loc),
                                       loc)
                           : vector_op(c, lex::LexTokenAmpersand, vt,
                                       vector_op(c, lex::LexTokenCaret, vt,
                                                 node_rvalue(c, x), rr, loc),
                                       vector_op(c, lex::LexTokenCaret, vt,
                                                 node_rvalue(c, y),
                                                 node_rvalue(c, held), loc),
                                       loc);
        ovf = vector_op(c, lex::LexTokenGreaterGreater, vt, ovf,
                        node_integer_new(c, bits - 1, et, loc), loc);
        I128 top = (static_cast<I128>(1) << (bits - 1)) - 1;
        uint32_t sat = vector_op(
            c, lex::LexTokenCaret, vt,
            vector_op(c, lex::LexTokenGreaterGreater, vt, node_rvalue(c, x),
                      node_integer_new(c, bits - 1, et, loc), loc),
            node_integer_new(c, top, et, loc), loc);
        uint32_t diff = vector_op(c, lex::LexTokenAmpersand, vt,
                                  vector_op(c, lex::LexTokenCaret, vt,
                                            node_rvalue(c, held), sat, loc),
                                  ovf, loc);
        result = vector_op(c, lex::LexTokenCaret, vt, node_rvalue(c, held),
                           diff, loc);
    }
    return lowering_sequence(c, pre, result);
}

static bool x86_constant(Context *c, uint32_t n, const char *name, uint32_t loc,
                         I128 *v)
{
    if (expression_has_side_effects(c, n) || !constant_integer(c, n, v)) {
        report_error(c, loc, "argument to '%s' must be a constant integer",
                     name);
        return false;
    }
    return true;
}

/* the SSE2 builtins that are shuffles, shifts and conversions: ordinary
 * vector operations (a shuffle, a shift by a splat, a converted vector), so
 * that code generation picks the instructions; true when name is one */
bool builtin_x86_sse2_build(Context *c, const char *name, IdList *args,
                            AstQualifiedType rt, uint32_t loc, uint32_t *out)
{
    AstQualifiedType bytes = type_vector(c, type_basic(AstTypeKind::Char), 16);
    AstQualifiedType it = type_basic(AstTypeKind::Int);
    I128 imm = 0;
    std::array<int, 16> idx;
    if (!strcmp(name, "emms")) {
        *out = cast_insert(c, node_integer_new(c, 0, it, loc),
                           type_basic(AstTypeKind::Void), AstCastKind::Void);
        return true;
    }
    if (!strcmp(name, "minps") || !strcmp(name, "maxps")) {
        /* a < b (a > b) ? a : b per lane, as the instruction (b when either is
           a NaN): a vector compare's mask selects a's bits, b ^ ((a ^ b) & m) */
        if (args->size() != 2) {
            *out = node_error_new(c, loc);
            return true;
        }
        AstQualifiedType ft =
            type_vector(c, type_basic(AstTypeKind::Float), 16);
        AstQualifiedType wt = type_vector(c, it, 16);
        uint32_t pre = 0;
        uint32_t a = vector_hold(
            c, cast_insert(c, node_rvalue(c, (*args)[0]), ft, AstCastKind::Nop),
            ft, &pre, loc);
        uint32_t b = vector_hold(
            c, cast_insert(c, node_rvalue(c, (*args)[1]), ft, AstCastKind::Nop),
            ft, &pre, loc);
        int op = lex::LexTokenLess;
        if (name[1] == 'a')
            op = lex::LexTokenGreater;
        uint32_t mask =
            node_binary_new(c, op, type_vector_mask(c, ft), node_rvalue(c, a),
                            node_rvalue(c, b), loc);
        mask = cast_insert(c, mask, wt, AstCastKind::Nop);
        uint32_t ai = cast_insert(c, node_rvalue(c, a), wt, AstCastKind::Nop);
        uint32_t bi = cast_insert(c, node_rvalue(c, b), wt, AstCastKind::Nop);
        uint32_t diff = vector_op(c, lex::LexTokenCaret, wt, ai, bi, loc);
        diff = vector_op(c, lex::LexTokenAmpersand, wt, diff, mask, loc);
        uint32_t result = vector_op(
            c, lex::LexTokenCaret, wt,
            cast_insert(c, node_rvalue(c, b), wt, AstCastKind::Nop), diff, loc);
        *out = lowering_sequence(c, pre,
                                 cast_insert(c, result, rt, AstCastKind::Nop));
        return true;
    }
    if (!strcmp(name, "undef128")) {
        /* any value: a fresh automatic variable's */
        uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, rt, loc);
        c->syms[sym].sc = AstStorageClass::Auto;
        uint32_t var = node_new(c, AstNodeKind::Variable, rt, loc);
        node_at(c, var)->a = sym;
        node_at(c, var)->flags = AstNodeFlagLvalue;
        *out = node_rvalue(c, var);
        return true;
    }
    if (!strcmp(name, "pshufd") || !strcmp(name, "pshuflw") ||
        !strcmp(name, "pshufhw")) {
        if (args->size() != 2 ||
            !x86_constant(c, (*args)[1], name, loc, &imm)) {
            *out = node_error_new(c, loc);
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
        uint32_t v = vector_hold(c, (*args)[0], rt, &pre, loc);
        *out = lowering_sequence(
            c, pre,
            vector_pick(c, rt, node_rvalue(c, v), node_rvalue(c, v),
                        common::vspan(idx.data(), n), loc));
        return true;
    }
    if (!strcmp(name, "pslldqi128_byteshift") ||
        !strcmp(name, "psrldqi128_byteshift")) {
        if (args->size() != 2 ||
            !x86_constant(c, (*args)[1], name, loc, &imm)) {
            *out = node_error_new(c, loc);
            return true;
        }
        bool left = name[2] == 'l';
        long n = imm < 0 || imm > 16 ? 16 : static_cast<long>(imm);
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
        uint32_t v = vector_hold(
            c,
            cast_insert(c, node_rvalue(c, (*args)[0]), bytes, AstCastKind::Nop),
            bytes, &pre, loc);
        uint32_t zero = vector_op(c, lex::LexTokenCaret, bytes,
                                  node_rvalue(c, v), node_rvalue(c, v), loc);
        uint32_t shifted =
            vector_pick(c, bytes, zero, node_rvalue(c, v),
                        common::vspan(idx.data(), idx.size()), loc);
        *out = lowering_sequence(c, pre,
                                 cast_insert(c, shifted, rt, AstCastKind::Nop));
        return true;
    }
    if (!strcmp(name, "cvttps2dq")) {
        IdList one;
        id_list_init(c, &one);
        id_list_append(&one, (*args)[0]);
        *out = builtin_node_new(c, BuiltinId::Convertvector, rt, loc, &one);
        return true;
    }
    if (!strcmp(name, "cvttpd2dq")) {
        AstQualifiedType pair = type_vector(c, it, 8);
        IdList one;
        id_list_init(c, &one);
        id_list_append(&one, (*args)[0]);
        uint32_t pre = 0;
        uint32_t narrowed = vector_hold(
            c, builtin_node_new(c, BuiltinId::Convertvector, pair, loc, &one),
            pair, &pre, loc);
        for (int i = 0; i < 4; i++)
            idx[static_cast<size_t>(i)] = i;
        uint32_t zero =
            vector_op(c, lex::LexTokenCaret, pair, node_rvalue(c, narrowed),
                      node_rvalue(c, narrowed), loc);
        *out =
            lowering_sequence(c, pre,
                              vector_pick(c, rt, node_rvalue(c, narrowed), zero,
                                          common::vspan(idx.data(), 4), loc));
        return true;
    }
    if (!strncmp(name, "vec_ext_v", 9) || !strncmp(name, "vec_set_v", 9)) {
        bool set = name[4] == 's';
        uint32_t index = (*args)[set ? 2 : 1];
        AstQualifiedType vt = ast_type_unqualified(node_at(c, (*args)[0])->ty);
        AstQualifiedType et = type_at(c, vt)->base;
        /* clang takes the lane modulo the lanes' number */
        if (args->size() != (set ? 3u : 2u) ||
            !x86_constant(c, index, name, loc, &imm)) {
            *out = node_error_new(c, loc);
            return true;
        }
        imm &= 16 / type_size(c, et) - 1;
        uint32_t pre = 0;
        uint32_t v = vector_hold(c, (*args)[0], vt, &pre, loc);
        if (!set) {
            *out = lowering_sequence(
                c, pre,
                node_rvalue(c, builtin_vector_lane(
                                   c, v, et, static_cast<unsigned>(imm), loc)));
            return true;
        }
        uint32_t store = node_new_operands(
            c, AstNodeKind::Assign, et, loc,
            builtin_vector_lane(c, v, et, static_cast<unsigned>(imm), loc),
            (*args)[1]);
        *out = lowering_sequence(
            c, pre, lowering_sequence(c, store, node_rvalue(c, v)));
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
            *out = node_error_new(c, loc);
            return true;
        }
        bool left = name[2] == 'l', arithmetic = name[3] == 'a';
        AstQualifiedType vt = ast_type_unqualified(node_at(c, (*args)[0])->ty);
        AstQualifiedType et = type_at(c, vt)->base;
        AstQualifiedType work = vt;
        if (!arithmetic)
            work = type_vector(c, type_unsigned(c, et), 16);
        AstQualifiedType wet = type_at(c, work)->base;
        int bits = static_cast<int>(type_size(c, et)) * 8;
        int op = left ? lex::LexTokenLessLess : lex::LexTokenGreaterGreater;
        uint32_t pre = 0;
        uint32_t v = vector_hold(
            c,
            cast_insert(c, node_rvalue(c, (*args)[0]), work, AstCastKind::Nop),
            work, &pre, loc);
        uint32_t count = conversion_apply(c, node_rvalue(c, (*args)[1]),
                                          type_basic(AstTypeKind::UnsignedInt));
        uint32_t held = vector_hold(
            c, count, type_basic(AstTypeKind::UnsignedInt), &pre, loc);
        uint32_t cnt = node_rvalue(c, held);
        AstQualifiedType ut = type_basic(AstTypeKind::UnsignedInt);
        uint32_t valid =
            node_binary_new(c, lex::LexTokenLess, it, cnt,
                            node_integer_new(c, bits, ut, loc), loc);
        /* all ones where the count is below the width, else 0; without a branch, so that a
           count that is constant after inlining folds away (the shift takes an immediate) */
        uint32_t mask = node_binary_new(c, lex::LexTokenMinus, ut,
                                        node_integer_new(c, 0, ut, loc),
                                        conversion_apply(c, valid, ut), loc);
        uint32_t result = 0;
        if (arithmetic) {
            /* the count clamped to bits - 1 */
            uint32_t apart =
                node_binary_new(c, lex::LexTokenCaret, ut, node_rvalue(c, held),
                                node_integer_new(c, bits - 1, ut, loc), loc);
            uint32_t clamped =
                node_binary_new(c, lex::LexTokenCaret, ut,
                                node_binary_new(c, lex::LexTokenAmpersand, ut,
                                                apart, mask, loc),
                                node_integer_new(c, bits - 1, ut, loc), loc);
            result = vector_op(c, op, work, node_rvalue(c, v),
                               conversion_apply(c, clamped, wet), loc);
        } else {
            uint32_t low = node_binary_new(
                c, lex::LexTokenAmpersand, ut, node_rvalue(c, held),
                node_integer_new(c, bits - 1, ut, loc), loc);
            uint32_t moved = vector_op(c, op, work, node_rvalue(c, v),
                                       conversion_apply(c, low, wet), loc);
            uint32_t keep =
                conversion_apply(c, conversion_apply(c, mask, it), wet);
            result =
                vector_op(c, lex::LexTokenAmpersand, work, moved, keep, loc);
        }
        *out = lowering_sequence(c, pre,
                                 cast_insert(c, result, rt, AstCastKind::Nop));
        return true;
    }
    return false;
}

} // namespace cc

} // extern "C++"
