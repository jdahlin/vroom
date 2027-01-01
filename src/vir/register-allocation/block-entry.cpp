/*
 * block-entry.cpp: where each value is at the entry of a block: from the predecessor that runs most, from all of a
 * landing pad's, and, at a loop's header, by the rules of loop-entry.cpp.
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

void alloc_state_save(vir::Allocator *a, uint32_t *off, uint32_t *cnt,
                      uint32_t b)
{
    off[b] = a->pair_count;
    for (int c = 0; c < 2; c++) {
        uint64_t m = a->registers->alloc[static_cast<size_t>(c)] &
                     ~ax.fr[static_cast<size_t>(c)];

        while (m) {
            uint32_t r = vir::register_make(c, vir::alloc_mask_lowest_bit(m)),
                     v = ax.regval[r];

            m &= m - 1;
            if (v && ax.reg[v] == r) {
                ax.pv[a->pair_count] = v;
                ax.ps[a->pair_count] = vir::alloc_value_is_stored(a, v);
                ax.pr[a->pair_count++] = static_cast<uint8_t>(r);
            }
        }
    }
    cnt[b] = a->pair_count - off[b];
}

/* q, not read in b, is read near the top of each successor of b (two at most) before any call there (a
 * join's value the next test reads: in its slot it would be stored on each edge and loaded
 * at once) */
static bool alloc_value_is_read_next(vir::Allocator *a, uint32_t b, uint32_t q)
{
    auto *f = a->function;

    if (ax.soff[b + 1] - ax.soff[b] > 2)
        return false;
    for (uint32_t s = ax.soff[b]; s < ax.soff[b + 1]; s++) {
        const vir::Block *k = &f->blocks[ax.succ[s]];
        uint32_t end = k->first + (k->insn_count < k->parameter_count + 16u
                                       ? k->insn_count
                                       : k->parameter_count + 16u);
        bool hit = false;

        for (uint32_t i = k->first + k->parameter_count;
             i < end && !hit && !vir::op_is_call(f->insns[i].op); i++) {
            uint32_t *p = nullptr;

            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[i], false);
            while ((p = vir::operand_iterator_next(&it)))
                hit |= *p == q;
        }
        if (!hit)
            return false;
    }
    return ax.soff[b + 1] > ax.soff[b];
}

bool alloc_value_is_live_in(vir::Allocator *a, uint32_t v, uint32_t b)
{
    const vir::Function *f = a->function;
    uint32_t first = f->blocks[b].first;

    if (vir::alloc_value_is_constant(f, v)) {
        const vir::Block *k = &f->blocks[b];
        uint32_t l = a->loops->inner[b];

        if (!ax.nu[v])
            return false;
        if (k->predecessor_count == 1)
            return true;
        return l != vir::BLOCK_NONE && a->loops->loops[l].head == b &&
               ax.nu[v] <= ax.lendpos[l];
    }
    if (v >= first)
        return false;
    if (a->linear)
        return ax.endp[v] >= first;
    /* (live round a loop: in each of its blocks) */
    return ax.mark[v] == a->move_base + b ||
           vir::alloc_value_is_live_in_loop(a, v, first);
}

/* parameter j of b (class c), tentatively in h: the register in which most of the
 * predecessors placed already end with their argument, when at least two do and more
 * than have it in h (their edges then move nothing: a loop whose common path passes
 * its values on unchanged pays for the rare path's moves otherwise); -1 if none */
