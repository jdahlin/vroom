/*
 * The VIR builder: the walker's lowering interface (codegen/walk/proto.h) as a
 * virtual target, virbuild_ (SPEC-vir.md section 19, PLAN-vir.md V2).  The walker
 * is instantiated against it (virbuild_walk_target); what it builds is
 * a function in VIR, handed to vir_canon and from there to the allocator and
 * a real target's lowering (codegen/vir/a64.c).
 *
 * The walker's registers are names (X9): 0-191 integer, 192-254 float, 255
 * the result.  A name, and every local the walker gives us (virbuild_local, X3),
 * is a variable; reads and writes go through Braun et al.'s construction
 * ("Simple and Efficient Construction of SSA Form", CC 2013) on a pre-IR of
 * our own: every block is unsealed until the walk is done, a read with no
 * definition in its block makes a placeholder parameter, and at the end the
 * blocks are sealed in order and trivial parameters removed.  Then the
 * function is emitted into VIR in reverse postorder.
 *
 * A value in a name has the type of the operation that made it.  An i32
 * value stands for a register whose upper half is zero (the walker's x86
 * model: a 32-bit operation zero-extends), so widening one is a zero
 * extension; signed narrow loads give i64.  Pointers are ptr; arithmetic on
 * them is ptradd.
 *
 * Frame slots (X2): every hand-out of a frame offset makes a slot object
 * that owns the range until the next hand-out over it.  Per block a table
 * keeps the value last stored to each slot range (X4): a load from it,
 * including a call's argument words, gets that value.  Stores to a slot
 * whose address never escapes and that no load reads any more are dropped.
 *
 * What the builder does not handle makes the function fall back to the
 * direct emitter (X8): virbuild_fail, and efatal while e->vtry is set, longjmp to
 * the walker's bail; virbuild_function_try then reports false.
 */

/* The VIR builder's state (codegen/vir/): one per ecx, reused by every function. */
#ifndef VCC_CODEGEN_VIR_PREIR_H
#define VCC_CODEGEN_VIR_PREIR_H
#include "common/scratch.h"
#include "vir/vir.h"
#include "vir/register-allocation.h"
#include "common/span.h"

struct
    virbuild_preir_insn { /* a pre-IR instruction: operands are pre-IR values, extras in virbuild_context.x */
    vir::Insn insn;
    uint32_t block;         /* its block; VIRBUILD_BLOCK_NONE for a constant */
    uint32_t next;          /* the next one in the block's list (0: last) */
    uint32_t location;      /* source location */
    uint32_t slot_plus_one; /* load, store: its frame slot + 1, 0 none */
};

struct virbuild_preir_block {
    uint32_t first_insn, last_insn;           /* instructions, in order */
    uint32_t first_parameter, last_parameter; /* parameters (Braun's phis) */
    uint32_t terminator;                      /* terminator (0: open) */
    uint32_t predecessor_first,
        predecessor_count; /* predecessors: virbuild_context.pr[pred..pred+npred), distinct */
    uint32_t final_block; /* final block id, VIRBUILD_BLOCK_NONE unreachable */
    uint8_t falls_through, is_reachable;
    uint8_t
        has_definition; /* a variable is written in it: not empty, whatever its instructions */
    uint8_t is_landing_pad; /* VIR_BLOCK_FLAG_LPAD (exceptions.cpp) */
};

struct virbuild_variable_entry {
    uint64_t key;
    uint32_t value, generation;
}; /* (block, variable) -> current definition */

struct virbuild_preir_slot {
    int64_t off; /* the walker's frame offset */
    uint64_t size;
    uint32_t align;
    uint8_t exposed; /* its address escaped (laddr) */
    uint32_t loads; /* loads the store table did not answer (during the walk) */
    uint8_t used;   /* a reachable load reads it (emission) */
    uint32_t final_slot; /* VIR slot id, VIRBUILD_BLOCK_NONE none yet */
    uint8_t
        is_promoted; /* promoted to variables (virbuild_slots_promote): its stores go */
    uint32_t
        incoming_object; /* SysV memory parameter: address of the caller-provided argument copy */
    uint8_t
        float32_written; /* an 8-byte slot whose last float stored was an f32 (its low 4 bytes) */
    uint8_t is_pinned; /* -O0's named local: stays in memory as written */
    uint8_t
        written_early; /* a copy into it was retargeted (aggregate-copy.cpp): it is written before the walker handed out its range */
};

