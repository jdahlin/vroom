/*
 * loop-entry.cpp: which values are in registers around a loop: at its header those that the loop does not read, or
 * seldom, leave them to what it changes.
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

/* The header b of loop l, entered from `best`: a value that is used in the loop and comes
 * in in its slot takes a register on the way in (the edges into b load it: once, in front
 * of the loop) when the loop leaves one free: beside the values in registers now, the
 * most its blocks that run often have live at once beyond those live here (often_live) and one
 * more, since that does not see a value that is live round the loop below its last use.  In a loop with a call
 * only a callee-saved register keeps it.  A value first read where the loop seldom comes stays in its
 * slot.  Soonest use first. */
void alloc_loop_values_preload(vir::Allocator *a, uint32_t b, uint32_t l,
                               uint32_t best)
{
    vir::Function *f = a->function;
    const vir::Block *k = &f->blocks[b];
    uint32_t le = ax.lendpos[l];
    std::array<uint32_t, 2> live = {0, 0};
    std::array<uint32_t, 16> cand;
    uint32_t nc = 0;

    for (uint32_t j = 0; j < k->parameter_count; j++)
        if (!(ax.vfl[k->first + j] & vir::VirAllocFlagDead))
            live[vir::alloc_value_class(f, k->first + j)]++;
    for (uint32_t j = 0; j < ax.lin_n[b]; j++) {
        uint32_t v = ax.pool[ax.lin_off[b] + j];

        if (vir::alloc_value_is_constant(f, v))
            continue;
        live[vir::alloc_value_class(f, v)]++;
        if (nc < 16 && !vir::alloc_value_is_in_register(a, v) &&
            ax.slot[v] != vir::BLOCK_NONE && ax.nu[v] && ax.nu[v] <= le &&
            vir::alloc_runs_often(a, ax.block_of[ax.nu[v]], l))
            cand[nc++] = v;
    }
    while (nc) {
        uint32_t x = 0, v = 0, c = 0, nr = 0, used = 0, extra = 0;
        uint64_t set = 0;
        int r = 0;
        bool st = true;

        for (uint32_t j = 1; j < nc; j++)
            if (ax.nu[cand[j]] < ax.nu[cand[x]])
                x = j;
        v = cand[x];
        cand[x] = cand[--nc];
        c = vir::alloc_value_class(f, v);
        set = a->registers->alloc[c] &
              (ax.lcall[l] ? a->registers->callee[c] : ~0ull);
        nr = static_cast<uint32_t>(std::popcount(set));
        used = static_cast<uint32_t>(std::popcount(set & ~ax.fr[c]));
        extra = ax.often_live[2 * l + c] -
                std::min(ax.often_live[2 * l + c], live[c]);
        if (used + extra + 1 >= nr ||
            (r = vir::alloc_register_choose(a, v, c, ~set)) <
                0) /* (one is left for a temporary) */
            continue;
        vir::alloc_register_set(a, v, static_cast<uint32_t>(r));
        /* in its slot on the way from `best`; another earlier predecessor may hold it unstored */
        for (uint32_t j = 0; j < k->predecessor_count && st; j++) {
            uint32_t p = f->extra[k->predecessor_first + j];

            if (p >= b || p == best)
                continue;
            for (uint32_t y = 0; y < ax.end_n[p]; y++)
                if (ax.pv[ax.end_off[p] + y] == v && !ax.ps[ax.end_off[p] + y])
                    st = false;
        }
        if (st)
            vir::alloc_value_stored_mark(a, v);
    }
}

/* at b, the header of loop l: a value that the loop reads and that is in a register each round
   needs for something else (a parameter of the function where it arrived) starts the loop in
   another one, so that it is moved once and not away and back each round; as long as the
   header's parameters have registers of that kind too.  A value that alone needs such a register
   (x86's count of all the shifts of a loop, in rcx) starts the loop in it, and is not copied there
   in front of each */
