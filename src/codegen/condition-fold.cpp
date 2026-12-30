/*
 * condition-fold.c: decide a condition at compile time from what the walker knows: ranges of integer
 * variables, repeated pure operands, comparisons of a value with itself, floating-point facts.
 *
 * codegen_condition_fold(e, n) returns 1 or 0 when the condition n is that constant, -1 when unknown.  It must
 * only answer when it is certain: the caller drops the code on the dead side, so a wrong answer
 * silently deletes live code.  Only pure expressions are examined (no calls, volatile reads or
 * atomics: codegen_expression_is_same_pure, irange), within the limits of the types (trange).  Called by the shared walker
 * (walk/expression.c) and by arm64's direct emitter (arch/a64/codegen/); it reads the unit's
 * floating-point facts (E->ffacts) but changes nothing.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* jump to l if n's truth == jump_if; returns the constant truth or -1 */
/* e >> 0, e << 0: e */
static uint32_t codegen_expression_shift_zero_strip(cc::Unit *c, uint32_t n)
{
    while (ast_node(c, n)->op == cc::AstNodeKind::Binary &&
           (ast_node(c, n)->aux == lex::LexTokenLessLess ||
            ast_node(c, n)->aux == lex::LexTokenGreaterGreater) &&
           ast_node(c, ast_node(c, n)->b)->op == cc::AstNodeKind::Number &&
           c->ipool[ast_node(c, ast_node(c, n)->b)->a] == 0 &&
           cc::ast_type_unqualified(ast_node(c, n)->ty) ==
               cc::ast_type_unqualified(ast_node(c, ast_node(c, n)->a)->ty))
        n = ast_node(c, n)->a;
    return n;
}

/* the same value, without side effects (integer or pointer, nothing volatile) */
static bool codegen_expression_is_same_pure(cc::Unit *c, uint32_t a, uint32_t b)
{
    const cc::Node *x = nullptr, *y = nullptr;

    a = codegen_expression_shift_zero_strip(c, a),
    b = codegen_expression_shift_zero_strip(c, b);
    x = ast_node(c, a), y = ast_node(c, b);
    if (x->op != y->op ||
        cc::ast_type_unqualified(x->ty) != cc::ast_type_unqualified(y->ty) ||
        (cc::ast_type_qualifiers(x->ty) | cc::ast_type_qualifiers(y->ty)) &
            cc::AstQualifierVolatile ||
        !(codegen_type_is_integer(c, x->ty) ||
          codegen_type_is_pointer(c, x->ty)))
        return false;
    switch (x->op) {
    case cc::AstNodeKind::Variable:
        return x->a == y->a &&
               c->syms[x->a].kind == cc::AstSymbolKind::Variable &&
               !(cc::ast_type_qualifiers(c->syms[x->a].ty) &
                 cc::AstQualifierVolatile);
    case cc::AstNodeKind::Number:
        return c->ipool[x->a] == c->ipool[y->a];
    case cc::AstNodeKind::Cast:
        return x->aux == y->aux &&
               codegen_expression_is_same_pure(c, x->a, y->a);
    case cc::AstNodeKind::Binary:
        return x->aux == y->aux && !lex::token_is_comparison(x->aux) &&
               x->aux != lex::LexTokenSlash && x->aux != lex::LexTokenPercent &&
               codegen_expression_is_same_pure(c, x->a, y->a) &&
               codegen_expression_is_same_pure(c, x->b, y->b);
    default:
        break;
    }
    return false;
}

