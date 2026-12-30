/* vcc front end: -Wuninitialized and -Wsometimes-uninitialized, a dataflow over the statement tree */
module;

#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/*
 * -Wuninitialized (clang's UninitializedValues, its definite case only):
 * per tracked variable (a local scalar or vector) two bits, "may be
 * uninitialized" and "may be initialized", over the statement tree as
 * above: loops to a fixpoint, labels by a fixpoint over the gotos.  A read
 * where the variable can only be uninitialized is reported, the first per
 * variable; a "sometimes" one (-Wsometimes-uninitialized) is not.
 */
struct UninitializedState {
    uint64_t u, i;
    bool live;
};

struct UninitializedWalk {
    cc::Context *c{};
    cc::ReachState
        fl{}; /* for cc_reach_condition_constant / cc_reach_case_matches */
    std::array<uint32_t, 64> var{};
    uint32_t nv{};
    common::FixedHashIndex<128, uint8_t> by_symbol; /* of var */
    cc::UninitializedState *lab{};
    uint8_t *seen{}; /* label reached in this pass: a goto to it is backward */
    uint32_t first{}, nlab{};
    bool changed{}, report{};
    cc::UninitializedState *brk{}, *cont{}, *swin{};
    cc::UninitializedState *
        dobrk{}; /* the exit of the do-while(0) being walked (no back edge: a block) */
    uint64_t
        dcm{}; /* ... variables an if's break arm leaves uninitialized there */
    std::array<uint32_t, 64>
        dcif{}; /* ... that if (one per variable; dcn counts them) */
    uint8_t dcf[64], dcn[64];
    uint32_t
        dcl[64][8]; /* ... all of them (dcn of them, up to 8), with their dcf */
    uint8_t dclf[64][8];
    bool sw_const{}, sw_hit{};
    I128 sw_val{};
    uint32_t self{}; /* the variable whose initializer is walked */
    bool selfhit{};
    uint32_t selfloc{};
    diag::Span selfr{};
    uint64_t done{};
    uint64_t
        spend{}; /* -Wsometimes-uninitialized: an if left the variable initialized on one arm only */
    uint64_t sdone{}; /* ... reported (a definite report replaces it) */
    uint32_t nord{}, nself{};
    uint32_t
        dep{}; /* branch depth of the walk (if arms, ?:, && ||, loop and switch bodies) */
    uint32_t
        blk{}; /* the CFG block: clang builds the CFG backwards and reports by block */
    /* reports (not cleared) */
    std::array<uint32_t, 64> uloc{};
    std::array<uint32_t, 64> order{};
    std::array<uint32_t, 64> ublk{};
    std::array<uint32_t, 64> sif{}; /* the if */
    std::array<uint8_t, 64>
        sfalse{}; /* ... uninitialized when its condition is false */
    uint8_t skind
        [64]; /* (7: the ifs breaking out of one do-while(0): dl, dlf, ndl) */
    uint32_t dl[64][8];
    uint8_t dlf[64][8], ndl[64];
    std::array<diag::Span, 64>
        skr{}; /* ... a case: its value / default's range */
    /* the switch being walked: the case arm entered from it only, and what it leaves uninitialized */
    cc::UninitializedState *swbrk{};
    uint32_t swlab[8], nswlab{},
        swarm{}; /* the arm's labels (stacked: case A: case CC_COMPLEX_BINARY:), its number */
    uint64_t swmask{}, swcand{};
    uint32_t swc
        [64]
        [8]; /* per variable: the labels whose edge leaves it uninitialized */
    uint8_t swa[64][8],
        nswc[64]; /* ... 0 if, 1 &&, 2 ||, 3 ?:, 4 case, 5 default */
    std::array<uint32_t, 64> sdep{};
    cc::UninitializedState lp_head{}, lp_cx{}, lp_brk{};
    /* the last loop walked: its head at the fixpoint, its exits */ /* ... at this branch depth: the use must post-dominate it */
    std::array<uint8_t, 64> kind{}; /* report: 1 definite, 2 sometimes */
    std::array<diag::Span, 64> ur{};
    std::array<uint32_t, 16> sself{};
    std::array<uint32_t, 16> sloc{}; /* self-initializations */
    diag::Span sr[16];
    /* T x = x (exactly): x stays uninitialized; a later read reports the initialization (clang) */
    uint64_t selfv{};
    uint32_t xloc[64], xsym[64];
    diag::Span xr[64];
};

/* the condition can be a constant (cc_reach_condition_constant's cases): most are not, and cc_eval is not free */
static bool uninitialized_condition_may_be_constant(cc::Context *c, uint32_t n)
{
    const cc::Node *x = nullptr;

    if (!n)
        return true;
    x = cc::node_at(c, n);
    switch (x->op) {
    case cc::AstNodeNumber:
    case cc::AstNodeFloatNumber:
    case cc::AstNodeString:
    case cc::AstNodeLabelAddress:
        return true;
    case cc::AstNodeVariable:
        return (cc::ast_type_qualifiers(c->syms[x->a].ty) &
                cc::AstQualifierConst) ||
               cc::type_kind(c, x->ty) == cc::AstTypeArray ||
               cc::type_kind(c, x->ty) == cc::AstTypeFunction;
    case cc::AstNodeAddress:
        return true; /* (&global, &x->f) */
    case cc::AstNodeCast:
    case cc::AstNodeUnary:
        return cc::uninitialized_condition_may_be_constant(c, x->a);
    case cc::AstNodeBinary:
    case cc::AstNodeComma:
        return cc::uninitialized_condition_may_be_constant(c, x->a) &&
               cc::uninitialized_condition_may_be_constant(c, x->b);
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr:
        return cc::uninitialized_condition_may_be_constant(c, x->a) ||
               cc::uninitialized_condition_may_be_constant(c, x->b);
    case cc::AstNodeConditional:
        return cc::uninitialized_condition_may_be_constant(c, x->a) ||
               (cc::uninitialized_condition_may_be_constant(c, x->b) &&
                cc::uninitialized_condition_may_be_constant(c, x->c));
    case cc::AstNodeBuiltin:
        return true;
    default:
        return false;
    }
}

static int uninitialized_condition_constant(cc::UninitializedWalk *w,
                                            uint32_t n)
{
    if (cc::uninitialized_condition_may_be_constant(w->c, n)) {
        return cc::reach_condition_constant(&w->fl, n);
    }
    return -1;
}

/* && || ?: in a condition: clang names that operator's edge instead */
static bool uninitialized_condition_has_logic(cc::Context *c, uint32_t n)
{
    while (n && (cc::node_at(c, n)->op == cc::AstNodeCast ||
                 cc::node_at(c, n)->op == cc::AstNodeUnary))
        n = cc::node_at(c, n)->a;
    if (!n)
        return false;
    switch (cc::node_at(c, n)->op) {
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr:
    case cc::AstNodeConditional:
        return true;
    case cc::AstNodeBinary:
    case cc::AstNodeComma:
    case cc::AstNodeAssign:
        return cc::uninitialized_condition_has_logic(c, cc::node_at(c, n)->a) ||
               cc::uninitialized_condition_has_logic(c, cc::node_at(c, n)->b);
    default:
        return false;
    }
}

/* a branch at node n (kind as skind) left the variables uninitialized before it initialized on path a only, uninitialized on path b */
static void uninitialized_pending_add(cc::UninitializedWalk *w, uint32_t n,
                                      int kind,
                                      const cc::UninitializedState *b4,
                                      const cc::UninitializedState *a,
                                      const cc::UninitializedState *b, bool f)
{
    uint64_t m = 0;

    if (!b4->live || !a->live || !b->live)
        return;
    m = (b4->u & ~b4->i) & (a->i & ~a->u) & (b->u & ~b->i);
    for (; m; m &= m - 1) {
        int v = std::countr_zero(m);

        w->spend |= 1ull << v, w->sif[static_cast<size_t>(v)] = n,
                               w->sfalse[static_cast<size_t>(v)] = f,
                               w->sdep[static_cast<size_t>(v)] = w->dep,
                               w->skind[v] = static_cast<uint8_t>(kind);
    }
}

/* a case arm reaches the switch's end (break, or the end of the body) with st */
static void uninitialized_switch_arm(cc::UninitializedWalk *w,
                                     const cc::UninitializedState *st)
{
    if (!w->nswlab || !st->live)
        return;
    for (uint64_t m = w->swmask & st->u & ~st->i; m; m &= m - 1) {
        int v = std::countr_zero(m);

        if (!(w->swcand & (1ull << v)))
            w->nswc[v] = 0;
        w->swcand |= 1ull << v;
        for (uint32_t i = 0; i < w->nswlab && w->nswc[v] < 8; i++) {
            bool dup = false;

            for (uint32_t j = 0; j < w->nswc[v]; j++)
                dup |= w->swc[v][j] == w->swlab[i];
            if (!dup)
                w->swa[v][w->nswc[v]] = static_cast<uint8_t>(w->swarm),
                w->swc[v][w->nswc[v]++] = w->swlab[i];
        }
    }
}

/* a case label's value, default's keyword: the warning's range */
static diag::Span uninitialized_case_range(cc::Context *c, uint32_t n)
{
    uint32_t b = cc::node_at(c, n)->loc;
    size_t len = 0;
    const char *t = nullptr;
    size_t i = 0, e = 0;

    for (uint32_t n2 = 256; !t && n2 >= 8;
         n2 /= 2) /* (near the end of the file) */
        t = pp::source_text(c->p, b, b + n2, &len);

    if (cc::node_at(c, n)->op == cc::AstNodeDefault || !t)
        return VCC_LITERAL(diag::Span, b, b + 7);
    if (len > 4 && !memcmp(t, "case", 4))
        i = 4;
    while (i < len && (t[i] == ' ' || t[i] == '\t'))
        i++;
    for (e = i; e < len && t[e] != ':' && t[e] != '\n'; e++)
        ;
    while (e > i && (t[e - 1] == ' ' || t[e - 1] == '\t'))
        e--;
    return VCC_LITERAL(diag::Span, b + (uint32_t)i, b + (uint32_t)e);
}

/* leaving a branch: pending ifs inside it do not dominate what follows */
static inline void uninitialized_pending_drop(cc::UninitializedWalk *w)
{
    for (uint64_t m = w->spend; m; m &= m - 1) {
        int v = std::countr_zero(m);

        if (w->sdep[static_cast<size_t>(v)] > w->dep)
            w->spend &= ~(1ull << v);
    }
}

static inline void uninitialized_join(cc::UninitializedState *a,
                                      const cc::UninitializedState *b)
{
    if (!b->live)
        return;
    if (!a->live) {
        *a = *b;
        return;
    }
    a->u |= b->u, a->i |= b->i;
}

static int uninitialized_variable_index(cc::UninitializedWalk *w, uint32_t s)
{
    uint32_t at = w->by_symbol.find(common::hash_u64(s),
                                    [&](uint32_t i) { return w->var[i] == s; });

    if (at == common::no_index)
        return -1;
    return static_cast<int>(at);
}

static int uninitialized_variable_add(cc::UninitializedWalk *w, uint32_t s)
{
    int k = cc::uninitialized_variable_index(w, s);

    if (k >= 0 || w->nv >= 64)
        return k;
    w->by_symbol.insert(common::hash_u64(s), w->nv);
    w->var[w->nv] = s;
    return static_cast<int>(w->nv++);
}

static void uninitialized_read(cc::UninitializedWalk *w, uint32_t n,
                               cc::UninitializedState *st)
{
    cc::Context *c = w->c;
    int k = 0;
    uint64_t b = 0;

    if (!st->live)
        return;
    if (w->self && cc::node_at(c, n)->a == w->self && !w->selfhit) {
        w->selfhit = true, w->selfloc = cc::node_at(c, n)->loc,
        w->selfr = cc::node_range_bare(w->c, n);
        return;
    }
    if ((k = cc::uninitialized_variable_index(w, cc::node_at(c, n)->a)) < 0)
        return;
    b = 1ull << k;
    if (!w->report || !(st->u & b))
        return;
    if (!(st->i & b) &&
        (!(w->done & b) || w->kind[static_cast<size_t>(k)] == 2)) {
        if (!(w->done & b))
            w->order[w->nord++] = static_cast<uint32_t>(k);
        w->done |= b, w->kind[static_cast<size_t>(k)] = 1;
        w->uloc[static_cast<size_t>(k)] = cc::node_at(c, n)->loc,
        w->ur[static_cast<size_t>(k)] = cc::node_range_bare(w->c, n),
        w->ublk[static_cast<size_t>(k)] = w->blk;
    } else if ((st->i & b) && (w->spend & b) &&
               w->sdep[static_cast<size_t>(k)] == w->dep && !(w->done & b)) {
        w->done |= b, w->kind[static_cast<size_t>(k)] = 2;
        w->uloc[static_cast<size_t>(k)] = cc::node_at(c, n)->loc,
        w->ur[static_cast<size_t>(k)] = cc::node_range_bare(w->c, n),
        w->ublk[static_cast<size_t>(k)] = w->blk;
        w->order[w->nord++] = static_cast<uint32_t>(k);
    }
}

static void uninitialized_write(cc::UninitializedWalk *w, uint32_t n,
                                cc::UninitializedState *st)
{
    cc::Context *c = w->c;
    int k = cc::uninitialized_variable_index(w, cc::node_at(c, n)->a);

    if (k >= 0)
        st->u &= ~(1ull << k), st->i |= 1ull << k, w->spend &= ~(1ull << k),
            w->swmask &= ~(1ull << k);
}

static void uninitialized_expression(cc::UninitializedWalk *w, uint32_t e,
                                     cc::UninitializedState *st, bool ignore);

/* an assigned operand: a variable is not read, anything else is */
static void uninitialized_lvalue(cc::UninitializedWalk *w, uint32_t e,
                                 cc::UninitializedState *st)
{
    cc::Context *c = w->c;

    while (e && (cc::node_at(c, e)->op == cc::AstNodeMember ||
                 cc::node_at(c, e)->op ==
                     cc::AstNodeUnary)) /* (a member, __real/__imag) */
        e = cc::node_at(c, e)->a;
    if (e && cc::node_at(c, e)->op != cc::AstNodeVariable)
        cc::uninitialized_expression(w, e, st, false);
}

static void uninitialized_statement(cc::UninitializedWalk *w, uint32_t n,
                                    cc::UninitializedState *st);

static void uninitialized_expression(cc::UninitializedWalk *w, uint32_t e,
                                     cc::UninitializedState *st, bool ignore)
{
    cc::Context *c = w->c;
    const cc::Node *x = nullptr;

    if (!e)
        return;
    x = cc::node_at(c, e);
    switch (x->op) {
    case cc::AstNodeVariable:
        if (!ignore)
            cc::uninitialized_read(w, e, st);
        return;
    case cc::AstNodeAssign:
        if (cc::node_at(c, x->a)->op == cc::AstNodeVariable) {
            if (x->aux)
                cc::uninitialized_read(w, x->a, st);
            cc::uninitialized_expression(w, x->b, st, false);
            cc::uninitialized_write(w, x->a, st);
        } else {
            uint32_t v = x->a;

            /* __real/__imag of a _Complex variable: initializes it (clang) */
            while (cc::node_at(c, v)->op == cc::AstNodeMember ||
                   cc::node_at(c, v)->op == cc::AstNodeUnary)
                v = cc::node_at(c, v)->a;
            if (x->aux)
                cc::uninitialized_expression(w, x->a, st, false);
            cc::uninitialized_expression(w, x->b, st, false);
            if (!x->aux)
                cc::uninitialized_lvalue(w, x->a, st);
            if (cc::node_at(c, v)->op == cc::AstNodeVariable)
                cc::uninitialized_write(w, v, st);
        }
        return;
    case cc::AstNodePreIncrement:
    case cc::AstNodePreDecrement:
    case cc::AstNodePostIncrement:
    case cc::AstNodePostDecrement:
        cc::uninitialized_expression(w, x->a, st, false);
        if (cc::node_at(c, x->a)->op == cc::AstNodeVariable)
            cc::uninitialized_write(w, x->a, st);
        return;
    case cc::AstNodeAddress: {
        uint32_t v = x->a;

        while (cc::node_at(c, v)->op == cc::AstNodeMember ||
               cc::node_at(c, v)->op == cc::AstNodeUnary)
            v = cc::node_at(c, v)->a;
        if (cc::node_at(c, v)->op == cc::AstNodeVariable)
            cc::uninitialized_write(
                w, v, st); /* (escapes: initialized from here on) */
        else
            cc::uninitialized_lvalue(w, x->a, st);
        return;
    }
    case cc::AstNodeCast:
        cc::uninitialized_expression(w, x->a, st, x->aux == cc::AstCastVoid);
        return;
    case cc::AstNodeCall:
        cc::uninitialized_expression(w, x->a, st, false);
        for (uint32_t i = 0; i < x->c; i++) {
            uint32_t a = c->lists[x->b + i];

            /* &v for a pointer-to-const parameter: neither a use nor an initialization */
            if (cc::node_at(c, a)->op == cc::AstNodeCast &&
                cc::node_at(c, cc::node_at(c, a)->a)->op ==
                    cc::AstNodeAddress &&
                cc::node_at(c, cc::node_at(c, cc::node_at(c, a)->a)->a)->op ==
                    cc::AstNodeVariable &&
                cc::type_kind(c, cc::node_at(c, a)->ty) == cc::AstTypePointer &&
                (cc::ast_type_qualifiers(
                     cc::type_at(c, cc::node_at(c, a)->ty)->base) &
                 cc::AstQualifierConst))
                continue;
            cc::uninitialized_expression(w, a, st, false);
        }
        if (cc::reach_is_noreturn(&w->fl, e))
            st->live = false;
        return;
    case cc::AstNodeBuiltin:
        for (uint32_t i = 0; i < x->c; i++) {
            uint32_t a = c->lists[x->b + i];

            if (i == 0 && (x->aux == cc::CcBuiltinVaStart ||
                           x->aux == cc::CcBuiltinVaCopy)) {
                while (cc::node_at(c, a)->op == cc::AstNodeCast ||
                       cc::node_at(c, a)->op == cc::AstNodeAddress)
                    a = cc::node_at(c, a)->a;
                if (cc::node_at(c, a)->op == cc::AstNodeVariable) {
                    cc::uninitialized_write(
                        w, a,
                        st); /* (va_start/va_copy initialize their va_list) */
                    continue;
                }
            }
            cc::uninitialized_expression(w, a, st, false);
        }
        if (cc::reach_is_noreturn(&w->fl, e))
            st->live = false;
        return;
    case cc::AstNodeConditional: {
        int k = cc::uninitialized_condition_constant(w, x->a);
        cc::UninitializedState t{}, f{};

        cc::uninitialized_expression(w, x->a, st, false);
        t = *st, f = *st;
        t.live &= k != 0, f.live &= k != 1;
        cc::UninitializedState b4 = *st;

        w->blk++, w->dep++;
        if (x->b)
            cc::uninitialized_expression(w, x->b, &t, ignore);
        w->blk++;
        cc::uninitialized_expression(w, x->c, &f, ignore);
        w->blk++, w->dep--, cc::uninitialized_pending_drop(w);
        if (k < 0 && x->b) {
            cc::uninitialized_pending_add(w, e, 3, &b4, &t, &f, true);
            cc::uninitialized_pending_add(w, e, 3, &b4, &f, &t, false);
        }
        *st = VCC_LITERAL(cc::UninitializedState, 0, 0, false);
        cc::uninitialized_join(st, &t), cc::uninitialized_join(st, &f);
        return;
    }
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr: {
        int k = cc::uninitialized_condition_constant(w, x->a);
        bool is_and = x->op == cc::AstNodeLogicalAnd;
        cc::UninitializedState r{}, s{};

        cc::uninitialized_expression(w, x->a, st, false);
        r = *st, s = *st;
        if (is_and) {
            r.live &= k != 0;
        } else {
            r.live &= k != 1;
        } /* b evaluated */
        if (is_and) {
            s.live &= k != 1;
        } else {
            s.live &= k != 0;
        } /* short circuit */
        cc::UninitializedState b4 = r;

        w->blk++, w->dep++;
        cc::uninitialized_expression(w, x->b, &r, false);
        w->blk++, w->dep--, cc::uninitialized_pending_drop(w);
        if (k < 0)
            cc::uninitialized_pending_add(w, e, is_and ? 1 : 2, &b4, &r, &s,
                                          is_and);
        *st = s;
        cc::uninitialized_join(st, &r);
        return;
    }
    case cc::AstNodeComma:
        cc::uninitialized_expression(w, x->a, st, true);
        cc::uninitialized_expression(w, x->b, st, ignore);
        return;
    case cc::AstNodeBinary:
    case cc::AstNodeComplex:
        cc::uninitialized_expression(w, x->a, st, false);
        cc::uninitialized_expression(w, x->b, st, false);
        return;
    case cc::AstNodeIndex:
        cc::uninitialized_expression(w, x->a, st, false);
        cc::uninitialized_expression(w, x->b, st, false);
        return;
    case cc::AstNodeUnary:
    case cc::AstNodeDereference:
    case cc::AstNodeVaArg:
        cc::uninitialized_expression(w, x->a, st, false);
        return;
    case cc::AstNodeMember:
        if (cc::node_at(c, x->a)->op == cc::AstNodeVariable &&
            cc::type_is_record(c, cc::node_at(c, x->a)->ty) &&
            !cc::type_is_complex(c, cc::node_at(c, x->a)->ty))
            cc::uninitialized_write(
                w, x->a,
                st); /* s.m of a struct variable: no use, and initialized from here on (clang) */
        else
            cc::uninitialized_expression(
                w, x->a, st, false); /* (a _Complex part is a use) */
        return;
    case cc::AstNodeStatementExpression:
        cc::uninitialized_statement(w, x->a, st);
        return;
    case cc::AstNodeCompoundLiteral:
        cc::uninitialized_expression(w, x->a, st, false);
        return;
    case cc::AstNodeInitializer:
        if (x->aux == 1)
            for (uint32_t i = 0; i < x->c; i++)
                cc::uninitialized_expression(w, c->lists[x->b + 3 * i + 2], st,
                                             false);
        else
            for (uint32_t i = 0; i < x->c; i++)
                cc::uninitialized_expression(w, c->lists[x->b + i], st, false);
        return;
    default:
        return;
    }
}

static void uninitialized_goto(cc::UninitializedWalk *w, uint32_t l,
                               const cc::UninitializedState *st)
{
    cc::UninitializedState *d = nullptr;
    cc::UninitializedState o{};

    if (!st->live || l < w->first || l - w->first >= w->nlab)
        return;
    d = &w->lab[l - w->first], o = *d;
    cc::uninitialized_join(d, st);
    if (w->seen[l - w->first] &&
        (d->live != o.live || d->u != o.u || d->i != o.i))
        w->changed =
            true; /* (a forward goto is joined when the label is reached) */
}

/* a loop: body (and cond, step) to a fixpoint without reports, then once more */
static void uninitialized_loop(cc::UninitializedWalk *w, const cc::Node *x,
                               cc::UninitializedState *st)
{
    cc::Context *c = w->c;
    cc::UninitializedState in = *st, head = in,
                           out = {.u = 0, .i = 0, .live = false};
    bool rep = w->report;
    cc::UninitializedState *sb = w->brk, *sc = w->cont;
    uint32_t cond = 0;
    if (x->op == cc::AstNodeFor) {
        cond = x->b;
    } else {
        cond = x->a;
    }
    uint32_t body = 0;
    if (x->op == cc::AstNodeFor) {
        body = c->lists[x->c + 1];
    } else {
        body = x->b;
    }
    uint32_t step = 0;
    if (x->op == cc::AstNodeFor) {
        step = c->lists[x->c];
    } else {
        step = 0;
    }
    int k = 0;
    if (cond || x->op != cc::AstNodeFor) {
        k = cc::uninitialized_condition_constant(w, cond);
    } else {
        k = 1;
    }

    uint32_t nord0 = w->nord, nself0 = w->nself;
    uint64_t done0 = w->done;

    /* the first pass reports; kept if it is already the fixpoint */
    for (int it = 0;; it++) {
        cc::UninitializedState s = head, brk = {.u = 0, .i = 0, .live = false},
                               cont = {.u = 0, .i = 0, .live = false}, back{},
                               nh{};
        uint32_t b0 = w->blk;
        bool last = (w->report && it) || it >= 8;

        out = VCC_LITERAL(cc::UninitializedState, 0, 0, false);
        w->brk = &brk, w->cont = &cont;
        if (x->op == cc::AstNodeDo) {
            cc::uninitialized_statement(w, body, &s);
            cc::uninitialized_join(&s, &cont);
            cc::uninitialized_expression(w, cond, &s, false);
            back = s, back.live &= k != 0;
            out = s, out.live &= k != 1;
        } else {
            if (cond)
                cc::uninitialized_expression(w, cond, &s, false);
            out = s, out.live &= k != 1;
            s.live &= k != 0;
            cc::uninitialized_statement(w, body, &s);
            cc::uninitialized_join(&s, &cont);
            if (step &&
                cc::node_at(c, step)->op == cc::AstNodeStatementExpression)
                cc::uninitialized_statement(w, cc::node_at(c, step)->a, &s);
            else if (step)
                cc::uninitialized_expression(w, step, &s, true);
            back = s;
        }
        w->lp_head = head, w->lp_cx = out, w->lp_brk = brk;
        cc::uninitialized_join(&out, &brk);
        w->brk = sb, w->cont = sc;
        if (last)
            break;
        w->blk = b0;
        nh = in;
        cc::uninitialized_join(&nh, &back);
        if (nh.live == head.live && nh.u == head.u && nh.i == head.i) {
            if (!rep || w->report)
                break;
            w->report = true; /* the reporting pass at the fixpoint */
            continue;
        }
        if (w->report)
            w->nord = nord0, w->nself = nself0, w->done = done0,
            w->report = false;
        head = nh;
    }
    w->report = rep;
    *st = out;
}

static void uninitialized_statement(cc::UninitializedWalk *w, uint32_t n,
                                    cc::UninitializedState *st)
{
    cc::Context *c = w->c;
    const cc::Node *x = nullptr;

    if (!n)
        return;
    x = cc::node_at(c, n);
    if (x->op < cc::AstNodeBlock) {
        cc::uninitialized_expression(w, n, st, true);
        return;
    }
    switch (x->op) {
    case cc::AstNodeBlock:
        for (uint32_t i = 0; i < x->c; i++)
            cc::uninitialized_statement(w, c->lists[x->b + i], st);
        return;
    case cc::AstNodeExpression:
        cc::uninitialized_expression(w, x->a, st, false); /* ("x;" is a use) */
        if (cc::reach_is_noreturn(&w->fl, x->a))
            st->live = false;
        return;
    case cc::AstNodeDeclaration: {
        int k = cc::uninitialized_variable_index(w, x->a);

        if (!x->b) {
            if (k >= 0 && st->live)
                st->u |= 1ull << k, st->i &= ~(1ull << k);
            return;
        }
        {
            uint32_t b0 = x->b;

            while (cc::node_at(c, b0)->op == cc::AstNodeCast &&
                   cc::node_at(c, b0)->aux == cc::AstCastNop)
                b0 = cc::node_at(c, b0)->a;
            if (cc::node_at(c, b0)->op == cc::AstNodeVariable &&
                cc::node_at(c, b0)->a == x->a && k < 0 &&
                cc::uninitialized_is_tracked(c, c->syms[x->a].ty))
                k = cc::uninitialized_variable_add(
                    w,
                    x->a); /* (tracked from here: a later read is the report) */
            if (k >= 0 && cc::node_at(c, b0)->op == cc::AstNodeVariable &&
                cc::node_at(c, b0)->a == x->a) {
                if (st->live)
                    st->u |= 1ull << k, st->i &= ~(1ull << k);
                w->selfv |= 1ull << k,
                    w->xsym[static_cast<size_t>(k)] = x->a,
                    w->xloc[k] = cc::node_at(c, b0)->loc,
                    w->xr[static_cast<size_t>(k)] = cc::node_range_bare(c, b0);
                return;
            }
        }
        if (k >= 0)
            st->u &= ~(1ull << k), st->i |= 1ull << k;
        {
            uint32_t ss = w->self;
            bool sh = w->selfhit;

            w->self =
                cc::uninitialized_is_tracked(c, c->syms[x->a].ty) ? x->a : 0,
            w->selfhit = false;
            cc::uninitialized_expression(w, x->b, st, false);
            if (w->selfhit && w->report && st->live && w->nself < 16) {
                w->sself[w->nself] = x->a, w->sloc[w->nself] = w->selfloc;
                w->sr[w->nself++] = w->selfr;
            }
            w->self = ss, w->selfhit = sh;
        }
        return;
    }
    case cc::AstNodeReturn:
        cc::uninitialized_expression(w, x->a, st, false);
        st->live = false;
        return;
    case cc::AstNodeIf: {
        int k = cc::uninitialized_condition_constant(w, x->a);
        cc::UninitializedState t{}, e{};

        cc::uninitialized_expression(w, x->a, st, false);
        t = *st, e = *st;
        t.live &= k != 0, e.live &= k != 1;
        cc::UninitializedState b4 = *st, tb = {.u = 0, .i = 0, .live = false},
                               eb = {.u = 0, .i = 0, .live = false},
                               *ob = w->brk, *oc = w->cont;
        bool db =
            ob &&
            ob ==
                w->dobrk; /* a break out of a do-while(0) still reaches what follows it */

        w->blk++, w->dep++;
        if (db)
            w->brk = w->dobrk = &tb, w->cont = oc == ob ? &tb : oc;
        cc::uninitialized_statement(w, x->b, &t);
        w->blk++;
        if (db)
            w->brk = w->dobrk = &eb, w->cont = oc == ob ? &eb : oc;
        cc::uninitialized_statement(w, x->c, &e);
        w->blk++, w->dep--, cc::uninitialized_pending_drop(w);
        if (db) {
            w->brk = w->dobrk = ob, w->cont = oc;
            cc::uninitialized_join(ob, &tb), cc::uninitialized_join(ob, &eb);
            /* an arm that leaves by break while the other falls through: decided after the do */
            if (b4.live && k < 0 &&
                !cc::uninitialized_condition_has_logic(c, x->a) &&
                (tb.live != eb.live) &&
                (tb.live ? !t.live && e.live : !e.live && t.live)) {
                const cc::UninitializedState *a = nullptr;
                if (tb.live) {
                    a = &tb;
                } else {
                    a = &eb;
                }

                const cc::UninitializedState *o = nullptr;
                if (tb.live) {
                    o = &e;
                } else {
                    o = &t;
                } /* the arm that falls through */

                /* uninitialized on one of the two edges so far; the fall-through may still change */
                for (uint64_t m = b4.u & ~b4.i &
                                  (((a->u & ~a->i) & (o->u | o->i)) |
                                   ((a->i & ~a->u) & o->u));
                     m; m &= m - 1) {
                    int v = std::countr_zero(m);

                    if (!(w->dcm >> v & 1))
                        w->dcn[static_cast<size_t>(v)] = 0;
                    w->dcm |= 1ull << v,
                        w->dcif[static_cast<size_t>(v)] = n,
                        w->dcf[static_cast<size_t>(v)] =
                            static_cast<uint8_t>(static_cast<int>(!tb.live) |
                                                 (a->u >> v & 1 ? 0 : 2));
                    if (w->dcn[static_cast<size_t>(v)] < 8)
                        w->dcl[static_cast<size_t>(v)][w->dcn[v]] = n,
                        w->dclf[static_cast<size_t>(v)][w->dcn[v]] = w->dcf[v];
                    if (w->dcn[static_cast<size_t>(v)] < 255)
                        w->dcn[static_cast<size_t>(v)]++;
                }
            }
        }
        if (b4.live && (!t.live || !e.live))
            w->spend =
                0; /* (a path leaves: clang finds no branch that always reaches the use) */
        else if (b4.live && k < 0 &&
                 !cc::uninitialized_condition_has_logic(c, x->a)) {
            uint64_t du = b4.u & ~b4.i; /* uninitialized before the if */
            uint64_t ti = t.i & ~t.u, tu = t.u & ~t.i, ei = e.i & ~e.u,
                     eu = e.u & ~e.i;

            for (uint64_t m = du & ((ti & eu) | (tu & ei)); m; m &= m - 1) {
                int v = std::countr_zero(m);

                w->spend |= 1ull << v,
                    w->sif[static_cast<size_t>(v)] = n,
                    w->sfalse[static_cast<size_t>(v)] = (ti >> v) & 1,
                    w->sdep[static_cast<size_t>(v)] = w->dep,
                    w->skind[static_cast<size_t>(v)] = 0;
            }
        }
        *st = t;
        cc::uninitialized_join(st, &e);
        return;
    }
    case cc::AstNodeDo:
        if (cc::uninitialized_condition_constant(w, x->a) ==
            0) { /* do-while(0): no back edge, a block whose breaks go to its end */
            cc::UninitializedState brk = {.u = 0, .i = 0, .live = false},
                                   *sb = w->brk, *sc = w->cont, *sd = w->dobrk;
            uint64_t sm = w->dcm;

            w->brk = w->cont = w->dobrk = &brk, w->dcm = 0;
            cc::uninitialized_statement(w, x->b, st);
            w->brk = sb, w->cont = sc, w->dobrk = sd;
            /* clang: the if's edge to the break reaches the use uninitialized, the fall-through initialized */
            for (uint64_t m = w->dcm; st->live && m; m &= m - 1) {
                int v = std::countr_zero(m);
                bool binit = w->dcf[static_cast<size_t>(v)] & 2,
                     inel =
                         w->dcf[static_cast<size_t>(v)] &
                         1; /* the break arm initialized it; it is the else */
                uint64_t b = 1ull << v;

                if (w->dcn[static_cast<size_t>(v)] > 1 && w->dcn[v] <= 8) {
                    /* clang: one warning per if whose break leaves it uninitialized (all of them) */
                    bool all = true;

                    for (uint32_t j = 0; j < w->dcn[static_cast<size_t>(v)];
                         j++)
                        all &= !(w->dclf[v][j] & 2);
                    if (!all || !(st->i & b) || (st->u & b))
                        continue;
                    w->spend |= b,
                        w->sif[static_cast<size_t>(v)] =
                            w->dcl[static_cast<size_t>(v)][0],
                        w->sdep[static_cast<size_t>(v)] = w->dep,
                        w->skind[static_cast<size_t>(v)] = 7;
                    w->ndl[static_cast<size_t>(v)] = w->dcn[v];
                    for (uint32_t j = 0; j < w->dcn[static_cast<size_t>(v)];
                         j++)
                        w->dl[v][j] = w->dcl[v][j],
                        w->dlf[v][j] = w->dclf[v][j] & 1;
                    continue;
                }
                if (w->dcn[static_cast<size_t>(v)] != 1 ||
                    (binit ? !(st->u & b) || (st->i & b)
                           : !(st->i & b) || (st->u & b)))
                    continue;
                w->spend |= b,
                    w->sif[static_cast<size_t>(v)] =
                        w->dcif[static_cast<size_t>(v)],
                    w->sdep[static_cast<size_t>(v)] = w->dep, w->skind[v] = 0;
                if (binit) {
                    w->sfalse[static_cast<size_t>(v)] = !inel;
                } else {
                    w->sfalse[static_cast<size_t>(v)] = inel;
                } /* the edge that reaches the use uninitialized */
            }
            w->dcm =
                sm; /* (an outer do's candidates: a nested one's are its own) */
            cc::uninitialized_join(st, &brk);
            cc::uninitialized_expression(w, x->a, st, false);
            return;
        }
        [[fallthrough]];
    case cc::AstNodeWhile:
    case cc::AstNodeFor:
        if (x->op == cc::AstNodeFor)
            cc::uninitialized_statement(w, x->a, st);
        w->blk++;
        w->spend = 0, w->dep++;
        cc::uninitialized_loop(w, x, st);
        w->dep--, cc::uninitialized_pending_drop(w);
        /* a loop that never loops back: its condition's false edge leaves it uninitialized (clang) */
        if (x->op != cc::AstNodeDo &&
            (x->op == cc::AstNodeWhile ? x->a : x->b) &&
            cc::uninitialized_condition_constant(
                w, x->op == cc::AstNodeWhile ? x->a : x->b) < 0)
            cc::uninitialized_pending_add(w, n, 6, &w->lp_head, &w->lp_brk,
                                          &w->lp_cx, false);
        w->blk++;
        return;
    case cc::AstNodeSwitch: {
        cc::UninitializedState *sb = w->brk, *si = w->swin,
                               brk = {.u = 0, .i = 0, .live = false}, in{};
        bool sk = w->sw_const, sh = w->sw_hit, def = false;
        I128 sv = w->sw_val;
        cc::Value cv{};

        cc::UninitializedState *ssb = w->swbrk;
        std::array<uint32_t, 8> ssl;
        uint32_t snl = w->nswlab;
        uint32_t sarm = w->swarm;
        uint64_t ssm = w->swmask, scand = w->swcand;

        memcpy(ssl.data(), w->swlab, sizeof ssl);

        cc::uninitialized_expression(w, x->a, st, false);
        in = *st;
        w->spend = 0;
        w->brk = &brk, w->swin = &in;
        w->swbrk = &brk, w->nswlab = 0, w->swarm = 0, w->swmask = 0,
        w->swcand = 0;
        w->sw_const = cc::eval(c, x->a, &cv) && cv.kind == cc::CcValueInteger;
        if (w->sw_const) {
            w->sw_val = cv.i;
        } else {
            w->sw_val = 0;
        }
        w->sw_hit =
            w->sw_const && cc::reach_case_matches(&w->fl, x->b, w->sw_val);
        def = cc::reach_has_default(&w->fl, x->b);
        if (w->sw_const) {
            def = (w->sw_hit || def);
        }
        st->live = false;
        w->dep++;
        cc::uninitialized_statement(w, x->b, st);
        cc::uninitialized_switch_arm(w, st);
        w->dep--, cc::uninitialized_pending_drop(w);
        w->blk++;
        cc::uninitialized_join(st, &brk);
        if (!def)
            cc::uninitialized_join(st, &in);
        /* an arm that left a variable uninitialized, which is maybe-initialized after the switch */
        if (in.live && st->live && !w->sw_const)
            for (uint64_t m = w->swcand & (in.u & ~in.i) & st->u & st->i; m;
                 m &= m - 1) {
                int v = std::countr_zero(m);
                w->spend |= 1ull << v, w->sif[static_cast<size_t>(v)] = n,
                                       w->sdep[static_cast<size_t>(v)] = w->dep,
                                       w->skind[v] = 4;
            }
        w->swbrk = ssb, w->nswlab = snl, w->swarm = sarm, w->swmask = ssm,
        w->swcand = scand;
        memcpy(w->swlab, ssl.data(), sizeof ssl);
        w->brk = sb, w->swin = si, w->sw_const = sk, w->sw_hit = sh,
        w->sw_val = sv;
        return;
    }
    case cc::AstNodeCase:
    case cc::AstNodeDefault:
        if (w->swbrk ==
            w->brk) { /* (a label of the switch being walked, not inside a loop of it) */
            /* a fallthrough into it continues the arm (case A: case CC_COMPLEX_BINARY: ...: A's edge is named) */
            if (!st->live) {
                w->nswlab = 0, w->swarm++;
                if (w->swin) {
                    w->swmask = w->swin->u & ~w->swin->i;
                } else {
                    w->swmask = 0;
                }
            }
            if (w->nswlab < 8)
                w->swlab[w->nswlab++] = n;
        }
        if (w->swin) {
            bool here = true;

            if (w->sw_const && x->op == cc::AstNodeCase)
                here =
                    w->sw_val >= c->ipool[x->a] && w->sw_val <= c->ipool[x->b];
            else if (w->sw_const)
                here = !w->sw_hit;
            if (here) {
                /* a fallthrough that initialized it joins the switch's jump that did not */
                if (st->live && w->swin->live && w->swbrk == w->brk &&
                    !w->sw_const)
                    for (uint64_t m =
                             (w->swin->u & ~w->swin->i) & st->i & ~st->u;
                         m; m &= m - 1) {
                        int v = std::countr_zero(m);

                        w->spend |= 1ull << v,
                            w->sif[static_cast<size_t>(v)] = n,
                            w->sfalse[static_cast<size_t>(v)] = false,
                            w->sdep[static_cast<size_t>(v)] = w->dep,
                            w->skind[static_cast<size_t>(v)] = 4;
                        w->swc[v][0] = n, w->swa[v][0] = 0, w->nswc[v] = 1;
                    }
                cc::uninitialized_join(st, w->swin);
            }
        }
        w->blk++;
        cc::uninitialized_statement(w, x->c, st);
        return;
    case cc::AstNodeLabel:
        if (x->a >= w->first && x->a - w->first < w->nlab) {
            cc::uninitialized_join(st, &w->lab[x->a - w->first]);
            w->seen[x->a - w->first] = 1;
        }
        w->spend = 0;
        w->blk++;
        cc::uninitialized_statement(w, x->c, st);
        return;
    case cc::AstNodeGoto:
        cc::uninitialized_goto(w, x->a, st);
        st->live = false;
        return;
    case cc::AstNodeGotoIndirect:
        cc::uninitialized_expression(w, x->a, st, false);
        for (uint32_t l = w->first; l < w->first + w->nlab; l++)
            if (c->labels[l].addr_taken)
                cc::uninitialized_goto(w, l, st);
        st->live = false;
        return;
    case cc::AstNodeBreak:
        if (w->brk && w->brk == w->swbrk)
            cc::uninitialized_switch_arm(w, st);
        if (w->brk)
            cc::uninitialized_join(w->brk, st);
        st->live = false;
        return;
    case cc::AstNodeContinue:
        if (w->cont)
            cc::uninitialized_join(w->cont, st);
        st->live = false;
        return;
    case cc::AstNodeAsm: {
        const AstAsmStatement *a = &c->asms[x->a];

        for (uint32_t i = a->nout; i < a->nout + a->nin; i++)
            cc::uninitialized_expression(w, a->ops[i].expr, st, false);
        for (const auto &operand : common::vspan(a->ops, a->nout)) {
            uint32_t e = operand.expr;
            const char *cs = nullptr;
            if (operand.constraint) {
                cs = c->strs[operand.constraint - 1].s;
            } else {
                cs = "";
            }

            (void)cs; /* (clang: a "+" operand is not a use, -Wuninitialized) */
            if (cc::node_at(c, e)->op == cc::AstNodeVariable) {
                cc::uninitialized_write(w, e, st);
            } else
                cc::uninitialized_lvalue(w, e, st);
        }
        for (auto entry : a->labels_range())
            cc::uninitialized_goto(w, entry, st);
        return;
    }
    default:
        return;
    }
}

/* the end of a then/else statement as clang's getEndLoc: an expression statement ends with its expression */
static uint32_t uninitialized_statement_end(cc::Context *c, uint32_t n)
{
    if (cc::node_at(c, n)->op == cc::AstNodeExpression && cc::node_at(c, n)->a)
        return cc::node_range_bare(c, cc::node_at(c, n)->a).e;
    return pp::token_end_find(c->p, c->span[n].e);
}

static bool uninitialized_sometimes_report(cc::Context *c,
                                           cc::UninitializedWalk *w, uint32_t k)
{
    static const auto g = std::to_array<const char *const>(
        {"uninitialized", "all", "most", nullptr});
    const cc::Sym *y = &c->syms[w->var[k]];
    const cc::Node *x = cc::node_at(c, w->sif[k]);
    diag::Span cr = cc::node_range_bare(c, x->a), r[2];
    int nr = 1;
    bool f = w->sfalse[k];
    diag::Info d = {.what = "note",
                    .loc = w->uloc[k],
                    .r = &w->ur[k],
                    .nr = 1,
                    .fx = nullptr,
                    .nfx = 0,
                    .ms = nullptr,
                    .mlen = 0};

    static const auto op =
        std::to_array<const char *const>({"if", "&&", "||", "?:"});
    int kd = w->skind[k];

    if (kd == 7) { /* each if, the later first (clang's CFG order) */
        bool any = false;

        w->skind[k] = 0;
        for (uint32_t j = w->ndl[k]; j-- > 0;) {
            w->sif[k] = w->dl[k][j], w->sfalse[k] = w->dlf[k][j];
            any |= cc::uninitialized_sometimes_report(c, w, k);
        }
        w->skind[k] = 7;
        return any;
    }

    if (kd == 1 || kd == 2 || kd == 3) {
        cr = cc::node_range_bare(c, x->a);
        if (!cc::report_warning(
                c, "sometimes-uninitialized", true, g.data(), cr.b, &cr, 1,
                nullptr, 0,
                "variable '%.*s' is used uninitialized whenever '%s' condition "
                "is %s",
                cc::identifier_length(y->name), cc::identifier_string(y->name),
                op[static_cast<size_t>(kd)], f ? "false" : "true"))
            return false;
        diag::report_extended(pp::diagnostics(c->p), &d,
                              "uninitialized use occurs here");
        if (kd != 3)
            r[0] =
                VCC_LITERAL(diag::Span, cr.b, cc::node_range_bare(c, x->b).b);
        else if (f)
            r[0] =
                VCC_LITERAL(diag::Span, cr.b, cc::node_range_bare(c, x->b).b),
            r[1] = VCC_LITERAL(diag::Span, cc::node_range_bare(c, x->b).e,
                               cc::node_range_bare(c, x->c).e),
            nr = 2;
        else
            r[0] =
                VCC_LITERAL(diag::Span, cr.b, cc::node_range_bare(c, x->c).b);
        d = VCC_LITERAL(diag::Info, "note", r[0].b, r, nr, NULL, 0, NULL, 0);
        const char *selected = nullptr;
        if (f) {
            selected = "true";
        } else {
            selected = "false";
        }
        diag::report_extended(pp::diagnostics(c->p), &d,
                              "remove the '%s' if its condition is always %s",
                              op[static_cast<size_t>(kd)], selected);
        return true;
    }
    if (kd == 6) {
        uint32_t selected_2 = 0;
        if (x->op == cc::AstNodeWhile) {
            selected_2 = x->a;
        } else {
            selected_2 = x->b;
        }
        cr = cc::node_range_bare(c, selected_2);
        if (!cc::report_warning(
                c, "sometimes-uninitialized", true, g.data(), cr.b, &cr, 1,
                nullptr, 0,
                "variable '%.*s' is used uninitialized whenever "
                "'%s' loop exits because its condition is false",
                cc::identifier_length(y->name), cc::identifier_string(y->name),
                x->op == cc::AstNodeWhile ? "while" : "for"))
            return false;
        diag::report_extended(pp::diagnostics(c->p), &d,
                              "uninitialized use occurs here");
        {
            diag::Fixit fx = {
                .b = cr.b,
                .e = cr.e,
                .s = "1",
                .app =
                    0}; /* (while: the condition becomes 1; for: it is removed) */

            d = VCC_LITERAL(diag::Info, "note", cr.b, &cr, 1, &fx,
                            x->op == cc::AstNodeWhile, NULL, 0);
            diag::report_extended(pp::diagnostics(c->p), &d,
                                  "remove the condition if it is always true");
        }
        return true;
    }
    if (kd == 4) {
        /* each label's edge: later arms first (clang's CFG order), a stack of labels in order */
        std::array<uint32_t, 8> ord;
        uint32_t n = w->nswc[k];
        bool any = false;

        for (uint32_t i = 0; i < n; i++)
            ord[i] = i;
        for (uint32_t i = 1; i < n; i++)
            for (uint32_t j = i;
                 j > 0 && w->swa[k][ord[j]] > w->swa[k][ord[j - 1]]; j--) {
                uint32_t t = ord[j];

                ord[j] = ord[j - 1], ord[j - 1] = t;
            }
        for (auto entry : common::vspan(ord.data(), n)) {
            uint32_t ln = w->swc[k][entry];
            diag::Span kr = cc::uninitialized_case_range(c, ln);

            if (!cc::report_warning(
                    c, "sometimes-uninitialized", true, g.data(), kr.b, &kr, 1,
                    nullptr, 0,
                    "variable '%.*s' is used uninitialized whenever switch %s "
                    "is taken",
                    cc::identifier_length(y->name),
                    cc::identifier_string(y->name),
                    cc::node_at(c, ln)->op == cc::AstNodeCase ? "case"
                                                              : "default"))
                continue;
            d = VCC_LITERAL(diag::Info, "note", w->uloc[k], &w->ur[k], 1, NULL,
                            0, NULL, 0);
            diag::report_extended(pp::diagnostics(c->p), &d,
                                  "uninitialized use occurs here");
            any = true;
        }
        return any;
    }
    if (!cc::report_warning(c, "sometimes-uninitialized", true, g.data(), cr.b,
                            &cr, 1, nullptr, 0,
                            "variable '%.*s' is used uninitialized whenever "
                            "'if' condition is %s",
                            cc::identifier_length(y->name),
                            cc::identifier_string(y->name),
                            f ? "false" : "true"))
        return false;
    diag::report_extended(pp::diagnostics(c->p), &d,
                          "uninitialized use occurs here");
    if (f) {
        r[0] = VCC_LITERAL(diag::Span, c->span[w->sif[k]].b, c->span[x->b].b);
        if (x->c) /* (after an expression statement: its ';') */
            r[1] = VCC_LITERAL(diag::Span,
                               cc::node_at(c, x->b)->op == cc::AstNodeExpression
                                   ? c->span[x->b].e
                                   : cc::uninitialized_statement_end(c, x->b),
                               cc::uninitialized_statement_end(c, x->c)),
            nr = 2;
    } else
        r[0] = VCC_LITERAL(diag::Span, c->span[w->sif[k]].b,
                           x->c ? c->span[x->c].b
                           : cc::node_at(c, x->b)->op == cc::AstNodeBlock
                               ? cc::uninitialized_statement_end(c, x->b)
                               : c->span[x->b].e); /* (no else: the whole if) */
    d = VCC_LITERAL(diag::Info, "note", r[0].b, r, nr, NULL, 0, NULL, 0);
    const char *selected_3 = nullptr;
    if (f) {
        selected_3 = "true";
    } else {
        selected_3 = "false";
    }
    diag::report_extended(pp::diagnostics(c->p), &d,
                          "remove the 'if' if its condition is always %s",
                          selected_3);
    return true;
}

static const char *uninitialized_zero_initializer_text(cc::Context *c,
                                                       cc::AstQualifiedType t)
{
    int k = cc::type_kind(c, cc::canon(c, t));

    if (k == cc::AstTypeEnum ||
        ((k == cc::AstTypeStruct || k == cc::AstTypeUnion) &&
         !cc::type_is_complex(c, t)))
        return nullptr;
    if (k >= cc::AstTypeBfloat16 && k <= cc::AstTypeFloat128)
        return " = 0.0";
    if (k == cc::AstTypeBool &&
        pp::macro_id_is_defined(c->p, port::intern_cstr("false")))
        return " = false";
    if (k == cc::AstTypePointer &&
        pp::macro_id_is_defined(c->p, port::intern_cstr("NULL")))
        return " = NULL";
    if (k == cc::AstTypeChar || k == cc::AstTypeSignedChar ||
        k == cc::AstTypeUnsignedChar)
        return " = '\\0'";
    return " = 0";
}

void uninitialized_check(cc::Context *c, uint32_t body, uint32_t first_label)
{
    cc::UninitializedWalk ww, *w = &ww;
    cc::UninitializedState st = {.u = 0, .i = 0, .live = true}, small[16];
    std::array<uint8_t, 64> seen;
    uint32_t nl = c->nlabel - first_label;

    static const auto gs = std::to_array<const char *const>(
        {"uninitialized", "all", "most", nullptr});

    if (!diag::warning_state(pp::diagnostics(c->p), "uninitialized", false,
                             cc::warning_group_all) &&
        !diag::warning_state(pp::diagnostics(c->p), "sometimes-uninitialized",
                             false, gs.data()) &&
        !diag::pragma_active(pp::diagnostics(
            c->p))) /* (a pragma may turn them on here: each warning asks at its location) */
        return; /* (-Wsometimes-uninitialized alone runs it too) */
    /* (only the head is cleared: the report arrays are written before they are read) */
    memset(static_cast<void *>(w), 0, offsetof(cc::UninitializedWalk, uloc));
    w->c = c, w->fl.c = c;
    w->lab = static_cast<cc::UninitializedState *>(
        nl <= 16 ? small : calloc(nl, sizeof(cc::UninitializedState) + 1)),
    w->first = first_label, w->nlab = nl;
    if (!w->lab)
        return;
    if (nl <= 16) {
        w->seen = seen.data();
    } else {
        w->seen = reinterpret_cast<uint8_t *>(w->lab + nl);
    }
    memset(small, 0, sizeof small);
    for (auto entry : common::vspan(c->uv, c->nuv))
        cc::uninitialized_variable_add(w, entry);
    if (!w->nv && !(c->uv_any & 2)) {
        if (w->lab != small)
            free(w->lab);
        return;
    }
    for (int it = 0; it < 16; it++) {
        w->changed = false;
        w->report = true, w->nord = w->nself = 0, w->done = 0, w->blk = 0,
        w->spend = 0;
        memset(w->seen, 0, nl);
        st = VCC_LITERAL(cc::UninitializedState, 0, 0, true);
        cc::uninitialized_statement(w, body, &st);
        if (!w->changed)
            break;
    }
    for (uint32_t j = 0; j < w->nself; j++) {
        const cc::Sym *y = &c->syms[w->sself[j]];
        diag::Span r[2] = {{.b = y->loc, .e = pp::token_end_find(c->p, y->loc)},
                           w->sr[j]};

        cc::report_warning(c, "uninitialized", false, cc::warning_group_all,
                           w->sloc[j], r, 2, nullptr, 0,
                           "variable '%.*s' is uninitialized when used within "
                           "its own initialization",
                           cc::identifier_length(y->name),
                           cc::identifier_string(y->name));
    }
    /* later blocks first, in order within a block */
    for (uint32_t j = 1; j < w->nord; j++)
        for (uint32_t i = j;
             i > 0 && w->ublk[w->order[i]] > w->ublk[w->order[i - 1]]; i--) {
            uint32_t t = w->order[i];

            w->order[i] = w->order[i - 1], w->order[i - 1] = t;
        }
    for (uint32_t j = 0; j < w->nord; j++) {
        uint32_t k = w->order[j];
        const cc::Sym *y = &c->syms[w->var[k]];
        const char *z = cc::uninitialized_zero_initializer_text(c, y->ty);

        if (w->kind[k] == 1 && (w->selfv >> k & 1) && w->xsym[k] == w->var[k]) {
            diag::Span r[2] = {
                {.b = y->loc, .e = pp::token_end_find(c->p, y->loc)}, w->xr[k]};

            cc::report_warning(c, "uninitialized", false, cc::warning_group_all,
                               w->xloc[k], r, 2, nullptr, 0,
                               "variable '%.*s' is uninitialized when used "
                               "within its own initialization",
                               cc::identifier_length(y->name),
                               cc::identifier_string(y->name));
            continue;
        }
        if (w->kind[k] == 2) {
            if (!cc::uninitialized_sometimes_report(c, w, k))
                continue;
        } else if (!cc::report_warning(
                       c, "uninitialized", false, cc::warning_group_all,
                       w->uloc[k], &w->ur[k], 1, nullptr, 0,
                       "variable '%.*s' is uninitialized when used here",
                       cc::identifier_length(y->name),
                       cc::identifier_string(y->name)))
            continue;
        if (z) {
            /* the declarator's end: the name, or ')' of a function pointer (not an asm label or attributes) */
            bool fp =
                cc::type_kind(c, cc::canon(c, y->ty)) == cc::AstTypePointer &&
                cc::type_kind(
                    c,
                    cc::canon(c, cc::type_at(c, cc::canon(c, y->ty))->base)) ==
                    cc::AstTypeFunction;
            uint32_t selected = 0;
            if (fp && y->ple && !y->asmname && !y->attrs) {
                selected = y->ple;
            } else {
                selected = y->loc;
            }
            uint32_t e = pp::token_end_find(c->p, selected);
            diag::Fixit fx = {.b = e, .e = e, .s = z, .app = 0};
            diag::Info d = {.what = "note",
                            .loc = e,
                            .r = nullptr,
                            .nr = 0,
                            .fx = &fx,
                            .nfx = 1,
                            .ms = nullptr,
                            .mlen = 0};

            diag::report_extended(
                pp::diagnostics(c->p), &d,
                "initialize the variable '%.*s' to silence this warning",
                cc::identifier_length(y->name), cc::identifier_string(y->name));
        } else
            cc::report_note(
                c, y->plb ? y->plb : y->loc, "variable '%.*s' is declared here",
                cc::identifier_length(y->name), cc::identifier_string(y->name));
    }
    if (w->lab != small)
        free(w->lab);
}

} // namespace cc

} // extern "C++"
