/* vcc front end: expression semantic actions (operators, members) and primary and postfix parsing */
#include <array>
#include "common/literal.h"
#include <ctype.h>

#include "cc-internal.h"
#include "port/cpu.h"

namespace cc
{

/* ---------------- expressions: operators ---------------- */

/* clang -pedantic: arithmetic on void * (GNU: element size 1) */
static inline void pointer_void_arithmetic_check(cc::Context *c,
                                                 cc::ast_qualified_type pt,
                                                 uint32_t loc, bool two)
{
    static const char *const g[] = {"pointer-arith", "gnu", "pedantic",
                                    nullptr};

    if (AST_TYPE_KIND(c, AST_TYPE(c, pt)->base) == cc::AST_TYPE_SVE_BUILTIN)
        [[unlikely]] {
        cc::report_error(c, loc,
                         "arithmetic on a pointer to sizeless type '%s'",
                         cc::tyname(c, AST_TYPE(c, pt)->base));
        return;
    }
    if (AST_TYPE_KIND(c, AST_TYPE(c, pt)->base) == cc::AST_TYPE_VOID)
        [[unlikely]]
        CC_REPORT_EXTENSION(
            c, "gnu-pointer-arith", g, loc,
            two ? "arithmetic on pointers to void is a GNU extension"
                : "arithmetic on a pointer to void is a GNU extension");
}

/* clang (GCC vector splat): the scalar s may become the element type et without truncation */
static bool vector_scalar_is_ok(cc::Context *c, uint32_t s,
                                cc::ast_qualified_type et)
{
    cc::ast_qualified_type st = AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(s)->ty);
    if (AST_TYPE_KIND(c, et) == cc::AST_TYPE_BOOL)
        return cc::type_is_integer(c, st);
    cc::Value v;
    bool k;

    /* (the type before the integer promotion: short, char) */
    if (AST_NODE(s)->op == cc::AST_NODE_CAST &&
        AST_NODE(s)->aux == cc::AST_CAST_INTEGER && !c->span[s].e &&
        cc::type_is_integer(c, AST_NODE(AST_NODE(s)->a)->ty))
        st = AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(AST_NODE(s)->a)->ty);
    if (AST_TYPE_KIND(c, st) == cc::AST_TYPE_ENUM)
        st = AST_TYPE(c, st)->base;
    memset(&v, 0, sizeof v);
    k = cc::constant_eval(c, s, &v) &&
        (v.kind == cc::CC_VALUE_INTEGER || v.kind == cc::CC_VALUE_FLOAT);
    if (cc::type_is_integer(c, et)) {
        unsigned b = static_cast<unsigned>(cc::type_size(c, et)) * 8;

        if (cc::type_is_float(c, st))
            return false;
        if (k && v.kind == cc::CC_VALUE_INTEGER) {
            if (cc::type_is_signed(c, et))
                return v.i >= -(static_cast<i128>(1) << (b - 1)) &&
                       v.i < (static_cast<i128>(1) << (b - 1));
            return v.i >= -(static_cast<i128>(1) << (b - 1)) &&
                   (b >= 128 ||
                    v.i < (static_cast<i128>(1)
                           << b)); /* (clang: -18 into unsigned lanes) */
        }
        /* Signed-to-unsigned at the same width preserves every source bit.
		 * The reverse conversion can lose the unsigned scalar's top bit. */
        return cc::type_size(c, st) < cc::type_size(c, et) ||
               (cc::type_size(c, st) == cc::type_size(c, et) &&
                (!cc::type_is_signed(c, et) || cc::type_is_signed(c, st)));
    }
    if (k && v.kind == cc::CC_VALUE_INTEGER) {
        if (cc::type_size(c, et) == 4) {
            return static_cast<i128>(static_cast<float>(v.i)) == v.i;
        } else {
            return static_cast<i128>(static_cast<double>(v.i)) == v.i;
        }
    }
    if (k && v.kind == cc::CC_VALUE_FLOAT && !v.ld)
        return cc::type_size(c, et) != 4 ||
               static_cast<double>(static_cast<float>(v.f)) == v.f;
    if (cc::type_is_float(c, st))
        return cc::type_size(c, st) <= cc::type_size(c, et);
    return cc::type_size(c, st) * 8 <= (cc::type_size(c, et) == 4 ? 24u : 53u);
}

/* the scalar operand s of a GNU vector operation (vt) at the operator loc: false after the error */
static bool vector_scalar_check(cc::Context *c, uint32_t s,
                                cc::ast_qualified_type vt, uint32_t loc)
{
    if ((AST_TYPE(c, vt)->ext && !cc::type_is_bool_vector(c, vt)) ||
        !cc::type_is_arithmetic(c, AST_NODE(s)->ty) ||
        cc::vector_scalar_is_ok(c, s, AST_TYPE(c, vt)->base))
        return true;
    cc::report_error(
        c, loc,
        "cannot convert between scalar type '%s' and vector type "
        "'%s' as implicit conversion would cause truncation",
        cc::tyname(c, AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(s)->ty)),
        cc::tyname(c, vt));
    return false;
}

/* ext_vector_type swizzles: v.x, v.xyz, v.s01, v.hi/.lo/.even/.odd (clang's OpenCL components) */
static int swizzle_index(char ch, int set)
{
    static std::array<const char *const, 2> sets = {"xyzw", "rgba"};
    const char *q = strchr(sets[static_cast<size_t>(set)], ch);

    if (ch && q) {
        return static_cast<int>(q - sets[static_cast<size_t>(set)]);
    } else {
        return -1;
    }
}

static void swizzle_range_error(cc::Context *c, uint32_t loc,
                                cc::ast_qualified_type vt)
{
    pp::diag_span r = {
        .b = loc,
        .e = pp::token_end_find(
            c->p, c->prevloc)}; /* (loc: the '.', the name just consumed) */

    cc::report(c, "error", loc, &r, 1, nullptr, 0,
               "vector component access exceeds type '%s'", cc::tyname(c, vt));
}

static uint32_t vector_swizzle_build(cc::Context *c, uint32_t n, uint32_t id,
                                     uint32_t loc)
{
    cc::ast_qualified_type vt = AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(n)->ty),
                           et = AST_TYPE(c, vt)->base;
    int ne = AST_TYPE(c, vt)->ext;
    int k = 0;
    std::array<int, 16> ix;
    const char *s = cc::identifier_string(id);
    int len = cc::identifier_length(id);

    if (cc::type_is_bool_vector(c, vt)) {
        cc::report_error(c, loc, "illegal vector component name '%.*s'", len,
                         s);
        return cc::node_integer_new(c, 0, et, loc);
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
            int d;
            if (isdigit(static_cast<unsigned char>(s[i]))) {
                d = s[i] - '0';
            } else if (isxdigit(static_cast<unsigned char>(s[i]))) {
                d = (s[i] | 32) - 'a' + 10;
            } else {
                d = 99;
            }

            if (d >= ne) {
                cc::swizzle_range_error(c, loc, vt);
                return cc::node_integer_new(c, 0, et, loc);
            }
            ix[static_cast<size_t>(k++)] = d;
        }
    } else {
        int set;
        if (cc::swizzle_index(s[0], 0) >= 0) {
            set = 0;
        } else {
            set = 1;
        }

        for (int i = 0; i < len && k < 16; i++) {
            int d = cc::swizzle_index(s[i], set);

            if (d < 0) {
                cc::report_error(c, loc, "illegal vector component name '%c'",
                                 s[i]);
                return cc::node_integer_new(c, 0, et, loc);
            }
            if (d >= ne) {
                cc::swizzle_range_error(c, loc, vt);
                return cc::node_integer_new(c, 0, et, loc);
            }
            ix[static_cast<size_t>(k++)] = d;
        }
    }
    if (k == 1) { /* one lane: v[i] (an lvalue when v is one) */
        uint32_t b;

        if (ix[0] < 0)
            return cc::node_integer_new(c, 0, et, loc);
        if (AST_NODE(n)->flags & cc::AST_NODE_FLAG_LVALUE)
            b = cc::cast_insert(
                c, cc::address_of_build(c, n, loc),
                cc::type_pointer(
                    c, AST_QUALIFIED_TYPE(
                           AST_QUALIFIED_TYPE_INDEX(et),
                           AST_QUALIFIED_TYPE_QUALIFIERS(AST_NODE(n)->ty))),
                cc::AST_CAST_POINTER_TO_POINTER);
        else
            b = cc::cast_insert(c, cc::node_rvalue(c, n),
                                cc::type_pointer(c, et),
                                cc::AST_CAST_VECTOR_ADDRESS);
        b = cc::node_new_operands(
            c, cc::AST_NODE_INDEX, AST_TYPE(c, AST_NODE(b)->ty)->base, loc,
            cc::node_rvalue(c, b),
            cc::node_integer_new(c, ix[0], c->t_ptrdiff, loc));
        AST_NODE(b)->flags = cc::AST_NODE_FLAG_LVALUE;
        AST_NODE(b)->c = vt;
        return b;
    }
    { /* several: a shuffle into an ext vector of k lanes (an rvalue; vcc: not assignable) */
        uint64_t es = cc::type_size(c, et), p = 1;
        cc::ctype rv;
        cc::IdList args;
        uint32_t a = cc::node_rvalue(c, n);
        cc::ast_qualified_type rt;

        while (p < static_cast<uint64_t>(k) * es)
            p <<= 1;
        rv = *AST_TYPE(c, cc::type_vector(c, et, (uint32_t)p));
        rv.ext = static_cast<uint16_t>(k);
        rt = AST_QUALIFIED_TYPE(cc::type_intern(c, &rv), 0);
        cc::id_list_init(&args);
        cc::id_list_append(c, &args, a);
        cc::id_list_append(c, &args, a);
        for (uint64_t i = 0; i < p / es; i++)
            cc::id_list_append(c, &args,
                               cc::node_integer_new(
                                   c, i < static_cast<uint64_t>(k) ? ix[i] : -1,
                                   cc::type_basic(cc::AST_TYPE_INT), loc));
        return cc::builtin_node_new(c, cc::CC_BUILTIN_SHUFFLEVECTOR, rt, loc,
                                    &args);
    }
}

