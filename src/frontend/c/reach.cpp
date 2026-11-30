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
    cc::Value cv;

    cc::Context *c = f->c;

    if (!n)
        return 1; /* for (;;) */
    if (cc::eval(c, n, &cv) && cv.kind == cc::CC_VALUE_INTEGER)
        return cv.i != 0;
    /* clang's tryEvaluateBool: && and || with one known side, !, a const variable's initializer */
    switch (AST_NODE(n)->op) {
    case cc::AST_NODE_LOGICAL_OR: {
        int a = cc::reach_condition_constant(f, AST_NODE(n)->a), b;

        if (a == 1)
            return 1;
        b = cc::reach_condition_constant(f, AST_NODE(n)->b);
        if (b == 1) {
            return 1;
        } else if (a == 0 && b == 0) {
            return 0;
        } else {
            return -1;
        }
    }
    case cc::AST_NODE_LOGICAL_AND: {
        int a = cc::reach_condition_constant(f, AST_NODE(n)->a), b;

        if (a == 0)
            return 0;
        b = cc::reach_condition_constant(f, AST_NODE(n)->b);
        if (b == 0) {
            return 0;
        } else if (a == 1 && b == 1) {
            return 1;
        } else {
            return -1;
        }
    }
    case cc::AST_NODE_UNARY:
        if (AST_NODE(n)->aux == lex::LEX_TOKEN_EXCLAMATION) {
            int a = cc::reach_condition_constant(f, AST_NODE(n)->a);

            if (a < 0) {
                return -1;
            } else {
                return static_cast<int>(!a);
            }
        }
        return -1;
    case cc::AST_NODE_CAST:
        return AST_NODE(n)->aux == cc::AST_CAST_BOOL ||
                       AST_NODE(n)->aux == cc::AST_CAST_INTEGER ||
                       AST_NODE(n)->aux == cc::AST_CAST_NOP
                   ? cc::reach_condition_constant(f, AST_NODE(n)->a)
                   : -1;
    case cc::AST_NODE_VARIABLE: {
        const cc::sym *y = &c->syms[AST_NODE(n)->a];

        if (y->kind == cc::AST_SYMBOL_VARIABLE &&
            (AST_QUALIFIED_TYPE_QUALIFIERS(y->ty) & cc::AST_QUALIFIER_CONST) &&
            !(AST_QUALIFIED_TYPE_QUALIFIERS(y->ty) &
              cc::AST_QUALIFIER_VOLATILE) &&
            y->body && cc::type_is_integer(c, y->ty) &&
            cc::eval(c, y->body, &cv) && cv.kind == cc::CC_VALUE_INTEGER)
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

    while (e && AST_NODE(e)->op == cc::AST_NODE_CAST)
        e = AST_NODE(e)->a;
    if (!e)
        return false;
    if (AST_NODE(e)->op == cc::AST_NODE_COMMA)
        return cc::reach_is_noreturn(f, AST_NODE(e)->a) ||
               cc::reach_is_noreturn(f, AST_NODE(e)->b);
    if (AST_NODE(e)->op == cc::AST_NODE_BUILTIN)
        return AST_NODE(e)->aux == cc::CC_BUILTIN_UNREACHABLE ||
               AST_NODE(e)->aux == cc::CC_BUILTIN_TRAP;
    if (AST_NODE(e)->op == cc::AST_NODE_CALL) {
        uint32_t fn = AST_NODE(e)->a;

        while (AST_NODE(fn)->op == cc::AST_NODE_CAST)
            fn = AST_NODE(fn)->a;
        if (AST_NODE(fn)->op == cc::AST_NODE_VARIABLE &&
            (c->syms[AST_NODE(fn)->a].flags & cc::AST_SYMBOL_FLAG_NORETURN))
            return true;
        /* a call through a pointer to a noreturn function type is not tracked */
    }
    return false;
}

/* a noreturn call anywhere in the expression (?:, &&, || operands, arguments) */
static bool reach_has_noreturn(cc::ReachState *f, uint32_t e)
{
    cc::Context *c = f->c;
    const cc::node *x;

    if (!e)
        return false;
    x = AST_NODE(e);
    switch (x->op) {
    case cc::AST_NODE_CALL:
        if (cc::reach_is_noreturn(f, e))
            return true;
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::reach_has_noreturn(f, c->lists[x->b + i]))
                return true;
        return false;
    case cc::AST_NODE_BUILTIN:
        return cc::reach_is_noreturn(f, e);
    case cc::AST_NODE_CONDITIONAL:
        return cc::reach_has_noreturn(f, x->a) ||
               cc::reach_has_noreturn(f, x->b) ||
               cc::reach_has_noreturn(f, x->c);
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR:
    case cc::AST_NODE_COMMA:
    case cc::AST_NODE_BINARY:
    case cc::AST_NODE_ASSIGN:
        return cc::reach_has_noreturn(f, x->a) ||
               cc::reach_has_noreturn(f, x->b);
    case cc::AST_NODE_CAST:
    case cc::AST_NODE_UNARY:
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
CC_PRIVATE bool reach_case_matches(cc::ReachState *f, uint32_t n, i128 v)
{
    cc::Context *c = f->c;
    const cc::node *x;

    if (!n)
        return false;
    x = AST_NODE(n);
    switch (x->op) {
    case cc::AST_NODE_BLOCK:
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::reach_case_matches(f, c->lists[x->b + i], v))
                return true;
        return false;
    case cc::AST_NODE_CASE:
        return (v >= c->ipool[x->a] && v <= c->ipool[x->b]) ||
               cc::reach_case_matches(f, x->c, v);
    case cc::AST_NODE_DEFAULT:
    case cc::AST_NODE_LABEL:
        return cc::reach_case_matches(f, x->c, v);
    case cc::AST_NODE_IF:
        return cc::reach_case_matches(f, x->b, v) ||
               cc::reach_case_matches(f, x->c, v);
    case cc::AST_NODE_WHILE:
    case cc::AST_NODE_DO:
        return cc::reach_case_matches(f, x->b, v);
    case cc::AST_NODE_FOR:
        return cc::reach_case_matches(f, c->lists[x->c + 1], v);
    default:
        return false;
    }
}

CC_PRIVATE bool reach_has_default(cc::ReachState *f, uint32_t n)
{
    cc::Context *c = f->c;
    const cc::node *x;

    if (!n)
        return false;
    x = AST_NODE(n);
    switch (x->op) {
    case cc::AST_NODE_BLOCK:
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::reach_has_default(f, c->lists[x->b + i]))
                return true;
        return false;
    case cc::AST_NODE_DEFAULT:
        return true;
    case cc::AST_NODE_CASE:
    case cc::AST_NODE_LABEL:
        return cc::reach_has_default(f, x->c);
    case cc::AST_NODE_IF:
        return cc::reach_has_default(f, x->b) || cc::reach_has_default(f, x->c);
    case cc::AST_NODE_WHILE:
    case cc::AST_NODE_DO:
        return cc::reach_has_default(f, x->b);
    case cc::AST_NODE_FOR:
        return cc::reach_has_default(f, c->lists[x->c + 1]);
    default:
        return false;
    }
}

