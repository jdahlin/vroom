/* vcc front end: expression semantic actions (operators, members) and primary and postfix parsing */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/attributes.h"
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- expressions: operators ---------------- */

/* clang -pedantic: arithmetic on void * (GNU: element size 1) */
static inline void pointer_void_arithmetic_check(Context *c,
                                                 AstQualifiedType pt,
                                                 uint32_t loc, bool two)
{

    if (type_kind(c, type_at(c, pt)->base) == AstTypeKind::SveBuiltin)
        [[unlikely]] {
        report_error(c, loc, "arithmetic on a pointer to sizeless type '%s'",
                     tyname(c, type_at(c, pt)->base));
        return;
    }
    if (type_kind(c, type_at(c, pt)->base) == AstTypeKind::Void) [[unlikely]]
        report_extension(
            c, "gnu-pointer-arith", loc,
            two ? "arithmetic on pointers to void is a GNU extension"
                : "arithmetic on a pointer to void is a GNU extension");
}

/* clang (GCC vector splat): the scalar s may become the element type et without truncation */
static bool vector_scalar_is_ok(Context *c, uint32_t s, AstQualifiedType et)
{
    AstQualifiedType st = ast_type_unqualified(node_at(c, s)->ty);
    if (type_kind(c, et) == AstTypeKind::Bool)
        return type_is_integer(c, st);
    Value v{};

    /* (the type before the integer promotion: short, char) */
    if (node_at(c, s)->op == AstNodeKind::Cast &&
        node_at(c, s)->cast_kind() == AstCastKind::Integer && !c->span[s].e &&
        type_is_integer(c, node_at(c, node_at(c, s)->a)->ty))
        st = ast_type_unqualified(node_at(c, node_at(c, s)->a)->ty);
    if (type_kind(c, st) == AstTypeKind::Enum)
        st = type_at(c, st)->base;
    memset(&v, 0, sizeof v);
    bool k = constant_eval(c, s, &v) &&
             (v.kind == ValueKind::Integer || v.kind == ValueKind::Float);
    if (type_is_integer(c, et)) {
        unsigned b = static_cast<unsigned>(type_size(c, et)) * 8;

        if (type_is_float(c, st))
            return false;
        if (k && v.kind == ValueKind::Integer) {
            if (b >= 128)
                return true; /* (clang: whatever the signedness) */
            if (type_is_signed(c, et))
                return v.i >= -(static_cast<I128>(1) << (b - 1)) &&
                       v.i < (static_cast<I128>(1) << (b - 1));
            /* (clang: -18 into unsigned lanes) */
            return v.i >= -(static_cast<I128>(1) << (b - 1)) &&
                   v.i < (static_cast<I128>(1) << b);
        }
        /* Signed-to-unsigned at the same width preserves every source bit.
		 * The reverse conversion can lose the unsigned scalar's top bit. */
        return type_size(c, st) < type_size(c, et) ||
               (type_size(c, st) == type_size(c, et) &&
                (!type_is_signed(c, et) || type_is_signed(c, st)));
    }
    if (k && v.kind == ValueKind::Integer) {
        if (type_size(c, et) == 4) {
            return static_cast<I128>(static_cast<float>(v.i)) == v.i;
        }
        return static_cast<I128>(static_cast<double>(v.i)) == v.i;
    }
    if (k && v.kind == ValueKind::Float && !v.ld)
        return type_size(c, et) != 4 ||
               static_cast<double>(static_cast<float>(v.f)) == v.f;
    if (type_is_float(c, st))
        return type_size(c, st) <= type_size(c, et);
    return type_size(c, st) * 8 <= (type_size(c, et) == 4 ? 24u : 53u);
}

/* the scalar operand s of a GNU vector operation (vt) at the operator loc: false after the error */
static bool vector_scalar_check(Context *c, uint32_t s, AstQualifiedType vt,
                                uint32_t loc)
{
    if ((type_at(c, vt)->ext && !type_is_bool_vector(c, vt)) ||
        !type_is_arithmetic(c, node_at(c, s)->ty) ||
        vector_scalar_is_ok(c, s, type_at(c, vt)->base))
        return true;
    report_error(c, loc,
                 "cannot convert between scalar type '%s' and vector type "
                 "'%s' as implicit conversion would cause truncation",
                 tyname(c, ast_type_unqualified(node_at(c, s)->ty)),
                 tyname(c, vt));
    return false;
}

/* ext_vector_type swizzles: v.x, v.xyz, v.s01, v.hi/.lo/.even/.odd (clang's OpenCL components) */
static int swizzle_index(char ch, int set)
{
    static std::array<const char *const, 2> sets = {"xyzw", "rgba"};
    const char *q = strchr(sets[static_cast<size_t>(set)], ch);

    if (ch && q) {
        return static_cast<int>(q - sets[static_cast<size_t>(set)]);
    }
    return -1;
}

static void swizzle_range_error(Context *c, uint32_t loc, AstQualifiedType vt)
{
    diag::Span r = {
        .b = loc,
        .e = pp::token_end_find(
            c->p,
            c->previous.loc)}; /* (loc: the '.', the name just consumed) */

    report(c, "error", loc, common::vspan(&r, 1), {},
           "vector component access exceeds type '%s'", tyname(c, vt));
}

static uint32_t vector_swizzle_build(Context *c, uint32_t n, uint32_t id,
                                     uint32_t loc)
{
    AstQualifiedType vt = ast_type_unqualified(node_at(c, n)->ty),
                     et = type_at(c, vt)->base;
    int ne = type_at(c, vt)->ext;
    int k = 0;
    std::array<int, 16> ix;
    const char *s = identifier_string(id);
    int len = identifier_length(id);

    if (type_is_bool_vector(c, vt)) {
        report_error(c, loc, "illegal vector component name '%.*s'", len, s);
        return node_integer_new(c, 0, et, loc);
    }

    if (len == 2 && !memcmp(s, "hi", 2)) {
        for (int i = 0; i < (ne + 1) / 2; i++) {
            if ((ne + 1) / 2 + i < ne) {
                ix[static_cast<size_t>(k++)] = (ne + 1) / 2 + i;
            } else {
                ix[static_cast<size_t>(k++)] = -1;
            }
        }
    } else if (len == 2 && !memcmp(s, "lo", 2)) {
        for (int i = 0; i < (ne + 1) / 2; i++)
            ix[static_cast<size_t>(k++)] = i;
    } else if ((len == 4 && !memcmp(s, "even", 4)) ||
               (len == 3 && !memcmp(s, "odd", 3))) {
        for (int i = len == 3; i < ne && k < 16; i += 2)
            ix[static_cast<size_t>(k++)] = i;
    } else if ((s[0] == 's' || s[0] == 'S') && len > 1) {
        for (int i = 1; i < len && k < 16; i++) {
            int d = common::hex_digit_value(s[i]);
            if (d < 0)
                d = 99;

            if (d >= ne) {
                swizzle_range_error(c, loc, vt);
                return node_integer_new(c, 0, et, loc);
            }
            ix[static_cast<size_t>(k++)] = d;
        }
    } else {
        int set = swizzle_index(s[0], 0) >= 0 ? 0 : 1;

        for (int i = 0; i < len && k < 16; i++) {
            int d = swizzle_index(s[i], set);

            if (d < 0) {
                report_error(c, loc, "illegal vector component name '%c'",
                             s[i]);
                return node_integer_new(c, 0, et, loc);
            }
            if (d >= ne) {
                swizzle_range_error(c, loc, vt);
                return node_integer_new(c, 0, et, loc);
            }
            ix[static_cast<size_t>(k++)] = d;
        }
    }
    if (k == 1) { /* one lane: v[i] (an lvalue when v is one) */

        if (ix[0] < 0)
            return node_integer_new(c, 0, et, loc);
        uint32_t b =
            node_at(c, n)->flags & AstNodeFlagLvalue
                ? cast_insert(c, address_of_build(c, n, loc),
                              type_pointer(c, ast_qualified_type(
                                                  ast_type_index(et),
                                                  ast_type_qualifiers(
                                                      node_at(c, n)->ty))),
                              AstCastKind::PointerToPointer)
                : cast_insert(c, node_rvalue(c, n), type_pointer(c, et),
                              AstCastKind::VectorAddress);
        b = node_new_operands(
            c, AstNodeKind::Index, type_at(c, node_at(c, b)->ty)->base, loc,
            node_rvalue(c, b), node_integer_new(c, ix[0], c->t_ptrdiff, loc));
        node_at(c, b)->flags = AstNodeFlagLvalue;
        node_at(c, b)->c = vt;
        return b;
    }
    { /* several: a shuffle into an ext vector of k lanes (an rvalue; vcc: not assignable) */
        uint64_t es = type_size(c, et), p = 1;
        IdList args;
        uint32_t a = node_rvalue(c, n);

        while (p < static_cast<uint64_t>(k) * es)
            p <<= 1;
        Ctype rv = *type_at(c, type_vector(c, et, static_cast<uint32_t>(p)));
        rv.ext = static_cast<uint16_t>(k);
        AstQualifiedType rt = ast_qualified_type(type_intern(c, &rv), 0);
        id_list_init(c, &args);
        id_list_append(&args, a);
        id_list_append(&args, a);
        for (uint64_t i = 0; i < p / es; i++)
            id_list_append(
                &args,
                node_integer_new(c, i < static_cast<uint64_t>(k) ? ix[i] : -1,
                                 type_basic(AstTypeKind::Int), loc));
        return builtin_node_new(c, BuiltinId::Shufflevector, rt, loc, &args);
    }
}