CC_PRIVATE uint32_t binary_build(cc::Context *c, int op, uint32_t l, uint32_t r,
                                 uint32_t loc)
{
    cc::ast_qualified_type lt, rt;

    if (op == lex::LEX_TOKEN_AMPERSAND_AMPERSAND ||
        op == lex::LEX_TOKEN_PIPE_PIPE) {
        l = cc::condition_scalar(c, cc::conversion_decay(c, l),
                                 "logical operator");
        r = cc::condition_scalar(c, cc::conversion_decay(c, r),
                                 "logical operator");
        return cc::node_new_operands(
            c,
            op == lex::LEX_TOKEN_AMPERSAND_AMPERSAND ? cc::AST_NODE_LOGICAL_AND
                                                     : cc::AST_NODE_LOGICAL_OR,
            cc::type_basic(cc::AST_TYPE_INT), loc, l, r);
    }
    l = cc::node_rvalue(c, l), r = cc::node_rvalue(c, r);
    lt = AST_NODE(l)->ty, rt = AST_NODE(r)->ty;
    if (cc::type_is_complex(c, lt) || cc::type_is_complex(c, rt))
        return cc::complex_binary(c, op, l, r, loc);
    if (cc::type_is_vector(c, lt) || cc::type_is_vector(c, rt)) {
        /* lane-wise: two vectors of one size, or a vector and a scalar (each lane against it);
		 * comparisons give the signed integer vector of the same lanes (-1 / 0) */
        cc::ast_qualified_type vt = AST_QUALIFIED_TYPE_UNQUALIFIED(
                                   cc::type_is_vector(c, lt) ? lt : rt),
                               et = AST_TYPE(c, vt)->base;
        bool both = cc::type_is_vector(c, lt) && cc::type_is_vector(c, rt);
        bool shift = op == lex::LEX_TOKEN_LESS_LESS ||
                     op == lex::LEX_TOKEN_GREATER_GREATER;
        cc::ast_qualified_type res = vt;

        if (cc::type_is_bool_vector(c, vt) &&
            !(op == lex::LEX_TOKEN_AMPERSAND || op == lex::LEX_TOKEN_PIPE ||
              op == lex::LEX_TOKEN_CARET || lex::token_is_comparison(op)))
            cc::operands_invalid_report(c, op, l, r, loc);

        if ((both && AST_TYPE(c, lt)->size != AST_TYPE(c, rt)->size) ||
            (!both &&
             !cc::type_is_arithmetic(c, cc::type_is_vector(c, lt) ? rt : lt)) ||
            ((op == lex::LEX_TOKEN_PERCENT || op == lex::LEX_TOKEN_AMPERSAND ||
              op == lex::LEX_TOKEN_PIPE || op == lex::LEX_TOKEN_CARET ||
              shift) &&
             !cc::type_is_integer(c, et)))
            cc::operands_invalid_report(c, op, l, r, loc);
        else if (!both && !shift &&
                 !cc::vector_scalar_check(c, cc::type_is_vector(c, lt) ? r : l,
                                          vt, loc))
            return cc::node_binary_new(
                c, op,
                lex::token_is_comparison(op) ? cc::type_vector_mask(c, vt) : vt,
                l, l, loc); /* (stands in; diagnosed) */
        if (both) {
            l = cc::conversion_apply(c, l, vt);
            cc::ast_qualified_type selected;
            if (both && shift) {
                selected = AST_QUALIFIED_TYPE_UNQUALIFIED(rt);
            } else {
                selected = vt;
            }
            r = cc::conversion_apply(c, r, selected);
        } else if (cc::type_is_vector(c, lt)) {
            r = cc::conversion_apply(c, r, et);
        } else {
            l = cc::conversion_apply(c, l, et);
        }
        if (lex::token_is_comparison(op))
            res = cc::type_vector_mask(c, vt);
        return cc::node_binary_new(c, op, res, l, r, loc);
    }
    if (cc::type_is_arithmetic(c, lt) && cc::type_is_arithmetic(c, rt)) {
        cc::ast_qualified_type ct;

        if (op == lex::LEX_TOKEN_LESS_LESS ||
            op == lex::LEX_TOKEN_GREATER_GREATER) {
            if (!cc::type_is_integer(c, lt) || !cc::type_is_integer(c, rt))
                cc::operands_invalid_report(c, op, l, r, loc);
            return cc::node_binary_new(c, op, lt, l, r, loc);
        }
        if ((op == lex::LEX_TOKEN_PERCENT || op == lex::LEX_TOKEN_AMPERSAND ||
             op == lex::LEX_TOKEN_PIPE || op == lex::LEX_TOKEN_CARET) &&
            (!cc::type_is_integer(c, lt) || !cc::type_is_integer(c, rt)))
            cc::operands_invalid_report(c, op, l, r, loc);
        ct = cc::type_arithmetic_conversion(c, lt, rt);
        l = cc::conversion_apply(c, l, ct), r = cc::conversion_apply(c, r, ct);
        return cc::node_binary_new(c, op,
                                   lex::token_is_comparison(op)
                                       ? cc::type_basic(cc::AST_TYPE_INT)
                                       : ct,
                                   l, r, loc);
    }
    if (op == lex::LEX_TOKEN_PLUS && cc::type_is_pointer(c, rt) &&
        cc::type_is_integer(c, lt)) {
        uint32_t t = l;

        l = r, r = t;
        lt = AST_NODE(l)->ty, rt = AST_NODE(r)->ty;
    }
    if ((op == lex::LEX_TOKEN_PLUS || op == lex::LEX_TOKEN_MINUS) &&
        cc::type_is_pointer(c, lt) && cc::type_is_integer(c, rt)) {
        cc::pointer_void_arithmetic_check(c, lt, loc, false);
        r = cc::conversion_apply(c, r, c->t_ptrdiff);
        return cc::node_binary_new(c, op, lt, l, r, loc);
    }
    if (op == lex::LEX_TOKEN_MINUS && cc::type_is_pointer(c, lt) &&
        cc::type_is_pointer(c, rt)) {
        cc::pointer_void_arithmetic_check(c, lt, loc, true);
        return cc::node_binary_new(c, op, c->t_ptrdiff, l, r, loc);
    }
    if (lex::token_is_comparison(op) &&
        (cc::type_is_pointer(c, lt) || cc::type_is_pointer(c, rt))) {
        cc::ast_qualified_type ot;
        if (cc::type_is_pointer(c, lt)) {
            ot = rt;
        } else {
            ot = lt;
        }

        if (!cc::type_is_pointer(c, ot) && !cc::type_is_integer(c, ot) &&
            AST_TYPE_KIND(c, ot) != cc::AST_TYPE_ENUM) { /* (p == 0.5) */
            cc::operands_invalid_report(c, op, l, r, loc);
            return cc::node_error_new(c, loc);
        }
        if (!cc::type_is_pointer(c, lt))
            l = cc::conversion_apply(c, l, rt);
        else if (!cc::type_is_pointer(c, rt))
            r = cc::conversion_apply(c, r, lt);
        return cc::node_binary_new(c, op, cc::type_basic(cc::AST_TYPE_INT), l,
                                   r, loc);
    }
    cc::operands_invalid_report(c, op, l, r, loc);
    return cc::node_error_new(c, loc);
}