#define VIRBUILD_MEMSET_LIFETIME_FLAG                                          \
    0x8000u /* a memset's flag: the start of a local's lifetime (virbuild_undecl) */
struct virbuild_store_entry {
    uint32_t slot;
    int64_t offset;
    int size;
    uint32_t v;
}; /* store table */
struct virbuild_location {
    uint32_t symbol, instance;
};

struct virbuild_context {
    virbuild_preir_insn *insns;
    uint32_t insn_count, insn_capacity;
    virbuild_preir_block *blocks;
    uint32_t block_count, block_capacity;
    uint32_t *extra;
    uint32_t extra_count, extra_capacity; /* extra words (pre-IR values) */
    virbuild_variable_entry *variable_entries;
    uint32_t variable_entry_count, variable_entry_capacity, variable_generation,
        variable_entry_allocated; /* an entry of another gen is empty (no clearing per function);
						 * hcap: the part in use, small again at each function */
    uint32_t *local_hash, local_hash_capacity,
        local_hash_allocated; /* (symbol, inlining instance) -> local + 1 */
    uint32_t *forward;
    uint32_t
        forward_capacity; /* removed parameters: the value that replaces them */
    uint32_t *labels;
    uint32_t label_capacity, label_high; /* walker label -> block */
    virbuild_preir_slot *slots;
    uint32_t slot_count, slot_capacity;
    uint32_t *active_slots;
    uint32_t active_slot_count,
        active_slot_capacity; /* slots that own their range now */
    virbuild_store_entry *stores;
    uint32_t store_count, store_capacity;
    virbuild_location *locations;
    uint32_t location_count, location_capacity;
    uint32_t
        promoted_count; /* variables of the promoted fields so far (after the locals') */
    vir::Type *variable_types;
    uint32_t variable_type_capacity; /* per local: its VIR type */
    uint8_t *variable_is_signed;
    uint32_t
        variable_is_signed_capacity; /* ... and whether it is a signed integer */
    uint32_t *predecessors;
    uint32_t predecessor_count, predecessor_capacity; /* predecessor lists */
    uint32_t *value_map;
    uint32_t value_map_capacity; /* pre-IR value -> VIR value */
    uint32_t *block_order;
    uint32_t block_order_count,
        block_order_capacity; /* blocks in emission order */
    uint32_t *block_map;
    uint32_t block_map_capacity; /* scratch */
    common::vscratch
        pass_scratch; /* reused by sequential passes on this worker */
    uint64_t live_names[3], live_float_names; /* names in use */
    uint32_t float_products
        [64]; /* per float name: the product (or its negation) the expression in hand just made, 0 none */
    vir::Type register_types
        [256]; /* per name: the type of its last write (Type::Void none), for a read in a block it was not written in */
    uint32_t
        indirect_dispatch; /* common predecessor for address-taken entries */
    struct {
        uint32_t reference, block;
    } *indirect_targets;
    uint32_t indirect_count, indirect_capacity;
    uint32_t current_block; /* the block being built */
    bool sealing;
    bool
        dominator_ssa_active; /* reads place parameters by the dominators (ssa-dominators.cpp) */
    struct virbuild_dominator_ssa *dominator_ssa;
    vir::Type result_type; /* the result's type, Type::Void none */
    uint32_t parameter_count,
        function_signature; /* the function's signature (pre extra offset) */
    const char *failure_reason;
    char failure_detail
        [96]; /* what a failure reason leaves out (an opcode, the allocator's message): -fvir-stats */
    vir::Function
        f; /* the function built (valid until the thread's next vir_function_begin) */
    int64_t *lowering_slots, *lowering_spills;
    uint8_t *lowering_uses;
    uint32_t lowering_uses_capacity;
    uint32_t *lowering_edge_labels, lowering_edge_label_capacity;
    uint32_t *lowering_layout, lowering_layout_capacity;
    uint32_t *lowering_labels, lowering_slot_capacity, lowering_spill_capacity,
        lowering_label_capacity; /* x86 lowering buffers, reused per codegen_context */
    vir::Loops loops;
    vir::AllocOut allocation;
    /* exceptions (exceptions.cpp): per walker cleanup node its landing pad, the slot of its
       variable (+1; 0 none yet) and its cleanup block in the pads, grown with the nodes and zero
       up to eh_node_count (virbuild_eh_nodes_reserve); the terminate pad; eh_used: entries to
       clear for the next function */
    uint32_t *eh_pad_blocks, *eh_node_slots, *eh_run_blocks;
    uint32_t eh_pad_block_capacity, eh_node_slot_capacity,
        eh_run_block_capacity, eh_node_count;
    uint32_t eh_terminate_block;
    bool eh_used;

