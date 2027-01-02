/* arm64 lowering of VIR: folding an address or an index chain into the instruction that uses it. */
module;

#include <stdint.h>
#include "common/literal.h"

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

/* ptradd i (operands collected) with a constant offset, used once, by the next
 * instruction as its address: that adds the offset (its base's register is still
 * there unless an edit before it writes it).  Or an add, whose sum an i2p makes the
 * address: nothing reads provenance here, and the i2p itself has no code and no use
 * (function.cpp: its users read its operand). */
bool a64_vir_pointer_fold(A64VirContext *context, uint32_t b, uint32_t i)
{
    const vir::Function *f = context->function;
    const uint32_t end = f->blocks[b].first + f->blocks[b].insn_count;
    uint32_t access = i + 1, reads = 1;
    if (access < end && f->insns[access].op == vir::Op::I2p &&
        f->insns[access].a == i && !context->uses[access])
        access++, reads++; /* (it is still counted as a read of the sum) */
    const vir::Insn *in = &f->insns[i], *nx = &f->insns[access];
    uint8_t base = context->operand_registers[0];
    int64_t k = 0;

    if (context->operand_registers[1] != vir::VirRegisterNone ||
        !a64_vir_value_is_integer_constant(f, in->b) ||
        base == vir::VirRegisterNone || context->uses[i] != reads ||
        context->allocation->slot[i] != vir::BLOCK_NONE ||
        in->type == vir::Type::I32 || access >= end || nx->a != i ||
        (nx->op != vir::Op::Load &&
         !(nx->op == vir::Op::Store && nx->b != i)) ||
        a64_vir_access_is_vector(f, nx))
        return false;
    k = a64_vir_constant_bits(&f->insns[in->b]);
    /* what the access encodes: 12 bits of its own size, or 9 signed bits of bytes (with any other the constant would
       take a register, and an instruction more than the add) */
    const uint32_t scale = vir::insn_width_log2(nx->flags);
    const bool is_scaled =
        k >= 0 && !(k & ((int64_t{1} << scale) - 1)) && k >> scale <= 4095;
    if (!is_scaled && (k < -256 || k > 255))
        return false;
    for (uint32_t x = context->edit_next;
         x < context->edit_end && context->allocation->edit[x].pos <= access;
         x++)
        if (context->allocation->edit[x].pos > i &&
            context->allocation->edit[x].dst == base)
            return false;
    context->pointer_value = i;
    context->pointer_base = a64_vir_general_register(base);
    context->pointer_offset = k;
    return true;
}

static constexpr int A64VirChainMem = 1, A64VirChainExt = 2, A64VirChainLsl = 3,
                     A64VirChainMaddl = 4;

/* the index operand (b) of c, a ptradd, add or sub of 64 bits, built by the instructions right
 * before c, each used once by the next, that c folds:
 *   A64_VIR_CHAIN_MEM   c a ptradd used once by the next instruction, a load or store through it:
 *            [base, index], the index extended (ext.4s/4u) and scaled by the access size (mul or
 *            shl);
 *   A64_VIR_CHAIN_EXT   a + (ext.4s/4u x << 0-4): add/sub (extended register);
 *   A64_VIR_CHAIN_LSL   a + (x << k): add/sub (shifted register);
 *   A64_VIR_CHAIN_MADDL a + ext.4s/4u x * K (a ptradd or add): smaddl/umaddl with K in a register.
 * The skipped instructions write no register, so x and a are still where they were when no
 * allocator edit comes in between.  x->first: the chain's first instruction, x->xv: x. */
