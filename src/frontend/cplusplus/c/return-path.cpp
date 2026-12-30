/* vcc front end: -Wreturn-type, can control reach the end of a body, and the path that explains it */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- -Wreturn-type: can control reach the end of the body ---------------- */

/* a walk of one function body as clang's CFG sees it: what is reachable from the entry */
struct ReturnPathReachState {
    bool brk,
        cont; /* a break / continue of the innermost loop (break: or switch) reached */
    bool ret;     /* a return reached */
    bool sw;      /* the innermost switch is reached: its case labels are */
    bool more;    /* a goto reached a label not reached before: walk again */
    bool unsure;  /* an indirect goto: no answer */
    uint8_t *lab; /* reached labels, by index - lab0 */
    uint32_t lab0, nlab;
};

static bool return_path_reach(cc::Context *c, uint32_t n, bool reach,
                              cc::ReturnPathReachState *f);

static void return_path_goto_label(cc::ReturnPathReachState *f, uint32_t l)
{
    if (l >= f->lab0 && l - f->lab0 < f->nlab && !f->lab[l - f->lab0])
        f->lab[l - f->lab0] = 1, f->more = true;
}

static bool return_path_label_is_reached(const cc::ReturnPathReachState *f,
                                         uint32_t l)
{
    return l >= f->lab0 && l - f->lab0 < f->nlab && f->lab[l - f->lab0];
}

/* a statement expression's body (its gotos count) */
static bool return_path_statement_expression(cc::Context *c, uint32_t n,
                                             bool reach,
                                             cc::ReturnPathReachState *f)
{
    cc::ReturnPathReachState g = *f;
    bool end = false;

    g.brk = g.cont = false;
    end = cc::return_path_reach(c, n, reach, &g);
    f->ret |= g.ret, f->more |= g.more, f->unsure |= g.unsure;
    return end;
}

/* a call that does not return (noreturn function, __builtin_unreachable/trap), in every
   evaluation of n; false when unsure (no false -Wreturn-type) */
static bool expression_is_noreturn(cc::Context *c, uint32_t n, bool reach,
                                   cc::ReturnPathReachState *f)
{
    const cc::Node *x = nullptr;

    if (!n)
        return false;
    x = cc::node_at(c, n);
    switch (x->op) {
    case cc::AstNodeCast:
        return cc::expression_is_noreturn(c, x->a, reach, f);
    case cc::AstNodeCall: {
        const cc::Node *g = cc::node_at(c, x->a);

        while (g->op == cc::AstNodeCast)
            g = cc::node_at(c, g->a);
        if (g->op == cc::AstNodeVariable &&
            (c->syms[g->a].flags & cc::AstSymbolFlagNoreturn))
            return true;
        if (cc::expression_is_noreturn(c, x->a, reach, f))
            return true;
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::expression_is_noreturn(c, c->lists[x->b + i], reach, f))
                return true;
        return false;
    }
    case cc::AstNodeBuiltin:
        return cc::builtin_is_noreturn(c, x);
    case cc::AstNodeComma:
        return cc::expression_is_noreturn(c, x->a, reach, f) ||
               cc::expression_is_noreturn(c, x->b, reach, f);
    case cc::AstNodeConditional:
        return cc::expression_is_noreturn(c, x->a, reach, f) ||
               (x->b && cc::expression_is_noreturn(c, x->b, reach, f) &&
                cc::expression_is_noreturn(c, x->c, reach, f));
    case cc::AstNodeStatementExpression:
        return !cc::return_path_statement_expression(c, x->a, reach, f);
    default:
        return false;
    }
}

/* a condition's constant value: 1 true, 0 false, -1 not constant (clang's CFG prunes
   the branches of a constant condition) */
