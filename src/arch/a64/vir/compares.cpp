/* arm64 lowering of VIR: compares, their conditions and the branches that read them (cmp, ccmp, cbz, tbz, folds into a branch). */
module;

#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include "common/literal.h"

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

const uint8_t a64_vir_integer_condition_codes[10] = {
    A64ConditionEq, A64ConditionNe, A64ConditionLt, A64ConditionLe,
    A64ConditionGt, A64ConditionGe, A64ConditionLo, A64ConditionLs,
    A64ConditionHi, A64ConditionHs};

const int8_t a64_vir_float_condition_codes[8] = {
    A64ConditionEq, A64ConditionNe, A64ConditionMi, A64ConditionLs,
    A64ConditionGt, A64ConditionGe, A64ConditionVs, -1};

const uint8_t a64_vir_condition_swapped[10] = {
    0, 1, 4, 5, 2, 3, 8, 9, 6, 7}; /* icmp codes, operands swapped */

int a64_vir_integer_compare_lower(
    A64VirContext *context,
    const vir::Insn *
        in) /* the flags for an icmp; its code (swapped if the operands were) */
{
    CodegenContext *e = context->context;
    int x = a64_vir_compare_is_64_bit(context->function, *in), a = 0;

    if (context->operand_registers[0] == vir::VirRegisterNone &&
        a64_vir_value_is_integer_constant(context->function, in->a) &&
        context->operand_registers[1] != vir::VirRegisterNone) {
        a64_record_emit_immediate(
            e, A64OpSubsi, x, Zr,
            a64_vir_general_register(context->operand_registers[1]),
            a64_vir_constant_integer(&context->function->insns[in->a]));
        return a64_vir_condition_swapped[in->flags & 15];
    }
    a = a64_vir_operand_general_register(context, 0, RX16);
    if (context->operand_registers[1] == vir::VirRegisterNone &&
        a64_vir_value_is_integer_constant(context->function, in->b)) {
        int64_t k = a64_vir_constant_integer(&context->function->insns[in->b]);

        a64_record_emit_immediate(e, A64OpSubsi, x, Zr, a, k);
    } else {
        a64_record_emit_three_registers(
            e, A64OpSubs, x, Zr, a,
            a64_vir_operand_general_register(context, 1, RX17));
    }
    return in->flags & 15;
}

void a64_vir_float_compare_lower(A64VirContext *context, const vir::Insn *in)
{
    int d = context->function->insns[in->a].type == vir::Type::F64;
    /* fcmpe: "invalid" for a quiet NaN too */
    uint32_t signals = 0;
    if (in->flags & vir::VirInsnFlagSignals)
        signals = 0x10;

    a64_record_emit_word(
        context->context,
        0x1e202000u | signals | static_cast<unsigned>(d) << 22 |
            static_cast<unsigned>(a64_vir_operand_float_register(context, 1))
                << 16 |
            static_cast<unsigned>(a64_vir_operand_float_register(context, 0))
                << 5);
}

/*
 * Compares joined into one condition: icmp, then (icmp, and/or of the value so far and
 * that compare) once or more, then the brif or the selects reading the last and/or; every other
 * value read once, nothing in between (the builder's virbuild_conditions_merge lays `a && b` out so).
 * One cmp, then a ccmp per further compare: no register holds a truth value.
 */