CC_PRIVATE uint32_t assignment_build(cc::Context *c, int op, uint32_t l,
                                     uint32_t r, uint32_t loc)
{
    cc::ast_qualified_type lt =
        AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_unatomic(c, AST_NODE(l)->ty));
    uint32_t n;

    if (!cc::node_require_lvalue(c, l, loc)) [[unlikely]]
        return cc::node_error_new(c,
                                  loc); /* clang: the assignment is invalid */
    cc::array_bounds_warn(c, l, false);
    r = cc::conversion_decay(c, r);
    if ((AST_TYPE(c, AST_NODE(l)->ty)->flags & cc::AST_TYPE_FLAG_ATOMIC) &&
        (cc::atomic_wide_type_is_wide(c, AST_NODE(l)->ty) ||
         (op && cc::type_is_complex(c, lt))))
        return cc::atomic_wide_assignment_build(c, l, r, op, false, loc);
    if (op && (cc::type_is_complex(c, lt) ||
               cc::type_is_complex(
                   c, AST_NODE(r)->ty))) /* l = l op r (l evaluated twice) */
        return cc::assignment_build(
            c, 0, l,
            cc::complex_binary(c, op, cc::node_rvalue(c, l),
                               cc::node_rvalue(c, r), loc),
            loc);
    if (!op) {
        const cc::field *bf = cc::node_bitfield(c, l);

        if (bf)
            cc::conversion_bitfield_constant_check(c, bf, r, loc);
        r = cc::conversion_apply_as(c, r, lt,
                                    cc::CC_CONVERSION_CONTEXT_ASSIGNMENT, loc);
        n = cc::node_new_operands(c, cc::AST_NODE_ASSIGN, lt, loc, l, r);
        return n;
    }
    {
        cc::ast_qualified_type pt = cc::node_promoted_type(c, l), rt;

        r = cc::node_rvalue(c, r);
        rt = AST_NODE(r)->ty;
        if (cc::type_is_pointer(c, lt) &&
            (op == lex::LEX_TOKEN_PLUS || op == lex::LEX_TOKEN_MINUS)) {
            cc::pointer_void_arithmetic_check(c, lt, loc, false);
            r = cc::conversion_apply(c, r, c->t_ptrdiff);
            pt = lt;
        } else if (cc::type_is_vector(c, lt)) {
            if (cc::type_is_bool_vector(c, lt) &&
                op != lex::LEX_TOKEN_AMPERSAND && op != lex::LEX_TOKEN_PIPE &&
                op != lex::LEX_TOKEN_CARET)
                cc::report_error(c, loc,
                                 "invalid operands to compound assignment");
            if (cc::type_is_vector(c, rt)
                    ? AST_TYPE(c, lt)->size != AST_TYPE(c, rt)->size
                    : !cc::type_is_arithmetic(c, rt))
                cc::report_error(c, loc,
                                 "invalid operands to compound assignment");
            else if (!cc::type_is_vector(c, rt) &&
                     op != lex::LEX_TOKEN_LESS_LESS &&
                     op != lex::LEX_TOKEN_GREATER_GREATER)
                cc::vector_scalar_check(
                    c, r, AST_QUALIFIED_TYPE_UNQUALIFIED(lt), loc);
            r = cc::conversion_apply(c, r,
                                     cc::type_is_vector(c, rt)
                                         ? AST_QUALIFIED_TYPE_UNQUALIFIED(lt)
                                         : AST_TYPE(c, lt)->base);
            pt = AST_QUALIFIED_TYPE_UNQUALIFIED(lt);
        } else if (op == lex::LEX_TOKEN_LESS_LESS ||
                   op == lex::LEX_TOKEN_GREATER_GREATER) {
            /* computation type is the promoted lhs */
        } else if (cc::type_is_arithmetic(c, pt) &&
                   cc::type_is_arithmetic(c, rt)) {
            pt = cc::type_arithmetic_conversion(c, pt, rt);
            r = cc::conversion_apply(c, r, pt);
        } else {
            cc::report_error(c, loc, "invalid operands to compound assignment");
            return cc::node_error_new(c, loc);
        }
        n = cc::node_new_operands(c, cc::AST_NODE_ASSIGN, lt, loc, l, r);
        AST_NODE(n)->aux = static_cast<uint16_t>(op);
        AST_NODE(n)->c = pt; /* computation type */
        return n;
    }
}

/* the type of a ?: with these (decayed) arms */
CC_PRIVATE uint32_t conditional_build(cc::Context *c, uint32_t cond, uint32_t a,
                                      uint32_t b, uint32_t loc)
{
    uint32_t ra, rb, n;
    cc::ast_qualified_type at, bt, t;

    if (a) {
        ra = cc::node_rvalue(c, a);
    } else {
        ra = cc::node_rvalue(c, cond);
    }
    rb = cc::node_rvalue(c, b);
    at = AST_NODE(ra)->ty, bt = AST_NODE(rb)->ty;
    if (cc::type_is_bool_vector(c, AST_NODE(cond)->ty)) {
        cc::ast_qualified_type vt = AST_NODE(cond)->ty;
        if ((!cc::type_is_bool_vector(c, at) &&
             !cc::type_is_bool_vector(c, bt)) ||
            (cc::type_is_vector(c, at) && !cc::type_is_compatible(c, at, vt)) ||
            (cc::type_is_vector(c, bt) && !cc::type_is_compatible(c, bt, vt))) {
            cc::report_error(c, loc,
                             "incompatible vector condition and result types");
            return cc::node_error_new(c, loc);
        }
        uint32_t pre = 0;
        cond = cc::lowering_once(c, cc::node_rvalue(c, cond), &pre);
        uint32_t neg = cc::node_new(c, cc::AST_NODE_UNARY, vt, loc);
        AST_NODE(neg)->aux = lex::LEX_TOKEN_TILDE, AST_NODE(neg)->a = cond;
        uint32_t result = cc::binary_build(
            c, lex::LEX_TOKEN_PIPE,
            cc::binary_build(c, lex::LEX_TOKEN_AMPERSAND, cond,
                             cc::conversion_apply(c, ra, vt), loc),
            cc::binary_build(c, lex::LEX_TOKEN_AMPERSAND, neg,
                             cc::conversion_apply(c, rb, vt), loc),
            loc);
        return cc::lowering_sequence(c, pre, result);
    }
    if ((cc::type_is_complex(c, at) || cc::type_is_complex(c, bt)) &&
        (cc::type_is_arithmetic(c, at) || cc::type_is_complex(c, at)) &&
        (cc::type_is_arithmetic(c, bt) || cc::type_is_complex(c, bt))) {
        t = cc::type_complex(
            c, cc::type_arithmetic_conversion(
                   c,
                   cc::type_is_complex(c, at) ? cc::complex_element_type(c, at)
                                              : at,
                   cc::type_is_complex(c, bt) ? cc::complex_element_type(c, bt)
                                              : bt));
        ra = cc::conversion_apply(c, ra, t),
        rb = cc::conversion_apply(c, rb, t);
    } else if (cc::type_is_arithmetic(c, at) && cc::type_is_arithmetic(c, bt)) {
        t = cc::type_arithmetic_conversion(c, at, bt);
        ra = cc::conversion_apply(c, ra, t),
        rb = cc::conversion_apply(c, rb, t);
    } else if (cc::type_is_void(c, at) || cc::type_is_void(c, bt)) {
        t = cc::type_basic(cc::AST_TYPE_VOID);
    } else if (cc::type_is_pointer(c, at) && cc::type_is_pointer(c, bt)) {
        cc::ast_qualified_type pa = AST_TYPE(c, at)->base,
                               pb = AST_TYPE(c, bt)->base;
        int q = AST_QUALIFIED_TYPE_QUALIFIERS(pa) |
                AST_QUALIFIED_TYPE_QUALIFIERS(pb);

        if (cc::expression_is_null_pointer_constant(c, rb) &&
            !cc::expression_is_null_pointer_constant(c, ra))
            t = at;
        else if (cc::expression_is_null_pointer_constant(c, ra) &&
                 !cc::expression_is_null_pointer_constant(c, rb))
            t = bt;
        else if (cc::type_is_void(c, pa) || cc::type_is_void(c, pb))
            t = cc::type_pointer(c, AST_QUALIFIED_TYPE(cc::AST_TYPE_VOID, q));
        else if (cc::type_is_compatible(c, pa, pb))
            t = cc::type_pointer(
                c, AST_QUALIFIED_TYPE(
                       AST_QUALIFIED_TYPE_INDEX(cc::type_composite(c, pa, pb)),
                       q));
        else
            t = cc::type_pointer(
                c, AST_QUALIFIED_TYPE(cc::AST_TYPE_VOID,
                                      q)); /* clang: warning, void * */
        ra = cc::conversion_apply(c, ra, t),
        rb = cc::conversion_apply(c, rb, t);
    } else if ((cc::type_is_pointer(c, at) && cc::type_is_integer(c, bt)) ||
               (cc::type_is_pointer(c, bt) && cc::type_is_integer(c, at))) {
        bool pa = cc::type_is_pointer(c, at);

        uint32_t selected;
        if (pa) {
            selected = rb;
        } else {
            selected = ra;
        }
        if (!cc::expression_is_null_pointer_constant(
                c, selected)) { /* (clang: not for a null pointer constant) */
            std::array<pp::diag_span, 2> r = {cc::node_range(c, ra),
                                              cc::node_range(c, rb)};
            std::array<char, 256> an;

            snprintf(an.data(), sizeof an, "%s", cc::tyname(c, at));
            cc::report_warning(c, "conditional-type-mismatch", true, nullptr,
                               loc, r.data(), 2, nullptr, 0,
                               "pointer/integer type mismatch in conditional "
                               "expression ('%s' and '%s')",
                               an.data(), cc::tyname(c, bt));
        }
        if (pa) {
            t = at;
        } else {
            t = bt;
        }
        if (pa)
            rb = cc::conversion_apply(c, rb, t);
        else
            ra = cc::conversion_apply(c, ra, t);
    } else if ((cc::type_is_record(c, at) || cc::type_is_vector(c, at) ||
                AST_TYPE_KIND(c, at) == cc::AST_TYPE_SVE_BUILTIN) &&
               cc::type_is_compatible(c, at, bt)) {
        t = AST_QUALIFIED_TYPE_UNQUALIFIED(at);
    } else {
        cc::report_error(
            c, loc, "incompatible operand types in conditional expression");
        return cc::node_error_new(c, loc);
    }
    n = cc::node_new(c, cc::AST_NODE_CONDITIONAL, t, loc);
    AST_NODE(n)->a = cc::conversion_decay(c, cond);
    AST_NODE(n)->b = a ? ra : 0;
    AST_NODE(n)->c = rb;
    if (!a)
        AST_NODE(n)->a =
            ra; /* GNU ?: evaluates the condition once, as the value */
    return n;
}