bool a64_vir_chain_info_get(const A64VirContext *context, uint32_t b,
                            uint32_t c, A64VirChain *x)
{
    const vir::Function *f = context->function;
    const vir::Block *k = &f->blocks[b];
    const vir::Insn *in = &f->insns[c], *m = &f->insns[c + 1];
    uint32_t j = in->b, lo = k->first + k->parameter_count,
             end = k->first + k->insn_count, w = 0;
    bool mem = false, sh = false;
    int kk = 0;

    if ((in->op != vir::Op::Ptradd && in->op != vir::Op::Add &&
         in->op != vir::Op::Sub) ||
        in->type == vir::Type::I32 || a64_vir_value_is_constant(f, j) ||
        (a64_vir_value_is_constant(f, in->a) && in->op != vir::Op::Ptradd))
        return false;
    /* (its flags are asked for, which smaddl does not set) */
    if (c + 1 < end && m->op == vir::Op::Carry)
        return false;
    mem = in->op == vir::Op::Ptradd && c + 1 < end && m->a == c &&
          a64_vir_value_is_folded(context, c) &&
          (m->op == vir::Op::Load || (m->op == vir::Op::Store && m->b != c)) &&
          !a64_vir_access_is_vector(f, m);
    if (mem)
        w = vir::insn_width_log2(m->flags);
    *x = VCC_LITERAL(A64VirChain, c, j, (uint8_t)(mem ? A64VirChainMem : 0), 3,
                     0, 0);
    if (j + 1 == c && j > lo && a64_vir_value_is_folded(context, j) &&
        !a64_vir_value_is_constant(f, f->insns[j].a) &&
        a64_vir_value_is_integer_constant(f, f->insns[j].b) &&
        (f->insns[j].op == vir::Op::Mul || f->insns[j].op == vir::Op::Shl)) {
        const vir::Insn *q = &f->insns[j], *e = &f->insns[q->a];
        int64_t k_value = a64_vir_constant_integer(&f->insns[q->b]);

        if (q->op == vir::Op::Shl) {
            kk = static_cast<int>(k_value);
        } else {
            kk = a64_vir_constant_log2(&f->insns[q->b]);
        }
        if (q->op == vir::Op::Shl && (k_value < 0 || k_value > 63))
            kk = -1;
        if (mem ? kk == static_cast<int>(w) && w : kk > 0) {
            x->first = j, x->xv = q->a, sh = true;
            j = q->a;
        } else if (!mem && q->op == vir::Op::Mul && in->op != vir::Op::Sub &&
                   q->a + 1 == j && q->a >= lo &&
                   a64_vir_value_is_folded(context, q->a) &&
                   e->op == vir::Op::Ext &&
                   vir::insn_width_log2(e->flags) == 2 &&
                   e->type == vir::Type::I64 &&
                   !a64_vir_value_is_constant(f, e->a) &&
                   ((e->flags & vir::VirInsnFlagMs)
                        ? k_value >= INT32_MIN && k_value <= INT32_MAX
                        : k_value >= 0 && k_value <= UINT32_MAX)) {
            *x = VCC_LITERAL(A64VirChain, q->a, e->a, A64VirChainMaddl,
                             (uint8_t)((e->flags & vir::VirInsnFlagMs) ? 6 : 2),
                             0, k_value);
            return true;
        }
    }
    /* The shared no-overflow rule also admits shift.i32 -> sext.i64.
	 * Preserve the allocator's lifetimes and fold into the native SXTW form. */
    unsigned signed_scale = 0;
    if (j + 1 == c && j > lo && a64_vir_value_is_folded(context, j) &&
        a64_vir_value_is_folded(context, j - 1) &&
        vir::sign_extend_shift_match(f, j - 1, &signed_scale) &&
        signed_scale <= 4 && !a64_vir_value_is_constant(f, f->insns[j - 1].a)) {
        bool scaled_mem = mem && signed_scale == w;
        *x = VCC_LITERAL(
            A64VirChain, j - 1, f->insns[j - 1].a,
            (uint8_t)(scaled_mem ? A64VirChainMem : A64VirChainExt), 6,
            (uint8_t)(scaled_mem ? (signed_scale != 0) : signed_scale), 0);
        return true;
    }
    if (j + 1 == x->first && j >= lo && a64_vir_value_is_folded(context, j) &&
        f->insns[j].op == vir::Op::Ext &&
        vir::insn_width_log2(f->insns[j].flags) == 2 &&
        f->insns[j].type == vir::Type::I64 &&
        !a64_vir_value_is_constant(f, f->insns[j].a) && (mem || kk <= 4)) {
        x->first = j, x->xv = f->insns[j].a,
        x->opt = f->insns[j].flags & vir::VirInsnFlagMs ? 6 : 2;
    }
    if (mem) {
        x->sh = sh;
    } else {
        x->sh = static_cast<uint8_t>(sh ? kk : 0);
    }
    if (!mem) {
        if (x->opt != 3) {
            x->kind = A64VirChainExt;
        } else if (sh) {
            x->kind = A64VirChainLsl;
        } else {
            x->kind = 0;
        }
    }
    return x->kind != 0;
}