uint32_t binary_build(Context *c, int op, uint32_t l, uint32_t r, uint32_t loc)
{
    AstQualifiedType lt = 0, rt = 0;

    if (op == lex::LexTokenAmpersandAmpersand || op == lex::LexTokenPipePipe) {
        l = condition_scalar(c, conversion_decay(c, l), "logical operator");
        r = condition_scalar(c, conversion_decay(c, r), "logical operator");
        return node_new_operands(c,
                                 op == lex::LexTokenAmpersandAmpersand
                                     ? AstNodeKind::LogicalAnd
                                     : AstNodeKind::LogicalOr,
                                 type_basic(AstTypeKind::Int), loc, l, r);
    }
    l = node_rvalue(c, l), r = node_rvalue(c, r);
    lt = node_at(c, l)->ty, rt = node_at(c, r)->ty;
    if (type_is_complex(c, lt) || type_is_complex(c, rt))
        return complex_binary(c, op, l, r, loc);
    if (type_is_vector(c, lt) || type_is_vector(c, rt)) {
        /* lane-wise: two vectors of one size, or a vector and a scalar (each lane against it);
		 * comparisons give the signed integer vector of the same lanes (-1 / 0) */
        AstQualifiedType vt = ast_type_unqualified(type_is_vector(c, lt) ? lt
                                                                         : rt),
                         et = type_at(c, vt)->base;
        bool both = type_is_vector(c, lt) && type_is_vector(c, rt);
        bool shift =
            op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater;
        AstQualifiedType res = vt;

        if (type_is_bool_vector(c, vt) &&
            !(op == lex::LexTokenAmpersand || op == lex::LexTokenPipe ||
              op == lex::LexTokenCaret || lex::token_is_comparison(op)))
            operands_invalid_report(c, op, l, r, loc);

        if ((both && type_at(c, lt)->size != type_at(c, rt)->size) ||
            (!both &&
             !type_is_arithmetic(c, type_is_vector(c, lt) ? rt : lt)) ||
            ((op == lex::LexTokenPercent || op == lex::LexTokenAmpersand ||
              op == lex::LexTokenPipe || op == lex::LexTokenCaret || shift) &&
             !type_is_integer(c, et)))
            operands_invalid_report(c, op, l, r, loc);
        else if (!both && !shift &&
                 !vector_scalar_check(c, type_is_vector(c, lt) ? r : l, vt,
                                      loc))
            return node_binary_new(
                c, op,
                lex::token_is_comparison(op) ? type_vector_mask(c, vt) : vt, l,
                l, loc); /* (stands in; diagnosed) */
        if (both) {
            l = conversion_apply(c, l, vt);
            r = conversion_apply(c, r,
                                 both && shift ? ast_type_unqualified(rt) : vt);
        } else if (type_is_vector(c, lt)) {
            r = conversion_apply(c, r, et);
        } else {
            l = conversion_apply(c, l, et);
        }
        if (lex::token_is_comparison(op))
            res = type_vector_mask(c, vt);
        return node_binary_new(c, op, res, l, r, loc);
    }
    if (type_is_arithmetic(c, lt) && type_is_arithmetic(c, rt)) {

        if (op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater) {
            if (!type_is_integer(c, lt) || !type_is_integer(c, rt))
                operands_invalid_report(c, op, l, r, loc);
            return node_binary_new(c, op, lt, l, r, loc);
        }
        if ((op == lex::LexTokenPercent || op == lex::LexTokenAmpersand ||
             op == lex::LexTokenPipe || op == lex::LexTokenCaret) &&
            (!type_is_integer(c, lt) || !type_is_integer(c, rt)))
            operands_invalid_report(c, op, l, r, loc);
        AstQualifiedType ct = type_arithmetic_conversion(c, lt, rt);
        l = conversion_apply(c, l, ct), r = conversion_apply(c, r, ct);
        return node_binary_new(
            c, op,
            lex::token_is_comparison(op) ? type_basic(AstTypeKind::Int) : ct, l,
            r, loc);
    }
    if (op == lex::LexTokenPlus && type_is_pointer(c, rt) &&
        type_is_integer(c, lt)) {
        uint32_t t = l;

        l = r, r = t;
        lt = node_at(c, l)->ty, rt = node_at(c, r)->ty;
    }
    if ((op == lex::LexTokenPlus || op == lex::LexTokenMinus) &&
        type_is_pointer(c, lt) && type_is_integer(c, rt)) {
        pointer_void_arithmetic_check(c, lt, loc, false);
        r = conversion_apply(c, r, c->t_ptrdiff);
        return node_binary_new(c, op, lt, l, r, loc);
    }
    if (op == lex::LexTokenMinus && type_is_pointer(c, lt) &&
        type_is_pointer(c, rt)) {
        pointer_void_arithmetic_check(c, lt, loc, true);
        return node_binary_new(c, op, c->t_ptrdiff, l, r, loc);
    }
    if (lex::token_is_comparison(op) &&
        (type_is_pointer(c, lt) || type_is_pointer(c, rt))) {
        AstQualifiedType ot = type_is_pointer(c, lt) ? rt : lt;

        if (!type_is_pointer(c, ot) && !type_is_integer(c, ot) &&
            type_kind(c, ot) != AstTypeKind::Enum) { /* (p == 0.5) */
            operands_invalid_report(c, op, l, r, loc);
            return node_error_new(c, loc);
        }
        if (!type_is_pointer(c, lt))
            l = conversion_apply(c, l, rt);
        else if (!type_is_pointer(c, rt))
            r = conversion_apply(c, r, lt);
        return node_binary_new(c, op, type_basic(AstTypeKind::Int), l, r, loc);
    }
    operands_invalid_report(c, op, l, r, loc);
    return node_error_new(c, loc);
}

