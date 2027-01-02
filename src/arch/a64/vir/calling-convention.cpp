/* arm64 lowering of VIR: the ABI (AAPCS64, Apple's), the fixed operands of calls, parameters and returns, and the registers offered to the allocator. */
module;

#include <array>
#include <stdint.h>
#include <utility>
#include "common/literal.h"
#include "port/stack-guard.h"

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

namespace
{
/* the words a group of signature w passes: a register piece each, one (its
   copy's address) for a record in memory */
uint32_t a64_vir_group_word_count(uint32_t w0)
{
    if (vir::group_kind(w0) == vir::VirGroupMem)
        return 1;
    return vir::group_piece_count(w0);
}

/* an SVE group's register file, by its size */
A64VirScalable scalable_kind(uint32_t w1)
{
    if (vir::group_size(w1) == vir::SCALABLE_PREDICATE_BYTES)
        return A64VirScalable::Predicate;
    return A64VirScalable::Vector;
}
} // namespace

namespace a64
{
/* x(ngrn)-x7 in a 64-byte area, v(nsrn)-v7
   16 bytes each in a 128-byte one (none under -mgeneral-regs-only, as clang: __vr_offs 0) */
void vir_variadic_save_areas_store(A64VirContext *context)
{
    CodegenContext *e = context->context;
    vir::Function *f = context->function;
    A64VirArgument none{};
    int32_t stk = 0;
    uint32_t ngr = 0, nfr = 0;

    a64_vir_arguments_assign(f->target, &f->extra[f->signature],
                             common::vspan(&none, 0), &stk, &ngr, &nfr);
    e->named_general_register_count = static_cast<int>(ngr);
    e->named_stack_bytes = stk;
    e->variadic_register_save_slot = a64_frame_slot_allocate(e, 64, 16);
    for (int r = static_cast<int>(ngr); r < 8; r++)
        a64_record_emit_memory(e, A64OpSt, 3, 0, r, A64RegisterFrame,
                               e->variadic_register_save_slot + 8 * r);
    if (e->compile_context->o->general_regs_only) {
        e->named_vector_register_count = 8;
        e->variadic_vector_save_slot = e->variadic_register_save_slot - 64;
        return;
    }
    e->named_vector_register_count = static_cast<int>(nfr);
    e->variadic_vector_save_slot = a64_frame_slot_allocate(e, 128, 16);
    for (int r = static_cast<int>(nfr); r < 8; r++)
        vr_store(e, 16, r, A64RegisterFrame,
                 e->variadic_vector_save_slot + 16 * r);
}

/* the va_list at base+offset (t a scratch register): __stack, __gr_top, __vr_top,
   __gr_offs, __vr_offs, as va_start_ in arch/a64/codegen/builtin.cpp */
void vir_va_list_initialise(CodegenContext *e, int base, int64_t offset, int t)
{
    a64_record_emit_immediate(e, A64OpAddi, 1, t, RFp,
                              16 + e->named_stack_bytes);
    a64_record_emit_memory(e, A64OpSt, 3, 0, t, base, offset);
    a64_record_emit_immediate(e, A64OpAddi, 1, t, A64RegisterFrame,
                              e->variadic_register_save_slot + 64);
    a64_record_emit_memory(e, A64OpSt, 3, 0, t, base, offset + 8);
    a64_record_emit_immediate(e, A64OpAddi, 1, t, A64RegisterFrame,
                              e->variadic_vector_save_slot + 128);
    a64_record_emit_memory(e, A64OpSt, 3, 0, t, base, offset + 16);
    a64_record_emit_move_immediate(e, 0, t,
                                   -(8 - e->named_general_register_count) * 8);
    a64_record_emit_memory(e, A64OpSt, 2, 0, t, base, offset + 24);
    a64_record_emit_move_immediate(e, 0, t,
                                   -(8 - e->named_vector_register_count) * 16);
    a64_record_emit_memory(e, A64OpSt, 2, 0, t, base, offset + 28);
}

/* the operand words of a call of signature w: the result's address first when
   the result is in memory, then each group's words */
uint32_t vir_signature_word_count(const uint32_t *w)
{
    uint32_t n = vir::group_kind(w[1]) == vir::VirGroupSret;

    for (uint32_t g = 0; g < vir::signature_group_count(w[0]); g++)
        n += a64_vir_group_word_count(w[3 + 2 * g]);
    return n;
}

/* the operand word of parameter in (group in->a, piece in->b) of f */
uint32_t vir_parameter_word(const vir::Function *f, const vir::Insn *in)
{
    const uint32_t *w = &f->extra[f->signature];
    uint32_t word = vir::group_kind(w[1]) == vir::VirGroupSret;

    if (in->a == vir::GROUP_RESULT)
        return 0;
    for (uint32_t g = 0; g < in->a; g++)
        word += a64_vir_group_word_count(w[3 + 2 * g]);
    return word + in->b;
}
/* arm64 Windows: the register words a va_list reaches, in the 64 bytes the
   prologue left below the arguments on the stack (a64_function_finish) */
void vir_variadic_words_store(A64VirContext *context)
{
    CodegenContext *e = context->context;
    vir::Function *f = context->function;
    A64VirArgument none{};
    int32_t stk = 0;
    uint32_t ngr = 0;

    a64_vir_arguments_assign(f->target, &f->extra[f->signature],
                             common::vspan(&none, 0), &stk, &ngr);
    for (int r = static_cast<int>(ngr); r < 8; r++)
        a64_record_emit_memory(e, A64OpSt, 3, 0, r, RFp, 16 + 8 * r);
}
} // namespace a64