static int alloc_argument_register_vote(vir::Allocator *a, uint32_t b,
                                        uint32_t j, uint32_t c, uint32_t h)
{
    const vir::Function *f = a->function;
    const vir::Block *k = &f->blocks[b];
    std::array<uint8_t, 64> cnt = {0};
    int best = -1;

    if (k->predecessor_count < 3 || k->predecessor_count > 32)
        return -1;
    for (uint32_t i = 0; i < k->predecessor_count; i++) {
        uint32_t p = f->extra[k->predecessor_first + i], x = 0;
        const vir::Insn *t = nullptr;

        if (p >= b)
            continue;
        t = &f->insns[vir::alloc_block_last(f, p)];
        if (t->op != vir::Op::Br || t->a != b ||
            vir::alloc_value_is_constant(f, x = f->extra[t->c + j]))
            continue;
        for (uint32_t y = 0; y < ax.end_n[p]; y++)
            if (ax.pv[ax.end_off[p] + y] == x) {
                uint32_t r = ax.pr[ax.end_off[p] + y];

                if (r < 128 && vir::register_class_of(r) == c &&
                    ++cnt[vir::register_number(r)] >
                        (best < 0 ? 0 : cnt[static_cast<size_t>(best)]))
                    best = static_cast<int>(vir::register_number(r));
                break;
            }
    }
    if (best < 0 || cnt[static_cast<size_t>(best)] < 2 ||
        (h < 128 && vir::register_class_of(h) == c &&
         cnt[vir::register_number(h)] >= cnt[static_cast<size_t>(best)]))
        return -1;
    return static_cast<int>(vir::register_make(c, best));
}

/* A block parameter that is used late and lives across a call enters in the
 * web's slot unless a callee-saved register keeps it.  Whether it keeps one
 * depends on how many the target has:
 *  - few (x86-64: rbx, r12-r15): the register it already holds is kept
 *    whenever it is callee-saved, since a caller-saved one only delays the
 *    spill.  The PR's authors measured +1.3 to +2.0 % on SQLite speedtest1
 *    (x86-64 Linux, their numbers; not reproducible on this arm64 machine).
 *  - many (arm64: x19-x28, d8-d15): only when at least two other callee-saved
 *    registers of the class stay free, since the values used sooner need
 *    them.  Measured on arm64 (SQLite speedtest1 --size 100, instructions
 *    retired): the few-registers rule makes it 0.84 % slower.
 * The target says which it is through its register description. */
constexpr int MANY_CALLEE_SAVED = 8;
static bool alloc_late_parameter_keeps_callee_saved(const vir::Allocator *a,
                                                    uint32_t c, uint32_t r)
{
    uint64_t callee = a->registers->callee[c];

    if (!(callee >> vir::register_number(r) & 1))
        return false;
    if (std::popcount(callee & a->registers->alloc[c]) < MANY_CALLEE_SAVED)
        return true;
    return std::popcount(static_cast<uint64_t>(
               ax.fr[c] & callee & ~(1ull << vir::register_number(r)))) >= 2;
}

/*
 * A landing pad's edges come from invokes and can carry no moves.  A value stays in a
 * register into the pad only when every one of those invokes leaves it in that register;
 * any other is in its slot, stored at its definition.  With an invoke laid out behind the
 * pad, whose state is not known yet, that is every value.
 */
static void alloc_landing_pad_enter(vir::Allocator *a, uint32_t b)
{
    vir::Function *f = a->function;
    const vir::Block *k = &f->blocks[b];
    std::array<uint64_t, 2> keep = {~a->registers->alloc[0] | ~ax.fr[0],
                                    ~a->registers->alloc[1] | ~ax.fr[1]};

    for (uint32_t j = 0; j < k->predecessor_count; j++) {
        uint32_t p = f->extra[k->predecessor_first + j];
        std::array<uint64_t, 2> same = {0, 0};

        if (p < b)
            for (uint32_t x = ax.end_off[p]; x < ax.end_off[p] + ax.end_n[p];
                 x++)
                if (ax.regval[ax.pr[x]] == ax.pv[x])
                    same[vir::register_class_of(ax.pr[x])] |=
                        1ull << vir::register_number(ax.pr[x]);
        keep[0] &= same[0];
        keep[1] &= same[1];
    }
    for (int c = 0; c < 2; c++)
        for (uint64_t m = a->registers->alloc[static_cast<size_t>(c)] &
                          ~ax.fr[static_cast<size_t>(c)] &
                          ~keep[static_cast<size_t>(c)];
             m; m &= m - 1) {
            uint32_t r = vir::register_make(c, vir::alloc_mask_lowest_bit(m)),
                     v = ax.regval[r];

            vir::alloc_register_clear(a, r);
            if (!vir::alloc_value_is_constant(f, v)) {
                vir::alloc_spill_slot_assign(a, v);
                ax.sdef[v] = 1;
                vir::alloc_value_stored_mark(a, v);
            }
        }
}

