/* vcc front end: can a function body fall off its end (clang's CheckFallThrough, -Wreturn-type, -Winvalid-noreturn) */
module;

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/*
 * Reachability over the statement tree, as clang's CFG sees it: constant
 * conditions prune branches (if (0), while (1), a constant switch), calls
 * of noreturn functions end a path, goto/labels by a fixpoint over the
 * labels (computed goto: every label whose address is taken).
 */

/* a condition: 1 constant true, 0 constant false, -1 not constant */
int reach_condition_constant(ReachState *f, uint32_t n)
{
    Value cv{};

    Context *c = f->c;

    if (!n)
        return 1; /* for (;;) */
    if (eval(c, n, &cv) && cv.kind == ValueKind::Integer)
        return cv.i != 0;
    /* clang's tryEvaluateBool: && and || with one known side, !, a const variable's initializer */
    switch (node_at(c, n)->op) {
    case AstNodeKind::LogicalOr: {
        int a = reach_condition_constant(f, node_at(c, n)->a), b = 0;

        if (a == 1)
            return 1;
        b = reach_condition_constant(f, node_at(c, n)->b);
        if (b == 1) {
            return 1;
        }
        if (a == 0 && b == 0) {
            return 0;
        }
        return -1;
    }
    case AstNodeKind::LogicalAnd: {
        int a = reach_condition_constant(f, node_at(c, n)->a), b = 0;

        if (a == 0)
            return 0;
        b = reach_condition_constant(f, node_at(c, n)->b);
        if (b == 0) {
            return 0;
        }
        if (a == 1 && b == 1) {
            return 1;
        }
        return -1;
    }
    case AstNodeKind::Unary:
        if (node_at(c, n)->aux == lex::LexTokenExclamation) {
            int a = reach_condition_constant(f, node_at(c, n)->a);

            if (a < 0) {
                return -1;
            }
            return static_cast<int>(!a);
        }
        return -1;
    case AstNodeKind::Cast:
        return node_at(c, n)->cast_kind() == AstCastKind::Bool ||
                       node_at(c, n)->cast_kind() == AstCastKind::Integer ||
                       node_at(c, n)->cast_kind() == AstCastKind::Nop
                   ? reach_condition_constant(f, node_at(c, n)->a)
                   : -1;
    case AstNodeKind::Variable: {
        const Sym *y = &c->syms[node_at(c, n)->a];

        if (y->kind == AstSymbolKind::Variable &&
            (ast_type_qualifiers(y->ty) & AstQualifierConst) &&
            !(ast_type_qualifiers(y->ty) & AstQualifierVolatile) && y->body &&
            type_is_integer(c, y->ty) && eval(c, y->body, &cv) &&
            cv.kind == ValueKind::Integer)
            return cv.i != 0;
        return -1;
    }
    default:
        return -1;
    }
}

/* an expression statement that never completes: a call of a noreturn function */
bool reach_is_noreturn(ReachState *f, uint32_t e)
{
    Context *c = f->c;

    while (e && node_at(c, e)->op == AstNodeKind::Cast)
        e = node_at(c, e)->a;
    if (!e)
        return false;
    if (node_at(c, e)->op == AstNodeKind::Comma)
        return reach_is_noreturn(f, node_at(c, e)->a) ||
               reach_is_noreturn(f, node_at(c, e)->b);
    if (node_at(c, e)->op == AstNodeKind::Builtin)
        return builtin_is_noreturn(c, node_at(c, e));
    if (node_at(c, e)->op == AstNodeKind::Call) {
        uint32_t fn = node_at(c, e)->a;

        while (node_at(c, fn)->op == AstNodeKind::Cast)
            fn = node_at(c, fn)->a;
        if (node_at(c, fn)->op == AstNodeKind::Variable &&
            (c->syms[node_at(c, fn)->a].flags & AstSymbolFlagNoreturn))
            return true;
        /* a call through a pointer to a noreturn function type is not tracked */
    }
    return false;
}