uint32_t assignment_build(Context *c, int op, uint32_t l, uint32_t r,
                          uint32_t loc)
{
    AstQualifiedType lt =
        ast_type_unqualified(type_unatomic(c, node_at(c, l)->ty));
    uint32_t n = 0;

    if (!node_require_lvalue(c, l, loc)) [[unlikely]]
        return node_error_new(c, loc); /* clang: the assignment is invalid */
    array_bounds_warn(c, l, false);
    r = conversion_decay(c, r);
    if ((type_at(c, node_at(c, l)->ty)->flags & AstTypeFlagAtomic) &&
        (atomic_wide_type_is_wide(c, node_at(c, l)->ty) ||
         (op && type_is_complex(c, lt))))
        return atomic_wide_assignment_build(c, l, r, op, false, loc);
    if (op && (type_is_complex(c, lt) ||
               type_is_complex(
                   c, node_at(c, r)->ty))) /* l = l op r (l evaluated twice) */
        return assignment_build(c, 0, l,
                                complex_binary(c, op, node_rvalue(c, l),
                                               node_rvalue(c, r), loc,
                                               type_is_complex(c, lt)),
                                loc);
    if (!op) {
        const Field *bf = node_bitfield(c, l);

        if (bf)
            conversion_bitfield_constant_check(c, bf, r, loc);
        r = conversion_apply_as(c, r, lt, ConversionContext::Assignment, loc);
        n = node_new_operands(c, AstNodeKind::Assign, lt, loc, l, r);
        return n;
    }
    {
        AstQualifiedType pt = node_promoted_type(c, l), rt = 0;

        r = node_rvalue(c, r);
        rt = node_at(c, r)->ty;
        if (type_is_pointer(c, lt) &&
            (op == lex::LexTokenPlus || op == lex::LexTokenMinus)) {
            pointer_void_arithmetic_check(c, lt, loc, false);
            r = conversion_apply(c, r, c->t_ptrdiff);
            pt = lt;
        } else if (type_is_vector(c, lt)) {
            if (type_is_bool_vector(c, lt) && op != lex::LexTokenAmpersand &&
                op != lex::LexTokenPipe && op != lex::LexTokenCaret)
                report_error(c, loc, "invalid operands to compound assignment");
            if (type_is_vector(c, rt)
                    ? type_at(c, lt)->size != type_at(c, rt)->size
                    : !type_is_arithmetic(c, rt))
                report_error(c, loc, "invalid operands to compound assignment");
            else if (!type_is_vector(c, rt) && op != lex::LexTokenLessLess &&
                     op != lex::LexTokenGreaterGreater)
                vector_scalar_check(c, r, ast_type_unqualified(lt), loc);
            r = conversion_apply(c, r,
                                 type_is_vector(c, rt)
                                     ? ast_type_unqualified(lt)
                                     : type_at(c, lt)->base);
            pt = ast_type_unqualified(lt);
        } else if (op == lex::LexTokenLessLess ||
                   op == lex::LexTokenGreaterGreater) {
            /* computation type is the promoted lhs */
        } else if (type_is_arithmetic(c, pt) && type_is_arithmetic(c, rt)) {
            pt = type_arithmetic_conversion(c, pt, rt);
            r = conversion_apply(c, r, pt);
        } else {
            report_error(c, loc, "invalid operands to compound assignment");
            return node_error_new(c, loc);
        }
        n = node_new_operands(c, AstNodeKind::Assign, lt, loc, l, r);
        node_at(c, n)->aux = static_cast<uint16_t>(op);
        node_at(c, n)->c = pt; /* computation type */
        return n;
    }
}

/* the type of a ?: with these (decayed) arms */
uint32_t conditional_build(Context *c, uint32_t cond, uint32_t a, uint32_t b,
                           uint32_t loc)
{
    uint32_t ra = 0, rb = 0, n = 0;
    AstQualifiedType at = 0, bt = 0, t = 0;

    if (a) {
        ra = node_rvalue(c, a);
    } else {
        ra = node_rvalue(c, cond);
    }
    rb = node_rvalue(c, b);
    at = node_at(c, ra)->ty, bt = node_at(c, rb)->ty;
    if (type_is_bool_vector(c, node_at(c, cond)->ty)) {
        AstQualifiedType vt = node_at(c, cond)->ty;
        if ((!type_is_bool_vector(c, at) && !type_is_bool_vector(c, bt)) ||
            (type_is_vector(c, at) && !type_is_compatible(c, at, vt)) ||
            (type_is_vector(c, bt) && !type_is_compatible(c, bt, vt))) {
            report_error(c, loc,
                         "incompatible vector condition and result types");
            return node_error_new(c, loc);
        }
        uint32_t pre = 0;
        cond = lowering_once(c, node_rvalue(c, cond), &pre);
        uint32_t neg = node_new(c, AstNodeKind::Unary, vt, loc);
        node_at(c, neg)->aux = lex::LexTokenTilde, node_at(c, neg)->a = cond;
        uint32_t result =
            binary_build(c, lex::LexTokenPipe,
                         binary_build(c, lex::LexTokenAmpersand, cond,
                                      conversion_apply(c, ra, vt), loc),
                         binary_build(c, lex::LexTokenAmpersand, neg,
                                      conversion_apply(c, rb, vt), loc),
                         loc);
        return lowering_sequence(c, pre, result);
    }
    if ((type_is_complex(c, at) || type_is_complex(c, bt)) &&
        (type_is_arithmetic(c, at) || type_is_complex(c, at)) &&
        (type_is_arithmetic(c, bt) || type_is_complex(c, bt))) {
        t = type_complex(
            c, type_arithmetic_conversion(
                   c, type_is_complex(c, at) ? complex_element_type(c, at) : at,
                   type_is_complex(c, bt) ? complex_element_type(c, bt) : bt));
        ra = conversion_apply(c, ra, t), rb = conversion_apply(c, rb, t);
    } else if (type_is_arithmetic(c, at) && type_is_arithmetic(c, bt)) {
        t = type_arithmetic_conversion(c, at, bt);
        ra = conversion_apply(c, ra, t), rb = conversion_apply(c, rb, t);
    } else if (type_is_void(c, at) || type_is_void(c, bt)) {
        t = type_basic(AstTypeKind::Void);
    } else if (type_is_pointer(c, at) && type_is_pointer(c, bt)) {
        AstQualifiedType pa = type_at(c, at)->base, pb = type_at(c, bt)->base;
        int q = ast_type_qualifiers(pa) | ast_type_qualifiers(pb);

        if (expression_is_null_pointer_constant(c, rb) &&
            !expression_is_null_pointer_constant(c, ra))
            t = at;
        else if (expression_is_null_pointer_constant(c, ra) &&
                 !expression_is_null_pointer_constant(c, rb))
            t = bt;
        else if (!type_is_void(c, pa) && !type_is_void(c, pb) &&
                 type_is_compatible(c, pa, pb))
            t = type_pointer(
                c, ast_qualified_type(ast_type_index(type_composite(c, pa, pb)),
                                      q));
        else
            t = type_pointer(
                c, ast_qualified_type(AstTypeKind::Void,
                                      q)); /* clang: warning, void * */
        ra = conversion_apply(c, ra, t), rb = conversion_apply(c, rb, t);
    } else if ((type_is_pointer(c, at) && type_is_integer(c, bt)) ||
               (type_is_pointer(c, bt) && type_is_integer(c, at))) {
        bool pa = type_is_pointer(c, at);

        uint32_t selected = pa ? rb : ra;
        if (!expression_is_null_pointer_constant(
                c, selected)) { /* (clang: not for a null pointer constant) */
            std::array<diag::Span, 2> r = {node_range(c, ra),
                                           node_range(c, rb)};
            std::array<char, 256> an;

            snprintf(an.data(), sizeof an, "%s", tyname(c, at));
            report_warning(
                c, diag::extension_warning_of("conditional-type-mismatch"), loc,
                r, {},
                "pointer/integer type mismatch in conditional "
                "expression ('%s' and '%s')",
                an.data(), tyname(c, bt));
        }
        if (pa) {
            t = at;
        } else {
            t = bt;
        }
        if (pa)
            rb = conversion_apply(c, rb, t);
        else
            ra = conversion_apply(c, ra, t);
    } else if ((type_is_record(c, at) || type_is_vector(c, at) ||
                type_kind(c, at) == AstTypeKind::SveBuiltin) &&
               type_is_compatible(c, at, bt)) {
        t = ast_type_unqualified(at);
    } else {
        report_error(c, loc,
                     "incompatible operand types in conditional expression");
        return node_error_new(c, loc);
    }
    n = node_new(c, AstNodeKind::Conditional, t, loc);
    node_at(c, n)->a = conversion_decay(c, cond);
    node_at(c, n)->b = a ? ra : 0;
    node_at(c, n)->c = rb;
    if (!a)
        node_at(c, n)->a =
            ra; /* GNU ?: evaluates the condition once, as the value */
    return n;
}

/* ---------------- expressions: members ---------------- */

int member_find(Context *c, uint32_t ti, uint32_t name, uint32_t *path,
                int depth)
{
    const Tag *r = &c->types.tags[ti];

    if (depth >= CC_MEMBER_FIND_DEPTH_MAX)
        return -1;
    for (uint32_t i = 0; i < r->nfield; i++) {
        const Field *f = &r->f[i];

        if (f->name == name) {
            path[depth] = i;
            return depth + 1;
        }
        if (!f->name && !f->bitfield && type_is_record(c, f->ty)) {
            int d =
                member_find(c, type_at(c, f->ty)->aux, name, path, depth + 1);

            if (d > 0) {
                path[depth] = i;
                return d;
            }
        }
    }
    return -1;
}

