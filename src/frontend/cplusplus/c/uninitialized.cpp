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
    Context *c{};
    ReachState
        fl{}; /* for cc_reach_condition_constant / cc_reach_case_matches */
    std::array<uint32_t, 64> var{};
    uint32_t nv{};
    common::FixedHashIndex<128, uint8_t> by_symbol; /* of var */
    UninitializedState *lab{};
    uint8_t *seen{}; /* label reached in this pass: a goto to it is backward */
    uint32_t first{}, nlab{};
    bool changed{}, report{};
    UninitializedState *brk{}, *cont{}, *swin{};
    UninitializedState *
        dobrk{}; /* the exit of the do-while(0) being walked (no back edge: a block) */
    uint64_t
        dcm{}; /* ... variables an if's break arm leaves uninitialized there */
    std::array<uint32_t, 64>
        dcif{}; /* ... that if (one per variable; dcn counts them) */
    std::array<uint8_t, 64> dcf{};
    std::array<uint8_t, 64> dcn{};
    std::array<std::array<uint32_t, 8>, 64>
        dcl{}; /* ... all of them (dcn of them, up to 8), with their dcf */
    std::array<std::array<uint8_t, 8>, 64> dclf{};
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
    std::array<uint8_t, 64>
        skind{}; /* (7: the ifs breaking out of one do-while(0): dl, dlf, ndl) */
    std::array<std::array<uint32_t, 8>, 64> dl{};
    std::array<std::array<uint8_t, 8>, 64> dlf{};
    std::array<uint8_t, 64> ndl{};
    std::array<diag::Span, 64>
        skr{}; /* ... a case: its value / default's range */
    /* the switch being walked: the case arm entered from it only, and what it leaves uninitialized */
    UninitializedState *swbrk{};
    std::array<uint32_t, 8> swlab{};
    uint32_t nswlab{};
    uint32_t
        swarm{}; /* the arm's labels (stacked: case A: case B:), its number */
    uint64_t swmask{}, swcand{};
    std::array<std::array<uint32_t, 8>, 64>
        swc{}; /* per variable: the labels whose edge leaves it uninitialized */
    std::array<std::array<uint8_t, 8>, 64> swa{};
    std::array<uint8_t, 64>
        nswc{}; /* ... 0 if, 1 &&, 2 ||, 3 ?:, 4 case, 5 default */
    std::array<uint32_t, 64> sdep{};
    UninitializedState lp_head{}, lp_cx{}, lp_brk{};
    /* the last loop walked: its head at the fixpoint, its exits */ /* ... at this branch depth: the use must post-dominate it */
    std::array<uint8_t, 64> kind{}; /* report: 1 definite, 2 sometimes */
    std::array<diag::Span, 64> ur{};
    std::array<uint32_t, 16> sself{};
    std::array<uint32_t, 16> sloc{}; /* self-initializations */
    std::array<diag::Span, 16> sr{};
    /* T x = x (exactly): x stays uninitialized; a later read reports the initialization (clang) */
    uint64_t selfv{};
    std::array<uint32_t, 64> xloc{};
    std::array<uint32_t, 64> xsym{};
    std::array<diag::Span, 64> xr{};
};

/* the condition can be a constant (cc_reach_condition_constant's cases): most are not, and cc_eval is not free */
static bool uninitialized_condition_may_be_constant(Context *c, uint32_t n)
{

    if (!n)
        return true;
    const Node *x = node_at(c, n);
    switch (x->op) {
    case AstNodeKind::Number:
    case AstNodeKind::FloatNumber:
    case AstNodeKind::String:
    case AstNodeKind::LabelAddress:
        return true;
    case AstNodeKind::Variable:
        return (ast_type_qualifiers(c->syms[x->a].ty) & AstQualifierConst) ||
               type_kind(c, x->ty) == AstTypeKind::Array ||
               type_kind(c, x->ty) == AstTypeKind::Function;
    case AstNodeKind::Address:
        return true; /* (&global, &x->f) */
    case AstNodeKind::Cast:
    case AstNodeKind::Unary:
        return uninitialized_condition_may_be_constant(c, x->a);
    case AstNodeKind::Binary:
    case AstNodeKind::Comma:
        return uninitialized_condition_may_be_constant(c, x->a) &&
               uninitialized_condition_may_be_constant(c, x->b);
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr:
        return uninitialized_condition_may_be_constant(c, x->a) ||
               uninitialized_condition_may_be_constant(c, x->b);
    case AstNodeKind::Conditional:
        return uninitialized_condition_may_be_constant(c, x->a) ||
               (uninitialized_condition_may_be_constant(c, x->b) &&
                uninitialized_condition_may_be_constant(c, x->c));
    case AstNodeKind::Builtin:
        return true;
    default:
        return false;
    }
}

static int uninitialized_condition_constant(UninitializedWalk *w, uint32_t n)
{
    if (uninitialized_condition_may_be_constant(w->c, n)) {
        return reach_condition_constant(&w->fl, n);
    }
    return -1;
}

/* && || ?: in a condition: clang names that operator's edge instead */
static bool uninitialized_condition_has_logic(Context *c, uint32_t n)
{
    while (n && (node_at(c, n)->op == AstNodeKind::Cast ||
                 node_at(c, n)->op == AstNodeKind::Unary))
        n = node_at(c, n)->a;
    if (!n)
        return false;
    switch (node_at(c, n)->op) {
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr:
    case AstNodeKind::Conditional:
        return true;
    case AstNodeKind::Binary:
    case AstNodeKind::Comma:
    case AstNodeKind::Assign:
        return uninitialized_condition_has_logic(c, node_at(c, n)->a) ||
               uninitialized_condition_has_logic(c, node_at(c, n)->b);
    default:
        return false;
    }
}