/* ---------------- expressions: members ---------------- */

CC_PRIVATE int member_find(cc::Context *c, uint32_t ti, uint32_t name,
                           uint32_t *path, int depth)
{
    const cc::tag *r = &c->tags[ti];

    if (depth >= CC_MEMBER_FIND_DEPTH_MAX)
        return -1;
    for (uint32_t i = 0; i < r->nfield; i++) {
        const cc::field *f = &r->f[i];

        if (f->name == name) {
            path[depth] = i;
            return depth + 1;
        }
        if (!f->name && !f->bitfield && cc::type_is_record(c, f->ty)) {
            int d = cc::member_find(c, AST_TYPE(c, f->ty)->aux, name, path,
                                    depth + 1);

            if (d > 0) {
                path[depth] = i;
                return d;
            }
        }
    }
    return -1;
}

static __attribute__((noinline)) uint32_t member_build_slow(cc::Context *c,
                                                            uint32_t base,
                                                            uint32_t name,
                                                            uint32_t loc)
{
    cc::ast_qualified_type bt = AST_NODE(base)->ty;
    std::array<uint32_t, CC_MEMBER_FIND_DEPTH_MAX> path;
    uint32_t ti;
    int d;

    if (!cc::type_is_record(c, bt)) {
        std::array<pp::diag_span, 2> r = {
            cc::node_range(c, base),
            {.b = loc, .e = pp::token_end_find(c->p, c->prevloc)}};

        cc::report(
            c, "error", loc, r.data(), 2, nullptr, 0,
            "member reference base type '%s' is not a structure or union",
            cc::tyname(c, bt));
        return cc::node_error_new(c, loc);
    }
    ti = AST_TYPE(c, bt)->aux;
    if (!(c->tags[ti].flags & cc::AST_RECORD_FLAG_COMPLETE)) {
        if (AST_NODE(base)->op == cc::AST_NODE_VARIABLE &&
            (c->syms[AST_NODE(base)->a].flags & cc::AST_SYMBOL_FLAG_INVALID))
            return cc::node_error_new(c, loc); /* (already reported) */
        {
            pp::diag_span r = cc::node_range(c, base);

            cc::report(c, "error", loc, &r, 1, nullptr, 0,
                       "incomplete definition of type '%s'", cc::tyname(c, bt));
        }
        cc::report_forward_note(c, bt);
        return cc::node_error_new(c, loc);
    }
    d = cc::member_find(c, ti, name, path.data(), 0);
    if (d < 0) {
        pp::diag_span r = cc::node_range(c, base);

        cc::report(c, "error", c->prevloc, &r, 1, nullptr, 0,
                   "no member named '%.*s' in '%s'", CC_IDENTIFIER(name),
                   cc::tyname(c, bt));
        return cc::node_error_new(c, loc);
    }
    for (int i = 0; i < d; i++) {
        const cc::field *f = &c->tags[ti].f[path[static_cast<size_t>(i)]];
        uint32_t m = cc::node_new(
            c, cc::AST_NODE_MEMBER,
            cc::type_qualify(c, f->ty, AST_QUALIFIED_TYPE_QUALIFIERS(bt)), loc);

        if (f->invalid) [[unlikely]]
            return cc::node_error_new(c, loc);

        AST_NODE(m)->a = base;
        AST_NODE(m)->b = ti;
        AST_NODE(m)->c = path[static_cast<size_t>(i)];
        AST_NODE(m)->flags = static_cast<uint8_t>(
            (AST_NODE(base)->flags & cc::AST_NODE_FLAG_LVALUE) |
            (f->bitfield ? cc::AST_NODE_FLAG_BITFIELD : 0));
        base = m;
        bt = AST_NODE(m)->ty;
        if (f->depr && i == d - 1) [[unlikely]]
            cc::deprecated_use_report(c, c->prevloc, f->name, &c->attr[f->depr],
                                      f->loc);
        if (cc::type_is_record(c, bt))
            ti = AST_TYPE(c, bt)->aux;
    }
    return base;
}

/* base.name: a direct member found before any anonymous one is the common case */
CC_PRIVATE uint32_t member(cc::Context *c, uint32_t base, uint32_t name,
                           uint32_t loc)
{
    cc::ast_qualified_type bt = AST_NODE(base)->ty;
    const cc::ctype *t = AST_TYPE(c, bt);

    if ((t->kind == cc::AST_TYPE_STRUCT || t->kind == cc::AST_TYPE_UNION) &&
        (c->tags[t->aux].flags & cc::AST_RECORD_FLAG_COMPLETE)) [[likely]] {
        const cc::tag *r = &c->tags[t->aux];

        for (uint32_t i = 0; i < r->nfield; i++) {
            const cc::field *f = &r->f[i];

            if (f->name == name) {
                uint32_t m;

                if (f->invalid) [[unlikely]]
                    return cc::node_error_new(c, loc);
                if (f->depr) [[unlikely]]
                    cc::deprecated_use_report(c, c->prevloc, f->name,
                                              &c->attr[f->depr], f->loc);
                m = cc::node_new(
                    c, cc::AST_NODE_MEMBER,
                    cc::type_qualify(c, f->ty,
                                     AST_QUALIFIED_TYPE_QUALIFIERS(bt)),
                    loc);

                AST_NODE(m)->a = base;
                AST_NODE(m)->b = t->aux;
                AST_NODE(m)->c = i;
                AST_NODE(m)->flags = static_cast<uint8_t>(
                    (AST_NODE(base)->flags & cc::AST_NODE_FLAG_LVALUE) |
                    (f->bitfield ? cc::AST_NODE_FLAG_BITFIELD : 0));
                return m;
            }
            if (!f->name && !f->bitfield && cc::type_is_record(c, f->ty))
                break; /* the name may be in an anonymous member: full search */
        }
    }
    return cc::member_build_slow(c, base, name, loc);
}

CC_PRIVATE uint32_t dereference_build(cc::Context *c, uint32_t p, uint32_t loc)
{
    uint32_t n;
    cc::ast_qualified_type t;

    p = cc::node_rvalue(c, p);
    if (!cc::type_is_pointer(c, AST_NODE(p)->ty)) {
        pp::diag_span r = cc::node_range(c, p);

        cc::report(c, "error", loc, &r, 1, nullptr, 0,
                   "indirection requires pointer operand ('%s' invalid)",
                   cc::tyname(c, AST_NODE(p)->ty));
        return cc::node_error_new(c, loc);
    }
    t = AST_TYPE(c, AST_NODE(p)->ty)->base;
    n = cc::node_new(c, cc::AST_NODE_DEREFERENCE, t, loc);
    AST_NODE(n)->a = p;
    AST_NODE(n)->flags = AST_TYPE_KIND(c, t) == cc::AST_TYPE_FUNCTION
                             ? 0
                             : cc::AST_NODE_FLAG_LVALUE;
    return n;
}

static void symbol_mark_address_taken(cc::Context *c, uint32_t n)
{
    while (AST_NODE(n)->op == cc::AST_NODE_MEMBER ||
           (AST_NODE(n)->op == cc::AST_NODE_INDEX && false))
        n = AST_NODE(n)->a;
    if (AST_NODE(n)->op == cc::AST_NODE_VARIABLE)
        c->syms[AST_NODE(n)->a].flags |= cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN;
}

CC_PRIVATE uint32_t address_of_build(cc::Context *c, uint32_t n, uint32_t loc)
{
    uint32_t r;
    cc::ast_qualified_type t = AST_NODE(n)->ty;

    if (AST_NODE(n)->op == cc::AST_NODE_INDEX && AST_NODE(n)->aux == 1)
        cc::report_error(c, loc, "address of vector element requested");
    if (cc::node_bitfield(c, n))
        cc::report_error(c, loc, "address of bit-field requested");
    if (!(AST_NODE(n)->flags & cc::AST_NODE_FLAG_LVALUE) &&
        AST_TYPE_KIND(c, t) != cc::AST_TYPE_FUNCTION &&
        AST_NODE(n)->op != cc::AST_NODE_COMPOUND_LITERAL) {
        pp::diag_span sp = cc::node_range(c, n);

        cc::report(c, "error", loc, &sp, 1, nullptr, 0,
                   "cannot take the address of an rvalue of type '%s'",
                   cc::tyname(c, t));
    }
    {
        uint32_t b = n;

        while (AST_NODE(b)->op == cc::AST_NODE_MEMBER)
            b = AST_NODE(b)->a;
        if (AST_NODE(b)->op == cc::AST_NODE_VARIABLE &&
            c->syms[AST_NODE(b)->a].sc == cc::AST_STORAGE_REGISTER &&
            c->syms[AST_NODE(b)->a].kind == cc::AST_SYMBOL_VARIABLE) {
            pp::diag_span sp = cc::node_range(c, n);

            cc::report(c, "error", loc, &sp, 1, nullptr, 0,
                       "address of register variable requested");
        }
    }
    cc::symbol_mark_address_taken(c, n);
    r = cc::node_new(c, cc::AST_NODE_ADDRESS, cc::type_pointer(c, t), loc);
    AST_NODE(r)->a = n;
    return r;
}

/* ---------------- expressions: primary and postfix ---------------- */