/* the chain's consumer c: its folded form (A64_VIR_CHAIN_MEM: the next load or store's address) */
static void a64_vir_chain_consumer_act(A64VirContext *context, uint32_t c,
                                       uint8_t res)
{
    CodegenContext *e = context->context;
    vir::Op op = context->function->insns[c].op;
    const A64VirChain *x = &context->xx;
    int a = a64_vir_operand_general_register(context, 0, RX16),
        rd = res == vir::VirRegisterNone ? RX16 : a64_vir_general_register(res),
        t = 0; /* (a base in x16: a64_vir_store_lower takes x17) */

    context->chain_consumer = vir::BLOCK_NONE;
    switch (x->kind) {
    case A64VirChainMem:
        context->index_value = c, context->index_base = a,
        context->index_extension = x->opt, context->index_shift = x->sh;
        return;
    case A64VirChainExt: {
        int selected = 0;
        if (op == vir::Op::Sub) {
            selected = A64OpSub;
        } else {
            selected = A64OpAdd;
        }
        A64Record *n = a64_record_emit(
            e, selected); /* (extended register: cond 8 + option) */

        n->size = 1, n->rd = static_cast<uint8_t>(rd),
        n->rn = static_cast<uint8_t>(a),
        n->rm = static_cast<uint8_t>(context->index_register),
        n->condition = static_cast<uint8_t>(8 + x->opt), n->shift = x->sh;
        return;
    }
    case A64VirChainLsl: {
        int selected_2 = 0;
        if (op == vir::Op::Sub) {
            selected_2 = A64OpSub;
        } else {
            selected_2 = A64OpAdd;
        }
        a64_record_emit_three_registers_shifted(
            e, selected_2, 1, rd, a, context->index_register, 0, x->sh);
    }
        return;
    default: /* A64_VIR_CHAIN_MADDL */
    {
        if (context->index_register == RX17 || a == RX17) {
            t = RX16;
        } else {
            t = RX17;
        }
    }
        a64_record_emit_move_immediate(e, 1, t, x->k);
        int selected_3 = 0;
        if (x->opt == 6) {
            selected_3 = A64OpSmaddl;
        } else {
            selected_3 = A64OpUmaddl;
        }
        a64_record_emit_four_registers(e, selected_3, 1, rd,
                                       context->index_register, t, a);
        return;
    }
}

/* instruction i (lowered with its operands collected) is in a chain a64_vir_chain_info_get folds: true when it
 * is handled (nothing to emit, or the consumer's folded form).  Decided at the chain's first
 * instruction, where the index's register is known: between it and the consumer only remats and
 * reloads into other registers (a constant operand, the base), none before the load or store */
bool a64_vir_chain_fold(A64VirContext *context, uint32_t b, uint32_t i,
                        uint8_t res)
{
    const vir::Function *f = context->function;
    A64VirChain x;

    if (context->chain_consumer != vir::BLOCK_NONE &&
        i > context->chain_first && i <= context->chain_consumer) {
        if (i == context->chain_consumer)
            a64_vir_chain_consumer_act(context, i, res);
        return true;
    }
    for (uint32_t c = i;
         c <= i + 2 && c < f->blocks[b].first + f->blocks[b].insn_count; c++) {
        vir::Op op = f->insns[c].op;
        uint32_t end = 0;
        uint8_t r = 0;

        if (op != vir::Op::Ptradd && op != vir::Op::Add && op != vir::Op::Sub)
            continue;
        if (!a64_vir_chain_info_get(context, b, c, &x) || x.first != i)
            return false;
        int selected = 0;
        if (i == c) {
            selected = 1;
        } else {
            selected = 0;
        }
        r = context->operand_registers[selected];
        if (r == vir::VirRegisterNone || a64_vir_register_is_float(r) ||
            a64_vir_general_register(r) == RX16 ||
            a64_vir_general_register(r) == RX17)
            return false;
        end = c + (x.kind == A64VirChainMem);
        for (uint32_t q = context->edit_next;
             q < context->edit_end && context->allocation->edit[q].pos <= end;
             q++) { /* (those before are at i or earlier) */
            const vir::Edit *d = &context->allocation->edit[q];

            if (d->pos > i && !(d->pos <= c &&
                                (d->kind == vir::VirEditRematerialize ||
                                 d->kind == vir::VirEditReload) &&
                                d->dst != r))
                return false;
        }
        context->xx = x, context->chain_first = i, context->chain_consumer = c,
        context->index_register = a64_vir_general_register(r);
        if (i == c)
            a64_vir_chain_consumer_act(context, i, res);
        return true;
    }
    return false;
}
} // namespace codegen

} // extern "C++"
