/* vcc front end: -Wunused-value, -Wunused-result and -Wunused-comparison on a dropped value */
#include "cc-internal.h"

namespace cc
{

/*
 * -Wunused-result for the value e that is dropped: a call of a
 * warn_unused_result/nodiscard function; a statement expression: its last
 * expression statement (last: the whole value is dropped), else the others
 */
CC_PRIVATE void unused_result_check(cc::Context *c, uint32_t e, bool last)
{
    if (AST_NODE(e)->op == cc::AstNodeStatementExpression) {
        uint32_t b = AST_NODE(e)->a, n = AST_NODE(b)->c;
        /* clang: a statement expression from a macro (drmm_mutex_init) does not warn for its
		   value dropped */
        bool mac = last && (AST_NODE(e)->flags & cc::AstNodeFlagFromMacro);

        for (uint32_t i = 0; i < n; i++) {
            uint32_t s = c->lists[AST_NODE(b)->b + i];

            if (AST_NODE(s)->op == cc::AstNodeExpression && AST_NODE(s)->a &&
                (i + 1 < n ? !last : last && !mac))
                cc::unused_result_check(c, AST_NODE(s)->a, true);
        }
        return;
    }
    if (AST_NODE(e)->op == cc::AstNodeCall) {
        uint32_t f = AST_NODE(e)->a;

        while (AST_NODE(f)->op == cc::AstNodeCast && AST_NODE(f)->a)
            f = AST_NODE(f)->a;
        if (AST_NODE(f)->op == cc::AstNodeVariable &&
            (c->syms[AST_NODE(f)->a].flags &
             cc::AstSymbolFlagWarnUnusedResult)) {
            diag::Span r = cc::node_range(c, e);
            const Attrs *a = &c->attr[c->syms[AST_NODE(f)->a].attrs];

            cc::report_warning(
                c, "unused-result", true, nullptr,
                cc::node_range(c, AST_NODE(e)->a).b, &r, 1, nullptr, 0,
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

static bool vol(cc::Context *c, uint32_t e)
{
    return (AST_QUALIFIED_TYPE_QUALIFIERS(AST_NODE(e)->ty) &
            cc::AstQualifierVolatile) != 0;
}

static bool unused_value_walk(cc::Context *c, uint32_t e,
                              cc::UnusedValueState *w)
{
    const cc::Node *x = nullptr;

    for (;;) {
        x = AST_NODE(e);
        if (x->op == cc::AstNodeCast && !c->span[e].e && x->a) { /* implicit */
            if (vol(c, x->a) && (AST_NODE(x->a)->flags & cc::AstNodeFlagLvalue))
                return false; /* a volatile load */
            e = x->a;
            continue;
        }
        break;
    }
    w->e = e, w->nr = 0;
    switch (x->op) {
    case cc::AstNodePreIncrement:
    case cc::AstNodePreDecrement:
    case cc::AstNodePostIncrement:
    case cc::AstNodePostDecrement:
    case cc::AstNodeAssign:
    case cc::AstNodeCall:
    case cc::AstNodeBuiltin:
    case cc::AstNodeVaArg:
    case cc::AstNodeZero:
    case cc::AstNodeNone:
        return false;
    case cc::AstNodeUnary:
        if (x->aux == lex::LexTokenPlus || x->aux == lex::LexTokenMinus ||
            x->aux == lex::LexTokenTilde || x->aux == lex::LexTokenExclamation)
            goto unop;
        return false;
    case cc::AstNodeDereference:
        if (vol(c, e))
            return false;
        [[fallthrough]];
    case cc::AstNodeAddress:
    unop:
        w->loc = x->loc, w->r[0] = cc::node_range_bare(c, x->a), w->nr = 1;
        return true;
    case cc::AstNodeComma: {
        if (x->aux == cc::AstNodePreIncrement ||
            x->aux == cc::AstNodePreDecrement ||
            x->aux == cc::AstNodePostIncrement ||
            x->aux == cc::AstNodePostDecrement)
            return false; /* lowered complex increment/decrement */
        uint32_t r = x->b;

        while (AST_NODE(r)->op == cc::AstNodeCast && !c->span[r].e &&
               AST_NODE(r)->a)
            r = AST_NODE(r)->a;
        if (AST_NODE(r)->op == cc::AstNodeNumber &&
            c->ipool[AST_NODE(r)->a] == 0)
            return false; /* ((x = y), 0): the idiom */
        return cc::unused_value_walk(c, x->b, w);
    }
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr: {
        cc::UnusedValueState t{};

        if (!cc::unused_value_walk(c, x->b, &t))
            return false;
        w->loc = x->loc, w->r[0] = cc::node_range_bare(c, x->a),
        w->r[1] = cc::node_range_bare(c, x->b), w->nr = 2;
        return true;
    }
    case cc::AstNodeBinary:
        w->loc = x->loc, w->r[0] = cc::node_range_bare(c, x->a),
        w->r[1] = cc::node_range_bare(c, x->b), w->nr = 2;
        return true;
    case cc::AstNodeConditional: {
        cc::UnusedValueState t{};

        if (x->b && !cc::unused_value_walk(c, x->b, &t))
            return false;
        return cc::unused_value_walk(c, x->c, w);
    }
    case cc::AstNodeMember:
        if (vol(c, e))
            return false;
        w->loc = c->span[e].e ? c->span[e].e : x->loc,
        w->r[0] = cc::node_range_bare(c, x->a),
        w->nr = 1; /* the member's name */
        return true;
    case cc::AstNodeIndex:
        if (vol(c, e))
            return false;
        w->loc = c->span[e].e ? c->span[e].e : x->loc,
        w->r[0] = cc::node_range_bare(c, x->a),
        w->r[1] = cc::node_range_bare(c, x->b), w->nr = 2;
        return true;
    case cc::AstNodeVariable:
        if (vol(c, e))
            return false; /* a volatile load */
        goto plain;
    case cc::AstNodeStatementExpression: {
        if (x->aux == cc::AstNodeAssign || x->aux == cc::AstNodePreIncrement ||
            x->aux == cc::AstNodePreDecrement ||
            x->aux == cc::AstNodePostIncrement ||
            x->aux == cc::AstNodePostDecrement)
            return false; /* lowered atomic complex increment/decrement */
        uint32_t b = x->a, n = AST_NODE(b)->c,
                 ls = n ? c->lists[AST_NODE(b)->b + n - 1] : 0;

        while (ls && AST_NODE(ls)->op == cc::AstNodeLabel)
            ls = AST_NODE(ls)->c;
        if (ls && AST_NODE(ls)->op == cc::AstNodeExpression && AST_NODE(ls)->a)
            return cc::unused_value_walk(c, AST_NODE(ls)->a, w);
        if (cc::type_is_void(c, x->ty))
            return false;
        w->loc = x->loc, w->r[0] = cc::node_range_bare(c, e), w->nr = 1;
        return true;
    }
    case cc::AstNodeCast: /* explicit */
        /* clang: nor one that comes from a macro, whatever its operand */
        if (x->aux == cc::AstCastVoid || (x->flags & cc::AstNodeFlagFromMacro))
            return false;
        w->loc = c->span[e].b, w->r[0] = cc::node_range_bare(c, x->a),
        w->nr = 1;
        return true;
    default:
    plain:
        w->loc = cc::node_range_bare(c, e).b,
        w->r[0] = cc::node_range_bare(c, e), w->nr = 1;
        return true;
    }
}

/* -Wunused-comparison: e, a dropped comparison (not parenthesized, not from a macro); true if it is one */
CC_PRIVATE bool unused_comparison_check(cc::Context *c, uint32_t e)
{
    if (AST_NODE(e)->op != cc::AstNodeBinary ||
        !lex::token_is_comparison(AST_NODE(e)->aux) ||
        (AST_NODE(e)->flags &
         (cc::AstNodeFlagParenthesized | cc::AstNodeFlagFromMacro |
          cc::AstNodeFlagError)))
        return false;
    {
        int k = AST_NODE(e)->aux;
        uint32_t op = AST_NODE(e)->loc;
        diag::Span r = {.b = cc::node_range_bare(c, AST_NODE(e)->a).b,
                        .e = cc::node_range_bare(c, AST_NODE(e)->b).e};
        bool eq =
            k == lex::LexTokenEqualEqual || k == lex::LexTokenExclamationEqual;

        if (cc::report_warning(c, "unused-comparison", true,
                               cc::warning_group_all, op, &r, 1, nullptr, 0,
                               "%s comparison result unused",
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
CC_PRIVATE void unused_set_only_check(cc::Context *c, uint32_t e)
{
    const cc::Node *x = AST_NODE(e);
    uint32_t v = 0;
    bool comp = false;

    if (x->op == cc::AstNodeAssign)
        v = x->a, comp = x->aux != 0;
    else if (x->op == cc::AstNodePreIncrement ||
             x->op == cc::AstNodePreDecrement ||
             x->op == cc::AstNodePostIncrement ||
             x->op == cc::AstNodePostDecrement)
        v = x->a, comp = true;
    else
        return;
    if (AST_NODE(v)->op != cc::AstNodeVariable ||
        (AST_NODE(v)->flags & cc::AstNodeFlagParenthesized) ||
        (comp && (AST_QUALIFIED_TYPE_QUALIFIERS(AST_NODE(v)->ty) &
                  cc::AstQualifierVolatile)))
        return;
    if (c->syms[AST_NODE(v)->a].nref && c->syms[AST_NODE(v)->a].nref != 0xffff)
        c->syms[AST_NODE(v)->a].nref--;
}

/* -Wunused-value: e's value is dropped (a statement; comma: the left operand of a comma) */
CC_PRIVATE void unused_value_check(cc::Context *c, uint32_t e, bool comma)
{
    static constexpr const char *const g[] = {"unused", "all", "most", nullptr};
    cc::UnusedValueState w{};
    const char *ms = nullptr;
    uint32_t ml = 0;

    if (!c->fn || !e || (AST_NODE(e)->flags & cc::AstNodeFlagError))
        return;
    if (comma && AST_NODE(e)->op == cc::AstNodeBinary &&
        lex::token_is_comparison(AST_NODE(e)->aux) &&
        !(AST_NODE(e)->flags &
          (cc::AstNodeFlagParenthesized | cc::AstNodeFlagFromMacro)) &&
        (c->in_stmtexpr || cc::unused_comparison_check(c, e)))
        return; /* a comparison: -Wunused-comparison instead */
    if (c->dead || !cc::unused_value_walk(c, e, &w))
        return;
    if (AST_NODE(e)->op == cc::AstNodeStatementExpression &&
        (AST_NODE(e)->flags & cc::AstNodeFlagFromMacro))
        return; /* clang: a statement expression from a macro */
    if (AST_NODE(w.e)->op == cc::AstNodeVariable)
        ms = cc::identifier_string(c->syms[AST_NODE(w.e)->a].name),
        ml = static_cast<uint32_t>(
            cc::identifier_length(c->syms[AST_NODE(w.e)->a].name));
    const char *selected = nullptr;
    if (comma) {
        selected = "left operand of comma operator has no effect";
    } else {
        selected = "expression result unused";
    }
    cc::report_runtime_defer(c, "unused-value", g, w.loc, w.r, w.nr, ms, ml,
                             "%s", selected);
}

} // namespace cc