static int condition_value(cc::Context *c, uint32_t n)
{
    const cc::Node *x = nullptr;
    cc::Value v{};

    if (!n)
        return 1; /* for (;;) */
    if (cc::eval(c, n, &v)) {
        if (v.kind == cc::CcValueInteger) {
            return static_cast<int>(v.i != 0);
        }
        return -1;
    }
    /* clang's CFG (tryEvaluateBool): one decided side of || / &&, and a const variable
	   with a constant initializer ("static const bool f = false;") */
    x = cc::node_at(c, n);
    while (x->op == cc::AstNodeCast)
        x = cc::node_at(c, x->a);
    switch (x->op) {
    case cc::AstNodeLogicalOr:
    case cc::AstNodeLogicalAnd: {
        int a = cc::condition_value(c, x->a), b = cc::condition_value(c, x->b),
            d = x->op == cc::AstNodeLogicalOr;

        if (a == d || b == d)
            return d;
        if (a == !d && b == !d) {
            return static_cast<int>(!d);
        }
        return -1;
    }
    case cc::AstNodeUnary: {
        int a = 0;
        if (x->aux == lex::LexTokenExclamation) {
            a = cc::condition_value(c, x->a);
        } else {
            a = -1;
        }

        if (a < 0) {
            return -1;
        }
        return static_cast<int>(!a);
    }
    case cc::AstNodeVariable: {
        const cc::Sym *y = &c->syms[x->a];

        if (y->kind == cc::AstSymbolVariable &&
            (cc::ast_type_qualifiers(y->ty) & cc::AstQualifierConst) &&
            y->body && cc::type_is_integer(c, y->ty) &&
            cc::eval(c, y->body, &v) && v.kind == cc::CcValueInteger)
            return v.i != 0;
        return -1;
    }
    default:
        return -1;
    }
}

/* the case values of a switch body (not of nested switches) */
static void switch_case_values(cc::Context *c, uint32_t n, I128 *v,
                               uint32_t *nv, uint32_t max)
{
    const cc::Node *x = nullptr;

    if (!n)
        return;
    x = cc::node_at(c, n);
    switch (x->op) {
    case cc::AstNodeCase:
        if (c->ipool[x->a] == c->ipool[x->b] && *nv < max)
            v[(*nv)++] = c->ipool[x->a];
        else
            *nv = max + 1; /* a range: not counted */
        cc::switch_case_values(c, x->c, v, nv, max);
        return;
    case cc::AstNodeBlock:
        for (uint32_t i = 0; i < x->c; i++)
            cc::switch_case_values(c, c->lists[x->b + i], v, nv, max);
        return;
    case cc::AstNodeLabel:
    case cc::AstNodeDefault:
        cc::switch_case_values(c, x->c, v, nv, max);
        return;
    case cc::AstNodeIf:
        cc::switch_case_values(c, x->b, v, nv, max),
            cc::switch_case_values(c, x->c, v, nv, max);
        return;
    case cc::AstNodeWhile:
    case cc::AstNodeDo:
        cc::switch_case_values(c, x->b, v, nv, max);
        return;
    case cc::AstNodeFor:
        cc::switch_case_values(c, c->lists[x->c + 1], v, nv, max);
        return;
    default:
        return;
    }
}

/* a default label of this switch (not of a nested one) */
static bool switch_has_default(cc::Context *c, uint32_t n)
{
    const cc::Node *x = nullptr;

    if (!n)
        return false;
    x = cc::node_at(c, n);
    switch (x->op) {
    case cc::AstNodeDefault:
        return true;
    case cc::AstNodeCase:
    case cc::AstNodeLabel:
        return cc::switch_has_default(c, x->c);
    case cc::AstNodeBlock:
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::switch_has_default(c, c->lists[x->b + i]))
                return true;
        return false;
    case cc::AstNodeIf:
        return cc::switch_has_default(c, x->b) ||
               cc::switch_has_default(c, x->c);
    case cc::AstNodeWhile:
    case cc::AstNodeDo:
        return cc::switch_has_default(c, x->b);
    case cc::AstNodeFor:
        return cc::switch_has_default(c, c->lists[x->c + 1]);
    default:
        return false;
    }
}