bool a64_vir_compare_chain_lower(A64VirContext *context, uint32_t b, uint32_t i)
{
    const vir::Function *f = context->function;
    uint32_t end = f->blocks[b].first + f->blocks[b].insn_count, v = i,
             j = i + 1;

    for (;;) {
        const vir::Insn *c = nullptr, *k = nullptr;

        if (j + 2 >= end || context->uses[v] != 1 ||
            context->allocation->slot[v] != vir::BLOCK_NONE ||
            context->uses[j] != 1 ||
            context->allocation->slot[j] != vir::BLOCK_NONE)
            return false;
        c = &f->insns[j], k = &f->insns[j + 1];
        if (c->op != vir::Op::Icmp ||
            (k->op != vir::Op::And && k->op != vir::Op::Or) ||
            k->type != vir::Type::I32 ||
            !((k->a == v && k->b == j) || (k->a == j && k->b == v)))
            return false;
        v = j + 1, j += 2;
        if (f->insns[j].op == vir::Op::Icmp)
            continue;
        if ((f->insns[j].op != vir::Op::Brif &&
             f->insns[j].op != vir::Op::Select) ||
            f->insns[j].a != v)
            return false;
        uint32_t last = 0;
        if (!a64_vir_flag_readers(context, b, v, &last))
            return false;
        context->chain_low = i, context->chain_high = v;
        return true;
    }
}

/* a further compare of a chain: flags = its compare when the condition so far allows it (and: holds,
 * or: fails), else flags that make the joined condition false (and) or true (or) */
void a64_vir_compare_chained_lower(A64VirContext *context, const vir::Insn *in,
                                   bool isor)
{
    static std::array<const uint8_t, 16> sat = {
        4, 0, 2, 0, 8, 0, 1, 0,
        2, 0, 0, 8, 0, 4, 0, 0}; /* nzcv satisfying a condition */
    CodegenContext *e = context->context;
    int x = a64_vir_compare_is_64_bit(context->function, *in),
        code = in->flags & 15, condition = 0, rn = 0, rm = -1;
    int64_t k = 0;
    bool imm = false;
    uint32_t w = 0;

    if (context->operand_registers[0] == vir::VirRegisterNone &&
        a64_vir_value_is_integer_constant(context->function, in->a) &&
        context->operand_registers[1] !=
            vir::
                VirRegisterNone) { /* (as a64_vir_integer_compare_lower: operands swapped) */
        rn = a64_vir_general_register(context->operand_registers[1]),
        k = a64_vir_constant_integer(&context->function->insns[in->a]),
        imm = true;
        code = a64_vir_condition_swapped[code];
    } else {
        rn = a64_vir_operand_general_register(context, 0, RX16);
        if (context->operand_registers[1] == vir::VirRegisterNone &&
            a64_vir_value_is_integer_constant(context->function, in->b))
            k = a64_vir_constant_integer(&context->function->insns[in->b]),
            imm = true;
        else
            rm = a64_vir_operand_general_register(context, 1, RX17);
    }
    if (imm && (k < -31 || k > 31)) {
        if (rn == RX17) {
            rm = RX16;
        } else {
            rm = RX17;
        }
        a64_record_emit_move_immediate(e, 1, rm, k);
        imm = false;
    }
    condition = a64_vir_integer_condition_codes[code];
    unsigned int selected = 0;
    if (isor) {
        selected = static_cast<unsigned int>(context->chain_condition ^ 1);
    } else {
        selected = static_cast<unsigned int>(context->chain_condition);
    }
    int selected_2 = 0;
    if (isor) {
        selected_2 = condition;
    } else {
        selected_2 = condition ^ 1;
    }
    w = (imm && k < 0 ? 0x3a400000u : 0x7a400000u) |
        static_cast<unsigned>(x) << 31 | selected << 12 |
        static_cast<unsigned>(rn & 31) << 5 |
        sat[static_cast<size_t>(selected_2)];
    if (imm)
        w |= 0x800u | static_cast<unsigned>(k < 0 ? -k : k) << 16;
    else
        w |= static_cast<unsigned>(rm & 31) << 16;
    a64_record_emit_word(e, w);
    context->chain_condition = condition;
}

/* the lowering of in leaves the flags alone, whatever its operands are */
static bool a64_vir_keeps_flags(const vir::Insn &in)
{
    if (vir::type_is_vector(in.type))
        return false;
    switch (in.op) {
    case vir::Op::
        Add: /* (adds and subs are for a compare or a carry behind them, which end the search) */
    case vir::Op::Sub:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
    case vir::Op::Mul:
    case vir::Op::Ptradd:
    case vir::Op::Ext:
    case vir::Op::Trunc:
    case vir::Op::I2p:
    case vir::Op::P2i:
    case vir::Op::Load:
    case vir::Op::Store:
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fma:
        return true;
    default:
        return false;
    }
}

