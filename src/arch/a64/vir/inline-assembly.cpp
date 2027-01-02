/* arm64 lowering of VIR: inline assembly (SPEC-vir.md 8.6, 15.10).  The
   builder fixed every register operand (codegen/vir/assembly-code.cpp, the
   descriptors in builder.cppm); the allocator put the values there. */
module;

#include <utility>
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "port/stack-guard.h"

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

/* an SVE operand's load or store (descriptor d) as text */
void a64_vir_sve_access(common::Buffer *rb, const char *op, uint32_t d)
{
    common::vtext_string_append(rb, op);
    common::vtext_char_append(rb, '\t');
    if (d & VIR_ASM_SVE_PREDICATE)
        common::vtext_char_append(rb, 'p');
    else
        common::vtext_char_append(rb, 'z');
    common::vtext_unsigned_append(rb, vir_asm_sve_number(d));
    common::vtext_string_append(rb, ", [");
    a64_register_name_append(
        rb, vir::register_number(vir_asm_descriptor_register(d)), 1);
    common::vtext_char_append(rb, ']');
    if (op[0] == 'l')
        common::vtext_string_append(rb, "\n\t");
}

/* a 16-byte register operand's pair (descriptor d: its first register in
   bits 27 and up) loaded or stored at its address */
void a64_vir_pair_access(common::Buffer *rb, const char *op, uint32_t d)
{
    common::vtext_string_append(rb, op);
    common::vtext_char_append(rb, '\t');
    a64_register_name_append(rb, static_cast<int>(d >> 27), 1);
    common::vtext_string_append(rb, ", ");
    a64_register_name_append(rb, static_cast<int>(d >> 27) + 1, 1);
    common::vtext_string_append(rb, ", [");
    a64_register_name_append(
        rb, vir::register_number(vir_asm_descriptor_register(d)), 1);
    common::vtext_char_append(rb, ']');
    if (op[0] == 'l')
        common::vtext_string_append(rb, "\n\t");
}

/* between descriptor d's stand-in and the register the template names */
static void a64_vir_stand_in_move(common::Buffer *rb, bool load, uint32_t d)
{
    int from = vir_asm_template_register(d),
        to = vir::register_number(vir_asm_descriptor_register(d));

    if (load)
        std::swap(from, to);
    common::vtext_string_append(rb, "mov\t");
    if (vir_asm_descriptor_kind(d) == A64AsmOperandVectorRegister) {
        common::vtext_char_append(rb, 'v');
        common::vtext_signed_append(rb, to);
        common::vtext_string_append(rb, ".16b, v");
        common::vtext_signed_append(rb, from);
        common::vtext_string_append(rb, ".16b");
    } else {
        a64_register_name_append(rb, to, 1);
        common::vtext_string_append(rb, ", ");
        a64_register_name_append(rb, from, 1);
    }
    if (load)
        common::vtext_string_append(rb, "\n\t");
}

/* flag outputs ("=@cc<cond>"): the condition into the output's register, on
   each way out of the statement before anything changes the flags */
static void a64_vir_flag_outputs(cc::Unit *c, common::Buffer *rb,
                                 const AstAsmStatement *a,
                                 const A64AsmOperand *op)
{
    for (uint32_t k = 0; k < a->nout; k++) {
        const char *flag = strstr(c->strs[a->ops[k].constraint - 1].s, "@cc");

        if (!flag)
            continue;
        common::vtext_string_append(rb, "\n\tcset\t");
        a64_register_name_append(rb, op[k].register_number, 0);
        common::vtext_string_append(rb, ", ");
        common::vtext_string_append(rb, flag + 3);
    }
}

/* an asm or asmgoto (block b's terminator: its labels the successors', the
   fallthrough a branch, as an invoke's normal edge) */