/* a noreturn call anywhere in the expression (?:, &&, || operands, arguments) */
static bool reach_has_noreturn(ReachState *f, uint32_t e)
{
    Context *c = f->c;

    if (!e)
        return false;
    const Node *x = node_at(c, e);
    switch (x->op) {
    case AstNodeKind::Call:
        if (reach_is_noreturn(f, e))
            return true;
        for (uint32_t i = 0; i < x->c; i++)
            if (reach_has_noreturn(f, c->lists[x->b + i]))
                return true;
        return false;
    case AstNodeKind::Builtin:
        return reach_is_noreturn(f, e);
    case AstNodeKind::Conditional:
        return reach_has_noreturn(f, x->a) || reach_has_noreturn(f, x->b) ||
               reach_has_noreturn(f, x->c);
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr:
    case AstNodeKind::Comma:
    case AstNodeKind::Binary:
    case AstNodeKind::Assign:
        return reach_has_noreturn(f, x->a) || reach_has_noreturn(f, x->b);
    case AstNodeKind::Cast:
    case AstNodeKind::Unary:
        return reach_has_noreturn(f, x->a);
    default:
        return false;
    }
}

static void reach_label_mark(ReachState *f, uint32_t l)
{
    if (l >= f->first && l - f->first < f->nlab && !f->lab[l - f->first]) {
        f->lab[l - f->first] = 1;
        f->changed = true;
    }
}

/* the switch body's own case labels (not a nested switch's): one matches v / a default */
bool reach_case_matches(ReachState *f, uint32_t n, I128 v)
{
    Context *c = f->c;

    if (!n)
        return false;
    const Node *x = node_at(c, n);
    switch (x->op) {
    case AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++)
            if (reach_case_matches(f, c->lists[x->b + i], v))
                return true;
        return false;
    case AstNodeKind::Case:
        return (v >= c->ipool[x->a] && v <= c->ipool[x->b]) ||
               reach_case_matches(f, x->c, v);
    case AstNodeKind::Default:
    case AstNodeKind::Label:
        return reach_case_matches(f, x->c, v);
    case AstNodeKind::If:
        return reach_case_matches(f, x->b, v) || reach_case_matches(f, x->c, v);
    case AstNodeKind::While:
    case AstNodeKind::Do:
        return reach_case_matches(f, x->b, v);
    case AstNodeKind::For:
        return reach_case_matches(f, c->lists[x->c + 1], v);
    default:
        return false;
    }
}

bool reach_has_default(ReachState *f, uint32_t n)
{
    Context *c = f->c;

    if (!n)
        return false;
    const Node *x = node_at(c, n);
    switch (x->op) {
    case AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++)
            if (reach_has_default(f, c->lists[x->b + i]))
                return true;
        return false;
    case AstNodeKind::Default:
        return true;
    case AstNodeKind::Case:
    case AstNodeKind::Label:
        return reach_has_default(f, x->c);
    case AstNodeKind::If:
        return reach_has_default(f, x->b) || reach_has_default(f, x->c);
    case AstNodeKind::While:
    case AstNodeKind::Do:
        return reach_has_default(f, x->b);
    case AstNodeKind::For:
        return reach_has_default(f, c->lists[x->c + 1]);
    default:
        return false;
    }
}

static bool reach_statement(ReachState *f, uint32_t n, bool in);

static bool reach_loop_body(ReachState *f, uint32_t body, bool in, bool *brk,
                            bool *cont)
{
    bool sb = f->brk, sc = f->cont, out = false;

    f->brk = f->cont = false;
    out = reach_statement(f, body, in);
    *brk = f->brk, *cont = f->cont;
    f->brk = sb, f->cont = sc;
    return out;
}

