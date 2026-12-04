/* Internal header of the arm64 lowering of VIR (src/arch/a64/vir/): the lowering state and the
 * helpers and prototypes its files share.  One unity TU with codegen, or file by file. */
#ifndef VCC_ARCH_A64_VIR_LOWERING_INTERNAL_H
#define VCC_ARCH_A64_VIR_LOWERING_INTERNAL_H
#include <bit>

#include "../../../codegen/codegen-internal.h"
#include "../../../codegen/vir/preir.h"
#include "../../../codegen/vir/lowering-driver.h"
#include "vir/layout.h"
#include "common/span.h"

inline constexpr auto A64_VIR_OPERAND_MAX = 512;

struct a64_vir_argument {
    uint8_t reg;
    uint8_t size;
    int32_t stack_offset;
}; /* reg VIR_REGISTER_NONE: at stk */

struct a64_vir_chain {
    uint32_t first, xv;
    uint8_t kind, opt, sh;
    int64_t k;
};

struct a64_vir_context {
    codegen_context *context;
    vir::Function *function;
    const vir::AllocOut *allocation;
    int64_t *slot_offsets;  /* per VIR slot: its A64_REGISTER_FRAME offset */
    int64_t *spill_offsets; /* per spill slot */
    uint32_t *labels;       /* per block: its label */
    uint32_t *
        chases; /* per block: where a branch to it ends up (a64_vir_block_chase) */
    uint32_t *order,
        *order_positions; /* the layout: the blocks in the order they are emitted, and each block's place in it (a64_vir_blocks_order) */
    const vir::Loops *loops;
    uint32_t
        save_point; /* shrink-wrapping: the save point (vir_alloc_out.save_point), VIR_BLOCK_NONE none */
    bool
        is_before_save_point; /* the code being emitted runs in front of it: returns without an epilogue */
    uint8_t *uses;
    uint8_t *
        low32; /* per value: 1 if every use is a trunc or a ret32 return (only the low 32 bits are read) */
    uint32_t return_label;
    uint32_t operand_values
        [A64_VIR_OPERAND_MAX]; /* the instruction's value operands (vir_operand_iterator order, no multi) */
    uint8_t
        operand_registers[A64_VIR_OPERAND_MAX]; /* ... and their registers */
    uint32_t operand_count;
    int flag_condition; /* a compare's condition the next instruction reads from the flags, -1 none */
    uint32_t flag_value; /* ... that compare */
    int zero_test_register,
        zero_test_is_64_bit; /* ... a test of register fzr (fzx: 64-bit) against 0 instead: cbz, cbnz (-1 none) */
    int test_bit; /* ... of its bit fbit instead (fzr's register): tbz, tbnz (-1 none) */
    uint32_t folded_low,
        folded_high; /* (tlo, thi): instructions folded into a branch (a64_vir_test_branch_fold) that emit nothing */
    uint32_t chain_low,
        chain_high; /* [cclo, cchi]: compares joined by and/or into one condition (cmp, ccmp ...); cchi 0 none */
    int chain_condition; /* ... the condition the flags hold so far */
    uint32_t
        carry_value; /* the icmp whose answer the flags of the add or sub in front of it hold (a64_vir_carry_follows); VIR_BLOCK_NONE none */
    int carry_condition; /* ... the condition under which it is true */
    uint32_t
        pointer_value; /* a ptradd the next load or store addresses through (0 none) */
    int pointer_base;       /* ... its base register */
    int64_t pointer_offset; /* ... and offset */
    uint32_t
        index_value; /* a ptradd the next load or store addresses through as [base, index] (0 none) */
    uint32_t chain_first,
        chain_consumer; /* the chain a64_vir_chain_fold folds: its first instruction, its consumer (xc VIR_BLOCK_NONE none) */
    a64_vir_chain xx;   /* ... a64_vir_chain_info_get's answer */
    int index_base, index_register; /* ... its base register, the index's */
    uint8_t index_extension,
        index_shift; /* ... the index's extension (2 uxtw, 3 lsl, 6 sxtw), scaled by the access size */
    uint32_t edit_next, edit_end; /* the block's edits: the next one, the end */
    uint32_t edit_first;          /* ... the first */
    bool
        frame_is_at_risk; /* x17 held data across a frame access: the frame must stay small */
    bool fp_kept_on_stack; /* an asm that clobbers fp in a function with a
                              frame record: x29 pushed before it, popped after */
    bool
        tail; /* a call right before a ret may be a sibling call (virbuild_tail_call_reason) */
    bool
        ret32; /* the function returns a 32-bit integer: the upper half of x0 is unspecified */
    int64_t callee_saved_float_offsets
        [8]; /* the A64_REGISTER_FRAME offsets where d8-d15 are kept (those in o->callee[1]) */
    uint32_t
        skip; /* an instruction not to lower (the ret after a sibling call), 0 none */
    uint32_t
        at; /* the block whose place in the layout the code is at (a copy of another block's: vl_dup) */
    int dup; /* ... copies being lowered, one in another: vir_layout_duplicate */
    bool
        fallok; /* the code may fall through to the block after at (no edge moves follow) */
    struct {
        uint32_t l, e, to;
    } edge_branches[1024]; /* moves of a branch's edges, after the block */
    uint32_t edge_branch_count;
    virbuild_lowering
        drv; /* the shared driver's inputs (codegen/vir/lowering-driver.h) */
};

