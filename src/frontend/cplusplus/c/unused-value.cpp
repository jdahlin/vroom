/* vcc front end: -Wunused-value, -Wunused-result and -Wunused-comparison on a dropped value */
module;

#include <stdint.h>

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
    if (node_at(c, e)->op == AstNodeStatementExpression) {
        uint32_t b = node_at(c, e)->a, n = node_at(c, b)->c;
        /* clang: a statement expression from a macro (drmm_mutex_init) does not warn for its
		   value dropped */
        bool mac = last && (node_at(c, e)->flags & AstNodeFlagFromMacro);

        for (uint32_t i = 0; i < n; i++) {
            uint32_t s = c->lists[node_at(c, b)->b + i];

            if (node_at(c, s)->op == AstNodeExpression && node_at(c, s)->a &&
                (i + 1 < n ? !last : last && !mac))
                unused_result_check(c, node_at(c, s)->a, true);
        }
        return;
    }
    if (node_at(c, e)->op == AstNodeCall) {
        uint32_t f = node_at(c, e)->a;

        while (node_at(c, f)->op == AstNodeCast && node_at(c, f)->a)
            f = node_at(c, f)->a;
        if (node_at(c, f)->op == AstNodeVariable &&
            (c->syms[node_at(c, f)->a].flags & AstSymbolFlagWarnUnusedResult)) {
            diag::Span r = node_range(c, e);
            const Attrs *a = &c->attr[c->syms[node_at(c, f)->a].attrs];

            report_warning(c, "unused-result", true, nullptr,
                           node_range(c, node_at(c, e)->a).b, &r, 1, nullptr, 0,
                           "ignoring return value of function declared with "
                           "'%s' attribute",
                           a->wur == 2 ? "nodiscard" : "warn_unused_result");
        }
    }
}

/* clang's Expr::isUnusedResultAWarning: does dropping e's value warn, where */
struct UnusedValueState {
    uint32_t loc;
    diag::Span r[2];
    int nr;
    uint32_t e;
};

static bool vol(Context *c, uint32_t e)
{
    return (ast_type_qualifiers(node_at(c, e)->ty) & AstQualifierVolatile) != 0;
}

static bool unused_value_walk(Context *c, uint32_t e, UnusedValueState *w)
{
    const Node *x = nullptr;

    for (;;) {
        x = node_at(c, e);
        if (x->op == AstNodeCast && !c->span[e].e && x->a) { /* implicit */
            if (vol(c, x->a) && (node_at(c, x->a)->flags & AstNodeFlagLvalue))
                return false; /* a volatile load */
            e = x->a;
            continue;
        }
        break;
    }
    w->e = e, w->nr = 0;
    switch (x->op) {
    case AstNodePreIncrement:
    case AstNodePreDecrement:
    case AstNodePostIncrement:
    case AstNodePostDecrement:
    case AstNodeAssign:
    case AstNodeCall:
    case AstNodeBuiltin:
    case AstNodeVaArg:
    case AstNodeZero:
    case AstNodeNone:
        return false;
    case AstNodeUnary:
        if (x->aux == lex::LexTokenPlus || x->aux == lex::LexTokenMinus ||
            x->aux == lex::LexTokenTilde || x->aux == lex::LexTokenExclamation)
            goto unop;
        return false;
    case AstNodeDereference:
        if (vol(c, e))
            return false;
        [[fallthrough]];
    case AstNodeAddress:
    unop:
        w->loc = x->loc, w->r[0] = node_range_bare(c, x->a), w->nr = 1;
        return true;
    case AstNodeComma: {
        if (x->aux == AstNodePreIncrement || x->aux == AstNodePreDecrement ||
            x->aux == AstNodePostIncrement || x->aux == AstNodePostDecrement)
            return false; /* lowered complex increment/decrement */
        uint32_t r = x->b;

        while (node_at(c, r)->op == AstNodeCast && !c->span[r].e &&
               node_at(c, r)->a)
            r = node_at(c, r)->a;
        if (node_at(c, r)->op == AstNodeNumber &&
            c->ipool[node_at(c, r)->a] == 0)
            return false; /* ((x = y), 0): the idiom */
        return unused_value_walk(c, x->b, w);
    }
    case AstNodeLogicalAnd:
    case AstNodeLogicalOr: {
        UnusedValueState t{};

        if (!unused_value_walk(c, x->b, &t))
            return false;
        w->loc = x->loc, w->r[0] = node_range_bare(c, x->a),
        w->r[1] = node_range_bare(c, x->b), w->nr = 2;
        return true;
    }
    case AstNodeBinary:
        w->loc = x->loc, w->r[0] = node_range_bare(c, x->a),
        w->r[1] = node_range_bare(c, x->b), w->nr = 2;
        return true;
    case AstNodeConditional: {
        UnusedValueState t{};

        if (x->b && !unused_value_walk(c, x->b, &t))
            return false;
        return unused_value_walk(c, x->c, w);
    }
    case AstNodeMember:
        if (vol(c, e))
            return false;
        w->loc = c->span[e].e ? c->span[e].e : x->loc,
        w->r[0] = node_range_bare(c, x->a), w->nr = 1; /* the member's name */
        return true;
    case AstNodeIndex:
        if (vol(c, e))
            return false;
        w->loc = c->span[e].e ? c->span[e].e : x->loc,
        w->r[0] = node_range_bare(c, x->a), w->r[1] = node_range_bare(c, x->b),
        w->nr = 2;
        return true;
    case AstNodeVariable:
        if (vol(c, e))
            return false; /* a volatile load */
        goto plain;
    case AstNodeStatementExpression: {
        if (x->aux == AstNodeAssign || x->aux == AstNodePreIncrement ||
            x->aux == AstNodePreDecrement || x->aux == AstNodePostIncrement ||
            x->aux == AstNodePostDecrement)
            return false; /* lowered atomic complex increment/decrement */
        uint32_t b = x->a, n = node_at(c, b)->c,
                 ls = n ? c->lists[node_at(c, b)->b + n - 1] : 0;

        while (ls && node_at(c, ls)->op == AstNodeLabel)
            ls = node_at(c, ls)->c;
        if (ls && node_at(c, ls)->op == AstNodeExpression && node_at(c, ls)->a)
            return unused_value_walk(c, node_at(c, ls)->a, w);
        if (type_is_void(c, x->ty))
            return false;
        w->loc = x->loc, w->r[0] = node_range_bare(c, e), w->nr = 1;
        return true;
    }
    case AstNodeCast: /* explicit */
        /* clang: nor one that comes from a macro, whatever its operand */
        if (x->aux == AstCastVoid || (x->flags & AstNodeFlagFromMacro))
            return false;
        w->loc = c->span[e].b, w->r[0] = node_range_bare(c, x->a), w->nr = 1;
        return true;
    default:
    plain:
        w->loc = node_range_bare(c, e).b, w->r[0] = node_range_bare(c, e),
        w->nr = 1;
        return true;
    }
}

