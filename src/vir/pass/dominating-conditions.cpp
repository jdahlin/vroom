/*
 * dominating-conditions: an integer compare that the branches in front of it decide is that
 * constant, as LLVM's CorrelatedValuePropagation and InstCombine do for x == y && x != y,
 * x < y && y < x, !(x <= y || y < x), and var <= 0 || (unsigned)(var - 1) < UINT_MAX.
 *
 * A block X with one predecessor P that ends in brif on an icmp F knows F's truth (true on the
 * brif's true edge, false on the other) in X and in every block X dominates.  A compare I in a
 * block is decided by the facts on the idom chain from its block up:
 *
 *   - the same two operands (either order): F and I as sets of the relations less, equal,
 *     greater (the signed or the unsigned ones; eq and ne belong to both): F inside I is true,
 *     F disjoint from I is false;
 *   - ranges: each value has a signed and an unsigned interval from its definition (a
 *     constant, an extension, an addition or subtraction of a constant that does not wrap, an
 *     and with a mask) narrowed by the facts that compare that value with a constant; I is
 *     decided when the intervals of its operands decide it.
 *
 * The compare becomes an iconst in place and canon moves it.  The branches and blocks stay:
 * the simplifier, trivial-parameters and condition-merge (which folds a brif on a constant)
 * run after this row.
 */
#include <array>
#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t CorrelationMaxFacts = 24;
constexpr uint32_t CorrelationMaxChain = 256;
constexpr unsigned CorrelationMaxDepth = 6;

struct ValueRange {
    __int128 slo, shi, ulo, uhi;
};

struct CorrelationFact {
    uint32_t cmp; /* the icmp */
    bool truth;
};

struct CorrelationState {
    const vir::Function *f;
    std::array<CorrelationFact, CorrelationMaxFacts> facts;
    uint32_t fact_count;
};

__int128 wider(__int128 a, __int128 b)
{
    if (a > b)
        return a;
    return b;
}

__int128 narrower(__int128 a, __int128 b)
{
    if (a < b)
        return a;
    return b;
}

/* 1 when yes, 0 when no, -1 otherwise */
int verdict(bool yes, bool no)
{
    if (yes)
        return 1;
    if (no)
        return 0;
    return -1;
}

bool constant_value(const vir::Function *f, uint32_t v, __int128 *s,
                    __int128 *u)
{
    const vir::Insn *c = &f->insns[v];

    if (c->op != vir::Op::Iconst)
        return false;
    if (c->type == vir::Type::I32) {
        *s = static_cast<int32_t>(c->b);
        *u = static_cast<uint32_t>(c->b);
        return true;
    }
    if (c->type == vir::Type::I64) {
        uint64_t k = c->b | static_cast<uint64_t>(c->c) << 32;

        *s = static_cast<int64_t>(k);
        *u = k;
        return true;
    }
    return false;
}

int width_of(vir::Type t)
{
    if (t == vir::Type::I32)
        return 32;
    if (t == vir::Type::I64)
        return 64;
    return 0;
}

ValueRange range_full(int w)
{
    __int128 half = static_cast<__int128>(1) << (w - 1);

    return ValueRange{
        .slo = -half, .shi = half - 1, .ulo = 0, .uhi = (half << 1) - 1};
}

/* the two intervals tell each other what they can */
void range_normalize(ValueRange *r, int w)
{
    __int128 half = static_cast<__int128>(1) << (w - 1), mod = half << 1;

    if (r->slo >= 0) {
        r->ulo = wider(r->ulo, r->slo);
        r->uhi = narrower(r->uhi, r->shi);
    } else if (r->shi < 0) {
        __int128 lo = r->slo + mod, hi = r->shi + mod;

        r->ulo = wider(r->ulo, lo);
        r->uhi = narrower(r->uhi, hi);
    }
    if (r->uhi < half) {
        r->slo = wider(r->slo, r->ulo);
        r->shi = narrower(r->shi, r->uhi);
    } else if (r->ulo >= half) {
        __int128 lo = r->ulo - mod, hi = r->uhi - mod;

        r->slo = wider(r->slo, lo);
        r->shi = narrower(r->shi, hi);
    }
}

/* r's values plus k (no wrap: an interval that would wrap is left as it was, unknown) */
ValueRange range_add(ValueRange r, __int128 k, int w)
{
    ValueRange full = range_full(w);

    r.slo += k, r.shi += k, r.ulo += k, r.uhi += k;
    if (r.slo < full.slo || r.shi > full.shi) {
        r.slo = full.slo;
        r.shi = full.shi;
    }
    if (r.ulo < 0 || r.uhi > full.uhi) {
        r.ulo = full.ulo;
        r.uhi = full.uhi;
    }
    return r;
}