/* a branch at node n (kind as skind) left the variables uninitialized before it initialized on path a only, uninitialized on path b */
static void uninitialized_pending_add(UninitializedWalk *w, uint32_t n,
                                      int kind, const UninitializedState *b4,
                                      const UninitializedState *a,
                                      const UninitializedState *b, bool f)
{

    if (!b4->live || !a->live || !b->live)
        return;
    uint64_t m = (b4->u & ~b4->i) & (a->i & ~a->u) & (b->u & ~b->i);
    for (; m; m &= m - 1) {
        int v = std::countr_zero(m);

        w->spend |= 1ull << v,
            w->sif[static_cast<size_t>(v)] = n,
            w->sfalse[static_cast<size_t>(v)] = f,
            w->sdep[static_cast<size_t>(v)] = w->dep,
            w->skind[static_cast<size_t>(v)] = static_cast<uint8_t>(kind);
    }
}

/* a case arm reaches the switch's end (break, or the end of the body) with st */
static void uninitialized_switch_arm(UninitializedWalk *w,
                                     const UninitializedState *st)
{
    if (!w->nswlab || !st->live)
        return;
    for (uint64_t m = w->swmask & st->u & ~st->i; m; m &= m - 1) {
        int v = std::countr_zero(m);

        if (!(w->swcand & (1ull << v)))
            w->nswc[static_cast<size_t>(v)] = 0;
        w->swcand |= 1ull << v;
        for (uint32_t i = 0;
             i < w->nswlab && w->nswc[static_cast<size_t>(v)] < 8; i++) {
            bool dup = false;

            for (uint32_t j = 0; j < w->nswc[static_cast<size_t>(v)]; j++)
                dup |= w->swc[static_cast<size_t>(v)][j] == w->swlab[i];
            if (!dup)
                w->swa[static_cast<size_t>(v)]
                      [w->nswc[static_cast<size_t>(v)]] =
                    static_cast<uint8_t>(w->swarm),
          w->swc[static_cast<size_t>(v)][w->nswc[static_cast<size_t>(v)]++] =
                    w->swlab[i];
        }
    }
}

