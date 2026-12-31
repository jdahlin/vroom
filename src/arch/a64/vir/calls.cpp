/* arm64 lowering of VIR: calls, sibling calls and parameters. */
module;

#include <algorithm>
#include <stdint.h>
#include "port/stack-guard.h"

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

namespace
{
/* log2 of the bytes of a value of type ty in a v register */
/* str or ldr q v, [base, #offset], the address through x16 */
void a64_vir_q_access(CodegenContext *e, bool load, int v, int base,
                      int64_t offset)
{
    a64_record_emit_immediate(e, A64OpAddi, 1, RX16, base, offset);
    uint32_t op = 0x3d800000u;
    if (load)
        op = 0x3dc00000u;
    a64_record_emit_word(e, op | static_cast<unsigned>(RX16) << 5 |
                                static_cast<unsigned>(v));
}

int a64_vir_float_size_log2(vir::Type ty)
{
    if (vir::type_is_vector(ty))
        return 4;
    if (ty == vir::Type::F64)
        return 3;
    return 2;
}
} // namespace

/* Windows: a callee named directly but reached through a pointer (dllimport, or
   weak and perhaps at address 0, which no branch reaches): its address in x17.
   false: a branch to its name does */
static bool a64_vir_callee_load(A64VirContext *context, const vir::Insn *in)
{
    CodegenContext *e = context->context;
    const vir::Insn *k = &context->function->insns[in->a];

    if (!target_is_winarm64(e->compile_context) ||
        context->operand_registers[0] != vir::VirRegisterNone ||
        k->op != vir::Op::Symaddr || k->b || k->c ||
        !codegen_symbol_needs_got(e->compile_context, k->a))
        return false;
    a64_reference_address_emit(e, RX17, k->a, 0);
    return true;
}

/* one of x9 to x15 that none of a tail call's arguments is in: what else was there is not read after the call */
static int register_without_argument(common::VspanRange<const A64VirArgument> a)
{
    for (unsigned r = 9; r < 15; r++) {
        bool is_taken = false;
        for (const A64VirArgument &argument : a)
            is_taken |= argument.reg == vir::register_make(0u, r);
        if (!is_taken)
            return static_cast<int>(r);
    }
    return 15;
}

