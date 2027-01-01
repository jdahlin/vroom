/*
 * VIR register allocation (SPEC-vir.md 15): the target's description of its
 * registers (15.1), the allocator's output (15.2), the loop forest the
 * allocator reads (15.5), and the checker (15.11).
 *
 *   block_ranges_build(f, &lp);		// until vir_canon builds the forest (22.5)
 *   vir_alloc(f, &lp, regs, &out);	// sweeps 5 and 6; f is not changed
 *   vir_alloc_check(f, &lp, regs, &out, &msg);
 *
 * Registers are bytes: 0-63 the integer class, 64-127 the float class (bit 6
 * is the class), VIR_REGISTER_SCRATCH0/VIR_REGISTER_SCRATCH1 the scratch register of each class that X7
 * keeps out of allocation (used only by edge moves to break a cycle),
 * VIR_REGISTER_NONE no register.  A spill slot is the allocator's own (out->spill_count of
 * them, 4 or 8 bytes), not a VIR slot: it is never exposed, and lowering adds
 * them to the frame.
 *
 * Every array lives in the thread's reservations (22.2): nothing is
 * allocated per function and nothing is cleared beyond what the function
 * uses.  The output is valid until the next vir_alloc on the thread.
 */
#ifndef VCC_VIR_ALLOC_H
#define VCC_VIR_ALLOC_H

#include <array>
#include <concepts>
#include "common/literal.h"
#include "common/span.h"
#include "common/vector.h"
#include "vir/loops.h"
#include "vir/vir.h"