/*
 * Where each operand word of signature w goes (AAPCS64 C.1-C.16; Apple:
 * unnamed arguments on the stack, named scalars packed): the result's
 * address in x8, a scalar in the next x or v register, a record's words in
 * consecutive x registers (an even pair first for one aligned to 16, not on
 * Apple) or all on the stack once they do not fit, a record in memory as its
 * copy's address.  Returns the word count, *stk the bytes of stack arguments.
 */
uint32_t a64_vir_arguments_assign(vir::Target target, const uint32_t *w,
                                  common::VspanRange<A64VirArgument> out,
                                  int32_t *stk, uint32_t *named_general,
                                  uint32_t *named_float)
{
    uint32_t ng = vir::signature_group_count(w[0]), ngr = 0, nfr = 0, nw = 0;
    uint32_t predicates = 0;
    int32_t s = 0;
    const bool darwin = target == vir::Target::A64Darwin;
    /* arm64 Windows, a variadic function (Microsoft's "ARM64 ABI
       conventions", addendum: variadic functions): the words of an imaginary
       stack, the first 64 bytes of which are in x0-x7 */
    const bool words = target == vir::Target::A64Windows &&
                       vir::signature_is_variadic(w[0]) != 0;
    /* preserve_none, as LLVM's CC_AArch64_Preserve_None: x20 to x28, then x0 to x7, a result's address first.  (Then x9 to
       x15, which this lowering uses itself: a function with that many is refused.)  An integer of 8 or 16 bits is in the
       first of x0 to x7 that is left, as in the C convention. */
    const bool none = vir::signature_preserves_none(w[0]);
    const uint32_t registers = none ? 17 : 8;
    uint32_t taken = 0; /* of preserve_none's, by place */
    auto general = [&](bool is_small = false) {
        if (!none)
            return vir::register_make(0, ngr++);
        uint32_t r = is_small ? 9 : 0;
        while (taken >> r & 1)
            r++;
        taken |= 1u << r;
        ngr++;
        return vir::register_make(0, r < 9 ? 20 + r : r - 9);
    };
    auto put = [&](A64VirArgument a) {
        if (nw < out.size())
            out[nw] = a;
        nw++;
    };

    if (vir::group_kind(w[1]) == vir::VirGroupSret &&
        (vir::group_flags(w[1]) & vir::GROUP_SCALABLE))
        put(A64VirArgument{.reg = vir::VirRegisterNone,
                           .size = 8,
                           .stack_offset = 0,
                           .scalable = scalable_kind(w[2]),
                           .is_scalable_result = true});
    else if (vir::group_kind(w[1]) == vir::VirGroupSret)
        put(A64VirArgument{.reg = none ? general() : vir::register_make(0, 8),
                           .size = 8,
                           .stack_offset = 0});
    for (uint32_t g = 0; g < ng; g++) {
        uint32_t w0 = w[3 + 2 * g], w1 = w[4 + 2 * g],
                 pc = vir::group_class(w0, 0), size = vir::group_size(w1);
        bool in_registers =
            !(darwin && (vir::group_flags(w0) & vir::GROUP_UNNAMED));

        if (vir::group_kind(w0) == vir::VirGroupReg &&
            !vir::group_piece_count(w0))
            continue; /* (an empty record: nothing) */
        /* (AAPCS64 6.8.2, C.2 and C.7: z0-z7, which are v0-v7, and p0-p3; the
           others by the address of their copy) */
        if (vir::group_kind(w0) == vir::VirGroupMem &&
            (vir::group_flags(w0) & vir::GROUP_SCALABLE) &&
            !(vir::group_flags(w0) & vir::GROUP_UNNAMED)) {
            const A64VirScalable kind = scalable_kind(w1);
            const bool is_vector = kind == A64VirScalable::Vector;
            uint32_t &used = is_vector ? nfr : predicates;
            if (used < (is_vector ? 8u : 4u)) {
                put(A64VirArgument{.reg = vir::VirRegisterNone,
                                   .size = 8,
                                   .stack_offset = 0,
                                   .scalable = kind,
                                   .scalable_number =
                                       static_cast<uint8_t>(used++)});
                continue;
            }
        }
        if (vir::group_kind(w0) == vir::VirGroupMem) {
            pc = vir::VirClassInt;
            size = 8;
        }
        if (a64_vir_group_word_count(w0) > 1) {
            uint32_t n = vir::group_piece_count(w0), al = 8;

            if (pc != vir::VirClassInt) {
                /* a homogeneous floating-point aggregate: consecutive v
                 * registers, or all its members on the stack */
                uint32_t piece = 8;
                if (pc == vir::VirClassF32)
                    piece = 4;
                else if (pc == vir::VirClassV128)
                    piece = 16;
                /* (_Float16's are of the f32 class too) */
                if (pc == vir::VirClassF32 && size && size <= 2 * n)
                    piece = 2;
                if (in_registers && nfr + n <= 8) {
                    for (uint32_t j = 0; j < n; j++)
                        put(A64VirArgument{.reg = vir::register_make(1, nfr++),
                                           .size = static_cast<uint8_t>(piece),
                                           .stack_offset = 0});
                    continue;
                }
                if (in_registers)
                    nfr = 8;
                bool exact = darwin && in_registers;
                if (exact)
                    al = piece;
                else if (vir::group_align_log2(w1) >= 4 || piece == 16)
                    al = 16;
                s = static_cast<int32_t>(
                    common::align_up_power(static_cast<uint32_t>(s), al));
                for (uint32_t j = 0; j < n; j++)
                    put(A64VirArgument{
                        .reg = vir::VirRegisterNone,
                        .size = static_cast<uint8_t>(piece),
                        .stack_offset = s + static_cast<int32_t>(piece * j)});
                s += static_cast<int32_t>(piece * n);
                if (!exact)
                    s = (s + 7) & ~7;
                continue;
            }
            if (words) {
                if (vir::group_align_log2(w1) >= 4) {
                    if (ngr < 8)
                        ngr += ngr & 1;
                    else
                        s = (s + 15) & ~15;
                }
                for (uint32_t j = 0; j < n; j++) {
                    A64VirArgument word = {.reg = vir::VirRegisterNone,
                                           .size = 8,
                                           .stack_offset = 0};
                    if (ngr < 8) {
                        word.reg = vir::register_make(0, ngr++);
                    } else {
                        word.stack_offset = s;
                        s += 8;
                    }
                    put(word);
                }
                continue;
            }
            if (vir::group_align_log2(w1) >= 4) {
                al = 16;
                if (!none && !darwin && (ngr & 1) && in_registers)
                    ngr++;
            }
            if (in_registers && ngr + n <= registers) {
                for (uint32_t j = 0; j < n; j++)
                    put(A64VirArgument{
                        .reg = general(), .size = 8, .stack_offset = 0});
                continue;
            }
            if (in_registers)
                ngr = registers;
            s = static_cast<int32_t>(
                common::align_up_power(static_cast<uint32_t>(s), al));
            for (uint32_t j = 0; j < n; j++) {
                put(A64VirArgument{
                    .reg = vir::VirRegisterNone, .size = 8, .stack_offset = s});
                s += 8;
            }
            continue;
        }
        A64VirArgument a = {
            .reg = vir::VirRegisterNone, .size = 8, .stack_offset = 0};

        if (pc == vir::VirClassV128)
            size = 16;
        else if (!size || size > 8)
            size = 8;
        if (in_registers) {
            const bool is_small = none && size <= 2;
            if (pc == vir::VirClassInt && ngr < registers &&
                !(is_small && taken >> 9 == 0xff))
                a.reg = general(is_small);
            else if (pc != vir::VirClassInt && nfr < 8)
                a.reg = vir::register_make(1, nfr++);
        }
        if (a.reg == vir::VirRegisterNone) {
            uint32_t al = 0;
            if (darwin && !(vir::group_flags(w0) & vir::GROUP_UNNAMED)) {
                al = size;
            } else if (size == 16) {
                al = 16;
            } else {
                al = 8;
            }

            s = static_cast<int32_t>(
                common::align_up_power(static_cast<uint32_t>(s), al));
            a.stack_offset = s;
            uint8_t selected = 0;
            if (al == 8 || al == 16) {
                selected = static_cast<uint8_t>(al);
            } else {
                selected = static_cast<uint8_t>(size);
            }
            a.size = selected;
            s += static_cast<int32_t>(a.size);
        } else {
            a.size = static_cast<uint8_t>(size);
        }
        put(a);
    }
    *stk = s;
    if (named_general)
        *named_general = ngr;
    if (named_float)
        *named_float = nfr;
    return nw;
}

