/* arm64 lowering of VIR: one instruction. */
module;

#include <stddef.h>
#include <string_view>
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <utility>
#include "common/literal.h"

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

/* The instruction behind the add or sub i is the compare that asks for its carry or borrow
 * (the builder's carry placement puts it there): adds or subs, and the compare reads the flags.
 * Between the two the allocator's edits are moves, loads, stores and constants, none of which
 * writes the flags.  Register operands only: an immediate may be emitted as the other operation
 * with the negated constant, whose carry is another. */
static bool a64_vir_carry_follows(A64VirContext *context, uint32_t b,
                                  uint32_t i)
{
    const vir::Function *f = context->function;
    const vir::Insn *in = &f->insns[i], *k = nullptr;
    vir::Carry kind{};

    if (i + 1 < f->blocks[b].first + f->blocks[b].insn_count &&
        f->insns[i + 1].op == vir::Op::Carry)
        return true;
    if (!context->context->unit->options->optimize.carry_flags ||
        i + 1 >= f->blocks[b].first + f->blocks[b].insn_count ||
        context->operand_registers[1] == vir::VirRegisterNone ||
        (in->type != vir::Type::I32 && in->type != vir::Type::I64))
        return false;
    k = &f->insns[i + 1];
    if (k->op != vir::Op::Icmp ||
        (k->flags & vir::VirInsnFlagLowHalf && in->type != vir::Type::I32))
        return false;
    kind = vir::carry_compare_kind(in->op, i, in->a, in->b, k->flags & 15, k->a,
                                   k->b);
    if (kind == vir::Carry::None)
        return false;
    /* adds: C is the carry; subs: C is "no borrow" */
    if ((in->op == vir::Op::Add) == (kind == vir::Carry::Set))
        context->carry_condition = A64ConditionHs;
    else
        context->carry_condition = A64ConditionLo;
    context->carry_value = i + 1;
    return true;
}

/* the borrow of a difference (v is its carry): then the C flag is clear */
static bool a64_vir_carry_is_borrow(const vir::Function *f, uint32_t v)
{
    const vir::Op op = f->insns[f->insns[v].a].op;

    return op == vir::Op::Sub || op == vir::Op::Subb;
}

/* the addc or subb i reads the carry it takes from the flags: nothing behind that carry, in the
   same block, writes them.  (The allocator's edits never do.) */
static bool a64_vir_carry_reaches(const vir::Function *f, uint32_t b,
                                  uint32_t i)
{
    const uint32_t carry = f->insns[i].c;

    if (carry < f->blocks[b].first || carry >= i ||
        f->insns[carry].op != vir::Op::Carry ||
        a64_vir_carry_is_borrow(f, carry) != (f->insns[i].op == vir::Op::Subb))
        return false;
    for (uint32_t v = carry + 1; v < i; v++) {
        switch (f->insns[v].op) {
        case vir::Op::Add:
        case vir::Op::Sub:
            /* (adds where its carry is asked for, in either form) */
            if (f->insns[v + 1].op == vir::Op::Carry ||
                f->insns[v + 1].op == vir::Op::Icmp)
                return false;
            break;
        case vir::Op::Load:
        case vir::Op::Store:
        case vir::Op::Ptradd:
        case vir::Op::Ext:
        case vir::Op::Trunc:
        case vir::Op::Mul:
        case vir::Op::Umulhi:
            break;
        default:
            return false;
        }
    }
    return true;
}

/* the i32 v is made by an instruction on w registers, which clears the register's upper half; not one of the
   copies, which keep what a wider value has there */
static bool a64_vir_clears_upper_half(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];

    /* (a constant is loaded whole, with the copies of its sign) */
    if (in.type != vir::Type::I32 || a64_vir_insn_is_constant(f, in))
        return false;
    switch (in.op) {
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
    case vir::Op::Neg:
    case vir::Op::Not:
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Load:
    case vir::Op::Icmp:
    case vir::Op::Fcmp:
        return true;
    default:
        return false;
    }
}

/* addc and subb: adc and sbc, adcs and sbcs where their own carry is asked for.  A carry that the
   flags do not hold is put there first: cmp c, #1, and for a borrow cmp xzr, c */
static void a64_vir_add_with_carry_lower(A64VirContext *context, uint32_t b,
                                         uint32_t i, int is_64_bit, int rd)
{
    const vir::Function *f = context->function;
    const vir::Insn &in = f->insns[i];
    CodegenContext *e = context->context;
    const bool is_borrow = in.op == vir::Op::Subb;

    if (!a64_vir_carry_reaches(f, b, i)) {
        const int bit = a64_vir_operand_general_register(context, 2, RX16);
        if (is_borrow)
            a64_record_emit_three_registers(e, A64OpSubs, 0, Zr, Zr, bit);
        else
            a64_record_emit_immediate(e, A64OpSubsi, 0, Zr, bit, 1);
    }
    const int x = a64_vir_operand_general_register(context, 0, RX16);
    int y = Zr;
    if (!a64_vir_value_is_integer_constant(f, in.b) ||
        a64_vir_constant_integer(&f->insns[in.b]))
        y = a64_vir_operand_general_register(context, 1, RX17);
    int operation = A64OpAdc;
    if (a64_vir_carry_follows(context, b, i)) {
        operation = A64OpAdcs;
        if (is_borrow)
            operation = A64OpSbcs;
    } else if (is_borrow) {
        operation = A64OpSbc;
    }
    a64_record_emit_three_registers(e, operation, is_64_bit, rd, x, y);
}

/* the carry i, which the flags of the instruction in front of it hold: nothing where its one
   reader takes it from there, else cset */
static void a64_vir_carry_lower(A64VirContext *context, uint32_t b, uint32_t i,
                                int rd)
{
    const vir::Function *f = context->function;
    const uint32_t end = f->blocks[b].first + f->blocks[b].insn_count;
    int condition = A64ConditionHs;

    if (a64_vir_carry_is_borrow(f, i))
        condition = A64ConditionLo;
    if (context->uses[i] == 1 &&
        context->allocation->slot[i] == vir::BLOCK_NONE) {
        const vir::Insn &next = f->insns[i + 1];
        if ((next.op == vir::Op::Brif || next.op == vir::Op::Select) &&
            next.a == i) {
            context->flag_condition = condition;
            context->flag_value = i;
            context->flag_uses = 1;
            context->zero_test_register = -1;
            context->test_bit = -1;
            virbuild_value_unwritten(&context->drv, i);
            return;
        }
        for (uint32_t v = i + 1; v < end; v++) {
            if ((f->insns[v].op != vir::Op::Addc &&
                 f->insns[v].op != vir::Op::Subb) ||
                f->insns[v].c != i)
                continue;
            if (!a64_vir_carry_reaches(f, b, v))
                break;
            virbuild_value_unwritten(&context->drv, i);
            return;
        }
    }
    a64_record_emit_condition_set(context->context, rd, condition);
}

/* the flags for the icmp i and the condition under which it holds: those of the add or sub in
   front of it when it asks for the carry, else a compare */