void a64_vir_call_lower(A64VirContext *context, uint32_t b, uint32_t i,
                        const vir::Insn *in)
{
    CodegenContext *e = context->context;
    const vir::Function *f = context->function;
    uint32_t ng = a64::vir_signature_word_count(&f->extra[in->b]);
    A64VirArgument *a = nullptr;
    int32_t stk = 0;

    if (ng + 1 > context->operand_count)
        a64_vir_fail(context, virbuild_failure(VirbuildFailureCallOperands));
    a = VALLOCA(A64VirArgument, ng + 1);
    uint8_t gm = 0; /* the x registers the arguments are in */
    bool reads_all =
        false; /* x8 (a result in memory) or another register: the call reads x0-x8 */
    /* (past the register constraint's operands: in memory, and loaded last) */
    bool late = false;
    bool is_scalable = false; /* SVE arguments or result */

    const bool none = vir::signature_preserves_none(f->extra[in->b]);
    a64_vir_arguments_assign(f->target, &f->extra[in->b], common::vspan(a, ng),
                             &stk);
    for (uint32_t k = 0; k < ng; k++) {
        uint8_t r = context->operand_registers[1 + k];

        /* (loaded below: their registers may hold what is stored here) */
        if (a[k].scalable != A64VirScalable::None) {
            is_scalable = true;
            continue;
        }
        if (a[k].reg != vir::VirRegisterNone) {
            if (1 + k >= vir::REGISTER_CONSTRAINT_MAX) {
                late = true;
                r = a[k].reg;
            }
            if (r != a[k].reg)
                a64_vir_fail(
                    context,
                    virbuild_failure(VirbuildFailureArgumentNotInRegister));
            if (!a64_vir_register_is_float(r) &&
                a64_vir_general_register(r) < 8)
                gm |= static_cast<uint8_t>(1u << a64_vir_general_register(r));
            else if (!a64_vir_register_is_float(r))
                reads_all = true;
            continue;
        }
        {
            int sz = a64_size_log2(a[k].size), rs = 0;

            uint32_t value = context->operand_values[1 + k];
            if (r == vir::VirRegisterNone && a[k].size == 16 &&
                !a64_vir_value_is_constant(f, value) &&
                context->allocation->slot[value] != vir::BLOCK_NONE) {
                /* a spilled vector: its 16 bytes, a word at a time */
                int64_t from =
                    context->spill_offsets[context->allocation->slot[value]];
                for (int32_t w = 0; w < 16; w += 8) {
                    a64_record_emit_memory(e, A64OpLd, 3, 0, RX16,
                                           A64RegisterFrame, from + w);
                    a64_record_emit_memory(e, A64OpSt, 3, 0, RX16, Sp,
                                           a[k].stack_offset + w);
                }
                continue;
            }
            if (r == vir::VirRegisterNone && a[k].size == 16)
                a64_vir_fail(
                    context,
                    virbuild_failure(VirbuildFailureOperandWithoutLocation));
            if (r != vir::VirRegisterNone && a64_vir_register_is_float(r) &&
                a[k].size == 16) {
                a64_vir_q_access(e, false, a64_vir_vector_register(r), Sp,
                                 a[k].stack_offset);
                continue;
            }
            if (r != vir::VirRegisterNone && a64_vir_register_is_float(r) &&
                sz >= 2) {
                a64_record_emit_memory(e, A64OpStf, sz, 0,
                                       a64_vir_vector_register(r), Sp,
                                       a[k].stack_offset);
                continue;
            }
            if (r != vir::VirRegisterNone && a64_vir_register_is_float(r)) {
                a64_record_emit_word(
                    e, a64_word_fmov_from_vector(a[k].size == 8, RX16,
                                                 a64_vir_vector_register(r)));
                rs = RX16;
            } else {
                rs = a64_vir_operand_general_register(context, 1 + k, RX16);
            }
            a64_record_emit_memory(e, A64OpSt, sz, 0, rs, Sp,
                                   a[k].stack_offset);
        }
    }
    bool musttail =
        in->op == vir::Op::Call && (in->flags & vir::VirInsnFlagCallMusttail);

    if (musttail && (late || is_scalable ||
                     context->is_scalable)) /* the direct emitter says why */
        a64_vir_fail(context, virbuild_failure(VirbuildFailureMusttail));
    if (musttail && stk) {
        /* The arguments on the stack, all stored below first (a value may
           still be read from an incoming one), go to this function's own
           incoming ones, where the callee finds them after the jump: each at
           its size, as Apple's convention packs them */
        e->outgoing_argument_bytes_max =
            std::max<int64_t>(stk, e->outgoing_argument_bytes_max);
        for (uint32_t k = 0; k < ng; k++) {
            if (a[k].reg != vir::VirRegisterNone)
                continue;
            const int32_t size = a[k].size, word = std::min(size, 8);
            const int log2 = a64_size_log2(static_cast<uint64_t>(word));
            for (int32_t w = a[k].stack_offset; w < a[k].stack_offset + size;
                 w += word) {
                a64_record_emit_memory(e, A64OpLd, log2, 0, RX16, Sp, w);
                a64_record_emit_memory(e, A64OpSt, log2, 0, RX16, RFp, 16 + w);
            }
        }
    }
    if (musttail ||
        (!stk && !is_scalable &&
         !(e->canary_needed &&
           context->operand_registers[0] != vir::VirRegisterNone) &&
         virbuild_call_is_sibling(context->context, context->function,
                                  context->ret32, context->tail, b, i))) {
        A64Record *t = nullptr;

        if (context->allocation->callee[1] &&
            context->operand_registers[0] !=
                vir::
                    VirRegisterNone) /* (the callee's address may be in x16: through x17) */
            context->frame_is_at_risk = true;
        int selected = 0;
        if (context->operand_registers[0] != vir::VirRegisterNone) {
            selected = RX17;
        } else {
            selected = RX16;
        }
        a64_vir_callee_saved_float_save(context, true, selected);
        int callee = 0;
        if (context->operand_registers[0] != vir::VirRegisterNone)
            callee = a64_vir_general_register(context->operand_registers[0]);
        if (e->canary_needed) {
            /* (the check takes x16 and x17) */
            if (callee == RX16 || callee == RX17) {
                const int kept =
                    register_without_argument(common::vspan(a, ng));
                a64_vir_register_copy(
                    context,
                    vir::register_make(0u, static_cast<unsigned>(kept)),
                    context->operand_registers[0]);
                callee = kept;
            }
            codegen::a64_canary_check_emit(e);
        }
        const bool through_pointer = a64_vir_callee_load(context, in);
        t = a64_record_emit(e, A64OpTail);
        t->shift = context->is_before_save_point;
        t->size = none;

        if (through_pointer) {
            t->condition = 3;
            t->rn = RX17;
        } else if (context->operand_registers[0] == vir::VirRegisterNone) {
            const vir::Insn *k = &f->insns[in->a];

            if (k->op != vir::Op::Symaddr || k->b || k->c)
                a64_vir_fail(context,
                             virbuild_failure(
                                 VirbuildFailureIndirectCalleeWithoutRegister));
            t->condition = 2;
            t->reference = f->insns[in->a].a;
            codegen_reference_note(e, t->reference);
        } else {
            t->condition = 3;
            t->rn = static_cast<uint8_t>(callee);
        }
        e->is_reachable = false;
        context->skip = i + 1;
        return;
    }
    e->outgoing_argument_bytes_max =
        std::max<int64_t>(stk, e->outgoing_argument_bytes_max);
    e->has_calls = true;
    int callee = 0;
    if (context->operand_registers[0] != vir::VirRegisterNone)
        callee = a64_vir_general_register(context->operand_registers[0]);
    if (late) {
        if (context->operand_registers[0] != vir::VirRegisterNone) {
            a64_vir_register_copy(
                context, vir::register_make(0u, static_cast<unsigned>(RX17)),
                context->operand_registers[0]);
            callee = RX17;
        }
        for (uint32_t k = vir::REGISTER_CONSTRAINT_MAX - 1; k < ng; k++)
            if (a[k].reg != vir::VirRegisterNone)
                a64_vir_register_load(context, a[k].reg,
                                      context->operand_values[1 + k], RX16);
    }
    /* the SVE result's address, past the call */
    int64_t result_offset = 0;
    const bool returns_scalable = is_scalable && ng && a[0].is_scalable_result;
    const bool keeps_result_address =
        returns_scalable &&
        !a64_vir_value_is_constant(f, context->operand_values[1]);
    if (keeps_result_address) {
        result_offset = a64_frame_slot_allocate(e, 8, 8);
        a64_record_emit_memory(
            e, A64OpSt, 3, 0,
            a64_vir_operand_general_register(context, 1, RX16),
            A64RegisterFrame, result_offset);
    }
    for (uint32_t k = 0; is_scalable && k < ng; k++)
        if (a[k].scalable != A64VirScalable::None && !a[k].is_scalable_result)
            a64_vir_scalable_access(
                e, true, a[k].scalable, a[k].scalable_number,
                a64_vir_operand_general_register(context, 1 + k, RX16));
    const bool through_pointer = a64_vir_callee_load(context, in);
    if (through_pointer)
        callee = RX17;
    if (context->operand_registers[0] == vir::VirRegisterNone &&
        !through_pointer) {
        const vir::Insn *k = &f->insns[in->a];

        if (k->op != vir::Op::Symaddr || k->b || k->c)
            a64_vir_fail(
                context,
                virbuild_failure(VirbuildFailureIndirectCalleeWithoutRegister));
        codegen_reference_note(e, k->a);
        A64Record *c = a64_record_emit(e, A64OpBl);

        c->reference = k->a;
        if (none)
            c->condition = A64_CALL_PRESERVE_NONE;
        else if (!reads_all)
            c->condition = A64_CALL_ARGUMENT_REGISTERS, c->shift = gm;
    } else {
        A64Record *c = a64_record_emit(e, A64OpBlr);

        c->rn = static_cast<uint8_t>(callee);
        if (none)
            c->condition = A64_CALL_PRESERVE_NONE;
        else if (!reads_all)
            c->condition = A64_CALL_ARGUMENT_REGISTERS, c->shift = gm;
    }
    if (!returns_scalable)
        return;
    int address = RX16;
    if (keeps_result_address)
        a64_record_emit_memory(e, A64OpLd, 3, 0, address, A64RegisterFrame,
                               result_offset);
    else
        address = a64_vir_operand_general_register(context, 1, RX16);
    a64_vir_scalable_access(e, false, a[0].scalable, 0, address);
}