bool a64_vir_preserve_none_fits(const vir::Function *f, uint32_t sig)
{
    A64VirArgument none{};
    int32_t bytes = 0;

    if (vir::signature_is_variadic(f->extra[sig]) ||
        a64_vir_signature_is_scalable(&f->extra[sig]))
        return false;
    a64_vir_arguments_assign(f->target, &f->extra[sig], common::vspan(&none, 0),
                             &bytes);
    return !bytes;
}

bool a64_vir_call_has_stack_arguments(vir::Target target,
                                      const vir::Function *f,
                                      const vir::Insn &call)
{
    A64VirArgument none{};
    int32_t bytes = 0;
    a64_vir_arguments_assign(target, &f->extra[call.b], common::vspan(&none, 0),
                             &bytes);
    return bytes != 0;
}

namespace
{
/* the register of piece j of result group w0: x0-x3 for its integer pieces, v0-v3 for the others */
uint8_t a64_vir_result_register(uint32_t w0, uint32_t j)
{
    bool fp = vir::group_class(w0, j) != vir::VirClassInt;
    uint32_t k = 0;

    for (uint32_t i = 0; i < j; i++)
        k += (vir::group_class(w0, i) != vir::VirClassInt) == fp;
    if (fp)
        return vir::register_make(1, k);
    return vir::register_make(0, k);
}
} // namespace

