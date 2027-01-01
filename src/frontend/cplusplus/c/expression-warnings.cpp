/* vcc front end: warnings of the expression parsers: division and shift, tautological compares, integer overflow, self-assignment */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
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

    if (c->dead ||
        (op != lex::LexTokenSlash && op != lex::LexTokenPercent &&
         op != lex::LexTokenLessLess && op != lex::LexTokenGreaterGreater) ||
        !type_is_integer(c, node_at(c, l)->ty) ||
        !type_is_integer(c, node_at(c, r)->ty) || !eval(c, r, &cv) ||
        cv.kind != ValueKind::Integer)
        return;
    if (op == lex::LexTokenSlash || op == lex::LexTokenPercent
            ? cv.i != 0
            : cv.i >= 0 && cv.i < static_cast<I128>(
                                      type_size(c, node_promoted_type(c, l))) *
                                      8)
        return; /* no warning: no range (pp_token_end_find) either */
    diag::Span rr = node_range(c, r);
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
            report_runtime_defer(
                c, diag::warning_of("division-by-zero"), loc,
                common::vspan(&rr, 1), {}, "%s by zero is undefined",
                op == lex::LexTokenSlash ? "division" : "remainder");
        else if (!cv.i)
            report_warning(c, diag::warning_of("division-by-zero"), loc,
                           common::vspan(&rr, 1), {}, "%s by zero is undefined",
                           op == lex::LexTokenSlash ? "division" : "remainder");
        return;
    }
    if (c->in_body) /* (a branch of a builtin's body that another width takes) */
        return;
    {
        AstQualifiedType pt = node_promoted_type(c, l);
        uint64_t w = type_size(c, pt) * 8;
        diag::Record *d =
            cv.i < 0
                ? report_warning_begin(c,
                                       diag::warning_of("shift-count-negative"),
                                       loc, "shift count is negative")
                : report_warning_begin(c,
                                       diag::warning_of("shift-count-overflow"),
                                       loc, "shift count >= width of type");

        if (!d)
            return;
        diag::record_label_add(pp::diagnostics(c->p), d, rr.b, rr.e);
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
                     c, diag::warning_of("constant-logical-operand"), loc,
                     "use of logical '%s' with constant operand", o),
                 *n = {};

    (void)v;
    if (!d)
        return;
    diag::record_label_add(pp::diagnostics(c->p), d, rr.b, rr.e);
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
    while (node_at(c, n)->op == AstNodeKind::Cast && !c->span[n].e)
        n = node_at(c, n)->a;
    return n;
}

/* the same object on both sides (clang's diagnoseTautologicalComparison:
   the same variable, member chain or constant-index element; implicit conversions and parentheses
   aside; nothing from a macro) */