static uint32_t generic_selection_parse(cc::Context *c, uint32_t loc)
{
    uint32_t ctl, chosen = 0, def = 0;
    cc::ast_qualified_type ct;
    uint32_t open = cc::token_expect_left_paren(c);

    c->unevaluated++;
    ctl = cc::conversion_decay(c, cc::assignment_parse(c));
    c->unevaluated--;
    ct = AST_QUALIFIED_TYPE_UNQUALIFIED(
        AST_NODE(ctl)->ty); /* lvalue conversion: no qualifiers, no promotion */
    while (cc::token_accept(c, lex::LEX_TOKEN_COMMA)) {
        uint32_t e;

        if (cc::token_is_keyword(c, cc::KW_default)) {
            cc::next(c);
            cc::token_expect(c, lex::LEX_TOKEN_COLON, "':'");
            e = cc::assignment_parse(c);
            def = e;
        } else {
            cc::ast_qualified_type t = cc::type_name_parse(c);

            cc::token_expect(c, lex::LEX_TOKEN_COLON, "':'");
            e = cc::assignment_parse(c);
            if (!chosen &&
                cc::type_is_compatible(c, AST_QUALIFIED_TYPE_UNQUALIFIED(t),
                                       ct) &&
                AST_QUALIFIED_TYPE_QUALIFIERS(t) == 0)
                chosen = e;
        }
    }
    cc::token_expect_match(c, lex::LEX_TOKEN_RIGHT_PAREN, open);
    if (!chosen)
        chosen = def;
    if (!chosen) {
        pp::diag_span r = cc::node_range(c, ctl);

        if (!AST_NODE_IS_ERROR(
                ctl)) /* (clang: nothing more for an invalid operand; the result is invalid) */
            cc::report(
                c, "error", AST_NODE(ctl)->loc, &r, 1, nullptr, 0,
                "controlling expression type '%s' not compatible with any "
                "generic association type",
                cc::tyname(c, ct));
        return cc::node_error_new(c, loc);
    }
    return chosen;
}

static uint32_t function_name_build(cc::Context *c, uint32_t loc)
{
    const cc::sym *f;
    if (c->fn) {
        f = &c->syms[c->fn];
    } else {
        f = nullptr;
    }
    int len = 0;
    const char *s;
    if (f) {
        s = cc::identifier_name(f->name, &len);
    } else {
        s = "";
    }
    char *buf =
        static_cast<char *>(cc::heap_allocate(c, static_cast<size_t>(len) + 1));
    uint32_t si = c->nstr++, n;

    memcpy(buf, s, static_cast<size_t>(len));
    buf[len] = 0;
    c->strs[si] =
        VCC_LITERAL(cstr, buf, (uint32_t)len + 1, 1, lex::LEX_TOKEN_STRING);
    n = cc::node_new(c, cc::AST_NODE_STRING,
                     cc::type_array(c,
                                    AST_QUALIFIED_TYPE(cc::AST_TYPE_CHAR,
                                                       cc::AST_QUALIFIER_CONST),
                                    static_cast<uint64_t>(len) + 1, 0),
                     loc);
    AST_NODE(n)->a = si;
    AST_NODE(n)->flags = cc::AST_NODE_FLAG_LVALUE;
    return n;
}

static __attribute__((noinline, cold, noreturn)) void
primary_invalid_report(cc::Context *c, const pp::ptok *t)
{
    cc::report_fatal(c, t->loc, "expected expression");
}

/* a name bound to s (already consumed) */
static inline __attribute__((always_inline)) uint32_t
primary_symbol_build(cc::Context *c, uint32_t s, uint32_t id, uint32_t loc)
{
    cc::sym *y = &c->syms[s];

    if ((y->flags & cc::AST_SYMBOL_FLAG_DEPRECATED) &&
        !(y->flags & cc::AST_SYMBOL_FLAG_OVERLOAD))
        [[unlikely]] { /* an overload set: the member a call picks */
        cc::deprecated_use_report(c, loc, id, &c->attr[y->attrs], y->loc);
        y = &c->syms[s];
    }
    if (y->kind == cc::AST_SYMBOL_ENUMERATOR) {
        uint32_t n = cc::node_integer_new(
            c, cc::constant_truncate(c, y->val, y->ty), y->ty, loc);

        if (AST_NODE(n)->op == cc::AST_NODE_NUMBER)
            AST_NODE(n)->aux |= cc::AST_NUMBER_ENUMERATOR;
        return n;
    }
    if (y->kind == cc::AST_SYMBOL_BODY_ARGUMENT) [[unlikely]] {
        /* a builtin body's parameter: a copy of the argument's node */
        uint32_t n = cc::node_new(c, cc::AST_NODE_NONE, y->ty, loc);

        *AST_NODE(n) = *AST_NODE(y->body);
        return n;
    }
    if (y->kind == cc::AST_SYMBOL_TYPEDEF) [[unlikely]]
        cc::report_fatal(c, loc,
                         "unexpected type name '%.*s': expected expression",
                         CC_IDENTIFIER(id));
    {
        uint32_t n = cc::node_new(c, cc::AST_NODE_VARIABLE, y->ty, loc);

        AST_NODE(n)->a = s;
        AST_NODE(n)->flags =
            y->kind == cc::AST_SYMBOL_VARIABLE ? cc::AST_NODE_FLAG_LVALUE : 0;
        if (y->flags & cc::AST_SYMBOL_FLAG_INVALID) [[unlikely]]
            AST_NODE(n)->flags |= cc::AST_NODE_FLAG_ERROR;
        /* (clang: a function's references from its own body do not use it) */
        if ((!c->unevaluated || c->bcp) &&
            !((y->flags & cc::AST_SYMBOL_FLAG_OVERLOAD) &&
              cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN)) &&
            s != c->fn)
            y->flags |= cc::AST_SYMBOL_FLAG_USED;
        if (y->flags & cc::AST_SYMBOL_FLAG_UNINITIALIZED_PENDING) [[unlikely]] {
            if (cc::tok(c)->kind == lex::LEX_TOKEN_PERIOD)
                y->flags &= static_cast<uint32_t>(
                    ~cc::
                        AST_SYMBOL_FLAG_UNINITIALIZED_PENDING); /* s.m: initializes it for the analysis */
            else if (cc::tok(c)->kind != lex::LEX_TOKEN_EQUAL) {
                y->flags &= static_cast<uint32_t>(
                    ~cc::AST_SYMBOL_FLAG_UNINITIALIZED_PENDING);
                c->uv_any |=
                    4; /* read (or &) before any assignment: run the analysis */
            } else if (!cc::uninitialized_is_assigned_deeper(c, s))
                c->uv_asg = s;
            /* cleared after the right side */ /* (an assignment in a nested branch keeps it: -Wsometimes-uninitialized) */
        }
        y->flags |= cc::AST_SYMBOL_FLAG_REFERENCED;
        y->nref += y->nref != 0xffff;
        if (y->next && y->depth) [[unlikely]]
            c->syms[y->next].flags |= cc::
                AST_SYMBOL_FLAG_REFERENCED; /* a block-scope extern: the global */
        return n;
    }
}

/* keywords that start a primary expression (the current token) */
static __attribute__((noinline)) uint32_t primary_keyword_parse(cc::Context *c,
                                                                int kw,
                                                                uint32_t loc)
{
    if (kw == cc::KW___builtin_bit_cast) {
        cc::next(c);
        return cc::bit_cast_build(c, loc);
    }
    if (kw == cc::KW__Generic) {
        cc::next(c);
        return cc::generic_selection_parse(c, loc);
    }
    if (kw == cc::KW___builtin_va_arg) {
        static const cc::Builtin va = {.name = "__builtin_va_arg",
                                       .id = cc::CC_BUILTIN_VA_ARG,
                                       .flags = 0,
                                       .sig = "v"};

        cc::next(c);
        return cc::builtin_call_build(c, &va, loc);
    }
    if (kw == cc::KW___builtin_offsetof) {
        cc::next(c);
        return cc::builtin_offsetof_build(c, loc);
    }
    if (kw == cc::KW___builtin_types_compatible_p) {
        static const cc::Builtin tc = {.name = "",
                                       .id = cc::CC_BUILTIN_TYPES_COMPATIBLE,
                                       .flags = 1,
                                       .sig = "i"};

        cc::next(c);
        return cc::builtin_call_build(c, &tc, loc);
    }
    if (kw == cc::KW_true ||
        kw == cc::KW_false) { /* C23: constants of type bool */
        cc::next(c);
        return cc::node_integer_new(c, kw == cc::KW_true,
                                    cc::type_basic(cc::AST_TYPE_BOOL), loc);
    }
    if (kw ==
        cc::KW_nullptr) { /* C23: a null pointer constant (nullptr_t is void * here) */
        cc::next(c);
        return cc::cast_insert(
            c,
            cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc),
            cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_VOID)),
            cc::AST_CAST_NULL_POINTER);
    }
    if (kw == cc::KW___builtin_shufflevector ||
        kw == cc::KW___builtin_convertvector) {
        cc::next(c);
        return cc::builtin_vector_build(c, kw == cc::KW___builtin_shufflevector,
                                        loc);
    }
    if (kw == cc::KW___builtin_choose_expr) {
        static const cc::Builtin ch = {.name = "",
                                       .id = cc::CC_BUILTIN_CHOOSE_EXPR,
                                       .flags = 1,
                                       .sig = "i"};

        cc::next(c);
        return cc::builtin_call_build(c, &ch, loc);
    }
    cc::primary_invalid_report(c, cc::tok(c));
}