    /* the block_order_count elements at block_order */
    auto block_order_range() const
    {
        return common::vspan(block_order, block_order_count);
    }

    /* the block_count elements at blocks */
    auto blocks_range() const
    {
        return common::vspan(blocks, block_count);
    }
};

inline constexpr auto VIRBUILD_REGISTER_NONE = 255;
#define VIRBUILD_EXCEPTION_VARIABLE                                            \
    263 /* a landing pad's exception, to its _Unwind_Resume */
inline constexpr auto VIRBUILD_FLOAT_REGISTER_FIRST =
    192; /* float names 192..254 */
inline constexpr auto VIRBUILD_RESULT_VARIABLE =
    255; /* the result variables: 255 + piece, 8 pieces */
inline constexpr auto VIRBUILD_JUMP_VARIABLE = 264;
#define VIRBUILD_SELECTOR_VARIABLE                                             \
    265 /* a landing pad's selector, for its catch scopes' dispatch */
#define VIRBUILD_LOCAL_VARIABLE_FIRST                                          \
    266 /* locals: VIRBUILD_LOCAL_VARIABLE_FIRST + k */
/* the locals and promoted fields a function may have as variables: a block's
   parameters (one per variable at most) stay under VIR_MAX_BPARAM; the rest
   stay in their slots */
inline constexpr uint32_t VIRBUILD_LOCAL_VARIABLE_MAX =
    VIR_MAX_BPARAM - VIRBUILD_LOCAL_VARIABLE_FIRST - 256;
/* ... in a function built again after a failure: few enough that no
   instruction has more operands than the allocator takes (512) */
inline constexpr uint32_t VIRBUILD_LOCAL_VARIABLE_RETRY_MAX = 192;
inline constexpr auto VIRBUILD_BLOCK_NONE = 0xffffffffu;

#define VIRBUILD_ARRAY_GROW(p, n, cap, k)                                      \
    do {                                                                       \
        if ((uint64_t)(n) + (k) > (cap)) {                                     \
            size_t nc_ = (cap) ? (size_t)(cap) * 2 : 256;                      \
            while (nc_ < (uint64_t)(n) + (k))                                  \
                nc_ *= 2;                                                      \
            void *q_ = realloc((p), nc_ * sizeof *(p));                        \
            if (!q_)                                                           \
                virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));             \
            (p) = (__typeof__(p))q_;                                           \
            (cap) = (uint32_t)nc_;                                             \
        }                                                                      \
    } while (0)

inline constexpr auto VIRBUILD_VARIABLE_TABLE_INITIAL = 1024;

namespace codegen
{
/*
 * An asm statement's operands in VIR (SPEC-vir.md 8.6; arm64): each output's
 * and input's descriptor word holds its operand number in the template (bits
 * 0-7), the register the builder fixed it to (8-15: a VIR register byte;
 * VIR_REGISTER_NONE for an immediate), its kind (16-23: A64_ASM_OPERAND_*),
 * and VIR_ASM_INOUT for the input that carries an in-out output's value.  The
 * list ends with two words: the integer and the float registers it
 * clobbers, its outputs' among them.  In the pre-IR the descriptors are at
 * extra[b] (nout, nin, the descriptors, the two words) and the input values
 * at extra[c] (nin, the values), as a call's; to-vir.cpp joins them.  An
 * asmgoto's successors follow its values there: their count, the
 * fallthrough block, a block per label.
 */
inline constexpr uint32_t VIR_ASM_INOUT = 1u << 24;
/* an asm instruction's `a`: a builtin call that is clang's code (x86-64,
   lower-value.cpp's virbuild_x86_stencil), the node in the other bits */
inline constexpr uint32_t VIR_ASM_STENCIL = 1u << 31;
/* the limit of the function being built */
inline uint32_t virbuild_local_variable_max(const codegen_context *e)
{
    if (e->vir_local_variable_max)
        return e->vir_local_variable_max;
    return VIRBUILD_LOCAL_VARIABLE_MAX;
}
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
/* lower-asm.cpp */
VPRIV bool virbuild_asm_operands(codegen_context *e, uint32_t index);
/* the fixed register of output k of asm instruction in */
VPRIV uint8_t vir_asm_output_register(const vir::Function *f,
                                      const vir::Insn *in, uint32_t k);
/* the asm's fixed operands and clobbers, for a lowering's fixed-register hook */
VPRIV void vir_asm_fixed_get(const vir::Function *f, const vir::Insn *in,
                             vir::RegisterConstraint *x);
} // namespace codegen