void alloc_loop_fixed_leave(vir::Allocator *a, uint32_t b, uint32_t l)
{
    const vir::Function *f = a->function;
    const vir::Block *k = &f->blocks[b];

    if (ax.lcall[l])
        return;
    for (uint32_t c = 0; c < 2; c++) {
        const uint64_t needed = ax.loop_fixed[2 * static_cast<size_t>(l) + c];
        uint32_t parameters = 0;

        for (uint32_t j = 0; j < k->parameter_count; j++)
            parameters += vir::alloc_value_class(f, k->first + j) == c;
        for (uint64_t m = needed & a->registers->alloc[c] & ~ax.fr[c]; m;
             m &= m - 1) {
            const uint32_t r =
                vir::register_make(c, vir::alloc_mask_lowest_bit(m));
            const uint32_t v = ax.regval[r];
            const uint64_t others = ax.fr[c] & a->registers->alloc[c] & ~needed;

            if (static_cast<uint32_t>(std::popcount(others)) <= parameters)
                break;
            if (!v || ax.reg[v] != r || vir::alloc_value_is_constant(f, v) ||
                alloc_loop_leaves_register(a, l, v, r) ||
                !vir::alloc_loop_uses(a, v, a->loops->loops[l].depth, true))
                continue;
            const int to = vir::alloc_register_choose(a, v, c, needed);
            if (to < 0)
                continue;
            vir::alloc_register_clear(a, r);
            vir::alloc_register_set(a, v, static_cast<uint32_t>(to));
        }
    }
    const LoopSoleOperand &sole = ax.loop_sole[l];
    const uint32_t v = sole.value, c = vir::register_class_of(sole.reg);
    if (!alloc_loop_leaves_register(a, l, v, sole.reg) || v >= k->first ||
        vir::alloc_value_is_constant(f, v))
        return;
    const uint32_t from = ax.reg[v];
    if (from >= 128 || from == sole.reg || ax.regval[from] != v ||
        !(ax.fr[c] & a->registers->alloc[c] &
          1ull << vir::register_number(sole.reg)))
        return;
    vir::alloc_register_clear(a, from);
    vir::alloc_register_set(a, v, sole.reg);
}

/* v is not read in loop l, or only where the loop's rounds do not all pass (a reload there
   serves) */
static bool alloc_loop_passes_by(const vir::Allocator *a, uint32_t v,
                                 uint32_t l)
{
    return ax.nu[v] == 0 || ax.nu[v] > ax.lendpos[l] ||
           !vir::alloc_loop_uses(a, v, a->loops->loops[l].depth, true);
}

/* registers left for a round's temporaries beyond the values its pressure counts */
constexpr uint32_t LOOP_SPARE = 2;

/* the registers of class c that loop l, entered at b, takes for its own values: the most live at
   once in it without those that only pass by, and at least those it reads that come in */
static uint32_t alloc_loop_needs(const vir::Allocator *a, uint32_t b,
                                 uint32_t l, uint32_t c)
{
    const vir::Function *f = a->function;
    const vir::Block *k = &f->blocks[b];
    uint32_t own = 0;
    uint32_t passing = 0;

    for (uint32_t j = 0; j < k->parameter_count; j++)
        own += vir::alloc_value_class(f, k->first + j) == c;
    for (uint32_t j = 0; j < ax.lin_n[b]; j++) {
        const uint32_t v = ax.pool[ax.lin_off[b] + j];
        if (vir::alloc_value_is_constant(f, v) ||
            vir::alloc_value_class(f, v) != c)
            continue;
        if (vir::alloc_loop_passes_by(a, v, l))
            passing++;
        else
            own++;
    }
    const uint32_t most = ax.maxp[2 * static_cast<size_t>(l) + c];
    if (most > passing)
        own = std::max(own, most - passing);
    return own + LOOP_SPARE;
}

/* at b, the header of loop l: a round needs more floating registers than there are.  What it only
   reads, and once, starts the loop in memory, where an instruction reads it (or a load, once a
   round), one for each register missing and one for the register that the others pass through.
   Else all registers hold such values and what the loop
   changes, its sum, goes through memory each round (Misc/flops-8's 13 coefficients) */