/* C99: a call to an undeclared function; for one a standard header declares (POSIX's write,
   open, ...) vcc adds where it is, as help with the #include fix-it */
static __attribute__((cold, noinline)) void
primary_implicit_call_report(cc::Context *c, uint32_t id, uint32_t loc)
{
    const char *h = cc::library_header(c, id);
    pp::diag_record *d;

    pp::diag_report_site_pc = port::return_address();
    cc::report_error_limit(c), c->errors++, c->ndiag++;
    d = pp::diag_record_begin(
        c->p, pp::DIAG_LEVEL_ERROR, loc,
        "call to undeclared function '%.*s'; ISO C99 and later do not support "
        "implicit function declarations",
        CC_IDENTIFIER(id));
    pp::diag_record_flag_set(d, "implicit-function-declaration");
    cc::typo_c23_word_help(c, d, id);
    if (h) {
        pp::diag_record_help_set(c->p, d, "'%.*s' is declared in <%s>",
                                 CC_IDENTIFIER(id), h);
        cc::library_include_fixit(c, d, loc, h);
    }
    pp::diag_record_emit(c->p, d);
}

/* an identifier without a binding (already consumed): builtins, __func__, errors */
static __attribute__((noinline)) uint32_t primary_unbound_parse(cc::Context *c,
                                                                uint32_t id,
                                                                uint32_t loc)
{
    {
        const cc::Builtin *b = cc::builtin_lookup(id);

        /* (an x86 builtin elsewhere: unknown, as clang) */
        if (b && !CC_X86_64(c) && !strncmp(b->name, "__builtin_ia32_", 15))
            b = nullptr;
        /* (an arm builtin on x86-64 too) */
        if (b && CC_X86_64(c) && !strncmp(b->name, "__builtin_arm_", 14))
            b = nullptr;
        if (b && cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN))
            return cc::builtin_call_build(c, b, loc);
    }
    if (id == c->id_func || id == c->id_FUNCTION || id == c->id_PRETTY)
        return cc::function_name_build(c, loc);
    {
        uint32_t s;
        if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN)) {
            s = cc::library_builtin_declare(c, id, loc);
        } else {
            s = 0;
        }

        if (s)
            return cc::primary_symbol_build(c, s, id, loc);
    }
    if (cc::token_is(c, lex::LEX_TOKEN_LEFT_PAREN)) {
        uint32_t ls = cc::library_function_declare(c, id, loc);
        cc::ast_qualified_type lt;

        if (ls) {
            uint32_t n =
                cc::node_new(c, cc::AST_NODE_VARIABLE, c->syms[ls].ty, loc);

            AST_NODE(n)->a = ls;
            c->syms[ls].flags |= cc::AST_SYMBOL_FLAG_USED;
            return n;
        }
        /* x86-64: clang declares __rdtsc itself, with no header */
        if (CC_X86_64(c) && cc::identifier_length(id) == 7 &&
            !memcmp(cc::identifier_string(id), "__rdtsc", 7)) {
            cc::DeclarationSpecifiers ds = {
                .ty = cc::builtin_signature_type(c, 'W'),
                .sc = cc::AST_STORAGE_EXTERN,
                .loc = loc};
            cc::Declarator d = {.name = id, .loc = loc};
            uint32_t fs = cc::declaration_bind(
                c, &ds, &d, cc::builtin_signature_function_type(c, "W"),
                c->depth == 0);
            uint32_t n =
                cc::node_new(c, cc::AST_NODE_VARIABLE, c->syms[fs].ty, loc);

            AST_NODE(n)->a = fs;
            c->syms[fs].flags |= cc::AST_SYMBOL_FLAG_USED;
            return n;
        }
        if (cc::builtin_stub_known(c, id)) {
            cc::IdList args;
            cc::report_error(c, loc, "builtin '%.*s' is not implemented",
                             CC_IDENTIFIER(id));
            cc::builtin_arguments_parse(c, &args);
            return cc::node_error_new(c, loc);
        }
        lt = cc::library_implicit_type(c, id);
        if (!c->o->implicit_fn && lt)
            cc::report_error(
                c, loc,
                "call to undeclared library function '%.*s' with type '%s'; "
                "ISO C99 and later do not support implicit function "
                "declarations [-Wimplicit-function-declaration]",
                CC_IDENTIFIER(id), cc::tyname(c, lt));
        else if (!c->o->implicit_fn)
            cc::primary_implicit_call_report(c, id, loc);
        if (cc::identifier_length(id) == 6 &&
            !memcmp(cc::identifier_string(id), "alloca", 6)) {
            /* clang: an implicitly declared library builtin is the builtin */
            uint32_t bid = common::intern_find(
                "__builtin_alloca", 16,
                common::intern_hash("__builtin_alloca", 16));
            const cc::Builtin *b;
            if (bid) {
                b = cc::builtin_lookup(bid);
            } else {
                b = nullptr;
            }

            if (b)
                return cc::builtin_call_build(c, b, loc);
        }
        {
            /* clang: a library function gets its library type (asin(x) is a double) */
            uint32_t fs;
            if (lt) {
                fs = cc::library_implicit_declare(c, id, loc, lt);
            } else {
                fs = cc::implicit_function_declare(c, id, loc);
            }
            uint32_t n =
                cc::node_new(c, cc::AST_NODE_VARIABLE, c->syms[fs].ty, loc);

            AST_NODE(n)->a = fs;
            c->syms[fs].flags |= cc::AST_SYMBOL_FLAG_USED;
            return n;
        }
    }
    {
        uint32_t s = cc::undeclared_report(c, "use of undeclared identifier",
                                           id, loc, false, 0, nullptr);

        if (s)
            return cc::primary_symbol_build(
                c, s, id, loc); /* clang recovers with the correction */
    }
    {
        uint32_t n =
            cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc);

        AST_NODE(n)->flags |=
            cc::AST_NODE_FLAG_ERROR | cc::AST_NODE_FLAG_LVALUE;
        return n;
    }
}

static __attribute__((noinline)) uint32_t
statement_expression_parse(cc::Context *c, uint32_t loc)
{
    cc::ast_qualified_type last = cc::type_basic(cc::AST_TYPE_VOID);
    uint32_t b, n;

    if (!c->fn)
        cc::report_error(c, loc,
                         "statement expression not allowed at file scope");
    c->in_stmtexpr++;
    bool fh = c->for_head;

    c->for_head = false;
    b = cc::compound_statement_parse(c, &last);
    c->for_head = fh;
    c->in_stmtexpr--;
    cc::token_expect_match(c, lex::LEX_TOKEN_RIGHT_PAREN, loc);
    n = cc::node_new(c, cc::AST_NODE_STATEMENT_EXPRESSION, last, loc);
    AST_NODE(n)->a = b;
    if (!c->in_stmtexpr)
        cc::unused_result_check(c, n,
                                false); /* the statements before the value */
    return n;
}

/* ( expression ) or a GNU statement expression; '(' (at loc) is consumed */
CC_PRIVATE uint32_t parenthesized_parse(cc::Context *c, uint32_t loc)
{
    uint32_t n;

    if (cc::token_is(c, lex::LEX_TOKEN_LEFT_BRACE)) {
        static const char *const g[] = {"gnu-statement-expression", "gnu",
                                        "pedantic", nullptr};
        bool mac = cc::tok(c)->flags & pp::PP_TOKEN_FLAG_FROM_MACRO;

        if (c->in_body) [[unlikely]] {
            /* (a builtin's body is vcc's own text: no extension to report) */
        } else if (!(c->prevflags & pp::PP_TOKEN_FLAG_FROM_MACRO))
            CC_REPORT_EXTENSION(c, "gnu-statement-expression",
                                cc::warning_group_gnu, cc::tok(c)->loc,
                                "use of GNU statement expression extension");
        else if (cc::extension_is_enabled(
                     c, "gnu-statement-expression-from-macro-expansion", g))
            [[unlikely]] {
            c->dms =
                "{"; /* (clang: the '(' from a macro; the caret at the invocation) */
            cc::report_extension(
                c, "gnu-statement-expression-from-macro-expansion", g,
                cc::tok(c)->loc,
                "use of GNU statement expression extension "
                "from macro expansion");
        }
        n = cc::statement_expression_parse(c, loc);
        if (mac)
            AST_NODE(n)->flags |=
                cc::AST_NODE_FLAG_FROM_MACRO; /* (no -Wunused-value) */
        return n;
    }
    n = cc::expr(c);
    if (cc::token_is(c, lex::LEX_TOKEN_RIGHT_PAREN) && !AST_NODE_IS_ERROR(n))
        [[likely]] {
        /* the parentheses around it, as distances (no location fix-up in the caches) */
        uint32_t b = c->span[n].e ? c->span[n].b : AST_NODE(n)->loc,
                 e = c->span[n].e ? c->span[n].e : AST_NODE(n)->loc,
                 rp = cc::tok(c)->loc;

        if (b >= loc && b - loc < 65536 && rp >= e && rp - e < 65536)
            c->paren[n] = VCC_LITERAL(struct cc::NodeParentheses,
                                      (uint16_t)(b - loc), (uint16_t)(rp - e));
    }
    cc::token_expect_close(c, lex::LEX_TOKEN_RIGHT_PAREN, loc, n);
    AST_NODE(n)->flags |= cc::AST_NODE_FLAG_PARENTHESIZED;
    return n;
}
static uint32_t primary_parse(cc::Context *c)
{
    pp::ptok *t = cc::tok(c);
    uint32_t loc = t->loc;

    switch (t->kind) {
    case lex::LEX_TOKEN_NUMBER: {
        uint32_t n = cc::literal_number_parse(c, t);

        cc::next(c);
        return n;
    }
    case lex::LEX_TOKEN_CHARACTER:
    case lex::LEX_TOKEN_WIDE_CHARACTER:
    case lex::LEX_TOKEN_UTF8_CHARACTER:
    case lex::LEX_TOKEN_UTF16_CHARACTER:
    case lex::LEX_TOKEN_UTF32_CHARACTER:
        return cc::literal_character_build(c);
    case lex::LEX_TOKEN_STRING:
    case lex::LEX_TOKEN_WIDE_STRING:
    case lex::LEX_TOKEN_UTF8_STRING:
    case lex::LEX_TOKEN_UTF16_STRING:
    case lex::LEX_TOKEN_UTF32_STRING:
        return cc::literal_string_parse(c);
    case lex::LEX_TOKEN_LEFT_PAREN:
        cc::next(c);
        return cc::parenthesized_parse(c, loc);
    case lex::LEX_TOKEN_IDENTIFIER: {
        uint32_t id = t->id, s;
        int kw = cc::token_keyword(t);

        if (kw) [[unlikely]]
            return cc::primary_keyword_parse(c, kw, loc);
        if (c->o->std == 23 && cc::identifier_length(id) == 2 &&
            !memcmp(cc::identifier_string(id), "u8", 2)) [[unlikely]] {
            /* C23 u8'a': the lexer gives u8 and 'a' (C17 tokens) */
            pp::ptok *q = cc::token_peek(c, 1);

            if (q->kind == lex::LEX_TOKEN_CHARACTER && q->loc == loc + 2) {
                cc::next(c);
                cc::tok(c)->kind = lex::LEX_TOKEN_UTF8_CHARACTER,
                cc::tok(c)->loc = loc;
                return cc::literal_character_build(c);
            }
        }
        s = cc::symbol_lookup(c, id);
#ifdef VCC_REFACTOR
        if (c->o->refactor && s) [[unlikely]]
            pp::pp_refactor_binding(c->p, c->o->outfd, 'R', loc, c->syms[s].loc,
                                    id,
                                    t->flags & pp::PP_TOKEN_FLAG_FROM_MACRO);
#endif
        cc::next(c);
        if (s) [[likely]]
            return cc::primary_symbol_build(c, s, id, loc);
        return cc::primary_unbound_parse(c, id, loc);
    }
    default:
        cc::primary_invalid_report(c, t);
    }
}

