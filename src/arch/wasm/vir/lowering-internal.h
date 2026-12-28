/*
 * The WebAssembly lowering's own declarations (arch/wasm/vir/): VIR to the
 * text arch/wasm/as assembles.  doc/PLAN-wasm.md has the design.
 *
 * A value is a local.  No register allocation runs: the engine allocates.
 * The frame is on the linear stack below __stack_pointer: the outgoing
 * argument area first (copies of arguments passed by address, a variadic
 * call's buffer), the slots above it.
 */
#ifndef VCC_WASM_VIR_LOWERING_INTERNAL_H
#define VCC_WASM_VIR_LOWERING_INTERNAL_H

#include <string_view>
#include <array>

#include "arch/wasm/features.h"
#include "common/attributes.h"
#include "common/span.h"
#include "common/vector.h"
#include "../../../codegen/codegen-internal.h"
#include "../../../codegen/vir/builder.h"
#include "../../../codegen/vir/lowering-driver.h"

namespace codegen::wasm
{

/* a function type: one letter per parameter (i i32, l i64, f f32, d f64,
   v v128), and the result's, 0 for none */
struct Signature {
    common::vector<char> parameters;
    char result = 0;
};

/* how the blocks nest (control-flow.cpp), per block; vir::BLOCK_NONE for none */
struct Structure {
    bool is_ladder{};               /* no structure: the ladder in its loop */
    common::vector<uint32_t> order; /* the reverse postorder number */
    common::vector<uint32_t> sequence; /* the blocks in that order */
    common::vector<uint32_t> loop;     /* the header of its innermost loop */
    common::vector<uint32_t> loop_parent, loop_depth; /* a header's */
    common::vector<uint32_t> first_child, first_follower, next_sibling;
    /* the label a branch to it names now, counted from the outermost, and
       how many are open; the block whose code follows without a label */
    common::vector<uint32_t> label;
    uint32_t labels{}, next{};
};

/* a value of 64 bits that its low half is, extended by either or both */
inline constexpr uint8_t FitNone = 0, FitUnsigned = 1, FitSigned = 2;

/* a line `local.get`, `.set` or `.tee` of the body */
struct LocalLine {
    uint32_t start = 0; /* in the body's text */
    uint32_t local = 0;
    char operation = 0; /* g, s or t */
};

struct Lowering {
    CodegenContext *context{};
    cc::Unit *unit{};
    vir::Function *function{};
    common::Buffer *out{}; /* the body's text */
    bool is_32{};          /* wasm32: an address is an i32 */
    uint32_t features{};   /* ::wasm::Feature bits */
    bool has_simd{};       /* simd128: a vector of 16 bytes is a v128 */
    /* per value: its local, UINT32_MAX for none */
    common::vector<uint32_t> locals;
    /* per value: the instruction whose code computes it: its own, or the
       one at the root of the tree of operands it is in, UINT32_MAX for
       every one that reads it (expression.cpp) */
    common::vector<uint32_t> place;
    /* by value: one instruction reads it, and once */
    common::vector<uint8_t> read_once;
    /* the locals after the parameters, a letter each */
    common::vector<char> local_types;
    uint32_t parameter_count{};
    /* the body's lines that name a local, and each local's number in the end
       (locals.cpp) */
    common::vector<LocalLine> local_lines;
    common::vector<uint32_t> local_numbers;
    bool has_assembly{};
    /* per argument group: its first parameter */
    common::vector<uint32_t> group_parameters;
    Signature signature;
    uint32_t variadic_parameter{}; /* the buffer of unnamed arguments */
    /* the frame's lowest address; the stack pointer at entry; the block to
     run next (a backward branch goes through the dispatch) */
    uint32_t frame_local{}, entry_stack_local{}, block_local{};
    /* the local an __externref_t's slot is, UINT32_MAX: none yet */
    common::vector<uint32_t> slot_references;
    common::vector<int64_t> slot_offsets; /* from the frame's top, negative */
    uint64_t outgoing_bytes{}, frame_bytes{};
    uint32_t frame_alignment{};
    bool has_frame{}, has_indirect_branch{};
    /* -fstack-protector*: the canary's place from the frame's lowest
       address, above every slot; UINT64_MAX without one */
    uint64_t canary_offset = UINT64_MAX;
    /* per value: where a wide one (wide.cpp) is in the frame, from its
     lowest address; UINT64_MAX for the others */
    common::vector<uint64_t> wide_offsets;
    uint32_t scratch_local{}; /* an i64 */
    /* wasm32, per value of 64 bits whose local is an i32: how it widens (Fit) */
    common::vector<uint8_t> short_fit;
    /* the result is written through parameter 0 (no sret of VIR's: a
     result of several words, or of a vector) */
    bool result_by_address{};
    /* -mtail-call: whether a call right before a return may be a jump
       (nothing refers to the frame) */
    bool may_tail_call{};
    /* with an alloca: the stack pointer it last set, which an exception
       caught or a longjmp returns to; UINT32_MAX without one */
    uint32_t dynamic_stack_local{};
    uint32_t block{};   /* the one being lowered */
    uint32_t nesting{}; /* the ifs open around the instruction */
    /* the functions named, for their .functype lines: a reference and where
     its signature's letters are in signature_text */
    common::vector<uint32_t> declared;
    common::vector<char> declarations; /* the lines themselves */
    common::vector<const char *> library_declared;
    /* setjmp (calls.cpp, "setjmp and longjmp"): the block of each call of
     it, in order; the one a longjmp came back to, from 1, or 0; what that
     setjmp returns then; where in the frame the activation's identity is */
    common::vector<uint32_t> setjmp_blocks;
    uint32_t setjmp_count{}, resume_local{}, setjmp_value_local{};
    uint64_t setjmp_identity{};
    /* exceptions (function.cpp, "exceptions"): the landing pads' blocks
     (a pad's place here is its number for the personality routine) and
     their actions; the exception caught and its selector; the tables */
    common::vector<uint32_t> pad_blocks, pad_actions;
    uint32_t exception_local{}, selector_local{};
    bool has_invoke{};
    CodegenEhLsda tables{};
    Structure structure;
    uint32_t debug_location = UINT32_MAX; /* -g: the last row's */
};

VPRIV VNORETURN VCOLD void fail(Lowering *lowering, const char *what);

/* peephole.cpp */
/* whether `text`, an instruction, is written in some shorter way, together
   with the last ones */
VPRIV bool line_combine(Lowering *lowering, std::string_view text);
/* the i32 on the stack is only asked whether it is zero */
VPRIV void condition_shorten(Lowering *lowering);
VPRIV std::string_view last_line(const Lowering *lowering);

/* expression.cpp */
VPRIV uint8_t value_fit(const Lowering *lowering, uint32_t value);
/* which values' locals are an i32 (short_fit) */
VPRIV void short_values_find(Lowering *lowering);

/* control-flow.cpp */
VPRIV void returns_spread(vir::Function *f);

/* locals.cpp */
/* the line `text` of `local`, about to be written */
VPRIV void local_line_record(Lowering *lowering, const char *text,
                             uint64_t local);
/* once the body is written: local_numbers, and local_types as they are then */
VPRIV void locals_number(Lowering *lowering);
/* the body with the locals so numbered */
VPRIV void body_append(const Lowering *lowering, common::Buffer *out);

/* calls.cpp */
VPRIV char type_letter(const Lowering *lowering, vir::Type type);
VPRIV const char *letter_name(char letter);
VPRIV void signature_of_vir(Lowering *lowering, const uint32_t *words,
                            Signature *signature);
VPRIV void signature_append(common::Buffer *out, const Signature &signature);
VPRIV bool signatures_equal(const Signature &a, const Signature &b);
/* a parameter or result piece of a register group: its letter; W for a
   piece of two i64 */
VPRIV char group_piece_letter(const Lowering *lowering, const uint32_t *group,
                              uint32_t piece);

/* instructions.cpp */
/* -g: what comes next computes `value`; the location before it, for
   debug_row_leave once that is done */
VPRIV uint32_t debug_row_enter(Lowering *lowering, uint32_t value);
VPRIV void debug_row_leave(Lowering *lowering, uint32_t outer);
VPRIV void instruction_lower(Lowering *lowering, uint32_t value);
VPRIV void value_push(Lowering *lowering, uint32_t value);
VPRIV void value_pop(Lowering *lowering, uint32_t value);
VPRIV void line(Lowering *lowering, const char *text);
VPRIV void code_shorten(Lowering *lowering, size_t bytes);
VPRIV bool code_drop(Lowering *lowering, std::string_view text);
/* an address of a small copy: the value it is, or a local, and bytes on */
struct CopyAddress {
    uint32_t value = 0;
    uint32_t local = UINT32_MAX;
    uint64_t offset = 0;
};
VPRIV CopyAddress copy_address(Lowering *lowering, uint32_t value);
VPRIV bool copy_is_small(const Lowering *lowering, uint64_t size);
VPRIV void copy_small(Lowering *lowering, const CopyAddress &to,
                      const CopyAddress &from, uint64_t size);
VPRIV void line_unsigned(Lowering *lowering, const char *text, uint64_t n);
VPRIV void integer_constant(Lowering *lowering, char letter, int64_t value);
VPRIV void address_constant(Lowering *lowering, int64_t value);
VPRIV void address_narrow(Lowering *lowering);
VPRIV void address_widen(Lowering *lowering);
VPRIV void address_push(Lowering *lowering, uint32_t value);
VPRIV const char *address_type(const Lowering *lowering);
/* an address's type letter and size in memory */
inline char address_letter(bool is_32)
{
    if (is_32)
        return 'i';
    return 'l';
}
inline char address_letter(const Lowering *lowering)
{
    return address_letter(lowering->is_32);
}
inline uint32_t address_bytes(const Lowering *lowering)
{
    if (lowering->is_32)
        return 4;
    return 8;
}
/* the sum of the two addresses on the stack */
VPRIV void address_add(Lowering *lowering);
/* log2 of the size of a value of type `letter` in memory */
inline uint32_t letter_log2(char letter)
{
    if (letter == 'i' || letter == 'f')
        return 2;
    if (letter == 'v')
        return 4;
    return 3;
}
/* the end of an operation's name that says how its integer is read */
inline const char *sign_suffix(bool is_signed)
{
    if (is_signed)
        return "s";
    return "u";
}
VPRIV uint32_t local_new(Lowering *lowering, char letter);
VPRIV bool reference_is_function(const Lowering *lowering, uint32_t reference);

VPRIV void call_lower(Lowering *lowering, uint32_t value);
VPRIV uint64_t call_outgoing_bytes(Lowering *lowering, const vir::Insn *call);
VPRIV void variadic_argument_lower(Lowering *lowering, uint32_t value);
VPRIV void function_reference_declare(Lowering *lowering, uint32_t reference);
VPRIV void condition_push(Lowering *lowering, uint32_t value);
VPRIV void function_declare(Lowering *lowering, uint32_t reference,
                            const Signature &signature);
/* a call of the runtime library's `name`, its arguments on the stack:
   parameters is a letter each, result one or 0 */
VPRIV int call_jump_kind(Lowering *lowering, const vir::Insn *call);
VPRIV void setjmp_region_open(Lowering *lowering);
VPRIV void setjmp_catch_lower(Lowering *lowering);
VPRIV void library_data_push(Lowering *lowering, const char *name);
VPRIV void label_push(Lowering *lowering, const char *label, uint32_t number);
VPRIV void library_thread_local_push(Lowering *lowering, const char *name);
VPRIV void thread_local_push(Lowering *lowering, uint32_t reference);
VPRIV void declaration_add(Lowering *lowering, const char *directive,
                           const char *name, std::string_view rest);
VPRIV void outside_names_append(cc::Unit *c, common::Buffer *b,
                                uint32_t reference);
VPRIV void thread_global_declare(Lowering *lowering, const char *name);
VPRIV void tag_declare(Lowering *lowering, const char *tag);
VPRIV void library_call(Lowering *lowering, const char *name,
                        const char *parameters, char result);

/* inline-assembly.cpp */
VPRIV void assembly_lower(Lowering *lowering, uint32_t value);

/* wide.cpp */
/* the scalar on the stack to part `piece` of a multi value */
VPRIV void wide_piece_pop(Lowering *lowering, uint32_t value, uint32_t piece,
                          char letter);
/* whether values of the type are in the frame, not in a local */
VPRIV bool type_is_wide(const Lowering *lowering, vir::Type type);
/* ... and it is a vector */
VPRIV bool vector_is_wide(const Lowering *lowering, vir::Type type);
/* where part `piece` of the multi value `in` is, from its first byte */
VPRIV uint32_t wide_piece_offset(const Lowering *lowering, const vir::Insn *in,
                                 uint32_t piece);
VPRIV uint32_t type_wide_bytes(vir::Type type);
VPRIV void wide_address_push(Lowering *lowering, uint32_t value);
VPRIV void wide_word_push(Lowering *lowering, uint32_t value, uint32_t word);
VPRIV void wide_word_pop(Lowering *lowering, uint32_t value, uint32_t word);
VPRIV void wide_store_to(Lowering *lowering, uint32_t value,
                         uint32_t address_local, uint64_t offset);
VPRIV void wide_copy(Lowering *lowering, uint32_t to, uint32_t from);
/* instructions.cpp: the float on the stack to an integer */
VPRIV void float_truncate(Lowering *lowering, char from, char to,
                          bool is_signed);
VPRIV bool wide_instruction_lower(Lowering *lowering, uint32_t value);
/* simd.cpp: a vector operation of simd128, its result on the stack; false:
   it is none */
VPRIV bool simd_push(Lowering *lowering, const vir::Insn *in);
VPRIV bool simd_reads_once(const Lowering *lowering, const vir::Insn *in);
/* whether a signature's result, a register group, comes back in memory the
   caller names in a first parameter */
VPRIV bool result_is_by_address(const uint32_t *words);

/* the function's parameter as a value of type `want` */
VPRIV void parameter_push(Lowering *lowering, const vir::Insn *in, char want);
/* expression.cpp */
VPRIV bool is_parameter(const Lowering *lowering, const vir::Insn *in);
VPRIV void expressions_find(Lowering *lowering);
/* an integer's low half, or an address of wasm32, as an i32 */
VPRIV void low_push(Lowering *lowering, uint32_t value);
VPRIV bool low_compute(Lowering *lowering, const vir::Insn *in);
VPRIV uint32_t access_address_push(Lowering *lowering, uint32_t value);
VPRIV void extend(Lowering *lowering, char letter, uint32_t bytes,
                  bool is_signed);
/* the load as a value of type `letter`, its own or an i64's low half */
VPRIV void load_lower(Lowering *lowering, const vir::Insn *in, char letter);
/* the value's local as it is: an address of wasm32 is an i32 there */
VPRIV void local_get(Lowering *lowering, uint32_t value);
VPRIV void local_set(Lowering *lowering, uint32_t value);
/* control-flow.cpp */
VPRIV void control_flow_analyse(Lowering *lowering);
VPRIV void control_flow_lower(Lowering *lowering);
/* the end of the block being lowered: to `target` */
VPRIV void jump(Lowering *lowering, uint32_t target);
VPRIV void dispatch_jump(Lowering *lowering);
VPRIV void branch_lower(Lowering *lowering, const vir::Insn *in);
VPRIV void switch_lower(Lowering *lowering, const vir::Insn *in);

/* function.cpp */
VPRIV void block_lower(Lowering *lowering, uint32_t b);
/* the stack pointer as the activation had it, after a catch */
VPRIV void stack_pointer_reset(Lowering *lowering);
VPRIV void terminator_lower(Lowering *lowering, uint32_t value);
VPRIV void epilogue(Lowering *lowering);

} // namespace codegen::wasm

#endif
