/* Internal header of the x86-64 lowering of VIR (src/arch/x64/vir/): the lowering state and the
 * prototypes its files share.  One unity TU with codegen, or file by file. */
#ifndef VCC_ARCH_X64_VIR_LOWERING_INTERNAL_H
#define VCC_ARCH_X64_VIR_LOWERING_INTERNAL_H

#include "../codegen/x64-internal.h"
#include "../../../codegen/walk/proto.h"
#include "../../../codegen/vir/preir.h"
#include "../../../codegen/vir/lowering-driver.h"
#include "vir/layout.h"

/* the allocator's float registers 16-31 */
#define X64_VIR_HIGH_VECTORS UINT64_C(0xffff0000)

struct x64_vir_context {
    codegen_context *context;
    vir::Function *function;
    vir::AllocOut *allocation;
    int64_t *slot, *spill;
    int general_temporary;
    int64_t result_pointer_slot;
    uint32_t *label, *edge_labels, ret, compare_condition, compare_block,
        setcc_record;
    /* the icmp that asks for the carry or borrow of the add or sub in front of it, emitted as
       the record carry_record with its flags (x64_vir_carry_follows); 0 none */
    uint32_t carry_value, carry_record;
    /* the fcmp (oeq or une) whose result FSETCC record fsetcc_record makes, in block
       fsetcc_block: a branch on it is two jumps on the flags (0 none) */
    uint32_t fsetcc_value, fsetcc_record, fsetcc_block;
    bool carry_is_set; /* ... true when it carried (else when it did not) */
    uint8_t *uses;
    const vir::Loops *loops;
    uint32_t *order, *position, *rotations, *chase, block_current;
    bool map;
    unsigned probe, site;
    uint32_t map_block, map_value;
    unsigned dup;
    bool may_fall_through, scratch_register10;
    bool has_returns_twice;
    bool tail, ret32; /* sibling calls: virbuild_call_is_sibling's */
    bool bmi2;        /* shlx, shrx, sarx: a count in any register */
    bool
        uses_ymm; /* 256- or 512-bit values: vzeroupper before calls and returns */
    int vector_size; /* the widest value's bytes, at least 16 */
    bool
        ms; /* the Microsoft x64 convention (Windows): arguments by position, rcx rdx r8 r9 / xmm0-3, shadow space */
    uint32_t
        skip; /* an instruction not to lower (after a musttail call), 0 none */
    uint32_t memory_value, memory_skip, scaled_value, scaled_skip;
    /* a 256- or 512-bit load the next instruction takes as its memory
     * operand: the value, and its address in AT&T form */
    uint32_t vector_load;
    /* a load that is the next instruction's memory operand (that instruction,
	 * 0 none) and its address */
    uint32_t load_op;
    int load_op_base, load_op_index;
    int64_t load_op_offset;
    uint8_t load_op_shift;
    char vector_address[64];
    int memory_base, memory_index, scaled_index;
    uint8_t memory_shift, scaled_shift;
    bool memory_is_indexed;
    int64_t memory_offset;
    uint32_t big_endian_value;
    int big_endian_base, big_endian_index;
    uint8_t big_endian_shift, big_endian_width;
    bool big_endian_is_indexed;
    int64_t big_endian_offset;
    uint32_t compare_memory_value;
    uint8_t compare_memory_size;
    bool compare_memory_side;
    bool
        compare_memory_unsigned; /* a narrow zero-extended compare: the unsigned condition */
    uint32_t test_value;
    uint8_t test_size;
    int64_t test_immediate;
    virbuild_lowering
        drv; /* the shared driver's inputs (codegen/vir/lowering-driver.h) */
};

VPRIV void x64_vir_landing_pad_enter(x64_vir_context *L, uint32_t b);

/* the function cannot be lowered: back to x64_vir_function_lower's _setjmp with the reason */
static inline __attribute__((noreturn, cold)) void
x64_vir_fail(x64_vir_context *L, const char *why)
{
    L->context->vir_failure_reason =
        why; /* (in ecx: L is not volatile across the jump) */
    _longjmp(L->context->bail_jump, 3);
}

#include "common/vector.h"
VPRIV int x64_vir_register_number(uint8_t r);
VPRIV int x64_vir_type_size(vir::Type t);
VPRIV int64_t x64_vir_constant_bits(const vir::Insn *i);
VPRIV uint32_t x64_vir_param_word(const vir::Function *f, const vir::Insn *i);
VPRIV uint32_t x64_vir_stack_object_size(const vir::Function *f, uint32_t sig,
                                         uint32_t word, bool ms);
VPRIV uint8_t x64_vir_argument_register(const vir::Function *f, uint32_t sig,
                                        uint32_t g, int *stack, bool ms);
VPRIV bool x64_vir_value_immediate(const vir::Function *f, uint32_t v,
                                   int64_t *value);
/* VIR bounds the whole frame below 1 GiB. Offsets inside the slot fit
 * disp32 after layout; arbitrary pointer arithmetic can exceed that. */
static inline bool x64_vir_is_frame_operand(const vir::Function *f,
                                            uint32_t value)
{
    const vir::Insn *addr = &f->insns[value];
    return addr->op == vir::Op::Slotaddr && !addr->c &&
           addr->b < f->slot[addr->a].size;
}
VPRIV codegen_lvalue x64_vir_memory_operand(x64_vir_context *L, uint32_t value,
                                            int reg);