namespace vir
{

enum {
    VirRegisterNone = 0xff,
    VirRegisterScratch0 = 0xfe,
    VirRegisterScratch1 = 0xfd
};
/* the most value operands an instruction may have: a call of more arguments
   is refused */
inline constexpr uint32_t OPERANDS_MAX = 1024;
/* 0 integer, 1 float (not for VirRegisterNone and the scratch registers) */
constexpr uint8_t register_class_of(std::integral auto r)
{
    return (r >> 6) & 1;
}
constexpr uint8_t register_number(std::integral auto r)
{
    return r & 63;
}
constexpr uint8_t register_make(std::integral auto register_class,
                                std::integral auto number)
{
    return static_cast<uint8_t>(static_cast<unsigned>(register_class) << 6 |
                                static_cast<unsigned>(number));
}
constexpr uint8_t register_scratch(std::integral auto register_class)
{
    return register_class ? VirRegisterScratch1 : VirRegisterScratch0;
}

/* the register class of a value type: 1 for f32/f64 and vectors, 0 otherwise */
inline uint32_t register_class(vir::Type ty)
{
    return ty == vir::Type::F32 || ty == vir::Type::F64 ||
           vir::type_is_vector(ty);
}

/* ---- 15.1: what the target says about one instruction ---- */
inline constexpr uint32_t REGISTER_CONSTRAINT_MAX = 32;
enum {
    VirConstraintFlagTied =
        1, /* the result must be in the first operand's register (x86 two-address) */
    VirConstraintFlagCommutative =
        2, /* the first two operands may be swapped */
    VirConstraintFlagRestMemory =
        4, /* operands past nopnd are constants or in their spill slots (call arguments) */
    VirConstraintFlagOverChoice =
        8 /* the result is best made over the second or the third operand (x86's cmov) */
};
struct RegisterConstraint {
    uint8_t
        operand_count; /* operands described in opnd[]; the rest are unconstrained (or VIR_CONSTRAINT_FLAG_REST_MEMORY) */
    uint8_t result;    /* the result's register, VIR_REGISTER_NONE: any */
    uint8_t flags;     /* VFX_* */
    uint8_t pad;
    uint8_t operands
        [vir::
             REGISTER_CONSTRAINT_MAX]; /* per value operand (vir_operand_iterator order): its register, VIR_REGISTER_NONE: any */
    uint32_t
        mem; /* bit i: operand i may be memory or an immediate, so needs no register */
    uint64_t clobbered
        [2]; /* registers written after the operands are read (per class, bit = number) */
    uint64_t edge_clobbered
        [2]; /* written before: no operand without a fixed register may be in one */
};

inline vir::RegisterConstraint fix_none()
{
    vir::RegisterConstraint x = {};
    for (auto &operand : x.operands)
        operand = vir::VirRegisterNone;
    x.result = vir::VirRegisterNone;
    return x;
}
/* x says nothing: as fix_none made it */
inline bool fix_is_clear(const vir::RegisterConstraint *x)
{
    if (x->operand_count || x->result != vir::VirRegisterNone || x->flags ||
        x->mem || x->clobbered[0] || x->clobbered[1] || x->edge_clobbered[0] ||
        x->edge_clobbered[1])
        return false;
    for (uint8_t operand : x->operands)
        if (operand != vir::VirRegisterNone)
            return false;
    return true;
}

struct TargetRegisters {
    uint64_t alloc[2]; /* allocatable registers per class: 0 integer, 1 float */
    uint64_t callee[2]; /* callee-saved */
    /* allocatable registers that only values of 64 bytes may take (x86-64:
     * zmm16-zmm31, which narrower AVX-512 forms would need VL for) */
    uint64_t wide[2];
    /* fixed operands and clobbers of instruction v; *out is cleared (all VIR_REGISTER_NONE) by the caller */
    void (*fixed)(const vir::Function *f, uint32_t v,
                  vir::RegisterConstraint *out, void *ctx);
    void *context;
    const uint8_t *
        operand_fixes; /* per opcode: nonzero if fixed() can say anything about it (NULL: call it always) */
};

/* ---- 15.2: the output ---- */
enum {
    VirEditReload,
    VirEditRematerialize,
    VirEditMove,
    VirEditSwap,
    VirEditExchange,
    VirEditStore
};
struct Edit {     /* 12 bytes */
    uint32_t pos; /* before instruction pos (VIR_EDIT_SWAP: of it) */
    uint8_t kind, dst, src,
        dies; /* a reload that only instruction pos reads (dying_reloads_mark) */
    /* VIR_EDIT_RELOAD dst <- spill slot of v; VIR_EDIT_REMATERIALIZE dst <- constant v; VIR_EDIT_MOVE dst <- src;
					 * VIR_EDIT_STORE spill slot of v <- src (dst VIR_REGISTER_NONE) */
    uint32_t value; /* the value moved */
};

/* a location of an edge move: a register byte, or vir::LOCATION_SLOT | spill slot */
inline constexpr uint32_t LOCATION_SLOT = 0x80000000u;
struct EdgeMove { /* one step of an edge's sequenced parallel move */
    uint32_t dst,
        src; /* VIR_EDIT_MOVE dst <- src (either may be a slot); VIR_EDIT_REMATERIALIZE dst <- constant v; VIR_EDIT_EXCHANGE dst <-> src */
    uint32_t value; /* the value (for a block argument: the argument) */
    uint8_t kind;
    uint8_t pad[3];
};
struct AllocEdge {
    uint32_t from, to,
        successor_index; /* block from's successor number k (vir_operand_iterator order) */
    uint32_t first, count; /* moves [first, first+n) */
};

/* the registers around a call that saves them itself (AllocOptions::saves_registers) */
struct AllocKept {
    uint32_t call; /* the instruction */
    std::array<uint64_t, 2>
        live; /* the caller-saved registers with a value that lives on, per class */
};

struct AllocStatistics {
    uint32_t spills; /* values given a spill slot */
    uint32_t reloads, remats, moves, swaps, stores; /* edits inside blocks */
    uint32_t edge_moves, edge_reloads, edge_rematerializations, edge_stores,
        edges,
        exchanges;  /* edge moves: register, reload, rematerialize, to a slot */
    uint32_t slots; /* spill slots after sharing */
    uint32_t callee; /* callee-saved registers used */
    uint32_t linear; /* 1: the live-in pool overflowed (15.5 linear mode) */
    uint32_t pool;   /* words of the live-in pool used */
};

struct AllocOut {
    uint32_t *slot; /* per value: its spill slot, vir::BLOCK_NONE none */
    uint8_t *
        spill_defined; /* per value with a slot: 1 stored at its definition (a bparam: at its block's
				 * top); 0 the slot is written by VIR_EDIT_STORE edits and edge moves on the paths
				 * that read it (a value out of its register is always in its slot) */
    uint8_t *
        operand_registers; /* per value operand, then the result, in block and operand order (bparams: at the block's top) */
    uint32_t operand_register_count;
    uint32_t *
        block_offsets; /* per block: offset into opr (boff[0..nblk]), then into edit (boff[nblk+1+b], to [2*nblk+1]) */
    vir::Edit *edit;
    uint32_t edit_count;
    vir::AllocEdge *edge;
    uint32_t edge_count;
    vir::EdgeMove *move;
    uint32_t move_count;
    uint32_t *
        edge_indices; /* per successor (soff[b] + k): its vir_alloc_edge, vir::BLOCK_NONE none */
    uint32_t *slot_offsets; /* successor offsets per block, nblk+1 */
    uint8_t *slot_sizes;    /* per spill slot: 4, 8 or 16 (a vector) */
    uint32_t spill_count;
    uint64_t callee[2]; /* callee-saved registers used */
    uint32_t *
        callee_first; /* per register byte (0-127): the first block that writes it */
    uint32_t
        save_point; /* shrink-wrapping (15.12): the block in front of which the frame is set up; the
				 * blocks it does not dominate were given no callee-saved register when one
				 * could be avoided.  vir::BLOCK_NONE: none (the function's entry) */
    vir::AllocKept *kept; /* the calls that save registers, by instruction */
    uint32_t kept_count;
    vir::AllocStatistics statistics;
    char error_message[160]; /* why vir_alloc returned false */
};

/* the registers that call i saves itself, null: it does not */
const AllocKept *alloc_kept_find(const AllocOut *out, uint32_t i);

/* tuning and tests */
struct AllocOptions {
    uint64_t pool; /* live-in pool limit in words (0: the reservation) */
    bool
        private_spills; /* a resumed call can observe a spill after its ordinary live range */
    bool shrink; /* look for a save point (15.12) */
    bool
        shrink_spills; /* with shrink: again when the values are placed, for what only spills and saved registers need */
    const uint8_t *
        no_frame; /* with shrink, per instruction: a call that needs no frame (a sibling call); or NULL */
    uint8_t *
        saves_registers; /* with shrink, per instruction: a call around which the lowering can save the
				 * registers of AllocOut::kept (15.16).  The allocator clears those that a frame made for
				 * other instructions serves; of the others the target names no clobbers.  Or NULL */
    /* Optional diagnostic observer, never consulted by allocation policy. v=0 is
	 * the block's selected predecessor; other records describe entry values.
	 * Slots are reported by the final output, after slot sharing. */
    void (*entry)(void *context, uint32_t block, uint32_t predecessor,
                  uint32_t v, uint8_t reg, bool stored, const char *decision);
    void *entry_context;
};

bool alloc(vir::Function *f, const vir::Loops *lp,
           const vir::TargetRegisters *rg, const vir::AllocOptions *opt,
           vir::AllocOut *out);
/* 15.14: `dies` of f's reloads, for a target whose instructions read memory */
void dying_reloads_mark(vir::Function *f, vir::AllocOut *out);
/* 15.11: 0 when every operand reads its own value on every path; else the number of
 * failures, the first few described in msg */
/* returns_twice: the function calls a returns-twice function (or has a setjmp
 * instruction); then no two values may share a spill slot, since the resumed
 * call reads any of them after its ordinary live range */
uint32_t alloc_check(vir::Function *f, const vir::TargetRegisters *rg,
                     const vir::AllocOut *out, common::Buffer *msg,
                     bool returns_twice);
/* the checker's walk (15.11) told to an observer: the state of every location (state[r] for
 * register byte r, state[256 + s] for spill slot s: the value it holds, 0 none) at three points
 * of each instruction i that is not a parameter: before its edits, at the instruction itself
 * (after them) and after it (its clobbers and result; for a terminator, before the edges'
 * moves).  Blocks in index order, each block's points in order, from the fixed point's entry
 * states (PLAN-debuginfo D5c).  `writes` are the changes to the state since the block's last
 * point, in order, one location perhaps more than once; at a block's first point they say
 * nothing, and the state is to be read as a whole */
enum class ObservePoint : uint32_t { BeforeEdits, Instruction, After };
struct AllocWrite {
    uint32_t location;
    uint32_t before; /* the value it held until this write */
};
struct AllocObserver {
    void (*point)(void *context, uint32_t block, uint32_t insn,
                  vir::ObservePoint k, const uint32_t *state,
                  common::VspanRange<const vir::AllocWrite> writes);
    void *context;
};
void alloc_observe(vir::Function *f, const vir::TargetRegisters *rg,
                   const vir::AllocOut *out,
                   const vir::AllocObserver *observer);

/* PLAN-debuginfo D5c: where each source variable's value is after allocation.  A run is a
 * variable's location from point `start` to `end` (a point: insn << 2 | k, k an ObservePoint),
 * both in one block; the debug value `record` (an index into f->debug_values) gave it */
enum class DebugLocation : uint8_t {
    Register, /* number: a register byte */
    Spill,    /* number: a spill slot */
    Frame,    /* number: a VIR slot (a memory record: the variable is there) */
    Constant  /* the record's constant, or its value number (a constant) */
};
struct DebugRun {
    uint32_t start, end;
    uint32_t variable, record;
    uint32_t number;
    vir::DebugLocation kind;
};
struct DebugLocations {
    common::vector<vir::DebugRun> runs; /* by block, then start */
};
void debug_locations_build(vir::Function *f, const vir::TargetRegisters *regs,
                           const vir::AllocOut *out, vir::DebugLocations *d);
void debug_locations_free(vir::DebugLocations *d);

/* the function with the allocation as comments, and a counter line */
void alloc_print(common::Buffer *b, const vir::Unit *u, vir::Function *f,
                 const vir::Loops *lp, const vir::AllocOut *out);
void alloc_register_name(char *o, uint32_t r); /* r3, f1, s0/s1 (scratch), - */

} // namespace vir
#endif