/* the value operands of x (a parameter's: one per predecessor), as words that can be rewritten */
#define VIRBUILD_FOR_EACH_OPERAND(V_, X_, O_, BODY_)                           \
    do {                                                                       \
        virbuild_preir_insn *x_ = &(V_)->insns[X_];                            \
        const vir::OpcodeInfo *oi_ = &vir::opcode_table[x_->insn.op];          \
        if (x_->insn.op == vir::VIR_OP_BPARAM) {                               \
            if (x_->insn.b != VIRBUILD_BLOCK_NONE)                             \
                for (uint32_t j_ = 0;                                          \
                     j_ < (V_)->blocks[x_->block].predecessor_count; j_++) {   \
                    uint32_t *O_ = &(V_)->extra[x_->insn.b + j_];              \
                    BODY_;                                                     \
                }                                                              \
            break;                                                             \
        }                                                                      \
        for (int k_ = 0; k_ < 3; k_++)                                         \
            if (virbuild_operand_kind_is_value(oi_->operand_kinds[k_]) &&      \
                !(x_->insn.op == vir::VIR_OP_BRIF && k_ > 0)) {                \
                uint32_t *O_ = &(&x_->insn.a)[k_];                             \
                BODY_;                                                         \
            }                                                                  \
        if (x_->insn.op == vir::VIR_OP_CALL ||                                 \
            x_->insn.op == vir::VIR_OP_RET ||                                  \
            x_->insn.op == vir::VIR_OP_INVOKE ||                               \
            x_->insn.op == vir::VIR_OP_ASM ||                                  \
            x_->insn.op == vir::VIR_OP_ASMGOTO)                                \
            for (uint32_t k_ = 0; k_ < (V_)->extra[x_->insn.c]; k_++) {        \
                uint32_t *O_ = &(V_)->extra[x_->insn.c + 1 + k_];              \
                BODY_;                                                         \
            }                                                                  \
    } while (0)

static inline bool virbuild_operand_kind_is_value(uint8_t k)
{
    if (k >= vir::VIR_OPERAND_KIND_T && k <= vir::VIR_OPERAND_KIND_BITC) {
        return true;
    } else {
        return k == vir::VIR_OPERAND_KIND_CONSTV;
    }
}

static inline vir::Type virbuild_value_type(codegen_context *e, uint32_t v)
{
    return e->vir_builder->insns[v].insn.type;
}

static inline uint32_t virbuild_value_resolve(virbuild_context *V, uint32_t v)
{
    uint32_t r = v;

    while (V->forward[r] != r)
        r = V->forward[r];
    while (V->forward[v] != r) {
        uint32_t n = V->forward[v];

        V->forward[v] = r;
        v = n;
    }
    return r;
}

/* the bytes a load or store touches: its width, but all of a vector (whose
   width field is the lane's, SPEC-vir 7.5.1) */
static inline uint32_t virbuild_access_bytes(const virbuild_context *V,
                                             const vir::Insn *in)
{
    vir::Type type = in->type;
    if (in->op == vir::VIR_OP_STORE)
        type = V->insns[in->b].insn.type;
    if (vir::type_is_vector(type))
        return vir::type_size(type);
    return 1u << VIR_INSN_FLAG_WIDTH_LOG2(in->flags);
}

/* what the files share (each defined in the file named) */
/* preir.c */
VPRIV void *virbuild_pass_scratch_get(codegen_context *e, uint64_t bytes);
VPRIV virbuild_context *virbuild_context_get(codegen_context *e);
VPRIV __attribute__((noreturn, cold)) void virbuild_fail(codegen_context *e,
                                                         const char *why);
VPRIV uint32_t virbuild_preir_insn_add(codegen_context *e, uint32_t op,
                                       vir::Type ty, uint32_t fl, uint32_t a,
                                       uint32_t b, uint32_t c, uint32_t blk);
