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
 *
 * Memory: one set of reservations per thread (22.2), made on first use;
 * per-value arrays are written before they are read, except nu/lend/end/hint
 * which sweep 5 clears for the values of the function (22.3).
 */
#include <algorithm>
#include "common/scoped-cleanup.h"
#include "common/keep-extremum.h"
#include <array>
#include <bit>
#include "common/attributes.h"
#include "common/literal.h"
#include "vir-internal.h"
#include "vir/block-frequency.h"
#include "vir/register-allocation.h"
#include "common/span.h"

#define VIR_ALLOC_KILL 0x80000000u
#define VIR_ALLOC_HINT_REGISTER                                                \
    0x80000000u /* hint[v]: a register (low byte) instead of a value */
#define VIR_ALLOC_NO_POSITION 0xffffffffu
#define VIR_ALLOC_FAR ((uint64_t)1 << 40)

namespace vir
{

enum {
    VirAllocFlagCrossesCall = 1,
    VirAllocFlagCrossesLoop = 2,
    VirAllocFlagNeedsSlot = 4,
    VirAllocFlagDead = 8,
    VirAllocFlagCallFirst = 16,
    VirAllocFlagLiveAfterCall = 32,
    VirAllocFlagLiveAfterLoopCall = 64,
    VirAllocFlagReadOnce = 128
};
/* VirAllocFlagReadOnce: a loop reads it from memory, once a round (alloc_loop_read_once_leave) */
/* VIR_ALLOC_FLAG_LIVE_AFTER_CALL/VIR_ALLOC_FLAG_LIVE_AFTER_LOOP_CALL: live after a call (in a loop), from the live sets */ /* VIR_ALLOC_FLAG_CALL_FIRST: a block parameter whose block calls before its first use */
constexpr auto VIR_ALLOC_NO_WEB = 0xffffffffu;
#define VIR_ALLOC_WEB_MAX                                                      \
    4096 /* a web with more members is not shared (the loop check walks them) */

struct AllocParallelMove {
    uint32_t dst, src, value;
    uint8_t kind;
};

/* the first value that an instruction of a loop wants in a fixed register, 0: none does; shared:
   something else of the loop needs that register too */
struct LoopSoleOperand {
    uint32_t value;
    uint8_t reg;
    bool shared;
};

/* the thread's arrays; functions reach them through a->x (`ax`): a thread-local
 * access costs a call on Darwin */
static thread_local struct Actx {
    bool init;
    /* per value */
    uint64_t *
        uw; /* per value: its uses outside cold blocks by loop depth 0..3 (a byte each, saturating); in the upper four bytes those in blocks that run on every round of their loop */
    uint32_t *nu, *lend, *endp, *hint, *lastpos, *slot, *mark, *estamp, *dmark,
        *wi, *wd;
    uint8_t *reg, *vfl, *treg, *eloc, *sdef, *epst;
    uint32_t *sst,
        *tmk; /* sst: stored on the current path when == bgen; tmk: conform's mark */
    /* webs (15.8): a block parameter and its `br` arguments, by union-find; per root: valid,
	 * one spill slot, one preferred register, live members during sweep 5 */
    uint32_t *wpar, *wslot, *wlive, *wlst, *wnext, *whead, *wcnt;
    uint8_t *wbad, *wreg,
        *wout; /* wout: a member left out of its web (it interferes) */
    uint32_t wgen;
    /* per value: the loops it is live round (sweep 5's back-edge targets), as instruction
	 * ranges: rhead[v] -> rlo/rhi/rnext; livein, dmark and the webs take it as live there */
    uint32_t *rhead, *rnext, *rlo, *rhi, nrng;
    uint32_t *rloop; /* the loop of the range */
    /* per loop and class: the registers that instructions other than calls outside cold blocks
       write or want an operand in (the loops inside included) */
    uint64_t *loop_fixed;
    LoopSoleOperand *loop_sole; /* per loop */
    uint64_t *
        loop_homes; /* per loop and class: its header's parameters' registers */
    uint16_t *nop;  /* per instruction: its operands in ostk (sweep 5 -> 6) */
    /* sweep 5 */
    uint32_t *stk, *ostk, *pool, *lin_off, *lin_n, *soff, *succ, *bmark;
    /* per loop */
    uint8_t
        *lcall; /* calls outside cold blocks run on most of the loop's rounds */
    uint32_t *loop_walk, *loop_of; /* per loop, per block (alloc_loop_depths) */
    uint8_t *
        eff; /* per block: the depth of the innermost loop it runs on each round of */
    uint8_t *
        inp; /* per block, with a save point: 1 in front of it (not dominated by it) */
    uint32_t *maxp, *lendpos, *lhead, *tend, *tendb, *tbeg, *apre, *tendi,
        *tendib;
    /* sweep 6 */
    uint32_t *ent_off, *ent_n, *end_off, *end_n, *pv;
    uint8_t *pr,
        *ps; /* ps: the value is in its slot too (stored on that path) */
    uint32_t regval[256];
    std::array<uint64_t, 2> fr;
    /* output */
    uint8_t *opr, *ssz;
    uint32_t *boff, *eidx, *send, cfirst[256];
    vir::Edit *edit;
    vir::AllocEdge *edge;
    vir::EdgeMove *move;
    /* parallel moves */
    vir::AllocParallelMove *pm;
    uint32_t *lcnt, *lcs, *ldm, *lds, *rq, lgen;
    uint32_t ring[5][8], nring[5],
        cring[5];              /* by slot size: 4, 8, 16, 32, 64 */
    uint32_t sgen, mgen, bgen; /* stamps that live across functions (22.3) */
    uint8_t vfm[std::to_underlying(
        vir::Op::
            TargetFirst)]; /* per opcode: bits 0-2 the value fields a, b, c; 8: a list (vir_operand_iterator) */
} alloc_thread_arrays_instance;

/* every operand of the function at once: three in an instruction, or a list */
constexpr size_t operands_most = size_t{4} * vir::MAX_INS + vir::MAX_EXTRA;
/* the edits, and the moves on edges, of one function */
constexpr uint32_t edits_most = uint32_t{1} << 26;

#define R(p, n, sz)                                                            \
    p = static_cast<decltype(p)>(                                              \
        port::vreserve(static_cast<size_t>(n) * (sz), "vir: alloc"))
static void alloc_thread_arrays_init()
{
    size_t nv = vir::MAX_INS;

    if (vir::alloc_thread_arrays_instance.init)
        return;
    for (uint32_t i = 0; i < std::to_underlying(vir::Op::TargetFirst); i++) {
        auto op = static_cast<vir::Op>(i);
        const vir::OpcodeInfo *oi = &vir::opcode_info(op);
        uint8_t m = 0;

        if (oi->name)
            for (int k = 0; k < 3; k++)
                if ((oi->operand_kinds[k] >= vir::VirOperandKindT &&
                     oi->operand_kinds[k] <= vir::VirOperandKindBitc) ||
                    oi->operand_kinds[k] == vir::VirOperandKindConstv)
                    m |= 1u << k;
        if (vir::op_is_call(op) || op == vir::Op::Ret || op == vir::Op::Br ||
            op == vir::Op::Asm || op == vir::Op::Asmgoto)
            m |= 8;
        vir::alloc_thread_arrays_instance.vfm[i] = m;
    }
    R(vir::alloc_thread_arrays_instance.nu, nv, 4);
    vir::alloc_thread_arrays_instance.uw =
        static_cast<uint64_t *>(port::vreserve(nv * 8, "vir: alloc"));
    R(vir::alloc_thread_arrays_instance.lend, nv, 4);
    R(vir::alloc_thread_arrays_instance.endp, nv, 4);
    R(vir::alloc_thread_arrays_instance.hint, nv, 4);
    R(vir::alloc_thread_arrays_instance.lastpos, nv, 4);
    R(vir::alloc_thread_arrays_instance.slot, nv, 4);
    R(vir::alloc_thread_arrays_instance.mark, nv, 4);
    R(vir::alloc_thread_arrays_instance.estamp, nv, 4);
    R(vir::alloc_thread_arrays_instance.dmark, nv, 4);
    R(vir::alloc_thread_arrays_instance.wi, nv, 4);
    R(vir::alloc_thread_arrays_instance.wd, nv, 4);
    R(vir::alloc_thread_arrays_instance.reg, nv, 1);
    R(vir::alloc_thread_arrays_instance.vfl, nv, 1);
    R(vir::alloc_thread_arrays_instance.treg, nv, 1);
    R(vir::alloc_thread_arrays_instance.eloc, nv, 1);
    R(vir::alloc_thread_arrays_instance.sdef, nv, 1);
    R(vir::alloc_thread_arrays_instance.epst, nv, 1);
    R(vir::alloc_thread_arrays_instance.sst, nv, 4);
    R(vir::alloc_thread_arrays_instance.tmk, nv, 4);
    R(vir::alloc_thread_arrays_instance.stk, operands_most, 4);
    R(vir::alloc_thread_arrays_instance.ostk, operands_most, 4);
    R(vir::alloc_thread_arrays_instance.nop, nv, 2);
    R(vir::alloc_thread_arrays_instance.pool, nv, 4);
    R(vir::alloc_thread_arrays_instance.lin_off, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.lin_n, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.soff, vir::MAX_BLK + 1, 4);
    R(vir::alloc_thread_arrays_instance.succ, vir::MAX_EXTRA, 4);
    R(vir::alloc_thread_arrays_instance.bmark, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.lcall, vir::MAX_BLK, 1);
    R(vir::alloc_thread_arrays_instance.inp, vir::MAX_BLK, 1);
    vir::alloc_thread_arrays_instance.loop_walk =
        static_cast<uint32_t *>(port::vreserve(vir::MAX_BLK * 4, "vir: alloc"));
    vir::alloc_thread_arrays_instance.loop_of =
        static_cast<uint32_t *>(port::vreserve(vir::MAX_BLK * 4, "vir: alloc"));
    vir::alloc_thread_arrays_instance.eff =
        static_cast<uint8_t *>(port::vreserve(vir::MAX_BLK, "vir: alloc"));
    R(vir::alloc_thread_arrays_instance.maxp, 2 * (size_t)vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.lendpos, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.lhead, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.tend, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.tendb, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.tbeg, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.tendi, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.tendib, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.apre, vir::MAX_BLK + 1, 4);
    R(vir::alloc_thread_arrays_instance.ent_off, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.ent_n, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.end_off, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.end_n, vir::MAX_BLK, 4);
    R(vir::alloc_thread_arrays_instance.pv, (size_t)vir::MAX_BLK * 256, 4);
    R(vir::alloc_thread_arrays_instance.pr, (size_t)vir::MAX_BLK * 256, 1);
    R(vir::alloc_thread_arrays_instance.ps, (size_t)vir::MAX_BLK * 256, 1);
    R(vir::alloc_thread_arrays_instance.opr, 2 * operands_most, 1);
    R(vir::alloc_thread_arrays_instance.ssz, nv, 1);
    R(vir::alloc_thread_arrays_instance.boff, 2 * (size_t)vir::MAX_BLK + 2, 4);
    R(vir::alloc_thread_arrays_instance.eidx, vir::MAX_EXTRA, 4);
    R(vir::alloc_thread_arrays_instance.send, nv, 4);
    R(vir::alloc_thread_arrays_instance.edit, edits_most, sizeof(vir::Edit));
    R(vir::alloc_thread_arrays_instance.edge, vir::MAX_EXTRA,
      sizeof(vir::AllocEdge));
    R(vir::alloc_thread_arrays_instance.move, edits_most,
      sizeof(vir::EdgeMove));
    R(vir::alloc_thread_arrays_instance.pm, (size_t)vir::MAX_EXTRA,
      sizeof(vir::AllocParallelMove));
    R(vir::alloc_thread_arrays_instance.wpar, nv, 4);
    R(vir::alloc_thread_arrays_instance.wslot, nv, 4);
    R(vir::alloc_thread_arrays_instance.wlive, nv, 4);
    R(vir::alloc_thread_arrays_instance.wlst, nv, 4);
    R(vir::alloc_thread_arrays_instance.wnext, nv, 4);
    R(vir::alloc_thread_arrays_instance.whead, nv, 4);
    R(vir::alloc_thread_arrays_instance.wcnt, nv, 4);
    R(vir::alloc_thread_arrays_instance.wbad, nv, 1);
    R(vir::alloc_thread_arrays_instance.rhead, nv, 4);
    R(vir::alloc_thread_arrays_instance.rnext, (size_t)1 << 27, 4);
    R(vir::alloc_thread_arrays_instance.rlo, (size_t)1 << 27, 4);
    R(vir::alloc_thread_arrays_instance.rhi, (size_t)1 << 27, 4);
    R(vir::alloc_thread_arrays_instance.rloop, static_cast<size_t>(1) << 27, 4);
    R(vir::alloc_thread_arrays_instance.loop_fixed,
      2 * static_cast<size_t>(vir::MAX_BLK), 8);
    R(vir::alloc_thread_arrays_instance.loop_sole, vir::MAX_BLK,
      sizeof(LoopSoleOperand));
    R(vir::alloc_thread_arrays_instance.loop_homes,
      2 * static_cast<size_t>(vir::MAX_BLK), 8);
    R(vir::alloc_thread_arrays_instance.wout, nv, 1);
    R(vir::alloc_thread_arrays_instance.wreg, nv, 1);
    R(vir::alloc_thread_arrays_instance.lcnt, 256 + nv, 4);
    R(vir::alloc_thread_arrays_instance.lcs, 256 + nv, 4);
    R(vir::alloc_thread_arrays_instance.ldm, 256 + nv, 4);
    R(vir::alloc_thread_arrays_instance.lds, 256 + nv, 4);
    R(vir::alloc_thread_arrays_instance.rq, vir::MAX_EXTRA, 4);
    vir::alloc_thread_arrays_instance.init = true;
}
#undef R

struct Allocator {
    vir::Function *function;
    const vir::Loops *loops;
    const vir::TargetRegisters *registers;
    uint64_t *frequency;  /* per block: block_frequencies */
    uint64_t *loop_calls; /* per loop: how often its blocks with a call run */
    const vir::AllocOptions *options;
    vir::AllocOut *out;
    uint64_t pool_maximum;
    uint32_t stack_count, operand_stack_count, pool_count,
        operand_register_count, edit_count, move_count, edge_count, pair_count,
        spill_count, successor_count;
    uint32_t current_loop, current_depth, move_base;
    std::array<uint64_t, 2> used_callee;
    std::array<uint64_t, 2> parallel_avoid;
    /* registers an operation other than a call, a return or a branch fixes for an operand
       (x86's shift count in rcx): a value with no hint takes another one when it can */
    std::array<uint64_t, 2> operation_fixed;
    /* the instruction being assigned and the end of its block (alloc_registers_fixed_ahead) */
    uint32_t position, position_end;
    Actx *arrays;
    uint64_t register_mask
        [2]; /* registers regval may name: allocatable, and every fixed one seen */
    bool linear, failed;
    uint32_t save_point;    /* the save point (15.12), vir::BLOCK_NONE none */
    bool before_save_point; /* the block being assigned is in front of it */
    uint32_t operands[OPERANDS_MAX];
    uint8_t register_bytes[OPERANDS_MAX];
    uint8_t operand_state
        [OPERANDS_MAX]; /* step 1: operand j is 0 fixed and not placed yet, 1 placed, 2 not fixed */
    std::array<uint32_t, OPERANDS_MAX> operand_next_use;
};

#define ax (*a->arrays)

static inline bool alloc_value_is_constant(const vir::Function *f, uint32_t v)
{
    return v < f->constant_count;
}
static inline uint32_t alloc_value_class(const vir::Function *f, uint32_t v)
{
    return vir::register_class(f->insns[v].type);
}
static inline uint32_t alloc_block_last(const vir::Function *f, uint32_t b)
{
    return f->blocks[b].first + f->blocks[b].insn_count - 1;
}

static uint32_t
alloc_value_block(const vir::Function *f,
                  uint32_t v) /* the block holding instruction v */
{
    uint32_t lo = 0, hi = f->block_count;

    while (lo < hi) {
        uint32_t m = lo + (hi - lo) / 2;

        if (f->blocks[m].first + f->blocks[m].insn_count <= v)
            lo = m + 1;
        else
            hi = m;
    }
    return lo < f->block_count && f->blocks[lo].first <= v ? lo
                                                           : vir::BLOCK_NONE;
}

/* the registers of class c that v may not take (vir_target_registers.wide) */
static inline uint64_t alloc_registers_barred(const vir::Allocator *a,
                                              uint32_t v, uint32_t c)
{
    if (vir::type_size(a->function->insns[v].type) == 64)
        return 0;
    return a->registers->wide[c];
}

static inline bool alloc_register_may_hold(const vir::Allocator *a, uint32_t r,
                                           uint32_t v)
{
    return !(vir::alloc_registers_barred(a, v, vir::register_class_of(r)) >>
                 vir::register_number(r) &
             1);
}

/* ---------------- webs ---------------- */

static inline bool alloc_web_has_member(const vir::Allocator *a, uint32_t n,
                                        uint32_t v)
{
    return ax.wi[v] < n && ax.wd[ax.wi[v]] == v;
}

static uint32_t alloc_web_root(const vir::Allocator *a, uint32_t v)
{
    uint32_t r = ax.wpar[v];

    if (r == VIR_ALLOC_NO_WEB)
        return VIR_ALLOC_NO_WEB;
    while (ax.wpar[r] != r)
        r = ax.wpar[r] = ax.wpar[ax.wpar[r]];
    return r;
}

/* v's web when v shares it (no other member left in it is live where v is): VIR_ALLOC_NO_WEB otherwise */
static inline uint32_t alloc_web_is_valid(const vir::Allocator *a, uint32_t v)
{
    uint32_t r = vir::alloc_web_root(a, v);

    if (r != VIR_ALLOC_NO_WEB && !ax.wbad[r] && !ax.wout[v]) {
        return r;
    }
    return VIR_ALLOC_NO_WEB;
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
    ax.wcnt[v] = d != vir::BLOCK_NONE &&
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
static void webs(vir::Allocator *a)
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
            ax.wslot[v] = vir::BLOCK_NONE;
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
static bool alloc_value_is_live_in_loop(const vir::Allocator *a, uint32_t v,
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
static void alloc_webs_loops_trim(vir::Allocator *a)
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

/* sweep 5: member v enters the live set; or leaves it at its definition, where another
 * live member means the two interfere */
static inline void alloc_web_member_enter(vir::Allocator *a, uint32_t v)
{
    uint32_t r = vir::alloc_web_root(a, v);

    if (r == VIR_ALLOC_NO_WEB || ax.wout[v])
        return;
    if (ax.wlst[r] != ax.wgen) {
        ax.wlst[r] = ax.wgen;
        ax.wlive[r] = 0;
    }
    ax.wlive[r]++;
}

static inline void alloc_web_member_leave(vir::Allocator *a, uint32_t v,
                                          uint32_t wn)
{
    uint32_t r = vir::alloc_web_root(a, v);

    if (r == VIR_ALLOC_NO_WEB || ax.wout[v] || ax.wlst[r] != ax.wgen)
        return;
    if (!--ax.wlive[r])
        return;
    /* defined where another member is live: a block parameter (the web's meeting point)
	 * stays and the live members leave; any other definition leaves */
    if (a->function->insns[v].op != vir::Op::Bparam) {
        ax.wout[v] = 1;
        return;
    }
    for (uint32_t j = 0; j < wn; j++) {
        uint32_t u = ax.wd[j];

        if (!ax.wout[u] && vir::alloc_web_root(a, u) == r) {
            ax.wout[u] = 1;
            ax.wlive[r]--;
        }
    }
}

static inline vir::RegisterConstraint
alloc_fixed_registers(const vir::Allocator *a, uint32_t i)
{
    vir::RegisterConstraint x = vir::fix_none();

    if (!a->registers->operand_fixes ||
        a->registers
            ->operand_fixes[std::to_underlying(a->function->insns[i].op)])
        a->registers->fixed(a->function, i, &x, a->registers->context);
    return x;
}

static VFORMAT(2, 3) bool alloc_failure_set(vir::Allocator *a, const char *fmt,
                                            ...)
{
    if (!a->failed) {
        va_list ap;

        va_start(ap, fmt);
        vsnprintf(a->out->error_message, sizeof(a->out->error_message), fmt,
                  ap);
        va_end(ap);
    }
    a->failed = true;
    return false;
}

/* the value operands of instruction i in vir_operand_iterator order, without `multi` ones; n */
static uint32_t alloc_insn_operands(vir::Allocator *a, uint32_t i)
{
    vir::Insn in = a->function->insns[i];
    uint32_t *p = nullptr, n = 0;

    if (in.op < vir::Op::TargetFirst &&
        !(ax.vfm[std::to_underlying(in.op)] &
          8)) { /* the fields alone: no iterator */
        uint32_t m = ax.vfm[std::to_underlying(in.op)],
                 w[3] = {in.a, in.b, in.c};

        for (int k = 0; k < 3; k++)
            if ((m >> k & 1) &&
                a->function->insns[w[k]].type != vir::Type::Multi)
                a->operands[n++] = w[k];
        return n;
    }

    vir::OperandIterator it = vir::operand_iterator(a->function, &in, false);
    while ((p = vir::operand_iterator_next(&it))) {
        if (a->function->insns[*p].type == vir::Type::Multi)
            continue;
        if (n >= OPERANDS_MAX)
            return vir::alloc_failure_set(
                       a, "more than %u operands at instruction %u",
                       OPERANDS_MAX, i),
                   0;
        a->operands[n++] = *p;
    }
    return n;
}

/* ---------------- sweep 5 ---------------- */

/* v's definition dominates block b, or either is unreachable: only then can v be live at b's
 * end (strict SSA: a path from the entry to b and on to a use would miss the definition) */
static bool alloc_definition_dominates(vir::Allocator *a, uint32_t v,
                                       uint32_t b)
{
    const vir::Function *f = a->function;
    uint32_t d = vir::alloc_value_block(f, v);

    return d == vir::BLOCK_NONE ||
           f->blocks[d].immediate_dominator == vir::BLOCK_NONE ||
           f->blocks[b].immediate_dominator == vir::BLOCK_NONE ||
           vir::block_dominates(f, d, b);
}

/* v (whose live range ends at e) lives across a call: after one, by the live sets; a value
 * live round a loop when a call is in it (alloc_liveness_sweep); in linear mode by the order of
 * instructions (a call before e) */
static uint8_t xcall(const vir::Allocator *a, uint32_t v, uint32_t lastcall,
                     bool callloop, uint32_t e)
{
    if (!a->linear)
        return (ax.vfl[v] & vir::VirAllocFlagLiveAfterCall
                    ? vir::VirAllocFlagCrossesCall
                    : 0) |
               (ax.vfl[v] & vir::VirAllocFlagLiveAfterLoopCall
                    ? vir::VirAllocFlagCrossesLoop
                    : 0);
    if (lastcall && lastcall < e) {
        return static_cast<uint8_t>(
            vir::VirAllocFlagCrossesCall |
            (callloop ? vir::VirAllocFlagCrossesLoop : 0));
    }
    return 0;
}

/* a use of v in block b, counted in the byte of b's loop depth (eff, at most 3), and in the
   same byte of the upper half when b runs on every round of its loop */
static inline void alloc_use_count(vir::Allocator *a, uint32_t v, uint32_t b)
{
    uint32_t s = std::min<uint32_t>(ax.eff[b] & 0x7f, 3) * 8;

    if (((ax.uw[v] >> s) & 0xff) != 0xff)
        ax.uw[v] += 1ull << s;
    if ((ax.eff[b] & 0x80) && ((ax.uw[v] >> (s + 32)) & 0xff) != 0xff)
        ax.uw[v] += 1ull << (s + 32);
}

/* eff[b]: the depth of the innermost loop (a range of blocks) in which b reaches the head
   without leaving the range, 0 if none (a block that only leaves the loop, an error exit placed
   inside its range, runs once, not on each round), and bit 7 when b dominates every back
   edge of that loop (it runs on each round).  The loops go innermost first, each by a walk
   backwards from its head over the blocks no inner loop owns.  Reaching a block an inner loop
   owns, all that loop's blocks reach the head (its own head does), so the walk goes on from
   the inner head's predecessors alone, once per inner loop; unless an edge from outside enters
   the inner loop's range other than at its head: then its blocks are walked one by one.
   The work list and marks are lin_off and lin_n, which sweep 5 sets afterwards. */
static void alloc_loop_depths(vir::Allocator *a)
{
    const vir::Function *f = a->function;
    const vir::Loops *lp = a->loops;
    constexpr uint32_t irregular = UINT32_MAX;

    memset(ax.eff, 0, f->block_count);
    memset(ax.lin_n, 0, static_cast<size_t>(f->block_count) * 4);
    memset(ax.loop_walk, 0, static_cast<size_t>(lp->count) * 4);
    for (uint32_t s = 0; s < f->block_count; s++) {
        const vir::Block *k = &f->blocks[s];

        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t p = f->extra[k->predecessor_first + j];

            for (uint32_t x = lp->inner[s]; x != vir::BLOCK_NONE;
                 x = lp->loops[x].parent) {
                if (p >= lp->loops[x].head && p <= lp->loops[x].end)
                    break;
                if (s != lp->loops[x].head)
                    ax.loop_walk[x] = irregular;
            }
        }
    }
    for (uint32_t l = lp->count; l-- > 0;) {
        uint32_t h = lp->loops[l].head, e = lp->loops[l].end, n = 0, dep = 0,
                 nl = 0;
        std::array<uint32_t, 8> latch;
        bool few = true;

        dep = lp->loops[l].depth;
        for (uint32_t j = 0; j < f->blocks[h].predecessor_count; j++) {
            uint32_t q = f->extra[f->blocks[h].predecessor_first + j];

            if (q >= h && q <= e) {
                if (nl < 8)
                    latch[nl++] = q;
                else
                    few = false;
            }
        }
        ax.lin_off[n++] = h;
        ax.lin_n[h] = l + 1;
        while (n) {
            uint32_t b = ax.lin_off[--n];
            uint32_t from = b;

            if (!ax.eff[b]) {
                bool every = few;

                for (uint32_t j = 0; j < nl; j++)
                    every = every && vir::block_dominates(f, b, latch[j]);
                ax.eff[b] = static_cast<uint8_t>(std::min<uint32_t>(dep, 127) |
                                                 0x80 * every);
                ax.loop_of[b] = l;
            } else if (uint32_t owner = ax.loop_of[b];
                       ax.loop_walk[owner] != irregular) {
                /* an inner loop's block: its loop goes on from its head, once */
                if (ax.loop_walk[owner] == l + 1)
                    continue;
                ax.loop_walk[owner] = l + 1;
                from = lp->loops[owner].head;
            }
            const vir::Block *k = &f->blocks[from];

            for (uint32_t j = 0; j < k->predecessor_count; j++) {
                uint32_t q = f->extra[k->predecessor_first + j];

                if (q >= h && q <= e && ax.lin_n[q] != l + 1) {
                    ax.lin_n[q] = l + 1;
                    ax.lin_off[n++] = q;
                }
            }
        }
    }
}

/* the registers of class c that an instruction with constraint x writes or wants an operand in */
static uint64_t alloc_constraint_registers(const vir::RegisterConstraint &x,
                                           uint32_t c)
{
    uint64_t o = x.clobbered[c] | x.edge_clobbered[c];

    for (uint32_t k = 0; k < x.operand_count; k++)
        if (x.operands[k] != vir::VirRegisterNone &&
            vir::register_class_of(x.operands[k]) == c)
            o |= 1ull << vir::register_number(x.operands[k]);
    if (x.result != vir::VirRegisterNone &&
        vir::register_class_of(x.result) == c)
        o |= 1ull << vir::register_number(x.result);
    return o;
}

/* v alone needs register r in the rounds of loop l, which make no call: it may stay there */
static bool alloc_loop_leaves_register(const vir::Allocator *a, uint32_t l,
                                       uint32_t v, uint32_t r)
{
    const LoopSoleOperand &sole = ax.loop_sole[l];

    return v && sole.value == v && sole.reg == r && !sole.shared &&
           !ax.lcall[l];
}

/* an instruction of loop l with the constraint x and the operands a->operands; `before`: what
   the loop's instructions met so far need */
static void alloc_loop_sole_note(vir::Allocator *a, uint32_t l,
                                 const vir::RegisterConstraint &x,
                                 const std::array<uint64_t, 2> &before)
{
    LoopSoleOperand &sole = ax.loop_sole[l];

    for (uint32_t j = 0; j < x.operand_count; j++) {
        const uint32_t r = x.operands[j];

        if (r == vir::VirRegisterNone)
            continue;
        if (!sole.value && !sole.shared) {
            sole = {.value = a->operands[j],
                    .reg = static_cast<uint8_t>(r),
                    .shared = (before[vir::register_class_of(r)] >>
                                   vir::register_number(r) &
                               1) != 0};
        } else if (sole.reg == r && sole.value != a->operands[j]) {
            sole.shared = true;
        }
    }
    const uint32_t c = vir::register_class_of(sole.reg);
    if (sole.value &&
        (x.result == sole.reg || ((x.clobbered[c] | x.edge_clobbered[c]) >>
                                      vir::register_number(sole.reg) &
                                  1)))
        sole.shared = true;
}

/* ... and what loop l, inside p, needs, before p's loop_fixed has it */
static void alloc_loop_sole_join(vir::Allocator *a, uint32_t p, uint32_t l)
{
    const LoopSoleOperand &inner = ax.loop_sole[l];
    LoopSoleOperand &outer = ax.loop_sole[p];
    auto needs = [&](uint32_t loop, uint32_t r) {
        return (ax.loop_fixed[2 * static_cast<size_t>(loop) +
                              vir::register_class_of(r)] >>
                    vir::register_number(r) &
                1) != 0;
    };

    if (outer.value) {
        if (needs(l, outer.reg) && (inner.value != outer.value ||
                                    inner.reg != outer.reg || inner.shared))
            outer.shared = true;
    } else if (inner.value) {
        outer = inner;
        outer.shared = inner.shared || needs(p, inner.reg);
    }
}

/* v is what the back edge of a loop deeper than l passes to its header: its register is that
   parameter's, whatever l wants (a loop's last value that is returned: a copy on the way out is
   made once, one on the back edge each round) */
static bool alloc_goes_round_deeper(const vir::Allocator *a, uint32_t v,
                                    uint32_t l)
{
    const vir::Function *f = a->function;
    const uint32_t q = ax.hint[v];

    if (!q || (q & VIR_ALLOC_HINT_REGISTER) ||
        f->insns[q].op != vir::Op::Bparam)
        return false;
    const uint32_t header = vir::alloc_value_block(f, q);
    if (header == vir::BLOCK_NONE || header > vir::alloc_value_block(f, v))
        return false;
    const uint32_t inner = a->loops->inner[header];
    if (inner == vir::BLOCK_NONE || a->loops->loops[inner].head != header)
        return false;
    return l == vir::BLOCK_NONE ||
           a->loops->loops[inner].depth > a->loops->loops[l].depth;
}

static bool alloc_liveness_sweep(vir::Allocator *a)
{
    vir::Function *f = a->function;
    const vir::Loops *lp = a->loops;
    uint32_t nb = f->block_count;
    uint32_t wn = 0;
    std::array<uint32_t, 2> cnt = {0, 0};
    uint32_t lastcall = 0;
    uint32_t calls_from = vir::BLOCK_NONE; /* the last block with a call */
    bool callloop = false;

    memset(ax.nu, 0, static_cast<size_t>(f->insn_count) * 4);
    memset(ax.lend, 0, static_cast<size_t>(f->insn_count) * 4);
    memset(ax.uw, 0, static_cast<size_t>(f->insn_count) * 8);
    memset(ax.rhead, 0xff, static_cast<size_t>(f->insn_count) * 4);
    ax.nrng = 0;
    memset(ax.endp, 0, static_cast<size_t>(f->insn_count) * 4);
    memset(ax.hint, 0, static_cast<size_t>(f->insn_count) * 4);
    memset(ax.vfl, 0, f->insn_count);
    memset(ax.maxp, 0, static_cast<size_t>(lp->count) * 8);
    memset(ax.lcall, 0, lp->count);
    memset(a->loop_calls, 0, lp->count * sizeof(uint64_t));
    memset(ax.loop_fixed, 0, static_cast<size_t>(lp->count) * 16);
    memset(ax.loop_homes, 0, static_cast<size_t>(lp->count) * 16);
    memset(ax.loop_sole, 0, lp->count * sizeof(LoopSoleOperand));
    a->operation_fixed = {0, 0};
    a->stack_count = a->operand_stack_count = 0;
    a->pool_count = 0;
    ax.wgen++;
    for (uint32_t b = nb; b-- > 0;) {
        const vir::Block *k = &f->blocks[b];
        uint32_t li = lp->inner[b];
        bool cold = k->flags & vir::VirBlockFlagCold;

        if (!a->linear) {
            wn = cnt[0] = cnt[1] = 0;
            ax.wgen++;
            for (uint32_t s = ax.soff[b]; s < ax.soff[b + 1]; s++) {
                uint32_t t = ax.succ[s];

                if (t <= b)
                    continue;
                for (uint32_t j = 0; j < ax.lin_n[t]; j++) {
                    uint32_t v = ax.pool[ax.lin_off[t] + j];

                    if (!vir::alloc_web_has_member(a, wn, v)) {
                        ax.wi[v] = wn;
                        ax.wd[wn++] = v;
                        cnt[vir::alloc_value_class(f, v)]++;
                        vir::alloc_web_member_enter(a, v);
                    }
                }
                /* an edge into a loop: the values live around the loop are live at t without
				 * being in its W when they are used only past a back edge (into the middle of
				 * a loop, or at its head when the loop is irreducible); they are the W of its
				 * back-edge targets, defined before t (and dominating b: live at b at all) */
                uint32_t lo = vir::BLOCK_NONE;

                for (uint32_t l = lp->inner[t];
                     l != vir::BLOCK_NONE && lp->loops[l].head > b;
                     l = lp->loops[l].parent)
                    lo = l;
                if (lo != vir::BLOCK_NONE)
                    for (uint32_t x = lp->loops[lo].head;
                         x <= lp->loops[lo].end; x++) {
                        if (!ax.tend[x])
                            continue;
                        for (uint32_t j = 0; j < ax.lin_n[x]; j++) {
                            uint32_t v = ax.pool[ax.lin_off[x] + j];

                            if (v < f->blocks[t].first &&
                                !vir::alloc_web_has_member(a, wn, v) &&
                                vir::alloc_definition_dominates(a, v, b)) {
                                ax.wi[v] = wn;
                                ax.wd[wn++] = v;
                                cnt[vir::alloc_value_class(f, v)]++;
                                vir::alloc_web_member_enter(a, v);
                            }
                        }
                    }
            }
        }
        for (uint32_t i = k->first + k->insn_count; i-- > k->first;) {
            const vir::Insn *in = &f->insns[i];
            uint32_t n = 0;

            if (in->op == vir::Op::Bparam)
                break;
            vir::RegisterConstraint fx = vir::alloc_fixed_registers(a, i);
            if (in->type != vir::Type::Void &&
                in->type != vir::Type::Multi) { /* the definition */
                uint32_t e = ax.endp[i] > ax.lend[i] ? ax.endp[i] : ax.lend[i];

                if (vir::alloc_web_has_member(a, wn, i)) {
                    uint32_t x = ax.wd[--wn];

                    ax.wd[ax.wi[i]] = x;
                    ax.wi[x] = ax.wi[i];
                    cnt[vir::alloc_value_class(f, i)]--;
                    vir::alloc_web_member_leave(a, i, wn);
                }
                ax.endp[i] = e;
                ax.vfl[i] |= xcall(a, i, lastcall, callloop, e);
                if (!ax.nu[i] && !ax.lend[i])
                    ax.vfl[i] |= vir::VirAllocFlagDead;
                if ((fx.flags & vir::VirConstraintFlagTied) && ax.hint[i] &&
                    in->a && !vir::alloc_value_is_constant(f, in->a) &&
                    !ax.hint[in->a])
                    ax.hint[in->a] = ax.hint[i];
                if ((fx.flags & vir::VirConstraintFlagOverChoice) && ax.hint[i])
                    for (const uint32_t choice : {in->b, in->c})
                        if (!vir::alloc_value_is_constant(f, choice) &&
                            !ax.hint[choice])
                            ax.hint[choice] = ax.hint[i];
                if (fx.result != vir::VirRegisterNone && !ax.hint[i])
                    ax.hint[i] = VIR_ALLOC_HINT_REGISTER | fx.result;
            }
            if (vir::op_is_call(in->op) && !cold) {
                lastcall = i;
                callloop = li != vir::BLOCK_NONE;
                if (callloop && calls_from != b) {
                    /* on five of eight rounds, in this block or in one of several.  A rarer call (a
                       refill of a buffer, an error path) leaves the loop's values in registers,
                       caller-saved ones too, spilled around that call only (lcall) */
                    calls_from = b;
                    a->loop_calls[li] += a->frequency[b];
                    if (a->loop_calls[li] / 5 >=
                        a->frequency[lp->loops[li].head] / 8)
                        ax.lcall[li] = 1;
                }
                if (!a->linear) /* the values live after it (W, before its operands join) */
                    for (uint32_t j = 0; j < wn; j++)
                        ax.vfl[ax.wd[j]] |=
                            vir::VirAllocFlagLiveAfterCall |
                            (callloop ? vir::VirAllocFlagLiveAfterLoopCall : 0);
            }
            const bool fixed_in_loop =
                li != vir::BLOCK_NONE && !cold && !vir::op_is_call(in->op) &&
                in->op != vir::Op::Ret && !fix_is_clear(&fx);
            std::array<uint64_t, 2> fixed_before = {0, 0};
            if (fixed_in_loop) {
                uint64_t *fixed = &ax.loop_fixed[2 * static_cast<size_t>(li)];

                fixed_before = {fixed[0], fixed[1]};
                for (uint32_t c = 0; c < 2; c++)
                    fixed[c] |= alloc_constraint_registers(fx, c);
            }
            /* (a return between a loop's blocks is not a part of its rounds) */
            uint32_t round = li;
            if (in->op == vir::Op::Ret)
                round = vir::BLOCK_NONE;
            n = vir::alloc_insn_operands(a, i);
            if (a->failed)
                return false;
            if (fixed_in_loop)
                alloc_loop_sole_note(a, li, fx, fixed_before);
            /* sweep 6 takes them from here, in the opposite order of instructions */
            memcpy(&ax.ostk[a->operand_stack_count], a->operands,
                   static_cast<size_t>(n) * 4);
            a->operand_stack_count += n;
            ax.nop[i] = static_cast<uint16_t>(n);
            for (uint32_t j = n; j-- > 0;) {
                uint32_t v = a->operands[j];

                if (!cold)
                    vir::alloc_use_count(a, v, b);
                if (vir::alloc_value_is_constant(f, v)) {
                    ax.stk[a->stack_count++] = ax.nu[v];
                    ax.nu[v] = i;
                    continue;
                }
                bool live = vir::alloc_web_has_member(a, wn, v);

                ax.stk[a->stack_count++] =
                    ax.nu[v] | (live ? 0 : VIR_ALLOC_KILL);
                if (!ax.nu[v])
                    ax.endp[v] = i;
                ax.nu[v] = i;
                if (!live) {
                    ax.wi[v] = wn;
                    ax.wd[wn++] = v;
                    cnt[vir::alloc_value_class(f, v)]++;
                    vir::alloc_web_member_enter(a, v);
                }
                if (j < fx.operand_count &&
                    fx.operands[j] != vir::VirRegisterNone &&
                    !vir::op_is_call(in->op) && in->op != vir::Op::Ret &&
                    in->op != vir::Op::Br)
                    a->operation_fixed[vir::register_class_of(
                        fx.operands[j])] |=
                        1ull << vir::register_number(fx.operands[j]);
                /* (a value that lives on is copied to a fixed register and stays where it is:
                   it keeps what a later instruction wants, as the loop parameter its result
                   goes to, Shootout/random.  A loop parameter whose next value is made of it has
                   itself for a hint: it wants nothing else) */
                if (j < fx.operand_count &&
                    fx.operands[j] != vir::VirRegisterNone &&
                    (!live || (!vir::op_is_call(in->op) &&
                               (!ax.hint[v] || ax.hint[v] == v))) &&
                    !alloc_goes_round_deeper(a, v, round))
                    ax.hint[v] = VIR_ALLOC_HINT_REGISTER | fx.operands[j];
                else if (in->op == vir::Op::Br &&
                         j < f->blocks[in->a].parameter_count &&
                         !alloc_goes_round_deeper(a, v, round))
                    ax.hint[v] = f->blocks[in->a].first + j;
            }
            if (li != vir::BLOCK_NONE) {
                uint32_t *m = &ax.maxp[2 * li];

                common::keep_max(m[0], cnt[0]);
                common::keep_max(m[1], cnt[1]);
            }
        }
        for (uint32_t j = k->parameter_count;
             j-- > 0;) { /* block parameters: definitions at the top */
            uint32_t q = k->first + j,
                     e = ax.endp[q] > ax.lend[q] ? ax.endp[q] : ax.lend[q];

            if (vir::alloc_web_has_member(a, wn, q)) {
                uint32_t x = ax.wd[--wn];

                ax.wd[ax.wi[q]] = x;
                ax.wi[x] = ax.wi[q];
                cnt[vir::alloc_value_class(f, q)]--;
                vir::alloc_web_member_leave(a, q, wn);
            }
            ax.endp[q] = e;
            ax.vfl[q] |= xcall(a, q, lastcall, callloop, e);
            if (!ax.nu[q] && !ax.lend[q])
                ax.vfl[q] |= vir::VirAllocFlagDead;
            else if (lastcall && lastcall <= vir::alloc_block_last(f, b) &&
                     (!ax.nu[q] || ax.nu[q] > lastcall))
                ax.vfl[q] |= vir::VirAllocFlagCallFirst;
        }
        /* a block entered with every value in its slot: an `ibr` target, or one with no earlier predecessor */
        if (b && (k->flags & vir::VirBlockFlagAddr || ax.bmark[b])) {
            for (uint32_t j = 0; j < wn; j++)
                ax.vfl[ax.wd[j]] |= vir::VirAllocFlagNeedsSlot;
        }
        if (!a->linear) {
            if (a->pool_count + static_cast<uint64_t>(wn) > a->pool_maximum)
                return false; /* the caller restarts in linear mode */
            ax.lin_off[b] = a->pool_count;
            ax.lin_n[b] = wn;
            memcpy(&ax.pool[a->pool_count], ax.wd, static_cast<size_t>(wn) * 4);
            a->pool_count += wn;
        }
        if (ax.tend
                [b]) { /* the target of a back edge (a loop header, or an entry of an irreducible one) */
            uint32_t h = ax.tbeg[b];
            /* a block of the loop that is entered with everything in slots (before b too: the
			 * values are live around the whole loop) holds them without having them in its W */
            uint8_t ns = ax.apre[ax.tendb[b] + 1] > ax.apre[ax.tbeg[b]]
                             ? vir::VirAllocFlagNeedsSlot
                             : 0;
            uint8_t nsi = ax.apre[ax.tendib[b] + 1] > ax.apre[ax.tbeg[b]]
                              ? vir::VirAllocFlagNeedsSlot
                              : 0;

            for (uint32_t j = 0; j < wn; j++) {
                uint32_t v = ax.wd[j];
                /* one whose definition does not dominate the loop's head (one defined in the
				 * loop): a path from the head to b passes the definition, so it is live only to
				 * the end of the back edges that reach b without passing the head */
                uint32_t d = vir::alloc_value_block(f, v);
                bool in = d != vir::BLOCK_NONE &&
                          f->blocks[h].immediate_dominator != vir::BLOCK_NONE &&
                          f->blocks[d].immediate_dominator != vir::BLOCK_NONE &&
                          (d == h || !vir::block_dominates(f, d, h));
                uint32_t e = 0;
                if (in) {
                    e = ax.tendi[b];
                } else {
                    e = ax.tend[b];
                }

                common::keep_max(ax.lend[v], e);
                ax.vfl[v] |= in ? nsi : ns;
                /* live around the loop, so across every call in it (lastcall is the first one from
                   here on).  One defined in the loop was there before this: both kinds of flag */
                if (lastcall && lastcall <= e)
                    ax.vfl[v] |= vir::VirAllocFlagLiveAfterCall |
                                 vir::VirAllocFlagLiveAfterLoopCall |
                                 (in ? vir::VirAllocFlagCrossesCall |
                                           vir::VirAllocFlagCrossesLoop
                                     : 0);
                if (ax.nrng < (1u << 27)) {
                    ax.rlo[ax.nrng] = f->blocks[ax.tbeg[b]].first;
                    ax.rhi[ax.nrng] = e;
                    ax.rloop[ax.nrng] = lp->inner[ax.tbeg[b]];
                    ax.rnext[ax.nrng] = ax.rhead[v];
                    ax.rhead[v] = ax.nrng++;
                } else {
                    a->failed = true;
                    snprintf(a->out->error_message,
                             sizeof(a->out->error_message),
                             "too many loop ranges");
                    return false;
                }
            }
        }
    }
    /* loop pressure includes the loops inside */
    for (uint32_t l = lp->count; l-- > 0;) {
        uint32_t p = lp->loops[l].parent;

        if (p != vir::BLOCK_NONE) {
            for (int c = 0; c < 2; c++)
                ax.maxp[2 * p + static_cast<uint32_t>(c)] =
                    std::max(ax.maxp[2 * l + static_cast<uint32_t>(c)],
                             ax.maxp[2 * p + static_cast<uint32_t>(c)]);
            a->loop_calls[p] += a->loop_calls[l];
            if (a->loop_calls[p] / 5 >= a->frequency[lp->loops[p].head] / 8)
                ax.lcall[p] = 1;
            alloc_loop_sole_join(a, p, l);
            for (size_t c = 0; c < 2; c++)
                ax.loop_fixed[2 * static_cast<size_t>(p) + c] |=
                    ax.loop_fixed[2 * static_cast<size_t>(l) + c];
        }
    }
    return true;
}

/* ---------------- sweep 6: registers ---------------- */

static inline bool alloc_value_is_in_register(const vir::Allocator *a,
                                              uint32_t v)
{
    return ax.reg[v] != vir::VirRegisterNone && ax.regval[ax.reg[v]] == v;
}

static inline void alloc_register_set(vir::Allocator *a, uint32_t v, uint32_t r)
{
    uint32_t w = vir::alloc_web_is_valid(a, v);

    ax.regval[r] = v;
    ax.reg[v] = static_cast<uint8_t>(r);
    ax.fr[vir::register_class_of(r)] &= ~(1ull << vir::register_number(r));
    if (w != VIR_ALLOC_NO_WEB && ax.wreg[w] == vir::VirRegisterNone &&
        a->function->insns[v].op == vir::Op::Bparam)
        ax.wreg[w] = static_cast<uint8_t>(
            r); /* the web's register: its first parameter's */
    if (a->registers->callee[vir::register_class_of(r)] >>
            vir::register_number(r) &
        1)
        a->used_callee[vir::register_class_of(r)] |= 1ull
                                                     << vir::register_number(r);
}

/* a new stamp for ax.estamp (never 0; the arrays are cleared on wrap-around) */
static uint32_t alloc_stamp_next(vir::Allocator *a)
{
    if (!++ax.sgen) {
        memset(ax.estamp, 0, static_cast<size_t>(a->function->insn_count) * 4);
        ax.sgen = 1;
    }
    return ax.sgen;
}

static inline void alloc_register_clear(vir::Allocator *a, uint32_t r)
{
    ax.regval[r] = 0;
    ax.fr[vir::register_class_of(r)] |= 1ull << vir::register_number(r);
}

static void alloc_edit_add(vir::Allocator *a, uint32_t pos, uint32_t kind,
                           uint32_t dst, uint32_t src, uint32_t v)
{
    if (a->edit_count == edits_most)
        common::job_fail("function too large");
    vir::Edit *e = &ax.edit[a->edit_count++];

    e->pos = pos;
    e->kind = static_cast<uint8_t>(kind);
    e->dst = static_cast<uint8_t>(dst);
    e->src = static_cast<uint8_t>(src);
    e->dies = false;
    e->value = v;
    if (kind != vir::VirEditSwap && kind != vir::VirEditStore && dst < 128 &&
        (a->registers->callee[vir::register_class_of(dst)] >>
             vir::register_number(dst) &
         1))
        a->used_callee[vir::register_class_of(dst)] |=
            1ull << vir::register_number(
                dst); /* a register written only by an edit */
    switch (kind) {
    case vir::VirEditReload:
        a->out->statistics.reloads++;
        break;
    case vir::VirEditRematerialize:
        a->out->statistics.remats++;
        break;
    case vir::VirEditMove:
        a->out->statistics.moves++;
        break;
    case vir::VirEditSwap:
        a->out->statistics.swaps++;
        break;
    case vir::VirEditStore:
        a->out->statistics.stores++;
        break;
    }
}

static uint32_t alloc_definition_position(const vir::Function *f, uint32_t v)
{
    return v;
}

/* a spill slot for v: shared with an earlier occupant whose range ended before v's definition */
static void alloc_spill_slot_assign(vir::Allocator *a, uint32_t v)
{
    vir::Function *f = a->function;
    uint32_t c = 0, s = vir::BLOCK_NONE;

    if (ax.slot[v] != vir::BLOCK_NONE || vir::alloc_value_is_constant(f, v))
        return;
    if (vir::type_size(f->insns[v].type) == 4) {
        c = 0;
    } else if (vir::type_size(f->insns[v].type) == 16) {
        c = 2;
    } else if (vir::type_size(f->insns[v].type) == 32) {
        c = 3;
    } else if (vir::type_size(f->insns[v].type) == 64) {
        c = 4;
    } else {
        c = 1;
    }
    if (a->options && a->options->private_spills) {
        s = a->spill_count++;
        ax.ssz[s] = static_cast<uint8_t>(4u << c);
        ax.slot[v] = s;
        a->out->statistics.spills++;
        return;
    }
    {
        uint32_t w = vir::alloc_web_is_valid(a, v);

        if (w !=
            VIR_ALLOC_NO_WEB) { /* one slot for the web, its own (outside the ring) */
            if (ax.wslot[w] == vir::BLOCK_NONE) {
                ax.wslot[w] = a->spill_count++;
                ax.ssz[ax.wslot[w]] = static_cast<uint8_t>(4u << c);
            }
            ax.slot[v] = ax.wslot[w];
            a->out->statistics.spills++;
            return;
        }
    }
    for (uint32_t j = 0; j < ax.nring[c]; j++) {
        uint32_t t = ax.ring[c][j];

        if (ax.send[t] < vir::alloc_definition_position(f, v)) {
            s = t;
            break;
        }
    }
    if (s == vir::BLOCK_NONE) {
        s = a->spill_count++;
        ax.ssz[s] = static_cast<uint8_t>(4u << c);
        ax.send[s] = 0;
        if (ax.nring[c] < 8) {
            ax.ring[c][ax.nring[c]++] = s;
        } else {
            ax.ring[c][ax.cring[c]] = s;
            ax.cring[c] = (ax.cring[c] + 1) & 7;
        }
    }
    common::keep_max(ax.send[s], ax.endp[v]);
    common::keep_max(ax.send[s], vir::alloc_definition_position(f, v));
    ax.slot[v] = s;
    a->out->statistics.spills++;
}

static inline bool alloc_value_is_stored(const vir::Allocator *a, uint32_t v)
{
    return ax.sst[v] == ax.bgen;
}
static inline void alloc_value_stored_mark(vir::Allocator *a, uint32_t v)
{
    ax.sst[v] = ax.bgen;
}

/* v leaves register r before instruction pos: into its slot, stored there now unless it is
 * already (VIR_ALLOC_NO_POSITION: at a block's entry, where the edges into it store it) */
static void evict(vir::Allocator *a, uint32_t r, uint32_t pos)
{
    uint32_t v = ax.regval[r];

    if (v && ax.reg[v] == r && !vir::alloc_value_is_constant(a->function, v)) {
        vir::alloc_spill_slot_assign(a, v);
        if (pos != VIR_ALLOC_NO_POSITION && !vir::alloc_value_is_stored(a, v)) {
            vir::alloc_edit_add(a, pos, vir::VirEditStore, vir::VirRegisterNone,
                                r, v);
            vir::alloc_value_stored_mark(a, v);
        }
    }
    vir::alloc_register_clear(a, r);
}

/* the distance to v's next use from position p (15.6) */
static uint64_t alloc_next_use_distance(vir::Allocator *a, uint32_t v,
                                        uint32_t p)
{
    const vir::Loops *lp = a->loops;
    uint32_t n = ax.nu[v], l = a->current_loop;
    uint64_t d = 0;

    if (l != vir::BLOCK_NONE) {
        uint32_t le = ax.lendpos[l];

        if ((n == 0 || n > le) && ax.lastpos[v] != VIR_ALLOC_NO_POSITION &&
            ax.lastpos[v] >= ax.lhead[l] && ax.lend[v] >= le)
            return le - p;
    }
    if (!n)
        return VIR_ALLOC_FAR;
    if (n > p) {
        d = n - p;
    } else {
        d = 0;
    }
    for (; l != vir::BLOCK_NONE && ax.lendpos[l] < n; l = lp->loops[l].parent)
        d += 100000;
    return d;
}

/* v's uses at loop depth dep and deeper, a deeper level counting eight times; `every`: only
   those in blocks that run on each round of their loop.  One in a block that only leaves the
   loop (an error exit placed inside its range) is at the depth outside it. */
static uint64_t alloc_loop_uses(const vir::Allocator *a, uint32_t v,
                                uint32_t dep, bool every)
{
    uint64_t u = 0, w = ax.uw[v];

    if (every)
        w >>= 32;

    for (uint32_t k = std::min<uint32_t>(dep, 3); k < 4; k++)
        u += ((w >> (k * 8)) & 0xff) << (3 * (k - std::min<uint32_t>(dep, 3)));
    return u;
}

/* the victim's rank at p: the distance to its next use (15.6), except that a value with no
   use in the loop being allocated (past it or in its exits: they run once, not on each round)
   goes before any that is used in it, however far that one's next use is; the larger, the
   better a victim */
static uint64_t alloc_victim_key(vir::Allocator *a, uint32_t v, uint32_t p)
{
    uint64_t d = vir::alloc_next_use_distance(a, v, p);

    if (a->current_depth && !vir::alloc_value_is_constant(a->function, v) &&
        !vir::alloc_loop_uses(a, v, a->current_depth, false))
        return (1ull << 40) + d;
    return d;
}

static int alloc_mask_lowest_bit(uint64_t m)
{
    if (m) {
        return std::countr_zero(m);
    }
    return -1;
}

/* the register of mask m a value of class c takes: one that only wide values may have before the
   others, which arguments and narrower values need (x86-64's zmm16-zmm31) */
static int alloc_mask_pick(const vir::Allocator *a, uint32_t c, uint64_t m)
{
    const uint64_t wide = m & a->registers->wide[c];

    if (wide)
        return vir::alloc_mask_lowest_bit(wide);
    return vir::alloc_mask_lowest_bit(m);
}

/* hint r is caller-saved, v lives across a call in a loop, and a callee-saved register is free */
static inline bool alloc_hint_prefers_callee_saved(const vir::Allocator *a,
                                                   uint32_t v, uint32_t c,
                                                   uint64_t m, uint32_t r)
{
    uint64_t cs = a->registers->callee[c];

    return (ax.vfl[v] &
            (vir::VirAllocFlagCrossesCall | vir::VirAllocFlagCrossesLoop)) ==
               (vir::VirAllocFlagCrossesCall | vir::VirAllocFlagCrossesLoop) &&
           !(cs >> vir::register_number(r) & 1) && (m & cs);
}

/* the registers of class c that the instructions after v's definition, up to its last use
   or from the instruction being assigned when that is later (a reload), up to its last use
   (at most a few, in its block, none past a call), need for operands that are not v or for results.
   Where the last use makes its result in v's place, as `x += y` does on x86-64, also those behind
   it: rax for a product's operand while the sum lives on */
static uint64_t alloc_registers_fixed_ahead(vir::Allocator *a, uint32_t v,
                                            uint32_t c)
{
    constexpr uint32_t window = 48;
    const vir::Function *f = a->function;
    uint64_t o = 0;

    if (v >= f->insn_count || f->insns[v].op == vir::Op::Bparam)
        return 0;
    /* (from a reload on, v's last use can be anywhere: the window alone bounds it) */
    uint32_t start = std::max(v, a->position),
             end = std::min(start + window, a->position_end);
    const uint32_t most = end;
    if (start == v)
        end = std::min(ax.endp[v], end);
    uint32_t held = v;
    for (uint32_t j = start + 1; j < most && j < f->insn_count; j++) {
        const vir::Insn *in = &f->insns[j];

        if (vir::op_is_call(in->op) || in->op == vir::Op::Bparam)
            break;
        vir::RegisterConstraint x = vir::alloc_fixed_registers(a, j);
        if (j >= end) {
            if (start != v || j != ax.endp[held] || in->a != held ||
                !(x.flags & vir::VirConstraintFlagTied) ||
                x.result != vir::VirRegisterNone ||
                vir::alloc_value_class(f, j) != c)
                break;
            held = j;
            end = std::min(ax.endp[j], most);
            continue;
        }
        const std::array<uint32_t, 3> operand = {in->a, in->b, in->c};
        for (uint32_t k = 0; k < x.operand_count; k++)
            if (x.operands[k] != vir::VirRegisterNone &&
                vir::register_class_of(x.operands[k]) == c &&
                (k >= 3 || operand[k] != held))
                o |= 1ull << vir::register_number(x.operands[k]);
        if (x.result != vir::VirRegisterNone &&
            vir::register_class_of(x.result) == c && j != v)
            o |= 1ull << vir::register_number(x.result);
    }
    return o;
}

/* the registers of class c that the loops v is live around need for something else each round:
   a value in one of them would be moved away and back */
static uint64_t alloc_registers_fixed_around(const vir::Allocator *a,
                                             uint32_t v, uint32_t c)
{
    constexpr int most = 8;
    uint64_t o = 0;
    int seen = 0;

    if (v >= a->function->insn_count)
        return 0;
    for (uint32_t k = ax.rhead[v]; k != VIR_ALLOC_NO_WEB && seen < most;
         k = ax.rnext[k], seen++)
        if (const uint32_t l = ax.rloop[k]; l != vir::BLOCK_NONE) {
            uint64_t needed = ax.loop_fixed[2 * static_cast<size_t>(l) + c];
            const uint32_t own = ax.loop_sole[l].reg;

            if (vir::register_class_of(own) == c &&
                alloc_loop_leaves_register(a, l, v, own))
                needed &= ~(1ull << vir::register_number(own));
            o |= needed;
        }
    return o;
}

/* the register that hint h asks for: named, that of the value it names, or, for a block parameter that has none yet,
   what that one's hint asks for (a value that both ways to a call's argument make is made in its
   register).  Not of a parameter that lives across a call: it goes elsewhere */
static uint32_t alloc_hint_register(const vir::Allocator *a, uint32_t h)
{
    constexpr uint32_t steps = 4;
    const vir::Function *f = a->function;

    for (uint32_t k = 0; k < steps && h; k++) {
        if (h & VIR_ALLOC_HINT_REGISTER)
            return h & 0xff;
        if (h >= f->insn_count)
            break;
        if (vir::alloc_value_is_in_register(a, h))
            return ax.reg[h];
        if (f->insns[h].op != vir::Op::Bparam)
            break;
        if (ax.treg[h] != vir::VirRegisterNone)
            return ax.treg[h];
        if (ax.vfl[h] & vir::VirAllocFlagCrossesCall)
            break;
        h = ax.hint[h];
    }
    return vir::VirRegisterNone;
}

/* a free register of class c not in avoid, by v's hint and call preference; -1 if none */
static int alloc_register_choose(vir::Allocator *a, uint32_t v, uint32_t c,
                                 uint64_t avoid)
{
    uint64_t m = ax.fr[c] & a->registers->alloc[c] & ~avoid &
                 ~a->parallel_avoid[c] & ~vir::alloc_registers_barred(a, v, c),
             cs = a->registers->callee[c];
    uint32_t h = ax.hint[v];

    if (!m)
        return -1;
    if (a->before_save_point && (m & ~cs))
        m &=
            ~cs; /* in front of the save point: nothing that the frame has to save */
    /* not in a register a later instruction of its range needs for another value (a
       shift's count in rcx while v lives across the shift: zlib's hold), when there is a
       choice; before the hint, which may name such a register too */
    if (uint64_t o = vir::alloc_registers_fixed_ahead(a, v, c); m & ~o)
        m &= ~o;
    if (uint64_t o = alloc_registers_fixed_around(a, v, c); m & ~o)
        m &= ~o;
    if (h) {
        const uint32_t r = alloc_hint_register(a, h);

        if (r < 128 && vir::register_class_of(r) == c &&
            (m >> vir::register_number(r) & 1) &&
            !vir::alloc_hint_prefers_callee_saved(a, v, c, m, r))
            return static_cast<int>(r);
    }
    {
        uint32_t w = vir::alloc_web_is_valid(a, v), r = 0;

        if (w != VIR_ALLOC_NO_WEB && (r = ax.wreg[w]) != vir::VirRegisterNone &&
            vir::register_class_of(r) == c &&
            (m >> vir::register_number(r) & 1) &&
            !vir::alloc_hint_prefers_callee_saved(a, v, c, m, r))
            return static_cast<int>(r);
    }
    /* not where a variable of the loop lives, though it is free between the variable's last use
       and its next value: that value could not go there then.  A callee-saved one
       is saved once, the copies are made each round */
    if (const uint32_t l = a->current_loop; l != vir::BLOCK_NONE) {
        const uint64_t o = ax.loop_homes[2 * static_cast<size_t>(l) + c];

        if (m & ~o)
            m &= ~o;
    }
    /* used next by an instruction with fixed operands (a call's arguments): not in the register
	 * another of its operands goes to, when there is a choice */
    if (ax.nu[v] && ax.nu[v] < a->function->insn_count) {
        uint64_t o = 0;

        vir::RegisterConstraint x = vir::alloc_fixed_registers(a, ax.nu[v]);
        for (uint32_t j = 0; j < x.operand_count; j++)
            if (x.operands[j] != vir::VirRegisterNone &&
                vir::register_class_of(x.operands[j]) == c)
                o |= 1ull << vir::register_number(x.operands[j]);
        /* a two-address instruction's other operand: not in the register its result is
           hinted to (through block parameters), which the tied operand takes (eval_A's
           1.0 / d: d not in the returned xmm0) */
        const vir::Insn *next = &a->function->insns[ax.nu[v]];
        if ((x.flags & vir::VirConstraintFlagTied) && next->a != v) {
            uint32_t want = ax.hint[ax.nu[v]];

            for (int k = 0;
                 k < 4 && want && !(want & VIR_ALLOC_HINT_REGISTER) &&
                 want < a->function->insn_count &&
                 a->function->insns[want].op == vir::Op::Bparam;
                 k++)
                want = ax.hint[want];
            if (want & VIR_ALLOC_HINT_REGISTER) {
                uint32_t r = want & 0xff;

                if (r < 128 && vir::register_class_of(r) == c)
                    o |= 1ull << vir::register_number(r);
            }
        }
        if (m & ~o)
            m &= ~o;
    }
    if ((ax.vfl[v] & vir::VirAllocFlagCrossesCall) &&
        (m &
         cs)) { /* (a caller-saved one is moved to a callee-saved one at the call) */
        uint64_t u = m & cs & a->used_callee[c];

        return vir::register_make(c,
                                  vir::alloc_mask_pick(a, c, u ? u : m & cs));
    }
    if (m & ~a->operation_fixed
                 [c]) /* (a shift's count register: kept for the count) */
        m &= ~a->operation_fixed[c];
    if (m & ~cs)
        return vir::register_make(c, vir::alloc_mask_pick(a, c, m & ~cs));
    return vir::register_make(c, vir::alloc_mask_pick(a, c, m));
}

/* the register to evict for value n in class c (not in avoid), or -1 */
static int alloc_register_victim_find(vir::Allocator *a, uint32_t n, uint32_t c,
                                      uint64_t avoid, uint32_t p)
{
    uint64_t m = a->registers->alloc[c] & ~avoid & ~ax.fr[c] &
                 ~vir::alloc_registers_barred(a, n, c);
    int best = -1;
    uint64_t bd = 0;

    while (m) {
        uint32_t r = vir::register_make(c, vir::alloc_mask_lowest_bit(m)),
                 v = ax.regval[r];
        uint64_t d = 0;

        m &= m - 1;
        d = vir::alloc_victim_key(a, v, p) * 2 +
            (vir::alloc_value_is_constant(a->function, v)
                 ? 1
                 : 0); /* at equal distance a constant first */
        if (best < 0 || d > bd) {
            best = static_cast<int>(r);
            bd = d;
        }
    }
    return best;
}

/* a register for v of class c at p, evicting if needed; -1 if every register is in avoid */
static int alloc_register_get(vir::Allocator *a, uint32_t v, uint32_t c,
                              uint64_t avoid, uint32_t p)
{
    int r = vir::alloc_register_choose(a, v, c, avoid);

    if (r >= 0)
        return r;
    r = vir::alloc_register_victim_find(a, v, c, avoid, p);
    if (r < 0)
        return -1;
    evict(a, static_cast<uint32_t>(r), p);
    return r;
}

/* bring v (not in a register) into r: rematerialize or reload */
static bool alloc_value_fetch(vir::Allocator *a, uint32_t v, uint32_t r,
                              uint32_t p)
{
    if (vir::alloc_value_is_constant(a->function, v)) {
        vir::alloc_edit_add(a, p, vir::VirEditRematerialize, r,
                            vir::VirRegisterNone, v);
    } else {
        if (ax.slot[v] == vir::BLOCK_NONE)
            return vir::alloc_failure_set(
                a, "internal: value %u is in no register and has no slot", v);
        vir::alloc_edit_add(a, p, vir::VirEditReload, r, vir::VirRegisterNone,
                            v);
        vir::alloc_value_stored_mark(
            a, v); /* (it was out of its register: in its slot) */
    }
    return true;
}

/* move w out of register r (it stays readable there until the instruction): to a free register
 * outside avoid, else evict it */
static void alloc_register_displace(vir::Allocator *a, uint32_t r,
                                    uint64_t *avoid, uint32_t p)
{
    uint32_t w = ax.regval[r], c = vir::register_class_of(r);

    if (!w)
        return;
    if (ax.reg[w] != r ||
        vir::alloc_value_is_constant(a->function,
                                     w)) { /* a copy, or a constant: drop */
        vir::alloc_register_clear(a, r);
        return;
    }
    int r2 = vir::alloc_register_choose(a, w, c, avoid[c]);

    if (r2 >= 0) {
        vir::alloc_edit_add(a, p, vir::VirEditMove, static_cast<uint32_t>(r2),
                            r, w);
        vir::alloc_register_clear(a, r);
        vir::alloc_register_set(a, w, static_cast<uint32_t>(r2));
    } else {
        evict(a, r, p);
    }
}

/* Applied after operand placement, including terminators whose outgoing
 * state must describe the registers after the machine instruction. */
static void alloc_clobbers_apply(vir::Allocator *a,
                                 const vir::RegisterConstraint *fx,
                                 const uint64_t *lock, const uint64_t *fixm,
                                 uint32_t pos)
{
    std::array<uint64_t, 2> avoid = {
        lock[0] | fixm[0] | fx->clobbered[0] | fx->edge_clobbered[0],
        lock[1] | fixm[1] | fx->clobbered[1] | fx->edge_clobbered[1]};

    for (int c = 0; c < 2; c++) {
        uint64_t m =
            (fx->clobbered[c] | fx->edge_clobbered[c]) & a->registers->alloc[c];

        /* An explicit clobber also overwrites the caller's incoming value
		 * when this function has never allocated the register itself. */
        a->used_callee[static_cast<size_t>(c)] |= m & a->registers->callee[c];
        while (m) {
            uint32_t r = vir::register_make(c, vir::alloc_mask_lowest_bit(m));

            m &= m - 1;
            if (ax.regval[r])
                vir::alloc_register_displace(a, r, avoid.data(), pos);
        }
    }
}

/* ---------------- sweep 6: edges ---------------- */

static bool livein(vir::Allocator *a, uint32_t v, uint32_t b);

static inline uint32_t alloc_location_index(uint32_t l)
{
    if (l & vir::LOCATION_SLOT) {
        return 256 + (l & ~vir::LOCATION_SLOT);
    }
    return l;
}

static void alloc_move_add(vir::Allocator *a, uint32_t kind, uint32_t dst,
                           uint32_t src, uint32_t v)
{
    if (a->move_count == edits_most)
        common::job_fail("function too large");
    vir::EdgeMove *m = &ax.move[a->move_count++];
    vir::AllocStatistics *s = &a->out->statistics;

    m->dst = dst;
    m->src = src;
    m->value = v;
    m->kind = static_cast<uint8_t>(kind);
    m->pad[0] = m->pad[1] = m->pad[2] = 0;
    if (kind == vir::VirEditExchange)
        s->exchanges++;
    else if (kind == vir::VirEditRematerialize)
        s->edge_rematerializations++;
    else if (dst & vir::LOCATION_SLOT)
        s->edge_stores++;
    else if (src & vir::LOCATION_SLOT)
        s->edge_reloads++;
    else
        s->edge_moves++;
    if (!(dst & vir::LOCATION_SLOT) && dst < 128 &&
        (a->registers->callee[vir::register_class_of(dst)] >>
             vir::register_number(dst) &
         1)) {
        a->used_callee[vir::register_class_of(dst)] |=
            1ull << vir::register_number(dst);
    }
}

/* move i of ax.pm is in a cycle of more than two registers and no slot: one trip through the
   scratch register is k + 1 moves, exchanges are 3 (k - 1).  (The pending moves are cycles alone:
   each destination is read by one of them.) */
static bool alloc_cycle_is_long(const vir::Allocator *a, uint32_t i)
{
    const vir::AllocParallelMove *pm = ax.pm;
    uint32_t length = 1;

    if (pm[i].dst & vir::LOCATION_SLOT)
        return false;
    for (uint32_t at = pm[i].src; at != pm[i].dst; length++) {
        if (at & vir::LOCATION_SLOT)
            return false;
        at = pm[ax.ldm[at]].src;
    }
    return length > 2;
}

/* whether the scratch register may hold a value over the n moves in ax.pm.  Not on arm64 when one of
   them is of a slot or makes a constant: that takes its second scratch register then, with which
   it addresses the slots of a large frame. */
static bool alloc_scratch_may_hold(const vir::Allocator *a, uint32_t n)
{
    bool holds = true;

    if (a->function->target == vir::Target::X8664linux)
        return true;
    for (const auto &move : common::vspan(ax.pm, n))
        holds &= move.kind == vir::VirEditMove &&
                 !((move.dst | move.src) & vir::LOCATION_SLOT);
    return holds;
}

/* sequence the n parallel moves in ax.pm (unique destinations) into a->move; nmask: the
 * registers of the target's entry state (not free as temporaries) */
static void alloc_moves_sequence(vir::Allocator *a, uint32_t n,
                                 const uint64_t *nmask)
{
    vir::AllocParallelMove *pm = ax.pm;
    const bool scratch_holds = vir::alloc_scratch_may_hold(a, n);
    uint32_t g = ++ax.lgen, done = 0;

    if (!g) {
        memset(ax.lcs, 0, (256 + static_cast<size_t>(a->spill_count)) * 4);
        memset(ax.lds, 0, (256 + static_cast<size_t>(a->spill_count)) * 4);
        g = ax.lgen = 1;
    }
    for (uint32_t i = 0; i < n; i++) {
        uint32_t d = vir::alloc_location_index(pm[i].dst);

        ax.lds[d] = g;
        ax.ldm[d] = i;
        if (pm[i].kind != vir::VirEditRematerialize) {
            uint32_t s = vir::alloc_location_index(pm[i].src);

            if (ax.lcs[s] != g) {
                ax.lcs[s] = g;
                ax.lcnt[s] = 0;
            }
            ax.lcnt[s]++;
        }
    }
#define VIR_ALLOC_LIVE_COUNT(l) (ax.lcs[l] == g ? ax.lcnt[l] : 0)
    /* a worklist of moves whose destination nobody still reads; a move done may free the
	 * move that writes its source */
    uint32_t *rq = ax.rq, nr = 0,
             h = 0; /* a queue: moves keep their order where they can */

    for (uint32_t i = 0; i < n; i++)
        if (!VIR_ALLOC_LIVE_COUNT(vir::alloc_location_index(pm[i].dst)))
            rq[nr++] = i;
    while (done < n) {
        while (h < nr) {
            uint32_t i = rq[h++], d = 0, kind = pm[i].kind;

            if (kind == 0xff ||
                VIR_ALLOC_LIVE_COUNT(d = vir::alloc_location_index(pm[i].dst)))
                continue;
            vir::alloc_move_add(a, kind, pm[i].dst, pm[i].src, pm[i].value);
            ax.lds[d] = 0;
            pm[i].kind = 0xff;
            done++;
            if (kind != vir::VirEditRematerialize) {
                uint32_t s = vir::alloc_location_index(pm[i].src);

                if (!--ax.lcnt[s] && ax.lds[s] == g)
                    rq[nr++] = ax.ldm[s];
            }
        }
        if (done == n)
            break;
        h = nr = 0;
        /* a cycle: every pending destination is read by another pending move */
        for (uint32_t i = 0; i < n; i++) {
            uint32_t d = 0, c = 0, held = 0, t = vir::VirRegisterNone;

            if (pm[i].kind == 0xff)
                continue;
            d = vir::alloc_location_index(pm[i].dst);
            held = pm[i].value;
            for (const auto &move : common::vspan(pm, n))
                if (move.kind != 0xff &&
                    move.kind != vir::VirEditRematerialize &&
                    vir::alloc_location_index(move.src) == d) {
                    held = move.value; /* what d holds */
                    break;
                }
            c = vir::alloc_value_class(a->function, held);
            {
                uint64_t m = a->registers->alloc[c] & ~nmask[c] &
                             ~vir::alloc_registers_barred(a, held, c);

                while (m) {
                    uint32_t r =
                        vir::register_make(c, vir::alloc_mask_lowest_bit(m));

                    m &= m - 1;
                    if (!VIR_ALLOC_LIVE_COUNT(r) && ax.lds[r] != g) {
                        t = r;
                        break;
                    }
                }
            }
            if (t == vir::VirRegisterNone &&
                !(pm[i].dst & vir::LOCATION_SLOT) &&
                !(pm[i].src & vir::LOCATION_SLOT) &&
                pm[i].kind == vir::VirEditMove &&
                !(scratch_holds && alloc_cycle_is_long(a, i)) &&
                /* (an exchange puts d's value where s is) */
                vir::alloc_register_may_hold(a, pm[i].src, held)) {
                uint32_t s = vir::alloc_location_index(pm[i].src);

                /* exchange: d gets s's value (this move is done), s gets d's: d's readers read s */
                vir::alloc_move_add(a, vir::VirEditExchange, pm[i].dst,
                                    pm[i].src, pm[i].value);
                ax.lcnt[s]--;
                for (uint32_t j = 0; j < n; j++)
                    if (pm[j].kind != 0xff &&
                        pm[j].kind != vir::VirEditRematerialize && j != i &&
                        vir::alloc_location_index(pm[j].src) == d) {
                        pm[j].src = pm[i].src;
                        if (pm[j].src ==
                            pm[j].dst) { /* the exchange already put it there */
                            pm[j].kind = 0xff;
                            ax.lds[s] = 0;
                            done++;
                        } else {
                            ax.lcnt[s]++;
                        }
                    }
                ax.lcnt[d] = 0;
                ax.lds[d] = 0;
                pm[i].kind = 0xff;
                done++;
                break;
            }
            if (t == vir::VirRegisterNone)
                t = vir::register_scratch(c);
            /* save d's content in t (the value its readers read); d's readers read t */
            vir::alloc_move_add(a, vir::VirEditMove, t, pm[i].dst, pm[i].value);
            for (uint32_t j = 0, lab = 0; j < n; j++)
                if (pm[j].kind != 0xff &&
                    pm[j].kind != vir::VirEditRematerialize &&
                    vir::alloc_location_index(pm[j].src) == d) {
                    if (!lab++)
                        ax.move[a->move_count - 1].value = pm[j].value;
                    pm[j].src = t;
                }
            if (ax.lcs[t] != g)
                ax.lcs[t] = g;
            ax.lcnt[t] = ax.lcnt[d];
            ax.lcnt[d] = 0;
            break;
        }
        for (uint32_t i = 0; i < n; i++) /* what the break freed */
            if (pm[i].kind != 0xff &&
                !VIR_ALLOC_LIVE_COUNT(vir::alloc_location_index(pm[i].dst)))
                rq[nr++] = i;
    }
#undef VIR_ALLOC_LIVE_COUNT
}

/* the edge from p (its successor number k) to b: moves that turn p's end state into b's entry state */
static void conform(vir::Allocator *a, uint32_t p, uint32_t k, uint32_t b)
{
    vir::Function *f = a->function;
    const vir::Block *t = &f->blocks[b];
    uint32_t g = vir::alloc_stamp_next(a), n = 0,
             term = vir::alloc_block_last(f, p), first = a->move_count;
    std::array<uint64_t, 2> nmask = {0, 0};
    const vir::Insn *ti = &f->insns[term];

    for (uint32_t j = 0; j < ax.end_n[p]; j++) {
        uint32_t v = ax.pv[ax.end_off[p] + j];

        ax.estamp[v] = g;
        ax.eloc[v] = ax.pr[ax.end_off[p] + j];
        ax.epst[v] = ax.ps[ax.end_off[p] + j];
    }
    for (uint32_t j = 0; j < ax.ent_n[b]; j++) {
        uint32_t r = ax.pr[ax.ent_off[b] + j];

        nmask[vir::register_class_of(r)] |= 1ull << vir::register_number(r);
        ax.tmk[ax.pv[ax.ent_off[b] + j]] = g;
    }
    /* stores: b's entry has the value in its slot (out of a register, or stored on the
	 * earlier paths), p has it only in a register */
    for (uint32_t j = 0; j < ax.end_n[p]; j++) {
        uint32_t v = ax.pv[ax.end_off[p] + j];

        if (ax.ps[ax.end_off[p] + j] || vir::alloc_value_is_constant(f, v) ||
            ax.slot[v] == vir::BLOCK_NONE ||
            ax.eloc[v] != ax.pr[ax.end_off[p] + j])
            continue;
        if (v >= t->first && v < t->first + t->parameter_count)
            continue;
        if (ax.tmk[v] == g) {
            uint32_t x = 0;

            for (x = 0; x < ax.ent_n[b] && ax.pv[ax.ent_off[b] + x] != v; x++)
                ;
            if (x == ax.ent_n[b] || !ax.ps[ax.ent_off[b] + x])
                continue; /* in a register at b, not taken as stored */
        } else if (!livein(a, v, b)) {
            continue;
        }
        if (t->flags & vir::VirBlockFlagLpad) {
            ax.sdef[v] = 1; /* no place for a store on an unwind edge */
            continue;
        }
        ax.pm[n++] =
            VCC_LITERAL(vir::AllocParallelMove, vir::LOCATION_SLOT | ax.slot[v],
                        ax.eloc[v], v, vir::VirEditMove);
    }
    for (uint32_t j = 0; j < ax.ent_n[b]; j++) {
        uint32_t v = ax.pv[ax.ent_off[b] + j], r = ax.pr[ax.ent_off[b] + j];
        vir::AllocParallelMove *m = &ax.pm[n];

        if (v >= t->first && v < t->first + t->parameter_count)
            continue; /* block parameters below */
        if (ax.estamp[v] == g) {
            if (ax.eloc[v] == r)
                continue;
            *m = VCC_LITERAL(vir::AllocParallelMove, r, ax.eloc[v], v,
                             vir::VirEditMove);
        } else if (vir::alloc_value_is_constant(f, v)) {
            *m = VCC_LITERAL(vir::AllocParallelMove, r, 0, v,
                             vir::VirEditRematerialize);
        } else if (ax.slot[v] != vir::BLOCK_NONE) {
            *m = VCC_LITERAL(vir::AllocParallelMove, r,
                             vir::LOCATION_SLOT | ax.slot[v], v,
                             vir::VirEditMove);
        } else {
            continue; /* not defined on this path (15.5, irreducible) */
        }
        n++;
    }
    if (ti->op == vir::Op::Br && ti->a == b)
        for (uint32_t j = 0; j < t->parameter_count; j++) {
            uint32_t q = t->first + j, x = f->extra[ti->c + j], dst = 0,
                     src = 0;
            uint8_t r = ax.opr[ax.boff[b] + j];
            vir::AllocParallelMove *m = &ax.pm[n];

            if (r != vir::VirRegisterNone)
                dst = r;
            else if (ax.slot[q] != vir::BLOCK_NONE)
                dst = vir::LOCATION_SLOT | ax.slot[q];
            else
                continue; /* unused parameter */
            if (vir::alloc_value_is_constant(f, x)) {
                *m = VCC_LITERAL(vir::AllocParallelMove, dst, 0, x,
                                 vir::VirEditRematerialize);
                n++;
                continue;
            }
            if (ax.estamp[x] == g && ax.epst[x] && (dst & vir::LOCATION_SLOT) &&
                ax.slot[x] == (dst & ~vir::LOCATION_SLOT))
                continue; /* stored there already (a web's slot) */
            if (ax.estamp[x] == g)
                src = ax.eloc[x];
            else if (ax.slot[x] != vir::BLOCK_NONE)
                src = vir::LOCATION_SLOT | ax.slot[x];
            else
                continue;
            if (src == dst)
                continue;
            *m = VCC_LITERAL(vir::AllocParallelMove, dst, src, x,
                             vir::VirEditMove);
            n++;
        }
    /* an unwind edge (into a landing pad, 8.8) has no place for moves:
	   alloc_landing_pad_enter leaves none */
    if (n && (t->flags & vir::VirBlockFlagLpad)) {
        vir::alloc_failure_set(a,
                               "a value live into the landing pad b%u needs "
                               "a move on its unwind edge",
                               b);
        return;
    }
    if (n) {
        vir::alloc_moves_sequence(a, n, nmask.data());
        ax.eidx[ax.soff[p] + k] = a->edge_count;
        ax.edge[a->edge_count++] =
            VCC_LITERAL(vir::AllocEdge, p, b, k, first, a->move_count - first);
        a->out->statistics.edges++;
    }
}

static void alloc_state_save(vir::Allocator *a, uint32_t *off, uint32_t *cnt,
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

static bool livein(vir::Allocator *a, uint32_t v, uint32_t b)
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

/* The header b of loop l, entered from `best`: a value that is used in the loop and comes
 * in in its slot takes a register on the way in (the edges into b load it: once, in front
 * of the loop) when the loop leaves one free: beside the values in registers now, the
 * most the body has live at once beyond those live here (maxp) and one more, since maxp
 * does not see a value that is live round the loop below its last use.  In a loop with a call
 * only a callee-saved register keeps it.  Soonest use first. */
static void alloc_loop_values_preload(vir::Allocator *a, uint32_t b, uint32_t l,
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
            ax.slot[v] != vir::BLOCK_NONE && ax.nu[v] && ax.nu[v] <= le)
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
        extra = ax.maxp[2 * l + c] > live[c] ? ax.maxp[2 * l + c] - live[c] : 0;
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
enum { VirAllocManyCalleeSaved = 8 };
static bool alloc_late_parameter_keeps_callee_saved(const vir::Allocator *a,
                                                    uint32_t c, uint32_t r)
{
    uint64_t callee = a->registers->callee[c];

    if (!(callee >> vir::register_number(r) & 1))
        return false;
    if (std::popcount(callee & a->registers->alloc[c]) <
        vir::VirAllocManyCalleeSaved)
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

/* at b, the header of loop l: a value that the loop reads and that is in a register each round
   needs for something else (a parameter of the function where it arrived) starts the loop in
   another one, so that it is moved once and not away and back each round; as long as the
   header's parameters have registers of that kind too.  A value that alone needs such a register
   (x86's count of all the shifts of a loop, in rcx) starts the loop in it, and is not copied there
   in front of each */
static void alloc_loop_fixed_leave(vir::Allocator *a, uint32_t b, uint32_t l)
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
        evict(a, best, VIR_ALLOC_NO_POSITION);
    }
}

/* v, read just now, was left in memory for the loop: the register it came through is free again,
   as no other place in the round reads it */
static bool alloc_value_goes_back(const vir::Allocator *a, uint32_t v)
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
static void alloc_loop_room_make(vir::Allocator *a, uint32_t b, uint32_t l,
                                 uint32_t c)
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
        evict(a, vir::register_make(c, vir::alloc_mask_lowest_bit(gone)),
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
        evict(a, vir::register_make(c, best), VIR_ALLOC_NO_POSITION);
    }
}

/* at b, the header of loop l, which calls: the loop's own values that live across a call want the
   registers that a call keeps, where each would else be stored and read again on every round.
   A value from before the loop that is read less often than that leaves one of them, and is read
   from its slot */
static void alloc_loop_kept_leave(vir::Allocator *a, uint32_t b, uint32_t l,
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
        evict(a, best, VIR_ALLOC_NO_POSITION);
    }
}