/* a case label's value, default's keyword: the warning's range */
static diag::Span uninitialized_case_range(Context *c, uint32_t n)
{
    uint32_t b = node_at(c, n)->loc;
    size_t len = 0;
    const char *t = {};
    size_t i = 0, e = 0;

    for (uint32_t n2 = 256; !t && n2 >= 8;
         n2 /= 2) /* (near the end of the file) */
        t = pp::source_text(c->p, b, b + n2, &len);

    if (node_at(c, n)->op == AstNodeKind::Default || !t)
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
static inline void uninitialized_pending_drop(UninitializedWalk *w)
{
    for (uint64_t m = w->spend; m; m &= m - 1) {
        int v = std::countr_zero(m);

        if (w->sdep[static_cast<size_t>(v)] > w->dep)
            w->spend &= ~(1ull << v);
    }
}

static inline void uninitialized_join(UninitializedState *a,
                                      const UninitializedState *b)
{
    if (!b->live)
        return;
    if (!a->live) {
        *a = *b;
        return;
    }
    a->u |= b->u, a->i |= b->i;
}

static int uninitialized_variable_index(UninitializedWalk *w, uint32_t s)
{
    uint32_t at = w->by_symbol.find(common::hash_u64(s),
                                    [&](uint32_t i) { return w->var[i] == s; });

    if (at == common::no_index)
        return -1;
    return static_cast<int>(at);
}

static int uninitialized_variable_add(UninitializedWalk *w, uint32_t s)
{
    int k = uninitialized_variable_index(w, s);

    if (k >= 0 || w->nv >= 64)
        return k;
    w->by_symbol.insert(common::hash_u64(s), w->nv);
    w->var[w->nv] = s;
    return static_cast<int>(w->nv++);
}

static void uninitialized_read(UninitializedWalk *w, uint32_t n,
                               UninitializedState *st)
{
    Context *c = w->c;
    int k = 0;

    if (!st->live)
        return;
    if (w->self && node_at(c, n)->a == w->self && !w->selfhit) {
        w->selfhit = true, w->selfloc = node_at(c, n)->loc,
        w->selfr = node_range_bare(w->c, n);
        return;
    }
    if ((k = uninitialized_variable_index(w, node_at(c, n)->a)) < 0)
        return;
    uint64_t b = 1ull << k;
    if (!w->report || !(st->u & b))
        return;
    if (!(st->i & b) &&
        (!(w->done & b) || w->kind[static_cast<size_t>(k)] == 2)) {
        if (!(w->done & b))
            w->order[w->nord++] = static_cast<uint32_t>(k);
        w->done |= b, w->kind[static_cast<size_t>(k)] = 1;
        w->uloc[static_cast<size_t>(k)] = node_at(c, n)->loc,
        w->ur[static_cast<size_t>(k)] = node_range_bare(w->c, n),
        w->ublk[static_cast<size_t>(k)] = w->blk;
    } else if ((st->i & b) && (w->spend & b) &&
               w->sdep[static_cast<size_t>(k)] == w->dep && !(w->done & b)) {
        w->done |= b, w->kind[static_cast<size_t>(k)] = 2;
        w->uloc[static_cast<size_t>(k)] = node_at(c, n)->loc,
        w->ur[static_cast<size_t>(k)] = node_range_bare(w->c, n),
        w->ublk[static_cast<size_t>(k)] = w->blk;
        w->order[w->nord++] = static_cast<uint32_t>(k);
    }
}

static void uninitialized_write(UninitializedWalk *w, uint32_t n,
                                UninitializedState *st)
{
    Context *c = w->c;
    int k = uninitialized_variable_index(w, node_at(c, n)->a);

    if (k >= 0)
        st->u &= ~(1ull << k), st->i |= 1ull << k, w->spend &= ~(1ull << k),
            w->swmask &= ~(1ull << k);
}

static void uninitialized_expression(UninitializedWalk *w, uint32_t e,
                                     UninitializedState *st, bool ignore);

/* an assigned operand: a variable is not read, anything else is */
static void uninitialized_lvalue(UninitializedWalk *w, uint32_t e,
                                 UninitializedState *st)
{
    Context *c = w->c;

    while (e && (node_at(c, e)->op == AstNodeKind::Member ||
                 node_at(c, e)->op ==
                     AstNodeKind::Unary)) /* (a member, __real/__imag) */
        e = node_at(c, e)->a;
    if (e && node_at(c, e)->op != AstNodeKind::Variable)
        uninitialized_expression(w, e, st, false);
}

static void uninitialized_statement(UninitializedWalk *w, uint32_t n,
                                    UninitializedState *st);

static void uninitialized_expression(UninitializedWalk *w, uint32_t e,
                                     UninitializedState *st, bool ignore)
{
    Context *c = w->c;

    if (!e)
        return;
    const Node *x = node_at(c, e);
    switch (x->op) {
    case AstNodeKind::Variable:
        if (!ignore)
            uninitialized_read(w, e, st);
        return;
    case AstNodeKind::Assign:
        if (node_at(c, x->a)->op == AstNodeKind::Variable) {
            if (x->aux)
                uninitialized_read(w, x->a, st);
            uninitialized_expression(w, x->b, st, false);
            uninitialized_write(w, x->a, st);
        } else {
            uint32_t v = x->a;

            /* __real/__imag of a _Complex variable: initializes it (clang) */
            while (node_at(c, v)->op == AstNodeKind::Member ||
                   node_at(c, v)->op == AstNodeKind::Unary)
                v = node_at(c, v)->a;
            if (x->aux)
                uninitialized_expression(w, x->a, st, false);
            uninitialized_expression(w, x->b, st, false);
            if (!x->aux)
                uninitialized_lvalue(w, x->a, st);
            if (node_at(c, v)->op == AstNodeKind::Variable)
                uninitialized_write(w, v, st);
        }
        return;
    case AstNodeKind::PreIncrement:
    case AstNodeKind::PreDecrement:
    case AstNodeKind::PostIncrement:
    case AstNodeKind::PostDecrement:
        uninitialized_expression(w, x->a, st, false);
        if (node_at(c, x->a)->op == AstNodeKind::Variable)
            uninitialized_write(w, x->a, st);
        return;
    case AstNodeKind::Address: {
        uint32_t v = x->a;

        while (node_at(c, v)->op == AstNodeKind::Member ||
               node_at(c, v)->op == AstNodeKind::Unary)
            v = node_at(c, v)->a;
        if (node_at(c, v)->op == AstNodeKind::Variable)
            uninitialized_write(w, v,
                                st); /* (escapes: initialized from here on) */
        else
            uninitialized_lvalue(w, x->a, st);
        return;
    }
    case AstNodeKind::Cast:
        uninitialized_expression(w, x->a, st,
                                 x->cast_kind() == AstCastKind::Void);
        return;
    case AstNodeKind::Call:
        uninitialized_expression(w, x->a, st, false);
        for (uint32_t i = 0; i < x->c; i++) {
            uint32_t a = c->lists[x->b + i];

            /* &v for a pointer-to-const parameter: neither a use nor an initialization */
            if (node_at(c, a)->op == AstNodeKind::Cast &&
                node_at(c, node_at(c, a)->a)->op == AstNodeKind::Address &&
                node_at(c, node_at(c, node_at(c, a)->a)->a)->op ==
                    AstNodeKind::Variable &&
                type_kind(c, node_at(c, a)->ty) == AstTypeKind::Pointer &&
                (ast_type_qualifiers(type_at(c, node_at(c, a)->ty)->base) &
                 AstQualifierConst))
                continue;
            uninitialized_expression(w, a, st, false);
        }
        if (reach_is_noreturn(&w->fl, e))
            st->live = false;
        return;
    case AstNodeKind::Builtin:
        for (uint32_t i = 0; i < x->c; i++) {
            uint32_t a = c->lists[x->b + i];

            if (i == 0 && (x->builtin_id() == BuiltinId::VaStart ||
                           x->builtin_id() == BuiltinId::VaCopy)) {
                while (node_at(c, a)->op == AstNodeKind::Cast ||
                       node_at(c, a)->op == AstNodeKind::Address)
                    a = node_at(c, a)->a;
                if (node_at(c, a)->op == AstNodeKind::Variable) {
                    uninitialized_write(
                        w, a,
                        st); /* (va_start/va_copy initialize their va_list) */
                    continue;
                }
            }
            uninitialized_expression(w, a, st, false);
        }
        if (reach_is_noreturn(&w->fl, e))
            st->live = false;
        return;
    case AstNodeKind::Conditional: {
        int k = uninitialized_condition_constant(w, x->a);
        UninitializedState t{}, f{};

        uninitialized_expression(w, x->a, st, false);
        t = *st, f = *st;
        t.live &= k != 0, f.live &= k != 1;
        UninitializedState b4 = *st;

        w->blk++, w->dep++;
        if (x->b)
            uninitialized_expression(w, x->b, &t, ignore);
        w->blk++;
        uninitialized_expression(w, x->c, &f, ignore);
        w->blk++, w->dep--, uninitialized_pending_drop(w);
        if (k < 0 && x->b) {
            uninitialized_pending_add(w, e, 3, &b4, &t, &f, true);
            uninitialized_pending_add(w, e, 3, &b4, &f, &t, false);
        }
        *st = VCC_LITERAL(UninitializedState, 0, 0, false);
        uninitialized_join(st, &t), uninitialized_join(st, &f);
        return;
    }
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr: {
        int k = uninitialized_condition_constant(w, x->a);
        bool is_and = x->op == AstNodeKind::LogicalAnd;
        UninitializedState r{}, s{};

        uninitialized_expression(w, x->a, st, false);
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
        UninitializedState b4 = r;

        w->blk++, w->dep++;
        uninitialized_expression(w, x->b, &r, false);
        w->blk++, w->dep--, uninitialized_pending_drop(w);
        if (k < 0)
            uninitialized_pending_add(w, e, is_and ? 1 : 2, &b4, &r, &s,
                                      is_and);
        *st = s;
        uninitialized_join(st, &r);
        return;
    }
    case AstNodeKind::Comma:
        uninitialized_expression(w, x->a, st, true);
        uninitialized_expression(w, x->b, st, ignore);
        return;
    case AstNodeKind::Binary:
    case AstNodeKind::Complex:
    case AstNodeKind::Index:
        uninitialized_expression(w, x->a, st, false);
        uninitialized_expression(w, x->b, st, false);
        return;
    case AstNodeKind::Unary:
    case AstNodeKind::Dereference:
    case AstNodeKind::VaArg:
        uninitialized_expression(w, x->a, st, false);
        return;
    case AstNodeKind::Member:
        if (node_at(c, x->a)->op == AstNodeKind::Variable &&
            type_is_record(c, node_at(c, x->a)->ty) &&
            !type_is_complex(c, node_at(c, x->a)->ty))
            uninitialized_write(
                w, x->a,
                st); /* s.m of a struct variable: no use, and initialized from here on (clang) */
        else
            uninitialized_expression(w, x->a, st,
                                     false); /* (a _Complex part is a use) */
        return;
    case AstNodeKind::StatementExpression:
        uninitialized_statement(w, x->a, st);
        return;
    case AstNodeKind::CompoundLiteral:
        uninitialized_expression(w, x->a, st, false);
        return;
    case AstNodeKind::Initializer:
        if (x->aux == 1)
            for (uint32_t i = 0; i < x->c; i++)
                uninitialized_expression(w, c->lists[x->b + 3 * i + 2], st,
                                         false);
        else
            for (uint32_t i = 0; i < x->c; i++)
                uninitialized_expression(w, c->lists[x->b + i], st, false);
        return;
    default:
        return;
    }
}

static void uninitialized_goto(UninitializedWalk *w, uint32_t l,
                               const UninitializedState *st)
{

    if (!st->live || l < w->first || l - w->first >= w->nlab)
        return;
    UninitializedState *d = &w->lab[l - w->first];
    UninitializedState o = *d;
    uninitialized_join(d, st);
    if (w->seen[l - w->first] &&
        (d->live != o.live || d->u != o.u || d->i != o.i))
        w->changed =
            true; /* (a forward goto is joined when the label is reached) */
}

/* a loop: body (and cond, step) to a fixpoint without reports, then once more */
static void uninitialized_loop(UninitializedWalk *w, const Node *x,
                               UninitializedState *st)
{
    Context *c = w->c;
    UninitializedState in = *st, head = in,
                       out = {.u = 0, .i = 0, .live = false};
    bool rep = w->report;
    UninitializedState *sb = w->brk, *sc = w->cont;
    uint32_t cond = x->op == AstNodeKind::For ? x->b : x->a;
    uint32_t body = x->op == AstNodeKind::For ? c->lists[x->c + 1] : x->b;
    uint32_t step = x->op == AstNodeKind::For ? c->lists[x->c] : 0;
    int k = cond || x->op != AstNodeKind::For
                ? uninitialized_condition_constant(w, cond)
                : 1;

    uint32_t nord0 = w->nord, nself0 = w->nself;
    uint64_t done0 = w->done;

    /* the first pass reports; kept if it is already the fixpoint */
    for (int it = 0;; it++) {
        UninitializedState s = head, brk = {.u = 0, .i = 0, .live = false},
                           cont = {.u = 0, .i = 0, .live = false}, back{}, nh{};
        uint32_t b0 = w->blk;
        bool last = (w->report && it) || it >= 8;

        out = VCC_LITERAL(UninitializedState, 0, 0, false);
        w->brk = &brk, w->cont = &cont;
        if (x->op == AstNodeKind::Do) {
            uninitialized_statement(w, body, &s);
            uninitialized_join(&s, &cont);
            uninitialized_expression(w, cond, &s, false);
            back = s, back.live &= k != 0;
            out = s, out.live &= k != 1;
        } else {
            if (cond)
                uninitialized_expression(w, cond, &s, false);
            out = s, out.live &= k != 1;
            s.live &= k != 0;
            uninitialized_statement(w, body, &s);
            uninitialized_join(&s, &cont);
            if (step &&
                node_at(c, step)->op == AstNodeKind::StatementExpression)
                uninitialized_statement(w, node_at(c, step)->a, &s);
            else if (step)
                uninitialized_expression(w, step, &s, true);
            back = s;
        }
        w->lp_head = head, w->lp_cx = out, w->lp_brk = brk;
        uninitialized_join(&out, &brk);
        w->brk = sb, w->cont = sc;
        if (last)
            break;
        w->blk = b0;
        nh = in;
        uninitialized_join(&nh, &back);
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

static void uninitialized_statement(UninitializedWalk *w, uint32_t n,
                                    UninitializedState *st)
{
    Context *c = w->c;

    if (!n)
        return;
    const Node *x = node_at(c, n);
    if (x->op < AstNodeKind::Block) {
        uninitialized_expression(w, n, st, true);
        return;
    }
    switch (x->op) {
    case AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++)
            uninitialized_statement(w, c->lists[x->b + i], st);
        return;
    case AstNodeKind::Expression:
        uninitialized_expression(w, x->a, st, false); /* ("x;" is a use) */
        if (reach_is_noreturn(&w->fl, x->a))
            st->live = false;
        return;
    case AstNodeKind::Declaration: {
        int k = uninitialized_variable_index(w, x->a);

        if (!x->b) {
            if (k >= 0 && st->live)
                st->u |= 1ull << k, st->i &= ~(1ull << k);
            return;
        }
        {
            uint32_t b0 = x->b;

            while (node_at(c, b0)->op == AstNodeKind::Cast &&
                   node_at(c, b0)->cast_kind() == AstCastKind::Nop)
                b0 = node_at(c, b0)->a;
            if (node_at(c, b0)->op == AstNodeKind::Variable &&
                node_at(c, b0)->a == x->a && k < 0 &&
                uninitialized_is_tracked(c, c->syms[x->a].ty))
                k = uninitialized_variable_add(
                    w,
                    x->a); /* (tracked from here: a later read is the report) */
            if (k >= 0 && node_at(c, b0)->op == AstNodeKind::Variable &&
                node_at(c, b0)->a == x->a) {
                if (st->live)
                    st->u |= 1ull << k, st->i &= ~(1ull << k);
                w->selfv |= 1ull << k,
                    w->xsym[static_cast<size_t>(k)] = x->a,
                    w->xloc[static_cast<size_t>(k)] = node_at(c, b0)->loc,
                    w->xr[static_cast<size_t>(k)] = node_range_bare(c, b0);
                return;
            }
        }
        if (k >= 0)
            st->u &= ~(1ull << k), st->i |= 1ull << k;
        {
            uint32_t ss = w->self;
            bool sh = w->selfhit;

            w->self = uninitialized_is_tracked(c, c->syms[x->a].ty) ? x->a : 0,
            w->selfhit = false;
            uninitialized_expression(w, x->b, st, false);
            if (w->selfhit && w->report && st->live && w->nself < 16) {
                w->sself[w->nself] = x->a, w->sloc[w->nself] = w->selfloc;
                w->sr[w->nself++] = w->selfr;
            }
            w->self = ss, w->selfhit = sh;
        }
        return;
    }
    case AstNodeKind::Return:
        uninitialized_expression(w, x->a, st, false);
        st->live = false;
        return;
    case AstNodeKind::If: {
        int k = uninitialized_condition_constant(w, x->a);
        UninitializedState t{}, e{};

        uninitialized_expression(w, x->a, st, false);
        t = *st, e = *st;
        t.live &= k != 0, e.live &= k != 1;
        UninitializedState b4 = *st, tb = {.u = 0, .i = 0, .live = false},
                           eb = {.u = 0, .i = 0, .live = false}, *ob = w->brk,
                           *oc = w->cont;
        bool db =
            ob &&
            ob ==
                w->dobrk; /* a break out of a do-while(0) still reaches what follows it */

        w->blk++, w->dep++;
        if (db)
            w->brk = w->dobrk = &tb, w->cont = oc == ob ? &tb : oc;
        uninitialized_statement(w, x->b, &t);
        w->blk++;
        if (db)
            w->brk = w->dobrk = &eb, w->cont = oc == ob ? &eb : oc;
        uninitialized_statement(w, x->c, &e);
        w->blk++, w->dep--, uninitialized_pending_drop(w);
        if (db) {
            w->brk = w->dobrk = ob, w->cont = oc;
            uninitialized_join(ob, &tb), uninitialized_join(ob, &eb);
            /* an arm that leaves by break while the other falls through: decided after the do */
            if (b4.live && k < 0 &&
                !uninitialized_condition_has_logic(c, x->a) &&
                (tb.live != eb.live) &&
                (tb.live ? !t.live && e.live : !e.live && t.live)) {
                const UninitializedState *a = tb.live ? &tb : &eb;

                const UninitializedState *o =
                    tb.live ? &e : &t; /* the arm that falls through */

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
                        w->dcl[static_cast<size_t>(
                            v)][w->dcn[static_cast<size_t>(v)]] = n,
 w->dclf[static_cast<size_t>(v)][w->dcn[static_cast<size_t>(v)]] =
                            w->dcf[static_cast<size_t>(v)];
                    if (w->dcn[static_cast<size_t>(v)] < 255)
                        w->dcn[static_cast<size_t>(v)]++;
                }
            }
        }
        if (b4.live && (!t.live || !e.live))
            w->spend =
                0; /* (a path leaves: clang finds no branch that always reaches the use) */
        else if (b4.live && k < 0 &&
                 !uninitialized_condition_has_logic(c, x->a)) {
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
        uninitialized_join(st, &e);
        return;
    }
    case AstNodeKind::Do:
        if (uninitialized_condition_constant(w, x->a) ==
            0) { /* do-while(0): no back edge, a block whose breaks go to its end */
            UninitializedState brk = {.u = 0, .i = 0, .live = false},
                               *sb = w->brk, *sc = w->cont, *sd = w->dobrk;
            uint64_t sm = w->dcm;

            w->brk = w->cont = w->dobrk = &brk, w->dcm = 0;
            uninitialized_statement(w, x->b, st);
            w->brk = sb, w->cont = sc, w->dobrk = sd;
            /* clang: the if's edge to the break reaches the use uninitialized, the fall-through initialized */
            for (uint64_t m = w->dcm; st->live && m; m &= m - 1) {
                int v = std::countr_zero(m);
                bool binit = w->dcf[static_cast<size_t>(v)] & 2,
                     inel =
                         w->dcf[static_cast<size_t>(v)] &
                         1; /* the break arm initialized it; it is the else */
                uint64_t b = 1ull << v;

                if (w->dcn[static_cast<size_t>(v)] > 1 &&
                    w->dcn[static_cast<size_t>(v)] <= 8) {
                    /* clang: one warning per if whose break leaves it uninitialized (all of them) */
                    bool all = true;

                    for (uint32_t j = 0; j < w->dcn[static_cast<size_t>(v)];
                         j++)
                        all &= !(w->dclf[static_cast<size_t>(v)][j] & 2);
                    if (!all || !(st->i & b) || (st->u & b))
                        continue;
                    w->spend |= b,
                        w->sif[static_cast<size_t>(v)] =
                            w->dcl[static_cast<size_t>(v)][0],
                        w->sdep[static_cast<size_t>(v)] = w->dep,
                        w->skind[static_cast<size_t>(v)] = 7;
                    w->ndl[static_cast<size_t>(v)] =
                        w->dcn[static_cast<size_t>(v)];
                    for (uint32_t j = 0; j < w->dcn[static_cast<size_t>(v)];
                         j++)
                        w->dl[static_cast<size_t>(v)][j] =
                            w->dcl[static_cast<size_t>(v)][j],
                        w->dlf[static_cast<size_t>(v)][j] =
                            w->dclf[static_cast<size_t>(v)][j] & 1;
                    continue;
                }
                if (w->dcn[static_cast<size_t>(v)] != 1 ||
                    (binit ? !(st->u & b) || (st->i & b)
                           : !(st->i & b) || (st->u & b)))
                    continue;
                w->spend |= b,
                    w->sif[static_cast<size_t>(v)] =
                        w->dcif[static_cast<size_t>(v)],
                    w->sdep[static_cast<size_t>(v)] = w->dep,
                    w->skind[static_cast<size_t>(v)] = 0;
                if (binit) {
                    w->sfalse[static_cast<size_t>(v)] = !inel;
                } else {
                    w->sfalse[static_cast<size_t>(v)] = inel;
                } /* the edge that reaches the use uninitialized */
            }
            w->dcm =
                sm; /* (an outer do's candidates: a nested one's are its own) */
            uninitialized_join(st, &brk);
            uninitialized_expression(w, x->a, st, false);
            return;
        }
        [[fallthrough]];
    case AstNodeKind::While:
    case AstNodeKind::For:
        if (x->op == AstNodeKind::For)
            uninitialized_statement(w, x->a, st);
        w->blk++;
        w->spend = 0, w->dep++;
        uninitialized_loop(w, x, st);
        w->dep--, uninitialized_pending_drop(w);
        /* a loop that never loops back: its condition's false edge leaves it uninitialized (clang) */
        if (x->op != AstNodeKind::Do &&
            (x->op == AstNodeKind::While ? x->a : x->b) &&
            uninitialized_condition_constant(
                w, x->op == AstNodeKind::While ? x->a : x->b) < 0)
            uninitialized_pending_add(w, n, 6, &w->lp_head, &w->lp_brk,
                                      &w->lp_cx, false);
        w->blk++;
        return;
    case AstNodeKind::Switch: {
        UninitializedState *sb = w->brk, *si = w->swin,
                           brk = {.u = 0, .i = 0, .live = false}, in{};
        bool sk = w->sw_const, sh = w->sw_hit, def = false;
        I128 sv = w->sw_val;
        Value cv{};

        UninitializedState *ssb = w->swbrk;
        const std::array<uint32_t, 8> ssl = w->swlab;
        uint32_t snl = w->nswlab;
        uint32_t sarm = w->swarm;
        uint64_t ssm = w->swmask, scand = w->swcand;

        uninitialized_expression(w, x->a, st, false);
        in = *st;
        w->spend = 0;
        w->brk = &brk, w->swin = &in;
        w->swbrk = &brk, w->nswlab = 0, w->swarm = 0, w->swmask = 0,
        w->swcand = 0;
        w->sw_const = eval(c, x->a, &cv) && cv.kind == ValueKind::Integer;
        if (w->sw_const) {
            w->sw_val = cv.i;
        } else {
            w->sw_val = 0;
        }
        w->sw_hit = w->sw_const && reach_case_matches(&w->fl, x->b, w->sw_val);
        def = reach_has_default(&w->fl, x->b);
        if (w->sw_const) {
            def = (w->sw_hit || def);
        }
        st->live = false;
        w->dep++;
        uninitialized_statement(w, x->b, st);
        uninitialized_switch_arm(w, st);
        w->dep--, uninitialized_pending_drop(w);
        w->blk++;
        uninitialized_join(st, &brk);
        if (!def)
            uninitialized_join(st, &in);
        /* an arm that left a variable uninitialized, which is maybe-initialized after the switch */
        if (in.live && st->live && !w->sw_const)
            for (uint64_t m = w->swcand & (in.u & ~in.i) & st->u & st->i; m;
                 m &= m - 1) {
                int v = std::countr_zero(m);
                w->spend |= 1ull << v, w->sif[static_cast<size_t>(v)] = n,
                                       w->sdep[static_cast<size_t>(v)] = w->dep,
                                       w->skind[static_cast<size_t>(v)] = 4;
            }
        w->swbrk = ssb, w->nswlab = snl, w->swarm = sarm, w->swmask = ssm,
        w->swcand = scand;
        w->swlab = ssl;
        w->brk = sb, w->swin = si, w->sw_const = sk, w->sw_hit = sh,
        w->sw_val = sv;
        return;
    }
    case AstNodeKind::Case:
    case AstNodeKind::Default:
        if (w->swbrk ==
            w->brk) { /* (a label of the switch being walked, not inside a loop of it) */
            /* a fallthrough into it continues the arm (case A: case B: ...: A's edge is named) */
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

            if (w->sw_const && x->op == AstNodeKind::Case)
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
                        w->swc[static_cast<size_t>(v)][0] = n,
                        w->swa[static_cast<size_t>(v)][0] = 0,
                        w->nswc[static_cast<size_t>(v)] = 1;
                    }
                uninitialized_join(st, w->swin);
            }
        }
        w->blk++;
        uninitialized_statement(w, x->c, st);
        return;
    case AstNodeKind::Label:
        if (x->a >= w->first && x->a - w->first < w->nlab) {
            uninitialized_join(st, &w->lab[x->a - w->first]);
            w->seen[x->a - w->first] = 1;
        }
        w->spend = 0;
        w->blk++;
        uninitialized_statement(w, x->c, st);
        return;
    case AstNodeKind::Goto:
        uninitialized_goto(w, x->a, st);
        st->live = false;
        return;
    case AstNodeKind::GotoIndirect:
        uninitialized_expression(w, x->a, st, false);
        for (uint32_t l = w->first; l < w->first + w->nlab; l++)
            if (c->labels[l].addr_taken)
                uninitialized_goto(w, l, st);
        st->live = false;
        return;
    case AstNodeKind::Break:
        if (w->brk && w->brk == w->swbrk)
            uninitialized_switch_arm(w, st);
        if (w->brk)
            uninitialized_join(w->brk, st);
        st->live = false;
        return;
    case AstNodeKind::Continue:
        if (w->cont)
            uninitialized_join(w->cont, st);
        st->live = false;
        return;
    case AstNodeKind::Asm: {
        const AstAsmStatement *a = &c->asms[x->a];

        for (uint32_t i = a->nout; i < a->nout + a->nin; i++)
            uninitialized_expression(w, a->ops[i].expr, st, false);
        for (const auto &operand : common::vspan(a->ops, a->nout)) {
            uint32_t e = operand.expr;
            const char *cs =
                operand.constraint ? c->strs[operand.constraint - 1].s : "";

            (void)cs; /* (clang: a "+" operand is not a use, -Wuninitialized) */
            if (node_at(c, e)->op == AstNodeKind::Variable) {
                uninitialized_write(w, e, st);
            } else
                uninitialized_lvalue(w, e, st);
        }
        for (auto entry : a->labels_range())
            uninitialized_goto(w, entry, st);
        return;
    }
    default:
        return;
    }
}