VPRIV bool x64_vir_memory_block_is_small(const vir::Function *f,
                                         const vir::Insn *i);
VPRIV void x64_vir_fixed_registers_get(const vir::Function *f, uint32_t v,
                                       vir::RegisterConstraint *x, void *ctx);
VPRIV void x64_vir_text_append(x64_vir_context *L, const char *s);
VPRIV void vx_mark(x64_vir_context *L, bool begin, unsigned bit, uint32_t b,
                   uint32_t pos, uint32_t v, uint32_t dst, uint32_t src,
                   uint32_t to);
VPRIV void vx_probe(x64_vir_context *L, unsigned bit);
VPRIV void x64_vir_simd_emit(x64_vir_context *L, const char *op, int d, int a,
                             int b);
VPRIV void x64_vir_x86_emit(x64_vir_context *L, uint32_t code, int d, int a,
                            int b);
/* the same on 256-bit values: the VEX form of the instruction */
VPRIV void x64_vir_x86_wide_emit(x64_vir_context *L, uint32_t code, int d,
                                 int a, int b, vir::Type type,
                                 const char *memory);
VPRIV void x64_vir_constant_materialize(x64_vir_context *L, uint8_t dst,
                                        uint32_t v);
VPRIV void x64_vir_slot_access(x64_vir_context *L, bool load, uint8_t reg,
                               uint32_t s);
VPRIV void vx_edit(x64_vir_context *L, const vir::Edit *x);
VPRIV void x64_vir_edge_emit(x64_vir_context *L, uint32_t b, uint32_t k);
VPRIV void vx_edge_moves(x64_vir_context *L, uint32_t g);
VPRIV uint32_t x64_vir_edge_target(x64_vir_context *L, uint32_t b, uint32_t k,
                                   uint32_t target);
VPRIV uint32_t x64_vir_block_next(const x64_vir_context *L);
VPRIV void x64_vir_goto_emit(x64_vir_context *L, uint32_t b, uint32_t target);
VPRIV bool x64_vir_value_is_supported(const vir::Function *f, uint32_t v);
VPRIV void x64_vir_constant_compare_emit(x64_vir_context *L, int reg, int size,
                                         uint64_t value);
VPRIV void x64_vir_switch_lower(x64_vir_context *L, uint32_t block,
                                const vir::Insn *in, int selector);
VPRIV bool x64_vir_fold_edits_check(x64_vir_context *L, uint32_t b,
                                    uint32_t pos, int keep);
VPRIV bool x64_vir_vector_load_fold(x64_vir_context *L, uint32_t b, uint32_t v,
                                    int base, int index);
namespace codegen
{
VPRIV bool x64_vir_load_op_fold(x64_vir_context *L, uint32_t b, uint32_t v,
                                int base, int index);
}
VPRIV bool x64_vir_memory_next_fold(x64_vir_context *L, uint32_t b, uint32_t v);
VPRIV bool x64_vir_value_fits_unsigned(const vir::Function *f, uint32_t v,
                                       unsigned width);
VPRIV bool x64_vir_memory_address_fold(x64_vir_context *L, uint32_t b,
                                       uint32_t v, int base, int index);
VPRIV bool x64_vir_memory_cast_fold(x64_vir_context *L, uint32_t b, uint32_t v);
VPRIV unsigned x64_vir_word_read_match(x64_vir_context *L, uint32_t b,
                                       uint32_t v, uint32_t *end);
VPRIV unsigned x64_vir_big_endian_address_match(x64_vir_context *L, uint32_t b,
                                                uint32_t v, uint32_t *end);
VPRIV bool x64_vir_address_memory_fold(x64_vir_context *L, uint32_t b,
                                       uint32_t v);
VPRIV bool x64_vir_value_upper_half_is_clear(const vir::Function *f,
                                             uint32_t v);
VPRIV bool x64_vir_value_is_sign_extended(x64_vir_context *L, uint32_t v);
VPRIV void x64_vir_memory_block_lower(x64_vir_context *L, const vir::Insn *i,
                                      int dst, int src);
namespace codegen
{
VPRIV bool x64_vir_flags_are_of_result(x64_vir_context *L, int reg, int size,
                                       bool zero_only);
} // namespace codegen
VPRIV uint8_t x64_vir_condition_lower(x64_vir_context *L, uint32_t b,
                                      uint32_t v, uint32_t value, int reg);
VPRIV void x64_vir_insn_lower(x64_vir_context *L, uint32_t b, uint32_t v,
                              const uint8_t *p, uint32_t n, uint8_t res);
namespace x64
{
/* the largest alignment of a stack argument of call signature sig (System V;
   16 when none needs more) */
VPRIV uint32_t vir_stack_argument_alignment(const vir::Function *f,
                                            uint32_t sig);
/* a variadic function (System V): the unnamed argument registers into the register save
   area at the entry, as x64_params; va_start's va_list */
VPRIV void vir_variadic_save_area_store(x64_vir_context *L);
VPRIV void vir_va_start_lower(x64_vir_context *L, int ap);
} // namespace x64
/* inline-assembly.cpp */
namespace codegen
{
VPRIV void x64_vir_asm_lower(x64_vir_context *L, uint32_t b,
                             const vir::Insn *in, const uint8_t *p, uint32_t n,
                             uint8_t res);
} // namespace codegen

#endif
