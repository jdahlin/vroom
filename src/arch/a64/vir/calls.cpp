/* arm64 lowering of VIR: calls, sibling calls and parameters. */

#include "common/attributes.h"
#include "lowering-internal.h"

namespace
{
/* log2 of the bytes of a value of type ty in a v register */
/* str or ldr q v, [base, #offset], the address through x16 */
void a64_vir_q_access(codegen_context *e, bool load, int v, int base,
                      int64_t offset)
{
    a64_record_emit_immediate(e, A64_OP_ADDI, 1, R_X16, base, offset);
    uint32_t op = 0x3d800000u;
    if (load)
        op = 0x3dc00000u;
    a64_record_emit_word(e, op | static_cast<unsigned>(R_X16) << 5 |
                                static_cast<unsigned>(v));
}

int a64_vir_float_size_log2(uint32_t ty)
{
    if (vir::type_is_vector(ty))
        return 4;
    if (ty == vir::VIR_TYPE_F64)
        return 3;
    return 2;
}
} // namespace

VPRIV void a64_vir_call_lower(a64_vir_context *L, uint32_t b, uint32_t i,
                              const vir::Insn *in)
{
    codegen_context *e = L->context;
    const vir::Function *f = L->function;
    uint32_t ng = a64::vir_signature_word_count(&f->extra[in->b]);
    a64_vir_argument *a;
    int32_t stk;

    if (ng + 1 > L->operand_count)
        a64_vir_fail(L, VIRBUILD_FAILURE(call_operands));
    a = static_cast<a64_vir_argument *>(
        __builtin_alloca(sizeof(a64_vir_argument) * (ng + 1)));
    uint8_t gm = 0; /* the x registers the arguments are in */
    bool reads_all =
        false; /* x8 (a result in memory) or another register: the call reads x0-x8 */

    a64_vir_arguments_assign(CODEGEN_IS_DARWIN(e->compile_context),
                             &f->extra[in->b], common::vspan(a, ng), &stk);
    for (uint32_t k = 0; k < ng; k++) {
        uint8_t r = L->operand_registers[1 + k];

        if (a[k].reg != vir::VIR_REGISTER_NONE) {
            if (r != a[k].reg)
                a64_vir_fail(L, VIRBUILD_FAILURE(argument_not_in_register));
            if (!a64_vir_register_is_float(r) &&
                a64_vir_general_register(r) < 8)
                gm |= static_cast<uint8_t>(1u << a64_vir_general_register(r));
            else if (!a64_vir_register_is_float(r))
                reads_all = true;
            continue;
        }
        {
            int sz = a64_size_log2(a[k].size), rs;

            uint32_t value = L->operand_values[1 + k];
            if (r == vir::VIR_REGISTER_NONE && a[k].size == 16 &&
                !a64_vir_value_is_constant(f, value) &&
                L->allocation->slot[value] != VIR_BLOCK_NONE) {
                /* a spilled vector: its 16 bytes, a word at a time */
                int64_t from = L->spill_offsets[L->allocation->slot[value]];
                for (int32_t w = 0; w < 16; w += 8) {
                    a64_record_emit_memory(e, A64_OP_LD, 3, 0, R_X16,
                                           A64_REGISTER_FRAME, from + w);
                    a64_record_emit_memory(e, A64_OP_ST, 3, 0, R_X16, SP,
                                           a[k].stack_offset + w);
                }
                continue;
            }
            if (r == vir::VIR_REGISTER_NONE && a[k].size == 16)
                a64_vir_fail(L, VIRBUILD_FAILURE(operand_without_location));
            if (r != vir::VIR_REGISTER_NONE && a64_vir_register_is_float(r) &&
                a[k].size == 16) {
                a64_vir_q_access(e, false, a64_vir_vector_register(r), SP,
                                 a[k].stack_offset);
                continue;
            }
            if (r != vir::VIR_REGISTER_NONE && a64_vir_register_is_float(r) &&
                sz >= 2) {
                a64_record_emit_memory(e, A64_OP_STF, sz, 0,
                                       a64_vir_vector_register(r), SP,
                                       a[k].stack_offset);
                continue;
            }
            if (r != vir::VIR_REGISTER_NONE && a64_vir_register_is_float(r)) {
                a64_record_emit_word(
                    e, a64_word_fmov_from_vector(a[k].size == 8, R_X16,
                                                 a64_vir_vector_register(r)));
                rs = R_X16;
            } else {
                rs = a64_vir_operand_general_register(L, 1 + k, R_X16);
            }
            a64_record_emit_memory(e, A64_OP_ST, sz, 0, rs, SP,
                                   a[k].stack_offset);
        }
    }
    bool musttail = in->op == vir::VIR_OP_CALL &&
                    (in->flags & vir::VIR_INSN_FLAG_CALL_MUSTTAIL);

    if (musttail && (stk || e->canary_needed)) /* the direct emitter says why */
        a64_vir_fail(L, VIRBUILD_FAILURE(musttail));
    if (musttail || (!stk &&
                     !(e->canary_needed &&
                       L->operand_registers[0] != vir::VIR_REGISTER_NONE) &&
                     virbuild_call_is_sibling(L->context, L->function, L->ret32,
                                              L->tail, b, i))) {
        a64_record *t;

        if (L->allocation->callee[1] &&
            L->operand_registers[0] !=
                vir::
                    VIR_REGISTER_NONE) /* (the callee's address may be in x16: through x17) */
            L->frame_is_at_risk = true;
        int selected;
        if (L->operand_registers[0] != vir::VIR_REGISTER_NONE) {
            selected = R_X17;
        } else {
            selected = R_X16;
        }
        a64_vir_callee_saved_float_save(L, true, selected);
        if (e->canary_needed) /* (a direct callee: x16 and x17 are free) */
            codegen::a64_canary_check_emit(e);
        t = a64_record_emit(e, A64_OP_TAIL);
        t->shift = L->is_before_save_point;

        if (L->operand_registers[0] == vir::VIR_REGISTER_NONE) {
            const vir::Insn *k = &f->insns[in->a];

            if (k->op != vir::VIR_OP_SYMADDR || k->b || k->c)
                a64_vir_fail(
                    L, VIRBUILD_FAILURE(indirect_callee_without_register));
            t->condition = 2;
            t->reference = f->insns[in->a].a;
            codegen_reference_note(e, t->reference);
        } else {
            t->condition = 3;
            t->rn = static_cast<uint8_t>(
                a64_vir_general_register(L->operand_registers[0]));
        }
        e->is_reachable = false;
        L->skip = i + 1;
        return;
    }
    if (stk > e->outgoing_argument_bytes_max)
        e->outgoing_argument_bytes_max = stk;
    e->has_calls = true;
    if (L->operand_registers[0] == vir::VIR_REGISTER_NONE) {
        const vir::Insn *k = &f->insns[in->a];

        if (k->op != vir::VIR_OP_SYMADDR || k->b || k->c)
            a64_vir_fail(L, VIRBUILD_FAILURE(indirect_callee_without_register));
        codegen_reference_note(e, k->a);
        a64_record *c = a64_record_emit(e, A64_OP_BL);

        c->reference = k->a;
        if (!reads_all)
            c->condition = A64_CALL_ARGUMENT_REGISTERS, c->shift = gm;
    } else {
        a64_record *c = a64_record_emit(e, A64_OP_BLR);

        c->rn = static_cast<uint8_t>(
            a64_vir_general_register(L->operand_registers[0]));
        if (!reads_all)
            c->condition = A64_CALL_ARGUMENT_REGISTERS, c->shift = gm;
    }
}

