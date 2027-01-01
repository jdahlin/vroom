/*
 * VIR register allocation (SPEC-vir.md 15.5-15.9): sweep 5 (backward:
 * liveness, next-use stack, live-in pool, lend, xcall, hints) and sweep 6
 * (forward: greedy assignment, farthest-next-use eviction, edge moves).
 * Inline assembly (15.10): the target fixes every register operand and result
 * (arm64: the builder chose them).
 *
 * Preconditions besides canonical form (checked; vir_alloc fails otherwise):
 * block 0's `param`s come first, and the `proj`s of a call follow it
 * directly, since both read registers that the ABI fills before anything
 * else may run.
 * *
 * This file is the driver.  The parts are in register-allocation/: state.h has what they share.
 */
#include "common/scoped-cleanup.h"
#include "register-allocation/state.h"
#include "vir/block-frequency.h"

namespace vir
{

/* an invoke's `proj`s are the first instructions of its normal successor,
   which only it reaches: that block need not be laid out next */
const AllocKept *alloc_kept_find(const AllocOut *out, uint32_t i)
{
    const AllocKept *end = out->kept + out->kept_count;
    const AllocKept *kept = std::lower_bound(
        static_cast<const AllocKept *>(out->kept), end, i,
        [](const AllocKept &k, uint32_t call) { return k.call < call; });

    return kept != end && kept->call == i ? kept : nullptr;
}

static bool alloc_invoke_proj_first(const vir::Function *f, uint32_t i)
{
    uint32_t c = f->insns[i].a;

    for (const vir::Block &k : common::vspan(f->blocks, f->block_count)) {
        if (i < k.first || i >= k.first + k.insn_count)
            continue;
        if (k.predecessor_count != 1)
            return false;
        const vir::Block &from = f->blocks[f->extra[k.predecessor_first]];
        if (from.first + from.insn_count - 1 != c)
            return false;
        for (uint32_t p = k.first + k.parameter_count; p < i; p++)
            if (f->insns[p].op != vir::Op::Proj || f->insns[p].a != c)
                return false;
        return true;
    }
    return false;
}

static bool alloc_preconditions_check(vir::Allocator *a)
{
    vir::Function *f = a->function;
    const vir::Block *k = &f->blocks[0];
    bool body = false;

    for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
        if (f->insns[i].op == vir::Op::Param && body)
            return vir::alloc_failure_set(
                a, "`param` at instruction %u after other instructions", i);
        if (f->insns[i].op != vir::Op::Param)
            body = true;
    }
    for (uint32_t i = f->constant_count; i < f->insn_count; i++)
        if (f->insns[i].op == vir::Op::Proj) {
            uint32_t c = f->insns[i].a, p = i - 1;

            while (p > c && f->insns[p].op == vir::Op::Proj &&
                   f->insns[p].a == c)
                p--;
            if (p != c && !(f->insns[c].op == vir::Op::Invoke &&
                            vir::alloc_invoke_proj_first(f, i)))
                return vir::alloc_failure_set(
                    a, "`proj` at instruction %u does not follow its call", i);
        }
    return true;
}

