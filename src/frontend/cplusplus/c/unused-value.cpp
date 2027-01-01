/* vcc front end: -Wunused-value, -Wunused-result and -Wunused-comparison on a dropped value */
module;

#include <stdint.h>
#include <array>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/*
 * -Wunused-result for the value e that is dropped: a call of a
 * warn_unused_result/nodiscard function; a statement expression: its last
 * expression statement (last: the whole value is dropped), else the others
 */
void unused_result_check(Context *c, uint32_t e, bool last)
{
    if (node_at(c, e)->op == AstNodeKind::StatementExpression) {
        uint32_t b = node_at(c, e)->a, n = node_at(c, b)->c;
        /* clang: a statement expression from a macro (drmm_mutex_init) does not warn for its
		   value dropped */
        bool mac = last && (node_at(c, e)->flags & AstNodeFlagFromMacro);

        for (uint32_t i = 0; i < n; i++) {
            uint32_t s = c->lists[node_at(c, b)->b + i];

            if (node_at(c, s)->op == AstNodeKind::Expression &&
                node_at(c, s)->a && (i + 1 < n ? !last : last && !mac))
                unused_result_check(c, node_at(c, s)->a, true);
        }
        return;
    }
    if (node_at(c, e)->op == AstNodeKind::Call) {
        uint32_t f = node_at(c, e)->a;

        while (node_at(c, f)->op == AstNodeKind::Cast && node_at(c, f)->a)
            f = node_at(c, f)->a;
        if (node_at(c, f)->op == AstNodeKind::Variable &&
            (c->syms[node_at(c, f)->a].flags & AstSymbolFlagWarnUnusedResult)) {
            diag::Span r = node_range(c, e);
            const Attrs *a = &c->attr[c->syms[node_at(c, f)->a].attrs];

            report_warning(c, "unused-result", true, {},
                           node_range(c, node_at(c, e)->a).b,
                           common::vspan(&r, 1), {},
                           "ignoring return value of function declared with "
                           "'%s' attribute",
                           a->wur == 2 ? "nodiscard" : "warn_unused_result");
        }
    }
}

/* clang's Expr::isUnusedResultAWarning: does dropping e's value warn, where */
struct UnusedValueState {
    uint32_t loc;
    std::array<diag::Span, 2> r;
    int nr;
    uint32_t e;
};

static bool vol(Context *c, uint32_t e)
{
    return (ast_type_qualifiers(node_at(c, e)->ty) & AstQualifierVolatile) != 0;
}

/* e, an operator with one operand, is dropped */
static bool unused_value_unary(Context *c, const Node *x, UnusedValueState *w)
{
    w->loc = x->loc, w->r[0] = node_range_bare(c, x->a), w->nr = 1;
    return true;
}

/* e as a whole is dropped */
static bool unused_value_whole(Context *c, uint32_t e, UnusedValueState *w)
{
    w->r[0] = node_range_bare(c, e), w->loc = w->r[0].b, w->nr = 1;
    return true;
}