static int a64_vir_integer_compare_flags(A64VirContext *context,
                                         const vir::Insn *in, uint32_t i)
{
    if (context->carry_value == i) {
        context->carry_value = vir::BLOCK_NONE;
        return context->carry_condition;
    }
    return a64_vir_integer_condition_codes[a64_vir_integer_compare_lower(
        context, in)];
}

/* axchg, axadd: the old value to res.  An operand outside a register is made in x14 (the
   address) or x15 (the value), which the allocator keeps free of operands (edge-clobbered); the
   loop builds the old value in x17, axadd's sum in x16 and the store's status in x13 */
static void a64_vir_exchange_lower(A64VirContext *context, const vir::Insn *in,
                                   uint8_t res)
{
    CodegenContext *e = context->context;
    auto sz = static_cast<unsigned>(vir::insn_width_log2(in->flags));
    int p = a64_vir_operand_general_register(context, 0, 14),
        v = a64_vir_operand_general_register(context, 1, 15), rd = 0;
    bool add = in->op == vir::Op::Axadd;

    if (res == vir::VirRegisterNone) {
        rd = Zr;
    } else {
        rd = a64_vir_general_register(res);
    }
    if (e->compile_context->o->lse) {
        unsigned base = 0;
        if (add) {
            base = 0x38e00000u; /* ldaddal */
        } else {
            base = 0x38e08000u; /* swpal */
        }
        a64_record_emit_word(
            e, sz << 30 | base | static_cast<unsigned>(v) << 16 |
                   static_cast<unsigned>(p) << 5 | static_cast<unsigned>(rd));
        return;
    }
    uint32_t top = a64_label_new(e);
    int stored = v;

    deflabel_loop(e, top, true);
    a64_record_emit_word(e, sz << 30 | 0x085ffc00u |
                                static_cast<unsigned>(p) << 5 |
                                static_cast<unsigned>(RX17)); /* ldaxr */
    if (add) {
        a64_record_emit_three_registers(e, A64OpAdd, sz == 3, RX16, RX17, v);
        stored = RX16;
    }
    a64_record_emit_word(e, sz << 30 | 0x0800fc00u | 13u << 16 |
                                static_cast<unsigned>(p) << 5 |
                                static_cast<unsigned>(stored)); /* stlxr w13 */
    a64_branch_compare_zero_emit(e, true, 0, 13, top);
    if (rd != Zr)
        a64_record_emit_move(e, 1, rd, RX17);
}

/* acas: the old value to res.  Operands outside a register are made in x13-x15 (edge-clobbered:
   no operand is there), the old value in x16 (casal) or x17 (the loop, status in x16) */
static void a64_vir_compare_and_swap_lower(A64VirContext *context,
                                           const vir::Insn *in, uint8_t res)
{
    CodegenContext *e = context->context;
    auto sz = static_cast<unsigned>(vir::insn_width_log2(in->flags));
    std::array<int, 3> r;
    static std::array<const int, 3> scratch = {14, 15, 13};

    for (uint32_t k = 0; k < 3; k++)
        r[k] = a64_vir_operand_general_register(context, k, scratch[k]);
    if (e->compile_context->o->lse) {
        /* casal x16, new, [p]: x16 the expected value in, the old one out */
        a64_record_emit_move(e, 1, RX16, r[1]);
        a64_record_emit_word(e, sz << 30 | 0x08e0fc00u |
                                    static_cast<unsigned>(RX16) << 16 |
                                    static_cast<unsigned>(r[0]) << 5 |
                                    static_cast<unsigned>(r[2]));
        if (res != vir::VirRegisterNone)
            a64_record_emit_move(e, 1, a64_vir_general_register(res), RX16);
        return;
    }
    uint32_t top = a64_label_new(e), fail = a64_label_new(e);
    unsigned compare = 0;
    if (sz < 2) { /* subs wzr, wt, wexpected, uxtb/uxth */
        compare = 0x6b200000u | (sz << 13);
    } else if (sz == 3) {
        compare = 0xeb000000u;
    } else {
        compare = 0x6b000000u;
    }

    deflabel_loop(e, top, true);
    a64_record_emit_word(e, sz << 30 | 0x085ffc00u |
                                static_cast<unsigned>(r[0]) << 5 |
                                static_cast<unsigned>(RX17)); /* ldaxr */
    a64_record_emit_word(e, compare | static_cast<unsigned>(r[1]) << 16 |
                                static_cast<unsigned>(RX17) << 5 | 31u);
    a64_branch_condition_emit(e, A64ConditionNe, fail);
    a64_record_emit_word(e, sz << 30 | 0x0800fc00u |
                                static_cast<unsigned>(RX16) << 16 |
                                static_cast<unsigned>(r[0]) << 5 |
                                static_cast<unsigned>(r[2])); /* stlxr w16 */
    a64_branch_compare_zero_emit(e, true, 0, RX16, top);
    a64_label_define_forced(e, fail);
    a64_record_emit_word(e, 0xd503305fu); /* clrex */
    if (res != vir::VirRegisterNone)
        a64_record_emit_move(e, 1, a64_vir_general_register(res), RX17);
}

/* the computed gotos' dispatch: br to the address.  What &&label and data initializers name is
   where each edge leads (virbuild_labels_place): the edges with moves need their blocks, behind this one */
static void a64_vir_indirect_branch_lower(A64VirContext *context, uint32_t b,
                                          const vir::Insn *in)
{
    CodegenContext *e = context->context;
    const vir::Function *f = context->function;

    a64_record_emit(e, A64OpBr)->rn = static_cast<uint8_t>(
        a64_vir_operand_general_register(context, 0, RX16));
    e->is_reachable = false;
    if (context->dup) /* (the names are the block's own, not a copy's) */
        return;
    for (uint32_t k = 0; k < f->extra[in->c]; k++)
        if (!a64_vir_edge_is_plain(context, b, k))
            a64_vir_successor_label(context, b, k, f->extra[in->c + 1 + k]);
}

