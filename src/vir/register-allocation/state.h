/*
 * state.h: what the parts of the register allocator share (register-allocation.cpp is its driver).
 *
 * Memory: one set of reservations per thread (SPEC-vir.md 22.2), made on first use;
 * per-value arrays are written before they are read, except nu/lend/end/hint
 * which sweep 5 clears for the values of the function (22.3).
 */
#ifndef VIR_REGISTER_ALLOCATION_STATE_H
#define VIR_REGISTER_ALLOCATION_STATE_H

#include <array>
#include <bit>
#include "../vir-internal.h"
#include "common/attributes.h"
#include "common/keep-extremum.h"
#include "vir/register-allocation.h"

namespace vir
{

constexpr uint32_t VIR_ALLOC_KILL = 0x80000000u;
/* hint[v]: a register (low byte) instead of a value */
constexpr uint32_t VIR_ALLOC_HINT_REGISTER = 0x80000000u;
constexpr uint32_t VIR_ALLOC_NO_POSITION = 0xffffffffu;
constexpr uint64_t VIR_ALLOC_FAR = uint64_t{1} << 40;

/* what is known of a value (vfl) */
constexpr uint8_t VirAllocFlagCrossesCall = 1;
constexpr uint8_t VirAllocFlagCrossesLoop = 2;
constexpr uint8_t VirAllocFlagNeedsSlot = 4;
constexpr uint8_t VirAllocFlagDead = 8;
/* a block parameter whose block calls before its first use */
constexpr uint8_t VirAllocFlagCallFirst = 16;
/* live after a call (in a loop), from the live sets */
constexpr uint8_t VirAllocFlagLiveAfterCall = 32;
constexpr uint8_t VirAllocFlagLiveAfterLoopCall = 64;
/* a loop reads it from memory, once a round (alloc_loop_read_once_leave) */
constexpr uint8_t VirAllocFlagReadOnce = 128;

constexpr auto VIR_ALLOC_NO_WEB = 0xffffffffu;
/* a web with more members is not shared (the loop check walks them) */
constexpr uint32_t VIR_ALLOC_WEB_MAX = 4096;

/* the edits, and the moves on edges, of one function */
constexpr uint32_t edits_most = uint32_t{1} << 26;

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
struct AllocArrays {
    bool init;
    /* per value */
    uint64_t *
        uw; /* per value: its uses outside cold blocks by loop depth 0..3 (a byte each, saturating); in the upper four bytes those in blocks that run on every round of their loop */
    uint32_t *nu, *lend, *endp, *hint, *lastpos, *slot, *mark, *estamp, *dmark,
        *wi, *wd, *block_of; /* block_of: alloc_value_block */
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
    /* per loop and class: the most values live at once in it, and in those of its blocks that run on many
       of the rounds */
    uint32_t *maxp, *often_live;
    uint32_t *lendpos, *lhead, *tend, *tendb, *tbeg, *apre, *tendi, *tendib;
    /* sweep 6 */
    uint32_t *ent_off, *ent_n, *end_off, *end_n, *pv;
    uint8_t *pr,
        *ps; /* ps: the value is in its slot too (stored on that path) */
    std::array<uint32_t, 256> regval;
    std::array<uint64_t, 2> fr;
    /* output */
    uint8_t *opr, *ssz;
    uint32_t *boff, *eidx, *send;
    std::array<uint32_t, 256> cfirst;
    vir::Edit *edit;
    vir::AllocEdge *edge;
    vir::EdgeMove *move;
    /* parallel moves */
    vir::AllocParallelMove *pm;
    uint32_t *lcnt, *lcs, *ldm, *lds, *rq, lgen;
    /* by slot size: 4, 8, 16, 32, 64 */
    std::array<std::array<uint32_t, 8>, 5> ring;
    std::array<uint32_t, 5> nring, cring;
    uint32_t sgen, mgen, bgen; /* stamps that live across functions (22.3) */
    /* per opcode: bits 0-2 the value fields a, b, c; 8: a list (vir_operand_iterator) */
    std::array<uint8_t, std::to_underlying(vir::Op::TargetFirst)> vfm;
};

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
    AllocArrays *arrays;
    /* registers regval may name: allocatable, and every fixed one seen */
    std::array<uint64_t, 2> register_mask;
    bool linear, failed;
    uint32_t save_point;    /* the save point (15.12), vir::BLOCK_NONE none */
    bool before_save_point; /* the block being assigned is in front of it */
    std::array<uint32_t, OPERANDS_MAX> operands;
    std::array<uint8_t, OPERANDS_MAX> register_bytes;
    /* step 1: operand j is 0 fixed and not placed yet, 1 placed, 2 not fixed */
    std::array<uint8_t, OPERANDS_MAX> operand_state;
    std::array<uint32_t, OPERANDS_MAX> operand_next_use;
};

#define ax (*a->arrays)

static inline bool alloc_value_is_constant(const vir::Function *f, uint32_t v)
{
    return v < f->constant_count;
}
/* the operand a two-address instruction's result replaces: its first value (an asm's `a` is its
   template) */