/* The entry state of join b is that of one predecessor.  A value of it that the others have in its
   slot costs a reload on each of their edges: it enters b in its slot, when these run more often
   than the stores it then needs and its next use.  Whether one did */
static bool alloc_join_values_leave(vir::Allocator *a, uint32_t b)
{
    constexpr uint32_t near_blocks = 16;
    const vir::Function *f = a->function;
    const vir::Block &block = f->blocks[b];
    std::array<uint64_t, 128> held{}, unstored{};
    uint64_t total = 0;
    bool left = false;

    if (block.predecessor_count < 2)
        return false;
    for (uint32_t j = 0; j < block.predecessor_count; j++) {
        const uint32_t p = f->extra[block.predecessor_first + j];
        if (p >= b)
            return false;
        const uint64_t runs = std::min(a->frequency[p], a->frequency[b]);
        total += runs;
        for (uint32_t x = ax.end_off[p]; x < ax.end_off[p] + ax.end_n[p]; x++) {
            const uint32_t r = ax.reg[ax.pv[x]];
            if (r >= held.size() || ax.regval[r] != ax.pv[x])
                continue;
            held[r] += runs;
            if (!ax.ps[x])
                unstored[r] += runs;
        }
    }
    for (uint32_t c = 0; c < 2; c++)
        for (uint64_t m = a->registers->alloc[c] & ~ax.fr[c]; m; m &= m - 1) {
            const uint32_t r =
                vir::register_make(c, vir::alloc_mask_lowest_bit(m));
            const uint32_t v = ax.regval[r];
            if (!v || ax.reg[v] != r || vir::alloc_value_is_constant(f, v) ||
                held[r] >= total)
                continue;
            uint32_t at = b;
            while (at < f->block_count && at < b + near_blocks &&
                   ax.nu[v] > vir::alloc_block_last(f, at))
                at++;
            uint64_t use = a->frequency[b] / 2;
            if (at < f->block_count && at < b + near_blocks)
                use = std::min(a->frequency[b], a->frequency[at]);
            if (total - held[r] <= unstored[r] + use)
                continue;
            alloc_register_evict(a, r, VIR_ALLOC_NO_POSITION);
            vir::alloc_value_stored_mark(a, v);
            left = true;
        }
    return left;
}

/* br passes q to a parameter of a later block that is read there or behind it, before any call: a
   store and a load at once if q were in its slot */
static bool alloc_passed_on_and_read(vir::Allocator *a, const vir::Insn &br,
                                     uint32_t q)
{
    vir::Function *f = a->function;
    const vir::Block &to = f->blocks[br.a];

    for (uint32_t j = 0; j < to.parameter_count; j++) {
        const uint32_t parameter = to.first + j;
        if (f->extra[br.c + j] != q || parameter < q ||
            (ax.vfl[parameter] & vir::VirAllocFlagCallFirst))
            continue;
        const uint32_t next = ax.nu[parameter];
        if (next && next < vir::alloc_block_last(f, br.a))
            return true;
        if (vir::alloc_value_is_read_next(a, br.a, parameter))
            return true;
    }
    return false;
}

/* a call leaves register r as it is.  (A constant enters a loop that calls only in such a one: the
   way back would else make it again each round, for the header, and whoever reads it can as well: an interpreter's
   table of operations, made and moved in each of them) */
static bool alloc_register_is_callee_saved(const vir::Allocator *a, uint32_t r)
{
    return a->registers->callee[vir::register_class_of(r)] >>
               vir::register_number(r) &
           1;
}

