/*
 * vcc code generator: the AST walker (layer 1) and the
 * lowering interface it calls (layer 2).
 *
 * The walker makes the decisions at C level, once for every target that uses
 * it: what a node means, constant folding of the values it builds, frame
 * slots for locals, labels and the loop stack, the call sequence, switch
 * strategy.  What an operation becomes is the target's: every call into it
 * goes through Target::op_name (target.h), x64_name (arch/x64/codegen/) for one
 * target and virbuild_name, the VIR builder (codegen/vir/), for the other.
 *
 * Values are the emitter's val (constant, address, physical register);
 * lvalues its lval (frame slot, symbol, register base).  Frame slots are
 * offsets from the frame base, negative for locals.
 *
 * Part of the codegen unity TU, next to arch/a64/codegen/: every name here
 * starts with wk_ (virbuild_walk_ in the VIR instantiation).  The helpers it shares
 * with the other backends (note_ref, codegen_function_prepass_request, codegen_chunk_add, codegen_symbol_header_append,
 * codegen_symbol_is_local_variable, ...) are in codegen/ (references.c, function-output.c, ...).
 */
module;

#include <algorithm>
#include <optional>
#include <stdint.h>
#include "common/literal.h"

module codegen:walk;

import :internal;

extern "C++" {
namespace codegen
{

/*
 * An argument, parameter or result as the ABI passes it (WALK_LOWER(classify)): n
 * eightbytes of class cls[i] (WALK_ARGUMENT_INTEGER, WALK_ARGUMENT_SSE), or in memory (mem), or
 * nothing (n 0, not mem: an empty record).  Its bytes are in the frame slot
 * slot (8-byte words; a scalar extended to 64 bits).
 */
enum { WalkArgumentInteger, WalkArgumentSse };
struct WalkArgument {
    /* its pieces: eightbytes, or (piece_bytes nonzero) a homogeneous
       floating-point aggregate's members of that size (AAPCS64) */
    uint8_t eightbyte_count, classes[4], piece_bytes;
    /* x86-64: the bytes of padding before the first piece, an eightbyte of no
       class (0 or 8) */
    uint8_t padding_bytes;
    bool is_in_memory, is_x87, is_sse_up, is_vector, is_wide_record, is_unnamed;
    /* x86-64: X87 then INTEGER, in memory as an argument but in rax and rdx as
       a result */
    bool is_x87_then_integer;
    uint8_t bool_lane_count;
    /* x86-64: a result both in memory and "up" comes back in vector registers
       of this many bytes each (0: 16, xmm) */
    uint8_t split_register_bytes;
    bool is_record; /* VIR's: only the record's own bytes are in the slot */
    /* WebAssembly: a record passed as its one member, whose size is the
       piece's (a record's is its words' otherwise) */
    bool is_single_element;
    /* a vector of at most 4 bytes on Apple's arm64: 4 bytes on the stack
       (a record there takes whole words) */
    bool is_stacked_as_word;
    /* ... a vector passed as a v128 (simd128), not as two i64 */
    bool is_simd;
    /* ... an __externref_t */
    bool is_externref;
    uint32_t align;
    uint64_t size;
    int64_t slot;
    /* an in-memory result: the frame slot holding the address it is written
       at (AST_NODE_CALL_INTO), 0 for slot itself */
    int64_t destination;
}; /* x87: returned in st(0); up: one 16-byte SSE word (x86-64 SSEUP) */
/* ---------------- walker state (one per ecx) ---------------- */

inline constexpr uint32_t WALK_LOOP_MAX = 1024;
inline constexpr uint32_t WALK_CASE_MAX = 1u << 20;

struct WalkLoop {
    uint32_t break_label, continue_label;
    uint32_t cleanup_depth;
}; /* cdepth: the cleanups live at its entry */
inline constexpr uint32_t WALK_CLEANUP_MAX = 4096;
struct WalkCase {
    I128 low, high;
    uint32_t node;
};

/* an inlined call: where its returns go */
struct WalkArrayElement {
    uint32_t symbol, generation, instance;
    int64_t index;
    I128 value;
}; /* a[K] = constant (wkst.ael) */

struct WalkInlineCall {
    WalkInlineCall *outer;
    uint32_t function, end_label, instance, call;
    cc::AstQualifiedType return_type;
    int64_t
        return_slot; /* the result's slot (a value held by address: its object) */
    uint32_t return_slot_align;
    uint32_t cleanup_base; /* the cleanups live at the call */
    int vla_base;          /* caller VLA saves must outlive callee alloca */
    /* the label count while the copy is still in its entry block */
    uint32_t entry_labels;
    bool any_return,
        constant_is_ok; /* a return seen; every return so far the constant cst */
    CodegenValue constant;
    WalkArrayElement caller_array_elements
        [16]; /* the caller's known array elements at the call (restored after the copy) */
    int caller_array_element_count;
};

inline constexpr uint32_t WALK_TEMPORARY_SLOT_MAX = 1024;

struct WalkLocalSlotEntry {
    int64_t offset;
    uint32_t size, align, symbol;
};

struct WalkTemporarySlot {
    int64_t offset;
    uint32_t size, align;
};

struct WalkState {
    int const_object_probe_depth{}; /* walk_const_object_read_t asking whether a read folds: nested once at most */
    int64_t frame_offset{}; /* bytes of locals below the frame base so far */
    uint32_t frame_alignment{};
    /* Temporary slots: one handed out inside a statement is dead when the
	   statement ends (statement expressions give their value outside the
	   inner statements), so later statements reuse it.  tu: those of the
	   statements being walked (a stack, marked per statement); tf: free. */
    WalkTemporarySlot temporary_slots_in_use[WALK_TEMPORARY_SLOT_MAX]{},
        temporary_slots_free[WALK_TEMPORARY_SLOT_MAX]{};
    uint32_t temporary_slot_in_use_count{}, temporary_slot_free_count{},
        statement_depth{};
    /* the locals of the inline copies being walked: free (and unbound) when
	   the copy ends; inlocal: inside a copy's parameters or body */
    WalkLocalSlotEntry local_slots[WALK_TEMPORARY_SLOT_MAX]{};
    uint32_t local_slot_count{}, inline_local_depth{};
    uint32_t label_count{}; /* local labels handed out in this function (1..) */
    uint32_t generation{}; /* bindings below are valid when their gen is this */
    uint32_t *symbol_generations{}; /* per sym */
    /* per sym: its storage went back to the free list at its block's end
       when this is gen (a block walked twice frees it once) */
    uint32_t *symbol_freed_generations{};
    int64_t *symbol_offsets{}; /* per sym: frame offset */
    uint32_t *label_generations{},
        *user_labels{}; /* per user label: local label */
    uint32_t *
        case_labels{}; /* per node (AST_NODE_CASE/AST_NODE_DEFAULT): local label, valid when cgen == gen */
    uint32_t *case_generations{};
    uint32_t *vla_generations{},
        *vla_instances{}; /* per-node VLA size slot, keyed by function and inline instance */
    int64_t *vla_offsets{};
    uint32_t *
        vla_zero_generations{}; /* per sym (a VLA): its saved sp was zeroed on entry when zgen == gen */
    WalkLoop loop[WALK_LOOP_MAX]{};
    int loop_count{};
    WalkCase *cases{};
    uint32_t case_count{};
    uint32_t return_label{};
    cc::AstQualifiedType return_type{};
    WalkArgument return_record{}; /* a record result: as the ABI returns it */
    uint32_t function_symbol{};
    common::vector<uint32_t>
        cleanups; /* variables with __attribute__((cleanup)) in scope, innermost last (no limit: a fold's temporaries) */
    uint32_t
        eh_cleanup_limit{}; /* while cleanup k runs on the normal path: k (its calls are covered by those below) */
    uint32_t vla
        [WALK_CLEANUP_MAX]{}; /* active VLA restore points, lowered by explicit alloca */
    int vla_count{};
    /* the cleanup scopes as a tree (wk_scan): node k (1..) is a cleanup variable and the one
	   enclosing it; per sym its node, per user label the innermost node in scope there */
    struct CleanupNode {
        uint32_t symbol, parent;
    };
    common::vector<CleanupNode>
        cleanup_nodes; /* node k at k - 1, by the scan (one per declaration: no limit) */
    /* C++ exceptions (options->eh, x86-64): each call's bounds and the innermost cleanup node live there (0: none),
	   marks .Lvcceh<fn>_<n> (X64_OP_EHMARK); the landing pads' marks per node; eh_fn: this function has a table */
    struct WalkEhSite {
        uint32_t cs_start, cs_end,
            node; /* the call-site record's range, as labels */
    };
    common::vector<WalkEhSite>
        eh_sites; /* every call of a function with a table has one */
    uint32_t eh_marks{}, eh_term{};
    common::vector<uint32_t> eh_pad; /* per node (VIR: per block) */
    uint8_t eh_fn{}, eh_in_pads{};
    common::vector<uint32_t>
        eh_action; /* VIR's lowering: per landing pad node (per block, as eh_pad), its call site action (eh_vir) */
    uint8_t eh_vir{};
    CodegenEhLsda
        eh_lsda{}; /* the catch types and actions (codegen/eh-table.cpp) */
    uint8_t *
        eh_seen{}; /* the printer: per mark, written (passes after the walker may delete a call; calloc'ed) */
    uint32_t *cleanup_symbol_nodes{}, *cleanup_symbol_generations{},
        *label_cleanup_nodes{}, *label_cleanup_generations{};
    /* Constants for locals or parameters never written, bound per sym when kgen == gen. */
    uint32_t *constant_generations{};
    CodegenValue *constant_values{};
    /* locals never written whose initializer was a constant only once generated (an inlined call's result,
       float a = move(1)): __builtin_constant_p's 1, as clang's optimizer folds it; kgen == gen */
    uint32_t *constant_p_generations{};
    /* inlining: the copy being generated (0: the function itself), labels per copy */
    uint32_t instance{}, instance_count{}, *label_instances{},
        *case_instances{};
    WalkInlineCall *
        inline_call{}; /* the innermost inlined call, NULL in the function itself */
    int depth{};
    bool
        condition_jumped{}; /* walk_condition_emit jumped whatever the condition (AST_NODE_IF: the branch it skips is dead) */
    std::optional<bool> condition_expected; /* __builtin_expect's word on the
        condition walk_condition_emit is asked for next; it takes it */
    /* a[K] = constant for local arrays used only as a[CONST] (no CODEGEN_SYMBOL_ARRAY_ESCAPES): straight-line
	   code only (a label drops them all), as arm64's ael */
    WalkArrayElement array_elements[16]{};
    int array_element_count{};
    /* a parameter of an inlined copy that is written later, bound to its constant argument
	   until its first write or a label: only an asm "i" operand reads it (rip_rel_ptr) */
    struct {
        uint32_t symbol, generation, instance;
        CodegenValue value;
    } parameter_constants[16]{};
    int parameter_constant_count{};
    /* -fstack-protector*: the canary's slot (made first: above every local), and whether this
	   function needs it (vir::needs_canary) */
    int32_t canary{};
    /* a switch on a constant: only its selected case's label is placed (swon, swsel) */
    bool switch_is_constant{};
    uint32_t switch_selected_case{};
    bool stack_pointer_needed{};
};

/* Frame storage given back (a statement's temporaries, an inline copy's
   locals, a block's locals at the block's end): ranges [offset, offset +
   size) below the frame base, merged with their neighbours. */
inline void walk_slot_free_give(WalkState *state, int64_t offset,
                                       uint64_t size)
{
    if (!size)
        return;
    for (bool merged = true; merged;) {
        merged = false;
        for (uint32_t i = 0; i < state->temporary_slot_free_count; i++) {
            WalkTemporarySlot f = state->temporary_slots_free[i];

            if (f.offset + static_cast<int64_t>(f.size) == offset)
                offset = f.offset;
            else if (offset + static_cast<int64_t>(size) != f.offset)
                continue;
            size += f.size;
            state->temporary_slots_free[i] =
                state->temporary_slots_free[--state->temporary_slot_free_count];
            merged = true;
            break;
        }
    }
    if (state->temporary_slot_free_count < WALK_TEMPORARY_SLOT_MAX &&
        size <= UINT32_MAX)
        state->temporary_slots_free[state->temporary_slot_free_count++] =
            VCC_LITERAL(struct WalkTemporarySlot, offset,
                        static_cast<uint32_t>(size), 1);
}

/* size bytes aligned to align from the free ranges: the smallest range they
   fit in, its rest given back; false when none fits */
inline bool walk_slot_free_take(WalkState *state, uint64_t size,
                                       uint32_t align, int64_t *offset)
{
    uint32_t best = UINT32_MAX;
    int64_t best_start = 0;

    align = std::max<uint32_t>(align, 1);
    for (uint32_t i = 0; i < state->temporary_slot_free_count; i++) {
        WalkTemporarySlot f = state->temporary_slots_free[i];
        /* offsets are negative: round up toward the frame base */
        int64_t start = f.offset & ~static_cast<int64_t>(align - 1);

        if (start < f.offset)
            start += align;
        if (start + static_cast<int64_t>(size) >
            f.offset + static_cast<int64_t>(f.size))
            continue;
        if (best == UINT32_MAX ||
            f.size < state->temporary_slots_free[best].size) {
            best = i;
            best_start = start;
        }
    }
    if (best == UINT32_MAX)
        return false;
    WalkTemporarySlot f = state->temporary_slots_free[best];

    state->temporary_slots_free[best] =
        state->temporary_slots_free[--state->temporary_slot_free_count];
    walk_slot_free_give(state, f.offset,
                        static_cast<uint64_t>(best_start - f.offset));
    walk_slot_free_give(
        state, best_start + static_cast<int64_t>(size),
        static_cast<uint64_t>(f.offset + static_cast<int64_t>(f.size) -
                              best_start - static_cast<int64_t>(size)));
    common::keep_max(state->frame_alignment, align);
    *offset = best_start;
    return true;
}

/* x86-64: the calling convention of the call, function or va_list the next WALK_LOWER(classify), WALK_LOWER(call),
   WALK_LOWER(params), WALK_LOWER(variadic_start) or WALK_LOWER(variadic_next) is for (e->msabi; PLAN-win64.md WIN2): fty a function
   type or a pointer to one, 0 the target's own (library helpers).  Set right before each: the
   evaluation of an argument may make other calls in between.  (em_: one copy for both walkers) */
inline void em_abi(CodegenContext *e, cc::AstQualifiedType fty)
{
    e->msabi = target_is_x64(e->compile_context) &&
               (fty ? cc::func_abi(e->compile_context, fty) == cc::FunctionAbi::Ms
                    : target_is_win64(e->compile_context));
    e->preserves_none = fty && cc::func_abi(e->compile_context, fty) ==
                                   cc::FunctionAbi::PreserveNone;
}

/* for the scope of one copy: which of its sides is a volatile object, beside what an
   enclosing scope says */
class WalkVolatileCopy
{
  public:
    WalkVolatileCopy(CodegenContext *e, bool reads, bool writes)
        : context(e), saved_reads(e->copy_reads_volatile),
          saved_writes(e->copy_writes_volatile)
    {
        e->copy_reads_volatile = saved_reads || reads;
        e->copy_writes_volatile = saved_writes || writes;
    }
    ~WalkVolatileCopy()
    {
        context->copy_reads_volatile = saved_reads;
        context->copy_writes_volatile = saved_writes;
    }
    WalkVolatileCopy(const WalkVolatileCopy &) = delete;
    WalkVolatileCopy &operator=(const WalkVolatileCopy &) = delete;

  private:
    CodegenContext *context;
    bool saved_reads, saved_writes;
};

/* whether expression n, whose value is passed by its address, is a volatile object */
bool walk_volatile_object(cc::Unit *c, uint32_t n);

enum { WalkFloatCompareUnordered = 0x10000, WalkFloatCompareOrderedNotEqual };
/* with an operator: isless and its like, which a quiet NaN raises nothing in */
inline constexpr int WalkFloatCompareQuiet = 0x20000;
enum {
    WalkAtomicLoad,
    WalkAtomicStore,
    WalkAtomicExchange,
    WalkAtomicAdd,
    WalkAtomicCompareExchange,
    WalkAtomicFence
};
enum {
    WalkSlotTemporary,
    WalkSlotLocal,
    WalkSlotParameter,
    WalkSlotFunction
}; /* WALK_SLOT_FUNCTION: lives for the whole function */
} // namespace codegen

/* the prototypes: again for every instantiation of the walker (proto.h has no guard) */
#include "proto.h"
#include "lowering.h"
#include "target.h"

} // extern "C++"
