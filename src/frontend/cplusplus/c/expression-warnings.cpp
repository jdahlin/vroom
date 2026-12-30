/* vcc front end: warnings of the expression parsers: division and shift, tautological compares, integer overflow, self-assignment */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/attributes.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* -Wdivision-by-zero, -Wshift-count-*: l op r with a constant r */
void expression_runtime_warn(Context *c, int op, uint32_t l, uint32_t r,
                             uint32_t loc)
{
    Value cv{};
    diag::Span rr{};

    if (c->dead ||
        (op != lex::LexTokenSlash && op != lex::LexTokenPercent &&
         op != lex::LexTokenLessLess && op != lex::LexTokenGreaterGreater) ||
        !type_is_integer(c, node_at(c, l)->ty) ||
        !type_is_integer(c, node_at(c, r)->ty) || !eval(c, r, &cv) ||
        cv.kind != CcValueInteger)
        return;
    if (op == lex::LexTokenSlash || op == lex::LexTokenPercent
            ? cv.i != 0
            : cv.i >= 0 && cv.i < static_cast<I128>(
                                      type_size(c, node_promoted_type(c, l))) *
                                      8)
        return; /* no warning: no range (pp_token_end_find) either */
    rr = node_range(c, r);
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
            report_runtime_defer(c, "division-by-zero", nullptr, loc, &rr, 1,
                                 nullptr, 0, "%s by zero is undefined",
                                 op == lex::LexTokenSlash ? "division"
                                                          : "remainder");
        else if (!cv.i)
            report_warning(c, "division-by-zero", true, nullptr, loc, &rr, 1,
                           nullptr, 0, "%s by zero is undefined",
                           op == lex::LexTokenSlash ? "division" : "remainder");
        return;
    }
    {
        AstQualifiedType pt = node_promoted_type(c, l);
        uint64_t w = type_size(c, pt) * 8;
        diag::Record *d = nullptr;
        if (cv.i < 0) {
            d = report_warning_begin(c, "shift-count-negative", true, nullptr,
                                     loc, "shift count is negative");
        } else {
            d = report_warning_begin(c, "shift-count-overflow", true, nullptr,
                                     loc, "shift count >= width of type");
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
                tyname(c, pt), static_cast<unsigned long long>(w),
                static_cast<long long>(w),
                w < 64 && cv.i < 64 && op == lex::LexTokenLessLess
                    ? "; shift a 64-bit value (1ULL << n)"
                    : "");
        report_runtime(c, d);
    }
}

/* clang's -Wconstant-logical-operand: 'x && 4' where '&' was likely meant (the right
   operand a constant other than 0 and 1, an integer non-bool left one, no enumerator) */