/* at b, a loop's header with a call: what the call takes the register of before anything reads it
   enters the loop in its slot, not in a register that each back edge would load again (none of
   the registers a call keeps is free: Skia's edge walkers hold a dozen pointers) */
static void alloc_loop_call_leave(vir::Allocator *a, uint32_t b, uint32_t c)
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
            evict(a, r, VIR_ALLOC_NO_POSITION);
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
            evict(a, r, VIR_ALLOC_NO_POSITION);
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

static void alloc_block_enter(vir::Allocator *a, uint32_t b)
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
    if (b && !(k->flags & vir::VirBlockFlagAddr)) {
        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t p = f->extra[k->predecessor_first + j], s = 0;

            if (p >= b)
                continue;
            if (k->predecessor_count == 1) { /* nothing to choose */
                best = p;
                break;
            }
            for (uint32_t x = 0; x < ax.end_n[p]; x++)
                s += livein(a, ax.pv[ax.end_off[p] + x], b);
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
            if (best == vir::BLOCK_NONE || s > bs) {
                best = p;
                bs = s;
            }
        }
        if (best != vir::BLOCK_NONE) {
            for (uint32_t x = 0; x < ax.end_n[best]; x++) {
                uint32_t v = ax.pv[ax.end_off[best] + x];

                if (livein(a, v, b)) {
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
        if (!(ax.vfl[q] & vir::VirAllocFlagDead) &&
            !(k->flags & vir::VirBlockFlagAddr)) {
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

            if (vr >= 0 && (ax.fr[c] >> vir::register_number(vr) & 1) &&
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
                        evict(a, x, VIR_ALLOC_NO_POSITION);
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
                    conform(a, p, s - ax.soff[p], b);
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
                              a->registers->callee[c],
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

/* The registers of the projections that follow instruction i of the same multi-result
 * instruction: their values sit there, in fixed registers, until their own instruction,
 * so nothing may be moved or computed into them before. */
static std::array<uint64_t, 2> alloc_pending_projections(vir::Allocator *a,
                                                         uint32_t i)
{
    const vir::Function *f = a->function;
    std::array<uint64_t, 2> mask = {0, 0};

    if (f->insns[i].op != vir::Op::Proj)
        return mask;
    for (uint32_t k = i + 1;
         k < f->insn_count && f->insns[k].op == vir::Op::Proj &&
         f->insns[k].a == f->insns[i].a;
         k++) {

        vir::RegisterConstraint sibling = vir::alloc_fixed_registers(a, k);
        if (sibling.result != vir::VirRegisterNone)
            mask[vir::register_class_of(sibling.result)] |=
                1ull << vir::register_number(sibling.result);
    }
    return mask;
}

/* a register for v, an instruction that is made over its second or third operand: the one of these
   that dies here, before all the one v is hinted to.  -1: neither, or it would have to leave the
   register at a call */
static int alloc_choice_reuse(vir::Allocator *a, uint32_t v, uint32_t c,
                              uint32_t n)
{
    const uint64_t free = ax.fr[c] & a->registers->alloc[c] &
                          ~a->parallel_avoid[c] &
                          ~vir::alloc_registers_barred(a, v, c);
    const uint32_t hint =
        ax.hint[v] ? alloc_hint_register(a, ax.hint[v]) : uint32_t{128};
    int found = -1;

    for (uint32_t j = 1; j < n; j++) {
        const uint32_t r = a->register_bytes[j];
        if (r == vir::VirRegisterNone || vir::register_class_of(r) != c ||
            !(free >> vir::register_number(r) & 1) ||
            vir::alloc_hint_prefers_callee_saved(a, v, c, free, r))
            continue;
        if (found < 0 || r == hint)
            found = static_cast<int>(r);
    }
    return found;
}

static bool alloc_insn_assign(vir::Allocator *a, uint32_t b, uint32_t i,
                              bool term)
{
    vir::Function *f = a->function;
    const vir::Insn *in = &f->insns[i];
    uint32_t n = ax.nop[i], *ops = &ax.ostk[a->operand_stack_count -= n];
    uint64_t lock[2] = {0, 0}, fixm[2], av[2];

    a->position = i;
    a->position_end = f->blocks[b].first + f->blocks[b].insn_count;
    uint8_t *byte = a->register_bytes;

    vir::RegisterConstraint fx = vir::alloc_fixed_registers(a, i);
    for (uint32_t j = 0; j < n; j++) { /* pop in operand order */
        uint32_t w = ax.stk[--a->stack_count], v = ops[j];

        a->operand_next_use[j] = w;
        ax.nu[v] = w & ~VIR_ALLOC_KILL;
        ax.lastpos[v] = i;
        /* dies here: the kill bit is on its last occurrence, which is assigned last */
        ax.dmark[v] =
            (vir::alloc_value_is_constant(f, v)
                 ? !ax.nu[v]
                 : (w & VIR_ALLOC_KILL) &&
                       (a->linear ? ax.lend[v] <= i
                                  : !vir::alloc_value_is_live_in_loop(a, v, i)))
                ? i
                : 0;
    }
    if (in->op == vir::Op::Br) {
        for (auto entry : common::vspan(ops, n))
            ax.opr[a->operand_register_count++] =
                vir::alloc_value_is_in_register(a, entry)
                    ? ax.reg[entry]
                    : static_cast<uint8_t>(vir::VirRegisterNone);
        vir::alloc_state_save(a, ax.end_off, ax.end_n, b);
        return true;
    }
    fixm[0] = fx.edge_clobbered[0];
    fixm[1] = fx.edge_clobbered[1];
    if (fx.result != vir::VirRegisterNone)
        fixm[vir::register_class_of(fx.result)] |=
            1ull << vir::register_number(fx.result);
    for (uint32_t j = 0; j < n && j < fx.operand_count; j++)
        if (fx.operands[j] != vir::VirRegisterNone)
            fixm[vir::register_class_of(fx.operands[j])] |=
                1ull << vir::register_number(fx.operands[j]);
    std::array<uint64_t, 2> pending = alloc_pending_projections(a, i);

    lock[0] |= pending[0];
    lock[1] |= pending[1];
    fixm[0] |= pending[0];
    fixm[1] |= pending[1];
    a->register_mask[0] |= fixm[0];
    a->register_mask[1] |= fixm[1];
    /* 1: fixed operands, as a parallel move: first those whose register does not hold a
	 * fixed operand that is still to be placed (an argument that moves from one argument
	 * register to the next is copied before its register is written, not moved aside);
	 * in a cycle the lowest one, whose register's value is moved aside */
    for (uint32_t j = 0; j < n; j++) {
        byte[j] = vir::VirRegisterNone;
        if (j < fx.operand_count && fx.operands[j] != vir::VirRegisterNone) {
            a->operand_state[j] = 0;
        } else {
            a->operand_state[j] = 2;
        }
    }
    for (;;) {
        uint32_t j = n, first = n, v = 0, r_value = 0;

        for (uint32_t k = 0; k < n && k < fx.operand_count && j == n; k++) {
            uint32_t w = 0;
            bool ok = true;

            if (a->operand_state[k])
                continue;
            if (first == n)
                first = k;
            w = ax.regval[fx.operands[k]];
            if (w && w != ops[k])
                for (uint32_t y = 0; y < n && y < fx.operand_count && ok; y++)
                    ok = a->operand_state[y] || y == k || ops[y] != w;
            if (ok)
                j = k;
        }
        if (j == n)
            j = first;
        if (j == n)
            break;
        a->operand_state[j] = 1;
        v = ops[j];
        r_value = fx.operands[j];
        if (ax.regval[r_value] != v) {
            uint32_t w = ax.regval[r_value];
            bool dies =
                w && ax.dmark[w] ==
                         i; /* (an operand here, read before the clobbers) */

            /* a value that dies here, with its every operand already placed (copied to its
			   fixed register): nothing reads it in R any more */
            for (uint32_t k = 0; dies && k < n; k++)
                if (k != j && ops[k] == w && a->operand_state[k] != 1)
                    dies = false;
            if (dies && ax.reg[w] == r_value) {
                bool placed = false;

                for (uint32_t k = 0; k < n; k++)
                    placed |= k != j && a->operand_state[k] == 1 && ops[k] == w;
                if (placed) {
                    vir::alloc_register_clear(a, r_value);
                    goto free;
                }
            }
            dies = w && ax.dmark[w] == i;
            av[0] = lock[0] | fixm[0] | (dies ? 0 : fx.clobbered[0]);
            av[1] = lock[1] | fixm[1] | (dies ? 0 : fx.clobbered[1]);
            vir::alloc_register_displace(a, r_value, av, i);
        free:
            if (vir::alloc_value_is_in_register(a, v)) {
                vir::alloc_edit_add(a, i, vir::VirEditMove, r_value, ax.reg[v],
                                    v);
                ax.regval[r_value] =
                    v; /* a copy: v's register stays where it is */
                ax.fr[vir::register_class_of(r_value)] &=
                    ~(1ull << vir::register_number(r_value));
            } else {
                if (!vir::alloc_value_fetch(a, v, r_value, i))
                    return false;
                vir::alloc_register_set(a, v, r_value);
            }
        }
        lock[vir::register_class_of(r_value)] |=
            1ull << vir::register_number(r_value);
        byte[j] = static_cast<uint8_t>(r_value);
    }
    /* 2: the other operands.  First the registers that some of them are in already: the reload
       of one does not take another's, which would only be reloaded for this instruction too */
    std::array<uint64_t, 2> held = {0, 0};
    for (uint32_t j = 0; j < n; j++)
        if (byte[j] == vir::VirRegisterNone &&
            vir::alloc_value_is_in_register(a, ops[j]))
            held[vir::register_class_of(ax.reg[ops[j]])] |=
                1ull << vir::register_number(ax.reg[ops[j]]);
    for (uint32_t j = 0; j < n; j++) {
        uint32_t v = ops[j], c = vir::alloc_value_class(f, v);
        bool rest = j >= fx.operand_count &&
                    (fx.flags & vir::VirConstraintFlagRestMemory);
        bool mem = rest || (j < 32 && (fx.mem >> j & 1));

        if (j < fx.operand_count && fx.operands[j] != vir::VirRegisterNone)
            continue;
        if (rest && vir::alloc_value_is_constant(f, v))
            continue;
        /* (its place may be a register, which the target loads last: not from
           one that it loads before) */
        if (rest && vir::alloc_value_is_in_register(a, v))
            evict(a, ax.reg[v], i);
        if (vir::alloc_value_is_in_register(a, v)) {
            uint32_t r = ax.reg[v];

            if (fx.edge_clobbered[c] >> vir::register_number(r) & 1) {
                int r2 = vir::alloc_register_get(a, v, c, lock[c] | fixm[c], i);

                if (r2 < 0)
                    return vir::alloc_failure_set(
                        a, "no register for an operand at instruction %u", i);
                vir::alloc_edit_add(a, i, vir::VirEditMove,
                                    static_cast<uint32_t>(r2), r, v);
                vir::alloc_register_clear(a, r);
                vir::alloc_register_set(a, v, static_cast<uint32_t>(r2));
                r = static_cast<uint32_t>(r2);
            }
            lock[c] |= 1ull << vir::register_number(r);
            byte[j] = static_cast<uint8_t>(r);
            continue;
        }
        if (mem && (vir::alloc_value_is_constant(f, v) ||
                    ax.slot[v] != vir::BLOCK_NONE))
            continue; /* an immediate, or memory */
        {
            int r = vir::alloc_register_get(a, v, c,
                                            lock[c] | fixm[c] | held[c], i);

            if (r < 0)
                r = vir::alloc_register_get(a, v, c, lock[c] | fixm[c], i);
            if (r < 0)
                return vir::alloc_failure_set(
                    a, "no register for an operand at instruction %u", i);
            if (!vir::alloc_value_fetch(a, v, static_cast<uint32_t>(r), i))
                return false;
            vir::alloc_register_set(a, v, static_cast<uint32_t>(r));
            lock[c] |= 1ull << vir::register_number(r);
            byte[j] = static_cast<uint8_t>(r);
        }
    }
    for (auto entry : common::vspan(byte, n))
        ax.opr[a->operand_register_count++] = entry;
    if (term) {
        /* A dead operand or fixed-register copy in a clobbered register needs
		 * no preservation. The physical input remains readable until dispatch. */
        for (uint32_t j = 0; j < n; j++) {
            uint32_t r = byte[j], v = ops[j];
            if (r != vir::VirRegisterNone &&
                ((fx.clobbered[vir::register_class_of(r)] |
                  fx.edge_clobbered[vir::register_class_of(r)]) >>
                     vir::register_number(r) &
                 1) &&
                ax.regval[r] == v && (ax.reg[v] != r || ax.dmark[v] == i))
                vir::alloc_register_clear(a, r);
        }
        vir::alloc_clobbers_apply(a, &fx, lock, fixm, i);
        /* (an invoke's result: defined at the end of its block, on the normal edge; 5 below) */
        if (in->op != vir::Op::Invoke || in->type == vir::Type::Void ||
            in->type == vir::Type::Multi) {
            vir::alloc_state_save(a, ax.end_off, ax.end_n, b);
            return true;
        }
    } else {
        /* 3: the registers of operands that die here, and copies in fixed registers */
        for (uint32_t j = 0; j < n; j++) {
            uint32_t v = ops[j];

            if (byte[j] != vir::VirRegisterNone && ax.regval[byte[j]] == v &&
                ax.reg[v] != byte[j])
                vir::alloc_register_clear(a, byte[j]);
            if (vir::alloc_value_is_in_register(a, v) &&
                (ax.dmark[v] == i || alloc_value_goes_back(a, v)))
                vir::alloc_register_clear(a, ax.reg[v]);
        }
        /* 4: clobbers: live values leave the clobbered registers */
        vir::alloc_clobbers_apply(a, &fx, lock, fixm, i);
    }
    /* 5: the result */
    if (in->type != vir::Type::Void && in->type != vir::Type::Multi) {
        uint32_t c = vir::alloc_value_class(f, i);
        int r = -1;

        ax.slot[i] = vir::BLOCK_NONE;
        ax.reg[i] = vir::VirRegisterNone;
        ax.lastpos[i] = i;
        ax.dmark[i] = 0;
        if (fx.result != vir::VirRegisterNone) {
            av[0] = lock[0] | fixm[0];
            av[1] = lock[1] | fixm[1];
            if (ax.regval[fx.result])
                vir::alloc_register_displace(a, fx.result, av, i);
            r = fx.result;
        } else if (ax.vfl[i] & vir::VirAllocFlagDead) {
            r = vir::alloc_register_choose(a, i, c, lock[c]);
        } else if ((fx.flags & vir::VirConstraintFlagTied) && n) {
            /* (not in place in a caller-saved register when the result lives across a call
			 * and a callee-saved one is free: one move here, not one at every call) */
            uint64_t fm = ax.fr[c] & a->registers->alloc[c] & ~lock[c] &
                          ~a->parallel_avoid[c] &
                          ~vir::alloc_registers_barred(a, i, c);
            bool xc =
                byte[0] != vir::VirRegisterNone &&
                (ax.vfl[i] & (vir::VirAllocFlagCrossesCall |
                              vir::VirAllocFlagCrossesLoop)) ==
                    (vir::VirAllocFlagCrossesCall |
                     vir::VirAllocFlagCrossesLoop) &&
                !(a->registers->callee[c] >> vir::register_number(byte[0]) &
                  1) &&
                (fm & a->registers->callee[c]);

            /* an extension is an instruction in any register: in its hint's, when that is free */
            uint32_t h = ax.hint[i];
            bool hx = in->op == vir::Op::Ext && (h & VIR_ALLOC_HINT_REGISTER) &&
                      vir::register_class_of(h & 0xff) == c &&
                      (fm >> vir::register_number(h & 0xff) & 1) &&
                      (h & 0xff) != byte[0];

            /* ... or its operand's, which lives on: the operand moves to a free register
               and the extension is made in place (one move; the operand's next use in
               another register would cost two: x86-64's shift count in rcx, zlib's
               inflate_fast) */
            bool hm = in->op == vir::Op::Ext && (h & VIR_ALLOC_HINT_REGISTER) &&
                      (h & 0xff) == byte[0] && ax.dmark[ops[0]] != i &&
                      ax.regval[byte[0]] == ops[0] && fm;

            /* the second operand of a commutative instruction dies too */
            const bool swaps = !xc &&
                               (fx.flags & vir::VirConstraintFlagCommutative) &&
                               n >= 2 && byte[1] != vir::VirRegisterNone &&
                               ax.dmark[ops[1]] == i && ops[1] != ops[0] &&
                               !ax.regval[byte[1]] &&
                               vir::alloc_register_may_hold(a, byte[1], i);

            if (hx) {
                r = static_cast<int>(h & 0xff);
            } else if (hm) {
                std::array<uint64_t, 2> keep = {lock[0] | fixm[0],
                                                lock[1] | fixm[1]};

                vir::alloc_register_displace(a, byte[0], keep.data(), i);
                r = byte[0];
            } else if (!(swaps && (h & VIR_ALLOC_HINT_REGISTER) &&
                         (h & 0xff) == byte[1]) &&
                       !xc && byte[0] != vir::VirRegisterNone &&
                       ax.dmark[ops[0]] == i && !ax.regval[byte[0]] &&
                       vir::alloc_register_may_hold(a, byte[0], i))
                r = byte[0];
            else if (swaps) {
                vir::alloc_edit_add(a, i, vir::VirEditSwap,
                                    vir::VirRegisterNone, vir::VirRegisterNone,
                                    i);
                r = byte[1];
            } else {
                r = vir::alloc_register_get(a, i, c, lock[c], i);
                if (r < 0 && byte[0] != vir::VirRegisterNone &&
                    vir::alloc_register_may_hold(a, byte[0], i)) {
                    /* every register holds an operand: the first one leaves for its slot (or is
					 * dropped, a constant) and the result is computed in place */
                    evict(a, byte[0], i);
                    r = byte[0];
                }
            }
        } else {
            if (fx.flags & vir::VirConstraintFlagOverChoice)
                r = alloc_choice_reuse(a, i, c, n);
            if (r < 0)
                r = vir::alloc_register_choose(a, i, c, 0);
            if (r < 0)
                r = vir::alloc_register_get(a, i, c, 0, i);
        }
        if (r < 0 && !(ax.vfl[i] & vir::VirAllocFlagDead)) {
            snprintf(a->out->error_message, sizeof(a->out->error_message),
                     "no register for the result of instruction %u (%s)", i,
                     vir::opcode_info(in->op).name);
            a->failed = true;
            return false;
        }
        if (r >= 0) {
            uint32_t h = ax.hint[i];

            vir::alloc_register_set(a, i, static_cast<uint32_t>(r));
            if (h && !(h & VIR_ALLOC_HINT_REGISTER) && h < f->insn_count &&
                f->insns[h].op == vir::Op::Bparam &&
                ax.treg[h] == vir::VirRegisterNone)
                ax.treg[h] = static_cast<uint8_t>(
                    r); /* the first argument sets the parameter's tentative register */
        }
        ax.opr[a->operand_register_count++] =
            r >= 0 ? static_cast<uint8_t>(r)
                   : static_cast<uint8_t>(vir::VirRegisterNone);
        ax.sdef[i] = 0;
        if (ax.vfl[i] & vir::VirAllocFlagNeedsSlot) {
            vir::alloc_spill_slot_assign(a, i);
            ax.sdef[i] = 1; /* stored at its definition */
            vir::alloc_value_stored_mark(a, i);
        }
        if ((ax.vfl[i] & vir::VirAllocFlagDead) && r >= 0)
            vir::alloc_register_clear(a, static_cast<uint32_t>(r));
        /* a fixed result (a parameter, a call's) that lives across a later call leaves its
		 * caller-saved register now, for a callee-saved one: the register is free for the
		 * arguments computed before that call, instead of moved away at it */
        if (fx.result != vir::VirRegisterNone && r >= 0 &&
            !(ax.vfl[i] & vir::VirAllocFlagDead) &&
            (ax.vfl[i] & vir::VirAllocFlagCrossesCall) &&
            !a->before_save_point &&
            !(a->registers->callee[c] >> vir::register_number(r) & 1) &&
            i + 1 <= vir::alloc_block_last(f, b)) {
            uint64_t m = ax.fr[c] & a->registers->alloc[c] &
                         a->registers->callee[c] & ~a->parallel_avoid[c] &
                         ~alloc_pending_projections(a, i)[c];

            if (m) {
                uint64_t u = m & a->used_callee[c];
                uint32_t r2 = vir::register_make(
                    c, vir::alloc_mask_pick(a, c, u ? u : m));

                vir::alloc_edit_add(a, i + 1, vir::VirEditMove, r2,
                                    static_cast<uint32_t>(r), i);
                vir::alloc_register_clear(a, static_cast<uint32_t>(r));
                vir::alloc_register_set(a, i, r2);
            }
        }
    }
    if (term) /* (an invoke with a result: its block's end, with the result in place) */
        vir::alloc_state_save(a, ax.end_off, ax.end_n, b);
    return true;
}

/* ---------------- the driver ---------------- */

/* an invoke's `proj`s are the first instructions of its normal successor,
   which only it reaches: that block need not be laid out next */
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

/*
 * Shrink-wrapping (15.12).  The save point S: the block that dominates every block that
 * needs the frame (a call that is not a sibling call, memcpy/memset, inline asm, va_start,
 * a slot's address, a block entered through its address), is in no loop, and dominates
 * every block that can be reached from it.  Each way through the function then passes S
 * once or never, and a return that S does not dominate is reached without the frame.
 * 0 when that is the entry, or the dominator tree is not in block order; vir::BLOCK_NONE
 * when no block needs the frame.
 */
static uint32_t alloc_dominator_common(const vir::Function *f, uint32_t x,
                                       uint32_t y)
{
    while (x != y) {
        uint32_t *hi = x > y ? &x : &y, d = f->blocks[*hi].immediate_dominator;

        if (d == vir::BLOCK_NONE || d >= *hi)
            return 0;
        *hi = d;
    }
    return x;
}

/* block t only returns (through lone `br`s at most): the lowering gives each side of the
 * save point its own copy */
static bool alloc_block_is_return_only(const vir::Function *f, uint32_t t)
{
    for (int hop = 0; hop < 8; hop++) {
        const vir::Block *k = &f->blocks[t];
        const vir::Insn *x = &f->insns[k->first + k->insn_count - 1];

        if (k->flags & vir::VirBlockFlagAddr)
            return false;
        if (k->insn_count - k->parameter_count == 1 && x->op == vir::Op::Ret)
            return true;
        if (k->parameter_count || k->insn_count != 1 || x->op != vir::Op::Br)
            return false;
        t = x->a;
    }
    return false;
}

/* s, or the block above it that is in no loop and that nothing leaves but to return: 0, the
   entry, when there is no other */
static uint32_t alloc_save_point_settle(vir::Allocator *a, uint32_t s)
{
    const vir::Function *f = a->function;
    const uint32_t nb = f->block_count;
    bool ch = true;

    while (ch) {
        ch = false;
        while (s && a->loops->inner[s] != vir::BLOCK_NONE) {
            if (f->blocks[s].immediate_dominator < s) {
                s = f->blocks[s].immediate_dominator;
            } else {
                s = 0;
            }
        }
        if (!s)
            return 0;
        for (uint32_t b = s; b < nb && !ch; b++) {
            if (!vir::block_dominates(f, s, b))
                continue;
            for (uint32_t x = ax.soff[b]; x < ax.soff[b + 1]; x++)
                if (!vir::block_dominates(f, s, ax.succ[x]) &&
                    !vir::alloc_block_is_return_only(f, ax.succ[x])) {
                    s = vir::alloc_dominator_common(f, s, ax.succ[x]);
                    ch = true;
                    break;
                }
        }
        if (!s)
            return 0;
    }
    return s;
}

static uint32_t alloc_save_point_find(vir::Allocator *a,
                                      const vir::AllocOptions *opt)
{
    vir::Function *f = a->function;
    uint32_t nb = f->block_count, s = vir::BLOCK_NONE;

    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];
        bool need = b && (k->flags & vir::VirBlockFlagAddr);

        if (k->immediate_dominator == vir::BLOCK_NONE)
            return 0; /* (an unreachable block: not worth the care) */
        for (uint32_t i = k->first + k->parameter_count;
             i < k->first + k->insn_count && !need; i++) {
            uint32_t n = 0;

            switch (f->insns[i].op) {
            case vir::Op::Call:
                need = !(opt->no_frame && opt->no_frame[i]);
                break;
            case vir::Op::Invoke:
            case vir::Op::Landingpad:
            case vir::Op::Resume:
                need = true;
                break;
            case vir::Op::Asm:
            case vir::Op::Asmgoto:
            case vir::Op::Memcpy:
            case vir::Op::Memset:
            case vir::Op::VaStart:
            case vir::Op::Frameaddr:
            case vir::Op::Retaddr:
            case vir::Op::Setjmp:
            case vir::Op::Longjmp:
            case vir::Op::Alloca:
            case vir::Op::Stacksave:
            case vir::Op::Stackrestore:
            case vir::Op::Tlsaddr:
                need = true;
                break;
            default:
                break;
            }
            n = vir::alloc_insn_operands(a, i);
            if (a->failed)
                return 0;
            for (auto operand : common::vspan(a->operands, n))
                need |= f->insns[operand].op == vir::Op::Slotaddr;
        }
        if (need) {
            if (s == vir::BLOCK_NONE) {
                s = b;
            } else {
                s = vir::alloc_dominator_common(f, s, b);
            }
        }
        if (!s)
            return 0;
    }
    if (s == vir::BLOCK_NONE)
        return vir::BLOCK_NONE;
    return alloc_save_point_settle(a, s);
}

/* a register byte (or an edge move's location) is a register the function saves, or a slot */
static bool alloc_location_needs_frame(const vir::Allocator *a, uint32_t at)
{
    if (at & vir::LOCATION_SLOT)
        return true;
    return at < vir::VirRegisterScratch0 &&
           (a->used_callee[vir::register_class_of(at)] >>
                vir::register_number(at) &
            1);
}

/* block b, its values placed, touches a spill slot or writes a callee-saved register, or an edge
   from it does (whose moves run in front of the block it goes to) */
static bool alloc_block_needs_frame(vir::Allocator *a, uint32_t b)
{
    const vir::Function *f = a->function;
    const vir::Block &k = f->blocks[b];
    uint32_t position = ax.boff[b];

    for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
        const vir::Insn &in = f->insns[i];

        if (i >= k.first + k.parameter_count) {
            const uint32_t n = vir::alloc_insn_operands(a, i);
            for (uint32_t j = 0; j < n; j++)
                if (ax.opr[position++] == vir::VirRegisterNone &&
                    ax.slot[a->operands[j]] != vir::BLOCK_NONE)
                    return true;
        }
        if (in.type == vir::Type::Void || in.type == vir::Type::Multi)
            continue;
        if (alloc_location_needs_frame(a, ax.opr[position++]) ||
            (ax.slot[i] != vir::BLOCK_NONE && ax.sdef[i]))
            return true;
    }
    const uint32_t last = ax.boff[f->block_count + 2 + b];
    for (uint32_t j = ax.boff[f->block_count + 1 + b]; j < last; j++) {
        const vir::Edit &edit = ax.edit[j];
        if (edit.kind == vir::VirEditReload || edit.kind == vir::VirEditStore ||
            alloc_location_needs_frame(a, edit.dst))
            return true;
    }
    for (uint32_t j = ax.soff[b]; j < ax.soff[b + 1]; j++) {
        if (ax.eidx[j] == vir::BLOCK_NONE)
            continue;
        const vir::AllocEdge &edge = ax.edge[ax.eidx[j]];
        for (uint32_t m = edge.first; m < edge.first + edge.count; m++)
            if (alloc_location_needs_frame(a, ax.move[m].dst) ||
                (ax.move[m].kind != vir::VirEditRematerialize &&
                 (ax.move[m].src & vir::LOCATION_SLOT)))
                return true;
    }
    return false;
}

/* the save point s of the blocks that ask for a frame themselves (vir::BLOCK_NONE: none does),
   widened to those that spill or write a saved register, which only the placing decided */
static uint32_t alloc_save_point_spills(vir::Allocator *a, uint32_t s)
{
    const vir::Function *f = a->function;

    for (uint32_t b = 0; b < f->block_count && s; b++) {
        if ((s != vir::BLOCK_NONE && vir::block_dominates(f, s, b)) ||
            !alloc_block_needs_frame(a, b))
            continue;
        if (s == vir::BLOCK_NONE)
            s = b;
        else
            s = vir::alloc_dominator_common(f, s, b);
    }
    if (!s || s == vir::BLOCK_NONE)
        return s;
    return alloc_save_point_settle(a, s);
}

/* Spill slots shared by interference: after allocation, the values that have
 * a slot get an exact SSA liveness (a value out of its register is in its slot
 * only while it is live), and two slots meet when a value of one is defined
 * where a value of the other is live.  A block's parameters are written by
 * the edge moves at the end of each predecessor, so they also meet everything
 * live out of it, the predecessor's terminator operands and each other.
 * Slots of one size that never meet become one, across loops and branches,
 * phi webs included.  Out of memory or with private spills nothing changes. */
struct AllocSlotShare {
    uint32_t *key =
        nullptr; /* per value: its index among the values with a slot */
    uint32_t *value = nullptr;  /* per index: the value */
    uint32_t *colour = nullptr; /* per slot: its new slot */
    uint64_t *live_in = nullptr, *live_out = nullptr, *live = nullptr;
    /* the slots of the values in live, and per slot how many of them it has */
    uint64_t *live_slots = nullptr;
    uint32_t *live_count = nullptr;
    /* per slot: the slots it meets (bits; one of two may alone have the
       other's until alloc_slot_meets_complete) */
    uint64_t *meet = nullptr;
    uint64_t *taken = nullptr; /* the new slots a slot cannot share (bits) */
    uint32_t kw = 0, sw = 0;

    ~AllocSlotShare()
    {
        free(key);
        free(value);
        free(colour);
        free(live_in);
        free(live_out);
        free(live);
        free(live_slots);
        free(live_count);
        free(meet);
        free(taken);
    }
};

static void alloc_slot_meet(AllocSlotShare *x, uint32_t s, uint32_t t)
{
    x->meet[static_cast<size_t>(s) * x->sw + t / 64] |= 1ull << (t % 64);
}

/* slot s meets the slot of every value in x->live */
static void alloc_slot_meet_live(AllocSlotShare *x, uint32_t s)
{
    uint64_t *row = &x->meet[static_cast<size_t>(s) * x->sw];

    for (uint32_t q = 0; q < x->sw; q++)
        row[q] |= x->live_slots[q];
}

/* value index k goes into x->live, its slot into x->live_slots */
static void alloc_slot_live_add(const vir::Allocator *a, AllocSlotShare *x,
                                uint32_t k)
{
    uint32_t s = ax.slot[x->value[k]];

    if (x->live[k / 64] >> (k % 64) & 1)
        return;
    x->live[k / 64] |= 1ull << (k % 64);
    if (!x->live_count[s]++)
        x->live_slots[s / 64] |= 1ull << (s % 64);
}

static void alloc_slot_live_remove(const vir::Allocator *a, AllocSlotShare *x,
                                   uint32_t k)
{
    uint32_t s = ax.slot[x->value[k]];

    if (!(x->live[k / 64] >> (k % 64) & 1))
        return;
    x->live[k / 64] &= ~(1ull << (k % 64));
    if (!--x->live_count[s])
        x->live_slots[s / 64] &= ~(1ull << (s % 64));
}

/* x->live becomes the set `values` */
static void alloc_slot_live_set(const vir::Allocator *a, AllocSlotShare *x,
                                const uint64_t *values)
{
    for (uint32_t q = 0; q < x->kw; q++) {
        for (uint64_t m = x->live[q] & ~values[q]; m; m &= m - 1)
            vir::alloc_slot_live_remove(
                a, x, q * 64 + static_cast<uint32_t>(std::countr_zero(m)));
        for (uint64_t m = values[q] & ~x->live[q]; m; m &= m - 1)
            vir::alloc_slot_live_add(
                a, x, q * 64 + static_cast<uint32_t>(std::countr_zero(m)));
    }
}

/* bit c of row r becomes bit r of row c (Hacker's Delight, 7-3) */
static void bits_transpose(std::array<uint64_t, 64> &rows)
{
    uint64_t mask = 0xffffffffull;

    for (uint32_t width = 32; width; width >>= 1, mask ^= mask << width)
        for (uint32_t r = 0; r < 64; r = (r + width + 1) & ~width) {
            uint64_t t = (rows[r] >> width ^ rows[r + width]) & mask;
            rows[r] ^= t << width;
            rows[r + width] ^= t;
        }
}

/* a slot has every lower slot that has it: 64 by 64 slots at a time */
static void alloc_slot_meets_complete(AllocSlotShare *x, uint32_t ns)
{
    for (uint32_t i = 0; i < x->sw; i++)
        for (uint32_t j = i; j < x->sw; j++) {
            std::array<uint64_t, 64> rows{};
            uint64_t any = 0;

            for (uint32_t r = 0; r < 64 && i * 64 + r < ns; r++) {
                rows[r] =
                    x->meet[(static_cast<size_t>(i) * 64 + r) * x->sw + j];
                any |= rows[r];
            }
            if (!any)
                continue;
            vir::bits_transpose(rows);
            for (uint32_t r = 0; r < 64 && j * 64 + r < ns; r++)
                x->meet[(static_cast<size_t>(j) * 64 + r) * x->sw + i] |=
                    rows[r];
        }
}

/* the first of `colours` new slots of slot s's size none of whose slots it
   meets, `colours` if none; the first `own` slots have each its own number */
static uint32_t alloc_slot_colour(const vir::Allocator *a, AllocSlotShare *x,
                                  uint32_t s, uint32_t colours, uint32_t own)
{
    const uint64_t *row = &x->meet[static_cast<size_t>(s) * x->sw];

    memset(x->taken, 0, x->sw * 8);
    for (uint32_t q = 0; q <= s / 64; q++) {
        uint64_t m = row[q];
        if (q == s / 64)
            m &= (1ull << (s % 64)) - 1;
        if (q * 64 + 64 <= own) {
            x->taken[q] |= m;
            continue;
        }
        for (; m; m &= m - 1) {
            uint32_t c =
                x->colour[q * 64 + static_cast<uint32_t>(std::countr_zero(m))];
            x->taken[c / 64] |= 1ull << (c % 64);
        }
    }
    for (uint32_t q = 0; q * 64 < colours; q++)
        for (uint64_t m = ~x->taken[q]; m; m &= m - 1) {
            uint32_t c = q * 64 + static_cast<uint32_t>(std::countr_zero(m));
            if (c >= colours)
                return colours;
            /* (key: each new slot's first slot) */
            if (ax.ssz[x->key[c]] == ax.ssz[s])
                return c;
        }
    return colours;
}

enum class SlotUse : uint8_t {
    Live,      /* set in x->live alone */
    LiveSlots, /* and its slot in x->live_slots */
    Meet       /* its slot meets s */
};

/* the values with a slot that instruction i uses */
static void alloc_slot_uses(vir::Allocator *a, AllocSlotShare *x, uint32_t i,
                            SlotUse what, uint32_t s)
{
    vir::Function *f = a->function;
    vir::Insn copy = f->insns[i];
    uint32_t *p = nullptr;

    vir::OperandIterator it = vir::operand_iterator(f, &copy, false);
    while ((p = vir::operand_iterator_next(&it))) {
        if (*p >= f->insn_count || x->key[*p] == vir::BLOCK_NONE)
            continue;
        if (what == SlotUse::Live)
            x->live[x->key[*p] / 64] |= 1ull << (x->key[*p] % 64);
        else if (what == SlotUse::LiveSlots)
            vir::alloc_slot_live_add(a, x, x->key[*p]);
        else
            vir::alloc_slot_meet(x, s, ax.slot[*p]);
    }
}

static void alloc_spill_slots_share(vir::Allocator *a)
{
    vir::Function *f = a->function;
    uint32_t ns = a->spill_count, nb = f->block_count, ni = f->insn_count,
             nk = 0, colours = 0;
    AllocSlotShare x;
    bool changed = false;

    if (ns < 2 || (a->options && a->options->private_spills))
        return;
    x.key = static_cast<uint32_t *>(malloc(static_cast<size_t>(ni) * 4));
    x.value = static_cast<uint32_t *>(malloc(static_cast<size_t>(ni) * 4));
    x.colour = static_cast<uint32_t *>(malloc(static_cast<size_t>(ns) * 4));
    if (!x.key || !x.value || !x.colour)
        return;
    for (uint32_t v = 0; v < ni; v++) {
        x.key[v] = vir::BLOCK_NONE;
        if (v >= f->constant_count && ax.slot[v] < ns) {
            x.value[nk] = v;
            x.key[v] = nk++;
        }
    }
    if (!nk)
        return;
    x.kw = (nk + 63) / 64;
    x.sw = (ns + 63) / 64;
    /* the liveness and meet sets: at most 128 MB */
    if ((static_cast<uint64_t>(nb) * x.kw + static_cast<uint64_t>(ns) * x.sw) *
            2 >
        (16u << 20))
        return;
    x.live_in =
        static_cast<uint64_t *>(calloc(static_cast<size_t>(nb) * x.kw, 8));
    x.live_out =
        static_cast<uint64_t *>(calloc(static_cast<size_t>(nb) * x.kw, 8));
    x.live = static_cast<uint64_t *>(calloc(x.kw, 8));
    x.meet = static_cast<uint64_t *>(calloc(static_cast<size_t>(ns) * x.sw, 8));
    x.live_slots = static_cast<uint64_t *>(calloc(x.sw, 8));
    x.live_count = static_cast<uint32_t *>(calloc(ns, 4));
    x.taken = static_cast<uint64_t *>(calloc(x.sw, 8));
    if (!x.live_in || !x.live_out || !x.live || !x.meet || !x.live_slots ||
        !x.live_count || !x.taken)
        return;

    /* liveness: live_in = uses before a definition | (live_out - definitions) */
    do {
        changed = false;
        for (uint32_t b = nb; b-- > 0;) {
            const vir::Block *k = &f->blocks[b];
            uint64_t *out = &x.live_out[static_cast<size_t>(b) * x.kw];

            for (uint32_t e = ax.soff[b]; e < ax.soff[b + 1]; e++)
                for (uint32_t q = 0; q < x.kw; q++)
                    out[q] |=
                        x.live_in[static_cast<size_t>(ax.succ[e]) * x.kw + q];
            memcpy(x.live, out, x.kw * 8);
            for (uint32_t i = k->first + k->insn_count; i-- > k->first;) {
                if (x.key[i] != vir::BLOCK_NONE)
                    x.live[x.key[i] / 64] &= ~(1ull << (x.key[i] % 64));
                if (i >= k->first + k->parameter_count)
                    vir::alloc_slot_uses(a, &x, i, SlotUse::Live, 0);
            }
            for (uint32_t q = 0; q < x.kw; q++) {
                uint64_t *in = &x.live_in[static_cast<size_t>(b) * x.kw + q];

                changed = changed || (*in | x.live[q]) != *in;
                *in |= x.live[q];
            }
        }
    } while (changed);

    /* where slots meet */
    memset(x.live, 0, x.kw * 8);
    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t term = 0;

        vir::alloc_slot_live_set(a, &x,
                                 &x.live_out[static_cast<size_t>(b) * x.kw]);
        if (k->insn_count)
            term = k->first + k->insn_count - 1;
        /* the edge moves into each successor's parameters */
        for (uint32_t e = ax.soff[b]; e < ax.soff[b + 1]; e++) {
            const vir::Block *t = &f->blocks[ax.succ[e]];

            for (uint32_t p = t->first; p < t->first + t->parameter_count;
                 p++) {
                if (x.key[p] == vir::BLOCK_NONE)
                    continue;
                vir::alloc_slot_meet_live(&x, ax.slot[p]);
                if (k->insn_count)
                    vir::alloc_slot_uses(a, &x, term, SlotUse::Meet,
                                         ax.slot[p]);
                for (uint32_t r = t->first; r < t->first + t->parameter_count;
                     r++)
                    if (x.key[r] != vir::BLOCK_NONE)
                        vir::alloc_slot_meet(&x, ax.slot[p], ax.slot[r]);
            }
        }
        uint32_t ei = ax.boff[nb + 2 + b];
        for (uint32_t i = k->first + k->insn_count; i-- > k->first;) {
            if (x.key[i] != vir::BLOCK_NONE) {
                vir::alloc_slot_live_remove(a, &x, x.key[i]);
                vir::alloc_slot_meet_live(&x, ax.slot[i]);
            }
            if (i >= k->first + k->parameter_count)
                vir::alloc_slot_uses(a, &x, i, SlotUse::LiveSlots, 0);
            /* a store in front of i writes the slot even where its value
             * is dead (the allocator's ranges can be longer than SSA's) */
            for (; ei > ax.boff[nb + 1 + b] && ax.edit[ei - 1].pos >= i; ei--) {
                const vir::Edit *d = &ax.edit[ei - 1];

                if (d->kind != vir::VirEditStore || d->pos != i ||
                    d->value >= ni || x.key[d->value] == vir::BLOCK_NONE)
                    continue;
                vir::alloc_slot_meet_live(&x, ax.slot[d->value]);
                for (uint32_t r = k->first; r < k->first + k->parameter_count;
                     r++)
                    if (x.key[r] != vir::BLOCK_NONE)
                        vir::alloc_slot_meet(&x, ax.slot[d->value], ax.slot[r]);
            }
        }
    }
    /* an edge move into a slot meets everything live out of the edge's
     * source and every other location of the edge's parallel move */
    for (uint32_t g = 0; g < a->edge_count; g++) {
        const vir::AllocEdge *ed = &ax.edge[g];

        if (ed->from >= nb)
            continue;
        vir::alloc_slot_live_set(
            a, &x, &x.live_out[static_cast<size_t>(ed->from) * x.kw]);
        for (uint32_t m = ed->first; m < ed->first + ed->count; m++) {
            uint32_t d = ax.move[m].dst;

            if (!(d & vir::LOCATION_SLOT))
                continue;
            d &= ~vir::LOCATION_SLOT;
            vir::alloc_slot_meet_live(&x, d);
            /* and the arguments the edge passes, read where they are (an
             * argument already in its parameter's slot is moved by no
             * edge move), and the successor's parameters */
            const vir::Block *from = &f->blocks[ed->from];
            if (from->insn_count)
                vir::alloc_slot_uses(a, &x, from->first + from->insn_count - 1,
                                     SlotUse::Meet, d);
            if (ed->to < nb) {
                const vir::Block *t = &f->blocks[ed->to];
                for (uint32_t r = t->first; r < t->first + t->parameter_count;
                     r++)
                    if (x.key[r] != vir::BLOCK_NONE)
                        vir::alloc_slot_meet(&x, d, ax.slot[r]);
            }
            for (uint32_t o = ed->first; o < ed->first + ed->count; o++) {
                if (o == m)
                    continue;
                if (ax.move[o].dst & vir::LOCATION_SLOT)
                    vir::alloc_slot_meet(&x, d,
                                         ax.move[o].dst & ~vir::LOCATION_SLOT);
                if (ax.move[o].src & vir::LOCATION_SLOT)
                    vir::alloc_slot_meet(&x, d,
                                         ax.move[o].src & ~vir::LOCATION_SLOT);
            }
        }
    }

    vir::alloc_slot_meets_complete(&x, ns);

    /* greedy, in slot order */
    uint32_t own = 0;
    for (uint32_t s = 0; s < ns; s++) {
        uint32_t c = vir::alloc_slot_colour(a, &x, s, colours, own);
        if (c == colours)
            x.key[colours++] = s; /* (key is free now) */
        x.colour[s] = c;
        if (own == s && c == s)
            own++;
    }
    if (colours == ns)
        return;
    for (uint32_t s = 0; s < ns; s++)
        ax.ssz[x.colour[s]] = ax.ssz[s]; /* colour[s] <= s: in place */
    for (uint32_t v = 0; v < ni; v++)
        if (ax.slot[v] < ns)
            ax.slot[v] = x.colour[ax.slot[v]];
    for (uint32_t i = 0; i < a->move_count; i++) {
        vir::EdgeMove *mv = &ax.move[i];

        if (mv->dst & vir::LOCATION_SLOT)
            mv->dst = vir::LOCATION_SLOT |
                      x.colour[(mv->dst & ~vir::LOCATION_SLOT) % ns];
        if (mv->src & vir::LOCATION_SLOT)
            mv->src = vir::LOCATION_SLOT |
                      x.colour[(mv->src & ~vir::LOCATION_SLOT) % ns];
    }
    a->spill_count = colours;
}

namespace
{

/* where the stores of a value become one */
struct StorePlace {
    uint64_t runs = 0;                /* of the stores, together */
    uint32_t stores = 0;              /* how many there are */
    uint32_t defined = 0;             /* the block of its definition */
    uint32_t block = vir::BLOCK_NONE; /* dominates them all */
    uint32_t next = 0; /* the next value stored at the end of that block */
    bool own = false;  /* the block has a store already */
};

/* a store of the value that runs `runs` times, in block b or on an edge from it */
void alloc_store_note(const Allocator *a, StorePlace *place, uint32_t b,
                      uint64_t runs)
{
    const Function *f = a->function;

    place->runs += runs;
    place->stores++;
    if (place->block == vir::BLOCK_NONE)
        place->block = b;
    while (!block_dominates(f, place->block, b))
        place->block = f->blocks[place->block].immediate_dominator;
}

/* the register that holds v at the end of block b */
uint32_t alloc_end_register(const Allocator *a, uint32_t b, uint32_t v)
{
    for (uint32_t x = ax.end_off[b]; x < ax.end_off[b] + ax.end_n[b]; x++)
        if (ax.pv[x] == v)
            return ax.pr[x];
    return VirRegisterNone;
}

/* the move stores its value in the value's own slot */
bool alloc_move_is_store(const Allocator *a, const EdgeMove *move)
{
    return (move->dst & vir::LOCATION_SLOT) &&
           !(move->src & vir::LOCATION_SLOT) && move->kind == VirEditMove &&
           (move->dst & ~vir::LOCATION_SLOT) == ax.slot[move->value];
}

/* block b has an edit that stores v */
bool alloc_block_stores(const Allocator *a, uint32_t b, uint32_t v)
{
    const uint32_t nb = a->function->block_count;

    for (uint32_t e = ax.boff[nb + 1 + b]; e < ax.boff[nb + 2 + b]; e++)
        if (ax.edit[e].kind == VirEditStore && ax.edit[e].value == v)
            return true;
    return false;
}

/* v can be stored at the end of block b, which its definition dominates */
bool alloc_store_fits(const Allocator *a, uint32_t b, uint32_t v)
{
    const Function *f = a->function;
    const Op last = f->insns[block_terminator(f, b)].op;

    return (last == Op::Br || last == Op::Brif) &&
           (alloc_end_register(a, b, v) != VirRegisterNone ||
            alloc_block_stores(a, b, v));
}

/* the block where one store of v does for all: of those that dominate them the one that runs least, the nearest of
   equals, or v's definition.  None when the stores run less than that, or in front of the save point, where there is
   no frame yet */
void alloc_store_place(const Allocator *a, const uint64_t *frequency,
                       StorePlace *place, uint32_t v)
{
    constexpr uint32_t steps = 256; /* up the dominator tree */
    const Function *f = a->function;
    const bool framed =
        a->save_point != vir::BLOCK_NONE && !ax.inp[place->block];
    uint32_t best = vir::BLOCK_NONE;
    uint32_t b = place->block;

    for (uint32_t k = 0; k < steps && b != place->defined; k++) {
        if (framed && ax.inp[b])
            break;
        if ((best == vir::BLOCK_NONE || frequency[b] < frequency[best]) &&
            alloc_store_fits(a, b, v))
            best = b;
        b = f->blocks[b].immediate_dominator;
    }
    b = place->defined;
    if (!(framed && ax.inp[b]) &&
        (best == vir::BLOCK_NONE || frequency[b] < frequency[best]))
        best = b;
    /* (the shares of a branch's ways are rounded: together a little less than the branch) */
    const uint64_t runs = place->runs + place->runs / 256;
    if (best == vir::BLOCK_NONE || frequency[best] > runs ||
        (frequency[best] >= place->runs && place->stores == 1)) {
        place->block = vir::BLOCK_NONE;
        return;
    }
    place->block = best;
    if (best == place->defined) {
        ax.sdef[v] = 1;
        place->block = vir::BLOCK_NONE;
    }
}

/* a store of v in block b, or on an edge from it, is one too many: its slot is current */
bool alloc_store_is_covered(const Allocator *a, const StorePlace &place,
                            uint32_t v, uint32_t b)
{
    return ax.sdef[v] || (place.block != vir::BLOCK_NONE &&
                          block_dominates(a->function, place.block, b));
}

/*
 * The stores of a value (evictions' and edges') are one instead, where that runs no more often than they do together:
 * a value is never written again, so its slot stays current.  So stores in a loop go in front of it, and those on
 * the ways to several calls in front of the branch.
 */
bool alloc_stores_hoist(Allocator *a)
{
    const Function *f = a->function;
    const uint32_t nb = f->block_count;

    if (!a->spill_count)
        return true;
    const common::AutoFree places = static_cast<StorePlace *>(
        malloc(static_cast<size_t>(f->insn_count) * sizeof(StorePlace)));
    const common::AutoFree first =
        static_cast<uint32_t *>(calloc(nb, sizeof(uint32_t)));
    StorePlace *place = places;
    uint32_t *stored = first; /* per block: the values stored at its end */

    const uint64_t *frequency = a->frequency;

    if (!place || !stored)
        return false;
    for (uint32_t b = 0; b < nb; b++) {
        const Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            place[i] = StorePlace{.defined = b};
    }
    for (uint32_t b = 0; b < nb; b++)
        for (uint32_t e = ax.boff[nb + 1 + b]; e < ax.boff[nb + 2 + b]; e++)
            if (ax.edit[e].kind == VirEditStore)
                alloc_store_note(a, &place[ax.edit[e].value], b, frequency[b]);
    for (uint32_t g = 0; g < a->edge_count; g++) {
        const AllocEdge *edge = &ax.edge[g];
        const uint64_t runs =
            std::min(frequency[edge->from], frequency[edge->to]);

        for (uint32_t m = edge->first; m < edge->first + edge->count; m++)
            if (alloc_move_is_store(a, &ax.move[m]))
                alloc_store_note(a, &place[ax.move[m].value], edge->from, runs);
    }
    for (uint32_t b = 0; b < nb; b++) {
        const Block *k = &f->blocks[b];

        for (uint32_t v = k->first; v < k->first + k->insn_count; v++) {
            if (place[v].block != vir::BLOCK_NONE && !ax.sdef[v])
                alloc_store_place(a, frequency, &place[v], v);
            else
                place[v].block = vir::BLOCK_NONE;
        }
    }
    /* the stores that makes redundant */
    uint32_t kept = 0;
    uint32_t e = 0;

    for (uint32_t b = 0; b < nb; b++) {
        const uint32_t end = ax.boff[nb + 2 + b];

        ax.boff[nb + 1 + b] = kept;
        for (; e < end; e++) {
            const uint32_t v = ax.edit[e].value;

            if (ax.edit[e].kind == VirEditStore) {
                const bool first_there = place[v].block == b && !place[v].own;

                if (!first_there && alloc_store_is_covered(a, place[v], v, b))
                    continue;
                place[v].own |= first_there;
            }
            ax.edit[kept++] = ax.edit[e];
        }
    }
    ax.boff[2 * nb + 1] = kept;
    for (uint32_t g = 0; g < a->edge_count; g++) {
        AllocEdge *edge = &ax.edge[g];
        uint32_t n = edge->first;

        for (uint32_t m = edge->first; m < edge->first + edge->count; m++) {
            const uint32_t v = ax.move[m].value;

            if (!alloc_move_is_store(a, &ax.move[m]) ||
                !alloc_store_is_covered(a, place[v], v, edge->from))
                ax.move[n++] = ax.move[m];
        }
        edge->count = n - edge->first;
    }
    /* the new ones, each behind its block's edits: from the last block back, in place */
    uint32_t made = 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        if (place[v].block == vir::BLOCK_NONE || place[v].own)
            continue;
        place[v].next = stored[place[v].block];
        stored[place[v].block] = v;
        made++;
    }
    a->edit_count = kept + made;
    for (uint32_t b = nb; b-- > 0 && made;) {
        const uint32_t from = ax.boff[nb + 1 + b];
        const uint32_t end = ax.boff[nb + 2 + b];

        ax.boff[nb + 2 + b] = end + made;
        for (uint32_t v = stored[b]; v; v = place[v].next)
            ax.edit[end + --made] =
                Edit{.pos = alloc_block_last(f, b),
                     .kind = VirEditStore,
                     .dst = VirRegisterNone,
                     .src = static_cast<uint8_t>(alloc_end_register(a, b, v)),
                     .value = v};
        memmove(&ax.edit[from + made], &ax.edit[from],
                static_cast<size_t>(end - from) * sizeof(Edit));
    }
    return true;
}

/* the edge that block s, which holds only its `br`, passes on; NULL: another block, or one whose
   edge moves nothing */
AllocEdge *alloc_lone_edge(const Allocator *a, uint32_t s)
{
    const vir::Function *f = a->function;
    const vir::Block &k = f->blocks[s];
    const uint32_t *edits = &ax.boff[f->block_count + 1 + s];

    if (k.predecessor_count != 1 || k.insn_count != 1 ||
        (k.flags & vir::VirBlockFlagAddr) || edits[0] != edits[1] ||
        f->insns[k.first].op != vir::Op::Br ||
        ax.eidx[ax.soff[s]] == vir::BLOCK_NONE)
        return nullptr;
    return &ax.edge[ax.eidx[ax.soff[s]]];
}

/* the move of the edge that makes constant v in register dst, when no other of its moves has to do
   with dst; NULL: none */
EdgeMove *alloc_edge_constant(const AllocEdge *edge, EdgeMove *moves,
                              uint32_t dst, uint32_t v)
{
    EdgeMove *found = nullptr;

    for (EdgeMove &m : common::vspan(&moves[edge->first], edge->count)) {
        if (m.dst != dst && (m.kind == VirEditRematerialize || m.src != dst))
            continue;
        if (found || m.kind != VirEditRematerialize || m.value != v)
            return nullptr;
        found = &m;
    }
    return found;
}

/* register r is free for a constant from position `from` in block b to the block's end: neither
   the instructions from there on nor the edits between them have to do with it */
bool alloc_register_is_idle(const Allocator *a, uint32_t b, uint32_t from,
                            uint32_t r)
{
    const vir::Function *f = a->function;
    const uint32_t nb = f->block_count;
    uint32_t operands = 0;

    for (uint32_t i = from; i <= alloc_block_last(f, b); i++)
        operands += ax.nop[i] + (f->insns[i].type != vir::Type::Void);
    for (uint32_t j = ax.boff[b + 1] - operands; j < ax.boff[b + 1]; j++)
        if (ax.opr[j] == r)
            return false;
    for (uint32_t e = ax.boff[nb + 2 + b];
         e-- > ax.boff[nb + 1 + b] && ax.edit[e].pos >= from;)
        if (ax.edit[e].dst == r || ax.edit[e].src == r)
            return false;
    return true;
}

/* r may be written in block b as well: it is no callee-saved register, or b is one of the blocks
   that have the frame */
bool alloc_register_may_be_written(const Allocator *a, uint32_t r, uint32_t b)
{
    const uint64_t saved = a->registers->callee[vir::register_class_of(r)];

    return !(saved >> vir::register_number(r) & 1) ||
           a->save_point == vir::BLOCK_NONE ||
           vir::block_dominates(a->function, a->save_point, b);
}

/* what the ends of block b make early, from ax.edit[a->edit_count] on until alloc_edits_insert */
struct EarlyMoves {
    Allocator *a = nullptr;
    uint32_t block = 0, at = 0; /* in front of instruction at of the block */
    uint32_t made = 0;

    void add(const EdgeMove &move);
    void constants_of_both(AllocEdge *yes, AllocEdge *no);
    void next_round(AllocEdge *edge, uint32_t out);
};

void EarlyMoves::add(const EdgeMove &move)
{
    const uint32_t r = move.dst;
    Edit edit{.pos = at,
              .kind = move.kind,
              .dst = static_cast<uint8_t>(r),
              .src = static_cast<uint8_t>(VirRegisterNone),
              .value = move.value};

    if (move.kind == VirEditRematerialize) {
        a->out->statistics.remats++;
        a->out->statistics.edge_rematerializations--;
    } else {
        edit.src = static_cast<uint8_t>(move.src);
        a->out->statistics.moves++;
        a->out->statistics.edge_moves--;
    }
    ax.edit[a->edit_count + made++] = edit;
    if (ax.cfirst[r] != vir::BLOCK_NONE && ax.cfirst[r] > block)
        ax.cfirst[r] = block;
}

/* A constant that both ways out of a branch make in one register is made once, in front of the
   compare: a loop's start value, and what its result is when it does not run.  The way past the
   loop is empty then, so the branch goes there itself; it was a move and a jump on one way in two
   of a recursive function (Shootout/fib2 at -O1: 1.09 of clang's cycles, now 1.00). */
void EarlyMoves::constants_of_both(AllocEdge *yes, AllocEdge *no)
{
    for (uint32_t m = yes->first; m < yes->first + yes->count;) {
        const EdgeMove move = ax.move[m++];
        const uint32_t r = move.dst;

        if (move.kind != VirEditRematerialize || r >= 128 ||
            !alloc_register_may_be_written(a, r, block))
            continue;
        EdgeMove *first = alloc_edge_constant(yes, ax.move, r, move.value);
        EdgeMove *second = alloc_edge_constant(no, ax.move, r, move.value);
        if (!first || !second || !alloc_register_is_idle(a, block, at, r))
            continue;
        add(move);
        a->out->statistics.edge_rematerializations--;
        std::copy(first + 1, &ax.move[yes->first + yes->count], first);
        std::copy(second + 1, &ax.move[no->first + no->count], second);
        yes->count--;
        no->count--;
        m--;
    }
}

/* What a loop's next round needs in other registers moves there in front of the compare, when the
   way out of the loop, to block `out`, reads none of those registers: the branch goes back to the
   header itself, where it left the loop over a block of the moves and a jump.  The last round
   makes the moves for nothing. */
void EarlyMoves::next_round(AllocEdge *edge, uint32_t out)
{
    constexpr uint32_t most = 6;

    if (edge->count > most)
        return;
    for (const EdgeMove &m :
         common::vspan(&ax.move[edge->first], edge->count)) {
        if (m.dst >= 128 || !alloc_register_may_be_written(a, m.dst, block) ||
            !alloc_register_is_idle(a, block, at, m.dst) ||
            (m.kind != VirEditRematerialize &&
             (m.kind != VirEditMove || m.src >= 128)))
            return;
        for (uint32_t j = 0; j < ax.ent_n[out]; j++)
            if (ax.pr[ax.ent_off[out] + j] == m.dst)
                return;
    }
    for (const EdgeMove &m : common::vspan(&ax.move[edge->first], edge->count))
        add(m);
    edge->count = 0;
}

/* the `made` edits behind the others into their blocks, from the last block back */
void alloc_edits_insert(Allocator *a, uint32_t made)
{
    const vir::Function *f = a->function;
    const uint32_t nb = f->block_count, count = a->edit_count;

    std::copy_backward(&ax.edit[count], &ax.edit[count + made],
                       &ax.edit[count + 2 * static_cast<size_t>(made)]);
    const Edit *fresh = &ax.edit[count + made];
    uint32_t left = made, old = count;
    a->edit_count = count + made;
    for (uint32_t b = nb; b-- > 0;) {
        const uint32_t from = ax.boff[nb + 1 + b];

        ax.boff[nb + 2 + b] = old + left;
        while (old > from ||
               (left && fresh[left - 1].pos >= f->blocks[b].first)) {
            const bool takes_fresh =
                left && fresh[left - 1].pos >= f->blocks[b].first &&
                (old == from || fresh[left - 1].pos >= ax.edit[old - 1].pos);
            const uint32_t to = old + left - 1;

            if (takes_fresh)
                ax.edit[to] = fresh[--left];
            else
                ax.edit[to] = ax.edit[--old];
        }
    }
}

/* the moves on a branch's ways that are better made in front of its compare */
void alloc_edge_moves_hoist(Allocator *a)
{
    const vir::Function *f = a->function;
    EarlyMoves early{.a = a};

    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t last = alloc_block_last(f, b);
        const vir::Insn &t = f->insns[last];
        if (t.op != vir::Op::Brif || t.b == t.c ||
            ax.soff[b + 1] - ax.soff[b] != 2 ||
            ax.eidx[ax.soff[b]] != vir::BLOCK_NONE ||
            ax.eidx[ax.soff[b] + 1] != vir::BLOCK_NONE)
            continue;
        AllocEdge *yes = alloc_lone_edge(a, t.b);
        AllocEdge *no = alloc_lone_edge(a, t.c);
        size_t moves = 0;
        if (yes)
            moves += yes->count;
        if (no)
            moves += no->count;
        if (!moves || a->edit_count + 2 * (early.made + moves) > edits_most)
            continue;
        early.block = b;
        early.at = last;
        if (t.a + 1 == last && f->insns[t.a].op == vir::Op::Icmp)
            early.at = t.a;
        if (yes && no)
            early.constants_of_both(yes, no);
        if (yes && yes->to <= b)
            early.next_round(yes, t.c);
        else if (no && no->to <= b)
            early.next_round(no, t.b);
        if (yes && !yes->count)
            ax.eidx[ax.soff[t.b]] = vir::BLOCK_NONE;
        if (no && !no->count)
            ax.eidx[ax.soff[t.c]] = vir::BLOCK_NONE;
    }
    if (early.made)
        alloc_edits_insert(a, early.made);
}

} // namespace

bool alloc(vir::Function *f, const vir::Loops *lp,
           const vir::TargetRegisters *rg, const vir::AllocOptions *opt,
           vir::AllocOut *out)
{
    vir::Allocator a_{}, *a = &a_;
    uint32_t nb = f->block_count, ns = 0;

    vir::alloc_thread_arrays_init();
    a->arrays = &vir::alloc_thread_arrays_instance;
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
        ax.apre[b + 1] =
            ax.apre[b] + (b && ((f->blocks[b].flags & vir::VirBlockFlagAddr) ||
                                ax.bmark[b]));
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
    webs(a);
    if (!vir::alloc_liveness_sweep(a)) {
        if (a->failed)
            return false;
        a->linear = true;
        out->statistics.linear = 1;
        webs(a);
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
    memset(ax.regval, 0, sizeof(ax.regval));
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
                conform(a, b, s - ax.soff[b], ax.succ[s]);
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
    out->callee_first = ax.cfirst;
    out->save_point = a->save_point;
    out->statistics.slots = a->spill_count;
    out->statistics.callee = static_cast<uint32_t>(
        std::popcount(a->used_callee[0]) + std::popcount(a->used_callee[1]));
    return !a->failed; /* (conform can fail) */
}

} // namespace vir