/* clang's CFG: a switch on an enum whose cases name every enumerator has no edge past it */
bool switch_is_enum_covered(cc::Context *c, const cc::Node *sw)
{
    const cc::Node *x = cc::node_at(c, sw->a);
    const cc::Tag *g = nullptr;
    std::array<I128, 256> v;
    uint32_t nv = 0;

    while (x->op == cc::AstNodeCast)
        x = cc::node_at(c, x->a);
    if (cc::type_kind(c, x->ty) != cc::AstTypeEnum)
        return false;
    g = &c->types.tags[cc::type_at(c, x->ty)->aux];
    if (!g->nenum)
        return false;
    cc::switch_case_values(c, sw->b, v.data(), &nv, 256);
    if (nv > 256)
        return false;
    for (uint32_t i = 0; i < g->nenum; i++) {
        I128 e = c->syms[c->lists[g->enums + i]].val;
        bool found = false;

        for (uint32_t k = 0; k < nv && !found; k++)
            found = v[k] == e;
        if (!found)
            return false;
    }
    return true;
}

/* a loop body with its own break/continue */
static bool return_path_loop_body(cc::Context *c, uint32_t body, bool reach,
                                  cc::ReturnPathReachState *f, bool *brk,
                                  bool *cont)
{
    bool ob = f->brk, oc = f->cont, end = false;

    f->brk = f->cont = false;
    end = cc::return_path_reach(c, body, reach, f);
    *brk = f->brk, *cont = f->cont;
    f->brk = ob, f->cont = oc;
    return end;
}

/* whether the end of n is reachable when its start is (reach) */
static bool return_path_reach(cc::Context *c, uint32_t n, bool reach,
                              cc::ReturnPathReachState *f)
{
    const cc::Node *x = nullptr;

    if (!n)
        return reach;
    x = cc::node_at(c, n);
    switch (x->op) {
    case cc::AstNodeBlock:
        for (uint32_t i = 0; i < x->c; i++)
            reach = cc::return_path_reach(c, c->lists[x->b + i], reach, f);
        return reach;
    case cc::AstNodeLabel:
        return cc::return_path_reach(
            c, x->c, reach || cc::return_path_label_is_reached(f, x->a), f);
    case cc::AstNodeCase:
    case cc::AstNodeDefault:
        return cc::return_path_reach(c, x->c, reach || f->sw, f);
    case cc::AstNodeReturn:
        if (reach)
            f->ret = true;
        if (reach && x->a)
            cc::expression_is_noreturn(
                c, x->a, reach, f); /* (its statement expressions' gotos) */
        return false;
    case cc::AstNodeGoto:
        if (reach)
            cc::return_path_goto_label(f, x->a);
        return false;
    case cc::AstNodeGotoIndirect:
        if (reach)
            f->unsure = true;
        return false;
    case cc::AstNodeBreak:
        if (reach)
            f->brk = true;
        return false;
    case cc::AstNodeContinue:
        if (reach)
            f->cont = true;
        return false;
    case cc::AstNodeExpression:
        return !cc::expression_is_noreturn(c, x->a, reach, f) && reach;
    case cc::AstNodeDeclaration:
        return !cc::expression_is_noreturn(c, x->b, reach, f) && reach;
    case cc::AstNodeAsm: {
        const AstAsmStatement *a = &c->asms[x->a];

        if (reach)
            for (auto entry : a->labels_range())
                cc::return_path_goto_label(f, entry);
        return reach;
    }
    case cc::AstNodeIf: {
        int k = cc::condition_value(c, x->a);
        bool t = false, e = false;

        if (cc::expression_is_noreturn(c, x->a, reach, f))
            reach = false;
        t = cc::return_path_reach(c, x->b, reach && k != 0, f);
        if (x->c) {
            e = cc::return_path_reach(c, x->c, reach && k != 1, f);
        } else {
            e = reach && k != 1;
        }
        return t || e;
    }
    case cc::AstNodeWhile: {
        int k = cc::condition_value(c, x->a);
        bool brk = false, cont = false,
             end = cc::return_path_loop_body(c, x->b, reach && k != 0, f, &brk,
                                             &cont);

        /* the condition: from the entry, the body's end, a continue */
        return ((reach || end || cont) && k != 1) || brk;
    }
    case cc::AstNodeFor: {
        const cc::Node *init = nullptr;
        if (x->a) {
            init = cc::node_at(c, x->a);
        } else {
            init = nullptr;
        }
        uint32_t body = c->lists[x->c + 1], step = c->lists[x->c];
        int k = cc::condition_value(c, x->b);
        bool brk = false, cont = false, end = false, again = false;

        if (init && init->op != cc::AstNodeBlock &&
            init->op != cc::AstNodeDeclaration &&
            cc::expression_is_noreturn(c, x->a, reach, f))
            reach = false;
        else if (init && (init->op == cc::AstNodeBlock ||
                          init->op == cc::AstNodeDeclaration))
            reach = cc::return_path_reach(c, x->a, reach, f);
        end =
            cc::return_path_loop_body(c, body, reach && k != 0, f, &brk, &cont);
        again = end || cont; /* the step runs */
        if (again && step && cc::expression_is_noreturn(c, step, true, f))
            again = false;
        return ((reach || again) && k != 1) || brk;
    }
    case cc::AstNodeDo: {
        int k = cc::condition_value(c, x->a);
        bool brk = false, cont = false,
             end = cc::return_path_loop_body(c, x->b, reach, f, &brk, &cont);

        /* the condition: from the body's end or a continue */
        return ((end || cont) && k != 1) || brk;
    }
    case cc::AstNodeSwitch: {
        bool ob = f->brk, os = f->sw, end = false, brk = false, dflt = false;

        if (cc::expression_is_noreturn(c, x->a, reach, f))
            reach = false;
        dflt =
            cc::switch_has_default(c, x->b) || cc::switch_is_enum_covered(c, x);
        f->brk = false, f->sw = reach;
        end = cc::return_path_reach(c, x->b, false, f);
        brk = f->brk;
        f->brk = ob,
        f->sw = os; /* a continue in a switch is the enclosing loop's: kept */
        return end || brk || (reach && !dflt);
    }
    default:
        return reach;
    }
}