void a64_vir_asm_lower(A64VirContext *context, uint32_t b, const vir::Insn *in,
                       uint8_t res)
{
    CodegenContext *e = context->context;
    const vir::Function *f = context->function;
    cc::Unit *c = e->compile_context;
    const AstAsmStatement *a = &c->asms[in->a];
    uint32_t nops = a->nout + a->nin;
    uint32_t no = f->extra[in->b], ni = f->extra[in->b + 1];
    auto *op = VALLOCA(A64AsmOperand, nops + 1);
    std::array<uint64_t, 2> masks = {
        (1ull << 18) | (1ull << 29) | (1ull << 30),
        f->extra[in->b + 2 + no + 2 * ni]}; /* reads, writes */

    auto *labels = VALLOCA(uint32_t, a->nlabel + 1);
    bool go = in->op == vir::Op::Asmgoto;
    uint8_t slot_outputs[vir::REGISTER_CONSTRAINT_MAX],
        slot_registers[vir::REGISTER_CONSTRAINT_MAX];
    std::array<char, vir::REGISTER_CONSTRAINT_MAX> slot_prefixes;
    uint32_t nslot = 0;
    std::array<uint32_t, vir::REGISTER_CONSTRAINT_MAX> sve;
    uint32_t nsve = 0;
    std::array<uint32_t, vir::REGISTER_CONSTRAINT_MAX> pairs;
    uint32_t npairs = 0;
    std::array<uint32_t, vir::REGISTER_CONSTRAINT_MAX> stand_ins = {};
    uint32_t nstand = 0;
    uint8_t any_result = vir::VirRegisterNone;

    if (go && f->extra[in->c] != a->nlabel)
        a64_vir_fail(context, virbuild_failure(VirbuildFailureInlineAssembly));
    for (uint32_t k = 0; go && k < a->nlabel; k++) {
        labels[k] =
            a64_vir_successor_label(context, b, 1 + k, f->extra[in->c + 2 + k]);
        e->label_reference_counts[labels[k]] |= CODEGEN_LABEL_EXTERNAL;
    }
    memset(op, 0, (nops + 1) * sizeof(A64AsmOperand));
    for (uint32_t k = 0; k < nops; k++) {
        op[k].type = a->ops[k].type;
        if (a->ops[k].expr)
            op[k].type = ast_node(c, a->ops[k].expr)->ty;
        op[k].name = a->ops[k].name;
        op[k].is_output = k < a->nout;
    }
    for (uint32_t k = 0; k < no; k++) {
        uint32_t d = f->extra[in->b + 2 + k];
        A64AsmOperand *o = &op[vir_asm_descriptor_index(d)];

        o->kind = static_cast<uint8_t>(vir_asm_descriptor_kind(d));
        o->register_number = vir_asm_template_register(d);
        if (vir_asm_register_is_any(d)) {
            /* (a result nothing reads has none: v31, the lowering's) */
            any_result = res;
            if (res == vir::VirRegisterNone)
                any_result = vir::register_make(1, 31);
            o->register_number = vir::register_number(any_result);
        }
    }
    for (uint32_t j = 0; j < ni; j++) {
        uint32_t d = f->extra[in->b + 2 + no + 2 * j],
                 v = f->extra[in->b + 3 + no + 2 * j];
        uint8_t r = vir_asm_descriptor_register(d);
        A64AsmOperand *o = &op[vir_asm_descriptor_index(d)];

        if (r != vir::VirRegisterNone) {
            if (j >= context->operand_count ||
                context->operand_registers[j] != r)
                a64_vir_fail(context,
                             virbuild_failure(VirbuildFailureInlineAssembly));
            if (!vir::register_class_of(r))
                masks[0] |= 1ull << vir::register_number(r);
        }
        if (vir_asm_descriptor_kind(d) == A64AsmOperandOutputSlot) {
            slot_outputs[nslot] = o->register_number;
            /* (a vector output's: its size's register name) */
            slot_prefixes[nslot] = 'x';
            if (o->kind == A64AsmOperandVectorRegister) {
                uint64_t size = codegen_type_size(c, o->type);

                slot_prefixes[nslot] = 'q';
                if (size == 4)
                    slot_prefixes[nslot] = 's';
                else if (size == 8)
                    slot_prefixes[nslot] = 'd';
            }
            slot_registers[nslot++] = vir::register_number(r);
            continue;
        }
        if (vir_asm_descriptor_kind(d) == A64AsmOperandPair) {
            o->kind = A64AsmOperandRegister;
            o->register_number = static_cast<uint8_t>(d >> 27);
            o->is_wide = true;
            o->value.register_high = static_cast<uint8_t>((d >> 27) + 1);
            pairs[npairs++] = d;
            continue;
        }
        if (vir_asm_descriptor_kind(d) == A64AsmOperandSve) {
            o->kind = A64AsmOperandVectorRegister;
            o->register_number = static_cast<uint8_t>(vir_asm_sve_number(d));
            sve[nsve++] = d;
            continue;
        }
        if (vir_asm_has_stand_in(d))
            stand_ins[nstand++] = d;
        if (vir_asm_register_is_any(d)) {
            if (d &
                VIR_ASM_INOUT) { /* (no other operand is in the result's register) */
                a64_vir_register_copy(context, any_result,
                                      context->operand_registers[j]);
                continue;
            }
            o->kind = A64AsmOperandVectorRegister;
            o->register_number =
                vir::register_number(context->operand_registers[j]);
            continue;
        }
        if (d & VIR_ASM_INOUT) { /* (the output's register) */
            o->kind = static_cast<uint8_t>(vir_asm_descriptor_kind(d));
            o->register_number = vir_asm_template_register(d);
            continue;
        }
        o->kind = static_cast<uint8_t>(vir_asm_descriptor_kind(d));
        if (r != vir::VirRegisterNone) {
            o->register_number = vir_asm_template_register(d);
            continue;
        }
        if (o->kind == A64AsmOperandZero)
            continue;
        if (!a64_vir_value_is_constant(f, v))
            a64_vir_fail(context,
                         virbuild_failure(VirbuildFailureInlineAssembly));
        const vir::Insn *k = &f->insns[v];
        if (k->op == vir::Op::Symaddr) {
            o->value.kind = CodegenValueAddress;
            o->value.reference = k->a;
            o->value.integer = static_cast<I128>(a64_vir_constant_bits(k));
        } else if (k->op == vir::Op::Iconst) {
            o->value = codegen_value_constant(a64_vir_constant_integer(k));
        } else {
            a64_vir_fail(context,
                         virbuild_failure(VirbuildFailureInlineAssembly));
        }
    }
    common::Buffer *rb = &e->raw;
    size_t start = rb->n;
    /* asm goto with outputs: the template's labels are trampolines in the
       text that store the outputs (assembly-code.cpp), as the fallthrough does */
    uint32_t *trampolines = labels;
    /* fp clobbered: x29 pushed around the text, so that a frame record stays
       valid (the text's operands are in registers, none addressed from sp) */
    bool keep_fp = masks[1] >> 29 & 1;
    bool leaves = nslot || (go && keep_fp);
    if (leaves) {
        trampolines = VALLOCA(uint32_t, a->nlabel + 2);
        for (uint32_t k = 0; k <= a->nlabel; k++)
            trampolines[k] = a64_label_new(e);
    }
    /* SVE operands: loaded before the template, stored after it */
    for (uint32_t k = 0; k < nsve; k++)
        if (sve[k] & VIR_ASM_SVE_READ)
            codegen::a64_vir_sve_access(rb, "ldr", sve[k]);
    if (keep_fp)
        common::vtext_string_append(rb, "str\tx29, [sp, #-16]!\n\t");
    /* __int128 register operands: their pair loaded before, stored after */
    for (uint32_t k = 0; k < npairs; k++)
        if (pairs[k] & VIR_ASM_SVE_READ)
            codegen::a64_vir_pair_access(rb, "ldp", pairs[k]);
    for (uint32_t k = 0; k < nstand; k++)
        a64_vir_stand_in_move(rb, true, stand_ins[k]);
    const size_t written = rb->n;
    a64_asm_template_append(e, rb, a, codegen::instruction_location(e, *f, in),
                            op, trampolines);
    if (target_is_darwin(e->compile_context))
        codegen_apple_assembly_translate(rb, written);
    if (!leaves)
        a64_vir_flag_outputs(c, rb, a, op);
    for (uint32_t k = 0; k < no; k++) {
        uint32_t d = f->extra[in->b + 2 + k];

        if (!vir_asm_has_stand_in(d))
            continue;
        common::vtext_string_append(rb, "\n\t");
        a64_vir_stand_in_move(rb, false, d);
    }
    for (uint32_t k = 0; k < npairs; k++)
        if (pairs[k] & VIR_ASM_INOUT)
            codegen::a64_vir_pair_access(rb, "\n\tstp", pairs[k]);
    if (keep_fp && !go)
        common::vtext_string_append(rb, "\n\tldr\tx29, [sp], #16");
    for (uint32_t k = 0; k < nsve; k++)
        if (sve[k] & VIR_ASM_INOUT)
            codegen::a64_vir_sve_access(rb, "\n\tstr", sve[k]);
    for (uint32_t k = 0; leaves && k <= a->nlabel; k++) {
        if (k) {
            common::vtext_char_append(rb, '\n');
            a64_print_label(rb, e->top_symbol, trampolines[k - 1]);
            common::vtext_char_append(rb, ':');
        }
        a64_vir_flag_outputs(c, rb, a, op);
        for (uint32_t s = 0; s < nslot; s++) {
            common::vtext_string_append(rb, "\n\tstr\t");
            if (slot_prefixes[s] == 'x') {
                a64_register_name_append(rb, slot_outputs[s], 1);
            } else {
                common::vtext_char_append(rb, slot_prefixes[s]);
                common::vtext_unsigned_append(rb, slot_outputs[s]);
            }
            common::vtext_string_append(rb, ", [");
            a64_register_name_append(rb, slot_registers[s], 1);
            common::vtext_char_append(rb, ']');
        }
        if (keep_fp)
            common::vtext_string_append(rb, "\n\tldr\tx29, [sp], #16");
        common::vtext_string_append(rb, "\n\tb\t");
        uint32_t to = trampolines[a->nlabel];
        if (k)
            to = labels[k - 1];
        a64_print_label(rb, e->top_symbol, to);
    }
    if (leaves) {
        common::vtext_char_append(rb, '\n');
        a64_print_label(rb, e->top_symbol, trampolines[a->nlabel]);
        common::vtext_char_append(rb, ':');
    }
    /* extended asm reads and writes only its operands and clobbers: the
       registers after the text, as a64_asm_emit's; basic asm and asm goto
       (its labels need what is live there) stay unknown */
    bool basic = (nops == 0 && a->nclob == 0) || go;
    auto length = static_cast<uint32_t>(rb->n - start);
    if (!basic) {
        std::array<char, sizeof masks> bytes;

        memcpy(bytes.data(), masks.data(), sizeof masks);
        common::vtext_append(rb, bytes.data(), sizeof bytes);
    }
    A64Record *rec = a64_record_emit(e, A64OpRaw);
    rec->offset = static_cast<int32_t>(start);
    rec->reference = length;
    rec->condition = 1;
    if (!basic)
        rec->condition = A64_RAW_HAS_REGISTER_MASKS;
    context->flag_condition = -1, context->zero_test_register = -1,
    context->test_bit = -1;
    context->carry_value = vir::BLOCK_NONE;
    if (go) {
        uint32_t fall = f->extra[in->c + 1];

        for (uint32_t k = 0; k < a->nlabel; k++) {
            a64_label_edge_add(e, labels[k]);
            e->label_reference_counts[labels[k]]++;
        }
        /* What follows is a block of its own to the record passes (codegen/opt.cpp), as behind an
           invoke: a store there does not make one in front of the asm dead, which its labels may
           read. */
        const uint32_t behind = a64_label_new(e);
        e->label_reference_counts[behind] |= CODEGEN_LABEL_EXTERNAL;
        a64_record_emit(e, A64OpLabel)->label = behind;
        if (a64_vir_edge_is_plain(context, b, 0))
            a64_vir_goto_emit(context, b, a64_vir_block_chase(context, fall));
        else
            a64_jump_emit(e, a64_vir_successor_label(context, b, 0, fall));
        return;
    }
    if (no == 1 && res != vir::VirRegisterNone) {
        uint8_t r = vir_asm_output_register(f, in, 0);

        if (r != vir::VirRegisterNone)
            codegen::a64_vir_register_copy(context, res, r);
    }
}
} // namespace codegen

} // extern "C++"
