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
    if (AST_NODE(e)->op == cc::AST_NODE_STATEMENT_EXPRESSION) {
        uint32_t b = AST_NODE(e)->a, n = AST_NODE(b)->c;
        /* clang: a statement expression from a macro (drmm_mutex_init) does not warn for its
		   value dropped */
        bool mac = last && (AST_NODE(e)->flags & cc::AST_NODE_FLAG_FROM_MACRO);

        for (uint32_t i = 0; i < n; i++) {
            uint32_t s = c->lists[AST_NODE(b)->b + i];

            if (AST_NODE(s)->op == cc::AST_NODE_EXPRESSION && AST_NODE(s)->a &&
                (i + 1 < n ? !last : last && !mac))
                cc::unused_result_check(c, AST_NODE(s)->a, true);
        }
        return;
    }
    if (AST_NODE(e)->op == cc::AST_NODE_CALL) {
        uint32_t f = AST_NODE(e)->a;

        while (AST_NODE(f)->op == cc::AST_NODE_CAST && AST_NODE(f)->a)
            f = AST_NODE(f)->a;
        if (AST_NODE(f)->op == cc::AST_NODE_VARIABLE &&
            (c->syms[AST_NODE(f)->a].flags &
             cc::AST_SYMBOL_FLAG_WARN_UNUSED_RESULT)) {
            pp::diag_span r = cc::node_range(c, e);
            const attrs *a = &c->attr[c->syms[AST_NODE(f)->a].attrs];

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
    pp::diag_span r[2];
    int nr;
    uint32_t e;
};

static bool vol(cc::Context *c, uint32_t e)
{
    return (AST_QUALIFIED_TYPE_QUALIFIERS(AST_NODE(e)->ty) &
            cc::AST_QUALIFIER_VOLATILE) != 0;
}

static bool unused_value_walk(cc::Context *c, uint32_t e,
                              cc::UnusedValueState *w)
{
    const cc::node *x;

    for (;;) {
        x = AST_NODE(e);
        if (x->op == cc::AST_NODE_CAST && !c->span[e].e &&
            x->a) { /* implicit */
            if (vol(c, x->a) &&
                (AST_NODE(x->a)->flags & cc::AST_NODE_FLAG_LVALUE))
                return false; /* a volatile load */
            e = x->a;
            continue;
        }
        break;
    }
    w->e = e, w->nr = 0;
    switch (x->op) {
    case cc::AST_NODE_PRE_INCREMENT:
    case cc::AST_NODE_PRE_DECREMENT:
    case cc::AST_NODE_POST_INCREMENT:
    case cc::AST_NODE_POST_DECREMENT:
    case cc::AST_NODE_ASSIGN:
    case cc::AST_NODE_CALL:
    case cc::AST_NODE_BUILTIN:
    case cc::AST_NODE_VA_ARG:
    case cc::AST_NODE_ZERO:
    case cc::AST_NODE_NONE:
        return false;
    case cc::AST_NODE_UNARY:
        if (x->aux == lex::LEX_TOKEN_PLUS || x->aux == lex::LEX_TOKEN_MINUS ||
            x->aux == lex::LEX_TOKEN_TILDE ||
            x->aux == lex::LEX_TOKEN_EXCLAMATION)
            goto unop;
        return false;
    case cc::AST_NODE_DEREFERENCE:
        if (vol(c, e))
            return false;
        __attribute__((fallthrough));
    case cc::AST_NODE_ADDRESS:
    unop:
        w->loc = x->loc, w->r[0] = cc::node_range_bare(c, x->a), w->nr = 1;
        return true;
    case cc::AST_NODE_COMMA: {
        if (x->aux == cc::AST_NODE_PRE_INCREMENT ||
            x->aux == cc::AST_NODE_PRE_DECREMENT ||
            x->aux == cc::AST_NODE_POST_INCREMENT ||
            x->aux == cc::AST_NODE_POST_DECREMENT)
            return false; /* lowered complex increment/decrement */
        uint32_t r = x->b;

        while (AST_NODE(r)->op == cc::AST_NODE_CAST && !c->span[r].e &&
               AST_NODE(r)->a)
            r = AST_NODE(r)->a;
        if (AST_NODE(r)->op == cc::AST_NODE_NUMBER &&
            c->ipool[AST_NODE(r)->a] == 0)
            return false; /* ((x = y), 0): the idiom */
        return cc::unused_value_walk(c, x->b, w);
    }
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR: {
        cc::UnusedValueState t;

        if (!cc::unused_value_walk(c, x->b, &t))
            return false;
        w->loc = x->loc, w->r[0] = cc::node_range_bare(c, x->a),
        w->r[1] = cc::node_range_bare(c, x->b), w->nr = 2;
        return true;
    }
    case cc::AST_NODE_BINARY:
        w->loc = x->loc, w->r[0] = cc::node_range_bare(c, x->a),
        w->r[1] = cc::node_range_bare(c, x->b), w->nr = 2;
        return true;
    case cc::AST_NODE_CONDITIONAL: {
        cc::UnusedValueState t;

        if (x->b && !cc::unused_value_walk(c, x->b, &t))
            return false;
        return cc::unused_value_walk(c, x->c, w);
    }
    case cc::AST_NODE_MEMBER:
        if (vol(c, e))
            return false;
        w->loc = c->span[e].e ? c->span[e].e : x->loc,
        w->r[0] = cc::node_range_bare(c, x->a),
        w->nr = 1; /* the member's name */
        return true;
    case cc::AST_NODE_INDEX:
        if (vol(c, e))
            return false;
        w->loc = c->span[e].e ? c->span[e].e : x->loc,
        w->r[0] = cc::node_range_bare(c, x->a),
        w->r[1] = cc::node_range_bare(c, x->b), w->nr = 2;
        return true;
    case cc::AST_NODE_VARIABLE:
        if (vol(c, e))
            return false; /* a volatile load */
        goto plain;
    case cc::AST_NODE_STATEMENT_EXPRESSION: {
        if (x->aux == cc::AST_NODE_ASSIGN ||
            x->aux == cc::AST_NODE_PRE_INCREMENT ||
            x->aux == cc::AST_NODE_PRE_DECREMENT ||
            x->aux == cc::AST_NODE_POST_INCREMENT ||
            x->aux == cc::AST_NODE_POST_DECREMENT)
            return false; /* lowered atomic complex increment/decrement */
        uint32_t b = x->a, n = AST_NODE(b)->c,
                 ls = n ? c->lists[AST_NODE(b)->b + n - 1] : 0;

        while (ls && AST_NODE(ls)->op == cc::AST_NODE_LABEL)
            ls = AST_NODE(ls)->c;
        if (ls && AST_NODE(ls)->op == cc::AST_NODE_EXPRESSION &&
            AST_NODE(ls)->a)
            return cc::unused_value_walk(c, AST_NODE(ls)->a, w);
        if (cc::type_is_void(c, x->ty))
            return false;
        w->loc = x->loc, w->r[0] = cc::node_range_bare(c, e), w->nr = 1;
        return true;
    }
    case cc::AST_NODE_CAST: /* explicit */
        if (x->aux == cc::AST_CAST_VOID)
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
    if (AST_NODE(e)->op != cc::AST_NODE_BINARY ||
        !lex::token_is_comparison(AST_NODE(e)->aux) ||
        (AST_NODE(e)->flags &
         (cc::AST_NODE_FLAG_PARENTHESIZED | cc::AST_NODE_FLAG_FROM_MACRO |
          cc::AST_NODE_FLAG_ERROR)))
        return false;
    {
        int k = AST_NODE(e)->aux;
        uint32_t op = AST_NODE(e)->loc;
        pp::diag_span r = {.b = cc::node_range_bare(c, AST_NODE(e)->a).b,
                           .e = cc::node_range_bare(c, AST_NODE(e)->b).e};
        bool eq = k == lex::LEX_TOKEN_EQUAL_EQUAL ||
                  k == lex::LEX_TOKEN_EXCLAMATION_EQUAL;

        if (cc::report_warning(c, "unused-comparison", true,
                               cc::warning_group_all, op, &r, 1, nullptr, 0,
                               "%s comparison result unused",
                               eq ? "equality" : "relational") &&
            k == lex::LEX_TOKEN_EQUAL_EQUAL) {
            pp::diag_span orr = {.b = op, .e = op + 2};
            pp::diag_fixit fx = {.b = op, .e = op + 2, .s = "=", .app = 0};
            pp::diag_info d = {.what = "note",
                               .loc = op,
                               .r = &orr,
                               .nr = 1,
                               .fx = &fx,
                               .nfx = 1,
                               .ms = nullptr,
                               .mlen = 0};

            pp::diag_report_extended(
                c->p, &d,
                "use '=' to turn this equality comparison into an assignment");
        }
    }
    return true;
}

/* clang's MaybeDecrementCount: a discarded full expression that only assigns a local variable */
CC_PRIVATE void unused_set_only_check(cc::Context *c, uint32_t e)
{
    const cc::node *x = AST_NODE(e);
    uint32_t v;
    bool comp;

    if (x->op == cc::AST_NODE_ASSIGN)
        v = x->a, comp = x->aux != 0;
    else if (x->op == cc::AST_NODE_PRE_INCREMENT ||
             x->op == cc::AST_NODE_PRE_DECREMENT ||
             x->op == cc::AST_NODE_POST_INCREMENT ||
             x->op == cc::AST_NODE_POST_DECREMENT)
        v = x->a, comp = true;
    else
        return;
    if (AST_NODE(v)->op != cc::AST_NODE_VARIABLE ||
        (AST_NODE(v)->flags & cc::AST_NODE_FLAG_PARENTHESIZED) ||
        (comp && (AST_QUALIFIED_TYPE_QUALIFIERS(AST_NODE(v)->ty) &
                  cc::AST_QUALIFIER_VOLATILE)))
        return;
    if (c->syms[AST_NODE(v)->a].nref && c->syms[AST_NODE(v)->a].nref != 0xffff)
        c->syms[AST_NODE(v)->a].nref--;
}

/* -Wunused-value: e's value is dropped (a statement; comma: the left operand of a comma) */
CC_PRIVATE void unused_value_check(cc::Context *c, uint32_t e, bool comma)
{
    static const char *const g[] = {"unused", "all", "most", nullptr};
    cc::UnusedValueState w;
    const char *ms = nullptr;
    uint32_t ml = 0;

    if (!c->fn || !e || (AST_NODE(e)->flags & cc::AST_NODE_FLAG_ERROR))
        return;
    if (comma && AST_NODE(e)->op == cc::AST_NODE_BINARY &&
        lex::token_is_comparison(AST_NODE(e)->aux) &&
        !(AST_NODE(e)->flags &
          (cc::AST_NODE_FLAG_PARENTHESIZED | cc::AST_NODE_FLAG_FROM_MACRO)) &&
        (c->in_stmtexpr || cc::unused_comparison_check(c, e)))
        return; /* a comparison: -Wunused-comparison instead */
    if (c->dead || !cc::unused_value_walk(c, e, &w))
        return;
    if (AST_NODE(e)->op == cc::AST_NODE_STATEMENT_EXPRESSION &&
        (AST_NODE(e)->flags & cc::AST_NODE_FLAG_FROM_MACRO))
        return; /* clang: a statement expression from a macro */
    if (AST_NODE(w.e)->op == cc::AST_NODE_VARIABLE)
        ms = cc::identifier_string(c->syms[AST_NODE(w.e)->a].name),
        ml = static_cast<uint32_t>(
            cc::identifier_length(c->syms[AST_NODE(w.e)->a].name));
    const char *selected;
    if (comma) {
        selected = "left operand of comma operator has no effect";
    } else {
        selected = "expression result unused";
    }
    cc::report_runtime_defer(c, "unused-value", g, w.loc, w.r, w.nr, ms, ml,
                             "%s", selected);
}

} // namespace cc
