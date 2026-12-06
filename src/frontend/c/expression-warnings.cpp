/* vcc front end: warnings of the expression parsers: division and shift, tautological compares, integer overflow, self-assignment */
#include <array>
#include "cc-internal.h"

namespace cc
{

/* -Wdivision-by-zero, -Wshift-count-*: l op r with a constant r */
CC_PRIVATE void expression_runtime_warn(cc::Context *c, int op, uint32_t l,
                                        uint32_t r, uint32_t loc)
{
    cc::Value cv;
    pp::diag_span rr;

    if (c->dead ||
        (op != lex::LEX_TOKEN_SLASH && op != lex::LEX_TOKEN_PERCENT &&
         op != lex::LEX_TOKEN_LESS_LESS &&
         op != lex::LEX_TOKEN_GREATER_GREATER) ||
        !cc::type_is_integer(c, AST_NODE(l)->ty) ||
        !cc::type_is_integer(c, AST_NODE(r)->ty) || !cc::eval(c, r, &cv) ||
        cv.kind != cc::CC_VALUE_INTEGER)
        return;
    if (op == lex::LEX_TOKEN_SLASH || op == lex::LEX_TOKEN_PERCENT
            ? cv.i != 0
            : cv.i >= 0 && cv.i < static_cast<i128>(cc::type_size(
                                      c, cc::node_promoted_type(c, l))) *
                                      8)
        return; /* no warning: no range (pp_token_end_find) either */
    rr = cc::node_range(c, r);
    if (op == lex::LEX_TOKEN_SLASH || op == lex::LEX_TOKEN_PERCENT) {
        if (!cv.i && c->unevaluated)
            ; /* (sizeof, typeof: never runs) */
        else if (!cv.i && c->defer_rt) {
            if (c->ndefer < 8)
                c->defer[c->ndefer].loc = loc, c->defer[c->ndefer].r = rr,
                c->defer[c->ndefer++].rem = op == lex::LEX_TOKEN_PERCENT;
        } else if (
            !cv.i &&
            c->fn) /* (clang's DiagRuntimeBehavior: at the end of the function) */
            cc::report_runtime_defer(c, "division-by-zero", nullptr, loc, &rr,
                                     1, nullptr, 0, "%s by zero is undefined",
                                     op == lex::LEX_TOKEN_SLASH ? "division"
                                                                : "remainder");
        else if (!cv.i)
            cc::report_warning(c, "division-by-zero", true, nullptr, loc, &rr,
                               1, nullptr, 0, "%s by zero is undefined",
                               op == lex::LEX_TOKEN_SLASH ? "division"
                                                          : "remainder");
        return;
    }
    {
        cc::ast_qualified_type pt = cc::node_promoted_type(c, l);
        uint64_t w = cc::type_size(c, pt) * 8;
        pp::diag_record *d;
        if (cv.i < 0) {
            d = cc::report_warning_begin(c, "shift-count-negative", true,
                                         nullptr, loc,
                                         "shift count is negative");
        } else {
            d = cc::report_warning_begin(c, "shift-count-overflow", true,
                                         nullptr, loc,
                                         "shift count >= width of type");
        }

        if (!d)
            return;
        pp::diag_record_label_add(c->p, d, rr.b, rr.e, nullptr);
        if (cv.i < 0)
            pp::diag_record_help_set(
                c->p, d, "a shift by a negative count is undefined");
        else
            pp::diag_record_help_set(
                c->p, d,
                "'%s' is %llu bits wide: a shift by %lld or more is "
                "undefined%s",
                cc::tyname(c, pt), static_cast<unsigned long long>(w),
                static_cast<long long>(w),
                w < 64 && cv.i < 64 && op == lex::LEX_TOKEN_LESS_LESS
                    ? "; shift a 64-bit value (1ULL << n)"
                    : "");
        cc::report_runtime(c, d);
    }
}

/* clang's -Wconstant-logical-operand: 'x && 4' where '&' was likely meant (the right
   operand a constant other than 0 and 1, an integer non-bool left one, no enumerator) */
static __attribute__((cold, noinline)) void
expression_logical_constant_warn(cc::Context *c, int op, uint32_t l, uint32_t r,
                                 uint32_t loc, i128 v)
{
    const char *o = op == lex::LEX_TOKEN_AMPERSAND_AMPERSAND ? "&&" : "||",
               *bo = op == lex::LEX_TOKEN_AMPERSAND_AMPERSAND ? "&" : "|";
    pp::diag_span lr = cc::node_range(c, l), rr = cc::node_range(c, r);
    pp::diag_record *d = cc::report_warning_begin(
                        c, "constant-logical-operand", true, nullptr, loc,
                        "use of logical '%s' with constant operand", o),
                    *n;

    (void)v;
    if (!d)
        return;
    pp::diag_record_label_add(c->p, d, rr.b, rr.e, nullptr);
    n = pp::diag_record_note_add(c->p, d, loc,
                                 "use '%s' for a bitwise operation", bo);
    if (n)
        pp::diag_record_fixit_add(c->p, n, loc, loc + 2, bo,
                                  pp::DIAG_APPLICABILITY_MAYBE);
    if (op == lex::LEX_TOKEN_AMPERSAND_AMPERSAND) {
        n = pp::diag_record_note_add(c->p, d, loc,
                                     "remove constant to silence this warning");
        if (n)
            pp::diag_record_fixit_add(c->p, n, lr.e, rr.e, "",
                                      pp::DIAG_APPLICABILITY_MAYBE);
    }
    pp::diag_record_emit(c->p, d);
}

/* clang's isSameComparisonOperand: the same variable, member chain or subscript once
   parentheses and implicit conversions are gone (an explicit cast is another operand) */
CC_PRIVATE uint32_t node_without_implicit(cc::Context *c, uint32_t n)
{
    while (AST_NODE(n)->op == cc::AST_NODE_CAST && !c->span[n].e)
        n = AST_NODE(n)->a;
    return n;
}

/* the same object on both sides (clang's diagnoseTautologicalComparison:
   the same variable, member chain or constant-index element; implicit conversions and parentheses
   aside; nothing from a macro) */
CC_PRIVATE bool expression_is_same_reference(cc::Context *c, uint32_t a,
                                             uint32_t b, int depth)
{
    while (AST_NODE(a)->op == cc::AST_NODE_CAST && !c->span[a].e &&
           AST_NODE(a)->a)
        a = AST_NODE(a)->a;
    while (AST_NODE(b)->op == cc::AST_NODE_CAST && !c->span[b].e &&
           AST_NODE(b)->a)
        b = AST_NODE(b)->a;
    if (AST_NODE(a)->op != AST_NODE(b)->op || depth > 16)
        return false;
    switch (AST_NODE(a)->op) {
    case cc::AST_NODE_VARIABLE: {
        uint32_t nm = c->syms[AST_NODE(a)->a].name;

        return AST_NODE(a)->a == AST_NODE(b)->a &&
               c->syms[AST_NODE(a)->a].kind == cc::AST_SYMBOL_VARIABLE && nm &&
               pp::location_spells(
                   c->p, AST_NODE(a)->loc, cc::identifier_string(nm),
                   static_cast<uint32_t>(cc::identifier_length(nm))) &&
               pp::location_spells(
                   c->p, AST_NODE(b)->loc, cc::identifier_string(nm),
                   static_cast<uint32_t>(cc::identifier_length(nm)));
    }
    case cc::AST_NODE_MEMBER: {
        uint32_t x = AST_NODE(a)->a, y = AST_NODE(b)->a;

        if (AST_NODE(a)->b != AST_NODE(b)->b ||
            AST_NODE(a)->c != AST_NODE(b)->c)
            return false;
        if (AST_NODE(x)->op == cc::AST_NODE_DEREFERENCE &&
            AST_NODE(y)->op == cc::AST_NODE_DEREFERENCE) /* p->m */
            x = AST_NODE(x)->a, y = AST_NODE(y)->a;
        return cc::expression_is_same_reference(c, x, y, depth + 1);
    }
    case cc::AST_NODE_INDEX: {
        uint32_t i = AST_NODE(a)->b, j = AST_NODE(b)->b;

        while (AST_NODE(i)->op == cc::AST_NODE_CAST && !c->span[i].e &&
               AST_NODE(i)->a)
            i = AST_NODE(i)->a;
        while (AST_NODE(j)->op == cc::AST_NODE_CAST && !c->span[j].e &&
               AST_NODE(j)->a)
            j = AST_NODE(j)->a;
        return AST_NODE(i)->op == cc::AST_NODE_NUMBER &&
               AST_NODE(j)->op == cc::AST_NODE_NUMBER &&
               c->ipool[AST_NODE(i)->a] == c->ipool[AST_NODE(j)->a] &&
               cc::expression_is_same_reference(c, AST_NODE(a)->a,
                                                AST_NODE(b)->a, depth + 1);
    }
    default:
        return false;
    }
}

/* clang's -Wtautological-compare for x == x and friends (not floating: NaN) */
CC_PRIVATE __attribute__((cold, noinline)) void
expression_self_compare_warn(cc::Context *c, int op, uint32_t l, uint32_t r,
                             uint32_t loc)
{
    bool t = op == lex::LEX_TOKEN_EQUAL_EQUAL ||
             op == lex::LEX_TOKEN_LESS_EQUAL ||
             op == lex::LEX_TOKEN_GREATER_EQUAL;
    pp::diag_record *d;

    (void)l, (void)r;
    if (c->dead && c->fn)
        return;
    const char *selected;
    if (t) {
        selected = "true";
    } else {
        selected = "false";
    }
    d = cc::report_warning_begin(c, "tautological-compare", true, nullptr, loc,
                                 "self-comparison always evaluates to %s",
                                 selected);
    if (!d)
        return;
    pp::diag_record_help_set(
        c->p, d, "both sides are the same %s: was another one meant?",
        AST_NODE(cc::node_without_implicit(c, l))->op == cc::AST_NODE_VARIABLE
            ? "variable"
            : "object");
    pp::diag_record_emit(c->p, d);
}

/* an operand as clang prints it in these messages: v, s.f, p->f (appended at b[*k]) */
static void expression_operand_name(cc::Context *c, uint32_t n, char *b,
                                    size_t sz, size_t *k)
{
    const cc::node *x = AST_NODE(n = cc::node_without_implicit(c, n));
    int l;
    const char *nm;

#define CC_EXPRESSION_OPERAND_NAME_APPEND(p, len)                              \
    do {                                                                       \
        size_t q_ = (size_t)(len);                                             \
        if (*k + q_ < sz)                                                      \
            memcpy(b + *k, (p), q_), *k += q_;                                 \
    } while (0)
    if (x->op == cc::AST_NODE_VARIABLE) {
        nm = cc::identifier_name(c->syms[x->a].name, &l);
        CC_EXPRESSION_OPERAND_NAME_APPEND(nm, l);
    } else if (x->op == cc::AST_NODE_MEMBER) {
        const cc::field *f = &c->tags[x->b].f[x->c];
        uint32_t base = cc::node_without_implicit(c, x->a);

        if (AST_NODE(base)->op == cc::AST_NODE_DEREFERENCE) {
            cc::expression_operand_name(c, AST_NODE(base)->a, b, sz, k);
            CC_EXPRESSION_OPERAND_NAME_APPEND("->", 2);
        } else {
            cc::expression_operand_name(c, base, b, sz, k);
            CC_EXPRESSION_OPERAND_NAME_APPEND(".", 1);
        }
        if (f->name) {
            nm = cc::identifier_name(f->name, &l);
            CC_EXPRESSION_OPERAND_NAME_APPEND(nm, l);
        }
    }
#undef CC_EXPRESSION_OPERAND_NAME_APPEND
    size_t selected;
    if (*k < sz) {
        selected = *k;
    } else {
        selected = sz - 1;
    }
    b[selected] = 0;
}

/* clang's -Wtautological-pointer-compare: an array, a function or &object against null */
CC_PRIVATE __attribute__((cold, noinline)) void
expression_null_compare_warn(cc::Context *c, int op, uint32_t x, uint32_t nul)
{
    uint32_t n = cc::node_without_implicit(c, x), at;
    const cc::node *y = AST_NODE(n);
    const char *what;
    bool fn = false, eq = op == lex::LEX_TOKEN_EQUAL_EQUAL;
    std::array<char, 160> nm;
    size_t nl = 0;
    pp::diag_span xr, nr = cc::node_range(c, nul);
    pp::diag_record *d;

    if (y->op == cc::AST_NODE_ADDRESS) {
        uint32_t in = cc::node_without_implicit(c, y->a);

        if ((AST_NODE(in)->op != cc::AST_NODE_VARIABLE &&
             AST_NODE(in)->op != cc::AST_NODE_MEMBER) ||
            cc::type_is_function(c, AST_NODE(in)->ty) ||
            (AST_NODE(in)->op == cc::AST_NODE_VARIABLE &&
             (c->syms[AST_NODE(in)->a].flags & cc::AST_SYMBOL_FLAG_WEAK)))
            return;
        what = "address of ", n = in;
    } else if (y->op == cc::AST_NODE_VARIABLE &&
               cc::type_is_function(c, y->ty)) {
        if (c->syms[y->a].flags & cc::AST_SYMBOL_FLAG_WEAK)
            return;
        what = "function ", fn = true;
    } else if ((y->op == cc::AST_NODE_VARIABLE ||
                y->op == cc::AST_NODE_MEMBER) &&
               cc::type_is_array(c, y->ty)) {
        if (y->op == cc::AST_NODE_VARIABLE &&
            (c->syms[y->a].flags & cc::AST_SYMBOL_FLAG_WEAK))
            return;
        what = "array ";
    } else {
        return;
    }
    cc::expression_operand_name(c, n, nm.data(), sizeof nm, &nl);
    if (!nl)
        return;
    xr = cc::node_range(c, n), at = AST_NODE(n)->loc;
    if (AST_NODE(n)->op ==
        cc::AST_NODE_MEMBER) /* clang: at the member's name, after '.' or '->' */
        at += AST_NODE(cc::node_without_implicit(c, AST_NODE(n)->a))->op ==
                      cc::AST_NODE_DEREFERENCE
                  ? 2
                  : 1;
    const char *selected;
    if (eq) {
        selected = "equal";
    } else {
        selected = "not equal";
    }
    const char *selected_2;
    if (eq) {
        selected_2 = "false";
    } else {
        selected_2 = "true";
    }
    d = cc::report_warning_begin(
        c, "tautological-pointer-compare", true, nullptr, at,
        "comparison of %s'%s' %s to a null pointer is always %s", what,
        nm.data(), selected, selected_2);
    if (d) {
        pp::diag_record_label_add(c->p, d, xr.b, xr.e, nullptr);
        pp::diag_record_label_add(c->p, d, nr.b, nr.e, nullptr);
        if (fn) {
            const cc::ctype *ft = AST_TYPE(c, y->ty);
            pp::diag_record *k = pp::diag_record_note_add(
                c->p, d, xr.b,
                "prefix with the address-of operator to silence this warning");

            if (k)
                pp::diag_record_fixit_add(c->p, k, xr.b, xr.b, "&",
                                          pp::DIAG_APPLICABILITY_MAYBE);
            if (!ft->n && !(ft->flags & cc::AST_TYPE_FLAG_VARIADIC) &&
                !cc::type_is_void(c, ft->base)) {
                k = pp::diag_record_note_add(
                    c->p, d, xr.b,
                    "suffix with parentheses to turn this "
                    "into a function call");
                if (k)
                    pp::diag_record_fixit_add(c->p, k, xr.e, xr.e, "()",
                                              pp::DIAG_APPLICABILITY_MAYBE);
            }
        } else {
            pp::diag_record_help_set(c->p, d, "%s'%s' is never null", what,
                                     nm.data());
        }
        pp::diag_record_emit(c->p, d);
    }
}

/* clang's -Wtautological-constant-out-of-range-compare: a constant the other operand's own type
   (implicit conversions stripped) cannot hold, compared in the comparison's type */
CC_PRIVATE __attribute__((cold, noinline)) void
expression_range_compare_warn(cc::Context *c, uint32_t n, int nk, uint32_t loc)
{
    const cc::node *x = AST_NODE(n);
    int op = x->aux;
    uint32_t k = nk ? x->b : x->a, o = nk ? x->a : x->b,
             os = cc::node_without_implicit(c, o);
    cc::ast_qualified_type ot = AST_NODE(os)->ty;
    cc::Value v, ov;
    i128 lo, hi;
    uint64_t w;
    bool above, res;
    std::array<char, 48> vs;
    pp::diag_span orr = cc::node_range(c, os),
                  kr = cc::node_range(c, cc::node_without_implicit(c, k));
    pp::diag_record *d;

    if (!cc::type_is_integer(c, ot) ||
        (cc::eval(c, os, &ov) && ov.kind == cc::CC_VALUE_INTEGER) ||
        !cc::eval(c, k, &v) || v.kind != cc::CC_VALUE_INTEGER)
        return;
    w = cc::type_size(c, ot) * 8;
    if (cc::type_is_signed(c, ot) && !cc::type_is_signed(c, AST_NODE(k)->ty) &&
        AST_TYPE_KIND(c, ot) != cc::AST_TYPE_BOOL)
        return; /* a signed operand in an unsigned comparison: not one interval (clang) */
    if (AST_TYPE_KIND(c, ot) == cc::AST_TYPE_BOOL)
        lo = 0, hi = 1;
    else if (w >= 64 || w >= cc::type_size(c, AST_NODE(k)->ty) * 8)
        return; /* as wide as the comparison: every converted constant fits */
    else if (cc::type_is_signed(c, ot))
        lo = -(static_cast<i128>(1) << (w - 1)),
        hi = (static_cast<i128>(1) << (w - 1)) - 1;
    else
        lo = 0, hi = (static_cast<i128>(1) << w) - 1;
    if (v.i >= lo && v.i <= hi)
        return;
    above = v.i > hi;
    if (!nk) /* constant on the left: K op X is X op' K */
    {
        if (op == lex::LEX_TOKEN_LESS) {
            op = lex::LEX_TOKEN_GREATER;
        } else if (op == lex::LEX_TOKEN_GREATER) {
            op = lex::LEX_TOKEN_LESS;
        } else if (op == lex::LEX_TOKEN_LESS_EQUAL) {
            op = lex::LEX_TOKEN_GREATER_EQUAL;
        } else if (op == lex::LEX_TOKEN_GREATER_EQUAL) {
            op = lex::LEX_TOKEN_LESS_EQUAL;
        }
    }
    switch (op) {
    case lex::LEX_TOKEN_EQUAL_EQUAL:
        res = false;
        break;
    case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
        res = true;
        break;
    case lex::LEX_TOKEN_LESS:
    case lex::LEX_TOKEN_LESS_EQUAL:
        res = above;
        break;
    default:
        res = !above;
        break;
    }
    cc::format_i128(vs.data(), sizeof vs, v.i);
    d = cc::report_warning_begin(
        c, "tautological-constant-out-of-range-compare", true, nullptr, loc,
        "result of comparison of constant %s with "
        "expression of type '%s' is always %s",
        vs.data(), cc::tyname(c, ot), res ? "true" : "false");
    if (!d)
        return;
    if (nk)
        pp::diag_record_label_add(c->p, d, orr.b, orr.e, nullptr),
            pp::diag_record_label_add(c->p, d, kr.b, kr.e, nullptr);
    else
        pp::diag_record_label_add(c->p, d, kr.b, kr.e, nullptr),
            pp::diag_record_label_add(c->p, d, orr.b, orr.e, nullptr);
    {
        std::array<char, 48> ls;
        std::array<char, 48> hs;

        cc::format_i128(ls.data(), sizeof ls, lo),
            cc::format_i128(hs.data(), sizeof hs, hi);
        pp::diag_record_help_set(c->p, d, "'%s' holds %s to %s%s",
                                 cc::tyname(c, ot), ls.data(), hs.data(),
                                 cc::conversion_char_signedness(c, ot));
    }
    cc::report_runtime(c, d);
}

CC_PRIVATE void expression_logical_constant_check(cc::Context *c, int op,
                                                  uint32_t l, uint32_t r,
                                                  uint32_t loc)
{
    cc::Value v;

    if (!cc::type_is_integer(c, AST_NODE(r)->ty) ||
        !cc::type_is_integer(c, AST_NODE(l)->ty) ||
        AST_TYPE_KIND(c, AST_NODE(l)->ty) == cc::AST_TYPE_BOOL ||
        !cc::eval(c, r, &v) || v.kind != cc::CC_VALUE_INTEGER || v.i == 0 ||
        v.i == 1)
        return;
    if (AST_NODE(r)->op == cc::AST_NODE_NUMBER &&
        (AST_NODE(r)->aux & cc::AST_NUMBER_ENUMERATOR))
        return;
    if (AST_NODE(l)->op == cc::AST_NODE_NUMBER &&
        (AST_NODE(l)->aux & cc::AST_NUMBER_ENUMERATOR)) {
        cc::Value lv;

        if (cc::eval(c, l, &lv) && lv.kind == cc::CC_VALUE_INTEGER &&
            lv.i != 0 && lv.i != 1)
            return;
    }
    cc::expression_logical_constant_warn(c, op, l, r, loc, v.i);
}

/* -Winteger-overflow: n, a signed integer +, -, * or unary - of constants,
   whose exact value does not fit its type.  Once per expression (AST_NODE_FLAG_OVERFLOW_REPORTED). */
CC_PRIVATE void expression_overflow_warn(cc::Context *c, int op, uint32_t n,
                                         uint32_t loc, uint32_t sub0,
                                         uint32_t sub1)
{
    cc::Value a, b;
    i128 v;
    int bits;
    cc::ast_qualified_type t = AST_NODE(n)->ty;

    if ((AST_NODE(sub0)->flags & cc::AST_NODE_FLAG_OVERFLOW_REPORTED) ||
        (sub1 &&
         (AST_NODE(sub1)->flags & cc::AST_NODE_FLAG_OVERFLOW_REPORTED))) {
        AST_NODE(n)->flags |= cc::AST_NODE_FLAG_OVERFLOW_REPORTED;
        return;
    }
    if (c->dead || c->unevaluated || !cc::type_is_integer(c, t) ||
        !cc::type_is_signed(c, t) ||
        (bits = static_cast<int>(cc::type_size(c, t)) * 8) > 64 ||
        !cc::eval(c, sub0, &a) || a.kind != cc::CC_VALUE_INTEGER ||
        (sub1 && (!cc::eval(c, sub1, &b) || b.kind != cc::CC_VALUE_INTEGER)))
        return;
    if (!sub1)
        v = -a.i;
    else if (op == lex::LEX_TOKEN_PLUS)
        v = a.i + b.i;
    else if (op == lex::LEX_TOKEN_MINUS)
        v = a.i - b.i;
    else
        v = a.i * b.i;
    if (v >= -(static_cast<i128>(1) << (bits - 1)) &&
        v < (static_cast<i128>(1) << (bits - 1)))
        return;
    AST_NODE(n)->flags |= cc::AST_NODE_FLAG_OVERFLOW_REPORTED;
    {
        std::array<char, 48> d;
        std::array<char, 64> o;
        int64_t w;
        if (bits == 64) {
            w = static_cast<int64_t>(static_cast<uint64_t>(v));
        } else {
            w = static_cast<int64_t>(
                static_cast<int32_t>(static_cast<uint32_t>(v)));
        }
        uint64_t m;
        if (w < 0) {
            m = -static_cast<uint64_t>(w);
        } else {
            m = static_cast<uint64_t>(w);
        }
        int nd = 0, k = 0;
        pp::diag_span r = cc::node_range(c, n);

        do
            d[static_cast<size_t>(nd++)] = static_cast<char>('0' + m % 10),
            m /= 10;
        while (m);
        if (w < 0)
            o[static_cast<size_t>(k++)] = '-';
        while (nd) {
            o[static_cast<size_t>(k++)] = d[static_cast<size_t>(--nd)];
            if (nd && nd % 3 == 0)
                o[static_cast<size_t>(k++)] = '\'';
        }
        o[static_cast<size_t>(k)] = 0;
        cc::report_warning(
            c, "integer-overflow", true, nullptr, loc, &r, 1, nullptr, 0,
            "overflow in expression; result is %s with type '%s'", o.data(),
            cc::tyname(c, t));
    }
}

/* -Wself-assign: x = x (parentheses and implicit conversions aside), not volatile */
CC_PRIVATE void expression_self_assign_warn(cc::Context *c, uint32_t l,
                                            uint32_t r, uint32_t loc)
{
    while (AST_NODE(r)->op == cc::AST_NODE_CAST && !c->span[r].e &&
           AST_NODE(r)->a)
        r = AST_NODE(r)->a;
    if (AST_NODE(l)->op != cc::AST_NODE_VARIABLE ||
        AST_NODE(r)->op != cc::AST_NODE_VARIABLE ||
        AST_NODE(l)->a != AST_NODE(r)->a ||
        (AST_QUALIFIED_TYPE_QUALIFIERS(AST_NODE(l)->ty) &
         cc::AST_QUALIFIER_VOLATILE) ||
        c->syms[AST_NODE(l)->a].kind != cc::AST_SYMBOL_VARIABLE)
        return;
    {
        uint32_t nm = c->syms[AST_NODE(l)->a].name;

        if (!pp::location_spells(
                c->p, AST_NODE(l)->loc, cc::identifier_string(nm),
                static_cast<uint32_t>(cc::identifier_length(nm))) ||
            !pp::location_spells(
                c->p, AST_NODE(r)->loc, cc::identifier_string(nm),
                static_cast<uint32_t>(cc::identifier_length(nm))))
            return; /* (clang: not from a macro) */
    }
    {
        pp::diag_span rr[2] = {
            {.b = AST_NODE(l)->loc,
             .e = pp::token_end_find(c->p, AST_NODE(l)->loc)},
            {.b = AST_NODE(r)->loc,
             .e = pp::token_end_find(c->p, AST_NODE(r)->loc)}};

        cc::report_warning(
            c, "self-assign", false, cc::warning_group_self_assign, loc, rr, 2,
            nullptr, 0,
            "explicitly assigning value of variable of type '%s' to itself",
            cc::tyname(c, AST_NODE(l)->ty));
    }
}

} // namespace cc