VPRIV uint32_t virbuild_block_insn_append(codegen_context *e, uint32_t b,
                                          uint32_t op, vir::Type ty,
                                          uint32_t fl, uint32_t a, uint32_t bb,
                                          uint32_t c);
VPRIV uint32_t virbuild_insn_append(codegen_context *e, uint32_t op,
                                    vir::Type ty, uint32_t fl, uint32_t a,
                                    uint32_t b, uint32_t c);
VPRIV uint32_t virbuild_constant_make(codegen_context *e, uint32_t op,
                                      vir::Type ty, uint32_t a, uint32_t b,
                                      uint32_t c);
VPRIV uint32_t virbuild_constant_integer(codegen_context *e, vir::Type ty,
                                         int64_t v);
VPRIV codegen_value virbuild_wide_pack(codegen_context *e, uint32_t lo,
                                       uint32_t hi);
VPRIV codegen_value virbuild_wide_helper_call(
    codegen_context *e, int helper, cc::ast_qualified_type result_type,
    cc::ast_qualified_type operand_type, unsigned nargs,
    const uint32_t *values);
VPRIV uint32_t virbuild_extra_append(codegen_context *e, const uint32_t *w,
                                     uint32_t n);
VPRIV uint32_t virbuild_block_new(codegen_context *e);
VPRIV uint32_t virbuild_label_block(codegen_context *e, uint32_t l);
VPRIV void virbuild_block_terminate(codegen_context *e, uint32_t op, uint32_t a,
                                    uint32_t b, uint32_t c, uint32_t fl);
VPRIV void virbuild_branch_emit(codegen_context *e, uint32_t blk);
VPRIV uint32_t virbuild_integer_condition_code(int op, bool sgn);
VPRIV void virbuild_branch_if(
    codegen_context *e, uint32_t c, uint32_t lbl,
    bool nz); /* to the walker's label lbl if c (an i32 or i64) is nonzero */

/* ssa-construction.c */
VPRIV void virbuild_variable_table_clear(virbuild_context *V);
VPRIV uint32_t *virbuild_variable_slot(codegen_context *e, uint32_t b,
                                       uint32_t var, bool add);
VPRIV void virbuild_variable_write(codegen_context *e, uint32_t var, uint32_t b,
                                   uint32_t v);
VPRIV uint32_t virbuild_parameter_new(codegen_context *e, uint32_t b,
                                      uint32_t var, vir::Type ty);
VPRIV void virbuild_parameter_operands_fill(codegen_context *e, uint32_t p,
                                            uint32_t b);
VPRIV uint32_t virbuild_undefined_value(codegen_context *e, vir::Type ty);
VPRIV uint32_t virbuild_variable_read(codegen_context *e, uint32_t var,
                                      uint32_t b, vir::Type ty);

/* ssa-dominators.cpp: a function of this many blocks or more */
inline constexpr auto VIRBUILD_DOMINATOR_SSA_BLOCKS = 1024;
VPRIV void virbuild_dominator_ssa_begin(codegen_context *e);
VPRIV void virbuild_dominator_ssa_end(codegen_context *e);
VPRIV uint32_t virbuild_dominator_ssa_read(codegen_context *e, uint32_t var,
                                           uint32_t b, vir::Type ty,
                                           vir::Type parameter_type);
VPRIV void virbuild_dominator_ssa_free(virbuild_context *V);

/* lower-value.c */
VPRIV uint32_t virbuild_value_convert_in_block(codegen_context *e, uint32_t b,
                                               uint32_t v, vir::Type to);
VPRIV uint32_t virbuild_value_convert(codegen_context *e, uint32_t v,
                                      vir::Type to);
VPRIV uint32_t virbuild_register_read(codegen_context *e, int r, vir::Type ty);
VPRIV uint32_t virbuild_register_read_raw(codegen_context *e, int r);
VPRIV void virbuild_register_write(codegen_context *e, int r, uint32_t v);
VPRIV vir::Type virbuild_integer_type(int size);
VPRIV uint32_t virbuild_walker_value_get(codegen_context *e,
                                         const codegen_value *v, vir::Type ty);
VPRIV int virbuild_result_register_pick(codegen_context *e,
                                        const codegen_value *a,
                                        const codegen_value *b);
VPRIV vir::Type virbuild_float_type(codegen_context *e,
                                    cc::ast_qualified_type t);

