/* x86-64 lowering of VIR: inline assembly (SPEC-vir.md 8.6, 15.10).  The
   builder fixed every register operand (codegen/vir/assembly-code.cpp, the
   descriptors in builder.cppm); the allocator put the values there, and the
   template is printed by x64_asm_template_append. */
module;

#include <utility>
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "port/stack-guard.h"

module codegen;

import :internal;
import :x64_lowering;

extern "C++" {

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
void x64_vir_asm_operand_set(X64VirContext *context, X64AsmOperand *o,
                             uint32_t d, uint32_t v)
{
    const vir::Function *f = context->function;
    uint8_t r = vir_asm_descriptor_register(d);

    switch (vir_asm_descriptor_kind(d)) {
    case A64AsmOperandRegister:
    case A64AsmOperandVectorRegister:
        o->kind = X64AsmOperandRegister;
        o->register_number = x64_vir_asm_register(r);
        if (vir_asm_has_stand_in(d)) {
            o->register_number = vir_asm_template_register(d);
            if (vir_asm_descriptor_kind(d) == A64AsmOperandVectorRegister)
                o->register_number += Xmm0;
        }
        return;
    case A64AsmOperandPair: /* (its text: rax, as clang's) */
        o->kind = X64AsmOperandRegister;
        o->register_number = Rax;
        return;
    case A64AsmOperandX87:
        o->kind = X64AsmOperandX87;
        o->register_number = (d & VIR_ASM_X87_ST1) != 0;
        return;
    case A64AsmOperandMemory:
        o->kind = X64AsmOperandMemory;
        if (r == vir::VirRegisterNone) { /* a local's slot: from the frame */
            o->lvalue = x64_vir_memory_operand(context, v, 0);
            return;
        }
        o->lvalue = CodegenLvalue{.kind = CodegenLvalueRegister,
                                  .register_number = x64_vir_asm_register(r)};
        return;
    case A64AsmOperandImmediate: {
        const vir::Insn *k = &f->insns[v];

        o->kind = X64AsmOperandImmediate;
        if (k->op == vir::Op::Symaddr) {
            o->value.kind = CodegenValueAddress;
            o->value.reference = k->a;
            o->value.integer = static_cast<I128>(x64_vir_constant_bits(k));
        } else if (k->op == vir::Op::Iconst) {
            o->value = codegen_value_constant(x64_vir_constant_bits(k));
        } else {
            x64_vir_fail(context,
                         virbuild_failure(VirbuildFailureInlineAssembly));
        }
        return;
    }
    default:
        x64_vir_fail(context, virbuild_failure(VirbuildFailureInlineAssembly));
    }
}

/* the name of general register r, for the moves around a template */
const char *x64_vir_asm_register_name(uint32_t r)
{
    static const std::array<const char *const, 16> names = {
        "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
        "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};
    return names[r & 15];
}

/* a 16-byte "A" operand: rdx:rax loaded from (load) or stored to the
   address in descriptor d's register */
void x64_vir_pair_access(common::Buffer *rb, bool load, uint32_t d)
{
    const char *base = x64_vir_asm_register_name(
        vir::register_number(vir_asm_descriptor_register(d)));
    std::array<char, 64> line;

    for (int half = 0; half < 2; half++) {
        const char *reg = "rax";
        if (half)
            reg = "rdx";
        if (load)
            snprintf(line.data(), sizeof line, "\tmovq\t%d(%%%s), %%%s\n",
                     8 * half, base, reg);
        else
            snprintf(line.data(), sizeof line, "\tmovq\t%%%s, %d(%%%s)\n", reg,
                     8 * half, base);
        common::vtext_string_append(rb, line.data());
    }
}

/* an x87 load (fld) or store and pop (fstp) of descriptor d's operand */
void x64_vir_x87_access(common::Buffer *rb, bool load, uint32_t d)
{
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
        rb, x64_vir_asm_register_name(
                vir::register_number(vir_asm_descriptor_register(d))));
    common::vtext_string_append(rb, ")\n");
}

/* between descriptor d's stand-in and the register the template names */
void x64_vir_stand_in_move(common::Buffer *rb, bool load, uint32_t d)
{
    uint32_t from = vir_asm_template_register(d),
             to = vir::register_number(vir_asm_descriptor_register(d));
    std::array<char, 32> line = {};

    if (load)
        std::swap(from, to);
    if (vir_asm_descriptor_kind(d) == A64AsmOperandVectorRegister)
        snprintf(line.data(), sizeof line, "\tmovaps\t%%xmm%u, %%xmm%u\n", from,
                 to);
    else
        snprintf(line.data(), sizeof line, "\tmovq\t%%%s, %%%s\n",
                 x64_vir_asm_register_name(from),
                 x64_vir_asm_register_name(to));
    common::vtext_string_append(rb, line.data());
}

} // namespace