bool expression_is_same_reference(Context *c, uint32_t a, uint32_t b, int depth)
{
    while (node_at(c, a)->op == AstNodeKind::Cast && !c->span[a].e &&
           node_at(c, a)->a)
        a = node_at(c, a)->a;
    while (node_at(c, b)->op == AstNodeKind::Cast && !c->span[b].e &&
           node_at(c, b)->a)
        b = node_at(c, b)->a;
    if (node_at(c, a)->op != node_at(c, b)->op || depth > 16)
        return false;
    switch (node_at(c, a)->op) {
    case AstNodeKind::Variable: {
        uint32_t nm = c->syms[node_at(c, a)->a].name;

        return node_at(c, a)->a == node_at(c, b)->a &&
               c->syms[node_at(c, a)->a].kind == AstSymbolKind::Variable &&
               nm &&
               pp::location_spells(
                   c->p, node_at(c, a)->loc, identifier_string(nm),
                   static_cast<uint32_t>(identifier_length(nm))) &&
               pp::location_spells(
                   c->p, node_at(c, b)->loc, identifier_string(nm),
                   static_cast<uint32_t>(identifier_length(nm)));
    }
    case AstNodeKind::Member: {
        uint32_t x = node_at(c, a)->a, y = node_at(c, b)->a;

        if (node_at(c, a)->b != node_at(c, b)->b ||
            node_at(c, a)->c != node_at(c, b)->c)
            return false;
        if (node_at(c, x)->op == AstNodeKind::Dereference &&
            node_at(c, y)->op == AstNodeKind::Dereference) /* p->m */
            x = node_at(c, x)->a, y = node_at(c, y)->a;
        return expression_is_same_reference(c, x, y, depth + 1);
    }
    case AstNodeKind::Index: {
        uint32_t i = node_at(c, a)->b, j = node_at(c, b)->b;

        while (node_at(c, i)->op == AstNodeKind::Cast && !c->span[i].e &&
               node_at(c, i)->a)
            i = node_at(c, i)->a;
        while (node_at(c, j)->op == AstNodeKind::Cast && !c->span[j].e &&
               node_at(c, j)->a)
            j = node_at(c, j)->a;
        return node_at(c, i)->op == AstNodeKind::Number &&
               node_at(c, j)->op == AstNodeKind::Number &&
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

    (void)l, (void)r;
    if (c->dead && c->fn)
        return;
    diag::Record *d = report_warning_begin(
        c, diag::warning_of("tautological-compare"), loc,
        "self-comparison always evaluates to %s", t ? "true" : "false");
    if (!d)
        return;
    diag::record_help_set(pp::diagnostics(c->p), d,
                          "both sides are the same %s: was another one meant?",
                          node_at(c, node_without_implicit(c, l))->op ==
                                  AstNodeKind::Variable
                              ? "variable"
                              : "object");
    diag::record_emit(pp::diagnostics(c->p), d);
}

/* text behind the *k characters of b, unless it does not fit */
static void operand_name_append(char *b, size_t sz, size_t *k,
                                std::string_view text)
{
    if (*k + text.size() < sz)
        memcpy(b + *k, text.data(), text.size()), *k += text.size();
}

/* an operand as clang prints it in these messages: v, s.f, p->f (appended at b[*k]) */
static void expression_operand_name(Context *c, uint32_t n, char *b, size_t sz,
                                    size_t *k)
{
    const Node *x = node_at(c, n = node_without_implicit(c, n));
    int l = 0;
    const char *nm = {};

    if (x->op == AstNodeKind::Variable) {
        nm = identifier_name(c->syms[x->a].name, &l);
        operand_name_append(b, sz, k, {nm, static_cast<size_t>(l)});
    } else if (x->op == AstNodeKind::Member) {
        const Field *f = &c->types.tags[x->b].f[x->c];
        uint32_t base = node_without_implicit(c, x->a);

        if (node_at(c, base)->op == AstNodeKind::Dereference) {
            expression_operand_name(c, node_at(c, base)->a, b, sz, k);
            operand_name_append(b, sz, k, "->");
        } else {
            expression_operand_name(c, base, b, sz, k);
            operand_name_append(b, sz, k, ".");
        }
        if (f->name) {
            nm = identifier_name(f->name, &l);
            operand_name_append(b, sz, k, {nm, static_cast<size_t>(l)});
        }
    }
    b[*k < sz ? *k : sz - 1] = 0;
}

/* clang's -Wtautological-pointer-compare: an array, a function or &object against null */
VCOLD VNOINLINE void expression_null_compare_warn(Context *c, int op,
                                                  uint32_t x, uint32_t nul)
{
    uint32_t n = node_without_implicit(c, x), at = 0;
    const Node *y = node_at(c, n);
    const char *what = {};
    bool fn = false, eq = op == lex::LexTokenEqualEqual;
    std::array<char, 160> nm;
    size_t nl = 0;
    diag::Span xr{}, nr = node_range(c, nul);

    if (y->op == AstNodeKind::Address) {
        uint32_t in = node_without_implicit(c, y->a);

        if ((node_at(c, in)->op != AstNodeKind::Variable &&
             node_at(c, in)->op != AstNodeKind::Member) ||
            type_is_function(c, node_at(c, in)->ty) ||
            (node_at(c, in)->op == AstNodeKind::Variable &&
             (c->syms[node_at(c, in)->a].flags & AstSymbolFlagWeak)))
            return;
        what = "address of ", n = in;
    } else if (y->op == AstNodeKind::Variable && type_is_function(c, y->ty)) {
        if (c->syms[y->a].flags & AstSymbolFlagWeak)
            return;
        what = "function ", fn = true;
    } else if ((y->op == AstNodeKind::Variable ||
                y->op == AstNodeKind::Member) &&
               type_is_array(c, y->ty)) {
        if (y->op == AstNodeKind::Variable &&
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
        AstNodeKind::
            Member) /* clang: at the member's name, after '.' or '->' */
        at += node_at(c, node_without_implicit(c, node_at(c, n)->a))->op ==
                      AstNodeKind::Dereference
                  ? 2
                  : 1;
    const char *selected = eq ? "equal" : "not equal";
    diag::Record *d = report_warning_begin(
        c, diag::warning_of("tautological-pointer-compare"), at,
        "comparison of %s'%s' %s to a null pointer is always %s", what,
        nm.data(), selected, eq ? "false" : "true");
    if (d) {
        diag::record_label_add(pp::diagnostics(c->p), d, xr.b, xr.e);
        diag::record_label_add(pp::diagnostics(c->p), d, nr.b, nr.e);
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
    bool above = false, res = false;
    std::array<char, 48> vs;
    diag::Span orr = node_range(c, os),
               kr = node_range(c, node_without_implicit(c, k));
    diag::Record *d = {};

    if (!type_is_integer(c, ot) ||
        (eval(c, os, &ov) && ov.kind == ValueKind::Integer) ||
        !eval(c, k, &v) || v.kind != ValueKind::Integer)
        return;
    uint64_t w = type_size(c, ot) * 8;
    if (type_is_signed(c, ot) && !type_is_signed(c, node_at(c, k)->ty) &&
        type_kind(c, ot) != AstTypeKind::Bool)
        return; /* a signed operand in an unsigned comparison: not one interval (clang) */
    if (type_kind(c, ot) == AstTypeKind::Bool)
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
    d = report_warning_begin(
        c, diag::warning_of("tautological-constant-out-of-range-compare"), loc,
        "result of comparison of constant %s with "
        "expression of type '%s' is always %s",
        vs.data(), tyname(c, ot), res ? "true" : "false");
    if (!d)
        return;
    if (nk)
        diag::record_label_add(pp::diagnostics(c->p), d, orr.b, orr.e),
            diag::record_label_add(pp::diagnostics(c->p), d, kr.b, kr.e);
    else
        diag::record_label_add(pp::diagnostics(c->p), d, kr.b, kr.e),
            diag::record_label_add(pp::diagnostics(c->p), d, orr.b, orr.e);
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
        type_kind(c, node_at(c, l)->ty) == AstTypeKind::Bool ||
        !eval(c, r, &v) || v.kind != ValueKind::Integer || v.i == 0 || v.i == 1)
        return;
    if (node_at(c, r)->op == AstNodeKind::Number &&
        (node_at(c, r)->aux & AstNumberEnumerator))
        return;
    if (node_at(c, l)->op == AstNodeKind::Number &&
        (node_at(c, l)->aux & AstNumberEnumerator)) {
        Value lv{};

        if (eval(c, l, &lv) && lv.kind == ValueKind::Integer && lv.i != 0 &&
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
        !eval(c, sub0, &a) || a.kind != ValueKind::Integer ||
        (sub1 && (!eval(c, sub1, &b) || b.kind != ValueKind::Integer)))
        return;
    I128 v = !sub1                      ? -a.i
             : op == lex::LexTokenPlus  ? a.i + b.i
             : op == lex::LexTokenMinus ? a.i - b.i
                                        : a.i * b.i;
    if (v >= -(static_cast<I128>(1) << (bits - 1)) &&
        v < (static_cast<I128>(1) << (bits - 1)))
        return;
    node_at(c, n)->flags |= AstNodeFlagOverflowReported;
    {
        std::array<char, 48> d;
        std::array<char, 64> o;
        int64_t w = bits == 64 ? static_cast<int64_t>(static_cast<uint64_t>(v))
                               : static_cast<int64_t>(static_cast<int32_t>(
                                     static_cast<uint32_t>(v)));
        uint64_t m =
            w < 0 ? -static_cast<uint64_t>(w) : static_cast<uint64_t>(w);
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
        report_warning(c, diag::warning_of("integer-overflow"), loc,
                       common::vspan(&r, 1), {},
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
    while (node_at(c, r)->op == AstNodeKind::Cast && !c->span[r].e &&
           node_at(c, r)->a)
        r = node_at(c, r)->a;
    if (node_at(c, l)->op != AstNodeKind::Variable ||
        node_at(c, r)->op != AstNodeKind::Variable ||
        node_at(c, l)->a != node_at(c, r)->a ||
        (ast_type_qualifiers(node_at(c, l)->ty) & AstQualifierVolatile) ||
        c->syms[node_at(c, l)->a].kind != AstSymbolKind::Variable)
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
        std::array<diag::Span, 2> rr = {
            {{.b = node_at(c, l)->loc,
              .e = pp::token_end_find(c->p, node_at(c, l)->loc)},
             {.b = node_at(c, r)->loc,
              .e = pp::token_end_find(c->p, node_at(c, r)->loc)}}};

        report_warning(
            c, diag::quiet_warning_of("self-assign"), loc, rr, {},
            "explicitly assigning value of variable of type '%s' to itself",
            tyname(c, node_at(c, l)->ty));
    }
}

} // namespace cc

} // extern "C++"
