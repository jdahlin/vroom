/* vcc front end: can a function body fall off its end (clang's CheckFallThrough, -Wreturn-type, -Winvalid-noreturn) */
#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

/*
 * Reachability over the statement tree, as clang's CFG sees it: constant
 * conditions prune branches (if (0), while (1), a constant switch), calls
 * of noreturn functions end a path, goto/labels by a fixpoint over the
 * labels (computed goto: every label whose address is taken).
 */

/* a condition: 1 constant true, 0 constant false, -1 not constant */
CC_PRIVATE int reach_condition_constant(cc::ReachState *f, uint32_t n)
{
    cc::Value cv{};

    cc::Context *c = f->c;

    if (!n)
        return 1; /* for (;;) */
    if (cc::eval(c, n, &cv) && cv.kind == cc::CcValueInteger)
        return cv.i != 0;
    /* clang's tryEvaluateBool: && and || with one known side, !, a const variable's initializer */
    switch (cc::node_at(c, n)->op) {
    case cc::AstNodeLogicalOr: {
        int a = cc::reach_condition_constant(f, cc::node_at(c, n)->a), b = 0;

        if (a == 1)
            return 1;
        b = cc::reach_condition_constant(f, cc::node_at(c, n)->b);
        if (b == 1) {
            return 1;
        }
        if (a == 0 && b == 0) {
            return 0;
        }
        return -1;
    }
    case cc::AstNodeLogicalAnd: {
        int a = cc::reach_condition_constant(f, cc::node_at(c, n)->a), b = 0;

        if (a == 0)
            return 0;
        b = cc::reach_condition_constant(f, cc::node_at(c, n)->b);
        if (b == 0) {
            return 0;
        }
        if (a == 1 && b == 1) {
            return 1;
        }
        return -1;
    }
    case cc::AstNodeUnary:
        if (cc::node_at(c, n)->aux == lex::LexTokenExclamation) {
            int a = cc::reach_condition_constant(f, cc::node_at(c, n)->a);

            if (a < 0) {
                return -1;
            }
            return static_cast<int>(!a);
        }
        return -1;
    case cc::AstNodeCast:
        return cc::node_at(c, n)->aux == cc::AstCastBool ||
                       cc::node_at(c, n)->aux == cc::AstCastInteger ||
                       cc::node_at(c, n)->aux == cc::AstCastNop
                   ? cc::reach_condition_constant(f, cc::node_at(c, n)->a)
                   : -1;
    case cc::AstNodeVariable: {
        const cc::Sym *y = &c->syms[cc::node_at(c, n)->a];

        if (y->kind == cc::AstSymbolVariable &&
            (cc::ast_type_qualifiers(y->ty) & cc::AstQualifierConst) &&
            !(cc::ast_type_qualifiers(y->ty) & cc::AstQualifierVolatile) &&
            y->body && cc::type_is_integer(c, y->ty) &&
            cc::eval(c, y->body, &cv) && cv.kind == cc::CcValueInteger)
            return cv.i != 0;
        return -1;
    }
    default:
        return -1;
    }
}

/* an expression statement that never completes: a call of a noreturn function */
CC_PRIVATE bool reach_is_noreturn(cc::ReachState *f, uint32_t e)
{
    cc::Context *c = f->c;

    while (e && cc::node_at(c, e)->op == cc::AstNodeCast)
        e = cc::node_at(c, e)->a;
    if (!e)
        return false;
    if (cc::node_at(c, e)->op == cc::AstNodeComma)
        return cc::reach_is_noreturn(f, cc::node_at(c, e)->a) ||
               cc::reach_is_noreturn(f, cc::node_at(c, e)->b);
    if (cc::node_at(c, e)->op == cc::AstNodeBuiltin)
        return cc::builtin_is_noreturn(c, cc::node_at(c, e));
    if (cc::node_at(c, e)->op == cc::AstNodeCall) {
        uint32_t fn = cc::node_at(c, e)->a;

        while (cc::node_at(c, fn)->op == cc::AstNodeCast)
            fn = cc::node_at(c, fn)->a;
        if (cc::node_at(c, fn)->op == cc::AstNodeVariable &&
            (c->syms[cc::node_at(c, fn)->a].flags & cc::AstSymbolFlagNoreturn))
            return true;
        /* a call through a pointer to a noreturn function type is not tracked */
    }
    return false;
}

/* a noreturn call anywhere in the expression (?:, &&, || operands, arguments) */
static bool reach_has_noreturn(cc::ReachState *f, uint32_t e)
{
    cc::Context *c = f->c;
    const cc::Node *x = nullptr;

    if (!e)
        return false;
    x = cc::node_at(c, e);
    switch (x->op) {
    case cc::AstNodeCall:
        if (cc::reach_is_noreturn(f, e))
            return true;
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::reach_has_noreturn(f, c->lists[x->b + i]))
                return true;
        return false;
    case cc::AstNodeBuiltin:
        return cc::reach_is_noreturn(f, e);
    case cc::AstNodeConditional:
        return cc::reach_has_noreturn(f, x->a) ||
               cc::reach_has_noreturn(f, x->b) ||
               cc::reach_has_noreturn(f, x->c);
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr:
    case cc::AstNodeComma:
    case cc::AstNodeBinary:
    case cc::AstNodeAssign:
        return cc::reach_has_noreturn(f, x->a) ||
               cc::reach_has_noreturn(f, x->b);
    case cc::AstNodeCast:
    case cc::AstNodeUnary:
        return cc::reach_has_noreturn(f, x->a);
    default:
        return false;
    }
}