static inline uint32_t alloc_tied_operand(const vir::Function *f,
                                          const vir::Insn &in)
{
    if (in.op != vir::Op::Asm)
        return in.a;
    return f->extra[in.b + 3 + f->extra[in.b]];
}
static inline uint32_t alloc_value_class(const vir::Function *f, uint32_t v)
{
    return vir::register_class(f->insns[v].type);
}
static inline uint32_t alloc_block_last(const vir::Function *f, uint32_t b)
{
    return f->blocks[b].first + f->blocks[b].insn_count - 1;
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

/* the thread's arrays, made on first use */
AllocArrays *alloc_thread_arrays();
/* the block holding instruction v, vir::BLOCK_NONE for a constant: a table, for the liveness sweep
   asks it of each value live at each block */
void alloc_value_blocks_build(vir::Allocator *a);
static inline uint32_t alloc_value_block(const vir::Allocator *a, uint32_t v)
{
    return ax.block_of[v];
}

/* state.cpp */
VFORMAT(2, 3) bool alloc_failure_set(vir::Allocator *a, const char *fmt, ...);
uint32_t alloc_insn_operands(vir::Allocator *a, uint32_t i);

/* webs.cpp */
uint32_t alloc_web_root(const vir::Allocator *a, uint32_t v);
void alloc_webs_build(vir::Allocator *a);
bool alloc_value_is_live_in_loop(const vir::Allocator *a, uint32_t v,
                                 uint32_t pos);
void alloc_webs_loops_trim(vir::Allocator *a);

/* liveness.cpp */
void alloc_loop_depths(vir::Allocator *a);
bool alloc_loop_leaves_register(const vir::Allocator *a, uint32_t l, uint32_t v,
                                uint32_t r);
bool alloc_runs_often(const vir::Allocator *a, uint32_t b, uint32_t l);
bool alloc_liveness_sweep(vir::Allocator *a);

/* registers.cpp */
uint32_t alloc_stamp_next(vir::Allocator *a);
void alloc_edit_add(vir::Allocator *a, uint32_t pos, uint32_t kind,
                    uint32_t dst, uint32_t src, uint32_t v);
void alloc_spill_slot_assign(vir::Allocator *a, uint32_t v);
void alloc_register_evict(vir::Allocator *a, uint32_t r, uint32_t pos);
uint64_t alloc_loop_uses(const vir::Allocator *a, uint32_t v, uint32_t dep,
                         bool every);
int alloc_mask_lowest_bit(uint64_t m);
int alloc_mask_pick(const vir::Allocator *a, uint32_t c, uint64_t m);
uint32_t alloc_hint_register(const vir::Allocator *a, uint32_t h);
int alloc_register_choose(vir::Allocator *a, uint32_t v, uint32_t c,
                          uint64_t avoid);
int alloc_register_get(vir::Allocator *a, uint32_t v, uint32_t c,
                       uint64_t avoid, uint32_t p);
bool alloc_value_fetch(vir::Allocator *a, uint32_t v, uint32_t r, uint32_t p);
void alloc_register_displace(vir::Allocator *a, uint32_t r, uint64_t *avoid,
                             uint32_t p);
void alloc_clobbers_apply(vir::Allocator *a, const vir::RegisterConstraint *fx,
                          const uint64_t *lock, const uint64_t *fixm,
                          uint32_t pos);

/* edge-moves.cpp */
void alloc_edge_conform(vir::Allocator *a, uint32_t p, uint32_t k, uint32_t b);

/* loop-entry.cpp */
void alloc_loop_values_preload(vir::Allocator *a, uint32_t b, uint32_t l,
                               uint32_t best);
void alloc_loop_fixed_leave(vir::Allocator *a, uint32_t b, uint32_t l);
bool alloc_value_goes_back(const vir::Allocator *a, uint32_t v);
void alloc_loop_room_make(vir::Allocator *a, uint32_t b, uint32_t l,
                          uint32_t c);
void alloc_loop_kept_leave(vir::Allocator *a, uint32_t b, uint32_t l,
                           uint32_t c);
void alloc_loop_call_leave(vir::Allocator *a, uint32_t b, uint32_t c);

/* block-entry.cpp */
void alloc_state_save(vir::Allocator *a, uint32_t *off, uint32_t *cnt,
                      uint32_t b);
bool alloc_value_is_live_in(vir::Allocator *a, uint32_t v, uint32_t b);
void alloc_block_enter(vir::Allocator *a, uint32_t b);

/* assignment.cpp */
bool alloc_insn_assign(vir::Allocator *a, uint32_t b, uint32_t i, bool term);

/* save-point.cpp */
uint32_t alloc_save_point_find(vir::Allocator *a, const vir::AllocOptions *opt);
uint32_t alloc_save_point_spills(vir::Allocator *a, uint32_t s);

/* spill-slots.cpp */
void alloc_spill_slots_share(vir::Allocator *a);

/* stores.cpp */
bool alloc_stores_hoist(Allocator *a);

/* early-moves.cpp */
void alloc_edge_moves_hoist(Allocator *a);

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

static inline bool alloc_web_has_member(const vir::Allocator *a, uint32_t n,
                                        uint32_t v)
{
    return ax.wi[v] < n && ax.wd[ax.wi[v]] == v;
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

static inline void alloc_register_clear(vir::Allocator *a, uint32_t r)
{
    ax.regval[r] = 0;
    ax.fr[vir::register_class_of(r)] |= 1ull << vir::register_number(r);
}

static inline bool alloc_value_is_stored(const vir::Allocator *a, uint32_t v)
{
    return ax.sst[v] == ax.bgen;
}

static inline void alloc_value_stored_mark(vir::Allocator *a, uint32_t v)
{
    ax.sst[v] = ax.bgen;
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

} // namespace vir

#endif