/* how many instructions behind the compare i in block b read its flags: selects, csel each, and a brif, with
 * nothing between that changes them; 0: another reader needs the value.  *last: the last of them */
uint32_t a64_vir_flag_readers(const A64VirContext *context, uint32_t b,
                              uint32_t i, uint32_t *last)
{
    const vir::Function *f = context->function;
    const uint32_t end = f->blocks[b].first + f->blocks[b].insn_count;
    uint32_t count = 0;

    if (context->allocation->slot[i] != vir::BLOCK_NONE)
        return 0;
    for (uint32_t j = i + 1; j < end && count < context->uses[i]; j++) {
        const vir::Insn &in = f->insns[j];
        if (in.a == i && (in.op == vir::Op::Brif ||
                          (in.op == vir::Op::Select && in.b != i && in.c != i &&
                           (j == i + 1 || !vir::type_is_vector(in.type))))) {
            count++;
            *last = j;
        } else if (!a64_vir_keeps_flags(in)) {
            break;
        }
    }
    if (count != context->uses[i])
        return 0;
    return count;
}

/* the flags of a condition value (operand 0): the fused compare's, else `cmp w, #0` and NE */
int a64_vir_condition_flags_get(A64VirContext *context, const vir::Insn *in)
{
    if (context->flag_condition >= 0 && context->flag_value == in->a) {
        int c = context->flag_condition;

        if (!--context->flag_uses)
            context->flag_condition = -1;
        return c;
    }
    a64_record_emit_immediate(
        context->context, A64OpSubsi,
        a64_vir_value_is_64_bit(context->function, in->a), Zr,
        a64_vir_operand_general_register(context, 0, RX16),
        0); /* (a condition of either width) */
    return A64ConditionNe;
}

A64VirCondition a64_vir_branch_condition_get(A64VirContext *context,
                                             const vir::Insn *in)
{
    if (context->flag_condition >= 0 && context->flag_value == in->a) {
        A64VirCondition c = {.code = context->flag_condition,
                             .register_number = context->zero_test_register,
                             .is_64_bit = context->zero_test_is_64_bit,
                             .bit = context->test_bit};

        context->flag_condition = -1, context->zero_test_register = -1,
        context->test_bit = -1;
        return c;
    }
    return VCC_LITERAL(A64VirCondition, A64ConditionNe,
                       a64_vir_operand_general_register(context, 0, RX16),
                       a64_vir_value_is_64_bit(context->function, in->a), -1);
}

void a64_vir_branch_conditional_emit(CodegenContext *e, A64VirCondition c,
                                     bool inv, uint32_t l)
{
    int cc = 0;
    if (inv) {
        cc = c.code ^ 1;
    } else {
        cc = c.code;
    }

    if (c.register_number >= 0 && c.bit >= 0)
        a64_branch_test_bit_emit(e, cc == A64ConditionNe, c.register_number,
                                 c.bit, l);
    else if (c.register_number >= 0)
        a64_branch_compare_zero_emit(e, cc == A64ConditionNe, c.is_64_bit,
                                     c.register_number, l);
    else
        a64_branch_condition_emit(e, cc, l);
}

/* register r (VIR's) is still there at instruction upto: no edit after the current
 * instruction and up to upto writes it (x16, the edits' scratch: no edit at all) */
bool a64_vir_register_is_kept(const A64VirContext *context, uint8_t r,
                              uint32_t upto)
{
    for (uint32_t x = context->edit_next;
         x < context->edit_end && context->allocation->edit[x].pos <= upto; x++)
        if (context->allocation->edit[x].dst == r ||
            a64_vir_general_register(r) == RX16)
            return false;
    return true;
}