static void reach_label_mark(cc::ReachState *f, uint32_t l)
{
    if (l >= f->first && l - f->first < f->nlab && !f->lab[l - f->first]) {
        f->lab[l - f->first] = 1;
        f->changed = true;
    }
}

/* the switch body's own case labels (not a nested switch's): one matches v / a default */
CC_PRIVATE bool reach_case_matches(cc::ReachState *f, uint32_t n, I128 v)
{
    cc::Context *c = f->c;
    const cc::Node *x = nullptr;

    if (!n)
        return false;
    x = cc::node_at(c, n);
    switch (x->op) {
    case cc::AstNodeBlock:
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::reach_case_matches(f, c->lists[x->b + i], v))
                return true;
        return false;
    case cc::AstNodeCase:
        return (v >= c->ipool[x->a] && v <= c->ipool[x->b]) ||
               cc::reach_case_matches(f, x->c, v);
    case cc::AstNodeDefault:
    case cc::AstNodeLabel:
        return cc::reach_case_matches(f, x->c, v);
    case cc::AstNodeIf:
        return cc::reach_case_matches(f, x->b, v) ||
               cc::reach_case_matches(f, x->c, v);
    case cc::AstNodeWhile:
    case cc::AstNodeDo:
        return cc::reach_case_matches(f, x->b, v);
    case cc::AstNodeFor:
        return cc::reach_case_matches(f, c->lists[x->c + 1], v);
    default:
        return false;
    }
}

CC_PRIVATE bool reach_has_default(cc::ReachState *f, uint32_t n)
{
    cc::Context *c = f->c;
    const cc::Node *x = nullptr;

    if (!n)
        return false;
    x = cc::node_at(c, n);
    switch (x->op) {
    case cc::AstNodeBlock:
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::reach_has_default(f, c->lists[x->b + i]))
                return true;
        return false;
    case cc::AstNodeDefault:
        return true;
    case cc::AstNodeCase:
    case cc::AstNodeLabel:
        return cc::reach_has_default(f, x->c);
    case cc::AstNodeIf:
        return cc::reach_has_default(f, x->b) || cc::reach_has_default(f, x->c);
    case cc::AstNodeWhile:
    case cc::AstNodeDo:
        return cc::reach_has_default(f, x->b);
    case cc::AstNodeFor:
        return cc::reach_has_default(f, c->lists[x->c + 1]);
    default:
        return false;
    }
}

static bool reach_statement(cc::ReachState *f, uint32_t n, bool in);

static bool reach_loop_body(cc::ReachState *f, uint32_t body, bool in,
                            bool *brk, bool *cont)
{
    bool sb = f->brk, sc = f->cont, out = false;

    f->brk = f->cont = false;
    out = cc::reach_statement(f, body, in);
    *brk = f->brk, *cont = f->cont;
    f->brk = sb, f->cont = sc;
    return out;
}