/* D8.2: one path to the end of the body, as numbered steps (GCC's analyzer, Rust's notes):
   which condition is false, which case the switch jumps to, which break leaves a loop.
   Only for the warning: it re-walks the subtrees with cc_return_path_reach, quadratic in the nesting
   depth, on a body that warns. */
struct ReturnPathStep {
    uint32_t b, e;    /* the step's range */
    const char *what; /* its text */
    uint32_t tb, te;  /* the source in quotes (te > tb), else none */
};

struct ReturnPath {
    cc::ReturnPathReachState *f;
    cc::ReturnPathStep st[12];
    int n;
    bool fail;       /* a goto or a label: no path given */
    const char *brk; /* what a break leaves: "loop", "switch" */
};

static void return_path_step_add(cc::Context *c, cc::ReturnPath *path,
                                 uint32_t b, uint32_t e, const char *what,
                                 uint32_t q)
{
    cc::ReturnPathStep *s = nullptr;

    if (path->n == static_cast<int>(std::size(path->st))) {
        path->fail = true;
        return;
    }
    s = &path->st[static_cast<size_t>(path->n++)];
    s->b = b, s->e = e, s->what = what, s->tb = s->te = 0;
    if (q) {
        diag::Span r = cc::node_range(c, q);

        s->tb = r.b, s->te = r.e;
    }
}

static bool return_path_end_of(cc::Context *c, uint32_t n, bool reach,
                               const cc::ReturnPathReachState *f, bool *brk)
{
    cc::ReturnPathReachState g = *f;

    g.brk = g.cont = g.ret = false;
    reach = cc::return_path_reach(c, n, reach, &g);
    if (brk)
        *brk = g.brk;
    return reach;
}