static VNOINLINE uint32_t member_build_slow(Context *c, uint32_t base,
                                            uint32_t name, uint32_t loc)
{
    AstQualifiedType bt = node_at(c, base)->ty;
    std::array<uint32_t, CC_MEMBER_FIND_DEPTH_MAX> path;

    if (!type_is_record(c, bt)) {
        std::array<diag::Span, 2> r = {
            node_range(c, base),
            {.b = loc, .e = pp::token_end_find(c->p, c->previous.loc)}};

        report(c, "error", loc, r, {},
               "member reference base type '%s' is not a structure or union",
               tyname(c, bt));
        return node_error_new(c, loc);
    }
    uint32_t ti = type_at(c, bt)->aux;
    if (!(c->types.tags[ti].flags & AstRecordFlagComplete)) {
        if (node_at(c, base)->op == AstNodeKind::Variable &&
            (c->syms[node_at(c, base)->a].flags & AstSymbolFlagInvalid))
            return node_error_new(c, loc); /* (already reported) */
        {
            diag::Span r = node_range(c, base);

            report(c, "error", loc, common::vspan(&r, 1), {},
                   "incomplete definition of type '%s'", tyname(c, bt));
        }
        report_forward_note(c, bt);
        return node_error_new(c, loc);
    }
    int d = member_find(c, ti, name, path.data(), 0);
    if (d < 0) {
        diag::Span r = node_range(c, base);

        report(c, "error", c->previous.loc, common::vspan(&r, 1), {},
               "no member named '%.*s' in '%s'", identifier_length(name),
               identifier_string(name), tyname(c, bt));
        return node_error_new(c, loc);
    }
    for (int i = 0; i < d; i++) {
        const Field *f = &c->types.tags[ti].f[path[static_cast<size_t>(i)]];
        uint32_t m =
            node_new(c, AstNodeKind::Member,
                     type_qualify(c, f->ty, ast_type_qualifiers(bt)), loc);

        if (f->invalid) [[unlikely]]
            return node_error_new(c, loc);

        node_at(c, m)->a = base;
        node_at(c, m)->b = ti;
        node_at(c, m)->c = path[static_cast<size_t>(i)];
        node_at(c, m)->flags =
            static_cast<uint8_t>((node_at(c, base)->flags & AstNodeFlagLvalue) |
                                 (f->bitfield ? AstNodeFlagBitfield : 0));
        base = m;
        bt = node_at(c, m)->ty;
        if (f->depr && i == d - 1) [[unlikely]]
            deprecated_use_report(c, c->previous.loc, f->name,
                                  &c->attr[f->depr], f->loc);
        if (type_is_record(c, bt))
            ti = type_at(c, bt)->aux;
    }
    return base;
}

/* base.name: a direct member found before any anonymous one is the common case */
uint32_t member(Context *c, uint32_t base, uint32_t name, uint32_t loc)
{
    AstQualifiedType bt = node_at(c, base)->ty;
    const Ctype *t = type_at(c, bt);

    if ((t->kind == AstTypeKind::Struct || t->kind == AstTypeKind::Union) &&
        (c->types.tags[t->aux].flags & AstRecordFlagComplete)) [[likely]] {
        const Tag *r = &c->types.tags[t->aux];

        for (uint32_t i = 0; i < r->nfield; i++) {
            const Field *f = &r->f[i];

            if (f->name == name) {

                if (f->invalid) [[unlikely]]
                    return node_error_new(c, loc);
                if (f->depr) [[unlikely]]
                    deprecated_use_report(c, c->previous.loc, f->name,
                                          &c->attr[f->depr], f->loc);
                uint32_t m = node_new(
                    c, AstNodeKind::Member,
                    type_qualify(c, f->ty, ast_type_qualifiers(bt)), loc);

                node_at(c, m)->a = base;
                node_at(c, m)->b = t->aux;
                node_at(c, m)->c = i;
                node_at(c, m)->flags = static_cast<uint8_t>(
                    (node_at(c, base)->flags & AstNodeFlagLvalue) |
                    (f->bitfield ? AstNodeFlagBitfield : 0));
                return m;
            }
            if (!f->name && !f->bitfield && type_is_record(c, f->ty))
                break; /* the name may be in an anonymous member: full search */
        }
    }
    return member_build_slow(c, base, name, loc);
}

uint32_t dereference_build(Context *c, uint32_t p, uint32_t loc)
{

    p = node_rvalue(c, p);
    if (!type_is_pointer(c, node_at(c, p)->ty)) {
        diag::Span r = node_range(c, p);

        report(c, "error", loc, common::vspan(&r, 1), {},
               "indirection requires pointer operand ('%s' invalid)",
               tyname(c, node_at(c, p)->ty));
        return node_error_new(c, loc);
    }
    AstQualifiedType t = type_at(c, node_at(c, p)->ty)->base;
    uint32_t n = node_new(c, AstNodeKind::Dereference, t, loc);
    node_at(c, n)->a = p;
    node_at(c, n)->flags =
        type_kind(c, t) == AstTypeKind::Function ? 0 : AstNodeFlagLvalue;
    return n;
}

static void symbol_mark_address_taken(Context *c, uint32_t n)
{
    while (node_at(c, n)->op == AstNodeKind::Member)
        n = node_at(c, n)->a;
    if (node_at(c, n)->op == AstNodeKind::Variable)
        c->syms[node_at(c, n)->a].flags |= AstSymbolFlagAddressTaken;
}

uint32_t address_of_build(Context *c, uint32_t n, uint32_t loc)
{
    AstQualifiedType t = node_at(c, n)->ty;

    if (node_at(c, n)->op == AstNodeKind::Index && node_at(c, n)->aux == 1)
        report_error(c, loc, "address of vector element requested");
    if (node_bitfield(c, n))
        report_error(c, loc, "address of bit-field requested");
    if (type_is_externref(c, t))
        report_error(c, loc, "cannot take address of WebAssembly reference");
    if (!(node_at(c, n)->flags & AstNodeFlagLvalue) &&
        type_kind(c, t) != AstTypeKind::Function &&
        node_at(c, n)->op != AstNodeKind::CompoundLiteral) {
        diag::Span sp = node_range(c, n);

        report(c, "error", loc, common::vspan(&sp, 1), {},
               "cannot take the address of an rvalue of type '%s'",
               tyname(c, t));
    }
    {
        uint32_t b = n;

        while (node_at(c, b)->op == AstNodeKind::Member)
            b = node_at(c, b)->a;
        if (node_at(c, b)->op == AstNodeKind::Variable &&
            c->syms[node_at(c, b)->a].sc == AstStorageClass::Register &&
            c->syms[node_at(c, b)->a].kind == AstSymbolKind::Variable) {
            diag::Span sp = node_range(c, n);

            report(c, "error", loc, common::vspan(&sp, 1), {},
                   "address of register variable requested");
        }
    }
    symbol_mark_address_taken(c, n);
    uint32_t r = node_new(c, AstNodeKind::Address, type_pointer(c, t), loc);
    node_at(c, r)->a = n;
    return r;
}

/* ---------------- expressions: primary and postfix ---------------- */

/* a generic association that is only a builtin's name (_Generic(x, int: __builtin_bswap32, ...)(x)): clang
   accepts it when the selected one is called, the call being built then; consumed, null when it is not one */
static const Builtin *generic_builtin_name_take(Context *c)
{
    pp::Ptok *t = tok(c);

    if (t->kind != lex::LexTokenIdentifier || symbol_lookup(c, t->id))
        return {};
    int following = token_peek(c, 1)->kind;
    if (following != lex::LexTokenComma && following != lex::LexTokenRightParen)
        return {};
    const Builtin *b = builtin_lookup(t->id);
    if (b && !target_is_x86_64(c) && !strncmp(b->name, "__builtin_ia32_", 15))
        b = {};
    if (b && target_is_x86_64(c) && !strncmp(b->name, "__builtin_arm_", 14))
        b = {};
    if (b)
        next(c);
    return b;
}

