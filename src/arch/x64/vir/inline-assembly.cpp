/* x86-64 lowering of VIR: inline assembly (SPEC-vir.md 8.6, 15.10).  The
   builder fixed every register operand (codegen/vir/lower-asm.cpp, the
   descriptors in preir.h); the allocator put the values there, and the
   template is printed as the direct emitter's (x64_asm_template_append). */

#include "lowering-internal.h"

namespace codegen
{
namespace
{

/* the x86 register number of a descriptor's VIR register byte */
uint8_t x64_vir_asm_register(uint8_t r)
{
    return static_cast<uint8_t>(x64_vir_register_number(r));
}

/* asm statement a's operand k as the printer sees it, from descriptor d
   (value v: an immediate's constant) */
void x64_vir_asm_operand_set(x64_vir_context *L, X64AsmOperand *o, uint32_t d,
                             uint32_t v)
{
    const vir::Function *f = L->function;
    uint8_t r = vir_asm_descriptor_register(d);

    switch (vir_asm_descriptor_kind(d)) {
    case A64_ASM_OPERAND_REGISTER:
    case A64_ASM_OPERAND_VECTOR_REGISTER:
        o->kind = X64_ASM_OPERAND_REGISTER;
        o->register_number = x64_vir_asm_register(r);
        return;
    case A64_ASM_OPERAND_PAIR: /* (its text: rax, as clang's) */
        o->kind = X64_ASM_OPERAND_REGISTER;
        o->register_number = RAX;
        return;
    case A64_ASM_OPERAND_X87:
        o->kind = X64_ASM_OPERAND_X87;
        o->register_number = (d & VIR_ASM_X87_ST1) != 0;
        return;
    case A64_ASM_OPERAND_MEMORY:
        o->kind = X64_ASM_OPERAND_MEMORY;
        o->lvalue = codegen_lvalue{.kind = CODEGEN_LVALUE_REGISTER,
                                   .register_number = x64_vir_asm_register(r)};
        return;
    case A64_ASM_OPERAND_IMMEDIATE: {
        const vir::Insn *k = &f->insns[v];

        o->kind = X64_ASM_OPERAND_IMMEDIATE;
        if (k->op == vir::VIR_OP_SYMADDR) {
            o->value.kind = CODEGEN_VALUE_ADDRESS;
            o->value.reference = k->a;
            o->value.integer = static_cast<i128>(x64_vir_constant_bits(k));
        } else if (k->op == vir::VIR_OP_ICONST) {
            o->value = codegen_value_constant(x64_vir_constant_bits(k));
        } else {
            x64_vir_fail(L, VIRBUILD_FAILURE(inline_assembly));
        }
        return;
    }
    default:
        x64_vir_fail(L, VIRBUILD_FAILURE(inline_assembly));
    }
}

/* a 16-byte "A" operand: rdx:rax loaded from (load) or stored to the
   address in descriptor d's register */
void x64_vir_pair_access(common::tbuf *rb, bool load, uint32_t d)
{
    static const char *const names[16] = {
        "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
        "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};
    const char *base =
        names[VIR_REGISTER_NUMBER(vir_asm_descriptor_register(d)) & 15];
    char line[64];

    for (int half = 0; half < 2; half++) {
        const char *reg = "rax";
        if (half)
            reg = "rdx";
        if (load)
            snprintf(line, sizeof line, "\tmovq\t%d(%%%s), %%%s\n", 8 * half,
                     base, reg);
        else
            snprintf(line, sizeof line, "\tmovq\t%%%s, %d(%%%s)\n", reg,
                     8 * half, base);
        common::vtext_string_append(rb, line);
    }
}

/* an x87 load (fld) or store and pop (fstp) of descriptor d's operand */
void x64_vir_x87_access(common::tbuf *rb, bool load, uint32_t d)
{
    static const char *const names[16] = {
        "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
        "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};
    uint32_t size = vir_asm_x87_size(d);

    common::vtext_string_append(rb, "\tfld");
    if (!load) {
        rb->n -= 3;
        common::vtext_string_append(rb, "fstp");
    }
    if (size == 4)
        common::vtext_char_append(rb, 's');
    else if (size == 8)
        common::vtext_char_append(rb, 'l');
    else
        common::vtext_char_append(rb, 't');
    common::vtext_string_append(rb, "\t(%");
    common::vtext_string_append(
        rb, names[VIR_REGISTER_NUMBER(vir_asm_descriptor_register(d)) & 15]);
    common::vtext_string_append(rb, ")\n");
}

} // namespace

/* an asm or asmgoto (block b's terminator: its labels the successors', the
   fallthrough a jump, as an invoke's normal edge); p: the operands'
   registers */
VPRIV void x64_vir_asm_lower(x64_vir_context *L, uint32_t b,
                             const vir::Insn *in, const uint8_t *p, uint32_t n,
                             uint8_t res)
{
    codegen_context *e = L->context;
    const vir::Function *f = L->function;
    cc::Context *c = e->compile_context;
    if (in->a & VIR_ASM_STENCIL) {
        /* (a builtin's code, its block's address in rdi) */
        common::tbuf *rb = &e->raw;
        size_t start = rb->n;
        if (n < 1 || p[0] != RDI)
            x64_vir_fail(L, VIRBUILD_FAILURE(inline_assembly));
        x64_x86_stencil_append(e, rb, in->a & ~VIR_ASM_STENCIL);
        record *ri = x64_record_emit(e, X64_OP_RAW);
        ri->offset = static_cast<int32_t>(start);
        ri->reference = static_cast<uint32_t>(rb->n - start);
        ri->shift = X64_RAW_USER;
        L->compare_condition = UINT32_MAX, L->carry_value = 0,
        L->fsetcc_value = 0;
        return;
    }
    const ast_asm_statement *a = &c->asms[in->a];
    uint32_t nops = a->nout + a->nin, nplus = 0;
    uint32_t no = f->extra[in->b], ni = f->extra[in->b + 1];
    X64AsmOperand *op = static_cast<X64AsmOperand *>(
        __builtin_alloca((nops + 1) * sizeof(X64AsmOperand)));
    uint32_t *labels = static_cast<uint32_t *>(
        __builtin_alloca((a->nlabel + 1) * sizeof(uint32_t)));
    bool go = in->op == vir::VIR_OP_ASMGOTO;
    uint8_t slot_outputs[VIR_REGISTER_CONSTRAINT_MAX],
        slot_registers[VIR_REGISTER_CONSTRAINT_MAX];
    uint32_t nslot = 0;
    uint32_t x87[VIR_REGISTER_CONSTRAINT_MAX], nx87 = 0;
    uint32_t pairs[VIR_REGISTER_CONSTRAINT_MAX], npairs = 0;

    if (go && f->extra[in->c] != a->nlabel)
        x64_vir_fail(L, VIRBUILD_FAILURE(inline_assembly));
    for (uint32_t k = 0; go && k < a->nlabel; k++)
        labels[k] = x64_vir_edge_target(L, b, 1 + k, f->extra[in->c + 2 + k]);
    memset(op, 0, (nops + 1) * sizeof(X64AsmOperand));
    for (uint32_t k = 0; k < nops; k++) {
        op[k].type = N(a->ops[k].expr)->ty;
        op[k].name = a->ops[k].name;
        op[k].is_output = k < a->nout;
        op[k].tied_output = -1;
        op[k].size = static_cast<int>(codegen_type_size(c, op[k].type));
        if (k < a->nout && strchr(c->strs[a->ops[k].constraint - 1].s, '+')) {
            op[k].is_input_output = 1;
            nplus++;
        }
    }
    for (uint32_t k = 0; k < no; k++) {
        uint32_t d = f->extra[in->b + 2 + k];

        x64_vir_asm_operand_set(L, &op[vir_asm_descriptor_index(d)], d, 0);
    }
    for (uint32_t j = 0; j < ni; j++) {
        uint32_t d = f->extra[in->b + 2 + no + 2 * j],
                 v = f->extra[in->b + 3 + no + 2 * j];
        uint8_t r = vir_asm_descriptor_register(d);
        X64AsmOperand *o = &op[vir_asm_descriptor_index(d)];

        if (r != vir::VIR_REGISTER_NONE && (j >= n || p[j] != r))
            x64_vir_fail(L, VIRBUILD_FAILURE(inline_assembly));
        if (vir_asm_descriptor_kind(d) == A64_ASM_OPERAND_OUTPUT_SLOT) {
            slot_outputs[nslot] = o->register_number;
            slot_registers[nslot++] = x64_vir_asm_register(r);
            continue;
        }
        if (vir_asm_descriptor_kind(d) == A64_ASM_OPERAND_X87)
            x87[nx87++] = d;
        if (vir_asm_descriptor_kind(d) == A64_ASM_OPERAND_PAIR)
            pairs[npairs++] = d;
        x64_vir_asm_operand_set(L, o, d, v);
    }
    common::tbuf *rb = &e->raw;
    size_t start = rb->n;
    uint32_t serial = e->asm_statement_count++;
    /* the x87 stack: what is read, st(1) first (x64_asm's rules) */
    for (int st = 1; st >= 0; st--)
        for (uint32_t k = 0; k < nx87; k++)
            if ((x87[k] & VIR_ASM_SVE_READ) &&
                ((x87[k] & VIR_ASM_X87_ST1) != 0) == (st == 1)) {
                x64_vir_x87_access(rb, true, x87[k]);
                break;
            }
    /* rdx:rax of a 16-byte "A" input (only one: both registers are fixed) */
    for (uint32_t k = 0; k < npairs; k++)
        if (pairs[k] & VIR_ASM_SVE_READ) {
            x64_vir_pair_access(rb, true, pairs[k]);
            break;
        }
    /* asm goto with outputs: the template's labels are trampolines in the
       text that store the outputs (lower-asm.cpp), as the fallthrough does */
    uint32_t *trampolines = labels;
    if (nslot) {
        trampolines = static_cast<uint32_t *>(
            __builtin_alloca((a->nlabel + 2) * sizeof(uint32_t)));
        for (uint32_t k = 0; k <= a->nlabel; k++)
            trampolines[k] = virbuild_walk_label_new(e);
    }
    x64_asm_template_append(e, rb, a, e->current_location, op, nplus,
                            trampolines, serial);
    /* the x87 stack after the template: its outputs from st(0) up, then the
       inputs it did not pop (one in st(1) is popped when the asm clobbers
       st(1), as GCC's rules) */
    if (nx87) {
        bool read[2] = {false, false}, out[2] = {false, false}, popped = false,
             kept = false;
        int depth;

        for (uint32_t k = 0; k < nx87; k++) {
            int st = (x87[k] & VIR_ASM_X87_ST1) != 0;
            if (x87[k] & VIR_ASM_INOUT)
                out[st] = true;
            else
                read[st] = true;
            if (x87[k] & VIR_ASM_X87_KEPT)
                kept = true;
        }
        for (uint32_t clobber : a->clobbers_range())
            if (!strcmp(c->strs[clobber - 1].s, "st(1)"))
                popped = true;
        depth = (read[0] || out[0]) + (read[1] || out[1]);
        if (read[1] && !out[1] && popped)
            depth--;
        if (kept && out[0]) /* (an "f" input under the output) */
            depth++;
        common::vtext_char_append(rb, '\n');
        for (int st = 0; depth > 0; st++, depth--) {
            bool stored = false;
            for (uint32_t k = 0; k < nx87 && !stored; k++)
                if ((x87[k] & VIR_ASM_INOUT) &&
                    ((x87[k] & VIR_ASM_X87_ST1) != 0) == (st == 1)) {
                    x64_vir_x87_access(rb, false, x87[k]);
                    stored = true;
                }
            if (!stored)
                common::vtext_string_append(rb, "\tfstp\t%st(0)\n");
        }
        rb->n--; /* (the last newline) */
    }
    for (uint32_t k = 0; k < npairs; k++)
        if (pairs[k] & VIR_ASM_INOUT) {
            common::vtext_char_append(rb, '\n');
            x64_vir_pair_access(rb, false, pairs[k]);
            rb->n--; /* (the last newline) */
        }
    /* flag outputs ("=@cc<cond>"): the condition into the output's register */
    for (uint32_t k = 0; k < a->nout; k++) {
        const char *flag = strstr(c->strs[a->ops[k].constraint - 1].s, "@cc");

        if (flag)
            x64_asm_flag_output_append(rb, flag + 3, op[k].register_number);
    }
    for (uint32_t k = 0; nslot && k <= a->nlabel; k++) {
        if (k) {
            common::vtext_string_append(rb, "\n.LBB");
            common::vtext_unsigned_append(rb, e->walk_state->function_symbol);
            common::vtext_char_append(rb, '_');
            common::vtext_unsigned_append(rb, trampolines[k - 1]);
            common::vtext_char_append(rb, ':');
        }
        for (uint32_t s = 0; s < nslot; s++) {
            /* (the output's whole register: the slot is 8 bytes) */
            static const char *const names[16] = {
                "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};

            common::vtext_string_append(rb, "\n\tmovq\t%");
            common::vtext_string_append(rb, names[slot_outputs[s] & 15]);
            common::vtext_string_append(rb, ", (%");
            common::vtext_string_append(rb, names[slot_registers[s] & 15]);
            common::vtext_char_append(rb, ')');
        }
        uint32_t to = trampolines[a->nlabel];
        if (k)
            to = labels[k - 1];
        common::vtext_string_append(rb, "\n\tjmp\t.LBB");
        common::vtext_unsigned_append(rb, e->walk_state->function_symbol);
        common::vtext_char_append(rb, '_');
        common::vtext_unsigned_append(rb, to);
    }
    if (nslot) {
        common::vtext_string_append(rb, "\n.LBB");
        common::vtext_unsigned_append(rb, e->walk_state->function_symbol);
        common::vtext_char_append(rb, '_');
        common::vtext_unsigned_append(rb, trampolines[a->nlabel]);
        common::vtext_char_append(rb, ':');
    }
    record *ri = x64_record_emit(e, X64_OP_RAW);
    ri->offset = static_cast<int32_t>(start);
    ri->reference = static_cast<uint32_t>(rb->n - start);
    ri->shift = X64_RAW_USER;
    L->compare_condition = UINT32_MAX, L->carry_value = 0, L->fsetcc_value = 0;
    if (go) {
        uint32_t fall = f->extra[in->c + 1];

        x64_vir_edge_emit(L, b, 0);
        x64_vir_goto_emit(L, b, fall);
        return;
    }
    if (no == 1 && res != vir::VIR_REGISTER_NONE) {
        int from = x64_vir_asm_register(vir_asm_output_register(f, in, 0));
        int d = x64_vir_register_number(res);

        if (d != from)
            x64_mov(e, d, from);
    }
}

} // namespace codegen