CC_PRIVATE uint32_t primary_postfix_parse(cc::Context *c, uint32_t begin)
{
    uint32_t n = cc::primary_parse(c);

    cc::node_span_set(c, n, begin);
    if (cc::token_starts_postfix(cc::tok(c)->kind)) {
        n = cc::postfix_operators_parse(c, n);
        cc::node_span_set(c, n, begin);
    }
    return n;
}

/* overloadable: how well argument n converts to parameter type p (clang's C ranks:
   0 exact, 1 qualification, 2 promotion, 3 conversion, 4 incompatible pointer, 5 ellipsis;
   -1 not viable) */
static int overload_rank(cc::Context *c, uint32_t n, cc::ast_qualified_type p)
{
    cc::ast_qualified_type a =
        AST_QUALIFIED_TYPE_UNQUALIFIED(cc::canon(c, AST_NODE(n)->ty));
    int ak, pk;

    p = AST_QUALIFIED_TYPE_UNQUALIFIED(cc::canon(c, p));
    if (cc::type_is_array(c, a))
        a = cc::type_pointer(c, AST_TYPE(c, a)->base);
    else if (cc::type_is_function(c, a))
        a = cc::type_pointer(c, a);
    if (cc::type_is_compatible(c, a, p))
        return 0;
    ak = AST_TYPE_KIND(c, a), pk = AST_TYPE_KIND(c, p);
    if (ak == cc::AST_TYPE_POINTER && pk == cc::AST_TYPE_POINTER) {
        cc::ast_qualified_type ea = AST_TYPE(c, a)->base,
                               ep = AST_TYPE(c, p)->base;

        if (cc::type_is_compatible(c, AST_QUALIFIED_TYPE_UNQUALIFIED(ea),
                                   AST_QUALIFIED_TYPE_UNQUALIFIED(ep))) {
            if ((AST_QUALIFIED_TYPE_QUALIFIERS(ep) &
                 AST_QUALIFIED_TYPE_QUALIFIERS(ea)) ==
                AST_QUALIFIED_TYPE_QUALIFIERS(ea)) {
                return 1;
            } else {
                return 4;
            }
        }
        if ((cc::type_is_void(c, ea) || cc::type_is_void(c, ep)) &&
            (AST_QUALIFIED_TYPE_QUALIFIERS(ep) &
             AST_QUALIFIED_TYPE_QUALIFIERS(ea)) ==
                AST_QUALIFIED_TYPE_QUALIFIERS(ea))
            return 3;
        return 4;
    }
    if (cc::type_is_arithmetic(c, a) && cc::type_is_arithmetic(c, p)) {
        if (AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_promote(c, a)) == p ||
            (ak == cc::AST_TYPE_FLOAT && pk == cc::AST_TYPE_DOUBLE))
            return 2;
        return 3;
    }
    if (pk == cc::AST_TYPE_POINTER &&
        cc::expression_is_null_pointer_constant(c, n))
        return 3;
    if (pk == cc::AST_TYPE_BOOL && ak == cc::AST_TYPE_POINTER)
        return 3;
    return -1;
}

/* the member of fn's overload set that a call with args selects */
CC_PRIVATE __attribute__((noinline)) uint32_t overload_pick(
    cc::Context *c, uint32_t head, const cc::IdList *args, uint32_t loc)
{
    uint32_t best = 0, nbest = 0;
    std::array<int, 64> br;

    for (uint32_t s = head; s; s = c->syms[s].ovl) {
        const cc::ctype *f = AST_TYPE(c, c->syms[s].ty);
        std::array<int, 64> r;
        bool ok = args->n <= 64 &&
                  (args->n == f->n ||
                   (args->n > f->n && (f->flags & cc::AST_TYPE_FLAG_VARIADIC)));
        bool better = false, worse = false;

        for (uint32_t i = 0; ok && i < args->n; i++) {
            if (i < f->n) {
                r[i] = cc::overload_rank(c, args->v[i], c->params[f->aux + i]);
            } else {
                r[i] = 5;
            }
            ok = r[i] >= 0;
        }
        if (!ok)
            continue;
        if (!best) {
            best = s, nbest = 1;
            memcpy(br.data(), r.data(), args->n * sizeof(int));
            continue;
        }
        for (uint32_t i = 0; i < args->n; i++)
            better |= r[i]<br[i], worse |= r[i]> br[i];
        if (better && !worse) {
            best = s, nbest = 1;
            memcpy(br.data(), r.data(), args->n * sizeof(int));
        } else if (better == worse) {
            nbest++;
        }
    }
    if (!best) {
        cc::report_error(c, loc, "no matching function for call to '%.*s'",
                         CC_IDENTIFIER(c->syms[head].name));
        return head;
    }
    if (nbest > 1)
        cc::report_error(c, loc, "call to '%.*s' is ambiguous",
                         CC_IDENTIFIER(c->syms[head].name));
    return best;
}

/* the postfix operators after an error node: parsed, nothing more said */
static __attribute__((noinline, cold)) uint32_t
postfix_error_parse(cc::Context *c, uint32_t n)
{
    for (;;) {
        switch (cc::tok(c)->kind) {
        case lex::LEX_TOKEN_LEFT_SQUARE:
            cc::next(c);
            cc::expr(c);
            cc::token_expect(c, lex::LEX_TOKEN_RIGHT_SQUARE, "']'");
            break;
        case lex::LEX_TOKEN_LEFT_PAREN: {
            cc::IdList args;

            cc::builtin_arguments_parse(c, &args);
            break;
        }
        case lex::LEX_TOKEN_PERIOD:
        case lex::LEX_TOKEN_ARROW:
            cc::next(c);
            if (!cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER))
                cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
            cc::next(c);
            break;
        case lex::LEX_TOKEN_PLUS_PLUS:
        case lex::LEX_TOKEN_MINUS_MINUS:
            cc::next(c);
            break;
        default: /* an error node of no type a conversion would look at (decay drops the flag) */
            return cc::node_error_new(c, AST_NODE(n)->loc);
        }
    }
}