static uint32_t generic_selection_parse(Context *c, uint32_t loc)
{
    uint32_t ctl = 0, chosen = 0, def = 0;
    const Builtin *chosen_builtin = {}, *def_builtin = {};
    uint32_t open = token_expect_left_paren(c);

    c->unevaluated++;
    ctl = conversion_decay(c, assignment_parse(c));
    c->unevaluated--;
    AstQualifiedType ct = ast_type_unqualified(
        node_at(c, ctl)
            ->ty); /* lvalue conversion: no qualifiers, no promotion */
    while (token_accept(c, lex::LexTokenComma)) {
        uint32_t e = 0;

        if (token_is_keyword(c, KW_default)) {
            next(c);
            token_expect(c, lex::LexTokenColon, "':'");
            def_builtin = generic_builtin_name_take(c);
            if (def_builtin) {
                e = node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
            } else {
                e = assignment_parse(c);
            }
            def = e;
        } else {
            AstQualifiedType t = type_name_parse(c);

            token_expect(c, lex::LexTokenColon, "':'");
            const Builtin *named = generic_builtin_name_take(c);
            if (named) {
                e = node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
            } else {
                e = assignment_parse(c);
            }
            if (!chosen && type_is_compatible(c, ast_type_unqualified(t), ct) &&
                ast_type_qualifiers(t) == 0) {
                chosen = e;
                chosen_builtin = named;
            }
        }
    }
    token_expect_match(c, lex::LexTokenRightParen, open);
    if (!chosen) {
        chosen = def;
        chosen_builtin = def_builtin;
    }
    if (chosen_builtin) {
        if (token_is(c, lex::LexTokenLeftParen))
            return builtin_call_build(c, chosen_builtin, loc);
        report_error(c, loc, "builtin functions must be directly called");
        return node_error_new(c, loc);
    }
    if (!chosen) {
        diag::Span r = node_range(c, ctl);

        if (!node_is_error(
                c,
                ctl)) /* (clang: nothing more for an invalid operand; the result is invalid) */
            report(c, "error", node_at(c, ctl)->loc, common::vspan(&r, 1), {},
                   "controlling expression type '%s' not compatible with any "
                   "generic association type",
                   tyname(c, ct));
        return node_error_new(c, loc);
    }
    return chosen;
}

static uint32_t function_name_build(Context *c, uint32_t loc)
{
    const Sym *f{};
    if (c->fn)
        f = &c->syms[c->fn];
    int len = 0;
    const char *s = f ? identifier_name(f->name, &len) : "";
    char *buf =
        static_cast<char *>(heap_allocate(c, static_cast<size_t>(len) + 1));
    uint32_t si = c->nstr++, n = 0;

    memcpy(buf, s, static_cast<size_t>(len));
    buf[len] = 0;
    c->strs[si] =
        VCC_LITERAL(cc::Cstr, buf, (uint32_t)len + 1, 1, lex::LexTokenString);
    n = node_new(
        c, AstNodeKind::String,
        type_array(c, ast_qualified_type(AstTypeKind::Char, AstQualifierConst),
                   static_cast<uint64_t>(len) + 1, 0),
        loc);
    node_at(c, n)->a = si;
    node_at(c, n)->flags = AstNodeFlagLvalue;
    return n;
}

static VNOINLINE VCOLD VNORETURN void primary_invalid_report(Context *c,
                                                             const pp::Ptok *t)
{
    report_fatal(c, t->loc, "expected expression");
}

/* whether what is read now is in code that the unit has in any case: not an
   operand that is not evaluated, nor a static or inline function's */
static inline bool expression_is_emitted(const Context *c)
{
    if (c->unevaluated)
        return false;
    const Sym &function = c->syms[c->fn];
    return !c->fn || (function.sc != AstStorageClass::Static &&
                      !(function.flags & AstSymbolFlagInline));
}

/* a name bound to s (already consumed) */
static inline VALWAYS_INLINE uint32_t primary_symbol_build(Context *c,
                                                           uint32_t s,
                                                           uint32_t id,
                                                           uint32_t loc)
{
    Sym *y = &c->syms[s];

    if ((y->flags & AstSymbolFlagDeprecated) &&
        !(y->flags & AstSymbolFlagOverload))
        [[unlikely]] { /* an overload set: the member a call picks */
        deprecated_use_report(c, loc, id, &c->attr[y->attrs], y->loc);
        y = &c->syms[s];
    }
    if (y->kind == AstSymbolKind::Enumerator) {
        uint32_t n = node_integer_new(c, constant_truncate(c, y->val, y->ty),
                                      y->ty, loc);

        if (node_at(c, n)->op == AstNodeKind::Number)
            node_at(c, n)->aux |= AstNumberEnumerator;
        return n;
    }
    if (y->kind == AstSymbolKind::BodyArgument) [[unlikely]] {
        /* a builtin body's parameter: a copy of the argument's node */
        uint32_t n = node_new(c, AstNodeKind::None, y->ty, loc);

        *node_at(c, n) = *node_at(c, y->body);
        return n;
    }
    if (y->kind == AstSymbolKind::Typedef) [[unlikely]]
        report_fatal(c, loc, "unexpected type name '%.*s': expected expression",
                     identifier_length(id), identifier_string(id));
    {
        uint32_t n = node_new(c, AstNodeKind::Variable, y->ty, loc);

        node_at(c, n)->a = s;
        node_at(c, n)->flags =
            y->kind == AstSymbolKind::Variable ? AstNodeFlagLvalue : 0;
        if (y->flags & AstSymbolFlagInvalid) [[unlikely]]
            node_at(c, n)->flags |= AstNodeFlagError;
        /* (clang: a function's references from its own body do not use it) */
        if ((!c->unevaluated || c->bcp) &&
            !((y->flags & AstSymbolFlagOverload) &&
              token_is(c, lex::LexTokenLeftParen)) &&
            s != c->fn)
            y->flags |= AstSymbolFlagUsed;
        if (y->flags & AstSymbolFlagUninitializedPending) [[unlikely]] {
            if (tok(c)->kind == lex::LexTokenPeriod)
                y->flags &= static_cast<uint32_t>(
                    ~cc::
                        AstSymbolFlagUninitializedPending); /* s.m: initializes it for the analysis */
            else if (tok(c)->kind != lex::LexTokenEqual) {
                y->flags &=
                    static_cast<uint32_t>(~AstSymbolFlagUninitializedPending);
                c->uv_any |=
                    4; /* read (or &) before any assignment: run the analysis */
            } else if (!uninitialized_is_assigned_deeper(c, s))
                c->uv_asg = s;
            /* cleared after the right side */ /* (an assignment in a nested branch keeps it: -Wsometimes-uninitialized) */
        }
        y->flags |= AstSymbolFlagReferenced;
        if (y->depth || expression_is_emitted(c))
            y->nref += y->nref != 0xffff;
        if (y->next && y->depth) [[unlikely]] {
            /* a block-scope extern: the global */
            Sym &global = c->syms[y->next];
            global.flags |= AstSymbolFlagReferenced;
            if (!global.depth && expression_is_emitted(c))
                global.nref += global.nref != 0xffff;
        }
        return n;
    }
}

/* keywords that start a primary expression (the current token) */
static VNOINLINE uint32_t primary_keyword_parse(Context *c, int kw,
                                                uint32_t loc)
{
    if (kw == KW___builtin_bit_cast) {
        next(c);
        return bit_cast_build(c, loc);
    }
    if (kw == KW__Generic) {
        next(c);
        return generic_selection_parse(c, loc);
    }
    if (kw == KW___builtin_va_arg) {
        static const Builtin va = {.name = "__builtin_va_arg",
                                   .id = BuiltinId::VaArg,
                                   .flags = 0,
                                   .sig = "v"};

        next(c);
        return builtin_call_build(c, &va, loc);
    }
    if (kw == KW___builtin_offsetof) {
        next(c);
        return builtin_offsetof_build(c, loc);
    }
    if (kw == KW___builtin_types_compatible_p) {
        static const Builtin tc = {.name = "",
                                   .id = BuiltinId::TypesCompatible,
                                   .flags = 1,
                                   .sig = "i"};

        next(c);
        return builtin_call_build(c, &tc, loc);
    }
    if (kw == KW_true || kw == KW_false) { /* C23: constants of type bool */
        next(c);
        return node_integer_new(c, kw == KW_true, type_basic(AstTypeKind::Bool),
                                loc);
    }
    if (kw ==
        KW_nullptr) { /* C23: a null pointer constant (nullptr_t is void * here) */
        next(c);
        return cast_insert(
            c, node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc),
            type_pointer(c, type_basic(AstTypeKind::Void)),
            AstCastKind::NullPointer);
    }
    if (kw == KW___builtin_shufflevector || kw == KW___builtin_convertvector) {
        next(c);
        return builtin_vector_build(c, kw == KW___builtin_shufflevector, loc);
    }
    if (kw == KW___builtin_choose_expr) {
        static const Builtin ch = {
            .name = "", .id = BuiltinId::ChooseExpr, .flags = 1, .sig = "i"};

        next(c);
        return builtin_call_build(c, &ch, loc);
    }
    primary_invalid_report(c, tok(c));
}

/* C99: a call to an undeclared function; for one a standard header declares (POSIX's write,
   open, ...) vcc adds where it is, as help with the #include fix-it */