void a64_vir_parameter_lower(A64VirContext *context, const vir::Insn *in,
                             uint8_t res)
{
    CodegenContext *e = context->context;
    const vir::Function *f = context->function;
    uint32_t ng = a64::vir_signature_word_count(&f->extra[f->signature]),
             word = a64::vir_parameter_word(f, in);
    A64VirArgument *a = nullptr;
    int32_t stk = 0;

    if (ng > A64_VIR_OPERAND_MAX || word >= ng)
        a64_vir_fail(context,
                     virbuild_failure(VirbuildFailureLoweringParameter));
    a = VALLOCA(A64VirArgument, ng);
    a64_vir_arguments_assign(f->target, &f->extra[f->signature],
                             common::vspan(a, ng), &stk);
    if (a[word].scalable != A64VirScalable::None) {
        if (res != vir::VirRegisterNone)
            a64_record_emit_immediate(
                e, A64OpAddi, 1, a64_vir_general_register(res),
                A64RegisterFrame, context->scalable_offsets[word]);
        return;
    }
    if (a[word].reg != vir::VirRegisterNone) {
        if (res != vir::VirRegisterNone && res != a[word].reg)
            a64_vir_fail(context, virbuild_failure(
                                      VirbuildFailureParameterNotInRegister));
        return;
    }
    if (res == vir::VirRegisterNone)
        return;
    if (a64_vir_register_is_float(res) && vir::type_is_vector(in->type)) {
        a64_vir_q_access(e, true, a64_vir_vector_register(res), RFp,
                         e->incoming_arguments_offset + a[word].stack_offset);
    } else if (a64_vir_register_is_float(res)) {
        a64_record_emit_memory(e, A64OpLdf, a64_vir_float_size_log2(in->type),
                               0, a64_vir_vector_register(res), RFp,
                               e->incoming_arguments_offset +
                                   a[word].stack_offset);
    } else {
        a64_record_emit_memory(e, A64OpLd, a64_size_log2(a[word].size), 0,
                               a64_vir_general_register(res), RFp,
                               e->incoming_arguments_offset +
                                   a[word].stack_offset);
    }
}
} // namespace codegen

} // extern "C++"