static VCOLD VNOINLINE void
expression_logical_constant_warn(Context *c, int op, uint32_t l, uint32_t r,
                                 uint32_t loc, I128 v)
{
    const char *o = op == lex::LexTokenAmpersandAmpersand ? "&&" : "||",
               *bo = op == lex::LexTokenAmpersandAmpersand ? "&" : "|";
    diag::Span lr = node_range(c, l), rr = node_range(c, r);
    diag::Record *d = report_warning_begin(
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
uint32_t node_without_implicit(Context *c, uint32_t n)
{
    while (node_at(c, n)->op == AstNodeCast && !c->span[n].e)
        n = node_at(c, n)->a;
    return n;
}

/* the same object on both sides (clang's diagnoseTautologicalComparison:
   the same variable, member chain or constant-index element; implicit conversions and parentheses
   aside; nothing from a macro) */
bool expression_is_same_reference(Context *c, uint32_t a, uint32_t b, int depth)
{
    while (node_at(c, a)->op == AstNodeCast && !c->span[a].e &&
           node_at(c, a)->a)
        a = node_at(c, a)->a;
    while (node_at(c, b)->op == AstNodeCast && !c->span[b].e &&
           node_at(c, b)->a)
        b = node_at(c, b)->a;
    if (node_at(c, a)->op != node_at(c, b)->op || depth > 16)
        return false;
    switch (node_at(c, a)->op) {
    case AstNodeVariable: {
        uint32_t nm = c->syms[node_at(c, a)->a].name;

        return node_at(c, a)->a == node_at(c, b)->a &&
               c->syms[node_at(c, a)->a].kind == AstSymbolVariable && nm &&
               pp::location_spells(
                   c->p, node_at(c, a)->loc, identifier_string(nm),
                   static_cast<uint32_t>(identifier_length(nm))) &&
               pp::location_spells(
                   c->p, node_at(c, b)->loc, identifier_string(nm),
                   static_cast<uint32_t>(identifier_length(nm)));
    }
    case AstNodeMember: {
        uint32_t x = node_at(c, a)->a, y = node_at(c, b)->a;

        if (node_at(c, a)->b != node_at(c, b)->b ||
            node_at(c, a)->c != node_at(c, b)->c)
            return false;
        if (node_at(c, x)->op == AstNodeDereference &&
            node_at(c, y)->op == AstNodeDereference) /* p->m */
            x = node_at(c, x)->a, y = node_at(c, y)->a;
        return expression_is_same_reference(c, x, y, depth + 1);
    }
    case AstNodeIndex: {
        uint32_t i = node_at(c, a)->b, j = node_at(c, b)->b;

        while (node_at(c, i)->op == AstNodeCast && !c->span[i].e &&
               node_at(c, i)->a)
            i = node_at(c, i)->a;
        while (node_at(c, j)->op == AstNodeCast && !c->span[j].e &&
               node_at(c, j)->a)
            j = node_at(c, j)->a;
        return node_at(c, i)->op == AstNodeNumber &&
               node_at(c, j)->op == AstNodeNumber &&
               c->ipool[node_at(c, i)->a] == c->ipool[node_at(c, j)->a] &&
               expression_is_same_reference(c, node_at(c, a)->a,
                                            node_at(c, b)->a, depth + 1);
    }
    default:
        return false;
    }
}

/* clang's -Wtautological-compare for x == x and friends (not floating: NaN) */
VCOLD VNOINLINE void expression_self_compare_warn(Context *c, int op,
                                                  uint32_t l, uint32_t r,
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
    d = report_warning_begin(c, "tautological-compare", true, nullptr, loc,
                             "self-comparison always evaluates to %s",
                             selected);
    if (!d)
        return;
    diag::record_help_set(pp::diagnostics(c->p), d,
                          "both sides are the same %s: was another one meant?",
                          node_at(c, node_without_implicit(c, l))->op ==
                                  AstNodeVariable
                              ? "variable"
                              : "object");
    diag::record_emit(pp::diagnostics(c->p), d);
}

/* an operand as clang prints it in these messages: v, s.f, p->f (appended at b[*k]) */
static void expression_operand_name(Context *c, uint32_t n, char *b, size_t sz,
                                    size_t *k)
{
    const Node *x = node_at(c, n = node_without_implicit(c, n));
    int l = 0;
    const char *nm = nullptr;

#define CC_EXPRESSION_OPERAND_NAME_APPEND(p, len)                              \
    do {                                                                       \
        size_t q_ = (size_t)(len);                                             \
        if (*k + q_ < sz)                                                      \
            memcpy(b + *k, (p), q_), *k += q_;                                 \
    } while (0)
    if (x->op == AstNodeVariable) {
        nm = identifier_name(c->syms[x->a].name, &l);
        CC_EXPRESSION_OPERAND_NAME_APPEND(nm, l);
    } else if (x->op == AstNodeMember) {
        const Field *f = &c->types.tags[x->b].f[x->c];
        uint32_t base = node_without_implicit(c, x->a);

        if (node_at(c, base)->op == AstNodeDereference) {
            expression_operand_name(c, node_at(c, base)->a, b, sz, k);
            CC_EXPRESSION_OPERAND_NAME_APPEND("->", 2);
        } else {
            expression_operand_name(c, base, b, sz, k);
            CC_EXPRESSION_OPERAND_NAME_APPEND(".", 1);
        }
        if (f->name) {
            nm = identifier_name(f->name, &l);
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
VCOLD VNOINLINE void expression_null_compare_warn(Context *c, int op,
                                                  uint32_t x, uint32_t nul)
{
    uint32_t n = node_without_implicit(c, x), at = 0;
    const Node *y = node_at(c, n);
    const char *what = nullptr;
    bool fn = false, eq = op == lex::LexTokenEqualEqual;
    std::array<char, 160> nm;
    size_t nl = 0;
    diag::Span xr{}, nr = node_range(c, nul);
    diag::Record *d = nullptr;

    if (y->op == AstNodeAddress) {
        uint32_t in = node_without_implicit(c, y->a);

        if ((node_at(c, in)->op != AstNodeVariable &&
             node_at(c, in)->op != AstNodeMember) ||
            type_is_function(c, node_at(c, in)->ty) ||
            (node_at(c, in)->op == AstNodeVariable &&
             (c->syms[node_at(c, in)->a].flags & AstSymbolFlagWeak)))
            return;
        what = "address of ", n = in;
    } else if (y->op == AstNodeVariable && type_is_function(c, y->ty)) {
        if (c->syms[y->a].flags & AstSymbolFlagWeak)
            return;
        what = "function ", fn = true;
    } else if ((y->op == AstNodeVariable || y->op == AstNodeMember) &&
               type_is_array(c, y->ty)) {
        if (y->op == AstNodeVariable &&
            (c->syms[y->a].flags & AstSymbolFlagWeak))
            return;
        what = "array ";
    } else {
        return;
    }
    expression_operand_name(c, n, nm.data(), sizeof nm, &nl);
    if (!nl)
        return;
    xr = node_range(c, n), at = node_at(c, n)->loc;
    if (node_at(c, n)->op ==
        AstNodeMember) /* clang: at the member's name, after '.' or '->' */
        at += node_at(c, node_without_implicit(c, node_at(c, n)->a))->op ==
                      AstNodeDereference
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
    d = report_warning_begin(
        c, "tautological-pointer-compare", true, nullptr, at,
        "comparison of %s'%s' %s to a null pointer is always %s", what,
        nm.data(), selected, selected_2);
    if (d) {
        diag::record_label_add(pp::diagnostics(c->p), d, xr.b, xr.e, nullptr);
        diag::record_label_add(pp::diagnostics(c->p), d, nr.b, nr.e, nullptr);
        if (fn) {
            const Ctype *ft = type_at(c, y->ty);
            diag::Record *k = diag::record_note_add(
                pp::diagnostics(c->p), d, xr.b,
                "prefix with the address-of operator to silence this warning");

            if (k)
                diag::record_fixit_add(pp::diagnostics(c->p), k, xr.b, xr.b,
                                       "&", diag::ApplicabilityMaybe);
            if (!ft->n && !(ft->flags & AstTypeFlagVariadic) &&
                !type_is_void(c, ft->base)) {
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
VCOLD VNOINLINE void expression_range_compare_warn(Context *c, uint32_t n,
                                                   int nk, uint32_t loc)
{
    const Node *x = node_at(c, n);
    int op = x->aux;
    uint32_t k = nk ? x->b : x->a, o = nk ? x->a : x->b,
             os = node_without_implicit(c, o);
    AstQualifiedType ot = node_at(c, os)->ty;
    Value v{}, ov{};
    I128 lo = 0, hi = 0;
    uint64_t w = 0;
    bool above = false, res = false;
    std::array<char, 48> vs;
    diag::Span orr = node_range(c, os),
               kr = node_range(c, node_without_implicit(c, k));
    diag::Record *d = nullptr;

    if (!type_is_integer(c, ot) ||
        (eval(c, os, &ov) && ov.kind == CcValueInteger) || !eval(c, k, &v) ||
        v.kind != CcValueInteger)
        return;
    w = type_size(c, ot) * 8;
    if (type_is_signed(c, ot) && !type_is_signed(c, node_at(c, k)->ty) &&
        type_kind(c, ot) != AstTypeBool)
        return; /* a signed operand in an unsigned comparison: not one interval (clang) */
    if (type_kind(c, ot) == AstTypeBool)
        lo = 0, hi = 1;
    else if (w >= 64 || w >= type_size(c, node_at(c, k)->ty) * 8)
        return; /* as wide as the comparison: every converted constant fits */
    else if (type_is_signed(c, ot))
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
    format_i128(vs.data(), sizeof vs, v.i);
    d = report_warning_begin(c, "tautological-constant-out-of-range-compare",
                             true, nullptr, loc,
                             "result of comparison of constant %s with "
                             "expression of type '%s' is always %s",
                             vs.data(), tyname(c, ot), res ? "true" : "false");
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

        format_i128(ls.data(), sizeof ls, lo),
            format_i128(hs.data(), sizeof hs, hi);
        diag::record_help_set(pp::diagnostics(c->p), d, "'%s' holds %s to %s%s",
                              tyname(c, ot), ls.data(), hs.data(),
                              conversion_char_signedness(c, ot));
    }
    report_runtime(c, d);
}

void expression_logical_constant_check(Context *c, int op, uint32_t l,
                                       uint32_t r, uint32_t loc)
{
    Value v{};

    if (!type_is_integer(c, node_at(c, r)->ty) ||
        !type_is_integer(c, node_at(c, l)->ty) ||
        type_kind(c, node_at(c, l)->ty) == AstTypeBool || !eval(c, r, &v) ||
        v.kind != CcValueInteger || v.i == 0 || v.i == 1)
        return;
    if (node_at(c, r)->op == AstNodeNumber &&
        (node_at(c, r)->aux & AstNumberEnumerator))
        return;
    if (node_at(c, l)->op == AstNodeNumber &&
        (node_at(c, l)->aux & AstNumberEnumerator)) {
        Value lv{};

        if (eval(c, l, &lv) && lv.kind == CcValueInteger && lv.i != 0 &&
            lv.i != 1)
            return;
    }
    expression_logical_constant_warn(c, op, l, r, loc, v.i);
}

/* -Winteger-overflow: n, a signed integer +, -, * or unary - of constants,
   whose exact value does not fit its type.  Once per expression (AST_NODE_FLAG_OVERFLOW_REPORTED). */
void expression_overflow_warn(Context *c, int op, uint32_t n, uint32_t loc,
                              uint32_t sub0, uint32_t sub1)
{
    Value a{}, b{};
    I128 v = 0;
    int bits = 0;
    AstQualifiedType t = node_at(c, n)->ty;

    if ((node_at(c, sub0)->flags & AstNodeFlagOverflowReported) ||
        (sub1 && (node_at(c, sub1)->flags & AstNodeFlagOverflowReported))) {
        node_at(c, n)->flags |= AstNodeFlagOverflowReported;
        return;
    }
    if (c->dead || c->unevaluated || !type_is_integer(c, t) ||
        !type_is_signed(c, t) ||
        (bits = static_cast<int>(type_size(c, t)) * 8) > 64 ||
        !eval(c, sub0, &a) || a.kind != CcValueInteger ||
        (sub1 && (!eval(c, sub1, &b) || b.kind != CcValueInteger)))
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
    node_at(c, n)->flags |= AstNodeFlagOverflowReported;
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
        diag::Span r = node_range(c, n);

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
        report_warning(c, "integer-overflow", true, nullptr, loc, &r, 1,
                       nullptr, 0,
                       "overflow in expression; result is %s with type '%s'",
                       o.data(), tyname(c, t));
    }
}

/* the right side of the `=` at LOC is the argument of a macro written there:
   a name is between the two (`x = SAME(x)`) */
static bool macro_argument_is_assigned(Context *c, uint32_t loc, uint32_t right)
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
void expression_self_assign_warn(Context *c, uint32_t l, uint32_t r,
                                 uint32_t loc)
{
    while (node_at(c, r)->op == AstNodeCast && !c->span[r].e &&
           node_at(c, r)->a)
        r = node_at(c, r)->a;
    if (node_at(c, l)->op != AstNodeVariable ||
        node_at(c, r)->op != AstNodeVariable ||
        node_at(c, l)->a != node_at(c, r)->a ||
        (ast_type_qualifiers(node_at(c, l)->ty) & AstQualifierVolatile) ||
        c->syms[node_at(c, l)->a].kind != AstSymbolVariable)
        return;
    {
        uint32_t nm = c->syms[node_at(c, l)->a].name;

        if (!pp::location_spells(
                c->p, node_at(c, l)->loc, identifier_string(nm),
                static_cast<uint32_t>(identifier_length(nm))) ||
            !pp::location_spells(
                c->p, node_at(c, r)->loc, identifier_string(nm),
                static_cast<uint32_t>(identifier_length(nm))) ||
            macro_argument_is_assigned(c, loc, node_at(c, r)->loc))
            return; /* (clang: not from a macro) */
    }
    {
        diag::Span rr[2] = {
            {.b = node_at(c, l)->loc,
             .e = pp::token_end_find(c->p, node_at(c, l)->loc)},
            {.b = node_at(c, r)->loc,
             .e = pp::token_end_find(c->p, node_at(c, r)->loc)}};

        report_warning(
            c, "self-assign", false, warning_group_self_assign, loc, rr, 2,
            nullptr, 0,
            "explicitly assigning value of variable of type '%s' to itself",
            tyname(c, node_at(c, l)->ty));
    }
}

} // namespace cc

} // extern "C++"
