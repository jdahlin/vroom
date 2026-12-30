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
void unused_result_check(cc::Context *c, uint32_t e, bool last)
{
    if (cc::node_at(c, e)->op == cc::AstNodeStatementExpression) {
        uint32_t b = cc::node_at(c, e)->a, n = cc::node_at(c, b)->c;
        /* clang: a statement expression from a macro (drmm_mutex_init) does not warn for its
		   value dropped */
        bool mac =
            last && (cc::node_at(c, e)->flags & cc::AstNodeFlagFromMacro);

        for (uint32_t i = 0; i < n; i++) {
            uint32_t s = c->lists[cc::node_at(c, b)->b + i];

            if (cc::node_at(c, s)->op == cc::AstNodeExpression &&
                cc::node_at(c, s)->a && (i + 1 < n ? !last : last && !mac))
                cc::unused_result_check(c, cc::node_at(c, s)->a, true);
        }
        return;
    }
    if (cc::node_at(c, e)->op == cc::AstNodeCall) {
        uint32_t f = cc::node_at(c, e)->a;

        while (cc::node_at(c, f)->op == cc::AstNodeCast && cc::node_at(c, f)->a)
            f = cc::node_at(c, f)->a;
        if (cc::node_at(c, f)->op == cc::AstNodeVariable &&
            (c->syms[cc::node_at(c, f)->a].flags &
             cc::AstSymbolFlagWarnUnusedResult)) {
            diag::Span r = cc::node_range(c, e);
            const Attrs *a = &c->attr[c->syms[cc::node_at(c, f)->a].attrs];

            cc::report_warning(
                c, "unused-result", true, nullptr,
                cc::node_range(c, cc::node_at(c, e)->a).b, &r, 1, nullptr, 0,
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
    return (cc::ast_type_qualifiers(cc::node_at(c, e)->ty) &
            cc::AstQualifierVolatile) != 0;
}

static bool unused_value_walk(cc::Context *c, uint32_t e,
                              cc::UnusedValueState *w)
{
    const cc::Node *x = nullptr;

    for (;;) {
        x = cc::node_at(c, e);
        if (x->op == cc::AstNodeCast && !c->span[e].e && x->a) { /* implicit */
            if (vol(c, x->a) &&
                (cc::node_at(c, x->a)->flags & cc::AstNodeFlagLvalue))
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

        while (cc::node_at(c, r)->op == cc::AstNodeCast && !c->span[r].e &&
               cc::node_at(c, r)->a)
            r = cc::node_at(c, r)->a;
        if (cc::node_at(c, r)->op == cc::AstNodeNumber &&
            c->ipool[cc::node_at(c, r)->a] == 0)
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
        uint32_t b = x->a, n = cc::node_at(c, b)->c,
                 ls = n ? c->lists[cc::node_at(c, b)->b + n - 1] : 0;

        while (ls && cc::node_at(c, ls)->op == cc::AstNodeLabel)
            ls = cc::node_at(c, ls)->c;
        if (ls && cc::node_at(c, ls)->op == cc::AstNodeExpression &&
            cc::node_at(c, ls)->a)
            return cc::unused_value_walk(c, cc::node_at(c, ls)->a, w);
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
bool unused_comparison_check(cc::Context *c, uint32_t e)
{
    if (cc::node_at(c, e)->op != cc::AstNodeBinary ||
        !lex::token_is_comparison(cc::node_at(c, e)->aux) ||
        (cc::node_at(c, e)->flags &
         (cc::AstNodeFlagParenthesized | cc::AstNodeFlagFromMacro |
          cc::AstNodeFlagError)))
        return false;
    {
        int k = cc::node_at(c, e)->aux;
        uint32_t op = cc::node_at(c, e)->loc;
        diag::Span r = {.b = cc::node_range_bare(c, cc::node_at(c, e)->a).b,
                        .e = cc::node_range_bare(c, cc::node_at(c, e)->b).e};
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
void unused_set_only_check(cc::Context *c, uint32_t e)
{
    const cc::Node *x = cc::node_at(c, e);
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
    if (cc::node_at(c, v)->op != cc::AstNodeVariable ||
        (cc::node_at(c, v)->flags & cc::AstNodeFlagParenthesized) ||
        (comp && (cc::ast_type_qualifiers(cc::node_at(c, v)->ty) &
                  cc::AstQualifierVolatile)))
        return;
    if (c->syms[cc::node_at(c, v)->a].nref &&
        c->syms[cc::node_at(c, v)->a].nref != 0xffff)
        c->syms[cc::node_at(c, v)->a].nref--;
}

/* -Wunused-value: e's value is dropped (a statement; comma: the left operand of a comma) */
void unused_value_check(cc::Context *c, uint32_t e, bool comma)
{
    static constexpr const char *const g[] = {"unused", "all", "most", nullptr};
    cc::UnusedValueState w{};
    const char *ms = nullptr;
    uint32_t ml = 0;

    if (!c->fn || !e || (cc::node_at(c, e)->flags & cc::AstNodeFlagError))
        return;
    if (comma && cc::node_at(c, e)->op == cc::AstNodeBinary &&
        lex::token_is_comparison(cc::node_at(c, e)->aux) &&
        !(cc::node_at(c, e)->flags &
          (cc::AstNodeFlagParenthesized | cc::AstNodeFlagFromMacro)) &&
        (c->in_stmtexpr || cc::unused_comparison_check(c, e)))
        return; /* a comparison: -Wunused-comparison instead */
    if (c->dead || !cc::unused_value_walk(c, e, &w))
        return;
    if (cc::node_at(c, e)->op == cc::AstNodeStatementExpression &&
        (cc::node_at(c, e)->flags & cc::AstNodeFlagFromMacro))
        return; /* clang: a statement expression from a macro */
    if (cc::node_at(c, w.e)->op == cc::AstNodeVariable)
        ms = cc::identifier_string(c->syms[cc::node_at(c, w.e)->a].name),
        ml = static_cast<uint32_t>(
            cc::identifier_length(c->syms[cc::node_at(c, w.e)->a].name));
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

} // extern "C++"