static bool unused_value_walk(Context *c, uint32_t e, UnusedValueState *w)
{
    const Node *x = {};

    for (;;) {
        x = node_at(c, e);
        if (x->op == AstNodeKind::Cast && !c->span[e].e &&
            x->a) { /* implicit */
            if (vol(c, x->a) && (node_at(c, x->a)->flags & AstNodeFlagLvalue))
                return false; /* a volatile load */
            e = x->a;
            continue;
        }
        break;
    }
    w->e = e, w->nr = 0;
    switch (x->op) {
    case AstNodeKind::PreIncrement:
    case AstNodeKind::PreDecrement:
    case AstNodeKind::PostIncrement:
    case AstNodeKind::PostDecrement:
    case AstNodeKind::Assign:
    case AstNodeKind::Call:
    case AstNodeKind::Builtin:
    case AstNodeKind::VaArg:
    case AstNodeKind::Zero:
    case AstNodeKind::None:
        return false;
    case AstNodeKind::Unary:
        if (x->aux == lex::LexTokenPlus || x->aux == lex::LexTokenMinus ||
            x->aux == lex::LexTokenTilde || x->aux == lex::LexTokenExclamation)
            return unused_value_unary(c, x, w);
        return false;
    case AstNodeKind::Dereference:
        if (vol(c, e))
            return false;
        [[fallthrough]];
    case AstNodeKind::Address:
        return unused_value_unary(c, x, w);
    case AstNodeKind::Comma: {
        if (x->is_lowered_increment())
            return false; /* lowered complex increment/decrement */
        uint32_t r = x->b;

        while (node_at(c, r)->op == AstNodeKind::Cast && !c->span[r].e &&
               node_at(c, r)->a)
            r = node_at(c, r)->a;
        if (node_at(c, r)->op == AstNodeKind::Number &&
            c->ipool[node_at(c, r)->a] == 0)
            return false; /* ((x = y), 0): the idiom */
        return unused_value_walk(c, x->b, w);
    }
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr: {
        UnusedValueState t{};

        if (!unused_value_walk(c, x->b, &t))
            return false;
        w->loc = x->loc, w->r[0] = node_range_bare(c, x->a),
        w->r[1] = node_range_bare(c, x->b), w->nr = 2;
        return true;
    }
    case AstNodeKind::Binary:
        w->loc = x->loc, w->r[0] = node_range_bare(c, x->a),
        w->r[1] = node_range_bare(c, x->b), w->nr = 2;
        return true;
    case AstNodeKind::Conditional: {
        UnusedValueState t{};

        if (x->b && !unused_value_walk(c, x->b, &t))
            return false;
        return unused_value_walk(c, x->c, w);
    }
    case AstNodeKind::Member:
        if (vol(c, e))
            return false;
        w->loc = c->span[e].e ? c->span[e].e : x->loc,
        w->r[0] = node_range_bare(c, x->a), w->nr = 1; /* the member's name */
        return true;
    case AstNodeKind::Index:
        if (vol(c, e))
            return false;
        w->loc = c->span[e].e ? c->span[e].e : x->loc,
        w->r[0] = node_range_bare(c, x->a), w->r[1] = node_range_bare(c, x->b),
        w->nr = 2;
        return true;
    case AstNodeKind::Variable:
        if (vol(c, e))
            return false; /* a volatile load */
        return unused_value_whole(c, e, w);
    case AstNodeKind::StatementExpression: {
        if (x->lowered_from() == AstNodeKind::Assign ||
            x->is_lowered_increment())
            return false; /* lowered atomic complex increment/decrement */
        uint32_t b = x->a, n = node_at(c, b)->c,
                 ls = n ? c->lists[node_at(c, b)->b + n - 1] : 0;

        while (ls && node_at(c, ls)->op == AstNodeKind::Label)
            ls = node_at(c, ls)->c;
        if (ls && node_at(c, ls)->op == AstNodeKind::Expression &&
            node_at(c, ls)->a)
            return unused_value_walk(c, node_at(c, ls)->a, w);
        if (type_is_void(c, x->ty))
            return false;
        w->loc = x->loc, w->r[0] = node_range_bare(c, e), w->nr = 1;
        return true;
    }
    case AstNodeKind::Cast: /* explicit */
        /* clang: nor one that comes from a macro, whatever its operand */
        if (x->cast_kind() == AstCastKind::Void ||
            (x->flags & AstNodeFlagFromMacro))
            return false;
        /* (__atomic_test_and_set's own conversion, not a written one) */
        if (x->cast_kind() == AstCastKind::Bool &&
            node_at(c, x->a)->op == AstNodeKind::Builtin &&
            node_at(c, x->a)->loc == x->loc)
            return false;
        w->loc = c->span[e].b, w->r[0] = node_range_bare(c, x->a), w->nr = 1;
        return true;
    default:
        return unused_value_whole(c, e, w);
    }
}

