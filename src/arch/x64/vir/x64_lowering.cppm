/* Internal header of the x86-64 lowering of VIR (src/arch/x64/vir/): the lowering state and the
 * prototypes its files share.  One unity TU with codegen, or file by file. */
module;

#include "port/jump.h"
#include <array>
#include <stdint.h>
#include "common/attributes.h"

module codegen:x64_lowering;

import :internal;
import :walk;
import :builder;
import :x64;

extern "C++" {
namespace codegen
{

/* the allocator's float registers 16-31 */
inline constexpr uint64_t X64_VIR_HIGH_VECTORS = 0xffff0000;

/* selects of vector registers on one condition with nothing between them: they share a branch */
struct X64SelectRun {
    struct Choice {
        int result, yes, no; /* registers */
        int size;
    };
    std::array<Choice, 8> choice;
    uint32_t count;
    uint32_t condition;  /* the value, 0: no run */
    uint32_t start, end; /* its records, behind the compare */
    uint32_t label, label_else;
    uint8_t code;       /* the condition's, true */
    bool compare_flags; /* ... the compare's own: its setcc may go */
};

/* where one word of a call's arguments is */
struct X64Argument {
    uint8_t reg = vir::VirRegisterNone; /* none: on the stack */
    int stack = 0; /* ... at this offset from the callee's frame base */
    /* a record copied to the stack, whose address the word is: its bytes */
    uint32_t object_size = 0;
};

/* what the arguments before a group took */
struct X64ArgumentPosition {
    uint32_t word = 0, general = 0, vector = 0; /* words, registers */
    int stack = 16;
    uint32_t taken = 0; /* preserve_none's integer registers, by place */
};

/* the words of a call of a signature in order, the address of a result in
   memory first: SysV's classification into registers and stack, or
   Microsoft's by position */
class X64Arguments
{
  public:
    X64Arguments(const vir::Function *f, uint32_t signature, bool ms);
    /* from group `group` on, which `at` belongs to */
    X64Arguments(const vir::Function *f, uint32_t signature, bool ms,
                 uint32_t group, const X64ArgumentPosition &at);
    /* the next word's place */
    X64Argument next();
    bool more()
    {
        return result_address || skip_empty_groups();
    }
    bool begins_group() const
    {
        return !piece;
    }
    uint32_t group_index() const
    {
        return group;
    }
    const X64ArgumentPosition &position() const
    {
        return at;
    }
    /* the greatest of the words so far on the stack, at least 16 */
    uint32_t alignment() const
    {
        return stack_alignment;
    }

  private:
    bool group_is_stacked();
    /* the integer argument registers, and the i-th */
    uint32_t general_registers() const;
    uint8_t general_register(bool is_small);
    bool skip_empty_groups();

    const uint32_t *signature;
    bool ms, result_address = false;
    bool stacked = false; /* the group begun is on the stack (SysV) */
    uint32_t group = 0, piece = 0, stack_alignment = 16;
    X64ArgumentPosition at;
};

/* two operations on the lowest one of a number, or with a complement, that are one of BMI's */
enum class BitIdiom : uint8_t {
    None,
    LowestOneCleared, /* x & (x - 1): blsr */
    LowestOneAlone,   /* x & -x: blsi */
    LowestOneMask,    /* x ^ (x - 1): blsmsk */
    Complement        /* ~x & y: andn */
};

struct X64VirContext {
    CodegenContext *context{};
    vir::Function *function{};
    vir::AllocOut *allocation{};
    int64_t *slot{}, *spill{};
    /* the slots last written eight bytes at a time (x64_vir_words_note), by
       number modulo 128: a wrong answer costs only time */
    std::array<uint64_t, 2> slots_of_words{};
    /* of each group of the function's signature (x64_vir_parameters_place) */
    const X64ArgumentPosition *parameters{};
    int general_temporary{};
    uint32_t
        return_record{}; /* returns_in_body: the record in front of the X64OpReturn */
    uint32_t *label{}, *edge_labels{}, ret{}, compare_condition{},
        compare_block{}, setcc_record{};
    bool *edge_block_written{}; /* by vx_edge_blocks, of each edge */
    /* the icmp that asks for the carry or borrow of the add or sub in front of it, emitted as
       the record carry_record with its flags (x64_vir_carry_follows); 0 none */
    uint32_t carry_value{}, carry_record{};
    /* the bit that the flags hold as their carry, behind the setb of it, the record */
    uint32_t carry_bit{}, carry_bit_record{};
    /* the fcmp (oeq or une) whose result FSETCC record fsetcc_record makes, in block
       fsetcc_block: a branch on it is two jumps on the flags (0 none) */
    uint32_t fsetcc_value{}, fsetcc_record{}, fsetcc_block{};
    bool carry_is_set{}; /* ... true when it carried (else when it did not) */
    uint8_t *uses{};
    const uint8_t *
        saves_registers{}; /* per instruction, or NULL: vir::AllocOptions's */
    const vir::Loops *loops{};
    uint32_t *order{}, *position{}, *rotations{}, *chase{}, block_current{};
    /* shrink-wrapping: the block the prologue stands in front of (vir::BLOCK_NONE: at the entry),
       whether the code being lowered runs without the frame (in front of it, or behind the blocks
       that have it: VirbuildLowering::frameless), and per block in front of it the label
       of the copy that code behind it goes to (0 none) */
    uint32_t save_point{};
    bool is_before_save_point{};
    uint32_t *copy_labels{};
    bool map{};
    unsigned probe{}, site{};
    uint32_t map_block{}, map_value{};
    X64SelectRun select_run{};
    unsigned dup{};
    bool may_fall_through{}, scratch_register10{};
    bool has_returns_twice{};
    bool tail{}, ret32{}; /* sibling calls: virbuild_call_is_sibling's */
    bool avx{};      /* 32-byte moves (vmovups ymm) in block copies and fills */
    bool avx_vnni{}; /* vpdpbusd on ymm has a VEX encoding */
    bool bmi{};      /* tzcnt, blsr and its kin, andn */
    bool lzcnt{};
    bool bmi2{}; /* shlx, shrx, sarx: a count in any register */
    bool
        uses_ymm{}; /* 256- or 512-bit values: vzeroupper before calls and returns */
    int vector_size{}; /* the widest value's bytes, at least 16 */
    bool
        ms{}; /* the Microsoft x64 convention (Windows): arguments by position, rcx rdx r8 r9 / xmm0-3, shadow space */
    uint32_t
        skip{}; /* an instruction not to lower (after a musttail call), 0 none */
    uint32_t memory_value{}, memory_skip{}, scaled_value{}, scaled_skip{};
    /* a 256- or 512-bit load the next instruction takes as its memory
     * operand: the value, and its address in AT&T form */
    uint32_t vector_load{};
    uint32_t vector_skip{}; /* the broadcast between, part of that operand */
    char vector_address[64];
    int memory_base{}, memory_index{}, scaled_index{};
    uint8_t memory_shift{}, scaled_shift{};
    bool memory_is_indexed{};
    int64_t memory_offset{};
    uint32_t memory_reference{}; /* the symbol, with memory_base Rip */
    /* the lshr by 8 made a movzbl of a high byte register (%ah, ...): its and moves it */
    uint32_t high_byte_value{};
    /* the first of two operations, not made; its number is in bit_source, and the instruction behind it
       is both */
    BitIdiom bit_idiom{};
    uint32_t bit_value{}; /* that first operation */
    int bit_source{};
    uint32_t compare_memory_value{};
    uint32_t
        rmw_value{}; /* the op that updates the memory the load before it read, with
                           the store after it (rmw_skip): one read-modify-write; 0: none */
    uint32_t rmw_skip{},
        rmw_skip_store{}; /* the instructions v + 2 .. rmw_skip_store do nothing */
    uint32_t rmw_compare{}; /* the compare with 0 that reads that op's flags; 0: none */
    uint8_t rmw_size{};
    uint8_t compare_memory_size{};
    bool compare_memory_side{};
    bool
        compare_memory_unsigned{}; /* a narrow zero-extended compare: the unsigned condition */
    uint32_t test_value{};
    uint8_t test_size{};
    int64_t test_immediate{};
    VirbuildLowering
        drv; /* the shared driver's inputs (codegen/vir/builder.cppm) */
};

void x64_vir_landing_pad_enter(X64VirContext *context, uint32_t b);

/* the function cannot be lowered: back to x64_vir_function_lower's _setjmp with the reason */
inline VNORETURN VCOLD void x64_vir_fail(X64VirContext *x64_vir_context,
                                                const char *why)
{
    x64_vir_context->context->vir_failure_reason =
        why; /* (in ecx: L is not volatile across the jump) */
    VLONGJMP(x64_vir_context->context->bail_jump, 3);
}

} // namespace codegen
namespace codegen
{
int x64_vir_register_number(uint8_t r);
int x64_vir_type_size(vir::Type t);
void x64_vir_value_move(X64VirContext *context, int d, int s, uint32_t v);
int64_t x64_vir_constant_bits(const vir::Insn *i);
/* finds the places of the function's own parameters, once */
/* signature `sig`, a preserve_none one, is variadic or passes something on the stack
   for want of a register */
bool x64_vir_preserve_none_overflows(const vir::Function *f, uint32_t sig);
void x64_vir_parameters_place(VirbuildContext *builder,
                                    X64VirContext *context);
/* where param instruction i's value comes in */
X64Argument x64_vir_parameter(const X64VirContext *context,
                                    const vir::Insn *i);
/* a vsplat of a constant, which needs no register for it: zero, all ones, or
   a broadcast from the function's constant pool */
bool x64_vir_indexes_slot(const vir::Function *f, const vir::Insn &in);
bool x64_vir_reads_float_constant(const X64VirContext *target,
                                        const vir::Function *f,
                                        const vir::Insn &in);
bool x64_vir_is_constant_splat(const vir::Function *f,
                                     const vir::Insn *i);
/* a float made of a constant's bits, which needs no register for them: from the pool */
bool x64_vir_is_constant_float(const vir::Function *f,
                                     const vir::Insn &in);
/* the float of these bits, `size` bytes of them, in vector register d */
void x64_vir_float_materialize(X64VirContext *context, int d, int size,
                                     int64_t bits);
bool x64_vir_sign_lower(X64VirContext *context, const vir::Insn *i, int d,
                              int a);
void x64_vir_constant_splat_lower(X64VirContext *context,
                                        const vir::Insn *i, int d);
/* a vshuffle: the one or two instructions of its form (vir/byte-shuffle.h) */
void x64_vir_join_lower(X64VirContext *context, const vir::Insn *i, int d,
                              int low, int high);
void x64_vir_half_lower(X64VirContext *context, const vir::Insn *i, int d,
                              int a);
bool x64_vir_shuffle_in_place(const vir::Function *f,
                                    const vir::Insn &in);
void x64_vir_shuffle_lower(X64VirContext *context, const vir::Insn *i,
                                 int d, int a, int b);
/* a vconst: loaded from the function's vector constants */
void x64_vir_constant_vector_lower(X64VirContext *context, uint32_t b,
                                         uint32_t v, const vir::Insn *i, int d);
bool x64_vir_value_immediate(const vir::Function *f, uint32_t v,
                                   int64_t *value);
/* VIR bounds the whole frame below 1 GiB. Offsets inside the slot fit
 * disp32 after layout; arbitrary pointer arithmetic can exceed that. */
inline bool x64_vir_is_frame_operand(const vir::Function *f,
                                            uint32_t value)
{
    const vir::Insn *addr = &f->insns[value];
    return addr->op == vir::Op::Slotaddr && !addr->c &&
           addr->b < f->slot[addr->a].size;
}
namespace x64
{
/* value is a stack slot's address (x64_vir_is_frame_operand) or a symbol's that is
   reached rip-relative (not through the GOT, an addend that fits disp32) or in %fs (an
   initial-exec one only by a load, whose lowering has a register for the offset): a load or
   store takes it as its memory operand, with no register */
inline bool vir_is_integer_load(const vir::Insn &in)
{
    return in.op == vir::Op::Load &&
           (in.type == vir::Type::I32 || in.type == vir::Type::I64 ||
            in.type == vir::Type::Ptr);
}
bool vir_is_direct_operand(const X64VirContext *context,
                           const vir::Function *f, uint32_t value,
                           bool is_integer_load);
/* store i stores a constant that is its instruction's immediate (X64OpSti), *value (when
   not null) truncated to the store's width */
bool vir_store_immediate(const vir::Function *f, const vir::Insn *i,
                               int64_t *value);
} // namespace x64
CodegenLvalue x64_vir_memory_operand(X64VirContext *context,
                                           uint32_t value, int reg);
bool x64_vir_memory_block_is_small(const vir::Function *f,
                                         const vir::Insn *i);
uint32_t x64_vir_result_registers(const vir::Function *f);
void x64_vir_ms_wide_registers_restrict(const vir::Function *f,
                                              int vector_size, bool ms,
                                              vir::TargetRegisters *regs);
void x64_vir_loaded_operands_exchange(const X64VirContext *context,
                                            vir::Function *f);
void x64_vir_fixed_registers_get(const vir::Function *f, uint32_t v,
                                       vir::RegisterConstraint *x, void *ctx);
void x64_vir_text_append(X64VirContext *x64_vir_context, const char *s);
void vx_mark(X64VirContext *context, bool begin, unsigned bit, uint32_t b,
                   uint32_t pos, uint32_t v, uint32_t dst, uint32_t src,
                   uint32_t to);
void vx_probe(X64VirContext *l_context, unsigned bit);
void x64_vir_simd_emit(X64VirContext *l_x64_vir_context, const char *op,
                             int d, int a, int b);
void x64_vir_simd_memory_emit(X64VirContext *context, const char *op,
                                    int d, int a, const char *memory);
/* SSE2's instruction for one of VIR's operators on a vector of 16 bytes, "": none */
const char *x64_vir_vector_mnemonic(const vir::Insn &in);
bool x64_vir_vector_commutes(const char *mnemonic);
/* (memory: the second operand's place, instead of b) */
void x64_vir_x86_emit(X64VirContext *context, uint32_t code, int d, int a,
                            int b, const char *memory);
/* the same on 256-bit values: the VEX form of the instruction */
void x64_vir_x86_wide_emit(X64VirContext *context, uint32_t code, int d,
                                 int a, int b, vir::Type type,
                                 const char *memory);
void x64_vir_constant_materialize(X64VirContext *context2, uint8_t dst,
                                        uint32_t v);
void x64_vir_slot_access(X64VirContext *context3, bool load, uint8_t reg,
                               uint32_t s);
void vx_edit(X64VirContext *context4, const vir::Edit *x);
void x64_vir_edge_emit(X64VirContext *context5, uint32_t b, uint32_t k);
void vx_edge_moves(X64VirContext *context6, uint32_t g);
uint32_t x64_vir_edge_target(X64VirContext *context7, uint32_t b,
                                   uint32_t k, uint32_t target);
uint32_t x64_vir_edge_label(const X64VirContext *context, uint32_t b,
                            uint32_t k);
void x64_vir_edge_go(X64VirContext *context, uint32_t b, uint32_t k,
                     uint32_t target, uint32_t asked);
uint32_t x64_vir_block_next(const X64VirContext *context8);
uint32_t x64_vir_block_label(X64VirContext *context, uint32_t t);
void x64_vir_goto_emit(X64VirContext *context9, uint32_t b,
                             uint32_t target);
bool x64_vir_value_is_supported(const vir::Function *f, uint32_t v);
void x64_vir_constant_compare_emit(X64VirContext *context10, int reg,
                                         int size, uint64_t value);
void x64_vir_switch_lower(X64VirContext *context11, uint32_t block,
                                const vir::Insn *in, int selector);
bool x64_vir_fold_edits_check(X64VirContext *context12, uint32_t b,
                                    uint32_t pos, int keep);
const char *x64_vir_scalar_mnemonic(const vir::Insn &in);
bool x64_vir_vector_load_fold(X64VirContext *context14, uint32_t b,
                                    uint32_t v, int base, int index);
/* d = a * b + c rounded once, scalars or lanes of 16 bytes (Op::Fma) */
void x64_vir_fma_emit(X64VirContext *context, const vir::Insn &in, int d,
                            int a, int b, int c);
void x64_vir_fused_emit(X64VirContext *context, const vir::Insn *i, int d,
                              int a, int b, int c);
bool x64_vir_next_reads_memory(X64VirContext *context, uint32_t b,
                                     uint32_t v, uint32_t lane);
uint32_t x64_vir_splat_fold(X64VirContext *context, uint32_t b,
                                  uint32_t v, uint64_t pattern);
uint32_t x64_vir_broadcast_embeds(X64VirContext *context, uint32_t b,
                                        uint32_t v, int base, int index);
bool x64_vir_constant_splat_fold(X64VirContext *context, uint32_t b,
                                       uint32_t v);
bool x64_vir_memory_next_fold(X64VirContext *context15, uint32_t b,
                                    uint32_t v);
bool x64_vir_value_fits_unsigned(const vir::Function *f, uint32_t v,
                                       unsigned width);
bool x64_vir_memory_address_fold(X64VirContext *context16, uint32_t b,
                                       uint32_t v, int base, int index);
bool x64_vir_memory_cast_fold(X64VirContext *context17, uint32_t b,
                                    uint32_t v);
bool x64_vir_address_memory_fold(X64VirContext *context20, uint32_t b,
                                       uint32_t v);
bool x64_vir_value_upper_half_is_clear(const vir::Function *f,
                                             uint32_t v);
bool x64_vir_value_is_sign_extended(X64VirContext *context21, uint32_t v);
void x64_vir_words_note(X64VirContext *context, const vir::Insn &in);
void x64_vir_memory_block_lower(X64VirContext *context22,
                                      const vir::Insn *i, int dst, int src);
bool x64_vir_flags_are_of_result(X64VirContext *context23, uint32_t b, uint32_t value,
                                       int reg, int size, int64_t constant,
                                       uint8_t *condition);
uint8_t x64_vir_condition_lower(X64VirContext *context24, uint32_t b,
                                      uint32_t v, uint32_t value, int reg);
void x64_vir_insn_lower(X64VirContext *context25, uint32_t b, uint32_t v,
                              const uint8_t *p, uint32_t n, uint8_t res);
namespace x64
{
/* the largest alignment of a stack argument of call signature sig (System V;
   16 when none needs more) */
/* whether call passes an argument on the stack */
bool vir_call_has_stack_arguments(const vir::Function *f,
                                        const vir::Insn &call);
uint32_t vir_stack_argument_alignment(const vir::Function *f,
                                            uint32_t sig);
/* a variadic function (System V): the unnamed argument registers into the register save
   area at the entry, as x64_params; va_start's va_list */
void vir_variadic_save_area_store(X64VirContext *context26);
void vir_va_start_lower(X64VirContext *context27, int ap);
/* folds.cpp: an indexed address, then a constant, then the access: one operand */
bool vir_memory_offset_fold(X64VirContext *context28, uint32_t b,
                                  uint32_t v, int base, int index, int64_t *k);
/* folds.cpp: v is read once, as the first operand of the next instruction, with nothing the
   allocator adds between: the contract of every fold into the next instruction */
bool vir_folds_into_next(X64VirContext *context29, uint32_t b,
                               uint32_t v);
/* folds.cpp: k added to an index's constant still fits a displacement */
bool vir_offset_sum_fits(X64VirContext *context30, uint32_t index,
                               int64_t k);
/* folds.cpp: an i64 lshr whose one use, the next and, keeps no bit past 31: 32-bit */
void x64_vir_atomics_plain(vir::Function *f);
void x64_vir_copies_bypass(vir::Function *f);
bool vir_shift_is_narrow(X64VirContext *context31, uint32_t b, uint32_t v,
                               int64_t *k);
void vir_setcc_take_back(X64VirContext *context, uint32_t value);
bool vir_half_is_swapped(const X64VirContext *context, uint32_t b,
                               uint32_t v);
/* v extends 32 bits for the return of a 32-bit result alone, whose upper half is unspecified */
bool vir_extension_is_unread(X64VirContext *context, uint32_t b, uint32_t v);
bool vir_extension_is_shifted(const X64VirContext *context, uint32_t b,
                                    uint32_t v);
/* folds.cpp: the store index when load v, the op after it and a store form a read-modify-write, else 0 */
uint32_t vir_rmw_match(X64VirContext *context32, uint32_t b, uint32_t v,
                             uint32_t *compare);
/* folds.cpp: value v's register is read by one instruction alone (its one use, or the one use
   of the trunc that is its one use), never from a spill slot */
/* (vir/folds.cpp) */
bool vir_clears_upper_lane(const vir::Function *f, const vir::Insn &in);
bool vir_value_dies_at_reader(X64VirContext *context33, uint32_t b,
                                    uint32_t v);
} // namespace x64
/* inline-assembly.cpp */
void x64_vir_asm_lower(X64VirContext *context, uint32_t b,
                             const vir::Insn *in, const uint8_t *p, uint32_t n,
                             uint8_t res);

} // namespace codegen

} // extern "C++"