static bool reach_statement(ReachState *f, uint32_t n, bool in)
{
    Context *c = f->c;

    if (!n)
        return in;
    const Node *x = node_at(c, n);
    switch (x->op) {
    case AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++)
            in = reach_statement(f, c->lists[x->b + i], in);
        return in;
    case AstNodeKind::Expression:
        if (in && x->a &&
            node_at(c, x->a)->op == AstNodeKind::StatementExpression)
            return reach_statement(f, node_at(c, x->a)->a, in);
        if (in && reach_is_noreturn(f, x->a)) {
            f->fake = true;
            return false;
        }
        if (in && reach_has_noreturn(f, x->a))
            f->fake =
                true; /* (a noreturn call on some path through the expression) */
        return in;
    case AstNodeKind::Declaration:
        return in;
    case AstNodeKind::Return:
        if (in)
            f->live_ret = true;
        return false;
    case AstNodeKind::If: {
        int k = reach_condition_constant(f, x->a);
        bool t = reach_statement(f, x->b, in && k != 0),
             e = reach_statement(f, x->c, in && k != 1);

        return t || e;
    }
    case AstNodeKind::While: {
        int k = reach_condition_constant(f, x->a);
        bool brk = false, cont = false,
             end = reach_loop_body(f, x->b, in && k != 0, &brk, &cont);

        return brk || ((in || end || cont) && k != 1);
    }
    case AstNodeKind::Do: {
        int k = reach_condition_constant(f, x->a);
        bool brk = false, cont = false,
             end = reach_loop_body(f, x->b, in, &brk, &cont);

        return brk || ((end || cont) && k != 1);
    }
    case AstNodeKind::For: {
        uint32_t step = c->lists[x->c], body = c->lists[x->c + 1];
        bool brk = false, cont = false, end = false;

        in = reach_statement(f, x->a, in);
        int k = reach_condition_constant(f, x->b);
        end = reach_loop_body(f, body, in && k != 0, &brk, &cont);
        if (step && node_at(c, step)->op == AstNodeKind::StatementExpression) {
            /* a statement expression step (the kernel's scoped_guard: ({ goto l; })) */
            bool back = reach_statement(f, node_at(c, step)->a, end || cont);

            return brk || ((in || back) && k != 1);
        }
        return brk || ((in || end || cont) && k != 1);
    }
    case AstNodeKind::Switch: {
        bool sb = f->brk, sc = f->cont, si = f->sw_in, sk = f->sw_const,
             sh = f->sw_hit, out = false, def = false;
        I128 sv = f->sw_val;
        Value cv{};

        f->brk = false;
        f->sw_in = in;
        f->sw_const = eval(c, x->a, &cv) && cv.kind == ValueKind::Integer;
        if (f->sw_const) {
            f->sw_val = cv.i;
        } else {
            f->sw_val = 0;
        }
        f->sw_hit = f->sw_const && reach_case_matches(f, x->b, f->sw_val);
        def = reach_has_default(f, x->b) ||
              switch_is_enum_covered(c, x); /* (clang: no edge past it) */
        out = reach_statement(f, x->b, false);
        if (f->sw_const) {
            def = (f->sw_hit || def);
        }
        out = out || f->brk || (in && !def);
        f->cont = sc || f->cont;
        f->brk = sb, f->sw_in = si, f->sw_const = sk, f->sw_val = sv,
        f->sw_hit = sh;
        return out;
    }
    case AstNodeKind::Case: {
        bool here = f->sw_in;

        if (f->sw_const) {
            I128 lo = c->ipool[x->a], hi = c->ipool[x->b];

            here = here && f->sw_val >= lo && f->sw_val <= hi;
        }
        return reach_statement(f, x->c, in || here);
    }
    case AstNodeKind::Default: {
        /* a constant switch reaches default only when no case matches */
        bool here = f->sw_in && !(f->sw_const && f->sw_hit);

        return reach_statement(f, x->c, in || here);
    }
    case AstNodeKind::Label:
        return reach_statement(f, x->c,
                               in || (x->a >= f->first &&
                                      x->a - f->first < f->nlab &&
                                      f->lab[x->a - f->first]));
    case AstNodeKind::Goto:
        if (in)
            reach_label_mark(f, x->a);
        return false;
    case AstNodeKind::GotoIndirect:
        if (in)
            for (uint32_t l = f->first; l < f->first + f->nlab; l++)
                if (c->labels[l].addr_taken)
                    reach_label_mark(f, l);
        return false;
    case AstNodeKind::Break:
        if (in)
            f->brk = true;
        return false;
    case AstNodeKind::Continue:
        if (in)
            f->cont = true;
        return false;
    case AstNodeKind::Asm: {
        const AstAsmStatement *a = &c->asms[x->a];

        if (in)
            for (auto entry : a->labels_range())
                reach_label_mark(f, entry);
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
int reach_body_falls_off(Context *c, uint32_t body, uint32_t first_label)
{
    ReachState f = {.c = c};
    LocalArray<uint8_t, 256> labels;
    bool end = false;
    uint32_t nl = c->nlabel - first_label;

    f.first = first_label, f.nlab = nl;
    labels.resize(nl);
    f.lab = labels.data();
    for (int it = 0; it < 16; it++) {
        f.changed = false;
        f.live_ret = f.fake = false;
        f.brk = f.cont = f.sw_in = false;
        end = reach_statement(&f, body, true);
        if (!f.changed)
            break;
    }
    if (!end)
        return 0;
    if (f.live_ret || f.fake) {
        return 1;
    }
    return 2;
}

} // namespace cc

} // extern "C++"