struct a64_vir_thread_state {
    int64_t *slot_offsets, *spill_offsets;
    uint32_t *labels, *chases, *path, *order, *order_positions, *head_labels,
        *epilogue_labels;
    uint8_t *needs_fallthrough;
    uint32_t order_capacity, order_position_capacity, head_label_capacity,
        fallthrough_capacity, epilogue_label_capacity;
    uint8_t *uses, *low32;
    uint32_t slot_offset_capacity, spill_offset_capacity, label_capacity,
        chase_capacity, path_capacity, uses_capacity, low32_capacity;
};

static inline bool a64_vir_value_is_constant(const vir::Function *f, uint32_t v)
{
    return v && v < f->constant_count;
}

static inline int64_t a64_vir_constant_bits(const vir::Insn *k)
{
    return static_cast<int64_t>(static_cast<uint64_t>(k->c) << 32 | k->b);
}

/* an integer constant's value as the operation's width sees it */
static inline int64_t a64_vir_constant_integer(const vir::Insn *k)
{
    if (k->type == vir::VIR_TYPE_I32) {
        return static_cast<int64_t>(static_cast<int32_t>(k->b));
    } else {
        return a64_vir_constant_bits(k);
    }
}

/* ... as the bits of a logical immediate (i32: the low 32) */
static inline uint64_t a64_vir_constant_logical_immediate(const vir::Insn *k)
{
    if (k->type == vir::VIR_TYPE_I32) {
        return static_cast<uint64_t>(k->b);
    } else {
        return static_cast<uint64_t>(a64_vir_constant_bits(k));
    }
}

static inline int a64_vir_constant_log2(
    const vir::Insn *k) /* log2 of a positive power of two, else -1 */
{
    uint64_t v;
    if (k->type == vir::VIR_TYPE_I32) {
        v = static_cast<uint64_t>(k->b);
    } else {
        v = static_cast<uint64_t>(a64_vir_constant_bits(k));
    }

    if (v && !(v & (v - 1))) {
        return std::countr_zero(static_cast<uint64_t>(v));
    } else {
        return -1;
    }
}

/* a multiplier opt.c's fmulk turns into neg, add or sub with a shift (then a shift): -1,
 * (2^n + 1) << s, 2^n - 1; the constant is materialized next to the madd, where it sees it */
static inline bool a64_vir_constant_is_multiplier(const vir::Insn *k)
{
    int w;
    if (k->type == vir::VIR_TYPE_I32) {
        w = 32;
    } else {
        w = 64;
    }
    uint64_t m = w == 64 ? ~0ull : 0xffffffffull,
             c = (k->type == vir::VIR_TYPE_I32
                      ? static_cast<uint64_t>(k->b)
                      : static_cast<uint64_t>(a64_vir_constant_bits(k))) &
                 m;
    int sh;

    if (!c || c == m)
        return c != 0;
    sh = std::countr_zero(static_cast<uint64_t>(c));
    c >>= sh;
    return (c > 1 && !((c - 1) & (c - 2)) && sh < w) ||
           (!sh && c > 3 && !(c & (c + 1)) &&
            64 - std::countl_zero(static_cast<uint64_t>(c)) < w);
}

static inline bool a64_vir_value_is_integer_constant(const vir::Function *f,
                                                     uint32_t v)
{
    return a64_vir_value_is_constant(f, v) &&
           f->insns[v].op == vir::VIR_OP_ICONST;
}

static inline bool a64_vir_value_is_zero(const vir::Function *f, uint32_t v)
{
    return a64_vir_value_is_constant(f, v) &&
           (f->insns[v].op == vir::VIR_OP_ICONST ||
            f->insns[v].op == vir::VIR_OP_FCONST) &&
           !f->insns[v].b && !f->insns[v].c;
}