static VCOLD VNOINLINE void
primary_implicit_call_report(Context *c, uint32_t id, uint32_t loc)
{
    const char *h = library_header(c, id);

    diag::report_site_pc = port::return_address();
    diag::Record *d =
        c->o->std == 89
            ? report_warning_begin(
                  c, diag::quiet_warning_of("implicit-function-declaration"),
                  loc, "implicit declaration of function '%.*s'",
                  identifier_length(id), identifier_string(id))
            : report_warning_begin(
                  c, diag::default_error_of("implicit-function-declaration"),
                  loc,
                  "call to undeclared function '%.*s'; ISO C99 and later do "
                  "not support implicit function declarations",
                  identifier_length(id), identifier_string(id));
    if (!d)
        return;
    typo_c23_word_help(c, d, id);
    if (h) {
        diag::record_help_set(pp::diagnostics(c->p), d,
                              "'%.*s' is declared in <%s>",
                              identifier_length(id), identifier_string(id), h);
        library_include_fixit(c, d, loc, h);
    }
    diag::record_emit(pp::diagnostics(c->p), d);
    if (!h)
        typo_function_note(c, id, loc);
}

/* WebAssembly's and arm64 Linux's __float128 is a long double here: __builtin_NAMEf128 is
   __builtin_NAMEl */
static uint32_t float128_builtin_name(Context *c, uint32_t id)
{
    constexpr std::string_view prefix = "__builtin_";
    constexpr std::string_view suffix = "f128";
    const std::string_view name(identifier_string(id),
                                static_cast<size_t>(identifier_length(id)));
    std::array<char, 64> renamed{};

    if ((!target_is_wasm(c) && c->o->target != pp::PpLinuxAarch64) ||
        !name.starts_with(prefix) || !name.ends_with(suffix) ||
        name.size() >= renamed.size())
        return id;
    const size_t stem = name.size() - suffix.size();
    memcpy(renamed.data(), name.data(), stem);
    renamed[stem] = 'l';
    return port::intern_cstr(renamed.data());
}

/* an identifier without a binding (already consumed): builtins, __func__, errors */
static VNOINLINE uint32_t primary_unbound_parse(Context *c, uint32_t id,
                                                uint32_t loc)
{
    id = float128_builtin_name(c, id);
    {
        const Builtin *b = builtin_lookup(id);

        if (is_microsoft_alloca(c, id))
            b = builtin_lookup(port::intern_cstr("__builtin_alloca"));
        /* (an x86 builtin elsewhere: unknown, as clang) */
        if (b && !target_is_x86_64(c) &&
            !strncmp(b->name, "__builtin_ia32_", 15))
            b = {};
        /* (an arm builtin on x86-64 too) */
        if (b && target_is_x86_64(c) && !strncmp(b->name, "__builtin_arm_", 14))
            b = {};
        if (b && token_is(c, lex::LexTokenLeftParen))
            return builtin_call_build(c, b, loc);
    }
    if (id == c->id_func || id == c->id_function || id == c->id_pretty)
        return function_name_build(c, loc);
    {
        uint32_t s = token_is(c, lex::LexTokenLeftParen)
                         ? library_builtin_declare(c, id, loc)
                         : 0;

        if (s)
            return primary_symbol_build(c, s, id, loc);
    }
    if (token_is(c, lex::LexTokenLeftParen)) {
        uint32_t ls = library_function_declare(c, id, loc);

        if (ls) {
            uint32_t n =
                node_new(c, AstNodeKind::Variable, c->syms[ls].ty, loc);

            node_at(c, n)->a = ls;
            c->syms[ls].flags |= AstSymbolFlagUsed;
            return n;
        }
        /* x86-64: clang declares __rdtsc itself, with no header */
        if (target_is_x86_64(c) && identifier_length(id) == 7 &&
            !memcmp(identifier_string(id), "__rdtsc", 7)) {
            DeclarationSpecifiers ds = {.ty = builtin_signature_type(c, 'W'),
                                        .sc = AstStorageClass::Extern,
                                        .loc = loc};
            Declarator d = {.name = id, .loc = loc};
            uint32_t fs = declaration_bind(
                c, &ds, &d, builtin_signature_function_type(c, "W"),
                c->depth == 0);
            uint32_t n =
                node_new(c, AstNodeKind::Variable, c->syms[fs].ty, loc);

            node_at(c, n)->a = fs;
            c->syms[fs].flags |= AstSymbolFlagUsed;
            return n;
        }
        if (const uint32_t call = builtin_sized_float_build(c, id, loc))
            return call;
        if (builtin_stub_known(c, id)) {
            IdList args;
            report_error(c, loc, "builtin '%.*s' is not implemented",
                         identifier_length(id), identifier_string(id));
            builtin_arguments_parse(c, &args);
            return node_error_new(c, loc);
        }
        AstQualifiedType lt = library_implicit_type(c, id);
        /* (C23 has no implicit function: a name not declared, below) */
        const bool is_implicit = lt || c->o->std != 23;
        if (!lt && is_implicit)
            primary_implicit_call_report(c, id, loc);
        else if (lt && c->o->std != 89)
            report_warning(
                c, diag::default_error_of("implicit-function-declaration"), loc,
                {}, {},
                "call to undeclared library function '%.*s' with type '%s'; "
                "ISO C99 and later do not support implicit function "
                "declarations",
                identifier_length(id), identifier_string(id), tyname(c, lt));
        else if (lt)
            report_warning(
                c, diag::extension_warning_of("implicit-function-declaration"),
                loc, {}, {},
                "implicitly declaring library function '%.*s' with type '%s'",
                identifier_length(id), identifier_string(id), tyname(c, lt));
        if (identifier_length(id) == 6 &&
            !memcmp(identifier_string(id), "alloca", 6) && !c->o->strict_std &&
            !c->o->no_builtin &&
            !library_builtin_is_disabled(c->o, "alloca", 6)) {
            /* clang: an implicitly declared library builtin is the builtin */
            uint32_t bid =
                port::intern_find("__builtin_alloca", 16,
                                  port::intern_hash("__builtin_alloca", 16));
            const Builtin *b{};
            if (bid)
                b = builtin_lookup(bid);

            if (b)
                return builtin_call_build(c, b, loc);
        }
        if (is_implicit) {
            /* clang: a library function gets its library type (asin(x) is a double) */
            uint32_t fs = lt ? library_implicit_declare(c, id, loc, lt)
                             : implicit_function_declare(c, id, loc);
            uint32_t n =
                node_new(c, AstNodeKind::Variable, c->syms[fs].ty, loc);

            node_at(c, n)->a = fs;
            c->syms[fs].flags |= AstSymbolFlagUsed;
            return n;
        }
    }
    {
        uint32_t s = undeclared_report(c, "use of undeclared identifier", id,
                                       loc, false, 0, {});

        if (s)
            return primary_symbol_build(
                c, s, id, loc); /* clang recovers with the correction */
    }
    {
        uint32_t n = node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);

        node_at(c, n)->flags |= AstNodeFlagError | AstNodeFlagLvalue;
        return n;
    }
}

static VNOINLINE uint32_t statement_expression_parse(Context *c, uint32_t loc)
{
    AstQualifiedType last = type_basic(AstTypeKind::Void);
    uint32_t b = 0, n = 0;

    if (!c->fn)
        report_error(c, loc, "statement expression not allowed at file scope");
    c->in_stmtexpr++;
    bool fh = c->for_head;

    c->for_head = false;
    b = compound_statement_parse(c, &last);
    c->for_head = fh;
    c->in_stmtexpr--;
    token_expect_match(c, lex::LexTokenRightParen, loc);
    n = node_new(c, AstNodeKind::StatementExpression, last, loc);
    node_at(c, n)->a = b;
    if (!c->in_stmtexpr)
        unused_result_check(c, n, false); /* the statements before the value */
    return n;
}