static bool reach_statement(cc::ReachState *f, uint32_t n, bool in);

static bool reach_loop_body(cc::ReachState *f, uint32_t body, bool in,
                            bool *brk, bool *cont)
{
    bool sb = f->brk, sc = f->cont, out;

    f->brk = f->cont = false;
    out = cc::reach_statement(f, body, in);
    *brk = f->brk, *cont = f->cont;
    f->brk = sb, f->cont = sc;
    return out;
}

static bool reach_statement(cc::ReachState *f, uint32_t n, bool in)
{
    cc::Context *c = f->c;
    const cc::node *x;

    if (!n)
        return in;
    x = AST_NODE(n);
    switch (x->op) {
    case cc::AST_NODE_BLOCK:
        for (uint32_t i = 0; i < x->c; i++)
            in = cc::reach_statement(f, c->lists[x->b + i], in);
        return in;
    case cc::AST_NODE_EXPRESSION:
        if (in && x->a &&
            AST_NODE(x->a)->op == cc::AST_NODE_STATEMENT_EXPRESSION)
            return cc::reach_statement(f, AST_NODE(x->a)->a, in);
        if (in && cc::reach_is_noreturn(f, x->a)) {
            f->fake = true;
            return false;
        }
        if (in && cc::reach_has_noreturn(f, x->a))
            f->fake =
                true; /* (a noreturn call on some path through the expression) */
        return in;
    case cc::AST_NODE_DECLARATION:
        return in;
    case cc::AST_NODE_RETURN:
        if (in)
            f->live_ret = true;
        return false;
    case cc::AST_NODE_IF: {
        int k = cc::reach_condition_constant(f, x->a);
        bool t = cc::reach_statement(f, x->b, in && k != 0),
             e = cc::reach_statement(f, x->c, in && k != 1);

        return t || e;
    }
    case cc::AST_NODE_WHILE: {
        int k = cc::reach_condition_constant(f, x->a);
        bool brk, cont,
            end = cc::reach_loop_body(f, x->b, in && k != 0, &brk, &cont);

        return brk || ((in || end || cont) && k != 1);
    }
    case cc::AST_NODE_DO: {
        int k = cc::reach_condition_constant(f, x->a);
        bool brk, cont, end = cc::reach_loop_body(f, x->b, in, &brk, &cont);

        return brk || ((end || cont) && k != 1);
    }
    case cc::AST_NODE_FOR: {
        uint32_t step = c->lists[x->c], body = c->lists[x->c + 1];
        int k;
        bool brk, cont, end;

        in = cc::reach_statement(f, x->a, in);
        k = cc::reach_condition_constant(f, x->b);
        end = cc::reach_loop_body(f, body, in && k != 0, &brk, &cont);
        if (step && AST_NODE(step)->op == cc::AST_NODE_STATEMENT_EXPRESSION) {
            /* a statement expression step (the kernel's scoped_guard: ({ goto l; })) */
            bool back = cc::reach_statement(f, AST_NODE(step)->a, end || cont);

            return brk || ((in || back) && k != 1);
        }
        return brk || ((in || end || cont) && k != 1);
    }
    case cc::AST_NODE_SWITCH: {
        bool sb = f->brk, sc = f->cont, si = f->sw_in, sk = f->sw_const,
             sh = f->sw_hit, out, def = false;
        i128 sv = f->sw_val;
        cc::Value cv;

        f->brk = false;
        f->sw_in = in;
        f->sw_const = cc::eval(c, x->a, &cv) && cv.kind == cc::CC_VALUE_INTEGER;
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
    case cc::AST_NODE_CASE: {
        bool here = f->sw_in;

        if (f->sw_const) {
            i128 lo = c->ipool[x->a], hi = c->ipool[x->b];

            here = here && f->sw_val >= lo && f->sw_val <= hi;
        }
        return cc::reach_statement(f, x->c, in || here);
    }
    case cc::AST_NODE_DEFAULT: {
        /* a constant switch reaches default only when no case matches */
        bool here = f->sw_in && !(f->sw_const && f->sw_hit);

        return cc::reach_statement(f, x->c, in || here);
    }
    case cc::AST_NODE_LABEL:
        return cc::reach_statement(f, x->c,
                                   in || (x->a >= f->first &&
                                          x->a - f->first < f->nlab &&
                                          f->lab[x->a - f->first]));
    case cc::AST_NODE_GOTO:
        if (in)
            cc::reach_label_mark(f, x->a);
        return false;
    case cc::AST_NODE_GOTO_INDIRECT:
        if (in)
            for (uint32_t l = f->first; l < f->first + f->nlab; l++)
                if (c->labels[l].addr_taken)
                    cc::reach_label_mark(f, l);
        return false;
    case cc::AST_NODE_BREAK:
        if (in)
            f->brk = true;
        return false;
    case cc::AST_NODE_CONTINUE:
        if (in)
            f->cont = true;
        return false;
    case cc::AST_NODE_ASM: {
        const ast_asm_statement *a = &c->asms[x->a];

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
    } else {
        return 2;
    }
}

} // namespace cc
