/* The simplifier's shared types and what its files share (rules.c, value-numbering.c, load-forwarding.c, simplify.c). */
#ifndef VCC_CODEGEN_VIR_SIMPLIFY_H
#define VCC_CODEGEN_VIR_SIMPLIFY_H
#include "preir.h"
#include "vir/pass.h"

/* ---------------- simplification ----------------
 *
 * The walker's output, instruction by instruction, carries what its direct target folds as it
 * emits: extensions of values already extended, a truncation of a widening, x * 1, a chain of
 * constant offsets, the same address computed again, the same byte loaded again.  One walk
 * over the dominator tree rewrites each instruction (virbuild_insn_simplify) and then looks it up: a pure
 * one among the block's earlier ones, a load among those of the block and of the blocks that
 * lead to it alone (a block with one predecessor continues its memory state; anything that
 * may write memory starts a new one, and a store remembers its value for a load of the same
 * address and type).  Constants are numbered first: the walker makes one per use.  What
 * nothing uses any more goes at the end. */

struct VirbuildValueEntry {
    vir::Op opcode;
    vir::Type type;
    uint32_t flags, a, b, c, generation, value;
    bool
        far_load; /* virbuild_far_load_find's key for the bytes at an address */
    uint32_t
        source; /* far_load: the load that read value, or the store that wrote it (not
                        part of the key) */
}; /* (key) -> value */

struct VirbuildSimplifyState {
    uint32_t *
        stack; /* shared by passes over loops, dominators and dead instructions */
    uint32_t *use_counts,
        constant_start; /* uses per value; values from n0 on are the pass's constants */
    uint32_t *value_table; /* pure instructions and loads of the dominators, by
                              content: an entry's index + 1 (0: empty) */
    uint32_t value_table_mask;
    VirbuildValueEntry *value_entries; /* the entries, in the order they were
                                            added (removed last first) */
    uint32_t value_entry_count,
        value_pending_slot; /* a missed lookup's slot, until it is added */

    /* adds t, the entry the last lookup missed with, logged to be undone */
    void value_add(const VirbuildValueEntry *t)
    {
        if (t != &value_entries[value_entry_count])
            VBUG("value_add: not the entry of the last miss");
        value_table[value_pending_slot] = ++value_entry_count;
        table_log[table_log_count++] = value_pending_slot;
    }
    uint32_t *table_log,
        table_log_count; /* ... the entries added, in order (undone leaving a block) */
    uint32_t *constant_table, constant_table_mask,
        constant_entry_count; /* constants: value + 1 */
    uint32_t memory_generation, block_generations,
        *end_generations; /* the memory state loads are keyed by; per block at its end */
    uint32_t
        block; /* the default generation for pure instructions: one kept live into other
				 * blocks costs a register more often than it saves an instruction */
    uint32_t *immediate_dominators, *dominator_first_child,
        *dominator_next_sibling; /* the dominator tree */
    uint32_t undefined_values[vir::type_count];
    /* loads across blocks (virbuild_far_load_find): positions in reverse postorder, what may write, the loops */
    uint32_t *positions; /* per value below n0: its position (0: none) */
    uint32_t *writers,
        writer_count; /* the instructions that may write memory, by position */
    uint32_t *reverse_postorder_index,
        *block_end_positions; /* per block: its reverse-postorder index; the position of its end */
    uint32_t *
        loop_innermost; /* per index: its innermost loop, VIRBUILD_BLOCK_NONE none */
    uint32_t *loop_start, *loop_end,
        *loop_parent; /* per loop: first and last index, the loop round it */
    uint8_t
        *loop_is_merged; /* ... made of retreating edges to different blocks */
};

struct VirbuildAddress {
    uint32_t base;
    bool slot;
    int64_t off;
};

#define VIRBUILD_FAR_LOAD_OFFSET_MAX                                           \
    ((int64_t)1 << 40) /* offsets beyond are not compared */
inline constexpr auto VIRBUILD_FAR_LOAD_WRITERS_MAX =
    32; /* writers looked at per load */

/* rules.c */
VPRIV void virbuild_use_count_increment(VirbuildContext *V,
                                        VirbuildSimplifyState *S, uint32_t v);
VPRIV void virbuild_use_count_decrement(VirbuildContext *V,
                                        VirbuildSimplifyState *S, uint32_t v);
VPRIV bool virbuild_value_integer_constant(const VirbuildContext *V, uint32_t v,
                                           int64_t *k);
VPRIV uint32_t virbuild_simplify_undefined_value(CodegenContext *e,
                                                 VirbuildSimplifyState *S,
                                                 vir::Type ty);
VPRIV bool virbuild_insn_simplify(CodegenContext *e, VirbuildSimplifyState *S,
                                  uint32_t q, uint32_t *r);
VPRIV bool virbuild_opcode_is_commutative(vir::Op op);

/* value-numbering.c */
VPRIV VirbuildValueEntry *
virbuild_value_table_lookup(VirbuildSimplifyState *S,
                            const VirbuildValueEntry *x);
VPRIV void virbuild_block_values_number(CodegenContext *e,
                                        VirbuildSimplifyState *S_, uint32_t b);

/* load-forwarding.c */
VPRIV void virbuild_address_decompose(VirbuildContext *V, uint32_t a,
                                      VirbuildAddress *A);
VPRIV void virbuild_far_load_init(CodegenContext *e, VirbuildSimplifyState *S);
VPRIV VirbuildValueEntry *
virbuild_far_load_find(VirbuildContext *V, VirbuildSimplifyState *S, uint32_t q,
                       const VirbuildAddress *A, bool *ok);

/* cfg.c */
VPRIV void virbuild_block_dominators_compute(CodegenContext *e,
                                             VirbuildSimplifyState *S);

/* simplify.c */
VPRIV void virbuild_function_simplify(CodegenContext *e);
namespace codegen
{
VPRIV vir::SimplifyHost virbuild_simplify_host(CodegenContext *e);
} // namespace codegen

#endif