/* what the cc says about x in cc K, for a value that is true: narrows r */
void range_constrain(ValueRange *r, vir::IntCondition cc, __int128 s,
                     __int128 u)
{
    switch (cc) {
    case vir::IntCondition::Eq:
        r->ulo = wider(r->ulo, u);
        r->uhi = narrower(r->uhi, u);
        r->slo = wider(r->slo, s);
        r->shi = narrower(r->shi, s);
        break;
    case vir::IntCondition::Slt:
        r->shi = narrower(r->shi, s - 1);
        break;
    case vir::IntCondition::Sle:
        r->shi = narrower(r->shi, s);
        break;
    case vir::IntCondition::Sgt:
        r->slo = wider(r->slo, s + 1);
        break;
    case vir::IntCondition::Sge:
        r->slo = wider(r->slo, s);
        break;
    case vir::IntCondition::Ult:
        r->uhi = narrower(r->uhi, u - 1);
        break;
    case vir::IntCondition::Ule:
        r->uhi = narrower(r->uhi, u);
        break;
    case vir::IntCondition::Ugt:
        r->ulo = wider(r->ulo, u + 1);
        break;
    case vir::IntCondition::Uge:
        r->ulo = wider(r->ulo, u);
        break;
    case vir::IntCondition::Ne:
        break;
    }
}

vir::IntCondition condition_inverse(vir::IntCondition cc)
{
    static constexpr std::array<uint8_t, 10> inverse = {1, 0, 5, 4, 3,
                                                        2, 9, 8, 7, 6};

    return static_cast<vir::IntCondition>(inverse[static_cast<unsigned>(cc)]);
}

/* the relations (1 less, 2 equal, 4 greater) cc accepts; *domain is 0 for eq and ne, 1
   signed, 2 unsigned */
unsigned condition_relations(vir::IntCondition cc, int *domain)
{
    *domain = 0;
    switch (cc) {
    case vir::IntCondition::Eq:
        return 2;
    case vir::IntCondition::Ne:
        return 5;
    case vir::IntCondition::Slt:
        *domain = 1;
        return 1;
    case vir::IntCondition::Sle:
        *domain = 1;
        return 3;
    case vir::IntCondition::Sgt:
        *domain = 1;
        return 4;
    case vir::IntCondition::Sge:
        *domain = 1;
        return 6;
    case vir::IntCondition::Ult:
        *domain = 2;
        return 1;
    case vir::IntCondition::Ule:
        *domain = 2;
        return 3;
    case vir::IntCondition::Ugt:
        *domain = 2;
        return 4;
    case vir::IntCondition::Uge:
        *domain = 2;
        return 6;
    }
    return 7;
}

ValueRange range_of(const CorrelationState &S, uint32_t v, unsigned depth)
{
    const vir::Function *f = S.f;
    const vir::Insn *y = &f->insns[v];
    int w = width_of(y->type);
    ValueRange r = range_full(32);
    if (w)
        r = range_full(w);
    __int128 s, u;

    if (!w)
        return r;
    if (constant_value(f, v, &s, &u)) {
        r = ValueRange{.slo = s, .shi = s, .ulo = u, .uhi = u};
        return r;
    }
    if (depth < CorrelationMaxDepth) {
        if (y->op == vir::Op::Ext && width_of(f->insns[y->a].type)) {
            int n = 8 << (y->flags & 3);
            int sw = width_of(f->insns[y->a].type);
            ValueRange in = range_of(S, y->a, depth + 1);

            if (n > sw)
                n = sw;
            if (y->flags & vir::VirInsnFlagMs) {
                __int128 half = static_cast<__int128>(1) << (n - 1);

                if (in.slo >= -half && in.shi < half) {
                    r.slo = in.slo;
                    r.shi = in.shi;
                } else {
                    r.slo = -half;
                    r.shi = half - 1;
                }
            } else {
                __int128 top = (static_cast<__int128>(1) << n) - 1;

                if (in.uhi <= top) {
                    r.ulo = in.ulo;
                    r.uhi = in.uhi;
                } else {
                    r.uhi = top;
                }
            }
        } else if ((y->op == vir::Op::Add || y->op == vir::Op::Sub) &&
                   constant_value(f, y->b, &s, &u)) {
            if (y->op == vir::Op::Sub)
                s = -s;
            r = range_add(range_of(S, y->a, depth + 1), s, w);
        } else if (y->op == vir::Op::And) {
            if (constant_value(f, y->b, &s, &u) && u >= 0)
                r.uhi = u;
            else if (constant_value(f, y->a, &s, &u) && u >= 0)
                r.uhi = u;
        }
    }
    range_normalize(&r, w);
    for (uint32_t i = 0; i < S.fact_count; i++) {
        const vir::Insn *c = &f->insns[S.facts[i].cmp];

        if (c->op != vir::Op::Icmp || c->a != v ||
            !constant_value(f, c->b, &s, &u))
            continue;
        vir::IntCondition cc = vir::int_condition(c);

        if (!S.facts[i].truth)
            cc = condition_inverse(cc);
        range_constrain(&r, cc, s, u);
        range_normalize(&r, w);
    }
    return r;
}

