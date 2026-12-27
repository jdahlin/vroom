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

struct Lowering {
    CodegenContext *context{};
    cc::Unit *unit{};
    vir::Function *function{};
    common::Buffer *out{}; /* the body's text */
    bool is_32{};          /* wasm32: an address is an i32 */
    uint32_t features{};   /* ::wasm::Feature bits */
    /* per value: its local, UINT32_MAX for none */
    common::vector<uint32_t> locals;
    /* the locals after the parameters, a letter each */
    common::vector<char> local_types;
    uint32_t parameter_count{};
    /* per argument group: its first parameter */
    common::vector<uint32_t> group_parameters;
    Signature signature;
    uint32_t variadic_parameter{}; /* the buffer of unnamed arguments */
    /* the frame's lowest address; the stack pointer at entry; the block to
     run next (a backward branch goes through the dispatch) */
    uint32_t frame_local{}, entry_stack_local{}, block_local{};
    common::vector<int64_t> slot_offsets; /* from the frame's top, negative */
    uint64_t outgoing_bytes{}, frame_bytes{};
    uint32_t frame_alignment{};
    bool has_frame{}, has_dispatch{}, has_indirect_branch{};
    /* -fstack-protector*: the canary's place from the frame's lowest
       address, above every slot; UINT64_MAX without one */
    uint64_t canary_offset = UINT64_MAX;
    /* per value: where a wide one (wide.cpp) is in the frame, from its
     lowest address; UINT64_MAX for the others */
    common::vector<uint64_t> wide_offsets;
    uint32_t scratch_local{}; /* an i64 */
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
};

VPRIV VNORETURN VCOLD void fail(Lowering *lowering, const char *what);

/* calls.cpp */
VPRIV char type_letter(const Lowering *lowering, vir::Type type);
VPRIV const char *letter_name(char letter);
VPRIV void signature_of_vir(Lowering *lowering, const uint32_t *words,
                            Signature *signature);
VPRIV void signature_append(common::Buffer *out, const Signature &signature);
VPRIV bool signatures_equal(const Signature &a, const Signature &b);
/* a parameter or result piece of a register group: its letter; W for a
   wide piece, two i64 */
VPRIV char group_piece_letter(const Lowering *lowering, const uint32_t *group,
                              uint32_t piece);

/* instructions.cpp */
VPRIV void instruction_lower(Lowering *lowering, uint32_t value);
VPRIV void value_push(Lowering *lowering, uint32_t value);
VPRIV void value_pop(Lowering *lowering, uint32_t value);
VPRIV void line(Lowering *lowering, const char *text);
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
VPRIV void tag_declare(Lowering *lowering, const char *tag);
VPRIV void library_call(Lowering *lowering, const char *name,
                        const char *parameters, char result);

/* inline-assembly.cpp */
VPRIV void assembly_lower(Lowering *lowering, uint32_t value);

/* wide.cpp */
/* the scalar on the stack to part `piece` of a multi value */
VPRIV void wide_piece_pop(Lowering *lowering, uint32_t value, uint32_t piece,
                          char letter);
VPRIV bool type_is_wide(vir::Type type);
VPRIV uint32_t type_wide_bytes(vir::Type type);
VPRIV void wide_address_push(Lowering *lowering, uint32_t value);
VPRIV void wide_word_push(Lowering *lowering, uint32_t value, uint32_t word);
VPRIV void wide_word_pop(Lowering *lowering, uint32_t value, uint32_t word);
VPRIV void wide_store_to(Lowering *lowering, uint32_t value,
                         uint32_t address_local, uint64_t offset);
VPRIV void wide_copy(Lowering *lowering, uint32_t to, uint32_t from);
VPRIV bool wide_instruction_lower(Lowering *lowering, uint32_t value);
/* whether a signature's result, a register group, comes back in memory the
   caller names in a first parameter */
VPRIV bool result_is_by_address(const uint32_t *words);

/* function.cpp */
/* the stack pointer as the activation had it, after a catch */
VPRIV void stack_pointer_reset(Lowering *lowering);
VPRIV void terminator_lower(Lowering *lowering, uint32_t value);
VPRIV void epilogue(Lowering *lowering);

} // namespace codegen::wasm

#endif