/* ( expression ) or a GNU statement expression; '(' (at loc) is consumed */
uint32_t parenthesized_parse(Context *c, uint32_t loc)
{
    uint32_t n = 0;

    if (token_is(c, lex::LexTokenLeftBrace)) {
        bool mac = tok(c)->flags & pp::PpTokenFlagFromMacro;

        if (c->in_body) [[unlikely]] {
            /* (a builtin's body is vcc's own text: no extension to report) */
        } else if (!(c->previous.flags & pp::PpTokenFlagFromMacro))
            report_extension(c, "gnu-statement-expression", tok(c)->loc,
                             "use of GNU statement expression extension");
        else if (extension_is_enabled(
                     c, "gnu-statement-expression-from-macro-expansion"))
            [[unlikely]] {
            c->dms =
                "{"; /* (clang: the '(' from a macro; the caret at the invocation) */
            report_extension(c, "gnu-statement-expression-from-macro-expansion",
                             tok(c)->loc,
                             "use of GNU statement expression extension "
                             "from macro expansion");
        }
        n = statement_expression_parse(c, loc);
        if (mac)
            node_at(c, n)->flags |=
                AstNodeFlagFromMacro; /* (no -Wunused-value) */
        return n;
    }
    n = expr(c);
    if (token_is(c, lex::LexTokenRightParen) && !node_is_error(c, n))
        [[likely]] {
        /* the parentheses around it, as distances (no location fix-up in the caches) */
        uint32_t b = c->span[n].e ? c->span[n].b : node_at(c, n)->loc,
                 e = c->span[n].e ? c->span[n].e : node_at(c, n)->loc,
                 rp = tok(c)->loc;

        if (b >= loc && b - loc < 65536 && rp >= e && rp - e < 65536)
            c->paren[n] = VCC_LITERAL(struct NodeParentheses,
                                      (uint16_t)(b - loc), (uint16_t)(rp - e));
    }
    token_expect_close(c, lex::LexTokenRightParen, loc, n);
    node_at(c, n)->flags |= AstNodeFlagParenthesized;
    return n;
}
static uint32_t primary_parse(Context *c)
{
    pp::Ptok *t = tok(c);
    uint32_t loc = t->loc;

    switch (t->kind) {
    case lex::LexTokenNumber: {
        uint32_t n = literal_number_parse(c, t);

        next(c);
        return n;
    }
    case lex::LexTokenCharacter:
    case lex::LexTokenWideCharacter:
    case lex::LexTokenUtf8Character:
    case lex::LexTokenUtf16Character:
    case lex::LexTokenUtf32Character:
        return literal_character_build(c);
    case lex::LexTokenString:
    case lex::LexTokenWideString:
    case lex::LexTokenUtf8String:
    case lex::LexTokenUtf16String:
    case lex::LexTokenUtf32String:
        return literal_string_parse(c);
    case lex::LexTokenLeftParen:
        next(c);
        return parenthesized_parse(c, loc);
    case lex::LexTokenIdentifier: {
        uint32_t id = t->id, s = 0;
        int kw = token_keyword(t);

        if (kw) [[unlikely]]
            return primary_keyword_parse(c, kw, loc);
        if (c->o->std == 23 && identifier_length(id) == 2 &&
            !memcmp(identifier_string(id), "u8", 2)) [[unlikely]] {
            /* C23 u8'a': the lexer gives u8 and 'a' (C17 tokens) */
            pp::Ptok *q = token_peek(c, 1);

            if (q->kind == lex::LexTokenCharacter && q->loc == loc + 2) {
                next(c);
                tok(c)->kind = lex::LexTokenUtf8Character, tok(c)->loc = loc;
                return literal_character_build(c);
            }
        }
        s = symbol_lookup(c, id);
        next(c);
        /* MSVC's __va_start(&ap, last): the builtin, though vadefs.h declares a function of that name */
        if (s && id == c->id_ms_va_start && c->o->microsoft_abi &&
            token_is(c, lex::LexTokenLeftParen)) [[unlikely]]
            s = 0;
        if (s) [[likely]]
            return primary_symbol_build(c, s, id, loc);
        return primary_unbound_parse(c, id, loc);
    }
    default:
        primary_invalid_report(c, t);
    }
}

uint32_t primary_postfix_parse(Context *c, uint32_t begin)
{
    uint32_t n = primary_parse(c);

    node_span_set(c, n, begin);
    if (token_starts_postfix(tok(c)->kind)) {
        n = postfix_operators_parse(c, n);
        node_span_set(c, n, begin);
    }
    return n;
}

/* overloadable: how well argument n converts to parameter type p (clang's C ranks:
   0 exact, 1 qualification, 2 promotion, 3 conversion, 4 incompatible pointer, 5 ellipsis;
   -1 not viable) */
static int overload_rank(Context *c, uint32_t n, AstQualifiedType p)
{
    AstQualifiedType a = ast_type_unqualified(canon(c, node_at(c, n)->ty));

    p = ast_type_unqualified(canon(c, p));
    if (type_is_array(c, a))
        a = type_pointer(c, type_at(c, a)->base);
    else if (type_is_function(c, a))
        a = type_pointer(c, a);
    if (type_is_compatible(c, a, p))
        return 0;
    const AstTypeKind ak = type_kind(c, a), pk = type_kind(c, p);
    if (ak == AstTypeKind::Pointer && pk == AstTypeKind::Pointer) {
        AstQualifiedType ea = type_at(c, a)->base, ep = type_at(c, p)->base;

        if (type_is_compatible(c, ast_type_unqualified(ea),
                               ast_type_unqualified(ep))) {
            if ((ast_type_qualifiers(ep) & ast_type_qualifiers(ea)) ==
                ast_type_qualifiers(ea)) {
                return 1;
            }
            return 4;
        }
        if ((type_is_void(c, ea) || type_is_void(c, ep)) &&
            (ast_type_qualifiers(ep) & ast_type_qualifiers(ea)) ==
                ast_type_qualifiers(ea))
            return 3;
        return 4;
    }
    if (type_is_arithmetic(c, a) && type_is_arithmetic(c, p)) {
        if (ast_type_unqualified(type_promote(c, a)) == p ||
            (ak == AstTypeKind::Float && pk == AstTypeKind::Double))
            return 2;
        return 3;
    }
    if (pk == AstTypeKind::Pointer && expression_is_null_pointer_constant(c, n))
        return 3;
    if (pk == AstTypeKind::Bool && ak == AstTypeKind::Pointer)
        return 3;
    return -1;
}

/* the member of fn's overload set that a call with args selects */
VNOINLINE uint32_t overload_pick(Context *c, uint32_t head, const IdList *args,
                                 uint32_t loc)
{
    uint32_t best = 0, nbest = 0;
    std::array<int, 64> br;

    for (uint32_t s = head; s; s = c->syms[s].ovl) {
        const Ctype *f = type_at(c, c->syms[s].ty);
        std::array<int, 64> r;
        bool ok = args->size() <= 64 &&
                  (args->size() == f->n ||
                   (args->size() > f->n && (f->flags & AstTypeFlagVariadic)));
        bool better = false, worse = false;

        for (uint32_t i = 0; ok && i < args->size(); i++) {
            if (i < f->n) {
                r[i] =
                    overload_rank(c, (*args)[i], c->types.params[f->aux + i]);
            } else {
                r[i] = 5;
            }
            ok = r[i] >= 0;
        }
        if (!ok)
            continue;
        if (!best) {
            best = s, nbest = 1;
            memcpy(br.data(), r.data(), args->size() * sizeof(int));
            continue;
        }
        for (uint32_t i = 0; i < args->size(); i++)
            better |= r[i]<br[i], worse |= r[i]> br[i];
        if (better && !worse) {
            best = s, nbest = 1;
            memcpy(br.data(), r.data(), args->size() * sizeof(int));
        } else if (better == worse) {
            /* clang: equal conversions, the one with more enable_if attributes wins (glibc's "prefer this overload") */
            int have = c->attr[c->syms[s].attrs].enable_if,
                held = c->attr[c->syms[best].attrs].enable_if;

            if (!better && have > held) {
                best = s, nbest = 1;
                memcpy(br.data(), r.data(), args->size() * sizeof(int));
            } else if (have == held) {
                nbest++;
            }
        }
    }
    if (!best) {
        report_error(c, loc, "no matching function for call to '%.*s'",
                     identifier_length(c->syms[head].name),
                     identifier_string(c->syms[head].name));
        return head;
    }
    if (nbest > 1)
        report_error(c, loc, "call to '%.*s' is ambiguous",
                     identifier_length(c->syms[head].name),
                     identifier_string(c->syms[head].name));
    return best;
}

/* the postfix operators after an error node: parsed, nothing more said */
static VNOINLINE VCOLD uint32_t postfix_error_parse(Context *c, uint32_t n)
{
    for (;;) {
        switch (tok(c)->kind) {
        case lex::LexTokenLeftSquare:
            next(c);
            expr(c);
            token_expect(c, lex::LexTokenRightSquare, "']'");
            break;
        case lex::LexTokenLeftParen: {
            IdList args;

            builtin_arguments_parse(c, &args);
            break;
        }
        case lex::LexTokenPeriod:
        case lex::LexTokenArrow:
            next(c);
            if (!token_is(c, lex::LexTokenIdentifier))
                report_fatal(c, tok(c)->loc, "expected identifier");
            next(c);
            break;
        case lex::LexTokenPlusPlus:
        case lex::LexTokenMinusMinus:
            next(c);
            break;
        default: /* an error node of no type a conversion would look at (decay drops the flag) */
            return node_error_new(c, node_at(c, n)->loc);
        }
    }
}