bool alloc(vir::Function *f, const vir::Loops *lp,
           const vir::TargetRegisters *rg, const vir::AllocOptions *opt,
           vir::AllocOut *out)
{
    vir::Allocator a_{}, *a = &a_;
    uint32_t nb = f->block_count, ns = 0;

    a->arrays = vir::alloc_thread_arrays();
    memset(out, 0, sizeof(*out));
    a->function = f;
    a->loops = lp;
    a->registers = rg;
    a->options = opt;
    a->out = out;
    a->pool_maximum = opt && opt->pool ? opt->pool : vir::MAX_INS;
    if (!nb || !vir::alloc_preconditions_check(a))
        return false;
    const common::AutoFree frequencies =
        static_cast<uint64_t *>(malloc((nb + lp->count) * sizeof(uint64_t)));
    if (!frequencies)
        return false;
    a->frequency = frequencies;
    a->loop_calls = a->frequency + nb;
    if (!vir::cfg_build(f) || !vir::dominators_build(f) ||
        !block_frequencies(f, a->frequency))
        return vir::alloc_failure_set(a, "bad control-flow graph");
    /* successors (CSR), loop end positions, blocks with no earlier predecessor */
    for (uint32_t b = 0; b < nb; b++) {
        vir::Insn t = f->insns[vir::alloc_block_last(f, b)];
        uint32_t *p = nullptr;
        bool early = false;

        ax.soff[b] = ns;
        vir::OperandIterator it = vir::operand_iterator(f, &t, true);
        while ((p = vir::operand_iterator_next(&it))) {
            ax.eidx[ns] = vir::BLOCK_NONE;
            ax.succ[ns++] = *p;
        }
        for (uint32_t j = 0; j < f->blocks[b].predecessor_count; j++)
            early |= f->extra[f->blocks[b].predecessor_first + j] < b;
        ax.bmark[b] = !early;
    }
    ax.soff[nb] = ns;
    a->successor_count = ns;
    /* apre[b]: blocks before b entered with every value in its slot */
    ax.apre[0] = 0;
    for (uint32_t b = 0; b < nb; b++)
        ax.apre[b + 1] = ax.apre[b] + (b && ax.bmark[b]);
    for (uint32_t l = 0; l < lp->count; l++) {
        ax.lendpos[l] = vir::alloc_block_last(f, lp->loops[l].end);
        ax.lhead[l] = f->blocks[lp->loops[l].head].first;
    }
    vir::alloc_loop_depths(a);
    /* per back-edge target t: the end of the innermost loop that contains each edge s -> t (s >= t);
	 * values live into t are live to there (15.5).  In reducible flow t is a loop header and this
	 * is its loop's end; in irreducible flow t can be any entry of a merged range */
    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];

        ax.tend[b] = ax.tendb[b] = 0;
        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t p = f->extra[k->predecessor_first + j], l = lp->inner[b];

            if (p < b)
                continue;
            while (l != vir::BLOCK_NONE && lp->loops[l].end < p)
                l = lp->loops[l].parent;
            if (l != vir::BLOCK_NONE && ax.lendpos[l] > ax.tend[b]) {
                ax.tend[b] = ax.lendpos[l];
                ax.tendb[b] = lp->loops[l].end;
                ax.tbeg[b] = lp->loops[l].head;
            }
        }
        ax.tendi[b] = ax.tend[b];
        ax.tendib[b] = ax.tendb[b];
    }
    /* tendi: per loop, its back edges to other blocks than its head, merged where they
	 * overlap; a value live into such a target t whose definition does not dominate the head
	 * is live to the end of t's group, not round the loop (15.5) */
    for (uint32_t l = 0; l < lp->count; l++) {
        uint32_t h = lp->loops[l].head, e = lp->loops[l].end,
                 gs = vir::BLOCK_NONE, ge = 0;

        for (uint32_t x = h + 1; x <= e + 1; x++) {
            uint32_t sm = 0;

            if (x <= e)
                for (uint32_t j = 0; j < f->blocks[x].predecessor_count; j++) {
                    uint32_t p = f->extra[f->blocks[x].predecessor_first + j];

                    if (p >= x && p > sm)
                        sm = p;
                }
            if (x <= e && !sm)
                continue;
            if (gs != vir::BLOCK_NONE && x <= ge && x <= e) {
                common::keep_max(ge, sm);
                continue;
            }
            /* a group [gs, ge] ends: its targets of this loop take ge */
            if (gs != vir::BLOCK_NONE)
                for (uint32_t t = gs; t <= ge; t++)
                    if (ax.tend[t] == ax.lendpos[l] && ax.tbeg[t] == h) {
                        ax.tendi[t] = vir::alloc_block_last(f, ge);
                        ax.tendib[t] = ge;
                    }
            gs = x;
            ge = sm;
        }
    }
    vir::alloc_value_blocks_build(a);
    alloc_webs_build(a);
    if (!vir::alloc_liveness_sweep(a)) {
        if (a->failed)
            return false;
        a->linear = true;
        out->statistics.linear = 1;
        alloc_webs_build(a);
        if (!vir::alloc_liveness_sweep(a))
            return false;
    }
    vir::alloc_webs_loops_trim(a);
    out->statistics.pool = a->pool_count;
    a->save_point = opt && opt->shrink && !a->linear
                        ? vir::alloc_save_point_find(a, opt)
                        : vir::BLOCK_NONE;
    if (a->failed)
        return false;
    if (opt && opt->saves_registers)
        alloc_saving_calls_choose(a, opt->saves_registers);
    const bool entry_needs_frame = a->save_point == 0;
    if (entry_needs_frame)
        a->save_point = vir::BLOCK_NONE;
    if (a->save_point != vir::BLOCK_NONE)
        for (uint32_t b = 0; b < nb; b++)
            ax.inp[b] = !vir::block_dominates(f, a->save_point, b);
    /* sweep 6 */
    for (uint32_t b = 0; b < nb; b++)
        ax.bmark[b] = 0;
    ax.nring[0] = ax.nring[1] = ax.nring[2] = ax.nring[3] = ax.cring[0] =
        ax.cring[1] = ax.cring[2] = ax.cring[3] = 0;
    ax.nring[4] = ax.cring[4] = 0;
    for (uint32_t i = 0; i < f->constant_count; i++)
        ax.reg[i] = vir::VirRegisterNone;
    for (uint32_t r = 0; r < 256; r++)
        ax.cfirst[r] = vir::BLOCK_NONE;
    memset(ax.slot, 0xff, static_cast<size_t>(f->insn_count) * 4);
    memset(ax.sdef, 0, f->insn_count);
    memset(ax.treg, vir::VirRegisterNone, f->insn_count);
    if (ax.mgen + static_cast<uint64_t>(nb) + 1 >= UINT32_MAX) {
        memset(ax.mark, 0,
               static_cast<size_t>(vir::MAX_INS) *
                   4); /* rare: the stamps wrapped */
        ax.mgen = 0;
    }
    a->move_base = ax.mgen + 1;
    ax.regval.fill(0);
    ax.fr[0] = a->register_mask[0] = rg->alloc[0];
    ax.fr[1] = a->register_mask[1] = rg->alloc[1];
    ax.mgen += nb + 1;
    /* the incoming registers of block 0's params are not free before their param */
    for (uint32_t i = f->blocks[0].first;
         i < f->blocks[0].first + f->blocks[0].insn_count &&
         f->insns[i].op == vir::Op::Param;
         i++) {

        vir::RegisterConstraint fx = vir::alloc_fixed_registers(a, i);
        if (fx.result != vir::VirRegisterNone &&
            !(ax.vfl[i] & vir::VirAllocFlagDead))
            a->parallel_avoid[vir::register_class_of(fx.result)] |=
                1ull << vir::register_number(fx.result);
    }
    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];
        uint64_t before[2] = {a->used_callee[0], a->used_callee[1]};

        a->current_loop = lp->inner[b];
        a->current_depth = ax.eff[b] & 0x7f;
        a->before_save_point = a->save_point != vir::BLOCK_NONE && ax.inp[b];
        ax.boff[b] = a->operand_register_count;
        ax.boff[nb + 1 + b] = a->edit_count;
        vir::alloc_block_enter(a, b);
        for (uint32_t i = k->first + k->parameter_count;
             i < k->first + k->insn_count; i++) {
            if (f->insns[i].op == vir::Op::Param) {

                vir::RegisterConstraint fx = vir::alloc_fixed_registers(a, i);
                if (fx.result != vir::VirRegisterNone)
                    a->parallel_avoid[vir::register_class_of(fx.result)] &=
                        ~(1ull << vir::register_number(fx.result));
            } else {
                a->parallel_avoid[0] = a->parallel_avoid[1] = 0;
            }
            if (!vir::alloc_insn_assign(a, b, i,
                                        i + 1 == k->first + k->insn_count))
                return false;
        }
        for (int c = 0; c < 2; c++) {
            uint64_t m = a->used_callee[static_cast<size_t>(c)] & ~before[c];

            while (m) {
                uint32_t r =
                    vir::register_make(c, vir::alloc_mask_lowest_bit(m));

                m &= m - 1;
                if (ax.cfirst[r] == vir::BLOCK_NONE)
                    ax.cfirst[r] = b;
            }
        }
        /* back edges from b */
        for (uint32_t s = ax.soff[b]; s < ax.soff[b + 1]; s++)
            if (ax.succ[s] <= b)
                alloc_edge_conform(a, b, s - ax.soff[b], ax.succ[s]);
    }
    ax.boff[nb] = a->operand_register_count;
    ax.boff[2 * nb + 1] = a->edit_count;
    if (!alloc_stores_hoist(a))
        return false;
    if (opt && opt->shrink_spills && !a->linear && !entry_needs_frame) {
        a->save_point = vir::alloc_save_point_spills(a, a->save_point);
        if (!a->save_point)
            a->save_point = vir::BLOCK_NONE;
    }
    alloc_edge_moves_hoist(a);
    vir::alloc_spill_slots_share(a);
    out->slot = ax.slot;
    out->spill_defined = ax.sdef;
    out->operand_registers = ax.opr;
    out->operand_register_count = a->operand_register_count;
    out->block_offsets = ax.boff;
    out->edit = ax.edit;
    out->edit_count = a->edit_count;
    out->edge = ax.edge;
    out->edge_count = a->edge_count;
    out->move = ax.move;
    out->move_count = a->move_count;
    out->edge_indices = ax.eidx;
    out->slot_offsets = ax.soff;
    out->slot_sizes = ax.ssz;
    out->spill_count = a->spill_count;
    out->callee[0] = a->used_callee[0];
    out->callee[1] = a->used_callee[1];
    out->callee_first = ax.cfirst.data();
    out->save_point = a->save_point;
    out->kept = ax.kept;
    out->statistics.slots = a->spill_count;
    out->statistics.callee = static_cast<uint32_t>(
        std::popcount(a->used_callee[0]) + std::popcount(a->used_callee[1]));
    return !a->failed; /* (conform can fail) */
}

} // namespace vir