/* a comparison of two integers as the outcomes it holds for (1 <, 2 ==, 4 >) and its operands */
static int codegen_comparison_outcomes(cc::Unit *c, uint32_t n, uint32_t *l,
                                       uint32_t *r)
{
    const cc::Node *x = ast_node(c, n);
    int m = 0;

    if (x->op != cc::AstNodeKind::Binary || !lex::token_is_comparison(x->aux) ||
        codegen_type_is_float(c, ast_node(c, x->a)->ty) ||
        codegen_type_is_wide(c, ast_node(c, x->a)->ty))
        return 0;
    switch (x->aux) {
    case lex::LexTokenLess:
        m = 1;
        break;
    case lex::LexTokenEqualEqual:
        m = 2;
        break;
    case lex::LexTokenLessEqual:
        m = 3;
        break;
    case lex::LexTokenGreater:
        m = 4;
        break;
    case lex::LexTokenExclamationEqual:
        m = 5;
        break;
    default:
        m = 6;
        break;
    }
    *l = x->a, *r = x->b;
    return m;
}

/* the values of an integer type */
static bool codegen_type_range(cc::Unit *c, cc::AstQualifiedType t, I128 *lo,
                               I128 *hi)
{
    uint64_t sz = 0;

    if (!codegen_type_is_integer(c, t) || codegen_type_is_wide(c, t) ||
        ast_type_kind(c, t) == cc::AstTypeKind::Bool)
        return false;
    sz = codegen_type_size(c, t) * 8;
    if (codegen_type_is_signed(c, t))
        *lo = -(static_cast<I128>(1) << (sz - 1)),
        *hi = (static_cast<I128>(1) << (sz - 1)) - 1;
    else
        *lo = 0, *hi = (static_cast<I128>(1) << sz) - 1;
    return true;
}

/* an interval holding every value of pure integer expression n, with variable s in [slo, shi] */
static bool codegen_expression_range(cc::Unit *c, uint32_t n, uint32_t s,
                                     I128 slo, I128 shi, I128 *lo, I128 *hi)
{
    const cc::Node *x = ast_node(c, n);
    I128 tlo = 0, thi = 0, alo = 0, ahi = 0, blo = 0, bhi = 0;

    cc::Value cv{};

    if (!codegen_type_range(c, x->ty, &tlo, &thi) ||
        (cc::ast_type_qualifiers(x->ty) & cc::AstQualifierVolatile))
        return false;
    if (x->op != cc::AstNodeKind::Variable && cc::eval(c, n, &cv) &&
        cv.kind == cc::ValueKind::Integer) {
        *lo = *hi = codegen_integer_truncate(c, cv.i, x->ty);
        return true;
    }
    switch (x->op) {
    case cc::AstNodeKind::Number:
        *lo = *hi = codegen_integer_truncate(c, c->ipool[x->a], x->ty);
        return true;
    case cc::AstNodeKind::Variable:
        if (x->a == s)
            *lo = slo, *hi = shi;
        else
            *lo = tlo, *hi = thi;
        return true;
    case cc::AstNodeKind::Cast:
        if (!codegen_expression_range(c, x->a, s, slo, shi, &alo, &ahi))
            return false;
        break;
    case cc::AstNodeKind::Binary:
        if ((x->aux != lex::LexTokenPlus && x->aux != lex::LexTokenMinus) ||
            !codegen_expression_range(c, x->a, s, slo, shi, &alo, &ahi) ||
            !codegen_expression_range(c, x->b, s, slo, shi, &blo, &bhi))
            return false;
        if (x->aux == lex::LexTokenPlus)
            alo += blo, ahi += bhi;
        else
            alo -= bhi, ahi -= blo;
        break;
    default:
        return false;
    }
    /* out of the type's range: anything (wraps) */
    if (alo < tlo || ahi > thi)
        alo = tlo, ahi = thi;
    *lo = alo, *hi = ahi;
    return true;
}