/* lower-memory.c */
VPRIV uint32_t virbuild_slot_find(codegen_context *e, int64_t off,
                                  uint64_t size, int64_t *rel);
VPRIV uint32_t virbuild_slot_address(codegen_context *e, uint32_t s,
                                     int64_t rel);
VPRIV void virbuild_store_table_clear(codegen_context *e, bool exposed_only);
namespace codegen
{
VPRIV bool virbuild_function_has_builtin_setjmp(codegen_context *e);
}
VPRIV vir::Type virbuild_vector_type(codegen_context *e,
                                     cc::ast_qualified_type vt, int *lane);
VPRIV void virbuild_vector_scalar(codegen_context *e, uint32_t op,
                                  uint32_t code, vir::Type vt, int lane, int ra,
                                  int rs, unsigned size, bool splat,
                                  const codegen_lvalue *d, int at = 0);
VPRIV void virbuild_vector_shuffled(codegen_context *e,
                                    const x64_x86_shuffle *s, int ra, int rb,
                                    const codegen_lvalue *d);
VPRIV uint32_t virbuild_vector_sign_bits(codegen_context *e, int ra);
VPRIV void virbuild_vector_permute(codegen_context *e, int ra, int rb,
                                   const codegen_lvalue *d);
VPRIV void virbuild_vector_half(codegen_context *e, int ra, int at,
                                const codegen_lvalue *d);
/* AVX2: 256-bit values are VIR's i64x4 */
VPRIV void virbuild_vector_dot(codegen_context *e, vir::Type vt, const int *r,
                               const codegen_lvalue *d);
VPRIV vir::Type virbuild_wide_type(codegen_context *e, uint64_t bytes);
namespace codegen
{
VPRIV void virbuild_wide_unpack(codegen_context *e, codegen_value v,
                                uint32_t words[2]);
VPRIV codegen_value virbuild_quad_wide_convert(codegen_context *e,
                                               codegen_value v,
                                               cc::ast_qualified_type from,
                                               cc::ast_qualified_type to);
VPRIV int virbuild_bool_vector_result(codegen_context *e,
                                      cc::ast_qualified_type t, uint32_t *n);
VPRIV uint32_t virbuild_bool_lane_load(codegen_context *e, int raddr,
                                       uint32_t i);
VPRIV uint32_t virbuild_bool_vector_result_pack16(codegen_context *e,
                                                  int raddr);
VPRIV uint32_t virbuild_bool_vector_result_pack(codegen_context *e, int raddr,
                                                uint32_t n);
VPRIV bool virbuild_small_vector_result(codegen_context *e,
                                        cc::ast_qualified_type t, uint32_t *n,
                                        uint32_t *es, uint32_t *stride);
VPRIV uint32_t virbuild_small_vector_result_pack(codegen_context *e, int raddr,
                                                 cc::ast_qualified_type t);
} // namespace codegen
VPRIV void virbuild_vector_binary(codegen_context *e, uint32_t op,
                                  uint32_t code, vir::Type vt, int lane, int ra,
                                  int rb, const codegen_lvalue *d, int at = 0);
VPRIV uint32_t virbuild_integer_log2(uint64_t x);
VPRIV uint32_t virbuild_memory_flags_make(int size, uint32_t align, bool sgn);

/* cfg.c */
VPRIV uint32_t virbuild_block_successor_count(virbuild_context *V, uint32_t b);
VPRIV uint32_t *virbuild_block_successor_pointer(virbuild_context *V,
                                                 uint32_t b, uint32_t k);
VPRIV void virbuild_empty_blocks_thread(codegen_context *e);
VPRIV void virbuild_block_order_compute(codegen_context *e);
VPRIV void virbuild_block_predecessors_compute(codegen_context *e);
VPRIV uint32_t virbuild_block_predecessor_index(const virbuild_context *V,
                                                uint32_t j, uint32_t b);
VPRIV void virbuild_critical_edges_split(codegen_context *e);
VPRIV bool virbuild_straight_blocks_join(codegen_context *e);

/* block-parameters.c */
VPRIV bool virbuild_parameters_trivial_remove(codegen_context *e);
VPRIV void virbuild_parameters_dead_remove(codegen_context *e);

/* slot-promotion.c */
VPRIV bool virbuild_promote_store_is_dead(const virbuild_context *V,
                                          uint32_t q);