static bool return_path_walk(cc::Context *c, uint32_t n, bool reach, bool brk,
                             cc::ReturnPath *path);

/* statement i of a block entered: from the block's start or a case/label on the way */
static bool return_path_self_entry(cc::Context *c, uint32_t n,
                                   const cc::ReturnPathReachState *f)
{
    const cc::Node *x = cc::node_at(c, n);

    return ((x->op == cc::AstNodeCase || x->op == cc::AstNodeDefault) &&
            f->sw) ||
           (x->op == cc::AstNodeLabel &&
            cc::return_path_label_is_reached(f, x->a));
}

/* the block's statements from the latest entry before i up to i, the last one to brk */
static bool return_path_sequence(cc::Context *c, const cc::Node *x, uint32_t i,
                                 bool reach, bool brk, cc::ReturnPath *path)
{
    uint32_t j = i;
    uint8_t small[64],
        *end = static_cast<uint8_t *>(i <= sizeof small ? small : malloc(i));
    bool r = reach;

    if (!end) {
        path->fail = true;
        return false;
    }
    for (uint32_t k = 0; k < i; k++) /* each statement's end, once */
        end[k] = r =
            cc::return_path_end_of(c, c->lists[x->b + k], r, path->f, nullptr);
    /* back through statements whose end falls into the next, to an entry */
    while (j > 0 &&
           !cc::return_path_self_entry(c, c->lists[x->b + j], path->f) &&
           end[j - 1])
        j--;
    if (end != small)
        free(end);
    if (j == 0) {
        r = reach;
    } else {
        r = false;
    }
    for (uint32_t k = j; k <= i; k++) {
        if (!cc::return_path_walk(c, c->lists[x->b + k], r, k == i && brk,
                                  path))
            return false;
        r = true;
    }
    return true;
}

