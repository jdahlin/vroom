/*
 * webs.cpp: a block parameter and the values that branches pass to it (SPEC-vir.md 15.8): one web, which shares a
 * spill slot and prefers one register while no two members are live at once.
 */
#include <algorithm>
#include <array>
#include <bit>
#include "common/keep-extremum.h"
#include "common/literal.h"
#include "common/scoped-cleanup.h"
#include "common/span.h"
#include "state.h"

namespace vir
{

VPRIV uint32_t alloc_web_root(const vir::Allocator *a, uint32_t v)
{
    uint32_t r = ax.wpar[v];

    if (r == VIR_ALLOC_NO_WEB)
        return VIR_ALLOC_NO_WEB;
    while (ax.wpar[r] != r)
        r = ax.wpar[r] = ax.wpar[ax.wpar[r]];
    return r;
}

static void alloc_web_single_set(
    vir::Allocator *a,
    uint32_t v) /* while joining: whead/wlst/wnext list a web's parameters */
{
    const vir::Function *f = a->function;
    uint32_t d = 0;

    if (ax.wpar[v] != VIR_ALLOC_NO_WEB)
        return;
    d = vir::alloc_value_block(f, v);
    ax.wpar[v] = v;
    ax.wnext[v] = VIR_ALLOC_NO_WEB;
    ax.wcnt[v] = d != VIR_BLOCK_NONE &&
                 v - f->blocks[d].first < f->blocks[d].parameter_count;
    ax.whead[v] = ax.wlst[v] = ax.wcnt[v] ? v : VIR_ALLOC_NO_WEB;
}

/* join x's and y's webs unless both hold a parameter of the same block (those are live
 * together at its top: one of them would leave the web anyway) */
static void alloc_web_union(vir::Allocator *a, uint32_t x, uint32_t y,
                            uint32_t *gen)
{
    const vir::Function *f = a->function;

    vir::alloc_web_single_set(a, x);
    vir::alloc_web_single_set(a, y);
    x = vir::alloc_web_root(a, x);
    y = vir::alloc_web_root(a, y);
    if (x == y)
        return;
    if (ax.wcnt[x] && ax.wcnt[y] && ax.wcnt[x] + ax.wcnt[y] <= 512) {
        ++*gen;
        for (uint32_t p = ax.whead[x]; p != VIR_ALLOC_NO_WEB; p = ax.wnext[p])
            ax.wlive[vir::alloc_value_block(f, p)] = *gen;
        for (uint32_t p = ax.whead[y]; p != VIR_ALLOC_NO_WEB; p = ax.wnext[p])
            if (ax.wlive[vir::alloc_value_block(f, p)] == *gen)
                return;
    }
    if (x > y) {
        uint32_t t = x;

        x = y;
        y = t;
    }
    ax.wpar[y] = x;
    if (ax.whead[y] != VIR_ALLOC_NO_WEB) {
        if (ax.whead[x] == VIR_ALLOC_NO_WEB)
            ax.whead[x] = ax.whead[y];
        else
            ax.wnext[ax.wlst[x]] = ax.whead[y];
        ax.wlst[x] = ax.wlst[y];
    }
    ax.wcnt[x] += ax.wcnt[y];
}

/* the webs of f: each `br` argument joins its parameter (constants do not) */
VPRIV void alloc_webs_build(vir::Allocator *a)
{
    vir::Function *f = a->function;
    uint32_t gen = 0;

    memset(ax.wpar, 0xff, static_cast<size_t>(f->insn_count) * 4);
    memset(ax.wout, 0, f->insn_count);
    memset(ax.wlive, 0, static_cast<size_t>(f->block_count) * 4);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Insn *t = &f->insns[vir::alloc_block_last(f, b)];

        if (t->op != vir::Op::Br)
            continue;
        for (uint32_t j = 0; j < f->blocks[t->a].parameter_count; j++) {
            uint32_t x = f->extra[t->c + j];

            if (!vir::alloc_value_is_constant(f, x))
                vir::alloc_web_union(a, x, f->blocks[t->a].first + j, &gen);
        }
    }
    for (uint32_t v = 0; v < f->insn_count; v++)
        if (ax.wpar[v] == v) {
            ax.wbad[v] = 0;
            ax.wslot[v] = VIR_BLOCK_NONE;
            ax.wreg[v] = vir::VirRegisterNone;
            ax.wlst[v] = 0;
            ax.whead[v] = VIR_ALLOC_NO_WEB;
            ax.wcnt[v] = 0;
        }
    for (uint32_t v = f->insn_count;
         v-- > 0;) { /* the members of each web, in order */
        uint32_t r = vir::alloc_web_root(a, v);

        if (r == VIR_ALLOC_NO_WEB)
            continue;
        ax.wnext[v] = ax.whead[r];
        ax.whead[r] = v;
        if (++ax.wcnt[r] > VIR_ALLOC_WEB_MAX)
            ax.wbad[r] = 1;
    }
    ax.wgen = 0;
}

/* v is live round a loop that contains instruction position pos */
VPRIV bool alloc_value_is_live_in_loop(const vir::Allocator *a, uint32_t v,
                                       uint32_t pos)
{
    for (uint32_t k = ax.rhead[v]; k != VIR_ALLOC_NO_WEB; k = ax.rnext[k])
        if (ax.rlo[k] <= pos && pos <= ax.rhi[k])
            return true;
    return false;
}

/* after sweep 5: a member z live round loops (its ranges, where livein and dmark take
 * it as live) interferes with a member defined there: z leaves, or, when z is a block
 * parameter (the web's meeting point), the members defined there leave */
VPRIV void alloc_webs_loops_trim(vir::Allocator *a)
{
    vir::Function *f = a->function;

    for (uint32_t z = 0; z < f->insn_count; z++) {
        uint32_t r = vir::alloc_web_root(a, z);

        if (r == VIR_ALLOC_NO_WEB || ax.wbad[r] || ax.wout[z] || !ax.lend[z])
            continue;
        for (uint32_t m = ax.whead[r]; m != VIR_ALLOC_NO_WEB; m = ax.wnext[m]) {
            if (m == z || ax.wout[m] ||
                !(a->linear ? m > z && m <= ax.lend[z]
                            : vir::alloc_value_is_live_in_loop(a, z, m)))
                continue;
            if (f->insns[z].op != vir::Op::Bparam) {
                ax.wout[z] = 1;
                break;
            }
            ax.wout[m] = 1;
        }
    }
    /* a web lives across calls (in a loop) when a member does: every member prefers a
	 * callee-saved register then, so the web keeps one register */
    for (uint32_t v = 0; v < f->insn_count; v++)
        if (ax.wpar[v] == v)
            ax.wlive[v] = 0;
    for (uint32_t v = 0; v < f->insn_count; v++) {
        uint32_t r = vir::alloc_web_is_valid(a, v);

        if (r != VIR_ALLOC_NO_WEB)
            ax.wlive[r] |= ax.vfl[v] & (vir::VirAllocFlagCrossesCall |
                                        vir::VirAllocFlagCrossesLoop);
    }
    for (uint32_t v = 0; v < f->insn_count; v++) {
        uint32_t r = vir::alloc_web_is_valid(a, v);

        if (r != VIR_ALLOC_NO_WEB && !(ax.vfl[v] & vir::VirAllocFlagDead))
            ax.vfl[v] |= static_cast<uint8_t>(ax.wlive[r]);
    }
}

} // namespace vir