/* -Wunused-comparison: e, a dropped comparison (not parenthesized, not from a macro); true if it is one */
bool unused_comparison_check(Context *c, uint32_t e)
{
    if (node_at(c, e)->op != AstNodeBinary ||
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
                           &r, 1, nullptr, 0, "%s comparison result unused",
                           eq ? "equality" : "relational") &&
            k == lex::LexTokenEqualEqual) {
            diag::Span orr = {.b = op, .e = op + 2};
            diag::Fixit fx = {.b = op, .e = op + 2, .s = "=", .app = 0};
            diag::Info d = {.what = "note",
                            .loc = op,
                            .r = &orr,
                            .nr = 1,
                            .fx = &fx,
                            .nfx = 1,
                            .ms = nullptr,
                            .mlen = 0};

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

    if (x->op == AstNodeAssign)
        v = x->a, comp = x->aux != 0;
    else if (x->op == AstNodePreIncrement || x->op == AstNodePreDecrement ||
             x->op == AstNodePostIncrement || x->op == AstNodePostDecrement)
        v = x->a, comp = true;
    else
        return;
    if (node_at(c, v)->op != AstNodeVariable ||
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
    static constexpr const char *const g[] = {"unused", "all", "most", nullptr};
    UnusedValueState w{};
    const char *ms = nullptr;
    uint32_t ml = 0;

    if (!c->fn || !e || (node_at(c, e)->flags & AstNodeFlagError))
        return;
    if (comma && node_at(c, e)->op == AstNodeBinary &&
        lex::token_is_comparison(node_at(c, e)->aux) &&
        !(node_at(c, e)->flags &
          (AstNodeFlagParenthesized | AstNodeFlagFromMacro)) &&
        (c->in_stmtexpr || unused_comparison_check(c, e)))
        return; /* a comparison: -Wunused-comparison instead */
    if (c->dead || !unused_value_walk(c, e, &w))
        return;
    if (node_at(c, e)->op == AstNodeStatementExpression &&
        (node_at(c, e)->flags & AstNodeFlagFromMacro))
        return; /* clang: a statement expression from a macro */
    if (node_at(c, w.e)->op == AstNodeVariable)
        ms = identifier_string(c->syms[node_at(c, w.e)->a].name),
        ml = static_cast<uint32_t>(
            identifier_length(c->syms[node_at(c, w.e)->a].name));
    const char *selected = nullptr;
    if (comma) {
        selected = "left operand of comma operator has no effect";
    } else {
        selected = "expression result unused";
    }
    report_runtime_defer(c, "unused-value", g, w.loc, w.r, w.nr, ms, ml, "%s",
                         selected);
}

} // namespace cc

} // extern "C++"