/* the end of a then/else statement as clang's getEndLoc: an expression statement ends with its expression */
static uint32_t uninitialized_statement_end(Context *c, uint32_t n)
{
    if (node_at(c, n)->op == AstNodeKind::Expression && node_at(c, n)->a)
        return node_range_bare(c, node_at(c, n)->a).e;
    return pp::token_end_find(c->p, c->span[n].e);
}

static bool uninitialized_sometimes_report(Context *c, UninitializedWalk *w,
                                           uint32_t k)
{
    static const auto g =
        std::to_array<const char *const>({"uninitialized", "all", "most"});
    const Sym *y = &c->syms[w->var[k]];
    const Node *x = node_at(c, w->sif[k]);
    diag::Span cr = node_range_bare(c, x->a);
    std::array<diag::Span, 2> r;
    int nr = 1;
    bool f = w->sfalse[k];
    diag::Info d = {
        .what = "note", .loc = w->uloc[k], .r = common::vspan(&w->ur[k], 1)};

    static const auto op =
        std::to_array<const char *const>({"if", "&&", "||", "?:"});
    int kd = w->skind[k];

    if (kd == 7) { /* each if, the later first (clang's CFG order) */
        bool any = false;

        w->skind[k] = 0;
        for (uint32_t j = w->ndl[k]; j-- > 0;) {
            w->sif[k] = w->dl[k][j], w->sfalse[k] = w->dlf[k][j];
            any |= uninitialized_sometimes_report(c, w, k);
        }
        w->skind[k] = 7;
        return any;
    }

    if (kd == 1 || kd == 2 || kd == 3) {
        cr = node_range_bare(c, x->a);
        if (!report_warning(
                c, "sometimes-uninitialized", true, g, cr.b,
                common::vspan(&cr, 1), {},
                "variable '%.*s' is used uninitialized whenever '%s' condition "
                "is %s",
                identifier_length(y->name), identifier_string(y->name),
                op[static_cast<size_t>(kd)], f ? "false" : "true"))
            return false;
        diag::report_extended(pp::diagnostics(c->p), &d,
                              "uninitialized use occurs here");
        if (kd != 3)
            r[0] = VCC_LITERAL(diag::Span, cr.b, node_range_bare(c, x->b).b);
        else if (f)
            r[0] = VCC_LITERAL(diag::Span, cr.b, node_range_bare(c, x->b).b),
            r[1] = VCC_LITERAL(diag::Span, node_range_bare(c, x->b).e,
                               node_range_bare(c, x->c).e),
            nr = 2;
        else
            r[0] = VCC_LITERAL(diag::Span, cr.b, node_range_bare(c, x->c).b);
        d = {.what = "note", .loc = r[0].b, .r = common::vspan(r.data(), nr)};
        diag::report_extended(pp::diagnostics(c->p), &d,
                              "remove the '%s' if its condition is always %s",
                              op[static_cast<size_t>(kd)],
                              f ? "true" : "false");
        return true;
    }
    if (kd == 6) {
        cr = node_range_bare(c, x->op == AstNodeKind::While ? x->a : x->b);
        if (!report_warning(c, "sometimes-uninitialized", true, g, cr.b,
                            common::vspan(&cr, 1), {},
                            "variable '%.*s' is used uninitialized whenever "
                            "'%s' loop exits because its condition is false",
                            identifier_length(y->name),
                            identifier_string(y->name),
                            x->op == AstNodeKind::While ? "while" : "for"))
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

            d = {.what = "note",
                 .loc = cr.b,
                 .r = common::vspan(&cr, 1),
                 .fx = common::vspan(&fx, x->op == AstNodeKind::While)};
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
            diag::Span kr = uninitialized_case_range(c, ln);

            if (!report_warning(
                    c, "sometimes-uninitialized", true, g, kr.b,
                    common::vspan(&kr, 1), {},
                    "variable '%.*s' is used uninitialized whenever switch %s "
                    "is taken",
                    identifier_length(y->name), identifier_string(y->name),
                    node_at(c, ln)->op == AstNodeKind::Case ? "case"
                                                            : "default"))
                continue;
            d = {.what = "note",
                 .loc = w->uloc[k],
                 .r = common::vspan(&w->ur[k], 1)};
            diag::report_extended(pp::diagnostics(c->p), &d,
                                  "uninitialized use occurs here");
            any = true;
        }
        return any;
    }
    if (!report_warning(c, "sometimes-uninitialized", true, g, cr.b,
                        common::vspan(&cr, 1), {},
                        "variable '%.*s' is used uninitialized whenever "
                        "'if' condition is %s",
                        identifier_length(y->name), identifier_string(y->name),
                        f ? "false" : "true"))
        return false;
    diag::report_extended(pp::diagnostics(c->p), &d,
                          "uninitialized use occurs here");
    if (f) {
        r[0] = VCC_LITERAL(diag::Span, c->span[w->sif[k]].b, c->span[x->b].b);
        if (x->c) /* (after an expression statement: its ';') */
            r[1] = VCC_LITERAL(diag::Span,
                               node_at(c, x->b)->op == AstNodeKind::Expression
                                   ? c->span[x->b].e
                                   : uninitialized_statement_end(c, x->b),
                               uninitialized_statement_end(c, x->c)),
            nr = 2;
    } else
        r[0] = VCC_LITERAL(diag::Span, c->span[w->sif[k]].b,
                           x->c ? c->span[x->c].b
                           : node_at(c, x->b)->op == AstNodeKind::Block
                               ? uninitialized_statement_end(c, x->b)
                               : c->span[x->b].e); /* (no else: the whole if) */
    d = {.what = "note", .loc = r[0].b, .r = common::vspan(r.data(), nr)};
    diag::report_extended(pp::diagnostics(c->p), &d,
                          "remove the 'if' if its condition is always %s",
                          f ? "true" : "false");
    return true;
}