/* flag outputs ("=@cc<cond>"): the condition into the output's register, on
   each way out of the statement before anything changes the flags */
static void x64_vir_flag_outputs(cc::Unit *c, common::Buffer *rb,
                                 const AstAsmStatement *a,
                                 const X64AsmOperand *op)
{
    for (uint32_t k = 0; k < a->nout; k++) {
        const char *flag = strstr(c->strs[a->ops[k].constraint - 1].s, "@cc");

        if (flag)
            x64_asm_flag_output_append(rb, flag + 3, op[k].register_number);
    }
}

/* an asm or asmgoto (block b's terminator: its labels the successors', the
   fallthrough a jump, as an invoke's normal edge); p: the operands'
   registers */
void x64_vir_asm_lower(X64VirContext *context, uint32_t b, const vir::Insn *in,
                       const uint8_t *p, uint32_t n, uint8_t res)
{
    CodegenContext *e = context->context;
    const vir::Function *f = context->function;
    cc::Unit *c = e->compile_context;
    if (in->a & VIR_ASM_STENCIL) {
        /* (a builtin's code, its block's address in rdi) */
        common::Buffer *rb = &e->raw;
        size_t start = rb->n;
        if (n < 1 || p[0] != Rdi)
            x64_vir_fail(context,
                         virbuild_failure(VirbuildFailureInlineAssembly));
        /* (no output; the block, then the constants) */
        const vir::Insn &constants = f->insns[f->extra[in->b + 5]];
        if (f->extra[in->b + 1] != 2 || constants.op != vir::Op::Iconst)
            x64_vir_fail(context,
                         virbuild_failure(VirbuildFailureInlineAssembly));
        x64_x86_stencil_append(
            rb, in->a & ~VIR_ASM_STENCIL,
            static_cast<uint32_t>(x64_vir_constant_bits(&constants)));
        Record *ri = x64_record_emit(e, X64OpRaw);
        ri->offset = static_cast<int32_t>(start);
        ri->reference = static_cast<uint32_t>(rb->n - start);
        ri->shift = X64RawUser;
        context->compare_condition = UINT32_MAX, context->carry_value = 0,
        context->carry_bit = 0, context->fsetcc_value = 0;
        return;
    }
    const AstAsmStatement *a = &c->asms[in->a];
    uint32_t nops = a->nout + a->nin, nplus = 0;
    uint32_t no = f->extra[in->b], ni = f->extra[in->b + 1];
    auto *op = VALLOCA(X64AsmOperand, nops + 1);
    auto *labels = VALLOCA(uint32_t, a->nlabel + 1);
    bool go = in->op == vir::Op::Asmgoto;
    uint8_t slot_outputs[vir::REGISTER_CONSTRAINT_MAX],
        slot_registers[vir::REGISTER_CONSTRAINT_MAX];
    uint32_t nslot = 0;
    std::array<uint32_t, vir::REGISTER_CONSTRAINT_MAX> x87;
    uint32_t nx87 = 0;
    std::array<uint32_t, vir::REGISTER_CONSTRAINT_MAX> pairs;
    uint32_t npairs = 0;
    std::array<uint32_t, vir::REGISTER_CONSTRAINT_MAX> stand_ins = {};
    uint32_t nstand = 0;
    /* r12, the base a realigned frame's locals are addressed from: kept on
       the stack around a template that writes it */
    bool keeps_base = e->function_state->frame_alignment > 16 &&
                      (f->extra[in->b + 2 + no + 2 * ni] >> R12 & 1);

    if (go && f->extra[in->c] != a->nlabel)
        x64_vir_fail(context, virbuild_failure(VirbuildFailureInlineAssembly));
    for (uint32_t k = 0; go && k < a->nlabel; k++)
        labels[k] =
            x64_vir_edge_target(context, b, 1 + k, f->extra[in->c + 2 + k]);
    memset(op, 0, (nops + 1) * sizeof(X64AsmOperand));
    for (uint32_t k = 0; k < nops; k++) {
        op[k].type = a->ops[k].type;
        if (a->ops[k].expr)
            op[k].type = ast_node(c, a->ops[k].expr)->ty;
        op[k].name = a->ops[k].name;
        op[k].is_output = k < a->nout;
        op[k].tied_output = -1;
        op[k].size = static_cast<int>(codegen_type_size(c, op[k].type));
        if (k < a->nout && strchr(c->strs[a->ops[k].constraint - 1].s, '+')) {
            op[k].is_input_output = 1;
            nplus++;
        }
    }
    /* r12 is the base of a realigned frame: an operand given it by the
       lowering (last of all) and not as a stand-in cannot keep it */
    bool base_taken = false;
    for (uint32_t k = 0; k < no; k++) {
        uint32_t d = f->extra[in->b + 2 + k];

        base_taken |=
            vir_asm_descriptor_register(d) == R12 && !vir_asm_has_stand_in(d);

        x64_vir_asm_operand_set(context, &op[vir_asm_descriptor_index(d)], d,
                                0);
    }
    for (uint32_t j = 0; j < ni; j++) {
        uint32_t d = f->extra[in->b + 2 + no + 2 * j],
                 v = f->extra[in->b + 3 + no + 2 * j];
        uint8_t r = vir_asm_descriptor_register(d);
        X64AsmOperand *o = &op[vir_asm_descriptor_index(d)];

        base_taken |= r == R12 && !vir_asm_has_stand_in(d);

        if (r != vir::VirRegisterNone && (j >= n || p[j] != r))
            x64_vir_fail(context,
                         virbuild_failure(VirbuildFailureInlineAssembly));
        if (vir_asm_descriptor_kind(d) == A64AsmOperandOutputSlot) {
            slot_outputs[nslot] = o->register_number;
            slot_registers[nslot++] = x64_vir_asm_register(r);
            continue;
        }
        if (vir_asm_descriptor_kind(d) == A64AsmOperandX87)
            x87[nx87++] = d;
        if (vir_asm_descriptor_kind(d) == A64AsmOperandPair)
            pairs[npairs++] = d;
        if (vir_asm_has_stand_in(d))
            stand_ins[nstand++] = d;
        x64_vir_asm_operand_set(context, o, d, v);
    }
    if (base_taken && e->function_state->frame_alignment > 16)
        x64_vir_fail(context, virbuild_failure(VirbuildFailureInlineAssembly));
    common::Buffer *rb = &e->raw;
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
    if (keeps_base)
        common::vtext_string_append(rb, "\tpushq\t%r12\n");
    for (uint32_t k = 0; k < nstand; k++)
        x64_vir_stand_in_move(rb, true, stand_ins[k]);
    /* asm goto with outputs: the template's labels are trampolines in the
       text that store the outputs (assembly-code.cpp), as the fallthrough does */
    bool leaves = nslot || (go && keeps_base);
    uint32_t *trampolines = labels;
    if (leaves) {
        trampolines = VALLOCA(uint32_t, a->nlabel + 2);
        for (uint32_t k = 0; k <= a->nlabel; k++)
            trampolines[k] = function_label_new(e);
    }
    x64_asm_template_append(e, rb, a, codegen::instruction_location(e, *f, in),
                            op, nplus, trampolines, serial);
    /* the x87 stack after the template: its outputs from st(0) up, then the
       inputs it did not pop (one in st(1) is popped when the asm clobbers
       st(1), as GCC's rules) */
    if (nx87) {
        bool read[2] = {false, false}, out[2] = {false, false}, popped = false,
             kept = false;
        int depth = 0;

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
    if (!leaves)
        x64_vir_flag_outputs(c, rb, a, op);
    for (uint32_t k = 0; k < no; k++) {
        uint32_t d = f->extra[in->b + 2 + k];

        if (!vir_asm_has_stand_in(d))
            continue;
        common::vtext_char_append(rb, '\n');
        x64_vir_stand_in_move(rb, false, d);
        rb->n--; /* (the last newline) */
    }
    if (keeps_base && !go)
        common::vtext_string_append(rb, "\n\tpopq\t%r12");
    for (uint32_t k = 0; leaves && k <= a->nlabel; k++) {
        if (k) {
            common::vtext_string_append(rb, "\n.LBB");
            common::vtext_unsigned_append(rb,
                                          e->function_state->function_symbol);
            common::vtext_char_append(rb, '_');
            common::vtext_unsigned_append(rb, trampolines[k - 1]);
            common::vtext_char_append(rb, ':');
        }
        x64_vir_flag_outputs(c, rb, a, op);
        for (uint32_t s = 0; s < nslot; s++) {
            /* (the output's whole register: the slot is 8 bytes) */
            common::vtext_string_append(rb, "\n\tmovq\t%");
            common::vtext_string_append(
                rb, x64_vir_asm_register_name(slot_outputs[s]));
            common::vtext_string_append(rb, ", (%");
            common::vtext_string_append(
                rb, x64_vir_asm_register_name(slot_registers[s]));
            common::vtext_char_append(rb, ')');
        }
        if (keeps_base)
            common::vtext_string_append(rb, "\n\tpopq\t%r12");
        uint32_t to = trampolines[a->nlabel];
        if (k)
            to = labels[k - 1];
        common::vtext_string_append(rb, "\n\tjmp\t.LBB");
        common::vtext_unsigned_append(rb, e->function_state->function_symbol);
        common::vtext_char_append(rb, '_');
        common::vtext_unsigned_append(rb, to);
    }
    if (leaves) {
        common::vtext_string_append(rb, "\n.LBB");
        common::vtext_unsigned_append(rb, e->function_state->function_symbol);
        common::vtext_char_append(rb, '_');
        common::vtext_unsigned_append(rb, trampolines[a->nlabel]);
        common::vtext_char_append(rb, ':');
    }
    Record *ri = x64_record_emit(e, X64OpRaw);
    ri->offset = static_cast<int32_t>(start);
    ri->reference = static_cast<uint32_t>(rb->n - start);
    ri->shift = X64RawUser;
    context->compare_condition = UINT32_MAX, context->carry_value = 0,
    context->carry_bit = 0, context->fsetcc_value = 0;
    if (go) {
        uint32_t fall = f->extra[in->c + 1];

        x64_vir_edge_emit(context, b, 0);
        x64_vir_goto_emit(context, b, fall);
        return;
    }
    if (no == 1 && res != vir::VirRegisterNone) {
        int from = x64_vir_asm_register(vir_asm_output_register(f, in, 0));
        int d = x64_vir_register_number(res);

        if (d != from)
            x64_mov(e, d, from);
    }
}
} // namespace codegen

} // extern "C++"