static uint8_t a64_vir_return_register(vir::Type ty)
{
    if (ty == vir::Type::F32 || ty == vir::Type::F64 || vir::type_is_vector(ty))
        return vir::register_make(1, 0);
    return vir::register_make(0, 0);
}

uint32_t a64_vir_result_registers(const vir::Function *f)
{
    uint32_t mask = 0;

    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const auto *in = &f->insns[i];
        if (in->op != vir::Op::Ret)
            continue;
        uint32_t n = f->extra[in->c];
        for (uint32_t j = 0; j < n; j++) {
            uint8_t r = vir::register_make(0, 0);
            if (n == 1)
                r = a64_vir_return_register(f->insns[f->extra[in->c + 1]].type);
            else
                r = a64_vir_result_register(f->extra[f->signature + 1], j);
            if (vir::register_class_of(r) == 0)
                mask |= 1u << vir::register_number(r);
        }
    }
    return mask;
}

static constexpr auto A64_VIR_CALLER_SAVED_INTEGER =
    (1ull << 16) - 1; /* x0-x15 */

#define A64_VIR_ALLOCATABLE_INTEGER                                            \
    (A64_VIR_CALLER_SAVED_INTEGER |                                            \
     ((1ull << 29) - (1ull << 19))) /* ... and x19-x28 */