static void alloc_loop_read_once_leave(vir::Allocator *a, uint32_t l,
                                       uint32_t missing)
{
    constexpr uint32_t c = 1;
    const vir::Function *f = a->function;

    for (; missing; missing--) {
        uint32_t best = vir::VirRegisterNone;
        uint64_t rank = 0;
        for (uint64_t m = a->registers->alloc[c] & ~ax.fr[c]; m; m &= m - 1) {
            const uint32_t r =
                vir::register_make(c, vir::alloc_mask_lowest_bit(m));
            const uint32_t v = ax.regval[r];
            if (!v || vir::alloc_value_is_constant(f, v) ||
                vir::alloc_loop_uses(a, v, a->loops->loops[l].depth, false) !=
                    1)
                continue;
            /* (in its slot already: no store; else the one read last) */
            uint64_t next = ax.nu[v] + 1ull;
            if (vir::alloc_value_is_stored(a, v))
                next += 1ull << 32;
            if (next > rank) {
                rank = next;
                best = r;
            }
        }
        if (best == vir::VirRegisterNone)
            return;
        ax.vfl[ax.regval[best]] |= vir::VirAllocFlagReadOnce;
        alloc_register_evict(a, best, VIR_ALLOC_NO_POSITION);
    }
}

/* v, read just now, was left in memory for the loop: the register it came through is free again,
   as no other place in the round reads it */
bool alloc_value_goes_back(const vir::Allocator *a, uint32_t v)
{
    const uint32_t l = a->current_loop;

    return (ax.vfl[v] & vir::VirAllocFlagReadOnce) && l != vir::BLOCK_NONE &&
           (!ax.nu[v] || ax.nu[v] > ax.lendpos[l]) &&
           vir::alloc_value_is_stored(a, v);
}

/* at b, the header of loop l: values of class c that the loop does not read leave their
   registers, as many as the loop needs.  Those already in their slots go first (no store), then
   the one read last.  A register that each round needs for something else, or that a call in the
   loop takes, keeps none when the registers are nearly all taken. */
void alloc_loop_room_make(vir::Allocator *a, uint32_t b, uint32_t l, uint32_t c)
{
    const vir::Function *f = a->function;
    const uint64_t all = a->registers->alloc[c];
    const auto count = static_cast<uint32_t>(std::popcount(all));
    const uint32_t most = ax.maxp[2 * static_cast<size_t>(l) + c];
    const bool crowded =
        static_cast<uint32_t>(std::popcount(all & ~ax.fr[c])) + 2 >= count;
    uint64_t passing = 0;

    for (uint64_t m = all & ~ax.fr[c]; m; m &= m - 1) {
        const auto n = static_cast<uint32_t>(std::countr_zero(m));
        const uint32_t v = ax.regval[vir::register_make(c, n)];
        if (v && !vir::alloc_value_is_constant(f, v) &&
            vir::alloc_loop_passes_by(a, v, l))
            passing |= 1ull << n;
    }
    uint64_t stored = 0;
    uint64_t read = 0; /* in the loop, on some rounds */
    for (uint64_t m = passing; m; m &= m - 1) {
        const auto n = static_cast<uint32_t>(std::countr_zero(m));
        const uint32_t v = ax.regval[vir::register_make(c, n)];
        if (vir::alloc_value_is_stored(a, v))
            stored |= 1ull << n;
        if (ax.nu[v] && ax.nu[v] <= ax.lendpos[l])
            read |= 1ull << n;
    }
    uint32_t excess = 0;
    uint64_t gone = stored;
    if (crowded)
        gone = passing;
    if (a->linear || ax.lcall[l]) {
        if (most > count)
            excess = most - count;
    } else {
        const uint32_t needs = vir::alloc_loop_needs(a, b, l, c);
        if (c == 1 && needs > count + LOOP_SPARE)
            alloc_loop_read_once_leave(a, l, needs - count - LOOP_SPARE + 1);
        excess = static_cast<uint32_t>(std::popcount(passing));
        if (needs < count)
            excess -= std::min(excess, count - needs);
        gone &= ax.loop_fixed[2 * static_cast<size_t>(l) + c];
        if (!crowded && most <= count)
            passing &= ~read;
    }
    passing &= ~gone;
    excess -= std::min(excess, static_cast<uint32_t>(std::popcount(gone)));
    for (; gone; gone &= gone - 1)
        alloc_register_evict(
            a, vir::register_make(c, vir::alloc_mask_lowest_bit(gone)),
            VIR_ALLOC_NO_POSITION);
    for (; excess && passing; excess--) {
        uint32_t best = 0;
        uint64_t rank = 0;
        for (uint64_t m = passing; m; m &= m - 1) {
            const auto n = static_cast<uint32_t>(std::countr_zero(m));
            const uint32_t v = ax.regval[vir::register_make(c, n)];
            /* (never read again on this path, 0: the furthest) */
            uint64_t next = ax.nu[v];
            if (!next)
                next = UINT32_MAX;
            if (stored >> n & 1)
                next += 1ull << 32;
            if (next > rank) {
                rank = next;
                best = n;
            }
        }
        passing &= ~(1ull << best);
        alloc_register_evict(a, vir::register_make(c, best),
                             VIR_ALLOC_NO_POSITION);
    }
}