/* instruction j of block b is used once, by j + 1, and not spilled */
static bool a64_vir_value_is_used_by_next(const A64VirContext *context,
                                          uint32_t b, uint32_t j)
{
    return context->uses[j] == 1 &&
           context->allocation->slot[j] == vir::BLOCK_NONE &&
           j + 1 < context->function->blocks[b].first +
                       context->function->blocks[b].insn_count &&
           context->function->insns[j + 1].a == j;
}

/*
 * A test of bits feeding the branch: [lshr/ashr by a constant,] and with a constant[,
 * trunc][, icmp.eq/ne 0], brif, each used once by the next: tbz/tbnz on the first
 * operand's register for one bit, else tst and b.ne/b.eq (as LLVM).  Lowered at the
 * chain's first instruction i; the others up to the brif leave nothing.
 */
bool a64_vir_test_branch_fold(A64VirContext *context, uint32_t b, uint32_t i)
{
    const vir::Function *f = context->function;
    const vir::Insn *in = &f->insns[i];
    uint32_t j = i;
    int x = in->type != vir::Type::I32, cc = A64ConditionNe, k = 0;
    uint64_t wm = x ? ~0ull : 0xffffffffull, m = 0, tm = ~0ull;

    if (context->operand_registers[0] == vir::VirRegisterNone ||
        !a64_vir_value_is_used_by_next(context, b, i))
        return false;
    if (in->op == vir::Op::Lshr ||
        in->op ==
            vir::Op::Ashr) { /* (a constant in a register too: the immediate) */
        if (!a64_vir_value_is_integer_constant(f, in->b) ||
            (k = static_cast<int>(
                 a64_vir_constant_integer(&f->insns[in->b]))) <= 0 ||
            k >= (x ? 64 : 32))
            return false;
        if (!a64_vir_value_is_used_by_next(context, b, ++j))
            return false;
    }
    if (f->insns[j].op != vir::Op::And ||
        !a64_vir_value_is_integer_constant(f, f->insns[j].b) ||
        (f->insns[j].type != vir::Type::I32) != (x != 0))
        return false;
    m = a64_vir_constant_logical_immediate(&f->insns[f->insns[j].b]) & wm;
    j++;
    if (f->insns[j].op == vir::Op::Trunc &&
        f->insns[j].type == vir::Type::I32 &&
        a64_vir_value_is_used_by_next(context, b, j))
        tm = 0xffffffffull, j++;
    if (f->insns[j].op == vir::Op::Icmp && (f->insns[j].flags & 15) <= 1 &&
        a64_vir_value_is_integer_constant(f, f->insns[j].b) &&
        !a64_vir_constant_integer(&f->insns[f->insns[j].b]) &&
        a64_vir_value_is_used_by_next(context, b, j)) {
        if (f->insns[j].flags & vir::VirInsnFlagLowHalf)
            tm = 0xffffffffull;
        cc = f->insns[j].flags & 15 ? A64ConditionNe : A64ConditionEq, j++;
    }
    if (f->insns[j].op != vir::Op::Brif || f->insns[j].a != j - 1)
        return false;
    m &= tm;
    if (in->op == vir::Op::Ashr && k && (m >> ((x ? 64 : 32) - k)))
        return false; /* (it would test copies of the sign) */
    m = (m << k) & wm;
    if (!m || !a64_logical_immediate_is_encodable(m, x))
        return false;
    context->flag_condition = cc;
    context->flag_value = j - 1;
    context->flag_uses = 1;
    context->zero_test_register = -1, context->test_bit = -1;
    context->folded_low = i, context->folded_high = j;
    if (std::has_single_bit(m) &&
        a64_vir_register_is_kept(context, context->operand_registers[0], j)) {
        context->zero_test_register =
            a64_vir_general_register(context->operand_registers[0]);
        context->test_bit = std::countr_zero(m);
        return true;
    }
    a64_record_emit_immediate(
        context->context, A64OpAndsi, x, Zr,
        a64_vir_general_register(context->operand_registers[0]),
        static_cast<int64_t>(m));
    return true;
}
} // namespace codegen

} // extern "C++"