#define A64_VIR_ALLOCATABLE_FLOAT                                              \
    (((1ull << 8) - 1) | ((1ull << 31) - (1ull << 16))) /* v0-v7, v16-v30 */

#define A64_VIR_CALLEE_SAVED_FLOAT_LOW                                         \
    0xff00ull /* v8-v15: a call keeps their low 64 bits */

/* the bytes of a memcpy or memset, all ones where no constant says it */
static uint64_t a64_vir_memory_size(const vir::Function *f, const vir::Insn *in)
{
    if (!a64_vir_value_is_constant(f, in->c))
        return UINT64_MAX;
    return static_cast<uint64_t>(a64_vir_constant_bits(&f->insns[in->c]));
}

bool a64_vir_insn_is_big_memory(const vir::Function *f, const vir::Insn *in)
{
    const uint64_t n = a64_vir_memory_size(f, in);

    if (in->op == vir::Op::Memcpy) {
        return n > 128;
    }
    return n > 256;
}

static void a64_vir_fixed_registers_get(const vir::Function *f, uint32_t v,
                                        vir::RegisterConstraint *x, void *)
{
    const vir::Insn *in = &f->insns[v];
    std::array<A64VirArgument, vir::REGISTER_CONSTRAINT_MAX> arg;
    int32_t stk = 0;

    switch (in->op) {
    case vir::Op::Param: {
        uint32_t nw = a64::vir_signature_word_count(&f->extra[f->signature]),
                 word = a64::vir_parameter_word(f, in);
        A64VirArgument *a = nullptr;
        if (nw <= A64_VIR_OPERAND_MAX)
            a = VALLOCA(A64VirArgument, nw);

        if (!a || word >= nw)
            return;
        a64_vir_arguments_assign(f->target, &f->extra[f->signature],
                                 common::vspan(a, nw), &stk);
        x->result = a[word].reg;
        return;
    }
    case vir::Op::
        Proj: /* a landing pad's exception and selector: x0, x1; a call's result pieces */
        if (f->insns[in->a].op == vir::Op::Landingpad)
            x->result = vir::register_make(0, in->b ? 1 : 0);
        else if (f->insns[in->a].op == vir::Op::Call ||
                 f->insns[in->a].op == vir::Op::Invoke)
            x->result =
                a64_vir_result_register(f->extra[f->insns[in->a].b + 1], in->b);
        else if (f->insns[in->a].op == vir::Op::Asm)
            x->result =
                codegen::vir_asm_output_register(f, &f->insns[in->a], in->b);
        return;
    case vir::Op::Asm:
    case vir::Op::Asmgoto:
        codegen::vir_asm_fixed_get(f, in, x);
        return;
    case vir::Op::
        Landingpad: /* (the unwinder leaves only the callee-saved registers) */
        x->clobbered[0] = A64_VIR_CALLER_SAVED_INTEGER;
        x->clobbered[1] = A64_VIR_ALLOCATABLE_FLOAT;
        return;
    case vir::Op::Call:
    case vir::Op::Invoke: {
        uint32_t n = a64_vir_arguments_assign(
            f->target, &f->extra[in->b],
            common::vspan(arg.data(), vir::REGISTER_CONSTRAINT_MAX - 1), &stk);

        x->operand_count =
            static_cast<uint8_t>(n + 1 < vir::REGISTER_CONSTRAINT_MAX
                                     ? n + 1
                                     : vir::REGISTER_CONSTRAINT_MAX);
        for (uint32_t i = 1; i < x->operand_count; i++) {
            x->operands[i] = arg[i - 1].reg;
            if (arg[i - 1].reg == vir::VirRegisterNone)
                x->mem |= 1u << i;
        }
        x->flags |= vir::VirConstraintFlagRestMemory;
        if (f->insns[in->a].op == vir::Op::Symaddr && !f->insns[in->a].b &&
            !f->insns[in->a].c)
            x->mem |= 1;
        x->clobbered[0] = A64_VIR_CALLER_SAVED_INTEGER;
        x->clobbered[1] = A64_VIR_ALLOCATABLE_FLOAT;
        if (vir::signature_preserves_none(f->extra[in->b])) {
            x->clobbered[0] = A64_VIR_ALLOCATABLE_INTEGER;
            x->clobbered[1] |= A64_VIR_CALLEE_SAVED_FLOAT_LOW;
        }
        /* (an invoke ends its block: its lowering moves the result where it goes, 8.8) */
        if (in->type != vir::Type::Void && in->type != vir::Type::Multi &&
            in->op == vir::Op::Call)
            x->result = a64_vir_return_register(in->type);
        return;
    }
    case vir::Op::
        Setjmp: /* 0 or 1 in x0; a longjmp back leaves no register as it was */
        x->result = vir::register_make(0, 0);
        x->clobbered[0] = A64_VIR_ALLOCATABLE_INTEGER;
        x->clobbered[1] =
            A64_VIR_ALLOCATABLE_FLOAT | A64_VIR_CALLEE_SAVED_FLOAT_LOW;
        return;
    case vir::Op::
        Tlsaddr: /* A64_OP_TLV: the address in x0, x1 written (TLSDESC: a call) */
        x->result = vir::register_make(0, 0);
        x->clobbered[0] = 3;
        return;
    case vir::Op::Axchg:
    case vir::Op::Axadd:
    case vir::Op::
        Acas: /* x13-x15: the operands a constant makes, the loop's status */
        x->edge_clobbered[0] = 7ull << 13;
        return;
    case vir::Op::Ret:
        if (f->extra[in->c] == 1) {
            x->operand_count = 1;
            x->operands[0] =
                a64_vir_return_register(f->insns[f->extra[in->c + 1]].type);
        } else if (f->extra[in->c]) {
            x->operand_count = static_cast<uint8_t>(f->extra[in->c]);
            for (uint32_t j = 0; j < x->operand_count; j++)
                x->operands[j] =
                    a64_vir_result_register(f->extra[f->signature + 1], j);
        }
        return;
    case vir::Op::Memcpy:
    case vir::Op::Memset:
        if (a64_vir_insn_is_big_memory(f, in)) {
            x->operand_count = 3;
            x->operands[0] = vir::register_make(0, 0),
            x->operands[1] = vir::register_make(0, 1),
            x->operands[2] = vir::register_make(0, 2);
            x->clobbered[0] = A64_VIR_CALLER_SAVED_INTEGER;
            x->clobbered[1] = A64_VIR_ALLOCATABLE_FLOAT;
            return;
        }
        if (f->insns[in->a].op == vir::Op::Slotaddr)
            x->mem |= 1;
        if (in->op == vir::Op::Memcpy &&
            f->insns[in->b].op == vir::Op::Slotaddr)
            x->mem |= 2;
        if (in->op == vir::Op::Memset && a64_vir_value_is_constant(f, in->b))
            x->mem |= 2;
        x->mem |= 4;
        /* (v31 and v30 hold 32 bytes: a64_vir_memory_block_lower) */
        if (in->op == vir::Op::Memcpy && a64_vir_memory_size(f, in) >= 32)
            x->clobbered[1] = 1ull << 30;
        return;
    case vir::Op::Load:
    case vir::Op::VaStart:
        if (a64_vir_value_is_memory_address(f, in->a))
            x->mem |= 1;
        return;
    case vir::Op::Store:
        if (a64_vir_value_is_memory_address(f, in->a))
            x->mem |= 1;
        if (a64_vir_value_is_zero(f, in->b))
            x->mem |= 2;
        return;
    case vir::Op::Select: /* (csel reads zero from wzr) */
        if (in->type != vir::Type::F32 && in->type != vir::Type::F64) {
            if (a64_vir_value_is_zero(f, in->b))
                x->mem |= 2;
            if (a64_vir_value_is_zero(f, in->c))
                x->mem |= 4;
        }
        return;
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor: /* (a record's logical immediate must be encodable) */
        if (a64_vir_is_complement(f, *in) ||
            (a64_vir_value_is_integer_constant(f, in->b) &&
             a64_logical_immediate_is_encodable(
                 a64_vir_constant_logical_immediate(&f->insns[in->b]),
                 in->type != vir::Type::I32)))
            x->mem |= 2;
        return;
    case vir::Op::Icmp:
        if (a64_vir_value_is_integer_constant(f, in->b))
            x->mem |= 2;
        else if (a64_vir_value_is_integer_constant(f, in->a))
            x->mem |= 1; /* (compared the other way round) */
        return;
    case vir::Op::Addc:
    case vir::Op::Subb: /* (+ 0: the zero register) */
        if (a64_vir_value_is_integer_constant(f, in->b) &&
            !a64_vir_constant_integer(&f->insns[in->b]))
            x->mem |= 2;
        return;
    case vir::Op::Add:
    case vir::Op::Sub:
        /* (x + k may be emitted as x - -k, whose carry is another) */
        if (v + 1 < f->insn_count && f->insns[v + 1].op == vir::Op::Carry)
            return;
        if (in->op == vir::Op::Sub && !vir::type_is_vector(in->type) &&
            a64_vir_value_is_zero(f, in->a) &&
            !a64_vir_value_is_constant(f, in->b)) /* (neg) */
            x->mem |= 1;
        [[fallthrough]];
    case vir::Op::Ptradd:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        if (a64_vir_value_is_integer_constant(f, in->b))
            x->mem |= 2;
        if (a64_vir_insn_is_constant(f, *in))
            x->mem |= 1;
        return;
    case vir::Op::
        Mul: /* by a power of two: a shift; by a constant fmulk folds: next to the madd */
        if (a64_vir_value_is_integer_constant(f, in->b) &&
            (a64_vir_constant_log2(&f->insns[in->b]) >= 0 ||
             a64_vir_constant_is_multiplier(&f->insns[in->b])))
            x->mem |= 2;
        return;
    case vir::Op::Vsplat: /* (movi and its like: vector-moves.cpp) */
        if (a64_vir_value_is_number(f, in->a))
            x->mem |= 1;
        return;
    case vir::Op::Neon: /* (a dup of a number) */
        if (!vir::register_class(f->insns[in->a].type) &&
            a64_vir_value_is_number(f, in->a))
            x->mem |= 3;
        if (in->flags & vir::VirInsnFlagInto)
            x->flags |= vir::VirConstraintFlagTied;
        return;
    case vir::Op::Neoninto:
        x->flags |= vir::VirConstraintFlagTied;
        return;
    case vir::Op::Vextract: /* (a float in lane 0 is the register) */
        if (!in->b && vir::register_class(in->type))
            x->flags |= vir::VirConstraintFlagTied;
        return;
    case vir::Op::Bitcast: /* (vectors: the same register, no copy) */
        if (vir::register_class(f->insns[in->a].type) ==
            vir::register_class(in->type))
            x->flags |= vir::VirConstraintFlagTied;
        else if (a64_vir_value_is_integer_constant(f, in->a)) /* (fmov) */
            x->mem |= 1;
        return;
    case vir::Op::Fma: /* (fmla adds to a register) */
        if (vir::type_is_vector(in->type))
            x->flags |= vir::VirConstraintFlagOverThird;
        return;
    case vir::Op::I2p:
    case vir::Op::P2i:
    case vir::Op::Trunc:
    case vir::Op::Ext:
        /* copies (or nearly): in the operand's register when it dies here */
        if (in->op != vir::Op::Ext || vir::insn_width_log2(in->flags) == 3 ||
            (vir::insn_width_log2(in->flags) == 2 &&
             !(in->flags & vir::VirInsnFlagMs)))
            x->flags |= vir::VirConstraintFlagTied;
        return;
    default:
        return;
    }
}