/* -Wunused-comparison: e, a dropped comparison (not parenthesized, not from a macro); true if it is one */
bool unused_comparison_check(Context *c, uint32_t e)
{
    if (node_at(c, e)->op != AstNodeKind::Binary ||
        !lex::token_is_comparison(node_at(c, e)->aux) ||
        (node_at(c, e)->flags &
         (AstNodeFlagParenthesized | AstNodeFlagFromMacro | AstNodeFlagError)))
        return false;
    {
        int k = node_at(c, e)->aux;
        uint32_t op = node_at(c, e)->loc;
        diag::Span r = {.b = node_range_bare(c, node_at(c, e)->a).b,
                        .e = node_range_bare(c, node_at(c, e)->b).e};
        bool eq =
            k == lex::LexTokenEqualEqual || k == lex::LexTokenExclamationEqual;

        if (report_warning(c, "unused-comparison", true, warning_group_all, op,
                           common::vspan(&r, 1), {},
                           "%s comparison result unused",
                           eq ? "equality" : "relational") &&
            k == lex::LexTokenEqualEqual) {
            diag::Span orr = {.b = op, .e = op + 2};
            diag::Fixit fx = {.b = op, .e = op + 2, .s = "=", .app = 0};
            diag::Info d = {.what = "note",
                            .loc = op,
                            .r = common::vspan(&orr, 1),
                            .fx = common::vspan(&fx, 1)};

            diag::report_extended(
                pp::diagnostics(c->p), &d,
                "use '=' to turn this equality comparison into an assignment");
        }
    }
    return true;
}

/* clang's MaybeDecrementCount: a discarded full expression that only assigns a local variable */
void unused_set_only_check(Context *c, uint32_t e)
{
    const Node *x = node_at(c, e);
    uint32_t v = 0;
    bool comp = false;

    if (x->op == AstNodeKind::Assign)
        v = x->a, comp = x->aux != 0;
    else if (x->op == AstNodeKind::PreIncrement ||
             x->op == AstNodeKind::PreDecrement ||
             x->op == AstNodeKind::PostIncrement ||
             x->op == AstNodeKind::PostDecrement)
        v = x->a, comp = true;
    else
        return;
    if (node_at(c, v)->op != AstNodeKind::Variable ||
        (node_at(c, v)->flags & AstNodeFlagParenthesized) ||
        (comp &&
         (ast_type_qualifiers(node_at(c, v)->ty) & AstQualifierVolatile)))
        return;
    if (c->syms[node_at(c, v)->a].nref &&
        c->syms[node_at(c, v)->a].nref != 0xffff)
        c->syms[node_at(c, v)->a].nref--;
}

/* -Wunused-value: e's value is dropped (a statement; comma: the left operand of a comma) */
void unused_value_check(Context *c, uint32_t e, bool comma)
{
    static constexpr std::array g = {"unused", "all", "most"};
    UnusedValueState w{};
    const char *ms = {};
    uint32_t ml = 0;

    if (!c->fn || !e || (node_at(c, e)->flags & AstNodeFlagError))
        return;
    if (comma && node_at(c, e)->op == AstNodeKind::Binary &&
        lex::token_is_comparison(node_at(c, e)->aux) &&
        !(node_at(c, e)->flags &
          (AstNodeFlagParenthesized | AstNodeFlagFromMacro)) &&
        (c->in_stmtexpr || unused_comparison_check(c, e)))
        return; /* a comparison: -Wunused-comparison instead */
    if (c->dead || !unused_value_walk(c, e, &w))
        return;
    if (node_at(c, e)->op == AstNodeKind::StatementExpression &&
        (node_at(c, e)->flags & AstNodeFlagFromMacro))
        return; /* clang: a statement expression from a macro */
    if (node_at(c, w.e)->op == AstNodeKind::Variable)
        ms = identifier_string(c->syms[node_at(c, w.e)->a].name),
        ml = static_cast<uint32_t>(
            identifier_length(c->syms[node_at(c, w.e)->a].name));
    report_runtime_defer(c, "unused-value", g, w.loc,
                         common::vspan(w.r.data(), w.nr), {ms, ml}, "%s",
                         comma ? "left operand of comma operator has no effect"
                               : "expression result unused");
}

} // namespace cc

} // extern "C++"