/* comparison n with s in [slo, shi]: 0 or 1 when the intervals decide it, -1 */
static int codegen_expression_range_compare(cc::Unit *c, uint32_t n, uint32_t s,
                                            I128 slo, I128 shi)
{
    const cc::Node *x = ast_node(c, n);
    I128 alo = 0, ahi = 0, blo = 0, bhi = 0;

    if (x->op != cc::AstNodeKind::Binary || !lex::token_is_comparison(x->aux) ||
        !codegen_expression_range(c, x->a, s, slo, shi, &alo, &ahi) ||
        !codegen_expression_range(c, x->b, s, slo, shi, &blo, &bhi))
        return -1;
    switch (x->aux) {
    case lex::LexTokenLess: {
        if (ahi < blo) {
            return 1;
        }
        if (alo >= bhi) {
            return 0;
        }
        return -1;
    }
    case lex::LexTokenLessEqual: {
        if (ahi <= blo) {
            return 1;
        }
        if (alo > bhi) {
            return 0;
        }
        return -1;
    }
    case lex::LexTokenGreater: {
        if (alo > bhi) {
            return 1;
        }
        if (ahi <= blo) {
            return 0;
        }
        return -1;
    }
    case lex::LexTokenGreaterEqual: {
        if (alo >= bhi) {
            return 1;
        }
        if (ahi < blo) {
            return 0;
        }
        return -1;
    }
    case lex::LexTokenEqualEqual: {
        if (alo == ahi && blo == bhi && alo == blo) {
            return 1;
        }
        if (ahi < blo || bhi < alo) {
            return 0;
        }
        return -1;
    }
    case lex::LexTokenExclamationEqual: {
        if (alo == ahi && blo == bhi && alo == blo) {
            return 0;
        }
        if (ahi < blo || bhi < alo) {
            return 1;
        }
        return -1;
    }
    }
    return -1;
}

/* the range of local s where comparison n (s OP constant) has truth t */
static bool codegen_comparison_variable_range(cc::Unit *c, uint32_t n, bool t,
                                              uint32_t *s, I128 *lo, I128 *hi)
{
    const cc::Node *x = ast_node(c, n);
    int op = 0;
    I128 k = 0;

    if (x->op != cc::AstNodeKind::Binary || !lex::token_is_comparison(x->aux) ||
        ast_node(c, x->a)->op != cc::AstNodeKind::Variable ||
        ast_node(c, x->b)->op != cc::AstNodeKind::Number ||
        !codegen_type_range(c, ast_node(c, x->a)->ty, lo, hi) ||
        (cc::ast_type_qualifiers(ast_node(c, x->a)->ty) &
         cc::AstQualifierVolatile) ||
        c->syms[ast_node(c, x->a)->a].kind != cc::AstSymbolKind::Variable)
        return false;
    op = x->aux, k = codegen_integer_truncate(c, c->ipool[ast_node(c, x->b)->a],
                                              ast_node(c, x->a)->ty);
    if (!t) {
        if (op == lex::LexTokenLess) {
            op = lex::LexTokenGreaterEqual;
        } else if (op == lex::LexTokenLessEqual) {
            op = lex::LexTokenGreater;
        } else if (op == lex::LexTokenGreater) {
            op = lex::LexTokenLessEqual;
        } else if (op == lex::LexTokenGreaterEqual) {
            op = lex::LexTokenLess;
        } else if (op == lex::LexTokenEqualEqual) {
            op = lex::LexTokenExclamationEqual;
        } else {
            op = lex::LexTokenEqualEqual;
        }
    }
    *s = ast_node(c, x->a)->a;
    switch (op) {
    case lex::LexTokenLess:
        *hi = k - 1;
        break;
    case lex::LexTokenLessEqual:
        *hi = k;
        break;
    case lex::LexTokenGreater:
        *lo = k + 1;
        break;
    case lex::LexTokenGreaterEqual:
        *lo = k;
        break;
    case lex::LexTokenEqualEqual:
        *lo = *hi = k;
        break;
    default:
        return false;
    }
    return *lo <= *hi;
}