static inline bool a64_vir_value_is_memory_address(
    const vir::Function *f,
    uint32_t v) /* an address a load or store uses directly */
{
    return a64_vir_value_is_constant(f, v) &&
           (f->insns[v].op == vir::VIR_OP_SLOTADDR ||
            f->insns[v].op == vir::VIR_OP_SYMADDR);
}

static inline int a64_vir_value_is_64_bit(const vir::Function *f, uint32_t v)
{
    return f->insns[v].type != vir::VIR_TYPE_I32;
} /* 64-bit */

/* a load or store of a vector: 16 bytes through a base register, no folded address */
static inline bool a64_vir_access_is_vector(const vir::Function *f,
                                            const vir::Insn *m)
{
    uint32_t selected;
    if (m->op == vir::VIR_OP_LOAD) {
        selected = m->type;
    } else if (m->op == vir::VIR_OP_STORE) {
        selected = f->insns[m->b].type;
    } else {
        selected = vir::VIR_TYPE_VOID;
    }
    return vir::type_is_vector(selected);
}

static inline int a64_vir_general_register(uint8_t r)
{
    return r == vir::VIR_REGISTER_SCRATCH0 ? R_X16
                                           : (int)VIR_REGISTER_NUMBER(r);
}

static inline int a64_vir_vector_register(uint8_t r)
{
    return r == vir::VIR_REGISTER_SCRATCH1 ? 31 : (int)VIR_REGISTER_NUMBER(r);
}

static inline bool a64_vir_register_is_float(uint8_t r)
{
    return r == vir::VIR_REGISTER_SCRATCH1 ||
           (r != vir::VIR_REGISTER_SCRATCH0 && r < 128 &&
            VIR_REGISTER_CLASS(r));
}

static inline int a64_vir_slot_size_log2(const a64_vir_context *L, uint32_t s)
{
    if (L->allocation->slot_sizes[s] == 4) {
        return 2;
    } else {
        return 3;
    }
}

/* a branch's condition: flags (r < 0) or register r against zero (cc EQ or NE) */
struct a64_vir_condition {
    int code, register_number, is_64_bit, bit;
}; /* bit >= 0: of r (tbz, tbnz) */

/* a folded value: used once, by the next instruction, never in a slot */
static inline bool a64_vir_value_is_folded(const a64_vir_context *L, uint32_t v)
{
    return L->uses[v] == 1 && L->allocation->slot[v] == VIR_BLOCK_NONE;
}

struct a64_vir_chain;

extern _Thread_local a64_vir_thread_state a64_vir_thread_state_instance;
extern const uint8_t a64_vir_integer_condition_codes[10];
extern const int8_t a64_vir_float_condition_codes[8];
extern const uint8_t a64_vir_condition_swapped[10];

VPRIV __attribute__((noreturn, cold)) void a64_vir_fail(a64_vir_context *L,
                                                        const char *why);
#include "common/vector.h"
namespace a64
{
/* the operand words of a call of signature w; parameter in's word */
VPRIV uint32_t vir_signature_word_count(const uint32_t *w);
VPRIV uint32_t vir_parameter_word(const vir::Function *f, const vir::Insn *in);
/* a variadic function (AAPCS64, not Apple's): the unnamed x and q registers into their
   save areas, first thing in the body; the va_list fields va_start writes */
VPRIV void vir_variadic_save_areas_store(a64_vir_context *L);
VPRIV void vir_va_list_initialise(codegen_context *e, int base, int64_t offset,
                                  int t);
} // namespace a64
VPRIV
uint32_t a64_vir_arguments_assign(bool darwin, const uint32_t *w,
                                  common::vspan_range<a64_vir_argument> out,
                                  int32_t *stk,
                                  uint32_t *named_general = nullptr,
                                  uint32_t *named_float = nullptr);
VPRIV bool a64_vir_insn_is_big_memory(const vir::Function *f,
                                      const vir::Insn *in);
VPRIV void a64_vir_registers_describe(vir::TargetRegisters *r, bool darwin,
                                      bool fcs);
VPRIV int a64_vir_operand_general_register(a64_vir_context *L, uint32_t k,
                                           int t);
VPRIV int a64_vir_operand_float_register(a64_vir_context *L, uint32_t k);
VPRIV void a64_vir_register_spill(a64_vir_context *L, uint8_t src, uint32_t s,
                                  int t);
