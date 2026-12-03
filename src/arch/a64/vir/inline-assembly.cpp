/* arm64 lowering of VIR: inline assembly (SPEC-vir.md 8.6, 15.10).  The
   builder fixed every register operand (codegen/vir/lower-asm.cpp, the
   descriptors in preir.h); the allocator put the values there. */

#include "lowering-internal.h"

namespace codegen
{

/* an SVE operand's load or store (descriptor d) as text */
VPRIV void a64_vir_sve_access(common::tbuf *rb, const char *op, uint32_t d)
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
        rb, VIR_REGISTER_NUMBER(vir_asm_descriptor_register(d)), 1);
    common::vtext_char_append(rb, ']');
    if (op[0] == 'l')
        common::vtext_string_append(rb, "\n\t");
}

/* a 16-byte register operand's pair (descriptor d: its first register in
   bits 27 and up) loaded or stored at its address */
VPRIV void a64_vir_pair_access(common::tbuf *rb, const char *op, uint32_t d)
{
    common::vtext_string_append(rb, op);
    common::vtext_char_append(rb, '\t');
    a64_register_name_append(rb, static_cast<int>(d >> 27), 1);
    common::vtext_string_append(rb, ", ");
    a64_register_name_append(rb, static_cast<int>(d >> 27) + 1, 1);
    common::vtext_string_append(rb, ", [");
    a64_register_name_append(
        rb, VIR_REGISTER_NUMBER(vir_asm_descriptor_register(d)), 1);
    common::vtext_char_append(rb, ']');
    if (op[0] == 'l')
        common::vtext_string_append(rb, "\n\t");
}

/* an asm or asmgoto (block b's terminator: its labels the successors', the
   fallthrough a branch, as an invoke's normal edge) */