/* the operations whose operands the allocator must place where the lowering wants them:
   a constant table, since every lowering thread hands it to the allocator */
// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
static constexpr auto a64_vir_operand_fixes =
    common::indexed_table<uint8_t, 256>(
        {{std::to_underlying(vir::Op::Param), 1},
         {std::to_underlying(vir::Op::Asm), 1},
         {std::to_underlying(vir::Op::Asmgoto), 1},
         {std::to_underlying(vir::Op::Call), 1},
         {std::to_underlying(vir::Op::Invoke), 1},
         {std::to_underlying(vir::Op::Landingpad), 1},
         {std::to_underlying(vir::Op::Proj), 1},
         {std::to_underlying(vir::Op::Ret), 1},
         {std::to_underlying(vir::Op::Memcpy), 1},
         {std::to_underlying(vir::Op::Memset), 1},
         {std::to_underlying(vir::Op::Load), 1},
         {std::to_underlying(vir::Op::VaStart), 1},
         {std::to_underlying(vir::Op::Store), 1},
         {std::to_underlying(vir::Op::Add), 1},
         {std::to_underlying(vir::Op::Sub), 1},
         {std::to_underlying(vir::Op::Addc), 1},
         {std::to_underlying(vir::Op::Subb), 1},
         {std::to_underlying(vir::Op::And), 1},
         {std::to_underlying(vir::Op::Or), 1},
         {std::to_underlying(vir::Op::Xor), 1},
         {std::to_underlying(vir::Op::Icmp), 1},
         {std::to_underlying(vir::Op::Ptradd), 1},
         {std::to_underlying(vir::Op::Shl), 1},
         {std::to_underlying(vir::Op::Lshr), 1},
         {std::to_underlying(vir::Op::Ashr), 1},
         {std::to_underlying(vir::Op::Mul), 1},
         {std::to_underlying(vir::Op::I2p), 1},
         {std::to_underlying(vir::Op::P2i), 1},
         {std::to_underlying(vir::Op::Trunc), 1},
         {std::to_underlying(vir::Op::Ext), 1},
         {std::to_underlying(vir::Op::Bitcast), 1},
         {std::to_underlying(vir::Op::Fma), 1},
         {std::to_underlying(vir::Op::Vsplat), 1},
         {std::to_underlying(vir::Op::Neon), 1},
         {std::to_underlying(vir::Op::Neoninto), 1},
         {std::to_underlying(vir::Op::Vextract), 1},
         {std::to_underlying(vir::Op::Select), 1},
         {std::to_underlying(vir::Op::Tlsaddr), 1},
         {std::to_underlying(vir::Op::Setjmp), 1},
         {std::to_underlying(vir::Op::Axchg), 1},
         {std::to_underlying(vir::Op::Axadd), 1},
         {std::to_underlying(vir::Op::Acas), 1}});

void a64_vir_registers_describe(vir::TargetRegisters *r, bool fcs,
                                bool scalable)
{
    *r = VCC_LITERAL(vir::TargetRegisters, 0);
    r->alloc[0] = A64_VIR_ALLOCATABLE_INTEGER;
    r->alloc[1] =
        A64_VIR_ALLOCATABLE_FLOAT | (fcs ? A64_VIR_CALLEE_SAVED_FLOAT_LOW : 0);
    r->callee[0] = A64_VIR_ALLOCATABLE_INTEGER & ~A64_VIR_CALLER_SAVED_INTEGER;
    if (fcs) {
        r->callee[1] = A64_VIR_CALLEE_SAVED_FLOAT_LOW;
    } else {
        r->callee[1] = 0;
    }
    /* (AAPCS64 6.1.3: z8-z23 are the caller's, whole) */
    if (scalable)
        r->alloc[1] &= ~0xffff00ull;
    r->fixed = a64_vir_fixed_registers_get;
    r->context = nullptr;
    r->operand_fixes = a64_vir_operand_fixes.data();
}
} // namespace codegen

} // extern "C++"