VPRIV void vl_edit(a64_vir_context *L, const vir::Edit *x);
VPRIV void a64_vir_edge_moves_emit(a64_vir_context *L, uint32_t g);
VPRIV uint32_t a64_vir_block_label(a64_vir_context *L, uint32_t t);
VPRIV bool a64_vir_block_is_skipped(a64_vir_context *L, uint32_t b);
VPRIV uint32_t a64_vir_block_fallthrough(a64_vir_context *L);
VPRIV uint32_t a64_vir_successor_label(a64_vir_context *L, uint32_t b,
                                       uint32_t k, uint32_t to);
VPRIV bool a64_vir_edge_is_plain(a64_vir_context *L, uint32_t b, uint32_t k);
VPRIV int a64_vir_integer_compare_lower(a64_vir_context *L,
                                        const vir::Insn *in);
VPRIV void a64_vir_float_compare_lower(a64_vir_context *L, const vir::Insn *in);
VPRIV bool a64_vir_compare_chain_lower(a64_vir_context *L, uint32_t b,
                                       uint32_t i);
VPRIV void a64_vir_compare_chained_lower(a64_vir_context *L,
                                         const vir::Insn *in, bool isor);
VPRIV int a64_vir_condition_flags_get(a64_vir_context *L, const vir::Insn *in);
VPRIV a64_vir_condition a64_vir_branch_condition_get(a64_vir_context *L,
                                                     const vir::Insn *in);
VPRIV void a64_vir_branch_conditional_emit(codegen_context *e,
                                           a64_vir_condition c, bool inv,
                                           uint32_t l);
VPRIV bool a64_vir_register_is_kept(const a64_vir_context *L, uint8_t r,
                                    uint32_t upto);
VPRIV bool a64_vir_test_branch_fold(a64_vir_context *L, uint32_t b, uint32_t i);
VPRIV codegen_lvalue a64_vir_address_get(a64_vir_context *L, uint32_t w, int t);
VPRIV void a64_vir_load_lower(a64_vir_context *L, uint32_t i,
                              const vir::Insn *in, uint8_t res);
VPRIV void a64_vir_store_lower(a64_vir_context *L, const vir::Insn *in);
VPRIV void a64_vir_memory_block_lower(a64_vir_context *L, const vir::Insn *in);
VPRIV void a64_vir_call_lower(a64_vir_context *L, uint32_t b, uint32_t i,
                              const vir::Insn *in);
VPRIV void a64_vir_parameter_lower(a64_vir_context *L, const vir::Insn *in,
                                   uint8_t res);
VPRIV void a64_vir_switch_lower(a64_vir_context *L, uint32_t b,
                                const vir::Insn *in);
VPRIV bool a64_vir_pointer_fold(a64_vir_context *L, uint32_t b, uint32_t i);
VPRIV bool a64_vir_chain_info_get(const a64_vir_context *L, uint32_t b,
                                  uint32_t c, a64_vir_chain *x);
VPRIV bool a64_vir_chain_fold(a64_vir_context *L, uint32_t b, uint32_t i,
                              uint8_t res);
VPRIV uint32_t a64_vir_block_chase(a64_vir_context *L, uint32_t t);
VPRIV void a64_vir_callee_saved_float_save(a64_vir_context *L, bool restore,
                                           int t);
VPRIV void a64_vir_return_lower(a64_vir_context *L);
VPRIV void a64_vir_goto_emit(a64_vir_context *L, uint32_t b, uint32_t t);
VPRIV bool a64_vir_call_is_sibling_candidate(a64_vir_context *L, uint32_t b,
                                             uint32_t i);
VPRIV bool a64_vir_vector_lower(a64_vir_context *L, const vir::Insn *in,
                                uint8_t res);
VPRIV void a64_vir_insn_lower(a64_vir_context *L, uint32_t b, uint32_t i,
                              uint8_t res);
VPRIV void a64_vir_function_body_lower(a64_vir_context *L);

/* inline-assembly.cpp */
namespace codegen
{
VPRIV void a64_vir_asm_lower(a64_vir_context *L, uint32_t b,
                             const vir::Insn *in, uint8_t res);
VPRIV void a64_vir_sve_access(common::tbuf *rb, const char *op, uint32_t d);
VPRIV void a64_vir_pair_access(common::tbuf *rb, const char *op, uint32_t d);
/* moves.cpp: a move between VIR register bytes of one class */
VPRIV void a64_vir_register_copy(a64_vir_context *L, uint8_t dst, uint8_t src);
} // namespace codegen

#endif