static bool return_path_walk(cc::Context *c, uint32_t n, bool reach, bool brk,
                             cc::ReturnPath *path)
{
    const cc::Node *x = nullptr;
    int mark = path->n, k = 0;

    if (!n)
        return reach && !brk;
    if (path->fail)
        return false;
    x = cc::node_at(c, n);
    switch (x->op) {
    case cc::AstNodeBlock: {
        bool in = reach;

        if (!x->c)
            return reach && !brk;
        if (!brk)
            return cc::return_path_end_of(c, n, reach, path->f, nullptr) &&
                   cc::return_path_sequence(c, x, x->c - 1, reach, false, path);
        for (uint32_t i = 0; i < x->c; i++) {
            uint32_t s = c->lists[x->b + i];
            bool b = false;

            in = in || cc::return_path_self_entry(c, s, path->f);
            cc::return_path_end_of(c, s, in, path->f, &b);
            if (b) {
                if (cc::return_path_sequence(c, x, i, reach, true, path))
                    return true;
                path->n = mark;
            }
            in = cc::return_path_end_of(c, s, in, path->f, nullptr);
        }
        return false;
    }
    case cc::AstNodeLabel:
        if (!reach && cc::return_path_label_is_reached(path->f, x->a))
            path->fail = true; /* reached by a goto */
        return cc::return_path_walk(c, x->c, true, brk, path);
    case cc::AstNodeCase:
    case cc::AstNodeDefault:
        if (!reach && path->f->sw)
            cc::return_path_step_add(
                c, path, x->loc, pp::token_end_find(c->p, x->loc),
                x->op == cc::AstNodeCase ? "the switch jumps to this case"
                                         : "the switch jumps to 'default'",
                0);
        return cc::return_path_walk(c, x->c, true, brk, path);
    case cc::AstNodeBreak:
        if (!reach || !brk)
            return false;
        cc::return_path_step_add(
            c, path, x->loc, pp::token_end_find(c->p, x->loc),
            path->brk && path->brk[0] == 's' ? "this 'break' leaves the switch"
                                             : "this 'break' leaves the loop",
            0);
        return true;
    case cc::AstNodeIf: {
        bool t = false, e = false, tb = false, eb = false;

        k = cc::condition_value(c, x->a);
        if (!reach)
            return false;
        t = cc::return_path_end_of(c, x->b, k != 0, path->f, &tb);
        if (x->c) {
            e = cc::return_path_end_of(c, x->c, k != 1, path->f, &eb);
        } else {
            e = (eb = false, k != 1);
        }
        if (!brk && t && e)
            return true; /* both arms go on: this if decides nothing */
        if (k != 0 && (brk ? tb : t)) {
            if (k < 0)
                cc::return_path_step_add(c, path, 0, 0, "is true", x->a);
            if (cc::return_path_walk(c, x->b, true, brk, path))
                return true;
            path->n = mark;
        }
        if (k != 1 && (brk ? eb : e)) {
            if (k < 0)
                cc::return_path_step_add(c, path, 0, 0, "is false", x->a);
            if (x->c ? cc::return_path_walk(c, x->c, true, brk, path) : !brk)
                return true;
            path->n = mark;
        }
        return false;
    }
    case cc::AstNodeWhile:
    case cc::AstNodeFor:
    case cc::AstNodeDo: {
        uint32_t cnd = x->op == cc::AstNodeFor ? x->b : x->a,
                 body = x->op == cc::AstNodeFor ? c->lists[x->c + 1] : x->b;
        const char *ob = path->brk;
        bool ok = false, b = false;

        if (brk || !reach)
            return false; /* (a break inside is this loop's) */
        k = cc::condition_value(c, cnd);
        if (x->op == cc::AstNodeFor && x->a &&
            (cc::node_at(c, x->a)->op == cc::AstNodeBlock ||
             cc::node_at(c, x->a)->op == cc::AstNodeDeclaration) &&
            !cc::return_path_end_of(c, x->a, true, path->f, nullptr))
            return false;
        if (k != 1 && x->op != cc::AstNodeDo) { /* the first test fails */
            if (k < 0)
                cc::return_path_step_add(c, path, 0, 0,
                                         "is false, so the loop ends", cnd);
            return true;
        }
        if (k != 1 &&
            cc::return_path_walk(c, body, true, false,
                                 path)) { /* do: once round, then the test */
            if (k < 0)
                cc::return_path_step_add(c, path, 0, 0,
                                         "is false, so the loop ends", cnd);
            return true;
        }
        path->n = mark;
        cc::return_path_end_of(c, body, true, path->f, &b);
        if (b) {
            path->brk = "loop";
            ok = cc::return_path_walk(c, body, true, true, path);
            path->brk = ob;
        }
        if (!ok)
            path->n = mark;
        return ok;
    }
    case cc::AstNodeSwitch: {
        const char *ob = path->brk;
        bool os = path->f->sw, ok = false;

        if (brk || !reach)
            return false;
        if (!cc::switch_has_default(c, x->b) &&
            !cc::switch_is_enum_covered(c, x)) {
            cc::return_path_step_add(c, path, 0, 0, "matches no case", x->a);
            return true;
        }
        path->f->sw = true, path->brk = "switch";
        ok = cc::return_path_walk(c, x->b, false, false, path);
        if (!ok) {
            path->n = mark;
            ok = cc::return_path_walk(c, x->b, false, true, path);
        }
        path->f->sw = os, path->brk = ob;
        if (!ok)
            path->n = mark;
        return ok;
    }
    case cc::AstNodeReturn:
    case cc::AstNodeGoto:
    case cc::AstNodeGotoIndirect:
    case cc::AstNodeContinue:
        return false;
    default:
        return !brk && cc::return_path_end_of(c, n, reach, path->f, nullptr);
    }
}

/* where a step is: its quoted source, else its range */
static uint32_t return_path_step_at(const cc::ReturnPathStep &s)
{
    if (s.tb)
        return s.tb;
    return s.b;
}