/* at b, the header of loop l, which calls: the loop's own values that live across a call want the
   registers that a call keeps, where each would else be stored and read again on every round.
   A value from before the loop that is read less often than that leaves one of them, and is read
   from its slot */
void alloc_loop_kept_leave(vir::Allocator *a, uint32_t b, uint32_t l,
                           uint32_t c)
{
    vir::Function *f = a->function;
    const vir::Block &header = f->blocks[b];
    const uint64_t kept = a->registers->alloc[c] & a->registers->callee[c];
    const uint64_t taken = kept & ~ax.fr[c];
    auto wanted = -std::popcount(kept & ax.fr[c]);

    for (uint32_t q = header.first; q < header.first + header.parameter_count;
         q++)
        wanted += vir::alloc_value_class(f, q) == c &&
                  !(ax.vfl[q] & vir::VirAllocFlagDead) &&
                  (ax.vfl[q] & vir::VirAllocFlagCrossesCall);
    if (wanted <= 0 || !taken)
        return;
    std::array<uint64_t, 64> reads{};
    uint64_t calls = 0;
    for (uint32_t x = b; x <= a->loops->loops[l].end; x++) {
        const vir::Block &block = f->blocks[x];
        for (uint32_t i = block.first + block.parameter_count;
             i < block.first + block.insn_count; i++) {
            vir::Insn &in = f->insns[i];
            if (vir::op_is_call(in.op))
                common::keep_max(calls, a->frequency[x]);
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while (const uint32_t *v = vir::operand_iterator_next(&it)) {
                const uint32_t r = ax.reg[*v];
                if (r < 128 && vir::register_class_of(r) == c &&
                    ax.regval[r] == *v)
                    reads[vir::register_number(r)] += a->frequency[x];
            }
        }
    }
    for (; wanted > 0; wanted--) {
        uint32_t best = 0;
        uint64_t least = 2 * std::min(calls, a->frequency[b]);
        for (uint64_t m = kept & ~ax.fr[c]; m; m &= m - 1) {
            const auto n = static_cast<uint32_t>(std::countr_zero(m));
            const uint32_t v = ax.regval[vir::register_make(c, n)];
            if (v && reads[n] < least) {
                least = reads[n];
                best = vir::register_make(c, n);
            }
        }
        if (!best)
            return;
        alloc_register_evict(a, best, VIR_ALLOC_NO_POSITION);
    }
}

/* at b, a loop's header with a call: what the call takes the register of before anything reads it
   enters the loop in its slot, not in a register that each back edge would load again (none of
   the registers a call keeps is free: Skia's edge walkers hold a dozen pointers) */
void alloc_loop_call_leave(vir::Allocator *a, uint32_t b, uint32_t c)
{
    const vir::Function *f = a->function;
    const vir::Block &k = f->blocks[b];
    const uint64_t all = a->registers->alloc[c], kept = a->registers->callee[c];
    uint32_t call = k.first + k.parameter_count;
    const uint32_t end = k.first + k.insn_count;

    while (call < end && !vir::op_is_call(f->insns[call].op))
        call++;
    if (call == end || (ax.fr[c] & all & kept))
        return;
    for (uint64_t m = all & ~ax.fr[c] & ~kept; m; m &= m - 1) {
        const uint32_t r = vir::register_make(c, vir::alloc_mask_lowest_bit(m));
        const uint32_t v = ax.regval[r];

        if (v && !vir::alloc_value_is_constant(f, v) &&
            (!ax.nu[v] || ax.nu[v] > call))
            alloc_register_evict(a, r, VIR_ALLOC_NO_POSITION);
    }
}

} // namespace vir