VNOINLINE uint32_t postfix_operators_parse(Context *c, uint32_t n)
{
    uint32_t b0 = c->span[n].e ? c->span[n].b : node_at(c, n)->loc;

    for (;; node_span_set(c, n, b0)) {
        uint32_t loc = tok(c)->loc;

        if (node_is_error(c, n)) [[unlikely]]
            return postfix_error_parse(c, n);
        switch (tok(c)->kind) {
        case lex::LexTokenLeftSquare: {
            uint32_t ix = 0, r = 0;
            AstQualifiedType at = 0, it = 0;
            AstQualifiedType vector_type =
                type_is_vector(c, node_at(c, n)->ty) ? node_at(c, n)->ty : 0;

            next(c);
            ix = expr(c);
            token_expect(c, lex::LexTokenRightSquare, "']'");
            if (node_is_error(c, ix)) [[unlikely]] {
                n = node_error_new(c, loc);
                continue;
            }
            if (type_is_vector(c, node_at(c, n)->ty) &&
                (node_at(c, n)->flags & AstNodeFlagLvalue)) {
                /* v[i]: lane i of the vector object */
                AstQualifiedType et = ast_qualified_type(
                    ast_type_index(type_at(c, node_at(c, n)->ty)->base),
                    ast_type_qualifiers(node_at(c, n)->ty));

                n = cast_insert(c, address_of_build(c, n, loc),
                                type_pointer(c, et),
                                AstCastKind::PointerToPointer);
            } else if (type_is_vector(c, node_at(c, n)->ty)) {
                n = cast_insert(
                    c, node_rvalue(c, n),
                    type_pointer(c, type_at(c, node_at(c, n)->ty)->base),
                    AstCastKind::VectorAddress);
            }
            n = node_rvalue(c, n), ix = node_rvalue(c, ix);
            at = node_at(c, n)->ty, it = node_at(c, ix)->ty;
            if (!type_is_pointer(c, at) && type_is_pointer(c, it)) {
                uint32_t t = n;

                n = ix, ix = t;
                at = node_at(c, n)->ty, it = node_at(c, ix)->ty;
            }
            if (!type_is_pointer(c, at) || !type_is_integer(c, it)) {
                std::array<diag::Span, 2> r4 = {node_range(c, n),
                                                node_range(c, ix)};

                if (!type_is_pointer(c, at))
                    report(c, "error", loc, r4, {},
                           "subscripted value is not an array, pointer, or "
                           "vector");
                else
                    report(c, "error", loc, r4, {},
                           "array subscript is not an integer");
                n = node_error_new(c, loc);
                continue;
            }
            if (type_is_function(c, type_at(c, at)->base)) {
                diag::Span r3 = node_range(c, n);

                report(c, "error", r3.b, common::vspan(&r3, 1), {},
                       "subscript of pointer to function type '%s'",
                       tyname(c, type_at(c, at)->base));
                n = node_error_new(c, loc);
                continue;
            }
            if (!type_is_void(c, type_at(c, at)->base) &&
                !type_complete(c, type_at(c, at)->base)) {
                diag::Span r2 = node_range(c, n);

                report(c, "error", loc, common::vspan(&r2, 1), {},
                       "subscript of pointer to incomplete type '%s'",
                       tyname(c, type_at(c, at)->base));
                report_forward_note(c, type_at(c, at)->base);
                n = node_error_new(c, loc);
                continue;
            }
            if (type_kind(c, type_at(c, at)->base) == AstTypeKind::SveBuiltin)
                pointer_void_arithmetic_check(c, at, loc, false);
            r = node_new_operands(c, AstNodeKind::Index, type_at(c, at)->base,
                                  loc, n,
                                  conversion_apply(c, ix, c->t_ptrdiff));
            node_at(c, r)->flags = AstNodeFlagLvalue;
            node_at(c, r)->c = vector_type;
            if (vector_type && type_is_bool_vector(c, vector_type))
                node_at(c, r)->aux = 1;
            n = r;
            continue;
        }
        case lex::LexTokenLeftParen:
            n = call(c, n, loc);
            continue;
        case lex::LexTokenPeriod:
            next(c);
            if (!token_is(c, lex::LexTokenIdentifier))
                report_fatal(c, tok(c)->loc, "expected identifier");
            {
                uint32_t id = tok(c)->id, nloc = tok(c)->loc;

                next(c);
                if (type_is_vector(c, node_at(c, n)->ty) &&
                    type_at(c, node_at(c, n)->ty)->ext) {
                    uint32_t b =
                        c->span[n].e ? c->span[n].b : node_at(c, n)->loc;

                    n = vector_swizzle_build(c, n, id, loc);
                    (void)nloc;
                    node_span_set(c, n, b);
                    continue;
                }
                if (type_is_pointer(c, node_at(c, n)->ty) &&
                    type_is_record(c, type_at(c, node_at(c, n)->ty)->base)) {
                    /* clang: fix-it '->', then go on as if it were there */
                    diag::Span r = node_range(c, n);
                    diag::Fixit fx = {.b = loc,
                                      .e = loc + 1,
                                      .s = "->",
                                      .app = diag::ApplicabilityMachine};
                    diag::Span b = c->span[n];

                    c->dms = ".";
                    report(c, "error", loc, common::vspan(&r, 1),
                           common::vspan(&fx, 1),
                           "member reference type '%s' is a pointer; did you "
                           "mean to use '->'?",
                           tyname(c, node_at(c, n)->ty));
                    n = dereference_build(c, n, loc);
                    if (b.e && !c->span[n].e)
                        c->span[n] = b;
                }
                n = member(c, n, id, loc);
            }
            continue;
        case lex::LexTokenArrow:
            next(c);
            if (!token_is(c, lex::LexTokenIdentifier))
                report_fatal(c, tok(c)->loc, "expected identifier");
            {
                uint32_t id = tok(c)->id;

                next(c);
                if (type_is_record(c, node_at(c, n)->ty)) {
                    /* clang: fix-it '.', then go on as if it were there */
                    std::array<diag::Span, 2> r = {node_range(c, n),
                                                   {.b = loc, .e = loc + 2}};
                    diag::Fixit fx = {.b = loc,
                                      .e = loc + 2,
                                      .s = ".",
                                      .app = diag::ApplicabilityMachine};

                    c->dms = "->";
                    report(c, "error", loc, r, common::vspan(&fx, 1),
                           "member reference type '%s' is not a pointer; did "
                           "you mean to use '.'?",
                           tyname(c, node_at(c, n)->ty));
                    n = member(c, n, id, loc);
                } else {
                    diag::Span b = c->span[n];

                    n = dereference_build(c, n, loc);
                    if (b.e && !c->span[n].e)
                        c->span[n] = b;
                    n = member(c, n, id, loc);
                }
            }
            continue;
        case lex::LexTokenPlusPlus:
        case lex::LexTokenMinusMinus: {
            AstNodeKind op = tok(c)->kind == lex::LexTokenPlusPlus
                                 ? AstNodeKind::PostIncrement
                                 : AstNodeKind::PostDecrement;

            next(c);
            node_require_lvalue(c, n, loc);
            if (type_is_complex(c, node_at(c, n)->ty)) {
                n = complex_increment(c, n, op, loc);
                continue;
            }
            if ((type_at(c, node_at(c, n)->ty)->flags & AstTypeFlagAtomic) &&
                atomic_wide_type_is_wide(c, node_at(c, n)->ty)) {
                n = atomic_wide_assignment_build(
                    c, n, 0,
                    op == AstNodeKind::PostIncrement ? lex::LexTokenPlus
                                                     : lex::LexTokenMinus,
                    true, loc);
                continue;
            }
            node_require_scalar(c, n, "increment");
            if (type_is_pointer(c, node_at(c, n)->ty) &&
                type_kind(c, type_at(c, node_at(c, n)->ty)->base) ==
                    AstTypeKind::SveBuiltin)
                pointer_void_arithmetic_check(c, node_at(c, n)->ty, loc, false);
            uint32_t r = node_new(
                c, op,
                ast_type_unqualified(type_unatomic(c, node_at(c, n)->ty)), loc);
            node_at(c, r)->a = n;
            n = r;
            continue;
        }
        default:
            return n;
        }
    }
}

} // namespace cc

} // extern "C++"