/* the steps as labels "(1) 'x > 0' is false", ..., the last at the closing brace */
static void return_path_report(cc::Context *c, uint32_t body,
                               cc::ReturnPathReachState *f, diag::Record *d,
                               uint32_t rbrace, const cc::Sym *y)
{
    cc::ReturnPath path = {.f = f};
    std::array<char, 160> buf;
    int i = 0;

    f->sw = false;
    if (!cc::return_path_walk(c, body, true, false, &path) || path.fail ||
        !path.n)
        return;
    std::sort(
        path.st, path.st + path.n,
        [](const cc::ReturnPathStep &left, const cc::ReturnPathStep &right) {
            return cc::return_path_step_at(left) <
                   cc::return_path_step_at(right);
        });
    for (i = 0; i < path.n; i++) {
        const cc::ReturnPathStep *s = &path.st[static_cast<size_t>(i)];

        if (s->te > s->tb) {
            size_t len = 0;
            const char *t = pp::source_text(c->p, s->tb, s->te, &len);

            if (t && len <= 48 && !memchr(t, '\n', len))
                snprintf(buf.data(), sizeof buf, "(%d) '%.*s' %s", i + 1,
                         static_cast<int>(len), t, s->what);
            else
                snprintf(buf.data(), sizeof buf, "(%d) the condition %s", i + 1,
                         s->what);
            diag::record_label_add(pp::diagnostics(c->p), d, s->tb, s->te,
                                   buf.data());
        } else {
            snprintf(buf.data(), sizeof buf, "(%d) %s", i + 1, s->what);
            diag::record_label_add(pp::diagnostics(c->p), d, s->b, s->e,
                                   buf.data());
        }
    }
    snprintf(buf.data(), sizeof buf, "(%d) '%.*s' ends here without a return",
             i + 1, cc::identifier_length(y->name),
             cc::identifier_string(y->name));
    diag::record_label_add(pp::diagnostics(c->p), d, rbrace, rbrace + 1,
                           buf.data());
}

/* clang's -Wreturn-type at the body's closing brace (flow.c decides: k 1 "in all control
   paths", 2 no return reached); with returns on some paths, one path that has none is
   shown as numbered steps */
VNOINLINE void return_type_check(cc::Context *c, uint32_t s, uint32_t body,
                                 uint32_t rbrace, uint32_t lab0, int k)
{
    const cc::Sym *y = &c->syms[s];
    uint8_t small[64];
    cc::ReturnPathReachState f = {.brk = false};
    bool end = false;
    diag::Record *d = nullptr;

    d = cc::report_warning_begin(
        c, "return-type", true, nullptr, rbrace,
        k == 1
            ? "non-void function does not return a value in all control paths"
            : "non-void function does not return a value");
    if (!d)
        return;
    f.lab0 = lab0, f.nlab = c->nlabel - lab0;
    f.lab = static_cast<uint8_t *>(f.nlab <= sizeof small ? small
                                                          : calloc(f.nlab, 1));
    size_t selected = 0;
    if (f.nlab <= sizeof small) {
        selected = f.nlab;
    } else {
        selected = 0;
    }
    memset(f.lab, 0, selected);
    if (k == 1) {
        do { /* again while a goto reaches a new label (each pass reaches more) */
            f.more = f.ret = f.brk = f.cont = f.sw = false;
            end = cc::return_path_reach(c, body, true, &f);
        } while (f.more && !f.unsure);
        if (end && !f.unsure &&
            f.ret) /* some paths return: show one that does not */
            cc::return_path_report(c, body, &f, d, rbrace, y);
    }
    diag::record_help_set(pp::diagnostics(c->p), d,
                          "'%.*s' returns '%s': end it with a return statement",
                          cc::identifier_length(y->name),
                          cc::identifier_string(y->name),
                          cc::tyname(c, cc::type_at(c, y->ty)->base));
    diag::record_emit(pp::diagnostics(c->p), d);
    if (f.lab != small)
        free(f.lab);
}

} // namespace cc

} // extern "C++"