VPRIV bool virbuild_slots_promote(codegen_context *e);
VPRIV bool virbuild_aggregate_copies_forward(codegen_context *e);
VPRIV uint32_t virbuild_preir_insn_insert(codegen_context *e, uint32_t b,
                                          uint32_t *prev, vir::Insn in);
/* vector-from-elements.c */
VPRIV bool virbuild_vectors_from_elements(codegen_context *e);
/* unroll.c */
VPRIV bool virbuild_loops_unroll(codegen_context *e);
/* v is 0 or 1 (depth bounds the search) */
VPRIV bool virbuild_value_is_boolean(const virbuild_context *V, uint32_t v,
                                     unsigned depth);
VPRIV bool virbuild_compare_constants(uint32_t cc, vir::Type ty, int64_t a,
                                      int64_t b);
/* load-of-slot-address.c */
VPRIV bool virbuild_slot_address_loads_split(codegen_context *e);

/* if-conversion.c */
VPRIV bool virbuild_arm_is_hoistable(virbuild_context *V, uint32_t a,
                                     uint32_t b, uint32_t cond, uint32_t *n);
VPRIV bool virbuild_if_convert(codegen_context *e);
VPRIV bool virbuild_addresses_clone(codegen_context *e);
VPRIV bool virbuild_carries_place(codegen_context *e);

/* condition-merge.c */
VPRIV bool virbuild_conditions_merge(codegen_context *e);

/* to-vir.c */
VPRIV bool virbuild_to_vir_insn_emit(codegen_context *e, uint32_t i,
                                     uint32_t b);

/* exceptions.c */
VPRIV void virbuild_eh_function_begin(codegen_context *e);
VPRIV uint32_t virbuild_eh_unwind_block(codegen_context *e);

/* lower-memory.cpp */
VPRIV void virbuild_vector_store(codegen_context *e, uint32_t v, vir::Type ty,
                                 const codegen_lvalue *d);
VPRIV uint32_t virbuild_vector_load(codegen_context *e, vir::Type vt, int lane,
                                    int r, int at);

/* lower-soft-float.cpp: binary128 and the halves (SPEC-vir.md 7.6) */
namespace codegen
{
VPRIV bool virbuild_type_is_soft_float(codegen_context *e,
                                       cc::ast_qualified_type t);
VPRIV codegen_value virbuild_soft_fconst(codegen_context *e, uint64_t bits);
VPRIV codegen_value virbuild_soft_fbin(codegen_context *e, int op,
                                       cc::ast_qualified_type t,
                                       codegen_value a, codegen_value b);
VPRIV codegen_value virbuild_soft_fneg(codegen_context *e,
                                       cc::ast_qualified_type t,
                                       codegen_value a, bool absolute);
VPRIV codegen_value virbuild_soft_fsqrt(codegen_context *e,
                                        cc::ast_qualified_type t,
                                        codegen_value a);
VPRIV codegen_value virbuild_soft_fcmp(codegen_context *e, int op,
                                       cc::ast_qualified_type t,
                                       codegen_value a, codegen_value b);
VPRIV codegen_value virbuild_soft_cvt(codegen_context *e, codegen_value v,
                                      cc::ast_qualified_type from,
                                      cc::ast_qualified_type to);
} // namespace codegen

/* pipeline.c */
VPRIV bool virbuild_function_emit(codegen_context *e);

struct walk_argument;
namespace codegen
{
/* lower-call.cpp: a piece's offset in its argument; a call of a run-time helper */
VPRIV int64_t virbuild_piece_offset(const walk_argument *a, int j);
VPRIV uint32_t virbuild_half_piece_load(codegen_context *e,
                                        const codegen_lvalue *at);
VPRIV void virbuild_half_piece_store(codegen_context *e, uint32_t v,
                                     const codegen_lvalue *at);
VPRIV uint32_t virbuild_helper_call(codegen_context *e, int helper,
                                    cc::ast_qualified_type rt,
                                    const cc::ast_qualified_type *types,
                                    const uint32_t *values, int n);
/* lower-control.cpp: va_arg by AAPCS64's and System V's rules */
VPRIV int virbuild_va_arg_aapcs64(codegen_context *e, int rap,
                                  cc::ast_qualified_type t);
VPRIV int virbuild_va_arg_sysv(codegen_context *e, int rap,
                               cc::ast_qualified_type t);
} // namespace codegen

#endif