CC_PRIVATE __attribute__((noinline)) uint32_t
postfix_operators_parse(cc::Context *c, uint32_t n)
{
    uint32_t b0;
    if (c->span[n].e) {
        b0 = c->span[n].b;
    } else {
        b0 = AST_NODE(n)->loc;
    }

    for (;; cc::node_span_set(c, n, b0)) {
        uint32_t loc = cc::tok(c)->loc;

        if (AST_NODE_IS_ERROR(n)) [[unlikely]]
            return cc::postfix_error_parse(c, n);
        switch (cc::tok(c)->kind) {
        case lex::LEX_TOKEN_LEFT_SQUARE: {
            uint32_t ix, r;
            cc::ast_qualified_type at, it;
            cc::ast_qualified_type vector_type;
            if (cc::type_is_vector(c, AST_NODE(n)->ty)) {
                vector_type = AST_NODE(n)->ty;
            } else {
                vector_type = 0;
            }

            cc::next(c);
            ix = cc::expr(c);
            cc::token_expect(c, lex::LEX_TOKEN_RIGHT_SQUARE, "']'");
            if (AST_NODE_IS_ERROR(ix)) [[unlikely]] {
                n = cc::node_error_new(c, loc);
                continue;
            }
            if (cc::type_is_vector(c, AST_NODE(n)->ty) &&
                (AST_NODE(n)->flags & cc::AST_NODE_FLAG_LVALUE)) {
                /* v[i]: lane i of the vector object */
                cc::ast_qualified_type et = AST_QUALIFIED_TYPE(
                    AST_QUALIFIED_TYPE_INDEX(
                        AST_TYPE(c, AST_NODE(n)->ty)->base),
                    AST_QUALIFIED_TYPE_QUALIFIERS(AST_NODE(n)->ty));

                n = cc::cast_insert(c, cc::address_of_build(c, n, loc),
                                    cc::type_pointer(c, et),
                                    cc::AST_CAST_POINTER_TO_POINTER);
            } else if (cc::type_is_vector(c, AST_NODE(n)->ty)) {
                n = cc::cast_insert(
                    c, cc::node_rvalue(c, n),
                    cc::type_pointer(c, AST_TYPE(c, AST_NODE(n)->ty)->base),
                    cc::AST_CAST_VECTOR_ADDRESS);
            }
            n = cc::node_rvalue(c, n), ix = cc::node_rvalue(c, ix);
            at = AST_NODE(n)->ty, it = AST_NODE(ix)->ty;
            if (!cc::type_is_pointer(c, at) && cc::type_is_pointer(c, it)) {
                uint32_t t = n;

                n = ix, ix = t;
                at = AST_NODE(n)->ty, it = AST_NODE(ix)->ty;
            }
            if (!cc::type_is_pointer(c, at) || !cc::type_is_integer(c, it)) {
                std::array<pp::diag_span, 2> r4 = {cc::node_range(c, n),
                                                   cc::node_range(c, ix)};

                if (!cc::type_is_pointer(c, at))
                    cc::report(c, "error", loc, r4.data(), 2, nullptr, 0,
                               "subscripted value is not an array, pointer, or "
                               "vector");
                else
                    cc::report(c, "error", loc, r4.data(), 2, nullptr, 0,
                               "array subscript is not an integer");
                n = cc::node_error_new(c, loc);
                continue;
            }
            if (cc::type_is_function(c, AST_TYPE(c, at)->base)) {
                pp::diag_span r3 = cc::node_range(c, n);

                cc::report(c, "error", r3.b, &r3, 1, nullptr, 0,
                           "subscript of pointer to function type '%s'",
                           cc::tyname(c, AST_TYPE(c, at)->base));
                n = cc::node_error_new(c, loc);
                continue;
            }
            if (!cc::type_is_void(c, AST_TYPE(c, at)->base) &&
                !cc::type_complete(c, AST_TYPE(c, at)->base)) {
                pp::diag_span r2 = cc::node_range(c, n);

                cc::report(c, "error", loc, &r2, 1, nullptr, 0,
                           "subscript of pointer to incomplete type '%s'",
                           cc::tyname(c, AST_TYPE(c, at)->base));
                cc::report_forward_note(c, AST_TYPE(c, at)->base);
                n = cc::node_error_new(c, loc);
                continue;
            }
            if (AST_TYPE_KIND(c, AST_TYPE(c, at)->base) ==
                cc::AST_TYPE_SVE_BUILTIN)
                cc::pointer_void_arithmetic_check(c, at, loc, false);
            r = cc::node_new_operands(
                c, cc::AST_NODE_INDEX, AST_TYPE(c, at)->base, loc, n,
                cc::conversion_apply(c, ix, c->t_ptrdiff));
            AST_NODE(r)->flags = cc::AST_NODE_FLAG_LVALUE;
            AST_NODE(r)->c = vector_type;
            if (vector_type && cc::type_is_bool_vector(c, vector_type))
                AST_NODE(r)->aux = 1;
            n = r;
            continue;
        }
        case lex::LEX_TOKEN_LEFT_PAREN:
            n = cc::call(c, n, loc);
            continue;
        case lex::LEX_TOKEN_PERIOD:
            cc::next(c);
            if (!cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER))
                cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
            {
                uint32_t id = cc::tok(c)->id, nloc = cc::tok(c)->loc;

                if (c->field_uses) [[unlikely]]
                    cc::field_uses_name_keep(c);
                cc::next(c);
                if (cc::type_is_vector(c, AST_NODE(n)->ty) &&
                    AST_TYPE(c, AST_NODE(n)->ty)->ext) {
                    uint32_t b;
                    if (c->span[n].e) {
                        b = c->span[n].b;
                    } else {
                        b = AST_NODE(n)->loc;
                    }

                    n = cc::vector_swizzle_build(c, n, id, loc);
                    (void)nloc;
                    cc::node_span_set(c, n, b);
                    continue;
                }
                if (cc::type_is_pointer(c, AST_NODE(n)->ty) &&
                    cc::type_is_record(c, AST_TYPE(c, AST_NODE(n)->ty)->base)) {
                    /* clang: fix-it '->', then go on as if it were there */
                    pp::diag_span r = cc::node_range(c, n);
                    pp::diag_fixit fx = {.b = loc,
                                         .e = loc + 1,
                                         .s = "->",
                                         .app = pp::DIAG_APPLICABILITY_MACHINE};
                    pp::diag_span b = c->span[n];

                    c->dms = ".";
                    cc::report(
                        c, "error", loc, &r, 1, &fx, 1,
                        "member reference type '%s' is a pointer; did you "
                        "mean to use '->'?",
                        cc::tyname(c, AST_NODE(n)->ty));
                    n = cc::dereference_build(c, n, loc);
                    if (b.e && !c->span[n].e)
                        c->span[n] = b;
                }
                n = cc::member(c, n, id, loc);
                if (c->field_uses) [[unlikely]]
                    cc::field_uses_member(c, n, id);
            }
            continue;
        case lex::LEX_TOKEN_ARROW:
            cc::next(c);
            if (!cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER))
                cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
            {
                uint32_t id = cc::tok(c)->id;

                if (c->field_uses) [[unlikely]]
                    cc::field_uses_name_keep(c);
                cc::next(c);
                if (cc::type_is_record(c, AST_NODE(n)->ty)) {
                    /* clang: fix-it '.', then go on as if it were there */
                    std::array<pp::diag_span, 2> r = {cc::node_range(c, n),
                                                      {.b = loc, .e = loc + 2}};
                    pp::diag_fixit fx = {.b = loc,
                                         .e = loc + 2,
                                         .s = ".",
                                         .app = pp::DIAG_APPLICABILITY_MACHINE};

                    c->dms = "->";
                    cc::report(
                        c, "error", loc, r.data(), 2, &fx, 1,
                        "member reference type '%s' is not a pointer; did "
                        "you mean to use '.'?",
                        cc::tyname(c, AST_NODE(n)->ty));
                    n = cc::member(c, n, id, loc);
                } else {
                    pp::diag_span b = c->span[n];

                    n = cc::dereference_build(c, n, loc);
                    if (b.e && !c->span[n].e)
                        c->span[n] = b;
                    n = cc::member(c, n, id, loc);
                }
                if (c->field_uses) [[unlikely]]
                    cc::field_uses_member(c, n, id);
            }
            continue;
        case lex::LEX_TOKEN_PLUS_PLUS:
        case lex::LEX_TOKEN_MINUS_MINUS: {
            int op;
            if (cc::tok(c)->kind == lex::LEX_TOKEN_PLUS_PLUS) {
                op = cc::AST_NODE_POST_INCREMENT;
            } else {
                op = cc::AST_NODE_POST_DECREMENT;
            }
            uint32_t r;

            cc::next(c);
            cc::node_require_lvalue(c, n, loc);
            if (cc::type_is_complex(c, AST_NODE(n)->ty)) {
                n = cc::complex_increment(c, n, op, loc);
                continue;
            }
            if ((AST_TYPE(c, AST_NODE(n)->ty)->flags &
                 cc::AST_TYPE_FLAG_ATOMIC) &&
                cc::atomic_wide_type_is_wide(c, AST_NODE(n)->ty)) {
                int selected;
                if (op == cc::AST_NODE_POST_INCREMENT) {
                    selected = lex::LEX_TOKEN_PLUS;
                } else {
                    selected = lex::LEX_TOKEN_MINUS;
                }
                n = cc::atomic_wide_assignment_build(c, n, 0, selected, true,
                                                     loc);
                continue;
            }
            cc::node_require_scalar(c, n, "increment");
            if (cc::type_is_pointer(c, AST_NODE(n)->ty) &&
                AST_TYPE_KIND(c, AST_TYPE(c, AST_NODE(n)->ty)->base) ==
                    cc::AST_TYPE_SVE_BUILTIN)
                cc::pointer_void_arithmetic_check(c, AST_NODE(n)->ty, loc,
                                                  false);
            r = cc::node_new(c, op,
                             AST_QUALIFIED_TYPE_UNQUALIFIED(
                                 cc::type_unatomic(c, AST_NODE(n)->ty)),
                             loc);
            AST_NODE(r)->a = n;
            n = r;
            continue;
        }
        default:
            return n;
        }
    }
}

} // namespace cc