VPRIV void a64_vir_parameter_lower(a64_vir_context *L, const vir::Insn *in,
                                   uint8_t res)
{
    codegen_context *e = L->context;
    const vir::Function *f = L->function;
    uint32_t ng = a64::vir_signature_word_count(&f->extra[f->signature]),
             word = a64::vir_parameter_word(f, in);
    a64_vir_argument *a;
    int32_t stk;

    if (ng > A64_VIR_OPERAND_MAX || word >= ng)
        a64_vir_fail(L, VIRBUILD_FAILURE(lowering_parameter));
    a = static_cast<a64_vir_argument *>(
        __builtin_alloca(sizeof(a64_vir_argument) * ng));
    a64_vir_arguments_assign(CODEGEN_IS_DARWIN(e->compile_context),
                             &f->extra[f->signature], common::vspan(a, ng),
                             &stk);
    if (a[word].reg != vir::VIR_REGISTER_NONE) {
        if (res != vir::VIR_REGISTER_NONE && res != a[word].reg)
            a64_vir_fail(L, VIRBUILD_FAILURE(parameter_not_in_register));
        return;
    }
    if (res == vir::VIR_REGISTER_NONE)
        return;
    if (a64_vir_register_is_float(res) && vir::type_is_vector(in->type)) {
        a64_vir_q_access(e, true, a64_vir_vector_register(res), R_FP,
                         16 + a[word].stack_offset);
    } else if (a64_vir_register_is_float(res)) {
        a64_record_emit_memory(e, A64_OP_LDF, a64_vir_float_size_log2(in->type),
                               0, a64_vir_vector_register(res), R_FP,
                               16 + a[word].stack_offset);
    } else {
        a64_record_emit_memory(e, A64_OP_LD, a64_size_log2(a[word].size), 0,
                               a64_vir_general_register(res), R_FP,
                               16 + a[word].stack_offset);
    }
}
