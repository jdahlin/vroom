/*
 * builder.cppm: what the files of codegen/vir/ share: the state of a function's compilation through VIR
 * (VirbuildContext: the function, its allocation, the lowerings' buffers), the descriptors of an asm statement's
 * operands, the pass table's row and the lowering driver.  The functions are built by gen::FunctionBuilder
 * (codegen/gen/).  What a pass or a lowering cannot do ends the function with virbuild_fail, which jumps to
 * virbuild_function_try (build-attempt.cpp).
 */
module;

#include <algorithm>
#include <stdint.h>
#include "common/attributes.h"

module codegen:builder;

import :internal;

extern "C++" {
/* The VIR builder's state (codegen/vir/): one per ecx, reused by every function. */
namespace codegen
{

/* the program reads the floating-point exceptions, or sets the rounding */
bool virbuild_reads_floating_environment(const CodegenContext *e);

/* a parameter of the function that comes in a register (vir::VirRegisterNone's kind of byte) */
struct DebugArgument {
    uint32_t variable;
    uint8_t register_byte;
};
struct X64ArgumentPosition; /* arch/x64/vir */
struct VirbuildContext {
    common::Vscratch
        pass_scratch{}; /* reused by sequential passes on this worker */
    uint32_t
        indirect_dispatch{}; /* common predecessor for address-taken entries */
    struct IndirectTarget {
        uint32_t reference, block;
        uint32_t next = 0; /* the next one of the same place (label_places), counted from 1 */
    };
    common::vector<IndirectTarget> indirect_targets;
    /* where the names of indirect_targets go: per block, then per edge of the allocation (one with moves has a
       block of its own), the first one there, counted from 1.  Empty: no computed goto */
    common::vector<uint32_t> label_places;
    const char *failure_reason{};
    char failure_detail
        [96]; /* what a failure reason leaves out (an opcode, the allocator's message): -fvir-stats */
    vir::Function
        f{}; /* the function built (valid until the thread's next vir_function_begin) */
    /* x86 lowering buffers, reused per codegen_context */
    common::vector<int64_t> lowering_slots, lowering_spills;
    common::vector<uint8_t> lowering_uses;
    common::vector<uint8_t>
        lowering_jumps; /* x86-64: per instruction, 1: a call that is a jump */
    common::vector<bool> lowering_edge_written;
    common::vector<uint32_t> lowering_edge_labels, lowering_layout,
        lowering_labels;
    common::vector<X64ArgumentPosition>
        lowering_parameters; /* x64_vir_parameters_place's */
    vir::Loops loops{};
    vir::AllocOut allocation{};
    /* -g (PLAN-debuginfo D5c): each variable's locations after the allocation, for the
       location lists (D5d) */
    vir::DebugLocations debug_locations;
    /* D5d: the points the runs start or end at (sorted, their index the mark's id), and which
       of them the lowering marked */
    common::vector<uint32_t> debug_points;
    common::vector<DebugArgument> debug_arguments;
    common::vector<uint8_t> debug_point_done;
    common::vector<uint8_t>
        debug_folded; /* per VIR instruction, of the lowering */
    bool is_canonical{}; /* f came out of the inliner, or was reduced, in that form: the row has nothing to do */
};

inline constexpr auto VIRBUILD_BLOCK_NONE = 0xffffffffu;
/*
 * An asm statement's operands in VIR (SPEC-vir.md 8.6; arm64): each output's
 * and input's descriptor word holds its operand number in the template (bits
 * 0-7), the register the builder fixed it to (8-15: a VIR register byte;
 * VIR_REGISTER_NONE for an immediate), its kind (16-23: A64_ASM_OPERAND_*),
 * and VIR_ASM_INOUT for the input that carries an in-out output's value.  The
 * list ends with two words: the integer and the float registers it
 * clobbers, its outputs' among them.  assembly-code.cpp
 * (virbuild_asm_operands_append) makes the list from the descriptors and values it
 * collects.
 */
inline constexpr uint32_t VIR_ASM_INOUT = 1u << 24;
/* an asm instruction's `a`: no asm statement but a builtin's code.  x86-64: X86StencilCode's
   number in the other bits, the block's address and the constants the inputs.  WebAssembly: the
   type of the pointer that __builtin_wasm_test_function_pointer_signature tests */
inline constexpr uint32_t VIR_ASM_STENCIL = 1u << 31;
/* an SVE operand (A64_ASM_OPERAND_SVE, its address in the register): its z
   or p register's number, VIR_ASM_SVE_PREDICATE for a p, and whether the
   lowering loads it before the template (VIR_ASM_SVE_READ) and stores it
   after (VIR_ASM_INOUT) */
inline constexpr uint32_t VIR_ASM_SVE_PREDICATE = 1u << 25;
inline constexpr uint32_t VIR_ASM_SVE_READ = 1u << 26;
/* an x87 operand (A64_ASM_OPERAND_X87, its address in the register): in
   st(1) ("u") rather than st(0), read (VIR_ASM_SVE_READ: loaded before the
   template), written (VIR_ASM_INOUT: stored after), its size (4, 8, 10);
   VIR_ASM_X87_KEPT: an "f" input in st(0), which an output in st(0) does not
   replace (clang: the asm pushes the output above it) */
inline constexpr uint32_t VIR_ASM_X87_ST1 = 1u << 25;
inline constexpr uint32_t VIR_ASM_X87_KEPT = 1u << 31;
inline uint32_t vir_asm_x87_size(uint32_t d)
{
    return d >> 27 & 0xf;
}
inline uint32_t vir_asm_sve_number(uint32_t d)
{
    return d >> 27;
}
/* a register operand whose real register (bits 27-31) the allocator may not
   hold, the lowering's scratch or the frame's: its descriptor's register is
   a stand-in, moved to the real one before the template when it is read and
   from it after when it is written; the asm clobbers the real one */
inline constexpr uint32_t VIR_ASM_STAND_IN = 1u << 25;
/* an immediate operand (A64_ASM_OPERAND_IMMEDIATE) whose value may still be none: it is looked at when its
   code is made (late-errors.cpp), which takes the width of its type from bits 26-28: 0 a bool, else the
   log2 of its bytes, plus 1 */
inline constexpr uint32_t VIR_ASM_OPEN = 1u << 25;
inline uint32_t vir_asm_open_width(uint32_t d)
{
    const uint32_t code = d >> 26 & 7;
    if (!code)
        return 1;
    return 4u << code;
}
/* a vector register operand (arm64) whose register the allocator chooses: the descriptor has none
   (VIR_REGISTER_NONE), the template names the one it got */
inline constexpr uint32_t VIR_ASM_ANY_REGISTER = 1u << 26;
inline uint32_t vir_asm_descriptor(uint32_t index, uint32_t reg, uint32_t kind)
{
    return index | reg << 8 | kind << 16;
}
inline uint32_t vir_asm_descriptor_index(uint32_t d)
{
    return d & 0xff;
}
inline uint8_t vir_asm_descriptor_register(uint32_t d)
{
    return static_cast<uint8_t>(d >> 8);
}
inline uint32_t vir_asm_descriptor_kind(uint32_t d)
{
    return d >> 16 & 0xff;
}
inline bool vir_asm_register_is_any(uint32_t d)
{
    return vir_asm_descriptor_kind(d) == A64AsmOperandVectorRegister &&
           (d & VIR_ASM_ANY_REGISTER) &&
           vir_asm_descriptor_register(d) == vir::VirRegisterNone;
}
/* the number of the register the template names for descriptor d's operand */
inline uint8_t vir_asm_template_register(uint32_t d)
{
    if ((vir_asm_descriptor_kind(d) == A64AsmOperandRegister ||
         vir_asm_descriptor_kind(d) == A64AsmOperandVectorRegister) &&
        (d & VIR_ASM_STAND_IN))
        return static_cast<uint8_t>(d >> 27);
    return vir::register_number(vir_asm_descriptor_register(d));
}
inline bool vir_asm_has_stand_in(uint32_t d)
{
    return vir_asm_template_register(d) !=
           vir::register_number(vir_asm_descriptor_register(d));
}
/* the fixed register of output k of asm instruction in */
uint8_t vir_asm_output_register(const vir::Function *f,
                                      const vir::Insn *in, uint32_t k);
/* the asm's fixed operands and clobbers, for a lowering's fixed-register hook */
void vir_asm_fixed_get(const vir::Function *f, const vir::Insn *in,
                             vir::RegisterConstraint *x);

/* what the files share (each defined in the file named) */
/* builder.cpp */
void *virbuild_pass_scratch_get(CodegenContext *e, uint64_t bytes);
VirbuildContext *virbuild_context_get(CodegenContext *e);
VNORETURN VCOLD void virbuild_fail(CodegenContext *e, const char *why);
void indirect_target_add(CodegenContext *e, uint32_t ref, uint32_t block);

struct VirbuildLowering;
/* D5c: with -g, V->debug_locations from the allocation (a lowering calls it once it is checked) */
void debug_locations_build(CodegenContext *e, vir::Function *f,
                                 const vir::TargetRegisters *regs, uint32_t s);
/* D5d: the lowering's driver marks the points (builder.cppm): mark the target's function
   that adds a mark at its next record */
void debug_points_lower(CodegenContext *e, VirbuildLowering *d,
                              void (*mark)(CodegenContext *, uint32_t),
                              const uint32_t *record_count);
/* D5d, after the body is lowered: the runs whose two ends were marked as the frame's ranges
   (slot and spill offsets as the named locals have them; dwarf_register: a register byte's
   DWARF number, -1 none) */
void debug_ranges_make(CodegenContext *e, const vir::Function *f,
                             const int64_t *slot_offsets,
                             const int64_t *spill_offsets,
                             int (*dwarf_register)(uint8_t));

/* (Windows x64 is x86-64 Linux's code generator) */
vir::Target virbuild_target(const cc::Unit *c);

bool virbuild_shift_counts_narrow(CodegenContext *e);
void virbuild_function_dump_after(
    CodegenContext *e, uint32_t i); /* -fvir-dump-after (pass-table.cpp) */

void virbuild_dump_slots_unnumber(
    CodegenContext *e); /* after the last dump of -fvir-dump-after=all */

/* build-attempt.cpp: the inline-found row, and the row of this name */
void virbuild_references_note(CodegenContext *e);
bool virbuild_pass_inline_found(CodegenContext *e);
/* the rows that code outside the table goes to, by number (pass-table.cpp) */
struct VirbuildPassRows {
    uint32_t canon, if_conversion, join_blocks;
};
extern const VirbuildPassRows virbuild_pass_rows;

/* late-errors.cpp: the row of this name */
bool virbuild_pass_late_errors(CodegenContext *e);

/* pipeline.c */
bool virbuild_function_emit(CodegenContext *e, uint32_t first_row,
                                  uint32_t end_row);


} // namespace codegen

/*
 * The lowering driver: what the
 * arm64 and the x86-64 lowering of allocated VIR do the same way, written once
 * and calling a table of the target's callbacks.  The driver walks the layout
 * (VIR's block order, loops rotated, empty blocks chased), and in each block the
 * allocator's edits by position and the instructions with their operand registers
 * and result register; it defines labels and emits an edge's block (label, moves).
 * It knows no registers, no records and no front end: a target is its callbacks.
 *
 * Differences between the two targets that are kept as they are (identical output
 * is the rule) are fields of the table with today's value per target.  They are
 * unresolved, not decided: see Q-VIRB-02.
 */

namespace codegen
{

struct VirbuildLoweringTarget {
    /* the block's per-block state is reset (arm64: the flags the next instruction reads, the block's edits) */
    void (*block_begin)(void *ctx, uint32_t b);
    /* the block's label has been defined and the block is about to be lowered from the layout (not for a copy of it, vir_layout_duplicate) */
    void (*block_enter)(void *ctx, uint32_t b);
    /* instruction i of block b; opr[k] is the register of its k-th operand (nopr of them), res that of its result (VIR_REGISTER_NONE: none) */
    void (*instruction)(void *ctx, uint32_t b, uint32_t i, const uint8_t *opr,
                        uint32_t nopr, uint8_t res);
    /* a result (or, on arm64, a block parameter) that lives in spill slot `slot` when defined: store res to it */
    void (*result_spill)(void *ctx, uint8_t res, uint32_t slot);
    /* one allocator edit; the driver walks o->edit[] by position */
    void (*edit)(void *ctx, const vir::Edit *x);
    /* the parallel moves of edge g */
    void (*edge_moves)(void *ctx, uint32_t g);
    /* define a label */
    void (*label)(void *ctx, uint32_t label);
    /* the name of an address-taken label (&&label), which a computed goto jumps to, is that of what follows */
    void (*named_label)(void *ctx, uint32_t reference);
    /* the label to come heads a loop: align it (NULL: the target does not) */
    void (*loop_align)(void *ctx);
    /* the block's last instruction is lowered (arm64: the blocks of its branches' edges follow; NULL on x86-64) */
    void (*block_end)(void *ctx, uint32_t b);
    /* the layout is made (arm64: blocks in front of the save point first; NULL on x86-64) */
    void (*order_adjust)(void *ctx);
    /* the layout is final, before the first block (arm64: d8-d15 saved; NULL on x86-64) */
    void (*body_begin)(void *ctx);
    /* the cold blocks follow, b the first (vir/layout.cpp; x86-64: the epilogue stands in front of them; NULL on
       arm64, whose returns stand where they are); false: not yet, b is in front of the save point */
    bool (*before_cold)(void *ctx, uint32_t b);
    /* block b's label comes next (x86-64: at the save point, what still runs in front of it; or NULL) */
    void (*before_label)(void *ctx, uint32_t b);
    /* after the last block of the layout (arm64: the returns in front of the save point; x86-64: all edge blocks) */
    void (*after_blocks)(void *ctx);
    /* the lowering cannot go on: does not return */
    void (*fail)(void *ctx, const char *why);
    /* differences kept as they are (unresolved, Q-VIRB-02): today's value per target */
    bool
        params_in_loop; /* x86-64: block parameters go through instruction(); arm64: result_spill(), here, in the order of the operand registers */
    bool
        edits_at_block_end; /* x86-64: the edits at pos = first + n run after the last instruction; arm64: none */
    bool
        skip_multi_operands; /* arm64: a Type::Multi operand has no register and instruction() reads them from ov/opr; x86-64 rejects such functions */
};

/* the driver's inputs for one function; the target fills it, the driver reads it */
struct VirbuildLowering {
    const VirbuildLoweringTarget *target{};
    void *ctx{};
    vir::Function *f{};
    const vir::AllocOut *o{};
    const vir::Loops *lp{};
    VirbuildContext *labels{}; /* whose address-taken labels are named (label_places) */
    /* arrays of f->block_count entries the layout fills: order, position, rotation, chase; path is scratch of f->block_count, block_label is the target's */
    uint32_t *order{}, *position{}, *rotation{}, *chase{}, *path{};
    uint32_t usual{}; /* the layout: from this place in `order` on, blocks seldom reached or cold */
    const uint32_t *block_label{};
    bool
        rotate{}; /* -frotate-loops: the layout puts a loop's test at its end (else VIR's block order) */
    bool
        reorder{}; /* -freorder-blocks: what a branch seldom goes to stands behind the other blocks */
    /* skip_multi_operands: where the operands' values and registers go, and the room (arm64) */
    uint32_t *operand_value{};
    uint8_t *operand_reg{};
    uint32_t max_operands{};
    /* an instruction at which the block's lowering stops (a sibling call left the ret: arm64), none when *skip_at is 0; NULL: never */
    const uint32_t *skip_at{};
    /* -g: a line-table row at the next record, called at each block and wherever f->locations starts a run; NULL: none */
    void (*row)(CodegenContext *e, uint32_t loc){};
    CodegenContext *row_e{};
    /* -g (PLAN-debuginfo D5d): a mark (codegen::debug_mark_add) at the next record, called at
       each point (instruction << 2 | vir::ObservePoint) of points (sorted, count of them) with
       the point's index as its id, once (done: one byte per point); NULL: none */
    void (*mark)(CodegenContext *e, uint32_t id){};
    /* -g: the target's record count, and per instruction whether it is folded away */
    const uint32_t *record_count = nullptr;
    uint8_t *folded = nullptr;
    /* -g, arm64: per value, only its low half is read (a64VirContext's low32): an ext.4 to
       64 bits in its operand's register then leaves the upper half as it was */
    const uint8_t *low32 = nullptr;
    const uint32_t *points{};
    uint32_t point_count{};
    uint8_t *point_done{};
    /* the driver's: blocks being lowered inside a terminator's (a copy laid out at a jump,
       which gets no marks), and the end point a block's terminator left pending (UINT32_MAX
       none): marked where a copy starts, else after the terminator */
    mutable uint32_t mark_depth = 0, mark_pending = UINT32_MAX;
};

/* -g: the lowering made value i in the flags or in memory alone: its register is never written */
inline void virbuild_value_unwritten(const VirbuildLowering *d, uint32_t i)
{
    if (d->folded)
        d->folded[i] = 1;
}

/* the chases, the layout, then each block in it that is not chased away, then after_blocks */
void virbuild_lower_body(VirbuildLowering *d);
/* shrink-wrapping (SPEC-vir.md 15.12): the layout with the blocks in front of the save point first,
   then it and what it dominates, the prologue between them.  vir::BLOCK_NONE where that cannot be:
   from behind the save point only a block that returns may be reached in front of it */
uint32_t virbuild_save_point_order(VirbuildLowering *d, uint32_t save);
/* block b's code (its label defined by the caller): also for a copy of a block at a jump (vir_layout_duplicate) */
void virbuild_lower_block(const VirbuildLowering *d, uint32_t b);
/* an edge's block: its label, then the edge's moves (the caller ends it with a jump) */
void virbuild_lower_edge_block(const VirbuildLowering *d, uint32_t label,
                                     uint32_t g);
/* callee (a symbol's address) returns twice: setjmp and the like */
bool virbuild_call_returns_twice(CodegenContext *e,
                                       const vir::Insn *callee);
/* the preserve_none convention in a function: is it one, does it or a call in it have that convention, and has
   each such signature the registers it needs (`fits`, the target's) */
struct PreserveNoneUse {
    bool is_function = false, is_used = false, fits = true;
};
PreserveNoneUse virbuild_preserve_none_use(const vir::Function *f,
                                           bool (*fits)(const vir::Function *,
                                                        uint32_t));
/* why no call of f may be a sibling call (NULL: those in tail position can); d: one byte per
   instruction, 1 where the instruction is already known to be an address in the frame */
const char *virbuild_tail_call_reason(CodegenContext *e,
                                            const vir::Function *f, uint8_t *d);
/* the call at i, in block b, is followed only by the return of its result (ret32: of a 32-bit
   integer result's low half); tail: virbuild_tail_call_reason found nothing */
bool virbuild_call_is_sibling(CodegenContext *e, const vir::Function *f,
                                    bool ret32, bool tail, uint32_t b,
                                    uint32_t i);

} // namespace codegen

/*
 * The VIR builder's passes as one table (pass-table.c), in the order virbuild_function_emit
 * (pipeline.cpp) runs them, and -fvir-passes, the switch that times, skips
 * and checks them by name (SPEC-vir.md 16).
 */

namespace codegen
{

/* flags of a row */
enum {
    VirbuildPassFlagRequired =
        1, /* later code relies on it: -fvir-passes cannot leave it out */
    VirbuildPassFlagIfPreviousChanged =
        4, /* runs only if the last row without this flag ran and changed something */
    VirbuildPassFlagVectorGate =
        8, /* under the vectorizer's gate (-fvectorize, -fhoist-loop-constants, -mgeneral-regs-only), which
					   the pass tests itself */
    VirbuildPassFlagFixedPoint =
        16, /* run again while it changes something (virbuild_parameters_trivial_remove) */
    VirbuildPassFlagRestart =
        32, /* a change starts the table again from the row `canon` (RESTART_MAX times) */
    VirbuildPassFlagReduces =
        64, /* also run on a function before it is inlined (virbuild_functions_reduce).  What is small
                  and straight there is small in its callers; the other rows wait for the whole table */
    PassOffByDefault =
        128, /* skipped unless -fvir-passes says +NAME or only=...NAME */
    VirbuildPassFlagPassesLast =
        256, /* a conversion row: the next conditional row asks about the row before it */
    VirbuildPassFlagTargetX64 =
        512, /* a target's own pass (arch/x64/vir/): runs for x86-64 alone; the next conditional
                row asks about the row before it */
    VirbuildPassFlagTargetAsked =
        4096, /* with TargetX64: ... asks about this row all the same (elsewhere it changed
                 nothing) */
    VirbuildPassFlagBelowO2 =
        1024, /* runs at -O0 and -O1 alone (what a later row of -O2 does in full); not
                 required: -fvir-passes=-NAME leaves it out */
    VirbuildPassFlagFromO1 =
        2048, /* also runs at -O1 (not at -O0): the passes that make SSA values of the front end's
                 slots and clean them up, as clang's and GCC's -O1 do */
    VirbuildPassFlagEveryLevel =
        8192, /* runs at -O0 and -O1 too; not required: -fvir-passes=-NAME leaves it out */
    VirbuildPassFlagWithPrevious =
        16384, /* the next conditional row asks whether this row or the one before it changed
                  something: rows that clean up for one simplifier */
    VirbuildPassFlagTargetWasmSimd =
        32768, /* as TargetX64, for WebAssembly with simd128; with both, for either */
    VirbuildPassFlagsTarget = VirbuildPassFlagTargetX64 |
        VirbuildPassFlagTargetWasmSimd,
};

struct VirbuildPass {
    const char *name; /* stable; -fvir-passes and the statistics use it */
    bool (*run)(
        CodegenContext *
            e); /* returns whether it changed anything; a failure is virbuild_fail */
    uint16_t flags; /* PASS_* */
    const vir::PassInfo
        *vir; /* a VIR pass's row: its registry entry (vir/pass.h), run by
				   virbuild_pass_vir_run; run is NULL then, and the names agree */
    bool cc::Optimizations::*
        option; /* a VIR pass's -fNAME (cc::Optimizations): it runs only when that is on */
};

/* (the switch -fvir-passes fills, virbuild_pass_switch, is the code generator's: internal.cppm) */

/* pass-table.c */
const VirbuildPass *virbuild_pass_list(uint32_t *n);
bool virbuild_pass_step(CodegenContext *e, const VirbuildPass *p);
bool virbuild_pass_step_instrumented(CodegenContext *e, uint32_t i);
void virbuild_pass_note(CodegenUnit *unit, uint32_t row,
                              uint64_t instructions);
void virbuild_pass_stats_print(CodegenUnit *codegen_unit);
/* the rows of virbuild_pass_note that are not passes: the whole build (walk and passes) and the lowering, so that a pass's share of either can be computed; the
   instructions spent timing the passes inside are taken off */
constexpr uint32_t virbuild_pass_row_build(uint32_t n)
{
    return n;
}
constexpr uint32_t virbuild_pass_row_lower(uint32_t n)
{
    return n + 1;
}

/* pipeline.c */

/* arch/x64/vir/operators.cpp: the x86-operators row; whether it changed f */
bool x64_vir_operators_combine(cc::Unit *c, vir::Function *f, bool sse41,
                                     uint64_t *changes);
/* arch/x64/vir/vector-elements.cpp: the x86-vector-elements row; the loads replaced */
uint32_t x64_vir_vector_elements_build(vir::Function *f);
/* arch/x64/vir/wide-lanes.cpp: a lane operation on a ymm or zmm register */
bool x64_wide_operation(const vir::LaneRequest &request,
                        vir::WideOperation *out);
/* arch/x64/vir/population.cpp: the x86-population row; whether it changed f */
bool x64_vir_population_expand(vir::Function *f);
/* arch/wasm/vir/operators.cpp: the wasm-operators row; whether it changed f */
bool wasm_vir_operators_combine(vir::Function *f, uint64_t *changes);
} // namespace codegen

/* What the simplifier on VIR (vir/pass/simplify.cpp) asks the compiler (simplify.cpp). */
namespace codegen
{

/* vir::PassContext::symbol_size, of a cc::Unit */
uint64_t virbuild_symbol_size(const void *data, uint32_t ref);
vir::SimplifyHost virbuild_simplify_host(CodegenContext *e);
/* the function's calls that write nothing are marked `pure` or `const` */
void virbuild_calls_note_purity(CodegenContext *e);
/* reference is an object whose data never change and are known here */
bool virbuild_is_constant_object(const cc::Unit *c, uint32_t reference);
bool virbuild_has_known_data(const CodegenContext *e, uint32_t reference);

} // namespace codegen

} // extern "C++"
