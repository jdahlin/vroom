/* Internal header of the arm64 lowering of VIR (src/arch/a64/vir/): the lowering state and the
 * helpers and prototypes its files share.  One unity TU with codegen, or file by file. */
module;

#include <bit>
#include <stdint.h>
#include "common/attributes.h"

module codegen:a64_lowering;

import :internal;
import :builder;

extern "C++" {
namespace codegen
{

inline constexpr auto A64_VIR_OPERAND_MAX = vir::OPERANDS_MAX;

enum class A64VirScalable : uint8_t { None, Vector, Predicate };

struct A64VirArgument {
    uint8_t reg;
    uint8_t size;
    int32_t stack_offset;
    /* the word is the address of an SVE object that is in register
       scalable_number, a z or a p one, or of the result's, in z0 or p0 */
    A64VirScalable scalable = A64VirScalable::None;
    uint8_t scalable_number = 0;
    bool is_scalable_result = false;
}; /* reg VIR_REGISTER_NONE: at stk */

struct A64VirChain {
    uint32_t first, xv;
    uint8_t kind, opt, sh;
    int64_t k;
};

struct A64VirContext {
    CodegenContext *context{};
    vir::Function *function{};
    const vir::AllocOut *allocation{};
    int64_t *slot_offsets{};  /* per VIR slot: its A64_REGISTER_FRAME offset */
    int64_t *spill_offsets{}; /* per spill slot */
    uint32_t *labels{};       /* per block: its label */
    uint32_t *
        chases{}; /* per block: where a branch to it ends up (a64_vir_block_chase) */
    uint32_t *order{},
        *order_positions{}; /* the layout: the blocks in the order they are emitted, and each block's place in it (a64_vir_blocks_order) */
    const vir::Loops *loops{};
    uint32_t
        save_point{}; /* shrink-wrapping: the save point (vir_alloc_out.save_point), vir::BLOCK_NONE none */
    bool
        is_before_save_point{}; /* the code being emitted runs in front of it: returns without an epilogue */
    uint8_t *uses{};
    uint8_t *
        low32{}; /* per value: 1 if every use is a trunc or a ret32 return (only the low 32 bits are read) */
    uint32_t return_label{};
    uint32_t operand_values
        [A64_VIR_OPERAND_MAX]; /* the instruction's value operands (vir_operand_iterator order, no multi) */
    uint8_t
        operand_registers[A64_VIR_OPERAND_MAX]; /* ... and their registers */
    uint32_t operand_count{};
    int flag_condition{}; /* a compare's condition the next instruction reads from the flags, -1 none */
    uint32_t flag_value{}; /* ... that compare */
    uint32_t flag_uses{}; /* ... and how many selects in a row read them, with the brif behind */
    uint32_t flag_end{}; /* ... the last of those */
    int zero_test_register{},
        zero_test_is_64_bit{}; /* ... a test of register fzr (fzx: 64-bit) against 0 instead: cbz, cbnz (-1 none) */
    int test_bit{}; /* ... of its bit fbit instead (fzr's register): tbz, tbnz (-1 none) */
    uint32_t folded_low{},
        folded_high{}; /* (tlo, thi): instructions folded into a branch (a64_vir_test_branch_fold) that emit nothing */
    uint32_t chain_low{},
        chain_high{}; /* [cclo, cchi]: compares joined by and/or into one condition (cmp, ccmp ...); cchi 0 none */
    int chain_condition{}; /* ... the condition the flags hold so far */
    uint32_t
        carry_value{}; /* the icmp whose answer the flags of the add or sub in front of it hold (a64_vir_carry_follows); vir::BLOCK_NONE none */
    int carry_condition{}; /* ... the condition under which it is true */
    uint32_t
        pointer_value{}; /* a ptradd the next load or store addresses through (0 none) */
    int pointer_base{};       /* ... its base register */
    int64_t pointer_offset{}; /* ... and offset */
    uint32_t
        index_value{}; /* a ptradd the next load or store addresses through as [base, index] (0 none) */
    uint32_t chain_first{},
        chain_consumer{}; /* the chain a64_vir_chain_fold folds: its first instruction, its consumer (xc vir::BLOCK_NONE none) */
    A64VirChain xx{};     /* ... a64_vir_chain_info_get's answer */
    int index_base{}, index_register{}; /* ... its base register, the index's */
    uint8_t index_extension{},
        index_shift{}; /* ... the index's extension (2 uxtw, 3 lsl, 6 sxtw), scaled by the access size */
    uint32_t edit_next{},
        edit_end{};        /* the block's edits: the next one, the end */
    uint32_t edit_first{}; /* ... the first */
    bool
        frame_is_at_risk{}; /* x17 held data across a frame access: the frame must stay small */
    bool
        tail{}; /* a call right before a ret may be a sibling call (virbuild_tail_call_reason) */
    bool
        ret32{}; /* the function returns a 32-bit integer: the upper half of x0 is unspecified */
    /* SVE parameters and the SVE result: where each operand word's object is
       in the frame (a64_vir_scalable_parameters_store) */
    common::vector<int64_t> scalable_offsets;
    bool is_scalable{}; /* a function of the SVE procedure call standard */
    /* a function of the SVE procedure call standard that calls one that is
       not: where it keeps z8-z23 and p4-p15 */
    bool saves_scalable{};
    int64_t scalable_save_offset{};
    uint32_t
        skip{}; /* an instruction not to lower (the ret after a sibling call), 0 none */
    uint32_t
        at{}; /* the block whose place in the layout the code is at (a copy of another block's: vl_dup) */
    int dup{}; /* ... copies being lowered, one in another: vir_layout_duplicate */
    bool
        fallok{}; /* the code may fall through to the block after at (no edge moves follow) */
    struct {
        uint32_t l, e, to;
    } edge_branches[1024]; /* moves of a branch's edges, after the block */
    uint32_t edge_branch_count{};
    VirbuildLowering
        drv; /* the shared driver's inputs (codegen/vir/builder.cppm) */
};

struct A64VirThreadState {
    common::vector<int64_t> slot_offsets, spill_offsets;
    common::vector<uint32_t> labels, chases, path, order, order_positions,
        head_labels, epilogue_labels;
    common::vector<uint8_t> needs_fallthrough, uses, low32;
};

inline bool a64_vir_value_is_constant(const vir::Function *f, uint32_t v)
{
    return v && v < f->constant_count;
}

/* ... whose bits are known here: not the address of a symbol */
inline bool a64_vir_value_is_number(const vir::Function *f, uint32_t v)
{
    return a64_vir_value_is_constant(f, v) &&
           (f->insns[v].op == vir::Op::Iconst ||
            f->insns[v].op == vir::Op::Fconst);
}

inline int64_t a64_vir_constant_bits(const vir::Insn *k)
{
    return static_cast<int64_t>(static_cast<uint64_t>(k->c) << 32 | k->b);
}

/* an integer constant's value as the operation's width sees it */
inline int64_t a64_vir_constant_integer(const vir::Insn *k)
{
    if (k->type == vir::Type::I32) {
        return static_cast<int64_t>(static_cast<int32_t>(k->b));
    }
    return a64_vir_constant_bits(k);
}

/* ... as the bits of a logical immediate (i32: the low 32) */
inline uint64_t a64_vir_constant_logical_immediate(const vir::Insn *k)
{
    if (k->type == vir::Type::I32) {
        return static_cast<uint64_t>(k->b);
    }
    return static_cast<uint64_t>(a64_vir_constant_bits(k));
}

inline int a64_vir_constant_log2(
    const vir::Insn *k) /* log2 of a positive power of two, else -1 */
{
    uint64_t v = 0;
    if (k->type == vir::Type::I32) {
        v = static_cast<uint64_t>(k->b);
    } else {
        v = static_cast<uint64_t>(a64_vir_constant_bits(k));
    }

    if (std::has_single_bit(v)) {
        return std::countr_zero(v);
    }
    return -1;
}

/* a multiplier opt.c's fmulk turns into neg, add or sub with a shift (then a shift): -1,
 * (2^n + 1) << s, 2^n - 1; the constant is materialized next to the madd, where it sees it */
inline bool a64_vir_constant_is_multiplier(const vir::Insn *k)
{
    int w = 0;
    if (k->type == vir::Type::I32) {
        w = 32;
    } else {
        w = 64;
    }
    uint64_t m = w == 64 ? ~0ull : 0xffffffffull,
             c = (k->type == vir::Type::I32
                      ? static_cast<uint64_t>(k->b)
                      : static_cast<uint64_t>(a64_vir_constant_bits(k))) &
                 m;
    int sh = 0;

    if (!c || c == m)
        return c != 0;
    sh = std::countr_zero(c);
    c >>= sh;
    return (c > 1 && !((c - 1) & (c - 2)) && sh < w) ||
           (!sh && c > 3 && !(c & (c + 1)) && std::bit_width(c) < w);
}

inline bool a64_vir_value_is_integer_constant(const vir::Function *f,
                                                     uint32_t v)
{
    return a64_vir_value_is_constant(f, v) && f->insns[v].op == vir::Op::Iconst;
}

inline bool a64_vir_value_is_zero(const vir::Function *f, uint32_t v)
{
    return a64_vir_value_is_constant(f, v) &&
           (f->insns[v].op == vir::Op::Iconst ||
            f->insns[v].op == vir::Op::Fconst) &&
           !f->insns[v].b && !f->insns[v].c;
}

/* x ^ -1, a complement: mvn.  (No logical immediate is all ones) */
inline bool a64_vir_is_complement(const vir::Function *f, const vir::Insn &in)
{
    if (in.op != vir::Op::Xor || !a64_vir_value_is_integer_constant(f, in.b))
        return false;
    const int64_t k = a64_vir_constant_integer(&f->insns[in.b]);
    return (in.type == vir::Type::I32 ? static_cast<int32_t>(k) : k) == -1;
}

inline bool a64_vir_value_is_memory_address(
    const vir::Function *f,
    uint32_t v) /* an address a load or store uses directly */
{
    return a64_vir_value_is_constant(f, v) &&
           (f->insns[v].op == vir::Op::Slotaddr ||
            f->insns[v].op == vir::Op::Symaddr);
}

inline int a64_vir_value_is_64_bit(const vir::Function *f, uint32_t v)
{
    return f->insns[v].type != vir::Type::I32;
} /* 64-bit */

/* in is a constant plus 0: one made in front of a loop (hoist-small-constants, loop-bases) */
inline bool a64_vir_insn_is_constant(const vir::Function *f, const vir::Insn &in)
{
    return (in.op == vir::Op::Ptradd || in.op == vir::Op::Add) &&
           a64_vir_value_is_constant(f, in.a) && a64_vir_value_is_zero(f, in.b);
}

/* the icmp in compares 64 bits */
inline int a64_vir_compare_is_64_bit(const vir::Function *f, const vir::Insn &in)
{
    return !(in.flags & vir::VirInsnFlagLowHalf) &&
           a64_vir_value_is_64_bit(f, in.a);
}

/* log2 of the bytes that the load or store m takes */
inline int a64_vir_access_size_log2(const vir::Function *f, const vir::Insn *m)
{
    vir::Type type = m->type;
    if (m->op == vir::Op::Store)
        type = f->insns[m->b].type;
    if (vir::type_is_vector(type) &&
        !(m->op == vir::Op::Store && m->flags & vir::VirInsnFlagLowLane))
        return 4;
    return vir::insn_width_log2(m->flags);
}

inline int a64_vir_general_register(uint8_t r)
{
    if (r == vir::VirRegisterScratch0)
        return RX16;
    return vir::register_number(r);
}

inline int a64_vir_vector_register(uint8_t r)
{
    return r == vir::VirRegisterScratch1 ? 31 : vir::register_number(r);
}

inline bool a64_vir_register_is_float(uint8_t r)
{
    return r == vir::VirRegisterScratch1 ||
           (r != vir::VirRegisterScratch0 && r < 128 &&
            vir::register_class_of(r));
}

inline int a64_vir_slot_size_log2(const A64VirContext *context,
                                         uint32_t s)
{
    if (context->allocation->slot_sizes[s] == 4) {
        return 2;
    }
    return 3;
}

/* a branch's condition: flags (r < 0) or register r against zero (cc EQ or NE) */
struct A64VirCondition {
    int code, register_number, is_64_bit, bit;
}; /* bit >= 0: of r (tbz, tbnz) */

/* a folded value: used once, by the next instruction, never in a slot */
inline bool a64_vir_value_is_folded(const A64VirContext *context,
                                           uint32_t v)
{
    return context->uses[v] == 1 &&
           context->allocation->slot[v] == vir::BLOCK_NONE;
}

struct A64VirChain;

extern thread_local A64VirThreadState a64_vir_thread_state_instance;
extern const uint8_t a64_vir_integer_condition_codes[10];
extern const int8_t a64_vir_float_condition_codes[8];
extern const uint8_t a64_vir_condition_swapped[10];

VNORETURN VCOLD void a64_vir_fail(A64VirContext *context,
                                        const char *why);
} // namespace codegen
namespace codegen
{
namespace a64
{
/* the operand words of a call of signature w; parameter in's word */
uint32_t vir_signature_word_count(const uint32_t *w);
uint32_t vir_parameter_word(const vir::Function *f, const vir::Insn *in);
/* a variadic function (AAPCS64, not Apple's): the unnamed x and q registers into their
   save areas, first thing in the body; the va_list fields va_start writes */
void vir_variadic_save_areas_store(A64VirContext *context);
void vir_variadic_words_store(A64VirContext *context);
void vir_va_list_initialise(CodegenContext *e, int base, int64_t offset,
                                  int t);
} // namespace a64
/* signature `sig`, a preserve_none one, is not variadic and has a register for each argument */
bool a64_vir_preserve_none_fits(const vir::Function *f, uint32_t sig);
/* whether a call passes an argument on the stack */
bool a64_vir_call_has_stack_arguments(vir::Target target, const vir::Function *f,
                                      const vir::Insn &call);
uint32_t a64_vir_arguments_assign(vir::Target target, const uint32_t *w,
                                  common::VspanRange<A64VirArgument> out,
                                  int32_t *stk,
                                  uint32_t *named_general = nullptr,
                                  uint32_t *named_float = nullptr);
bool a64_vir_insn_is_big_memory(const vir::Function *f,
                                      const vir::Insn *in);
/* scalable: for a function of the SVE procedure call standard */
void a64_vir_registers_describe(vir::TargetRegisters *r, bool fcs,
                                bool scalable);
void a64_vir_float_bits_materialize(CodegenContext *e, uint64_t bits,
                                    bool is_double, int vd, int t);
int a64_vir_operand_general_register(A64VirContext *context, uint32_t k,
                                           int t);
int a64_vir_operand_float_register(A64VirContext *a64_vir_context,
                                         uint32_t k);
void a64_vir_register_spill(A64VirContext *l_context, uint8_t src,
                                  uint32_t s, int t);
void vl_edit(A64VirContext *context, const vir::Edit *x);
/* value v, a constant or in its spill slot, to register dst, through general
   register t */
void a64_vir_register_load(A64VirContext *context, uint8_t dst,
                                 uint32_t v, int t);
void a64_vir_edge_moves_emit(A64VirContext *context, uint32_t g);
uint32_t a64_vir_block_label(A64VirContext *context, uint32_t t);
bool a64_vir_block_is_skipped(A64VirContext *context2, uint32_t b);
uint32_t a64_vir_block_fallthrough(A64VirContext *context3);
uint32_t a64_vir_successor_label(A64VirContext *context4, uint32_t b,
                                       uint32_t k, uint32_t to);
bool a64_vir_edge_is_plain(A64VirContext *context5, uint32_t b,
                                 uint32_t k);
int a64_vir_integer_compare_lower(A64VirContext *context6,
                                        const vir::Insn *in);
void a64_vir_float_compare_lower(A64VirContext *context7,
                                       const vir::Insn *in);
bool a64_vir_compare_chain_lower(A64VirContext *context8, uint32_t b,
                                       uint32_t i);
void a64_vir_compare_chained_lower(A64VirContext *context9,
                                         const vir::Insn *in, bool isor);
uint32_t a64_vir_flag_readers(const A64VirContext *context, uint32_t b,
                              uint32_t i, uint32_t *last);
int a64_vir_condition_flags_get(A64VirContext *context10,
                                      const vir::Insn *in);
A64VirCondition a64_vir_branch_condition_get(A64VirContext *context11,
                                                   const vir::Insn *in);
void a64_vir_branch_conditional_emit(CodegenContext *e, A64VirCondition c,
                                           bool inv, uint32_t l);
bool a64_vir_register_is_kept(const A64VirContext *context12, uint8_t r,
                                    uint32_t upto);
bool a64_vir_test_branch_fold(A64VirContext *context13, uint32_t b,
                                    uint32_t i);
CodegenLvalue a64_vir_address_get(A64VirContext *context14, uint32_t w,
                                        int t);
void a64_vir_load_lower(A64VirContext *context15, uint32_t i,
                              const vir::Insn *in, uint8_t res);
void a64_vir_store_lower(A64VirContext *context16, const vir::Insn *in);
void a64_vir_memory_block_lower(A64VirContext *context17,
                                      const vir::Insn *in);
void a64_vir_call_lower(A64VirContext *context18, uint32_t b, uint32_t i,
                              const vir::Insn *in);
void a64_vir_parameter_lower(A64VirContext *context19,
                                   const vir::Insn *in, uint8_t res);
void a64_vir_switch_lower(A64VirContext *context20, uint32_t b,
                                const vir::Insn *in);
bool a64_vir_pointer_fold(A64VirContext *context21, uint32_t b,
                                uint32_t i);
bool a64_vir_chain_info_get(const A64VirContext *context22, uint32_t b,
                                  uint32_t c, A64VirChain *x);
bool a64_vir_chain_fold(A64VirContext *context23, uint32_t b, uint32_t i,
                              uint8_t res);
uint32_t a64_vir_block_chase(A64VirContext *context24, uint32_t t);
void a64_vir_scalable_access(CodegenContext *e, bool load,
                             A64VirScalable kind, int number, int base,
                             int multiple = 0);
bool a64_vir_signature_is_scalable(const uint32_t *w);
void a64_vir_scalable_parameters_store(A64VirContext *context);
void a64_vir_scalable_result_load(A64VirContext *context);
void a64_vir_scalable_callee_saved(A64VirContext *context, bool restore, int t);
bool a64_vir_scalable_must_save(const cc::Unit *c, const vir::Function *f);
void a64_vir_return_lower(A64VirContext *context26);
/* the general registers the returns leave the result in (bit r: xr) */
uint32_t a64_vir_result_registers(const vir::Function *f);
void a64_vir_goto_emit(A64VirContext *context27, uint32_t b, uint32_t t);
bool a64_vir_call_is_sibling_candidate(A64VirContext *context28,
                                             uint32_t b, uint32_t i);
bool a64_vir_vector_lower(A64VirContext *context29, const vir::Insn *in,
                                uint8_t res);
/* vector-moves.cpp: vd = the 16 bytes (through x16); vd = the vshuffle in (through x16 and v31) */
void a64_vir_vector_constant(CodegenContext *e, uint64_t low, uint64_t high,
                             int vd);
void a64_vir_neon_lower(A64VirContext *context, const vir::Insn &in, int vd);
void a64_vir_shuffle_lower(A64VirContext *context, const vir::Insn &in, int vd);
/* a float with zeros above it, a vinsert into a vsplat, is a bitcast of the float: in its register.  With
   A64_VIR_CLEARS_ABOVE an fmov that makes the zeros.  The types no longer fit: behind every pass */
inline constexpr uint16_t A64_VIR_CLEARS_ABOVE = 1;
void a64_vir_lanes_prepare(vir::Function *f);
void a64_vir_insn_lower(A64VirContext *context30, uint32_t b, uint32_t i,
                              uint8_t res);
void a64_vir_function_body_lower(A64VirContext *context31);

/* inline-assembly.cpp */
void a64_vir_asm_lower(A64VirContext *context32, uint32_t b,
                             const vir::Insn *in, uint8_t res);
void a64_vir_sve_access(common::Buffer *rb, const char *op, uint32_t d);
void a64_vir_pair_access(common::Buffer *rb, const char *op, uint32_t d);
/* moves.cpp: a move between VIR register bytes of one class */
void a64_vir_register_copy(A64VirContext *context33, uint8_t dst,
                                 uint8_t src);

} // namespace codegen

} // extern "C++"