void alloc_block_enter(vir::Allocator *a, uint32_t b)
{
    vir::Function *f = a->function;
    const vir::Block *k = &f->blocks[b];
    uint32_t best = vir::BLOCK_NONE, bs = 0, l = a->loops->inner[b];
    bool loop_header = l != vir::BLOCK_NONE && a->loops->loops[l].head == b;
    bool relocate = false;

    if (!++ax.bgen) { /* a new path state: nothing stored (the stamps wrapped: clear) */
        memset(ax.sst, 0, static_cast<size_t>(vir::MAX_INS) * 4);
        ax.bgen = 1;
    }
    for (int c = 0; c < 2;
         c++) /* the registers that can hold a value: allocatable or fixed */
        for (uint64_t m = a->register_mask[static_cast<size_t>(c)] &
                          ~ax.fr[static_cast<size_t>(c)];
             m; m &= m - 1)
            ax.regval[vir::register_make(c, vir::alloc_mask_lowest_bit(m))] = 0;
    ax.fr[0] = a->registers->alloc[0];
    ax.fr[1] = a->registers->alloc[1];
    if (!a->linear)
        for (uint32_t j = 0; j < ax.lin_n[b]; j++)
            ax.mark[ax.pool[ax.lin_off[b] + j]] = a->move_base + b;
    if (b) {
        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t p = f->extra[k->predecessor_first + j], s = 0;

            if (p >= b)
                continue;
            if (k->predecessor_count == 1) { /* nothing to choose */
                best = p;
                break;
            }
            for (uint32_t x = 0; x < ax.end_n[p]; x++)
                s += alloc_value_is_live_in(a, ax.pv[ax.end_off[p] + x], b);
            /* most live-in values in registers, then the deeper loop, not cold, the block before */
            s = s * 4 + (f->blocks[p].flags & vir::VirBlockFlagCold ? 0 : 2) +
                (p == b - 1);
            {
                uint32_t lp_ = a->loops->inner[p],
                         dp = lp_ == vir::BLOCK_NONE
                                  ? 0
                                  : a->loops->loops[lp_].depth;

                /* (the way out of a loop is taken once, however deep the loop: a rare loop's
                   end, all in slots, must not decide for the path beside it) */
                if (l == vir::BLOCK_NONE)
                    dp = 0;
                else
                    dp = std::min(dp, a->loops->loops[l].depth);
                s += dp * 1024 * 1024;
            }
            /* (the way that most of b's runs come by, before all: what another one has elsewhere is
               moved on that one's edge, seldom) */
            if (a->frequency[p] > a->frequency[b] / 2 &&
                ax.soff[p + 1] - ax.soff[p] == 1)
                s |= 1u << 31;
            if (best == vir::BLOCK_NONE || s > bs) {
                best = p;
                bs = s;
            }
        }
        if (best != vir::BLOCK_NONE) {
            for (uint32_t x = 0; x < ax.end_n[best]; x++) {
                uint32_t v = ax.pv[ax.end_off[best] + x];

                if (loop_header && ax.lcall[l] &&
                    vir::alloc_value_is_constant(f, v) &&
                    !alloc_register_is_callee_saved(
                        a, ax.pr[ax.end_off[best] + x]))
                    continue;
                if (alloc_value_is_live_in(a, v, b)) {
                    vir::alloc_register_set(a, v, ax.pr[ax.end_off[best] + x]);
                    if (ax.ps[ax.end_off[best] + x])
                        vir::alloc_value_stored_mark(a, v);
                }
            }
            /* stored on entry: on every earlier predecessor (one with it in a register
			 * and not in its slot clears it; a later one stores it on its edge) */
            for (uint32_t j = 0; j < k->predecessor_count; j++) {
                uint32_t p = f->extra[k->predecessor_first + j];

                if (p >= b || p == best)
                    continue;
                for (uint32_t x = 0; x < ax.end_n[p]; x++)
                    if (!ax.ps[ax.end_off[p] + x])
                        ax.sst[ax.pv[ax.end_off[p] + x]] = 0;
            }
        }
    }
    const bool left = best != vir::BLOCK_NONE && !loop_header &&
                      !(k->flags & vir::VirBlockFlagLpad) &&
                      alloc_join_values_leave(a, b);
    if (k->flags & vir::VirBlockFlagLpad)
        vir::alloc_landing_pad_enter(a, b);
    if (a->options && a->options->entry)
        a->options->entry(a->options->entry_context, b, best, 0,
                          vir::VirRegisterNone, false, "predecessor");
    if (loop_header)
        for (uint32_t c = 0; c < 2; c++)
            vir::alloc_loop_room_make(a, b, l, c);
    if (loop_header && !a->linear)
        for (uint32_t c = 0; c < 2; c++)
            alloc_loop_call_leave(a, b, c);
    if (loop_header && ax.lcall[l] && !a->linear)
        for (uint32_t c = 0; c < 2; c++)
            alloc_loop_kept_leave(a, b, l, c);
    if (loop_header)
        alloc_loop_fixed_leave(a, b, l);
    /* block parameters */
    for (uint32_t j = 0; j < k->parameter_count; j++) {
        uint32_t q = k->first + j, c = vir::alloc_value_class(f, q);
        /* a register each round needs for another value would only be left again */
        uint64_t needed = 0;
        if (loop_header && !(ax.hint[q] & VIR_ALLOC_HINT_REGISTER))
            needed = ax.loop_fixed[2 * static_cast<size_t>(l) + c];
        int r = -1;
        const char *decision = "dead-or-address";

        ax.slot[q] = vir::BLOCK_NONE;
        ax.reg[q] = vir::VirRegisterNone;
        ax.lastpos[q] = q;
        ax.dmark[q] =
            0; /* (not an earlier function's: it is read for any value in a register) */
        if (!(ax.vfl[q] & vir::VirAllocFlagDead)) {
            uint32_t h = ax.treg[q];

            /* an argument a predecessor already passes in a register that this parameter may
               hold: that register (an entry's value moved to a callee-saved register for the
               loop's calls stays where it is, not swapped into another one) */
            for (uint32_t pi = 0; pi < k->predecessor_count; pi++) {
                uint32_t pb = f->extra[k->predecessor_first + pi];
                uint32_t t = vir::block_terminator(f, pb);

                if (pb >= b || !t || f->insns[t].op != vir::Op::Br)
                    continue;
                uint32_t arg = f->extra[f->insns[t].c + j];

                if (arg >= q || ax.reg[arg] >= 128 ||
                    vir::register_class_of(ax.reg[arg]) != c)
                    continue;
                if (a->registers->callee[c] >>
                        vir::register_number(ax.reg[arg]) &
                    1) {
                    h = ax.reg[arg];
                    break;
                }
                /* (a value passed to two parameters named its register to one: a loop's, and
                   that of the way past the loop) */
                if (h == vir::VirRegisterNone)
                    h = ax.reg[arg];
            }
            int vr = vir::alloc_argument_register_vote(a, b, j, c, h);

            if (vr >= 0 &&
                (ax.fr[c] >> vir::register_number(static_cast<uint32_t>(vr)) &
                 1) &&
                !vir::alloc_hint_prefers_callee_saved(
                    a, q, c, ax.fr[c] & a->registers->alloc[c],
                    static_cast<uint32_t>(vr)))
                h = static_cast<uint32_t>(vr);
            if (needed)
                r = vir::alloc_register_choose(a, q, c, needed);
            if (r >= 0)
                h = static_cast<uint32_t>(r);
            else if (h < 128 && vir::register_class_of(h) == c &&
                     (ax.fr[c] >> vir::register_number(h) & 1) &&
                     vir::alloc_register_may_hold(a, h, q) &&
                     !vir::alloc_hint_prefers_callee_saved(
                         a, q, c, ax.fr[c] & a->registers->alloc[c], h))
                r = static_cast<int>(h);
            else
                r = vir::alloc_register_choose(a, q, c, 0);
            if (r < 0 && loop_header) {
                /* a loop's header parameter the loop reads takes the register of a value live
                   through the loop that it does not use (the pressure count above missed one) */
                uint64_t m = a->registers->alloc[c] & ~ax.fr[c];

                while (m && r < 0) {
                    uint32_t x = vir::register_make(
                                 c, vir::alloc_mask_lowest_bit(m)),
                             v = ax.regval[x];

                    m &= m - 1;
                    /* (not a parameter of this header assigned already) */
                    if (v && v < f->blocks[b].first &&
                        !vir::alloc_value_is_constant(f, v) &&
                        vir::alloc_register_may_hold(a, x, q) &&
                        (ax.nu[v] == 0 || ax.nu[v] > ax.lendpos[l] ||
                         !vir::alloc_loop_uses(a, v, a->loops->loops[l].depth,
                                               true))) {
                        alloc_register_evict(a, x, VIR_ALLOC_NO_POSITION);
                        r = static_cast<int>(x);
                    }
                }
            }
            if (r < 0) {
                decision = "pressure-slot";
            } else if (r == static_cast<int>(h)) {
                decision = "hint-register";
            } else {
                decision = "chosen-register";
            }
            /* a web's parameter that lives across a call and is not used soon (not in b nor
			 * at the top of each successor, or after a call, or only passed on by b's br)
			 * enters in the web's slot: the edges then move nothing for an argument already
			 * there */
            if (r >= 0 && vir::alloc_web_is_valid(a, q) != VIR_ALLOC_NO_WEB) {
                uint32_t u = ax.nu[q], e = vir::alloc_block_last(f, b);
                const vir::Insn *t = &f->insns[e];
                bool late =
                    (!u || u > e || (ax.vfl[q] & vir::VirAllocFlagCallFirst)) &&
                    !((!u || u > e) &&
                      !(ax.vfl[q] & vir::VirAllocFlagCallFirst) &&
                      vir::alloc_value_is_read_next(a, b, q));
                /* a loop header's parameter that the loop's body reads, in a loop without a
                   call: used on every trip, though not by the header (a loop-carried vector
                   whose first value crossed a call before the loop) */
                if (late && loop_header && u && u <= ax.lendpos[l] &&
                    !(ax.vfl[q] & vir::VirAllocFlagCallFirst) && !ax.lcall[l])
                    late = false;

                if (u == e && t->op == vir::Op::Br && t->a <= b) {
                    /* only passed on, to a parameter placed already (a loop's header): where
					 * that one is */
                    for (uint32_t x = 0; x < f->blocks[t->a].parameter_count;
                         x++)
                        if (f->extra[t->c + x] == q) {
                            uint8_t pr = ax.opr[ax.boff[t->a] + x];

                            if (pr == vir::VirRegisterNone) {
                                r = -1;
                                decision = "match-header-slot";
                            } else if (vir::register_class_of(pr) == c &&
                                       vir::alloc_register_may_hold(a, pr, q) &&
                                       (ax.fr[c] >> vir::register_number(pr) &
                                        1)) {
                                r = pr;
                                decision = "match-header-register";
                            }
                            break;
                        }
                } else if ((ax.vfl[q] & vir::VirAllocFlagCrossesCall) &&
                           (late || (u == e && t->op == vir::Op::Br &&
                                     !alloc_passed_on_and_read(a, *t, q))) &&
                           !(l != vir::BLOCK_NONE && !loop_header &&
                             !(ax.vfl[q] & vir::VirAllocFlagCallFirst) &&
                             r == static_cast<int>(h)) &&
                           !vir::alloc_late_parameter_keeps_callee_saved(
                               a, c, static_cast<uint32_t>(r))) {
                    r = -1;
                    decision = "late-call-web-slot";
                }
            }
        }
        ax.sdef[q] = 0;
        if (r >= 0) {
            vir::alloc_register_set(a, q, static_cast<uint32_t>(r));
            ax.treg[q] = static_cast<uint8_t>(r);
            if (loop_header)
                ax.loop_homes[2 * static_cast<size_t>(l) + c] |=
                    1ull << vir::register_number(static_cast<uint32_t>(r));
        } else if (!(ax.vfl[q] & vir::VirAllocFlagDead)) {
            vir::alloc_spill_slot_assign(a, q); /* the edges write the slot */
            vir::alloc_value_stored_mark(a, q);
        }
        if (ax.vfl[q] & vir::VirAllocFlagNeedsSlot) {
            vir::alloc_spill_slot_assign(a, q);
            ax.sdef[q] = 1; /* stored at the block's top */
            vir::alloc_value_stored_mark(a, q);
        }
        ax.opr[a->operand_register_count++] =
            r >= 0 ? static_cast<uint8_t>(r)
                   : static_cast<uint8_t>(vir::VirRegisterNone);
        if (a->options && a->options->entry)
            a->options->entry(a->options->entry_context, b, best, q,
                              r >= 0
                                  ? static_cast<uint8_t>(r)
                                  : static_cast<uint8_t>(vir::VirRegisterNone),
                              ax.sst[q] == ax.bgen, decision);
    }
    if (loop_header && best != vir::BLOCK_NONE && !a->linear &&
        !(k->flags & vir::VirBlockFlagLpad))
        vir::alloc_loop_values_preload(a, b, l, best);
    vir::alloc_state_save(a, ax.ent_off, ax.ent_n, b);
    if (a->options && a->options->entry)
        for (uint32_t j = 0; j < ax.ent_n[b]; j++) {
            uint32_t x = ax.ent_off[b] + j;
            a->options->entry(a->options->entry_context, b, best, ax.pv[x],
                              ax.pr[x], ax.ps[x], "entry-register");
        }
    relocate = b == a->save_point;
    /* forward edges into b */
    {
        uint32_t g = vir::alloc_stamp_next(a);

        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t p = f->extra[k->predecessor_first + j];

            if (p >= b ||
                ax.bmark[p] ==
                    g) /* bmark doubles as the "done" stamp after sweep 5 */
                continue;
            ax.bmark[p] = g;
            /* Live-ins keep best's locations. Only parameters, loop headers and values left
             * can change their placement before the entry snapshot above. */
            if (p == best && !k->parameter_count && !loop_header && !left)
                continue;
            for (uint32_t s = ax.soff[p]; s < ax.soff[p + 1]; s++)
                if (ax.succ[s] == b)
                    alloc_edge_conform(a, p, s - ax.soff[p], b);
        }
    }
    /* the save point: the values that came through the blocks in front of it in caller-saved
	 * registers and live across a call move to callee-saved ones here, behind the prologue
	 * (they would have been given them at their definitions) */
    if (relocate)
        for (int c = 0; c < 2; c++) {
            uint64_t m = a->registers->alloc[static_cast<size_t>(c)] &
                         ~ax.fr[static_cast<size_t>(c)] &
                         ~a->registers->callee[static_cast<size_t>(c)];

            while (m) {
                uint32_t r = vir::register_make(c,
                                                vir::alloc_mask_lowest_bit(m)),
                         v = ax.regval[r];
                uint64_t fc = ax.fr[static_cast<size_t>(c)] &
                              a->registers->alloc[static_cast<size_t>(c)] &
                              a->registers->callee[static_cast<size_t>(c)],
                         u = fc & a->used_callee[static_cast<size_t>(c)];
                uint32_t r2 = 0;

                m &= m - 1;
                if (!fc)
                    break;
                if (!v || ax.reg[v] != r ||
                    vir::alloc_value_is_constant(f, v) ||
                    !(ax.vfl[v] & vir::VirAllocFlagCrossesCall))
                    continue;
                r2 = vir::register_make(
                    c, vir::alloc_mask_pick(a, static_cast<uint32_t>(c),
                                            u ? u : fc));
                vir::alloc_edit_add(a, k->first + k->parameter_count,
                                    vir::VirEditMove, r2, r, v);
                vir::alloc_register_clear(a, r);
                vir::alloc_register_set(a, v, r2);
            }
        }
}

} // namespace vir