VPRIV void a64_vir_asm_lower(a64_vir_context *L, uint32_t b,
                             const vir::Insn *in, uint8_t res)
{
    codegen_context *e = L->context;
    const vir::Function *f = L->function;
    cc::Context *c = e->compile_context;
    const ast_asm_statement *a = &c->asms[in->a];
    uint32_t nops = a->nout + a->nin;
    uint32_t no = f->extra[in->b], ni = f->extra[in->b + 1];
    a64_asm_operand *op = static_cast<a64_asm_operand *>(
        __builtin_alloca((nops + 1) * sizeof(a64_asm_operand)));
    uint64_t masks[2] = {(1ull << 18) | (1ull << 29) | (1ull << 30),
                         f->extra[in->b + 2 + no + 2 * ni]}; /* reads, writes */

    uint32_t *labels = static_cast<uint32_t *>(
        __builtin_alloca((a->nlabel + 1) * sizeof(uint32_t)));
    bool go = in->op == vir::VIR_OP_ASMGOTO;
    uint8_t slot_outputs[VIR_REGISTER_CONSTRAINT_MAX],
        slot_registers[VIR_REGISTER_CONSTRAINT_MAX];
    char slot_prefixes[VIR_REGISTER_CONSTRAINT_MAX];
    uint32_t nslot = 0;
    uint32_t sve[VIR_REGISTER_CONSTRAINT_MAX], nsve = 0;
    uint32_t pairs[VIR_REGISTER_CONSTRAINT_MAX], npairs = 0;

    if (go && f->extra[in->c] != a->nlabel)
        a64_vir_fail(L, VIRBUILD_FAILURE(inline_assembly));
    for (uint32_t k = 0; go && k < a->nlabel; k++) {
        labels[k] =
            a64_vir_successor_label(L, b, 1 + k, f->extra[in->c + 2 + k]);
        e->label_reference_counts[labels[k]] |= CODEGEN_LABEL_EXTERNAL;
    }
    memset(op, 0, (nops + 1) * sizeof(a64_asm_operand));
    for (uint32_t k = 0; k < nops; k++) {
        op[k].type = N(a->ops[k].expr)->ty;
        op[k].name = a->ops[k].name;
        op[k].is_output = k < a->nout;
    }
    for (uint32_t k = 0; k < no; k++) {
        uint32_t d = f->extra[in->b + 2 + k];
        a64_asm_operand *o = &op[vir_asm_descriptor_index(d)];

        o->kind = static_cast<uint8_t>(vir_asm_descriptor_kind(d));
        o->register_number = static_cast<uint8_t>(
            VIR_REGISTER_NUMBER(vir_asm_descriptor_register(d)));
    }
    for (uint32_t j = 0; j < ni; j++) {
        uint32_t d = f->extra[in->b + 2 + no + 2 * j],
                 v = f->extra[in->b + 3 + no + 2 * j];
        uint8_t r = vir_asm_descriptor_register(d);
        a64_asm_operand *o = &op[vir_asm_descriptor_index(d)];

        if (r != vir::VIR_REGISTER_NONE) {
            if (j >= L->operand_count || L->operand_registers[j] != r)
                a64_vir_fail(L, VIRBUILD_FAILURE(inline_assembly));
            if (!VIR_REGISTER_CLASS(r))
                masks[0] |= 1ull << VIR_REGISTER_NUMBER(r);
        }
        if (vir_asm_descriptor_kind(d) == A64_ASM_OPERAND_OUTPUT_SLOT) {
            slot_outputs[nslot] = o->register_number;
            /* (a vector output's: its size's register name) */
            slot_prefixes[nslot] = 'x';
            if (o->kind == A64_ASM_OPERAND_VECTOR_REGISTER) {
                uint64_t size = codegen_type_size(c, o->type);

                slot_prefixes[nslot] = 'q';
                if (size == 4)
                    slot_prefixes[nslot] = 's';
                else if (size == 8)
                    slot_prefixes[nslot] = 'd';
            }
            slot_registers[nslot++] =
                static_cast<uint8_t>(VIR_REGISTER_NUMBER(r));
            continue;
        }
        if (vir_asm_descriptor_kind(d) == A64_ASM_OPERAND_PAIR) {
            o->kind = A64_ASM_OPERAND_REGISTER;
            o->register_number = static_cast<uint8_t>(d >> 27);
            o->is_wide = true;
            o->value.register_high = static_cast<uint8_t>((d >> 27) + 1);
            pairs[npairs++] = d;
            continue;
        }
        if (vir_asm_descriptor_kind(d) == A64_ASM_OPERAND_SVE) {
            o->kind = A64_ASM_OPERAND_VECTOR_REGISTER;
            o->register_number = static_cast<uint8_t>(vir_asm_sve_number(d));
            sve[nsve++] = d;
            continue;
        }
        if (d & VIR_ASM_INOUT) { /* (the output's register) */
            o->kind = static_cast<uint8_t>(vir_asm_descriptor_kind(d));
            o->register_number = static_cast<uint8_t>(VIR_REGISTER_NUMBER(r));
            continue;
        }
        o->kind = static_cast<uint8_t>(vir_asm_descriptor_kind(d));
        if (r != vir::VIR_REGISTER_NONE) {
            o->register_number = static_cast<uint8_t>(VIR_REGISTER_NUMBER(r));
            continue;
        }
        if (o->kind == A64_ASM_OPERAND_ZERO)
            continue;
        if (!a64_vir_value_is_constant(f, v))
            a64_vir_fail(L, VIRBUILD_FAILURE(inline_assembly));
        const vir::Insn *k = &f->insns[v];
        if (k->op == vir::VIR_OP_SYMADDR) {
            o->value.kind = CODEGEN_VALUE_ADDRESS;
            o->value.reference = k->a;
            o->value.integer = static_cast<i128>(a64_vir_constant_bits(k));
        } else if (k->op == vir::VIR_OP_ICONST) {
            o->value = codegen_value_constant(a64_vir_constant_integer(k));
        } else {
            a64_vir_fail(L, VIRBUILD_FAILURE(inline_assembly));
        }
    }
    common::tbuf *rb = &e->raw;
    size_t start = rb->n;
    /* asm goto with outputs: the template's labels are trampolines in the
       text that store the outputs (lower-asm.cpp), as the fallthrough does */
    uint32_t *trampolines = labels;
    if (nslot) {
        trampolines = static_cast<uint32_t *>(
            __builtin_alloca((a->nlabel + 2) * sizeof(uint32_t)));
        for (uint32_t k = 0; k <= a->nlabel; k++)
            trampolines[k] = a64_label_new(e);
    }
    /* SVE operands: loaded before the template, stored after it */
    for (uint32_t k = 0; k < nsve; k++)
        if (sve[k] & VIR_ASM_SVE_READ)
            codegen::a64_vir_sve_access(rb, "ldr", sve[k]);
    /* fp clobbered where the frame record must stay: x29 pushed around the
       text (its operands are in registers, none addressed from sp) */
    bool keep_fp = L->fp_kept_on_stack && (masks[1] >> 29 & 1);
    if (keep_fp && go)
        a64_vir_fail(L, VIRBUILD_FAILURE(inline_assembly));
    if (keep_fp)
        common::vtext_string_append(rb, "str\tx29, [sp, #-16]!\n\t");
    /* __int128 register operands: their pair loaded before, stored after */
    for (uint32_t k = 0; k < npairs; k++)
        if (pairs[k] & VIR_ASM_SVE_READ)
            codegen::a64_vir_pair_access(rb, "ldp", pairs[k]);
    a64_asm_template_append(e, rb, a, e->current_location, op, trampolines);
    for (uint32_t k = 0; k < npairs; k++)
        if (pairs[k] & VIR_ASM_INOUT)
            codegen::a64_vir_pair_access(rb, "\n\tstp", pairs[k]);
    if (keep_fp)
        common::vtext_string_append(rb, "\n\tldr\tx29, [sp], #16");
    for (uint32_t k = 0; k < nsve; k++)
        if (sve[k] & VIR_ASM_INOUT)
            codegen::a64_vir_sve_access(rb, "\n\tstr", sve[k]);
    for (uint32_t k = 0; nslot && k <= a->nlabel; k++) {
        if (k) {
            common::vtext_char_append(rb, '\n');
            a64_print_label(rb, e->top_symbol, trampolines[k - 1]);
            common::vtext_char_append(rb, ':');
        }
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
        common::vtext_string_append(rb, "\n\tb\t");
        uint32_t to = trampolines[a->nlabel];
        if (k)
            to = labels[k - 1];
        a64_print_label(rb, e->top_symbol, to);
    }
    if (nslot) {
        common::vtext_char_append(rb, '\n');
        a64_print_label(rb, e->top_symbol, trampolines[a->nlabel]);
        common::vtext_char_append(rb, ':');
    }
    /* extended asm reads and writes only its operands and clobbers: the
       registers after the text, as a64_asm_emit's; basic asm and asm goto
       (its labels need what is live there) stay unknown */
    bool basic = (nops == 0 && a->nclob == 0) || go;
    uint32_t length = static_cast<uint32_t>(rb->n - start);
    if (!basic) {
        char bytes[sizeof masks];

        memcpy(bytes, masks, sizeof masks);
        common::vtext_append(rb, bytes, sizeof bytes);
    }
    a64_record *rec = a64_record_emit(e, A64_OP_RAW);
    rec->offset = static_cast<int32_t>(start);
    rec->reference = length;
    rec->condition = 1;
    if (!basic)
        rec->condition = A64_RAW_HAS_REGISTER_MASKS;
    L->flag_condition = -1, L->zero_test_register = -1, L->test_bit = -1;
    L->carry_value = VIR_BLOCK_NONE;
    if (go) {
        uint32_t fall = f->extra[in->c + 1];

        for (uint32_t k = 0; k < a->nlabel; k++) {
            a64_label_edge_add(e, labels[k]);
            e->label_reference_counts[labels[k]]++;
        }
        if (a64_vir_edge_is_plain(L, b, 0))
            a64_vir_goto_emit(L, b, a64_vir_block_chase(L, fall));
        else
            a64_jump_emit(e, a64_vir_successor_label(L, b, 0, fall));
        return;
    }
    if (no == 1 && res != vir::VIR_REGISTER_NONE) {
        uint8_t r = vir_asm_output_register(f, in, 0);

        codegen::a64_vir_register_copy(L, res, r);
    }
}

} // namespace codegen