static const char *uninitialized_zero_initializer_text(Context *c,
                                                       AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, canon(c, t));

    if (k == AstTypeKind::Enum ||
        ((k == AstTypeKind::Struct || k == AstTypeKind::Union) &&
         !type_is_complex(c, t)))
        return {};
    if (k >= AstTypeKind::Bfloat16 && k <= AstTypeKind::Float128)
        return " = 0.0";
    if (k == AstTypeKind::Bool &&
        pp::macro_id_is_defined(c->p, port::intern_cstr("false")))
        return " = false";
    if (k == AstTypeKind::Pointer &&
        pp::macro_id_is_defined(c->p, port::intern_cstr("NULL")))
        return " = NULL";
    if (k == AstTypeKind::Char || k == AstTypeKind::SignedChar ||
        k == AstTypeKind::UnsignedChar)
        return " = '\\0'";
    return " = 0";
}

void uninitialized_check(Context *c, uint32_t body, uint32_t first_label)
{
    UninitializedState st = {.u = 0, .i = 0, .live = true};
    LocalArray<UninitializedState, 16> labels;
    LocalArray<uint8_t, 64> seen;
    uint32_t nl = c->nlabel - first_label;

    static const auto gs =
        std::to_array<const char *const>({"uninitialized", "all", "most"});

    if (!diag::warning_state(pp::diagnostics(c->p), "uninitialized", false,
                             warning_group_all) &&
        !diag::warning_state(pp::diagnostics(c->p), "sometimes-uninitialized",
                             false, gs) &&
        !diag::pragma_active(pp::diagnostics(
            c->p))) /* (a pragma may turn them on here: each warning asks at its location) */
        return; /* (-Wsometimes-uninitialized alone runs it too) */
    if (!c->nuv && !(c->uv_any & 2))
        return;
    /* made only here: it is 10 KB to clear */
    UninitializedWalk ww, *w = &ww;
    w->c = c, w->fl.c = c;
    labels.resize(nl);
    seen.resize(nl);
    w->lab = labels.data(), w->first = first_label, w->nlab = nl;
    w->seen = seen.data();
    for (auto entry : common::vspan(c->uv.data(), c->nuv))
        uninitialized_variable_add(w, entry);
    if (!w->nv && !(c->uv_any & 2))
        return;
    for (int it = 0; it < 16; it++) {
        w->changed = false;
        w->report = true, w->nord = w->nself = 0, w->done = 0, w->blk = 0,
        w->spend = 0;
        for (auto &mark : seen) /* (none without labels) */
            mark = 0;
        st = VCC_LITERAL(UninitializedState, 0, 0, true);
        uninitialized_statement(w, body, &st);
        if (!w->changed)
            break;
    }
    for (uint32_t j = 0; j < w->nself; j++) {
        const Sym *y = &c->syms[w->sself[j]];
        std::array<diag::Span, 2> r = {
            {{.b = y->loc, .e = pp::token_end_find(c->p, y->loc)}, w->sr[j]}};

        report_warning(c, "uninitialized", false, warning_group_all, w->sloc[j],
                       r, {},
                       "variable '%.*s' is uninitialized when used within "
                       "its own initialization",
                       identifier_length(y->name), identifier_string(y->name));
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
        const Sym *y = &c->syms[w->var[k]];
        const char *z = uninitialized_zero_initializer_text(c, y->ty);

        if (w->kind[k] == 1 && (w->selfv >> k & 1) && w->xsym[k] == w->var[k]) {
            std::array<diag::Span, 2> r = {
                {{.b = y->loc, .e = pp::token_end_find(c->p, y->loc)},
                 w->xr[k]}};

            report_warning(
                c, "uninitialized", false, warning_group_all, w->xloc[k], r, {},
                "variable '%.*s' is uninitialized when used "
                "within its own initialization",
                identifier_length(y->name), identifier_string(y->name));
            continue;
        }
        if (w->kind[k] == 2) {
            if (!uninitialized_sometimes_report(c, w, k))
                continue;
        } else if (!report_warning(
                       c, "uninitialized", false, warning_group_all, w->uloc[k],
                       common::vspan(&w->ur[k], 1), {},
                       "variable '%.*s' is uninitialized when used here",
                       identifier_length(y->name), identifier_string(y->name)))
            continue;
        if (z) {
            /* the declarator's end: the name, or ')' of a function pointer (not an asm label or attributes) */
            bool fp =
                type_kind(c, canon(c, y->ty)) == AstTypeKind::Pointer &&
                type_kind(c, canon(c, type_at(c, canon(c, y->ty))->base)) ==
                    AstTypeKind::Function;
            uint32_t e = pp::token_end_find(
                c->p,
                fp && y->ple && !y->asmname && !y->attrs ? y->ple : y->loc);
            diag::Fixit fx = {.b = e, .e = e, .s = z, .app = 0};
            diag::Info d = {
                .what = "note", .loc = e, .fx = common::vspan(&fx, 1)};

            diag::report_extended(
                pp::diagnostics(c->p), &d,
                "initialize the variable '%.*s' to silence this warning",
                identifier_length(y->name), identifier_string(y->name));
        } else
            report_note(c, y->plb ? y->plb : y->loc,
                        "variable '%.*s' is declared here",
                        identifier_length(y->name), identifier_string(y->name));
    }
}

} // namespace cc

} // extern "C++"