/* the compare's value, 0 or 1, when the facts and ranges decide it; -1 otherwise */
int decide(const CorrelationState &S, const vir::Insn *y)
{
    const vir::Function *f = S.f;
    vir::IntCondition cc = vir::int_condition(y);
    int domain;
    unsigned want = condition_relations(cc, &domain);

    if (!width_of(f->insns[y->a].type) || y->a == y->b)
        return -1;
    for (uint32_t i = 0; i < S.fact_count; i++) {
        const vir::Insn *c = &f->insns[S.facts[i].cmp];
        bool swapped = c->a == y->b && c->b == y->a;
        int fd;

        if (c->op != vir::Op::Icmp)
            continue;
        if (!(swapped || (c->a == y->a && c->b == y->b)))
            continue;
        unsigned have = condition_relations(vir::int_condition(c), &fd);

        if (!S.facts[i].truth)
            have ^= 7;
        if (swapped)
            have = (have & 2) | (have & 1) << 2 | (have & 4) >> 2;
        if (fd && domain && fd != domain)
            continue;
        if ((have & ~want) == 0)
            return 1;
        if ((have & want) == 0)
            return 0;
    }
    ValueRange a = range_of(S, y->a, 0), b = range_of(S, y->b, 0);
    switch (cc) {
    case vir::IntCondition::Eq:
    case vir::IntCondition::Ne: {
        int answer = -1;

        if (a.uhi < b.ulo || a.ulo > b.uhi)
            answer = 0;
        else if (a.ulo == a.uhi && b.ulo == b.uhi && a.ulo == b.ulo)
            answer = 1;
        if (answer >= 0 && cc == vir::IntCondition::Ne)
            answer ^= 1;
        return answer;
    }
    case vir::IntCondition::Slt:
        return verdict(a.shi < b.slo, a.slo >= b.shi);
    case vir::IntCondition::Sle:
        return verdict(a.shi <= b.slo, a.slo > b.shi);
    case vir::IntCondition::Sgt:
        return verdict(a.slo > b.shi, a.shi <= b.slo);
    case vir::IntCondition::Sge:
        return verdict(a.slo >= b.shi, a.shi < b.slo);
    case vir::IntCondition::Ult:
        return verdict(a.uhi < b.ulo, a.ulo >= b.uhi);
    case vir::IntCondition::Ule:
        return verdict(a.uhi <= b.ulo, a.ulo > b.uhi);
    case vir::IntCondition::Ugt:
        return verdict(a.ulo > b.uhi, a.uhi <= b.ulo);
    case vir::IntCondition::Uge:
        return verdict(a.ulo >= b.uhi, a.uhi < b.ulo);
    }
    return -1;
}

uint32_t last_insn(const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &f->blocks[b];

    for (uint32_t i = k->first + k->insn_count; i > k->first; i--)
        if (!vir::opcode_is_constant(f->insns[i - 1].op))
            return i - 1;
    return 0;
}

/* the facts block x brings: its one predecessor's brif on an icmp, the edge taken */
void facts_of_block(const vir::Function *f, uint32_t x, CorrelationState *S)
{
    const vir::Block *k = &f->blocks[x];

    if (k->predecessor_count != 1 || S->fact_count >= CorrelationMaxFacts)
        return;
    uint32_t p = f->extra[k->predecessor_first], t = last_insn(f, p);
    const vir::Insn *br = &f->insns[t];

    if (!t || br->op != vir::Op::Brif || br->b == br->c ||
        f->insns[br->a].op != vir::Op::Icmp ||
        !width_of(f->insns[f->insns[br->a].a].type))
        return;
    S->facts[S->fact_count++] =
        CorrelationFact{.cmp = br->a, .truth = br->b == x};
}

} // namespace

bool dominating_conditions_run(vir::Function *f, vir::PassContext *ctx)
{
    CorrelationState S;
    uint64_t changes = 0;

    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    S.f = f;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *kb = &f->blocks[b];

        if (kb->immediate_dominator == VIR_BLOCK_NONE)
            continue;
        S.fact_count = 0;
        uint32_t x = b;

        for (uint32_t depth = 0; x != 0 && depth < CorrelationMaxChain;
             depth++) {
            facts_of_block(f, x, &S);
            x = f->blocks[x].immediate_dominator;
            if (x == VIR_BLOCK_NONE)
                break;
        }
        if (!S.fact_count)
            continue;
        for (uint32_t i = kb->first; i < kb->first + kb->insn_count; i++) {
            vir::Insn *y = &f->insns[i];

            if (y->op != vir::Op::Icmp)
                continue;
            int answer = decide(S, y);

            if (answer < 0)
                continue;
            *y = vir::Insn{.op = vir::Op::Iconst,
                           .type = y->type,
                           .flags = 0,
                           .a = 0,
                           .b = static_cast<uint32_t>(answer),
                           .c = 0};
            changes++;
        }
    }
    if (!changes)
        return false;
    ctx->changes += changes;
    vir::analyses_invalidate(f);
    return vir::canon(f);
}

} // namespace vir
