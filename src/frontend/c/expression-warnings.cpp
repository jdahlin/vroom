/* vcc front end: warnings of the expression parsers: division and shift, tautological compares, integer overflow, self-assignment */
#include <array>
#include "common/attributes.h"
#include "cc-internal.h"

namespace cc
{

/* -Wdivision-by-zero, -Wshift-count-*: l op r with a constant r */
CC_PRIVATE void expression_runtime_warn(cc::Context *c, int op, uint32_t l,
                                        uint32_t r, uint32_t loc)
{
    cc::Value cv{};
    diag::Span rr{};

    if (c->dead ||
        (op != lex::LexTokenSlash && op != lex::LexTokenPercent &&
         op != lex::LexTokenLessLess && op != lex::LexTokenGreaterGreater) ||
        !cc::type_is_integer(c, cc::node_at(c, l)->ty) ||
        !cc::type_is_integer(c, cc::node_at(c, r)->ty) ||
        !cc::eval(c, r, &cv) || cv.kind != cc::CcValueInteger)
        return;
    if (op == lex::LexTokenSlash || op == lex::LexTokenPercent
            ? cv.i != 0
            : cv.i >= 0 && cv.i < static_cast<I128>(cc::type_size(
                                      c, cc::node_promoted_type(c, l))) *
                                      8)
        return; /* no warning: no range (pp_token_end_find) either */
    rr = cc::node_range(c, r);
    if (op == lex::LexTokenSlash || op == lex::LexTokenPercent) {
        if (!cv.i && c->unevaluated)
            ; /* (sizeof, typeof: never runs) */
        else if (!cv.i && c->defer_rt) {
            if (c->ndefer < 8)
                c->defer[c->ndefer].loc = loc, c->defer[c->ndefer].r = rr,
                c->defer[c->ndefer++].rem = op == lex::LexTokenPercent;
        } else if (
            !cv.i &&
            c->fn) /* (clang's DiagRuntimeBehavior: at the end of the function) */
            cc::report_runtime_defer(c, "division-by-zero", nullptr, loc, &rr,
                                     1, nullptr, 0, "%s by zero is undefined",
                                     op == lex::LexTokenSlash ? "division"
                                                              : "remainder");
        else if (!cv.i)
            cc::report_warning(c, "division-by-zero", true, nullptr, loc, &rr,
                               1, nullptr, 0, "%s by zero is undefined",
                               op == lex::LexTokenSlash ? "division"
                                                        : "remainder");
        return;
    }
    {
        cc::AstQualifiedType pt = cc::node_promoted_type(c, l);
        uint64_t w = cc::type_size(c, pt) * 8;
        diag::Record *d = nullptr;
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
        diag::record_label_add(pp::diagnostics(c->p), d, rr.b, rr.e, nullptr);
        if (cv.i < 0)
            diag::record_help_set(pp::diagnostics(c->p), d,
                                  "a shift by a negative count is undefined");
        else
            diag::record_help_set(
                pp::diagnostics(c->p), d,
                "'%s' is %llu bits wide: a shift by %lld or more is "
                "undefined%s",
                cc::tyname(c, pt), static_cast<unsigned long long>(w),
                static_cast<long long>(w),
                w < 64 && cv.i < 64 && op == lex::LexTokenLessLess
                    ? "; shift a 64-bit value (1ULL << n)"
                    : "");
        cc::report_runtime(c, d);
    }
}

/* clang's -Wconstant-logical-operand: 'x && 4' where '&' was likely meant (the right
   operand a constant other than 0 and 1, an integer non-bool left one, no enumerator) */
static VCOLD VNOINLINE void
expression_logical_constant_warn(cc::Context *c, int op, uint32_t l, uint32_t r,
                                 uint32_t loc, I128 v)
{
    const char *o = op == lex::LexTokenAmpersandAmpersand ? "&&" : "||",
               *bo = op == lex::LexTokenAmpersandAmpersand ? "&" : "|";
    diag::Span lr = cc::node_range(c, l), rr = cc::node_range(c, r);
    diag::Record *d = cc::report_warning_begin(
                     c, "constant-logical-operand", true, nullptr, loc,
                     "use of logical '%s' with constant operand", o),
                 *n = nullptr;

    (void)v;
    if (!d)
        return;
    diag::record_label_add(pp::diagnostics(c->p), d, rr.b, rr.e, nullptr);
    n = diag::record_note_add(pp::diagnostics(c->p), d, loc,
                              "use '%s' for a bitwise operation", bo);
    if (n)
        diag::record_fixit_add(pp::diagnostics(c->p), n, loc, loc + 2, bo,
                               diag::ApplicabilityMaybe);
    if (op == lex::LexTokenAmpersandAmpersand) {
        n = diag::record_note_add(pp::diagnostics(c->p), d, loc,
                                  "remove constant to silence this warning");
        if (n)
            diag::record_fixit_add(pp::diagnostics(c->p), n, lr.e, rr.e, "",
                                   diag::ApplicabilityMaybe);
    }
    diag::record_emit(pp::diagnostics(c->p), d);
}

/* clang's isSameComparisonOperand: the same variable, member chain or subscript once
   parentheses and implicit conversions are gone (an explicit cast is another operand) */
CC_PRIVATE uint32_t node_without_implicit(cc::Context *c, uint32_t n)
{
    while (cc::node_at(c, n)->op == cc::AstNodeCast && !c->span[n].e)
        n = cc::node_at(c, n)->a;
    return n;
}

/* the same object on both sides (clang's diagnoseTautologicalComparison:
   the same variable, member chain or constant-index element; implicit conversions and parentheses
   aside; nothing from a macro) */
CC_PRIVATE bool expression_is_same_reference(cc::Context *c, uint32_t a,
                                             uint32_t b, int depth)
{
    while (cc::node_at(c, a)->op == cc::AstNodeCast && !c->span[a].e &&
           cc::node_at(c, a)->a)
        a = cc::node_at(c, a)->a;
    while (cc::node_at(c, b)->op == cc::AstNodeCast && !c->span[b].e &&
           cc::node_at(c, b)->a)
        b = cc::node_at(c, b)->a;
    if (cc::node_at(c, a)->op != cc::node_at(c, b)->op || depth > 16)
        return false;
    switch (cc::node_at(c, a)->op) {
    case cc::AstNodeVariable: {
        uint32_t nm = c->syms[cc::node_at(c, a)->a].name;

        return cc::node_at(c, a)->a == cc::node_at(c, b)->a &&
               c->syms[cc::node_at(c, a)->a].kind == cc::AstSymbolVariable &&
               nm &&
               pp::location_spells(
                   c->p, cc::node_at(c, a)->loc, cc::identifier_string(nm),
                   static_cast<uint32_t>(cc::identifier_length(nm))) &&
               pp::location_spells(
                   c->p, cc::node_at(c, b)->loc, cc::identifier_string(nm),
                   static_cast<uint32_t>(cc::identifier_length(nm)));
    }
    case cc::AstNodeMember: {
        uint32_t x = cc::node_at(c, a)->a, y = cc::node_at(c, b)->a;

        if (cc::node_at(c, a)->b != cc::node_at(c, b)->b ||
            cc::node_at(c, a)->c != cc::node_at(c, b)->c)
            return false;
        if (cc::node_at(c, x)->op == cc::AstNodeDereference &&
            cc::node_at(c, y)->op == cc::AstNodeDereference) /* p->m */
            x = cc::node_at(c, x)->a, y = cc::node_at(c, y)->a;
        return cc::expression_is_same_reference(c, x, y, depth + 1);
    }
    case cc::AstNodeIndex: {
        uint32_t i = cc::node_at(c, a)->b, j = cc::node_at(c, b)->b;

        while (cc::node_at(c, i)->op == cc::AstNodeCast && !c->span[i].e &&
               cc::node_at(c, i)->a)
            i = cc::node_at(c, i)->a;
        while (cc::node_at(c, j)->op == cc::AstNodeCast && !c->span[j].e &&
               cc::node_at(c, j)->a)
            j = cc::node_at(c, j)->a;
        return cc::node_at(c, i)->op == cc::AstNodeNumber &&
               cc::node_at(c, j)->op == cc::AstNodeNumber &&
               c->ipool[cc::node_at(c, i)->a] ==
                   c->ipool[cc::node_at(c, j)->a] &&
               cc::expression_is_same_reference(
                   c, cc::node_at(c, a)->a, cc::node_at(c, b)->a, depth + 1);
    }
    default:
        return false;
    }
}

/* clang's -Wtautological-compare for x == x and friends (not floating: NaN) */
CC_PRIVATE VCOLD VNOINLINE void expression_self_compare_warn(cc::Context *c,
                                                             int op, uint32_t l,
                                                             uint32_t r,
                                                             uint32_t loc)
{
    bool t = op == lex::LexTokenEqualEqual || op == lex::LexTokenLessEqual ||
             op == lex::LexTokenGreaterEqual;
    diag::Record *d = nullptr;

    (void)l, (void)r;
    if (c->dead && c->fn)
        return;
    const char *selected = nullptr;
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
    diag::record_help_set(pp::diagnostics(c->p), d,
                          "both sides are the same %s: was another one meant?",
                          cc::node_at(c, cc::node_without_implicit(c, l))->op ==
                                  cc::AstNodeVariable
                              ? "variable"
                              : "object");
    diag::record_emit(pp::diagnostics(c->p), d);
}

/* an operand as clang prints it in these messages: v, s.f, p->f (appended at b[*k]) */
static void expression_operand_name(cc::Context *c, uint32_t n, char *b,
                                    size_t sz, size_t *k)
{
    const cc::Node *x = cc::node_at(c, n = cc::node_without_implicit(c, n));
    int l = 0;
    const char *nm = nullptr;

#define CC_EXPRESSION_OPERAND_NAME_APPEND(p, len)                              \
    do {                                                                       \
        size_t q_ = (size_t)(len);                                             \
        if (*k + q_ < sz)                                                      \
            memcpy(b + *k, (p), q_), *k += q_;                                 \
    } while (0)
    if (x->op == cc::AstNodeVariable) {
        nm = cc::identifier_name(c->syms[x->a].name, &l);
        CC_EXPRESSION_OPERAND_NAME_APPEND(nm, l);
    } else if (x->op == cc::AstNodeMember) {
        const cc::Field *f = &c->types.tags[x->b].f[x->c];
        uint32_t base = cc::node_without_implicit(c, x->a);

        if (cc::node_at(c, base)->op == cc::AstNodeDereference) {
            cc::expression_operand_name(c, cc::node_at(c, base)->a, b, sz, k);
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
    size_t selected = 0;
    if (*k < sz) {
        selected = *k;
    } else {
        selected = sz - 1;
    }
    b[selected] = 0;
}

/* clang's -Wtautological-pointer-compare: an array, a function or &object against null */
CC_PRIVATE VCOLD VNOINLINE void
expression_null_compare_warn(cc::Context *c, int op, uint32_t x, uint32_t nul)
{
    uint32_t n = cc::node_without_implicit(c, x), at = 0;
    const cc::Node *y = cc::node_at(c, n);
    const char *what = nullptr;
    bool fn = false, eq = op == lex::LexTokenEqualEqual;
    std::array<char, 160> nm;
    size_t nl = 0;
    diag::Span xr{}, nr = cc::node_range(c, nul);
    diag::Record *d = nullptr;

    if (y->op == cc::AstNodeAddress) {
        uint32_t in = cc::node_without_implicit(c, y->a);

        if ((cc::node_at(c, in)->op != cc::AstNodeVariable &&
             cc::node_at(c, in)->op != cc::AstNodeMember) ||
            cc::type_is_function(c, cc::node_at(c, in)->ty) ||
            (cc::node_at(c, in)->op == cc::AstNodeVariable &&
             (c->syms[cc::node_at(c, in)->a].flags & cc::AstSymbolFlagWeak)))
            return;
        what = "address of ", n = in;
    } else if (y->op == cc::AstNodeVariable && cc::type_is_function(c, y->ty)) {
        if (c->syms[y->a].flags & cc::AstSymbolFlagWeak)
            return;
        what = "function ", fn = true;
    } else if ((y->op == cc::AstNodeVariable || y->op == cc::AstNodeMember) &&
               cc::type_is_array(c, y->ty)) {
        if (y->op == cc::AstNodeVariable &&
            (c->syms[y->a].flags & cc::AstSymbolFlagWeak))
            return;
        what = "array ";
    } else {
        return;
    }
    cc::expression_operand_name(c, n, nm.data(), sizeof nm, &nl);
    if (!nl)
        return;
    xr = cc::node_range(c, n), at = cc::node_at(c, n)->loc;
    if (cc::node_at(c, n)->op ==
        cc::AstNodeMember) /* clang: at the member's name, after '.' or '->' */
        at += cc::node_at(c, cc::node_without_implicit(c, cc::node_at(c, n)->a))
                          ->op == cc::AstNodeDereference
                  ? 2
                  : 1;
    const char *selected = nullptr;
    if (eq) {
        selected = "equal";
    } else {
        selected = "not equal";
    }
    const char *selected_2 = nullptr;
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
        diag::record_label_add(pp::diagnostics(c->p), d, xr.b, xr.e, nullptr);
        diag::record_label_add(pp::diagnostics(c->p), d, nr.b, nr.e, nullptr);
        if (fn) {
            const cc::Ctype *ft = cc::type_at(c, y->ty);
            diag::Record *k = diag::record_note_add(
                pp::diagnostics(c->p), d, xr.b,
                "prefix with the address-of operator to silence this warning");

            if (k)
                diag::record_fixit_add(pp::diagnostics(c->p), k, xr.b, xr.b,
                                       "&", diag::ApplicabilityMaybe);
            if (!ft->n && !(ft->flags & cc::AstTypeFlagVariadic) &&
                !cc::type_is_void(c, ft->base)) {
                k = diag::record_note_add(
                    pp::diagnostics(c->p), d, xr.b,
                    "suffix with parentheses to turn this "
                    "into a function call");
                if (k)
                    diag::record_fixit_add(pp::diagnostics(c->p), k, xr.e, xr.e,
                                           "()", diag::ApplicabilityMaybe);
            }
        } else {
            diag::record_help_set(pp::diagnostics(c->p), d,
                                  "%s'%s' is never null", what, nm.data());
        }
        diag::record_emit(pp::diagnostics(c->p), d);
    }
}

/* clang's -Wtautological-constant-out-of-range-compare: a constant the other operand's own type
   (implicit conversions stripped) cannot hold, compared in the comparison's type */
CC_PRIVATE VCOLD VNOINLINE void
expression_range_compare_warn(cc::Context *c, uint32_t n, int nk, uint32_t loc)
{
    const cc::Node *x = cc::node_at(c, n);
    int op = x->aux;
    uint32_t k = nk ? x->b : x->a, o = nk ? x->a : x->b,
             os = cc::node_without_implicit(c, o);
    cc::AstQualifiedType ot = cc::node_at(c, os)->ty;
    cc::Value v{}, ov{};
    I128 lo = 0, hi = 0;
    uint64_t w = 0;
    bool above = false, res = false;
    std::array<char, 48> vs;
    diag::Span orr = cc::node_range(c, os),
               kr = cc::node_range(c, cc::node_without_implicit(c, k));
    diag::Record *d = nullptr;

    if (!cc::type_is_integer(c, ot) ||
        (cc::eval(c, os, &ov) && ov.kind == cc::CcValueInteger) ||
        !cc::eval(c, k, &v) || v.kind != cc::CcValueInteger)
        return;
    w = cc::type_size(c, ot) * 8;
    if (cc::type_is_signed(c, ot) &&
        !cc::type_is_signed(c, cc::node_at(c, k)->ty) &&
        cc::type_kind(c, ot) != cc::AstTypeBool)
        return; /* a signed operand in an unsigned comparison: not one interval (clang) */
    if (cc::type_kind(c, ot) == cc::AstTypeBool)
        lo = 0, hi = 1;
    else if (w >= 64 || w >= cc::type_size(c, cc::node_at(c, k)->ty) * 8)
        return; /* as wide as the comparison: every converted constant fits */
    else if (cc::type_is_signed(c, ot))
        lo = -(static_cast<I128>(1) << (w - 1)),
        hi = (static_cast<I128>(1) << (w - 1)) - 1;
    else
        lo = 0, hi = (static_cast<I128>(1) << w) - 1;
    if (v.i >= lo && v.i <= hi)
        return;
    above = v.i > hi;
    if (!nk) /* constant on the left: K op X is X op' K */
    {
        if (op == lex::LexTokenLess) {
            op = lex::LexTokenGreater;
        } else if (op == lex::LexTokenGreater) {
            op = lex::LexTokenLess;
        } else if (op == lex::LexTokenLessEqual) {
            op = lex::LexTokenGreaterEqual;
        } else if (op == lex::LexTokenGreaterEqual) {
            op = lex::LexTokenLessEqual;
        }
    }
    switch (op) {
    case lex::LexTokenEqualEqual:
        res = false;
        break;
    case lex::LexTokenExclamationEqual:
        res = true;
        break;
    case lex::LexTokenLess:
    case lex::LexTokenLessEqual:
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
        diag::record_label_add(pp::diagnostics(c->p), d, orr.b, orr.e, nullptr),
            diag::record_label_add(pp::diagnostics(c->p), d, kr.b, kr.e,
                                   nullptr);
    else
        diag::record_label_add(pp::diagnostics(c->p), d, kr.b, kr.e, nullptr),
            diag::record_label_add(pp::diagnostics(c->p), d, orr.b, orr.e,
                                   nullptr);
    {
        std::array<char, 48> ls;
        std::array<char, 48> hs;

        cc::format_i128(ls.data(), sizeof ls, lo),
            cc::format_i128(hs.data(), sizeof hs, hi);
        diag::record_help_set(pp::diagnostics(c->p), d, "'%s' holds %s to %s%s",
                              cc::tyname(c, ot), ls.data(), hs.data(),
                              cc::conversion_char_signedness(c, ot));
    }
    cc::report_runtime(c, d);
}

CC_PRIVATE void expression_logical_constant_check(cc::Context *c, int op,
                                                  uint32_t l, uint32_t r,
                                                  uint32_t loc)
{
    cc::Value v{};

    if (!cc::type_is_integer(c, cc::node_at(c, r)->ty) ||
        !cc::type_is_integer(c, cc::node_at(c, l)->ty) ||
        cc::type_kind(c, cc::node_at(c, l)->ty) == cc::AstTypeBool ||
        !cc::eval(c, r, &v) || v.kind != cc::CcValueInteger || v.i == 0 ||
        v.i == 1)
        return;
    if (cc::node_at(c, r)->op == cc::AstNodeNumber &&
        (cc::node_at(c, r)->aux & cc::AstNumberEnumerator))
        return;
    if (cc::node_at(c, l)->op == cc::AstNodeNumber &&
        (cc::node_at(c, l)->aux & cc::AstNumberEnumerator)) {
        cc::Value lv{};

        if (cc::eval(c, l, &lv) && lv.kind == cc::CcValueInteger && lv.i != 0 &&
            lv.i != 1)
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
    cc::Value a{}, b{};
    I128 v = 0;
    int bits = 0;
    cc::AstQualifiedType t = cc::node_at(c, n)->ty;

    if ((cc::node_at(c, sub0)->flags & cc::AstNodeFlagOverflowReported) ||
        (sub1 &&
         (cc::node_at(c, sub1)->flags & cc::AstNodeFlagOverflowReported))) {
        cc::node_at(c, n)->flags |= cc::AstNodeFlagOverflowReported;
        return;
    }
    if (c->dead || c->unevaluated || !cc::type_is_integer(c, t) ||
        !cc::type_is_signed(c, t) ||
        (bits = static_cast<int>(cc::type_size(c, t)) * 8) > 64 ||
        !cc::eval(c, sub0, &a) || a.kind != cc::CcValueInteger ||
        (sub1 && (!cc::eval(c, sub1, &b) || b.kind != cc::CcValueInteger)))
        return;
    if (!sub1)
        v = -a.i;
    else if (op == lex::LexTokenPlus)
        v = a.i + b.i;
    else if (op == lex::LexTokenMinus)
        v = a.i - b.i;
    else
        v = a.i * b.i;
    if (v >= -(static_cast<I128>(1) << (bits - 1)) &&
        v < (static_cast<I128>(1) << (bits - 1)))
        return;
    cc::node_at(c, n)->flags |= cc::AstNodeFlagOverflowReported;
    {
        std::array<char, 48> d;
        std::array<char, 64> o;
        int64_t w = 0;
        if (bits == 64) {
            w = static_cast<int64_t>(static_cast<uint64_t>(v));
        } else {
            w = static_cast<int64_t>(
                static_cast<int32_t>(static_cast<uint32_t>(v)));
        }
        uint64_t m = 0;
        if (w < 0) {
            m = -static_cast<uint64_t>(w);
        } else {
            m = static_cast<uint64_t>(w);
        }
        int nd = 0, k = 0;
        diag::Span r = cc::node_range(c, n);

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

/* the right side of the `=` at LOC is the argument of a macro written there:
   a name is between the two (`x = SAME(x)`) */
static bool macro_argument_is_assigned(cc::Context *c, uint32_t loc,
                                       uint32_t right)
{
    for (uint32_t at = loc; at < right; at++) {
        const int character = pp::location_char(c->p, at);

        if (character == '_' || (character >= '0' && character <= '9') ||
            (character >= 'A' && character <= 'Z') ||
            (character >= 'a' && character <= 'z'))
            return true;
    }
    return false;
}

/* -Wself-assign: x = x (parentheses and implicit conversions aside), not volatile */
CC_PRIVATE void expression_self_assign_warn(cc::Context *c, uint32_t l,
                                            uint32_t r, uint32_t loc)
{
    while (cc::node_at(c, r)->op == cc::AstNodeCast && !c->span[r].e &&
           cc::node_at(c, r)->a)
        r = cc::node_at(c, r)->a;
    if (cc::node_at(c, l)->op != cc::AstNodeVariable ||
        cc::node_at(c, r)->op != cc::AstNodeVariable ||
        cc::node_at(c, l)->a != cc::node_at(c, r)->a ||
        (cc::ast_type_qualifiers(cc::node_at(c, l)->ty) &
         cc::AstQualifierVolatile) ||
        c->syms[cc::node_at(c, l)->a].kind != cc::AstSymbolVariable)
        return;
    {
        uint32_t nm = c->syms[cc::node_at(c, l)->a].name;

        if (!pp::location_spells(
                c->p, cc::node_at(c, l)->loc, cc::identifier_string(nm),
                static_cast<uint32_t>(cc::identifier_length(nm))) ||
            !pp::location_spells(
                c->p, cc::node_at(c, r)->loc, cc::identifier_string(nm),
                static_cast<uint32_t>(cc::identifier_length(nm))) ||
            macro_argument_is_assigned(c, loc, cc::node_at(c, r)->loc))
            return; /* (clang: not from a macro) */
    }
    {
        diag::Span rr[2] = {
            {.b = cc::node_at(c, l)->loc,
             .e = pp::token_end_find(c->p, cc::node_at(c, l)->loc)},
            {.b = cc::node_at(c, r)->loc,
             .e = pp::token_end_find(c->p, cc::node_at(c, r)->loc)}};

        cc::report_warning(
            c, "self-assign", false, cc::warning_group_self_assign, loc, rr, 2,
            nullptr, 0,
            "explicitly assigning value of variable of type '%s' to itself",
            cc::tyname(c, cc::node_at(c, l)->ty));
    }
}

} // namespace cc