void a64_vir_insn_lower(A64VirContext *context, uint32_t b, uint32_t i,
                        uint8_t res)
{
    CodegenContext *e = context->context;
    vir::Function *f = context->function;
    const vir::Insn *in = &f->insns[i];
    int x = in->type == vir::Type::I64 || in->type == vir::Type::Ptr;
    int rd = 0;
    if (res == vir::VirRegisterNone || a64_vir_register_is_float(res)) {
        rd = RX16;
    } else {
        rd = a64_vir_general_register(res);
    }
    int vd = 0;
    if (res == vir::VirRegisterNone || !a64_vir_register_is_float(res)) {
        vd = 31;
    } else {
        vd = a64_vir_vector_register(res);
    }
    int d = in->type == vir::Type::F64;

    if (i > context->folded_low && i < context->folded_high)
        return; /* (a64_vir_test_branch_fold: in the branch's test) */
    if (a64_vir_vector_lower(context, in, res))
        return;
    switch (in->op) {
    case vir::Op::Param:
        a64_vir_parameter_lower(context, in, res);
        return;
    case vir::Op::Ptradd:
    case vir::Op::Add:
        if (a64_vir_pointer_fold(context, b, i))
            return;
        [[fallthrough]];
    case vir::Op::Sub:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor: {
        if (context->chain_high && i > context->chain_low &&
            i <=
                context->chain_high) { /* a chain's and/or: the flags hold it */
            if (i == context->chain_high) {
                context->flag_condition = context->chain_condition,
                context->flag_value = i, context->flag_uses = context->uses[i];
                context->zero_test_register = -1, context->test_bit = -1;
                context->chain_high = 0;
            }
            return;
        }
        if ((in->op == vir::Op::Ptradd || in->op == vir::Op::Add ||
             in->op == vir::Op::Sub) &&
            a64_vir_chain_fold(context, b, i, res))
            return;
        if (in->op == vir::Op::And && a64_vir_test_branch_fold(context, b, i))
            return;
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
        static constexpr auto rr =
            common::indexed_table<uint8_t,
                                  (std::to_underlying(vir::Op::Ptradd)) + 1>(
                {{std::to_underlying(vir::Op::Add), A64OpAdd},
                 {std::to_underlying(vir::Op::Sub), A64OpSub},
                 {std::to_underlying(vir::Op::And), A64OpAnd},
                 {std::to_underlying(vir::Op::Or), A64OpOrr},
                 {std::to_underlying(vir::Op::Xor), A64OpEor},
                 {std::to_underlying(vir::Op::Ptradd), A64OpAdd}});
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
        static constexpr auto ri =
            common::indexed_table<uint8_t,
                                  (std::to_underlying(vir::Op::Ptradd)) + 1>(
                {{std::to_underlying(vir::Op::Add), A64OpAddi},
                 {std::to_underlying(vir::Op::Sub), A64OpSubi},
                 {std::to_underlying(vir::Op::And), A64OpAndi},
                 {std::to_underlying(vir::Op::Or), A64OpOrri},
                 {std::to_underlying(vir::Op::Xor), A64OpEori},
                 {std::to_underlying(vir::Op::Ptradd), A64OpAddi}});
        if (a64_vir_insn_is_constant(f, *in) &&
            context->operand_registers[0] == vir::VirRegisterNone &&
            res != vir::VirRegisterNone) {
            a64_vir_register_load(context, res, in->a, RX16);
            return;
        }
        int a = a64_vir_operand_general_register(context, 0, RX16);

        if (context->operand_registers[1] == vir::VirRegisterNone &&
            a64_vir_is_complement(f, *in))
            a64_record_emit_three_registers(e, A64OpOrn, x, rd, Zr, a);
        else if (context->operand_registers[1] == vir::VirRegisterNone &&
                 a64_vir_value_is_integer_constant(f, in->b))
            a64_record_emit_immediate(
                e, ri[std::to_underlying(in->op)], x, rd, a,
                in->op == vir::Op::And || in->op == vir::Op::Or ||
                        in->op == vir::Op::Xor
                    ? static_cast<int64_t>(
                          a64_vir_constant_logical_immediate(&f->insns[in->b]))
                    : a64_vir_constant_integer(&f->insns[in->b]));
        else {
            int operation = rr[std::to_underlying(in->op)];

            if ((in->op == vir::Op::Add || in->op == vir::Op::Sub) &&
                a64_vir_carry_follows(context, b, i)) {
                operation = A64OpAdds;
                if (in->op == vir::Op::Sub)
                    operation = A64OpSubs;
            }
            a64_record_emit_three_registers(
                e, operation, x, rd, a,
                a64_vir_operand_general_register(context, 1, RX17));
        }
        return;
    }
    case vir::Op::Addc:
    case vir::Op::Subb:
        a64_vir_add_with_carry_lower(context, b, i, x, rd);
        return;
    case vir::Op::Carry:
        a64_vir_carry_lower(context, b, i, rd);
        return;
    case vir::Op::Psub:
        a64_record_emit_three_registers(
            e, A64OpSub, 1, rd,
            a64_vir_operand_general_register(context, 0, RX16),
            a64_vir_operand_general_register(context, 1, RX17));
        return;
    case vir::Op::Mul:
        if (a64_vir_chain_fold(context, b, i, res))
            return;
        if (context->operand_registers[1] == vir::VirRegisterNone &&
            a64_vir_value_is_integer_constant(f, in->b) &&
            a64_vir_constant_log2(&f->insns[in->b]) >= 0) {
            int w = x ? 64 : 32, k = a64_vir_constant_log2(&f->insns[in->b]);

            a64_record_emit_bitfield(
                e, A64OpUbfm, x, rd,
                a64_vir_operand_general_register(context, 0, RX16),
                (w - k) & (w - 1), w - 1 - k);
            return;
        }
        a64_record_emit_four_registers(
            e, A64OpMadd, x, rd,
            a64_vir_operand_general_register(context, 0, RX16),
            a64_vir_operand_general_register(context, 1, RX17), Zr);
        return;
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
        a64_record_emit_three_registers(
            e, in->op == vir::Op::Sdiv ? A64OpSdiv : A64OpUdiv, x, rd,
            a64_vir_operand_general_register(context, 0, RX16),
            a64_vir_operand_general_register(context, 1, RX17));
        return;
    case vir::Op::Srem:
    case vir::Op::Urem: {
        int a = a64_vir_operand_general_register(context, 0, RX16),
            c = a64_vir_operand_general_register(context, 1, RX17);

        if (a == RX16 || c == RX16)
            a64_vir_fail(context,
                         virbuild_failure(VirbuildFailureConstantRemainder));
        int selected = 0;
        if (in->op == vir::Op::Srem) {
            selected = A64OpSdiv;
        } else {
            selected = A64OpUdiv;
        }
        a64_record_emit_three_registers(e, selected, x, RX16, a, c);
        a64_record_emit_four_registers(e, A64OpMsub, x, rd, RX16, c, a);
        return;
    }
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr: {
        if (in->op == vir::Op::Shl && a64_vir_chain_fold(context, b, i, res))
            return;
        if (in->op != vir::Op::Shl && a64_vir_test_branch_fold(context, b, i))
            return;
        int a = a64_vir_operand_general_register(context, 0, RX16),
            w = x ? 64 : 32;

        if (context->operand_registers[1] == vir::VirRegisterNone &&
            a64_vir_value_is_integer_constant(f, in->b)) {
            int s = static_cast<int>(
                a64_vir_constant_integer(&f->insns[in->b]) & (w - 1));

            if (in->op == vir::Op::Shl)
                a64_record_emit_bitfield(e, A64OpUbfm, x, rd, a,
                                         (w - s) & (w - 1), w - 1 - s);
            else
                a64_record_emit_bitfield(
                    e, in->op == vir::Op::Lshr ? A64OpUbfm : A64OpSbfm, x, rd,
                    a, s, w - 1);
        } else {
            a64_record_emit_three_registers(
                e,
                in->op == vir::Op::Shl    ? A64OpLslv
                : in->op == vir::Op::Lshr ? A64OpLsrv
                                          : A64OpAsrv,
                x, rd, a, a64_vir_operand_general_register(context, 1, RX17));
        }
        return;
    }
    case vir::Op::Umulhi:
    case vir::Op::Smulhi:
        a64_record_emit_three_registers(
            e, in->op == vir::Op::Umulhi ? A64OpUmulh : A64OpSmulh, 1, rd,
            a64_vir_operand_general_register(context, 0, RX16),
            a64_vir_operand_general_register(context, 1, RX17));
        return;
    case vir::Op::Neg:
        a64_record_emit_three_registers(
            e, A64OpSub, x, rd, Zr,
            a64_vir_operand_general_register(context, 0, RX16));
        return;
    case vir::Op::Not:
        a64_record_emit_three_registers(
            e, A64OpOrn, x, rd, Zr,
            a64_vir_operand_general_register(context, 0, RX16));
        return;
    case vir::Op::Clz:
        a64_record_emit_three_registers(
            e, A64OpClz, x, rd,
            a64_vir_operand_general_register(context, 0, RX16), 0);
        return;
    case vir::Op::Ctz:
        a64_record_emit_three_registers(
            e, A64OpRbit, x, rd,
            a64_vir_operand_general_register(context, 0, RX16), 0);
        a64_record_emit_three_registers(e, A64OpClz, x, rd, rd, 0);
        return;
    case vir::Op::Popcnt:
        /* fmov s31, w for i32: a w register's upper half is not zero after a trunc (popcount((unsigned)x) counted it) */
        a64_record_emit_word(
            e, a64_word_fmov_to_vector(
                   x, 31, a64_vir_operand_general_register(context, 0, RX16)));
        a64_record_emit_word(e, 0x0e205800u | 31u << 5 |
                                    31u); /* cnt v31.8b, v31.8b */
        a64_record_emit_word(e, 0x0e31b800u | 31u << 5 |
                                    31u); /* addv b31, v31.8b */
        a64_record_emit_word(e, a64_word_fmov_from_vector(0, rd, 31));
        return;
    case vir::Op::Bswap:
        a64_record_emit_three_registers(
            e, A64OpRev, x, rd,
            a64_vir_operand_general_register(context, 0, RX16), 0);
        return;
    case vir::Op::Ext: {
        if (a64_vir_chain_fold(context, b, i, res))
            return;
        int w = vir::insn_width_log2(in->flags),
            a = a64_vir_operand_general_register(context, 0, RX16);

        if (w == 3 || (w == 2 && (!x || context->low32[i])))
            a64_record_emit_move(
                e, 1, rd, a); /* (ext.4 whose low half alone is read: a copy) */
        else if ((in->flags & vir::VirInsnFlagMs) &&
                 context
                     ->low32[i]) /* only its low half is read: the i32 form */
            a64_record_emit_bitfield(e, A64OpSbfm, 0, rd, a, 0,
                                     w == 2 ? 31 : (8 << w) - 1);
        else if (in->flags & vir::VirInsnFlagMs)
            a64_record_emit_bitfield(e, A64OpSbfm, x, rd, a, 0, (8 << w) - 1);
        else if (w == 2 && (rd != a || !a64_vir_clears_upper_half(f, in->a)))
            a64_record_emit_three_registers(e, A64OpMov, 0, rd, a, 0);
        else if (w == 2)
            return;
        else
            a64_record_emit_bitfield(e, A64OpUbfm, 0, rd, a, 0, (8 << w) - 1);
        return;
    }
    case vir::Op::
        Trunc: /* an i32's upper half is never read: a copy (ext.4u clears it) */
        a64_record_emit_move(
            e, 1, rd, a64_vir_operand_general_register(context, 0, RX16));
        return;
    case vir::Op::P2i:
    case vir::Op::I2p: /* (unused: their users read the operand) */
        return;
    case vir::Op::Icmp:
    case vir::Op::Fcmp: {
        int cc = 0;

        if (in->op == vir::Op::Icmp && context->chain_high &&
            i > context->chain_low && i < context->chain_high) {
            a64_vir_compare_chained_lower(context, in,
                                          f->insns[i + 1].op == vir::Op::Or);
            virbuild_value_unwritten(&context->drv, i);
            return;
        }
        if (in->op == vir::Op::Icmp && !context->chain_high &&
            a64_vir_compare_chain_lower(context, b, i)) {
            context->chain_condition =
                a64_vir_integer_compare_flags(context, in, i);
            virbuild_value_unwritten(&context->drv, i);
            return;
        }
        uint32_t last_reader = 0;
        const uint32_t readers =
            a64_vir_flag_readers(context, b, i, &last_reader);
        const bool fuse = readers != 0;

        /* against 0 for a branch: x == 0, x != 0, x <=u 0, x >u 0 as cbz, cbnz; x < 0, x >= 0 as
		 * tbnz, tbz of the sign bit; x <= -1, x > -1 too (when no edit in between writes x) */
        if (fuse && in->op == vir::Op::Icmp &&
            f->insns[i + 1].op == vir::Op::Brif &&
            context->operand_registers[0] != vir::VirRegisterNone &&
            context->operand_registers[1] == vir::VirRegisterNone &&
            a64_vir_value_is_integer_constant(f, in->b) &&
            a64_vir_register_is_kept(context, context->operand_registers[0],
                                     i + 1)) {
            int64_t k = a64_vir_constant_integer(&f->insns[in->b]);
            int c = in->flags & 15, cz = -1, cb = -1;

            if (!k)
                cz = c == 0 || c == 7   ? A64ConditionEq
                     : c == 1 || c == 8 ? A64ConditionNe
                                        : -1,
                cb = c == 2   ? A64ConditionNe
                     : c == 5 ? A64ConditionEq
                              : -1;
            else if (k == -1) {
                if (c == 3) {
                    cb = A64ConditionNe;
                } else if (c == 4) {
                    cb = A64ConditionEq;
                } else {
                    cb = -1;
                }
            }
            if (cz >= 0 || cb >= 0) {
                if (cz >= 0) {
                    context->flag_condition = cz;
                } else {
                    context->flag_condition = cb;
                }
                context->flag_value = i;
                context->flag_uses = 1;
                context->zero_test_register =
                    a64_vir_general_register(context->operand_registers[0]);
                context->zero_test_is_64_bit =
                    a64_vir_compare_is_64_bit(f, *in);
                if (cb >= 0) {
                    if (context->zero_test_is_64_bit) {
                        context->test_bit = 63;
                    } else {
                        context->test_bit = 31;
                    }
                } else {
                    context->test_bit = -1;
                }
                return;
            }
        }
        if (in->op == vir::Op::Icmp) {
            cc = a64_vir_integer_compare_flags(context, in, i);
        } else {
            a64_vir_float_compare_lower(context, in);
            cc = a64_vir_float_condition_codes[in->flags & 7];
        }
        /* used once, by the next instruction as its condition: that reads the flags */
        if (cc >= 0 && fuse) {
            context->flag_condition = cc;
            context->flag_value = i;
            context->flag_uses = readers;
            context->flag_end = last_reader;
            context->zero_test_register = -1, context->test_bit = -1;
            virbuild_value_unwritten(&context->drv, i);
            return;
        }
        if (res == vir::VirRegisterNone)
            return;
        if (cc >= 0) {
            a64_record_emit_condition_set(e, rd, cc);
        } else { /* one: less or greater */
            a64_record_emit_condition_set(e, rd, A64ConditionMi);
            a64_record_emit_three_registers_shifted(e, A64OpCsinc, 0, rd, rd,
                                                    Zr, 0, 0);
            e->records[e->record_count - 1].condition = A64ConditionLe;
        }
        return;
    }
    case vir::Op::Select: {
        int cc = a64_vir_condition_flags_get(context, in);

        if (in->type == vir::Type::F32 || in->type == vir::Type::F64)
            a64_record_emit_word(
                e, 0x1e200c00u | static_cast<unsigned>(d) << 22 |
                       static_cast<unsigned>(
                           a64_vir_operand_float_register(context, 2))
                           << 16 |
                       static_cast<unsigned>(cc) << 12 |
                       static_cast<unsigned>(
                           a64_vir_operand_float_register(context, 1))
                           << 5 |
                       static_cast<unsigned>(vd));
        else
            a64_record_emit_three_registers_shifted(
                e, A64OpCsel, x, rd,
                a64_vir_operand_general_register(context, 1, RX16),
                a64_vir_operand_general_register(context, 2, RX17), 0, 0),
                e->records[e->record_count - 1].condition =
                    static_cast<uint8_t>(cc);
        return;
    }
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv: {
        static const auto op = std::to_array<const uint32_t>(
            {0x1e202800u, 0x1e203800u, 0x1e200800u, 0x1e201800u});

        a64_record_emit_word(
            e,
            op[std::to_underlying(in->op) - std::to_underlying(vir::Op::Fadd)] |
                static_cast<unsigned>(d) << 22 |
                static_cast<unsigned>(
                    a64_vir_operand_float_register(context, 1))
                    << 16 |
                static_cast<unsigned>(
                    a64_vir_operand_float_register(context, 0))
                    << 5 |
                static_cast<unsigned>(vd));
        return;
    }
    case vir::Op::Fmin:
    case vir::Op::Fmax: {
        const bool is_smaller = in->op == vir::Op::Fmin;
        const auto x_register = static_cast<unsigned>(
                       a64_vir_operand_float_register(context, 0)),
                   y_register = static_cast<unsigned>(
                       a64_vir_operand_float_register(context, 1));
        const unsigned registers =
            static_cast<unsigned>(d) << 22 | y_register << 16 | x_register << 5;

        if (in->flags & vir::VirInsnFlagNumber) { /* fminnm, fmaxnm */
            a64_record_emit_word(e, (is_smaller ? 0x1e207800u : 0x1e206800u) |
                                        registers | static_cast<unsigned>(vd));
            return;
        }
        /* fcmp x, y; fcsel x, y, mi (gt) */
        const int condition = is_smaller ? A64ConditionMi : A64ConditionGt;
        a64_record_emit_word(e, 0x1e202000u | registers);
        a64_record_emit_word(e, 0x1e200c00u | registers |
                                    static_cast<unsigned>(condition) << 12 |
                                    static_cast<unsigned>(vd));
        return;
    }
    case vir::Op::
        Fma: /* fmadd, fmsub (the product negated), fnmsub (the addend), fnmadd (both) */
        a64_record_emit_word(
            e,
            0x1f000000u | static_cast<unsigned>(d) << 22 |
                static_cast<unsigned>((in->flags & vir::VirInsnFlagNegc) != 0)
                    << 21 |
                static_cast<unsigned>(
                    a64_vir_operand_float_register(context, 1))
                    << 16 |
                static_cast<unsigned>(!(in->flags & vir::VirInsnFlagNegp) !=
                                      !(in->flags & vir::VirInsnFlagNegc))
                    << 15 |
                static_cast<unsigned>(
                    a64_vir_operand_float_register(context, 2))
                    << 10 |
                static_cast<unsigned>(
                    a64_vir_operand_float_register(context, 0))
                    << 5 |
                static_cast<unsigned>(vd));
        return;
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt: {
        uint32_t op = 0;
        if (in->op == vir::Op::Fneg) {
            op = 0x1e214000u;
        } else if (in->op == vir::Op::Fabs) {
            op = 0x1e20c000u;
        } else {
            op = 0x1e21c000u;
        }

        a64_record_emit_word(e,
                             op | static_cast<unsigned>(d) << 22 |
                                 static_cast<unsigned>(
                                     a64_vir_operand_float_register(context, 0))
                                     << 5 |
                                 static_cast<unsigned>(vd));
        return;
    }
    case vir::Op::Fround: /* frint and a letter, in the order of RoundingMode */
    {
        static constexpr std::array<uint32_t, 7> words = {
            0x1e244000, 0x1e24c000, 0x1e254000, 0x1e25c000,
            0x1e264000, 0x1e274000, 0x1e27c000};
        a64_record_emit_word(e,
                             words[in->flags] | static_cast<unsigned>(d) << 22 |
                                 static_cast<unsigned>(
                                     a64_vir_operand_float_register(context, 0))
                                     << 5 |
                                 static_cast<unsigned>(vd));
        return;
    }
    case vir::Op::Fext:
        a64_record_emit_word(e,
                             0x1e22c000u |
                                 static_cast<unsigned>(
                                     a64_vir_operand_float_register(context, 0))
                                     << 5 |
                                 static_cast<unsigned>(vd));
        return;
    case vir::Op::Ftrunc:
        a64_record_emit_word(e,
                             0x1e624000u |
                                 static_cast<unsigned>(
                                     a64_vir_operand_float_register(context, 0))
                                     << 5 |
                                 static_cast<unsigned>(vd));
        return;
    case vir::Op::Hext: /* fmov s, w; fcvt s|d, h */
        a64_record_emit_word(
            e, 0x1e270000u |
                   static_cast<unsigned>(
                       a64_vir_operand_general_register(context, 0, RX16))
                       << 5 |
                   static_cast<unsigned>(vd));
        a64_record_emit_word(e, 0x1ee24000u | static_cast<unsigned>(d) << 15 |
                                    static_cast<unsigned>(vd) << 5 |
                                    static_cast<unsigned>(vd));
        return;
    case vir::Op::Htrunc: /* fcvt h31, s|d; fmov w, s31 */
        a64_record_emit_word(
            e, 0x1e23c000u |
                   static_cast<unsigned>(f->insns[in->a].type == vir::Type::F64)
                       << 22 |
                   static_cast<unsigned>(
                       a64_vir_operand_float_register(context, 0))
                       << 5 |
                   31u);
        a64_record_emit_word(e, 0x1e260000u | 31u << 5 |
                                    static_cast<unsigned>(rd));
        return;
    case vir::Op::S2f:
    case vir::Op::U2f:
        a64_record_emit_word(
            e, (in->op == vir::Op::S2f ? 0x1e220000u : 0x1e230000u) |
                   static_cast<unsigned>(a64_vir_value_is_64_bit(f, in->a))
                       << 31 |
                   static_cast<unsigned>(d) << 22 |
                   static_cast<unsigned>(
                       a64_vir_operand_general_register(context, 0, RX16))
                       << 5 |
                   static_cast<unsigned>(vd));
        return;
    case vir::Op::F2s:
    case vir::Op::F2u:
        a64_record_emit_word(
            e, (in->op == vir::Op::F2s ? 0x1e380000u : 0x1e390000u) |
                   static_cast<unsigned>(x) << 31 |
                   static_cast<unsigned>(f->insns[in->a].type == vir::Type::F64)
                       << 22 |
                   static_cast<unsigned>(
                       a64_vir_operand_float_register(context, 0))
                       << 5 |
                   static_cast<unsigned>(rd));
        return;
    case vir::Op::Bitcast:
        if ((in->type == vir::Type::F32 || in->type == vir::Type::F64) &&
            context->operand_registers[0] == vir::VirRegisterNone &&
            a64_vir_value_is_integer_constant(f, in->a)) {
            auto bits =
                static_cast<uint64_t>(a64_vir_constant_bits(&f->insns[in->a]));
            if (!d)
                bits &= UINT32_MAX;
            a64_vir_float_bits_materialize(e, bits, d, vd, RX16);
        } else if (in->type == vir::Type::F32 || in->type == vir::Type::F64)
            a64_record_emit_word(
                e,
                a64_word_fmov_to_vector(
                    d, vd, a64_vir_operand_general_register(context, 0, RX16)));
        else
            a64_record_emit_word(
                e, a64_word_fmov_from_vector(
                       x, rd, a64_vir_operand_float_register(context, 0)));
        return;
    case vir::Op::Load:
        a64_vir_load_lower(context, i, in, res);
        return;
    case vir::Op::Store:
        a64_vir_store_lower(context, in);
        return;
    case vir::Op::Memcpy:
    case vir::Op::Memset:
        a64_vir_memory_block_lower(context, in);
        return;
    case vir::Op::
        Aload: /* ldar: sequentially consistent with stlr; relaxed: ldr */
        a64_record_emit_word(
            e,
            (in->flags & vir::VirInsnFlagRelaxed ? 0x39400000u : 0x08dffc00u) |
                static_cast<unsigned>(vir::insn_width_log2(in->flags)) << 30 |
                static_cast<unsigned>(
                    a64_vir_operand_general_register(context, 0, RX16))
                    << 5 |
                static_cast<unsigned>(rd));
        return;
    case vir::Op::Astore: {
        int p = a64_vir_operand_general_register(context, 0, RX16),
            v = a64_vir_operand_general_register(context, 1, RX17);

        /* (stlr is a release store as well; relaxed: str) */
        a64_record_emit_word(
            e,
            (in->flags & vir::VirInsnFlagRelaxed ? 0x39000000u : 0x089ffc00u) |
                static_cast<unsigned>(vir::insn_width_log2(in->flags)) << 30 |
                static_cast<unsigned>(p) << 5 | static_cast<unsigned>(v));
        return;
    }
    case vir::Op::
        Axchg: /* swpal, ldaddal, or the ldaxr/stlxr loops (at_swp, at_ldop) */
    case vir::Op::Axadd:
        codegen::a64_vir_exchange_lower(context, in, res);
        return;
    case vir::Op::Acas: /* casal, or the ldaxr/stlxr loop */
        codegen::a64_vir_compare_and_swap_lower(context, in, res);
        return;
    case vir::Op::Afence:
        a64_record_emit_word(e, 0xd5033bbfu); /* dmb ish */
        return;
    case vir::Op::Barrier:
        return;
    case vir::Op::Asm:
    case vir::Op::Asmgoto:
        codegen::a64_vir_asm_lower(context, b, in, res);
        return;
    case vir::Op::
        Alloca: { /* sp -= the size rounded up to 16; the address above the outgoing arguments */
        int n = a64_vir_operand_general_register(context, 0, RX16);
        A64Record *k = nullptr;

        a64_record_emit_immediate(e, A64OpAddi, 1, RX16, n, 15);
        a64_record_emit_immediate(e, A64OpAndi, 1, RX16, RX16, -16);
        if (f->target == vir::Target::A64Windows) {
            /* (a page at a time, each touched: the guard page) */
            constexpr std::string_view text = "\tlsr\tx17, x16, #12\n"
                                              "\tcbz\tx17, 2f\n"
                                              "1:\tsub\tsp, sp, #1, lsl #12\n"
                                              "\tldr\txzr, [sp]\n"
                                              "\tsub\tx17, x17, #1\n"
                                              "\tcbnz\tx17, 1b\n"
                                              "2:\tand\tx16, x16, #0xfff\n"
                                              "\tsub\tsp, sp, x16\n"
                                              "\tldr\txzr, [sp]";
            const size_t start = e->raw.n;
            common::buffer_append(&e->raw, text.data(), text.size());
            A64Record *probe = a64_record_emit(e, A64OpRaw);
            probe->offset = static_cast<int32_t>(start);
            probe->reference = static_cast<uint32_t>(text.size());
        } else {
            a64_record_emit_three_registers(e, A64OpSub, 1, Sp, Sp, RX16);
        }
        if (e->is_reachable) {
            k = a64_record_emit(e, A64OpAddi);
            k->size = 1, k->rd = static_cast<uint8_t>(rd), k->rn = Sp,
            k->immediate = 0, k->condition = 0xee; /* + outgoing area */
        }
        return;
    }
    case vir::Op::Frameaddr:
    case vir::Op::
        Retaddr: { /* x29, then the frame records' chain a levels up */
        if (in->a == vir::frame_level_entry) {
            a64_record_emit_immediate(e, A64OpAddi, 1, rd, RFp,
                                      e->incoming_arguments_offset);
            return;
        }
        a64_record_emit_move(e, 1, rd, RFp);
        if (in->a <= 4) {
            for (uint32_t k = 0; k < in->a; k++)
                a64_record_emit_memory(e, A64OpLd, 3, 0, rd, rd, 0);
        } else {
            uint32_t loop = a64_label_new(e);

            a64_record_emit_move_immediate(e, 0, RX16, in->a);
            a64_label_define_forced(e, loop);
            a64_record_emit_memory(e, A64OpLd, 3, 0, rd, rd, 0);
            a64_record_emit_immediate(e, A64OpSubi, 0, RX16, RX16, 1);
            a64_branch_compare_zero_emit(e, true, 0, RX16, loop);
        }
        if (in->op == vir::Op::Retaddr)
            a64_record_emit_memory(e, A64OpLd, 3, 0, rd, rd, 8);
        return;
    }
    case vir::Op::Setjmp: { /* buf: x29, the resume address, sp (as clang) */
        int p = a64_vir_operand_general_register(context, 0, RX16);
        uint32_t resume = a64_label_new(e), done = a64_label_new(e);
        A64Record *k = nullptr;

        a64_record_emit_memory(e, A64OpSt, 3, 0, RFp, p, 0);
        if (e->is_reachable) {
            k = a64_record_emit(e, A64OpAdr);
            k->rd = RX17;
            k->label = resume;
        }
        e->label_reference_counts[resume]++;
        e->label_reference_counts[resume] |= CODEGEN_LABEL_EXTERNAL;
        a64_record_emit_memory(e, A64OpSt, 3, 0, RX17, p, 8);
        a64_record_emit_move(e, 1, RX17, Sp);
        a64_record_emit_memory(e, A64OpSt, 3, 0, RX17, p, 16);
        a64_record_emit_move_immediate(e, 0, 0, 0);
        a64_jump_emit(e, done);
        a64_label_define_forced(e, resume);
        a64_record_emit_move_immediate(e, 0, 0, 1);
        a64_label_define_forced(e, done);
        return;
    }
    case vir::Op::Longjmp: {
        int p = a64_vir_operand_general_register(context, 0, RX16);

        a64_record_emit_memory(e, A64OpLd, 3, 0, RX17, p, 8);
        a64_record_emit_memory(e, A64OpLd, 3, 0, RX16, p, 16);
        if (p != RX16)
            a64_record_emit_memory(e, A64OpLd, 3, 0, RFp, p, 0);
        else
            a64_vir_fail(context, virbuild_failure(VirbuildFailureLongjmp));
        a64_record_emit_move(e, 1, Sp, RX16);
        a64_record_emit(e, A64OpBr)->rn = RX17;
        e->is_reachable = false;
        return;
    }
    case vir::Op::Tlsaddr: { /* local-exec, initial-exec, TLSDESC (A64_TLS_*) */
        /* (3: Darwin's TLV thunk, A64_OP_TLV's condition 0) */
        static std::array<const uint8_t, 5> models = {
            A64TlsLocalExec, A64TlsInitialExec, A64TlsDescriptor, 0,
            A64TlsWindows};
        A64Record *t = a64_record_emit(e, A64OpTlv);

        if (in->b == 2 || in->b == 3)
            e->has_calls =
                true; /* (the TLSDESC call or the thunk's writes lr) */
        t->reference = in->a;
        t->condition = models[in->b];
        if (in->b == 1 && codegen::codegen_symbol_is_in_image(
                              e->compile_context, reference_index(in->a)))
            t->condition = A64TlsLocalExec;
        codegen_reference_note(e, in->a);
        if (rd != 0)
            a64_record_emit_move(e, 1, rd, 0);
        return;
    }
    case vir::Op::Stacksave:
        a64_record_emit_move(e, 1, rd, Sp);
        return;
    case vir::Op::Stackrestore:
        a64_record_emit_move(
            e, 1, Sp, a64_vir_operand_general_register(context, 0, RX16));
        return;
    case vir::Op::Call:
        a64_vir_call_lower(context, b, i, in);
        return;
    case vir::Op::
        VaStart: { /* Apple's: the first unnamed argument, after the named ones on the stack */
        A64VirArgument none{};
        int32_t stk = 0;
        CodegenLvalue l = a64_vir_address_get(context, in->flags, RX16);
        int t = 0;
        if (l.kind == CodegenLvalueRegister && l.register_number == RX16) {
            t = RX17;
        } else {
            t = RX16;
        }

        if (f->target == vir::Target::A64Linux) {
            if (l.kind == CodegenLvalueSymbol) {
                a64_reference_address_emit(e, RX17, l.reference, l.offset);
                l = VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueRegister,
                                .register_number = RX17);
                t = RX16;
            }
            int lb = 0;
            if (l.kind == CodegenLvalueFrame) {
                lb = A64RegisterFrame;
            } else {
                lb = static_cast<int>(l.register_number);
            }
            a64::vir_va_list_initialise(e, lb, l.offset, t);
            return;
        }
        uint32_t ngr = 0;
        a64_vir_arguments_assign(f->target, &f->extra[f->signature],
                                 common::vspan(&none, 0), &stk, &ngr);
        if (l.kind == CodegenLvalueSymbol) {
            a64_reference_address_emit(e, RX17, l.reference, l.offset);
            l = VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueRegister,
                            .register_number = RX17);
        }
        int32_t first = e->incoming_arguments_offset + ((stk + 7) & ~7);
        if (f->target == vir::Target::A64Windows && ngr < 8)
            first = 16 + 8 * static_cast<int32_t>(ngr);
        a64_record_emit_immediate(e, A64OpAddi, 1, t, RFp, first);
        int base = 0;
        if (l.kind == CodegenLvalueFrame) {
            base = A64RegisterFrame;
        } else {
            base = static_cast<int>(l.register_number);
        }
        a64_record_emit_memory(e, A64OpSt, 3, 0, t, base, l.offset);
        return;
    }
    case vir::Op::Br: {
        uint32_t g = context->allocation
                         ->edge_indices[context->allocation->slot_offsets[b]],
                 t = a64_vir_block_chase(context, in->a);

        if (g != vir::BLOCK_NONE && context->allocation->edge[g].count)
            a64_vir_edge_moves_emit(context, g);
        a64_vir_goto_emit(context, b, t);
        return;
    }
    case vir::Op::
        Brif: { /* the jump that remains goes to what follows: the next block or the first edge's moves */
        A64VirCondition cc = a64_vir_branch_condition_get(context, in);
        bool tp = a64_vir_edge_is_plain(context, b, 0),
             fp = a64_vir_edge_is_plain(context, b, 1);

        if (tp && fp) {
            const uint32_t t = a64_vir_block_chase(context, in->b),
                           other = a64_vir_block_chase(context, in->c),
                           el = a64_vir_block_label(context, other),
                           at = context->order_positions[context->at];
            /* (back to a loop's top in one branch, also when what is behind the loop is not next:
               a return whose copy with the epilogue comes last) */
            const bool is_back = context->order_positions[other] <= at;

            if (is_back && t != a64_vir_block_fallthrough(context)) {
                a64_vir_branch_conditional_emit(e, cc, true, el);
                a64_vir_goto_emit(context, b, t);
            } else if (t == a64_vir_block_fallthrough(context)) {
                a64_vir_branch_conditional_emit(e, cc, true, el);
                a64_jump_emit(e, a64_vir_block_label(context, t));
            } else {
                a64_vir_branch_conditional_emit(
                    e, cc, false, a64_vir_block_label(context, t));
                a64_vir_goto_emit(context, b,
                                  a64_vir_block_chase(context, in->c));
            }
        } else if (fp) {
            a64_vir_branch_conditional_emit(
                e, cc, true,
                a64_vir_block_label(context,
                                    a64_vir_block_chase(context, in->c)));
            a64_jump_emit(e, a64_vir_successor_label(context, b, 0, in->b));
        } else {
            uint32_t el = a64_vir_successor_label(context, b, 1, in->c),
                     tl = a64_vir_successor_label(context, b, 0, in->b);

            a64_vir_branch_conditional_emit(e, cc, false, tl);
            a64_jump_emit(e, el);
        }
        return;
    }
    case vir::Op::
        Ibr: /* br; then each &&label's name, the edge's moves and a jump to it */
        codegen::a64_vir_indirect_branch_lower(context, b, in);
        return;
    case vir::Op::Switch:
        a64_vir_switch_lower(context, b, in);
        return;
    case vir::Op::Ret:
        a64_vir_return_lower(context);
        return;
    case vir::Op::Trap:
        a64_record_emit(e, A64OpBrk)->immediate = 1;
        e->is_reachable = false;
        return;
    case vir::Op::Hint:
        a64_record_emit(e, A64OpWord)->immediate = in->a;
        return;
    case vir::Op::Fpcontrol:
        a64_record_emit(e, A64OpWord)->immediate =
            0xd53b4400 | static_cast<unsigned>(rd); /* mrs xd, FPCR */
        return;
    case vir::Op::Debugtrap:
        a64_record_emit(e, A64OpBrk)->immediate = in->a & 0xffff;
        return;
    /* exceptions (SPEC-vir.md 8.8): the call between two labels for the call-site table; the
       unwind edge carries no moves (the allocator keeps what a pad uses in callee-saved registers
       or slots, as across any call), the normal edge is a branch's */
    case vir::Op::Invoke: {
        uint32_t n = f->extra[in->c], normal = f->extra[in->c + 1 + n],
                 unwind = f->extra[in->c + 2 + n];

        if (!e->eh_function || !a64_vir_edge_is_plain(context, b, 1)) {
            snprintf(context->context->vir_builder->failure_detail,
                     sizeof context->context->vir_builder->failure_detail,
                     "moves on the unwind edge of b%u", b);
            a64_vir_fail(context,
                         virbuild_failure(VirbuildFailureExceptionsLowering));
        }
        uint32_t site = a64_eh_call_site_begin(
            e, a64_eh_pad_node(
                   e, context->labels[unwind],
                   codegen_eh_vir_action_record(e, &e->eh_lsda, f, unwind)));

        a64_vir_call_lower(context, b, i, in);
        a64_eh_call_end(e, site);
        /* (a result in several registers: its projections at the normal block's start read them,
           so that edge must not move anything first) */
        if (in->type == vir::Type::Multi &&
            !a64_vir_edge_is_plain(context, b, 0)) {
            snprintf(context->context->vir_builder->failure_detail,
                     sizeof context->context->vir_builder->failure_detail,
                     "moves on the normal edge of b%u, a result in several "
                     "registers",
                     b);
            a64_vir_fail(context,
                         virbuild_failure(VirbuildFailureExceptionsLowering));
        }
        if (res !=
            vir::
                VirRegisterNone) { /* the result from x0 or v0 (on the normal path only) */
            if (a64_vir_register_is_float(res)) {
                uint32_t move = 0x1e204000; /* fmov s, s0 */
                if (vir::type_is_vector(in->type))
                    move = 0x4ea01c00; /* mov v.16b, v0.16b */
                else if (d)
                    move = 0x1e604000; /* fmov d, d0 */
                if (vd != 0)
                    a64_record_emit_word(e, move | static_cast<uint32_t>(vd));
            } else if (rd != 0)
                a64_record_emit_move(e, 1, rd, 0);
        }
        /* (spilled at its definition: stored here, on the normal path, not after the branch) */
        if (res != vir::VirRegisterNone &&
            context->allocation->slot[i] != vir::BLOCK_NONE &&
            context->allocation->spill_defined[i])
            a64_vir_register_spill(context, res, context->allocation->slot[i],
                                   RX16);
        if (a64_vir_edge_is_plain(context, b, 0))
            a64_vir_goto_emit(context, b, a64_vir_block_chase(context, normal));
        else
            a64_jump_emit(e, a64_vir_successor_label(context, b, 0, normal));
        return;
    }
    case vir::Op::
        Landingpad: /* (its label is the block's: entered with x0 the exception, x1 the selector) */
        if (f->target == vir::Target::A64Windows) {
            /* (sp is the runtime's: the outgoing arguments go below it) */
            A64Record *k = a64_record_emit(e, A64OpSubi);
            k->size = 1, k->rd = Sp, k->rn = Sp;
            k->immediate = 0, k->condition = 0xee;
        }
        return;
    case vir::Op::Proj:
        if (f->insns[in->a].op == vir::Op::Call ||
            f->insns[in->a].op == vir::Op::Invoke) {
            /* (the allocator put it in its result register: x0-x3 or v0-v3) */
            if (res != vir::VirRegisterNone &&
                !a64_vir_register_is_float(res) &&
                rd != static_cast<int>(in->b))
                a64_record_emit_move(e, 1, rd, static_cast<int>(in->b));
            return;
        }
        if (f->insns[in->a].op == vir::Op::Asm) { /* (in its fixed register) */
            uint8_t r =
                codegen::vir_asm_output_register(f, &f->insns[in->a], in->b);

            if (res != vir::VirRegisterNone)
                codegen::a64_vir_register_copy(context, res, r);
            return;
        }
        if (f->insns[in->a].op != vir::Op::Landingpad || in->b > 1)
            a64_vir_fail(context,
                         virbuild_failure(VirbuildFailureExceptionsLowering));
        /* (the allocator put it in x0, the exception, or x1, the selector) */
        if (res != vir::VirRegisterNone && rd != static_cast<int>(in->b))
            a64_record_emit_move(e, 1, rd, static_cast<int>(in->b));
        return;
    case vir::Op::Ehtypeid: /* the type's index in the function's type table */
        a64_record_emit_move_immediate(
            e, 0, rd,
            static_cast<int64_t>(codegen_eh_ttype_index(
                e, &e->eh_lsda, reference_index(in->a))));
        return;
    case vir::Op::Resume: { /* _Unwind_Resume(exception) */
        cc::Unit *c = e->compile_context;
        int r = a64_vir_operand_general_register(context, 0, RX16);
        uint32_t ref = reference_make(CodegenReferenceSymbol, c->eh_resume_sym);

        if (!c->eh_resume_sym)
            a64_vir_fail(context,
                         virbuild_failure(VirbuildFailureExceptionsLowering));
        if (r != 0)
            a64_record_emit_move(e, 1, 0, r);
        e->has_calls = true;
        codegen_reference_note(e, ref);
        /* (a call site without a pad: C++'s personality routine terminates at an address in none) */
        uint32_t site = 0;
        if (e->eh_function) {
            site = a64_eh_call_site_begin(e, 0);
        } else {
            site = 0;
        }

        a64_record_emit(e, A64OpBl)->reference = ref;
        if (site)
            a64_eh_call_end(e, site);
        a64_record_emit(e, A64OpBrk)->immediate = 1;
        e->is_reachable = false;
        return;
    }
    default: {
        const char *selected_2 = nullptr;
        if (vir::opcode_info(in->op).name) {
            selected_2 = vir::opcode_info(in->op).name;
        } else {
            selected_2 = "?";
        }
        snprintf(context->context->vir_builder->failure_detail,
                 sizeof context->context->vir_builder->failure_detail, "%s",
                 selected_2);
        a64_vir_fail(context,
                     virbuild_failure(VirbuildFailureUnsupportedInstruction));
    }
    }
}
} // namespace codegen

} // extern "C++"