static bool reach_statement(cc::ReachState *f, uint32_t n, bool in)
{
    cc::Context *c = f->c;
    const cc::Node *x = nullptr;

    if (!n)
        return in;
    x = cc::node_at(c, n);
    switch (x->op) {
    case cc::AstNodeBlock:
        for (uint32_t i = 0; i < x->c; i++)
            in = cc::reach_statement(f, c->lists[x->b + i], in);
        return in;
    case cc::AstNodeExpression:
        if (in && x->a &&
            cc::node_at(c, x->a)->op == cc::AstNodeStatementExpression)
            return cc::reach_statement(f, cc::node_at(c, x->a)->a, in);
        if (in && cc::reach_is_noreturn(f, x->a)) {
            f->fake = true;
            return false;
        }
        if (in && cc::reach_has_noreturn(f, x->a))
            f->fake =
                true; /* (a noreturn call on some path through the expression) */
        return in;
    case cc::AstNodeDeclaration:
        return in;
    case cc::AstNodeReturn:
        if (in)
            f->live_ret = true;
        return false;
    case cc::AstNodeIf: {
        int k = cc::reach_condition_constant(f, x->a);
        bool t = cc::reach_statement(f, x->b, in && k != 0),
             e = cc::reach_statement(f, x->c, in && k != 1);

        return t || e;
    }
    case cc::AstNodeWhile: {
        int k = cc::reach_condition_constant(f, x->a);
        bool brk = false, cont = false,
             end = cc::reach_loop_body(f, x->b, in && k != 0, &brk, &cont);

        return brk || ((in || end || cont) && k != 1);
    }
    case cc::AstNodeDo: {
        int k = cc::reach_condition_constant(f, x->a);
        bool brk = false, cont = false,
             end = cc::reach_loop_body(f, x->b, in, &brk, &cont);

        return brk || ((end || cont) && k != 1);
    }
    case cc::AstNodeFor: {
        uint32_t step = c->lists[x->c], body = c->lists[x->c + 1];
        int k = 0;
        bool brk = false, cont = false, end = false;

        in = cc::reach_statement(f, x->a, in);
        k = cc::reach_condition_constant(f, x->b);
        end = cc::reach_loop_body(f, body, in && k != 0, &brk, &cont);
        if (step &&
            cc::node_at(c, step)->op == cc::AstNodeStatementExpression) {
            /* a statement expression step (the kernel's scoped_guard: ({ goto l; })) */
            bool back =
                cc::reach_statement(f, cc::node_at(c, step)->a, end || cont);

            return brk || ((in || back) && k != 1);
        }
        return brk || ((in || end || cont) && k != 1);
    }
    case cc::AstNodeSwitch: {
        bool sb = f->brk, sc = f->cont, si = f->sw_in, sk = f->sw_const,
             sh = f->sw_hit, out = false, def = false;
        I128 sv = f->sw_val;
        cc::Value cv{};

        f->brk = false;
        f->sw_in = in;
        f->sw_const = cc::eval(c, x->a, &cv) && cv.kind == cc::CcValueInteger;
        if (f->sw_const) {
            f->sw_val = cv.i;
        } else {
            f->sw_val = 0;
        }
        f->sw_hit = f->sw_const && cc::reach_case_matches(f, x->b, f->sw_val);
        def = cc::reach_has_default(f, x->b) ||
              cc::switch_is_enum_covered(c, x); /* (clang: no edge past it) */
        out = cc::reach_statement(f, x->b, false);
        if (f->sw_const) {
            def = (f->sw_hit || def);
        }
        out = out || f->brk || (in && !def);
        f->cont = sc || f->cont;
        f->brk = sb, f->sw_in = si, f->sw_const = sk, f->sw_val = sv,
        f->sw_hit = sh;
        return out;
    }
    case cc::AstNodeCase: {
        bool here = f->sw_in;

        if (f->sw_const) {
            I128 lo = c->ipool[x->a], hi = c->ipool[x->b];

            here = here && f->sw_val >= lo && f->sw_val <= hi;
        }
        return cc::reach_statement(f, x->c, in || here);
    }
    case cc::AstNodeDefault: {
        /* a constant switch reaches default only when no case matches */
        bool here = f->sw_in && !(f->sw_const && f->sw_hit);

        return cc::reach_statement(f, x->c, in || here);
    }
    case cc::AstNodeLabel:
        return cc::reach_statement(f, x->c,
                                   in || (x->a >= f->first &&
                                          x->a - f->first < f->nlab &&
                                          f->lab[x->a - f->first]));
    case cc::AstNodeGoto:
        if (in)
            cc::reach_label_mark(f, x->a);
        return false;
    case cc::AstNodeGotoIndirect:
        if (in)
            for (uint32_t l = f->first; l < f->first + f->nlab; l++)
                if (c->labels[l].addr_taken)
                    cc::reach_label_mark(f, l);
        return false;
    case cc::AstNodeBreak:
        if (in)
            f->brk = true;
        return false;
    case cc::AstNodeContinue:
        if (in)
            f->cont = true;
        return false;
    case cc::AstNodeAsm: {
        const AstAsmStatement *a = &c->asms[x->a];

        if (in)
            for (auto entry : a->labels_range())
                cc::reach_label_mark(f, entry);
        return in;
    }
    default:
        return in;
    }
}

/*
 * After a function body: 0 the end is not reached, 1 it may be (clang's
 * MaybeFallThrough: also returns or noreturn calls), 2 it always is.
 */
CC_PRIVATE int reach_body_falls_off(cc::Context *c, uint32_t body,
                                    uint32_t first_label)
{
    cc::ReachState f = {.c = c};
    uint8_t small[256];
    bool end = false;
    uint32_t nl = c->nlabel - first_label;

    f.first = first_label, f.nlab = nl;
    f.lab = static_cast<uint8_t *>(nl <= sizeof(small) ? small : calloc(nl, 1));
    if (!f.lab)
        return 0;
    if (nl <= sizeof(small))
        memset(small, 0, nl);
    for (int it = 0; it < 16; it++) {
        f.changed = false;
        f.live_ret = f.fake = false;
        f.brk = f.cont = f.sw_in = false;
        end = cc::reach_statement(&f, body, true);
        if (!f.changed)
            break;
    }
    if (f.lab != small)
        free(f.lab);
    if (!end)
        return 0;
    if (f.live_ret || f.fake) {
        return 1;
    }
    return 2;
}

} // namespace cc