/* a condition known from its form (x != x, x < y && x > y, ...): 0 or 1; -1 unknown */
/* a floating local whose every write has fact f (CODEGEN_FLOAT_FACT_NONNEGATIVE / CODEGEN_FLOAT_FACT_ZERO), or a +-0.0 constant for CODEGEN_FLOAT_FACT_ZERO */
static bool codegen_float_local_has_fact(CodegenContext *e, uint32_t n,
                                         uint8_t f)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    cc::Value cv{};

    if (x->op == cc::AstNodeKind::Variable &&
        codegen_symbol_is_local_variable(c, x->a) &&
        !(cc::ast_type_qualifiers(x->ty) & cc::AstQualifierVolatile)) {
        uint8_t g = e->unit->float_facts[x->a];

        return (g & (CodegenFloatFactSeen | CodegenFloatFactBad)) ==
                   CodegenFloatFactSeen &&
               (g & f) == f;
    }
    return f == CodegenFloatFactZero && codegen_type_is_float(c, x->ty) &&
           cc::eval(c, n, &cv) && cv.kind == cc::ValueKind::Float &&
           (cv.ld ? !(cv.q << 1) : cv.f == 0);
}

int codegen_condition_fold(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    uint32_t l1 = 0, r1 = 0, l2 = 0, r2 = 0, s = 0;
    int m1 = 0, m2 = 0, m = 0;
    I128 lo = 0, hi = 0;

    /* a || b with b true wherever a is false (a && b: b false wherever a is true) */
    if ((x->op == cc::AstNodeKind::LogicalAnd ||
         x->op == cc::AstNodeKind::LogicalOr) &&
        codegen_comparison_variable_range(
            c, x->a, x->op == cc::AstNodeKind::LogicalAnd, &s, &lo, &hi)) {
        int k = codegen_expression_range_compare(c, x->b, s, lo, hi);

        if (x->op == cc::AstNodeKind::LogicalOr && k == 1)
            return 1;
        if (x->op == cc::AstNodeKind::LogicalAnd && k == 0)
            return 0;
    }
    if (x->op == cc::AstNodeKind::Unary && x->aux == lex::LexTokenExclamation) {
        int k = codegen_condition_fold(e, x->a);

        if (k < 0) {
            return -1;
        }
        return static_cast<int>(!k);
    }
    if (x->op == cc::AstNodeKind::LogicalAnd ||
        x->op == cc::AstNodeKind::LogicalOr) {
        m1 = codegen_comparison_outcomes(c, x->a, &l1, &r1);
        m2 = codegen_comparison_outcomes(c, x->b, &l2, &r2);
        if (!m1 || !m2)
            return -1;
        if (codegen_expression_is_same_pure(c, l1, r2) &&
            codegen_expression_is_same_pure(
                c, r1, l2)) /* swapped: < and > trade places */
            m2 = (m2 & 2) | (m2 & 1) << 2 | (m2 & 4) >> 2;
        else if (!codegen_expression_is_same_pure(c, l1, l2) ||
                 !codegen_expression_is_same_pure(c, r1, r2))
            return -1;
        if (x->op == cc::AstNodeKind::LogicalAnd) {
            m = m1 & m2;
        } else {
            m = m1 | m2;
        }
        if (m == 0) {
            return 0;
        }
        if (m == 7) {
            return 1;
        }
        return -1;
    }
    /* fabs(x) < 0.0 (through locals): false, NaN included */
    if (x->op == cc::AstNodeKind::Binary &&
        (x->aux == lex::LexTokenLess || x->aux == lex::LexTokenGreater) &&
        codegen_type_is_float(c, ast_node(c, x->a)->ty) &&
        !codegen_type_is_long_double(c, ast_node(c, x->a)->ty) &&
        codegen_float_local_has_fact(e,
                                     x->aux == lex::LexTokenLess ? x->a : x->b,
                                     CodegenFloatFactNonnegative) &&
        codegen_float_local_has_fact(
            e, x->aux == lex::LexTokenLess ? x->b : x->a, CodegenFloatFactZero))
        return 0;
    m = codegen_comparison_outcomes(c, n, &l1, &r1);
    if (m && codegen_expression_is_same_pure(c, l1, r1))
        return (m & 2) != 0;
    return -1;
}
} // namespace codegen

} // extern "C++"
