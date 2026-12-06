/* arm64 lowering of VIR: one instruction. */

#include <array>
#include "common/literal.h"
#include "lowering-internal.h"

/* The instruction behind the add or sub i is the compare that asks for its carry or borrow
 * (the builder's carry placement puts it there): adds or subs, and the compare reads the flags.
 * Between the two the allocator's edits are moves, loads, stores and constants, none of which
 * writes the flags.  Register operands only: an immediate may be emitted as the other operation
 * with the negated constant, whose carry is another. */
static bool a64_vir_carry_follows(a64_vir_context *L, uint32_t b, uint32_t i)
{
    const vir::Function *f = L->function;
    const vir::Insn *in = &f->insns[i], *k;
    vir::Carry kind;

    if (!L->context->unit->options->optimize.carry_flags ||
        i + 1 >= f->blocks[b].first + f->blocks[b].insn_count ||
        L->operand_registers[1] == vir::VIR_REGISTER_NONE ||
        (in->type != vir::Type::I32 && in->type != vir::Type::I64))
        return false;
    k = &f->insns[i + 1];
    if (k->op != vir::Op::Icmp)
        return false;
    kind = vir::carry_compare_kind(in->op, i, in->a, in->b, k->flags & 15, k->a,
                                   k->b);
    if (kind == vir::Carry::None)
        return false;
    /* adds: C is the carry; subs: C is "no borrow" */
    if ((in->op == vir::Op::Add) == (kind == vir::Carry::Set))
        L->carry_condition = A64_CONDITION_HS;
    else
        L->carry_condition = A64_CONDITION_LO;
    L->carry_value = i + 1;
    return true;
}

/* the flags for the icmp i and the condition under which it holds: those of the add or sub in
   front of it when it asks for the carry, else a compare */
static int a64_vir_integer_compare_flags(a64_vir_context *L,
                                         const vir::Insn *in, uint32_t i)
{
    if (L->carry_value == i) {
        L->carry_value = VIR_BLOCK_NONE;
        return L->carry_condition;
    }
    return a64_vir_integer_condition_codes[a64_vir_integer_compare_lower(L,
                                                                         in)];
}

namespace codegen
{
/* axchg, axadd: the old value to res.  An operand outside a register is made in x14 (the
   address) or x15 (the value), which the allocator keeps free of operands (edge-clobbered); the
   loop builds the old value in x17, axadd's sum in x16 and the store's status in x13 */
static void a64_vir_exchange_lower(a64_vir_context *L, const vir::Insn *in,
                                   uint8_t res)
{
    codegen_context *e = L->context;
    auto sz = static_cast<unsigned>(VIR_INSN_FLAG_WIDTH_LOG2(in->flags));
    int p = a64_vir_operand_general_register(L, 0, 14),
        v = a64_vir_operand_general_register(L, 1, 15), rd;
    bool add = in->op == vir::Op::Axadd;

    if (res == vir::VIR_REGISTER_NONE) {
        rd = ZR;
    } else {
        rd = a64_vir_general_register(res);
    }
    if (e->compile_context->o->lse) {
        unsigned base;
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
                                static_cast<unsigned>(R_X17)); /* ldaxr */
    if (add) {
        a64_record_emit_three_registers(e, A64_OP_ADD, sz == 3, R_X16, R_X17,
                                        v);
        stored = R_X16;
    }
    a64_record_emit_word(e, sz << 30 | 0x0800fc00u | 13u << 16 |
                                static_cast<unsigned>(p) << 5 |
                                static_cast<unsigned>(stored)); /* stlxr w13 */
    a64_branch_compare_zero_emit(e, true, 0, 13, top);
    if (rd != ZR)
        a64_record_emit_move(e, 1, rd, R_X17);
}

/* acas: the old value to res.  Operands outside a register are made in x13-x15 (edge-clobbered:
   no operand is there), the old value in x16 (casal) or x17 (the loop, status in x16) */
static void a64_vir_compare_and_swap_lower(a64_vir_context *L,
                                           const vir::Insn *in, uint8_t res)
{
    codegen_context *e = L->context;
    auto sz = static_cast<unsigned>(VIR_INSN_FLAG_WIDTH_LOG2(in->flags));
    std::array<int, 3> r;
    static std::array<const int, 3> scratch = {14, 15, 13};

    for (uint32_t k = 0; k < 3; k++)
        r[k] = a64_vir_operand_general_register(L, k, scratch[k]);
    if (e->compile_context->o->lse) {
        /* casal x16, new, [p]: x16 the expected value in, the old one out */
        a64_record_emit_move(e, 1, R_X16, r[1]);
        a64_record_emit_word(e, sz << 30 | 0x08e0fc00u |
                                    static_cast<unsigned>(R_X16) << 16 |
                                    static_cast<unsigned>(r[0]) << 5 |
                                    static_cast<unsigned>(r[2]));
        if (res != vir::VIR_REGISTER_NONE)
            a64_record_emit_move(e, 1, a64_vir_general_register(res), R_X16);
        return;
    }
    uint32_t top = a64_label_new(e), fail = a64_label_new(e);
    unsigned compare;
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
                                static_cast<unsigned>(R_X17)); /* ldaxr */
    a64_record_emit_word(e, compare | static_cast<unsigned>(r[1]) << 16 |
                                static_cast<unsigned>(R_X17) << 5 | 31u);
    a64_branch_condition_emit(e, A64_CONDITION_NE, fail);
    a64_record_emit_word(e, sz << 30 | 0x0800fc00u |
                                static_cast<unsigned>(R_X16) << 16 |
                                static_cast<unsigned>(r[0]) << 5 |
                                static_cast<unsigned>(r[2])); /* stlxr w16 */
    a64_branch_compare_zero_emit(e, true, 0, R_X16, top);
    a64_label_define_forced(e, fail);
    a64_record_emit_word(e, 0xd503305fu); /* clrex */
    if (res != vir::VIR_REGISTER_NONE)
        a64_record_emit_move(e, 1, a64_vir_general_register(res), R_X17);
}

/* the computed gotos' dispatch (lower-call.cpp): br to the address; each address-taken label's
   .Ltmp.lbl.N (what &&label and data initializers name) is defined here, in front of the jump
   (with its edge's moves) to its block, as x86-64's lowering does */
static void a64_vir_indirect_branch_lower(a64_vir_context *L, uint32_t b,
                                          const vir::Insn *in)
{
    codegen_context *e = L->context;
    const vir::Function *f = L->function;

    a64_record_emit(e, A64_OP_BR)->rn =
        static_cast<uint8_t>(a64_vir_operand_general_register(L, 0, R_X16));
    e->is_reachable = false;
    for (uint32_t k = 0; k < f->extra[in->c]; k++) {
        uint32_t entry = a64_label_new(e), target = f->extra[in->c + 1 + k];
        uint32_t to = a64_vir_successor_label(L, b, k, target);

        e->label_reference_counts[entry] |= CODEGEN_LABEL_EXTERNAL;
        a64_label_define_forced(e, entry);
        a64_record *r = a64_record_emit(e, A64_OP_RAW);
        r->offset = static_cast<int32_t>(e->raw.n);
        codegen_reference_name_append(
            e->compile_context, &e->raw,
            e->vir_builder->indirect_targets[k].reference);
        common::vtext_char_append(&e->raw, ':');
        r->reference =
            static_cast<uint32_t>(e->raw.n) - static_cast<uint32_t>(r->offset);
        a64_jump_emit(e, to);
    }
}
} // namespace codegen

VPRIV void a64_vir_insn_lower(a64_vir_context *L, uint32_t b, uint32_t i,
                              uint8_t res)
{
    codegen_context *e = L->context;
    vir::Function *f = L->function;
    const vir::Insn *in = &f->insns[i];
    int x = in->type == vir::Type::I64 || in->type == vir::Type::Ptr;
    int rd;
    if (res == vir::VIR_REGISTER_NONE || a64_vir_register_is_float(res)) {
        rd = R_X16;
    } else {
        rd = a64_vir_general_register(res);
    }
    int vd;
    if (res == vir::VIR_REGISTER_NONE || !a64_vir_register_is_float(res)) {
        vd = 31;
    } else {
        vd = a64_vir_vector_register(res);
    }
    int d = in->type == vir::Type::F64;

    if (i > L->folded_low && i < L->folded_high)
        return; /* (a64_vir_test_branch_fold: in the branch's test) */
    if (a64_vir_vector_lower(L, in, res))
        return;
    switch (in->op) {
    case vir::Op::Param:
        a64_vir_parameter_lower(L, in, res);
        return;
    case vir::Op::Ptradd:
        if (a64_vir_pointer_fold(L, b, i))
            return;
        __attribute__((fallthrough));
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor: {
        if (L->chain_high && i > L->chain_low &&
            i <= L->chain_high) { /* a chain's and/or: the flags hold it */
            if (i == L->chain_high) {
                L->flag_condition = L->chain_condition, L->flag_value = i,
                L->zero_test_register = -1, L->test_bit = -1;
                L->chain_high = 0;
            }
            return;
        }
        if ((in->op == vir::Op::Ptradd || in->op == vir::Op::Add ||
             in->op == vir::Op::Sub) &&
            a64_vir_chain_fold(L, b, i, res))
            return;
        if (in->op == vir::Op::And && a64_vir_test_branch_fold(L, b, i))
            return;
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
        static const uint8_t rr[] = {
            [std::to_underlying(vir::Op::Add)] = A64_OP_ADD,
            [std::to_underlying(vir::Op::Sub)] = A64_OP_SUB,
            [std::to_underlying(vir::Op::And)] = A64_OP_AND,
            [std::to_underlying(vir::Op::Or)] = A64_OP_ORR,
            [std::to_underlying(vir::Op::Xor)] = A64_OP_EOR,
            [std::to_underlying(vir::Op::Ptradd)] = A64_OP_ADD};
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
        static const uint8_t ri[] = {
            [std::to_underlying(vir::Op::Add)] = A64_OP_ADDI,
            [std::to_underlying(vir::Op::Sub)] = A64_OP_SUBI,
            [std::to_underlying(vir::Op::And)] = A64_OP_ANDI,
            [std::to_underlying(vir::Op::Or)] = A64_OP_ORRI,
            [std::to_underlying(vir::Op::Xor)] = A64_OP_EORI,
            [std::to_underlying(vir::Op::Ptradd)] = A64_OP_ADDI};
        int a = a64_vir_operand_general_register(L, 0, R_X16);

        if (L->operand_registers[1] == vir::VIR_REGISTER_NONE &&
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
                a64_vir_carry_follows(L, b, i)) {
                operation = A64_OP_ADDS;
                if (in->op == vir::Op::Sub)
                    operation = A64_OP_SUBS;
            }
            a64_record_emit_three_registers(
                e, operation, x, rd, a,
                a64_vir_operand_general_register(L, 1, R_X17));
        }
        return;
    }
    case vir::Op::Psub:
        a64_record_emit_three_registers(
            e, A64_OP_SUB, 1, rd, a64_vir_operand_general_register(L, 0, R_X16),
            a64_vir_operand_general_register(L, 1, R_X17));
        return;
    case vir::Op::Mul:
        if (a64_vir_chain_fold(L, b, i, res))
            return;
        if (L->operand_registers[1] == vir::VIR_REGISTER_NONE &&
            a64_vir_value_is_integer_constant(f, in->b) &&
            a64_vir_constant_log2(&f->insns[in->b]) >= 0) {
            int w = x ? 64 : 32, k = a64_vir_constant_log2(&f->insns[in->b]);

            a64_record_emit_bitfield(
                e, A64_OP_UBFM, x, rd,
                a64_vir_operand_general_register(L, 0, R_X16),
                (w - k) & (w - 1), w - 1 - k);
            return;
        }
        a64_record_emit_four_registers(
            e, A64_OP_MADD, x, rd,
            a64_vir_operand_general_register(L, 0, R_X16),
            a64_vir_operand_general_register(L, 1, R_X17), ZR);
        return;
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
        a64_record_emit_three_registers(
            e, in->op == vir::Op::Sdiv ? A64_OP_SDIV : A64_OP_UDIV, x, rd,
            a64_vir_operand_general_register(L, 0, R_X16),
            a64_vir_operand_general_register(L, 1, R_X17));
        return;
    case vir::Op::Srem:
    case vir::Op::Urem: {
        int a = a64_vir_operand_general_register(L, 0, R_X16),
            c = a64_vir_operand_general_register(L, 1, R_X17);

        if (a == R_X16 || c == R_X16)
            a64_vir_fail(L, VIRBUILD_FAILURE(constant_remainder));
        int selected;
        if (in->op == vir::Op::Srem) {
            selected = A64_OP_SDIV;
        } else {
            selected = A64_OP_UDIV;
        }
        a64_record_emit_three_registers(e, selected, x, R_X16, a, c);
        a64_record_emit_four_registers(e, A64_OP_MSUB, x, rd, R_X16, c, a);
        return;
    }
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr: {
        if (in->op == vir::Op::Shl && a64_vir_chain_fold(L, b, i, res))
            return;
        if (in->op != vir::Op::Shl && a64_vir_test_branch_fold(L, b, i))
            return;
        int a = a64_vir_operand_general_register(L, 0, R_X16), w = x ? 64 : 32;

        if (L->operand_registers[1] == vir::VIR_REGISTER_NONE &&
            a64_vir_value_is_integer_constant(f, in->b)) {
            int s = static_cast<int>(
                a64_vir_constant_integer(&f->insns[in->b]) & (w - 1));

            if (in->op == vir::Op::Shl)
                a64_record_emit_bitfield(e, A64_OP_UBFM, x, rd, a,
                                         (w - s) & (w - 1), w - 1 - s);
            else
                a64_record_emit_bitfield(
                    e, in->op == vir::Op::Lshr ? A64_OP_UBFM : A64_OP_SBFM, x,
                    rd, a, s, w - 1);
        } else {
            a64_record_emit_three_registers(
                e,
                in->op == vir::Op::Shl    ? A64_OP_LSLV
                : in->op == vir::Op::Lshr ? A64_OP_LSRV
                                          : A64_OP_ASRV,
                x, rd, a, a64_vir_operand_general_register(L, 1, R_X17));
        }
        return;
    }
    case vir::Op::Umulhi:
    case vir::Op::Smulhi:
        a64_record_emit_three_registers(
            e, in->op == vir::Op::Umulhi ? A64_OP_UMULH : A64_OP_SMULH, 1, rd,
            a64_vir_operand_general_register(L, 0, R_X16),
            a64_vir_operand_general_register(L, 1, R_X17));
        return;
    case vir::Op::Neg:
        a64_record_emit_three_registers(
            e, A64_OP_SUB, x, rd, ZR,
            a64_vir_operand_general_register(L, 0, R_X16));
        return;
    case vir::Op::Not:
        a64_record_emit_three_registers(
            e, A64_OP_ORN, x, rd, ZR,
            a64_vir_operand_general_register(L, 0, R_X16));
        return;
    case vir::Op::Clz:
        a64_record_emit_three_registers(
            e, A64_OP_CLZ, x, rd, a64_vir_operand_general_register(L, 0, R_X16),
            0);
        return;
    case vir::Op::Ctz:
        a64_record_emit_three_registers(
            e, A64_OP_RBIT, x, rd,
            a64_vir_operand_general_register(L, 0, R_X16), 0);
        a64_record_emit_three_registers(e, A64_OP_CLZ, x, rd, rd, 0);
        return;
    case vir::Op::Popcnt:
        /* fmov s31, w for i32: a w register's upper half is not zero after a trunc (popcount((unsigned)x) counted it) */
        a64_record_emit_word(
            e, a64_word_fmov_to_vector(
                   x, 31, a64_vir_operand_general_register(L, 0, R_X16)));
        a64_record_emit_word(e, 0x0e205800u | 31u << 5 |
                                    31u); /* cnt v31.8b, v31.8b */
        a64_record_emit_word(e, 0x0e31b800u | 31u << 5 |
                                    31u); /* addv b31, v31.8b */
        a64_record_emit_word(e, a64_word_fmov_from_vector(0, rd, 31));
        return;
    case vir::Op::Bswap:
        a64_record_emit_three_registers(
            e, A64_OP_REV, x, rd, a64_vir_operand_general_register(L, 0, R_X16),
            0);
        return;
    case vir::Op::Ext: {
        if (a64_vir_chain_fold(L, b, i, res))
            return;
        int w = VIR_INSN_FLAG_WIDTH_LOG2(in->flags),
            a = a64_vir_operand_general_register(L, 0, R_X16);

        if (w == 3 || (w == 2 && (!x || L->low32[i])))
            a64_record_emit_move(
                e, 1, rd, a); /* (ext.4 whose low half alone is read: a copy) */
        else if ((in->flags & vir::VIR_INSN_FLAG_MS) &&
                 L->low32[i]) /* only its low half is read: the i32 form */
            a64_record_emit_bitfield(e, A64_OP_SBFM, 0, rd, a, 0,
                                     w == 2 ? 31 : (8 << w) - 1);
        else if (in->flags & vir::VIR_INSN_FLAG_MS)
            a64_record_emit_bitfield(e, A64_OP_SBFM, x, rd, a, 0, (8 << w) - 1);
        else if (w == 2)
            a64_record_emit_three_registers(e, A64_OP_MOV, 0, rd, a, 0);
        else
            a64_record_emit_bitfield(e, A64_OP_UBFM, 0, rd, a, 0, (8 << w) - 1);
        return;
    }
    case vir::Op::
        Trunc: /* an i32's upper half is never read: a copy (ext.4u clears it) */
        a64_record_emit_move(e, 1, rd,
                             a64_vir_operand_general_register(L, 0, R_X16));
        return;
    case vir::Op::P2i:
    case vir::Op::I2p: /* (unused: their users read the operand) */
        return;
    case vir::Op::Icmp:
    case vir::Op::Fcmp: {
        int cc;

        if (in->op == vir::Op::Icmp && L->chain_high && i > L->chain_low &&
            i < L->chain_high) {
            a64_vir_compare_chained_lower(L, in,
                                          f->insns[i + 1].op == vir::Op::Or);
            return;
        }
        if (in->op == vir::Op::Icmp && !L->chain_high &&
            a64_vir_compare_chain_lower(L, b, i)) {
            L->chain_condition = a64_vir_integer_compare_flags(L, in, i);
            return;
        }
        bool fuse = L->uses[i] == 1 &&
                    L->allocation->slot[i] == VIR_BLOCK_NONE &&
                    i + 1 < f->blocks[b].first + f->blocks[b].insn_count &&
                    (f->insns[i + 1].op == vir::Op::Brif ||
                     f->insns[i + 1].op == vir::Op::Select) &&
                    f->insns[i + 1].a == i;

        /* against 0 for a branch: x == 0, x != 0, x <=u 0, x >u 0 as cbz, cbnz; x < 0, x >= 0 as
		 * tbnz, tbz of the sign bit; x <= -1, x > -1 too (when no edit in between writes x) */
        if (fuse && in->op == vir::Op::Icmp &&
            f->insns[i + 1].op == vir::Op::Brif &&
            L->operand_registers[0] != vir::VIR_REGISTER_NONE &&
            L->operand_registers[1] == vir::VIR_REGISTER_NONE &&
            a64_vir_value_is_integer_constant(f, in->b) &&
            a64_vir_register_is_kept(L, L->operand_registers[0], i + 1)) {
            int64_t k = a64_vir_constant_integer(&f->insns[in->b]);
            int c = in->flags & 15, cz = -1, cb = -1;

            if (!k)
                cz = c == 0 || c == 7   ? A64_CONDITION_EQ
                     : c == 1 || c == 8 ? A64_CONDITION_NE
                                        : -1,
                cb = c == 2   ? A64_CONDITION_NE
                     : c == 5 ? A64_CONDITION_EQ
                              : -1;
            else if (k == -1) {
                if (c == 3) {
                    cb = A64_CONDITION_NE;
                } else if (c == 4) {
                    cb = A64_CONDITION_EQ;
                } else {
                    cb = -1;
                }
            }
            if (cz >= 0 || cb >= 0) {
                if (cz >= 0) {
                    L->flag_condition = cz;
                } else {
                    L->flag_condition = cb;
                }
                L->flag_value = i;
                L->zero_test_register =
                    a64_vir_general_register(L->operand_registers[0]);
                L->zero_test_is_64_bit = a64_vir_value_is_64_bit(f, in->a);
                if (cb >= 0) {
                    if (L->zero_test_is_64_bit) {
                        L->test_bit = 63;
                    } else {
                        L->test_bit = 31;
                    }
                } else {
                    L->test_bit = -1;
                }
                return;
            }
        }
        if (in->op == vir::Op::Icmp) {
            cc = a64_vir_integer_compare_flags(L, in, i);
        } else {
            a64_vir_float_compare_lower(L, in);
            cc = a64_vir_float_condition_codes[in->flags & 7];
        }
        /* used once, by the next instruction as its condition: that reads the flags */
        if (cc >= 0 && fuse) {
            L->flag_condition = cc;
            L->flag_value = i;
            L->zero_test_register = -1, L->test_bit = -1;
            return;
        }
        if (res == vir::VIR_REGISTER_NONE)
            return;
        if (cc >= 0) {
            a64_record_emit_condition_set(e, rd, cc);
        } else { /* one: less or greater */
            a64_record_emit_condition_set(e, rd, A64_CONDITION_MI);
            a64_record_emit_three_registers_shifted(e, A64_OP_CSINC, 0, rd, rd,
                                                    ZR, 0, 0);
            e->records[e->record_count - 1].condition = A64_CONDITION_LE;
        }
        return;
    }
    case vir::Op::Select: {
        int cc = a64_vir_condition_flags_get(L, in);

        if (in->type == vir::Type::F32 || in->type == vir::Type::F64)
            a64_record_emit_word(
                e,
                0x1e200c00u | static_cast<unsigned>(d) << 22 |
                    static_cast<unsigned>(a64_vir_operand_float_register(L, 2))
                        << 16 |
                    static_cast<unsigned>(cc) << 12 |
                    static_cast<unsigned>(a64_vir_operand_float_register(L, 1))
                        << 5 |
                    static_cast<unsigned>(vd));
        else
            a64_record_emit_three_registers_shifted(
                e, A64_OP_CSEL, x, rd,
                a64_vir_operand_general_register(L, 1, R_X16),
                a64_vir_operand_general_register(L, 2, R_X17), 0, 0),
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
                static_cast<unsigned>(a64_vir_operand_float_register(L, 1))
                    << 16 |
                static_cast<unsigned>(a64_vir_operand_float_register(L, 0))
                    << 5 |
                static_cast<unsigned>(vd));
        return;
    }
    case vir::Op::
        Fma: /* fmadd, fmsub (the product negated), fnmsub (the addend), fnmadd (both) */
        a64_record_emit_word(
            e,
            0x1f000000u | static_cast<unsigned>(d) << 22 |
                static_cast<unsigned>((in->flags & vir::VIR_INSN_FLAG_NEGC) !=
                                      0)
                    << 21 |
                static_cast<unsigned>(a64_vir_operand_float_register(L, 1))
                    << 16 |
                static_cast<unsigned>(!(in->flags & vir::VIR_INSN_FLAG_NEGP) !=
                                      !(in->flags & vir::VIR_INSN_FLAG_NEGC))
                    << 15 |
                static_cast<unsigned>(a64_vir_operand_float_register(L, 2))
                    << 10 |
                static_cast<unsigned>(a64_vir_operand_float_register(L, 0))
                    << 5 |
                static_cast<unsigned>(vd));
        return;
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt: {
        uint32_t op;
        if (in->op == vir::Op::Fneg) {
            op = 0x1e214000u;
        } else if (in->op == vir::Op::Fabs) {
            op = 0x1e20c000u;
        } else {
            op = 0x1e21c000u;
        }

        a64_record_emit_word(
            e, op | static_cast<unsigned>(d) << 22 |
                   static_cast<unsigned>(a64_vir_operand_float_register(L, 0))
                       << 5 |
                   static_cast<unsigned>(vd));
        return;
    }
    case vir::Op::Fext:
        a64_record_emit_word(
            e, 0x1e22c000u |
                   static_cast<unsigned>(a64_vir_operand_float_register(L, 0))
                       << 5 |
                   static_cast<unsigned>(vd));
        return;
    case vir::Op::Ftrunc:
        a64_record_emit_word(
            e, 0x1e624000u |
                   static_cast<unsigned>(a64_vir_operand_float_register(L, 0))
                       << 5 |
                   static_cast<unsigned>(vd));
        return;
    case vir::Op::Hext: /* fmov s, w; fcvt s|d, h */
        a64_record_emit_word(
            e, 0x1e270000u |
                   static_cast<unsigned>(
                       a64_vir_operand_general_register(L, 0, R_X16))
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
                   static_cast<unsigned>(a64_vir_operand_float_register(L, 0))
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
                       a64_vir_operand_general_register(L, 0, R_X16))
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
                   static_cast<unsigned>(a64_vir_operand_float_register(L, 0))
                       << 5 |
                   static_cast<unsigned>(rd));
        return;
    case vir::Op::Bitcast:
        if (in->type == vir::Type::F32 || in->type == vir::Type::F64)
            a64_record_emit_word(
                e, a64_word_fmov_to_vector(
                       d, vd, a64_vir_operand_general_register(L, 0, R_X16)));
        else
            a64_record_emit_word(
                e, a64_word_fmov_from_vector(
                       x, rd, a64_vir_operand_float_register(L, 0)));
        return;
    case vir::Op::Load:
        a64_vir_load_lower(L, i, in, res);
        return;
    case vir::Op::Store:
        a64_vir_store_lower(L, in);
        return;
    case vir::Op::Memcpy:
    case vir::Op::Memset:
        a64_vir_memory_block_lower(L, in);
        return;
    case vir::Op::Aload: /* ldar: sequentially consistent with stlr */
        a64_record_emit_word(
            e, 0x08dffc00u |
                   static_cast<unsigned>(VIR_INSN_FLAG_WIDTH_LOG2(in->flags))
                       << 30 |
                   static_cast<unsigned>(
                       a64_vir_operand_general_register(L, 0, R_X16))
                       << 5 |
                   static_cast<unsigned>(rd));
        return;
    case vir::Op::Astore: {
        int p = a64_vir_operand_general_register(L, 0, R_X16),
            v = a64_vir_operand_general_register(L, 1, R_X17);

        a64_record_emit_word(
            e, 0x089ffc00u |
                   static_cast<unsigned>(VIR_INSN_FLAG_WIDTH_LOG2(in->flags))
                       << 30 |
                   static_cast<unsigned>(p) << 5 | static_cast<unsigned>(v));
        return;
    }
    case vir::Op::
        Axchg: /* swpal, ldaddal, or the ldaxr/stlxr loops (at_swp, at_ldop) */
    case vir::Op::Axadd:
        codegen::a64_vir_exchange_lower(L, in, res);
        return;
    case vir::Op::
        Acas: /* casal, or the ldaxr/stlxr loop (the direct emitter's at_cas) */
        codegen::a64_vir_compare_and_swap_lower(L, in, res);
        return;
    case vir::Op::Afence:
        a64_record_emit_word(e, 0xd5033bbfu); /* dmb ish */
        return;
    case vir::Op::Barrier:
        return;
    case vir::Op::Asm:
    case vir::Op::Asmgoto:
        codegen::a64_vir_asm_lower(L, b, in, res);
        return;
    case vir::Op::
        Alloca: { /* sp -= the size rounded up to 16; the address above the outgoing arguments */
        int n = a64_vir_operand_general_register(L, 0, R_X16);
        a64_record *k;

        a64_record_emit_immediate(e, A64_OP_ADDI, 1, R_X16, n, 15);
        a64_record_emit_immediate(e, A64_OP_ANDI, 1, R_X16, R_X16, -16);
        a64_record_emit_three_registers(e, A64_OP_SUB, 1, SP, SP, R_X16);
        if (e->is_reachable) {
            k = a64_record_emit(e, A64_OP_ADDI);
            k->size = 1, k->rd = static_cast<uint8_t>(rd), k->rn = SP,
            k->immediate = 0, k->condition = 0xee; /* + outgoing area */
        }
        return;
    }
    case vir::Op::Frameaddr:
    case vir::Op::
        Retaddr: { /* x29, then the frame records' chain a levels up (the direct emitter's) */
        a64_record_emit_move(e, 1, rd, R_FP);
        if (in->a <= 4) {
            for (uint32_t k = 0; k < in->a; k++)
                a64_record_emit_memory(e, A64_OP_LD, 3, 0, rd, rd, 0);
        } else {
            uint32_t loop = a64_label_new(e);

            a64_record_emit_move_immediate(e, 0, R_X16, in->a);
            a64_label_define_forced(e, loop);
            a64_record_emit_memory(e, A64_OP_LD, 3, 0, rd, rd, 0);
            a64_record_emit_immediate(e, A64_OP_SUBI, 0, R_X16, R_X16, 1);
            a64_branch_compare_zero_emit(e, true, 0, R_X16, loop);
        }
        if (in->op == vir::Op::Retaddr)
            a64_record_emit_memory(e, A64_OP_LD, 3, 0, rd, rd, 8);
        return;
    }
    case vir::Op::Setjmp: { /* buf: x29, the resume address, sp (as clang) */
        int p = a64_vir_operand_general_register(L, 0, R_X16);
        uint32_t resume = a64_label_new(e), done = a64_label_new(e);
        a64_record *k;

        a64_record_emit_memory(e, A64_OP_ST, 3, 0, R_FP, p, 0);
        if (e->is_reachable) {
            k = a64_record_emit(e, A64_OP_ADR);
            k->rd = R_X17;
            k->label = resume;
        }
        e->label_reference_counts[resume]++;
        e->label_reference_counts[resume] |= CODEGEN_LABEL_EXTERNAL;
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, R_X17, p, 8);
        a64_record_emit_move(e, 1, R_X17, SP);
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, R_X17, p, 16);
        a64_record_emit_move_immediate(e, 0, 0, 0);
        a64_jump_emit(e, done);
        a64_label_define_forced(e, resume);
        a64_record_emit_move_immediate(e, 0, 0, 1);
        a64_label_define_forced(e, done);
        return;
    }
    case vir::Op::Longjmp: {
        int p = a64_vir_operand_general_register(L, 0, R_X16);

        a64_record_emit_memory(e, A64_OP_LD, 3, 0, R_X17, p, 8);
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, R_X16, p, 16);
        if (p != R_X16)
            a64_record_emit_memory(e, A64_OP_LD, 3, 0, R_FP, p, 0);
        else
            a64_vir_fail(L, VIRBUILD_FAILURE(longjmp));
        a64_record_emit_move(e, 1, SP, R_X16);
        a64_record_emit(e, A64_OP_BR)->rn = R_X17;
        e->is_reachable = false;
        return;
    }
    case vir::Op::Tlsaddr: { /* local-exec, initial-exec, TLSDESC (A64_TLS_*) */
        /* (3: Darwin's TLV thunk, A64_OP_TLV's condition 0) */
        static std::array<const uint8_t, 4> models = {
            A64_TLS_LOCAL_EXEC, A64_TLS_INITIAL_EXEC, A64_TLS_DESCRIPTOR, 0};
        a64_record *t = a64_record_emit(e, A64_OP_TLV);

        if (in->b >= 2)
            e->has_calls =
                true; /* (the TLSDESC call or the thunk's writes lr) */
        t->reference = in->a;
        t->condition = models[in->b];
        codegen_reference_note(e, in->a);
        if (rd != 0)
            a64_record_emit_move(e, 1, rd, 0);
        return;
    }
    case vir::Op::Stacksave:
        a64_record_emit_move(e, 1, rd, SP);
        return;
    case vir::Op::Stackrestore:
        a64_record_emit_move(e, 1, SP,
                             a64_vir_operand_general_register(L, 0, R_X16));
        return;
    case vir::Op::Call:
        a64_vir_call_lower(L, b, i, in);
        return;
    case vir::Op::
        VaStart: { /* Apple's: the first unnamed argument, after the named ones on the stack */
        a64_vir_argument none;
        int32_t stk;
        codegen_lvalue l = a64_vir_address_get(L, in->flags, R_X16);
        int t;
        if (l.kind == CODEGEN_LVALUE_REGISTER && l.register_number == R_X16) {
            t = R_X17;
        } else {
            t = R_X16;
        }

        if (!CODEGEN_IS_DARWIN(e->compile_context)) {
            if (l.kind == CODEGEN_LVALUE_SYMBOL) {
                a64_reference_address_emit(e, R_X17, l.reference, l.offset);
                l = VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_REGISTER,
                                .register_number = R_X17);
                t = R_X16;
            }
            int lb;
            if (l.kind == CODEGEN_LVALUE_FRAME) {
                lb = A64_REGISTER_FRAME;
            } else {
                lb = static_cast<int>(l.register_number);
            }
            a64::vir_va_list_initialise(e, lb, l.offset, t);
            return;
        }
        a64_vir_arguments_assign(true, &f->extra[f->signature],
                                 common::vspan(&none, 0), &stk);
        if (l.kind == CODEGEN_LVALUE_SYMBOL) {
            a64_reference_address_emit(e, R_X17, l.reference, l.offset);
            l = VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_REGISTER,
                            .register_number = R_X17);
        }
        a64_record_emit_immediate(e, A64_OP_ADDI, 1, t, R_FP,
                                  16 + ((stk + 7) & ~7));
        int base;
        if (l.kind == CODEGEN_LVALUE_FRAME) {
            base = A64_REGISTER_FRAME;
        } else {
            base = static_cast<int>(l.register_number);
        }
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, t, base, l.offset);
        return;
    }
    case vir::Op::Br: {
        uint32_t g = L->allocation
                         ->edge_indices[L->allocation->slot_offsets[b]],
                 t = a64_vir_block_chase(L, in->a);

        if (g != VIR_BLOCK_NONE && L->allocation->edge[g].count)
            a64_vir_edge_moves_emit(L, g);
        a64_vir_goto_emit(L, b, t);
        return;
    }
    case vir::Op::
        Brif: { /* the jump that remains goes to what follows: the next block or the first edge's moves */
        a64_vir_condition cc = a64_vir_branch_condition_get(L, in);
        bool tp = a64_vir_edge_is_plain(L, b, 0),
             fp = a64_vir_edge_is_plain(L, b, 1);

        if (tp && fp) {
            uint32_t t = a64_vir_block_chase(L, in->b),
                     el = a64_vir_block_label(L, a64_vir_block_chase(L, in->c));

            if (t == a64_vir_block_fallthrough(L)) {
                a64_vir_branch_conditional_emit(e, cc, true, el);
                a64_jump_emit(e, a64_vir_block_label(L, t));
            } else {
                a64_vir_branch_conditional_emit(e, cc, false,
                                                a64_vir_block_label(L, t));
                a64_vir_goto_emit(L, b, a64_vir_block_chase(L, in->c));
            }
        } else if (fp) {
            a64_vir_branch_conditional_emit(
                e, cc, true,
                a64_vir_block_label(L, a64_vir_block_chase(L, in->c)));
            a64_jump_emit(e, a64_vir_successor_label(L, b, 0, in->b));
        } else {
            uint32_t el = a64_vir_successor_label(L, b, 1, in->c),
                     tl = a64_vir_successor_label(L, b, 0, in->b);

            a64_vir_branch_conditional_emit(e, cc, false, tl);
            a64_jump_emit(e, el);
        }
        return;
    }
    case vir::Op::
        Ibr: /* br; then each &&label's name, the edge's moves and a jump to it */
        codegen::a64_vir_indirect_branch_lower(L, b, in);
        return;
    case vir::Op::Switch:
        a64_vir_switch_lower(L, b, in);
        return;
    case vir::Op::Ret:
        a64_vir_return_lower(L);
        return;
    case vir::Op::Trap:
        a64_record_emit(e, A64_OP_BRK)->immediate = 1;
        e->is_reachable = false;
        return;
    case vir::Op::Hint:
        a64_record_emit(e, A64_OP_WORD)->immediate = in->a;
        return;
    case vir::Op::Fpcontrol:
        a64_record_emit(e, A64_OP_WORD)->immediate =
            0xd53b4400 | static_cast<unsigned>(rd); /* mrs xd, FPCR */
        return;
    case vir::Op::Debugtrap:
        a64_record_emit(e, A64_OP_BRK)->immediate = in->a & 0xffff;
        return;
    /* exceptions (SPEC-vir.md 8.8): the call between two labels for the call-site table; the
       unwind edge carries no moves (the allocator keeps what a pad uses in callee-saved registers
       or slots, as across any call), the normal edge is a branch's */
    case vir::Op::Invoke: {
        uint32_t n = f->extra[in->c], normal = f->extra[in->c + 1 + n],
                 unwind = f->extra[in->c + 2 + n];

        if (!e->eh_function || !a64_vir_edge_is_plain(L, b, 1)) {
            snprintf(L->context->vir_builder->failure_detail,
                     sizeof L->context->vir_builder->failure_detail,
                     "moves on the unwind edge of b%u", b);
            a64_vir_fail(L, VIRBUILD_FAILURE(exceptions_lowering));
        }
        uint32_t site = a64_eh_site_begin(
            e,
            a64_eh_pad_node(e, L->labels[unwind],
                            codegen_eh_vir_action(e, &e->eh_lsda, f, unwind)));

        a64_vir_call_lower(L, b, i, in);
        a64_eh_call_end(e, site);
        /* (a result in several registers: its projections at the normal block's start read them,
           so that edge must not move anything first) */
        if (in->type == vir::Type::Multi && !a64_vir_edge_is_plain(L, b, 0)) {
            snprintf(L->context->vir_builder->failure_detail,
                     sizeof L->context->vir_builder->failure_detail,
                     "moves on the normal edge of b%u, a result in several "
                     "registers",
                     b);
            a64_vir_fail(L, VIRBUILD_FAILURE(exceptions_lowering));
        }
        if (res !=
            vir::
                VIR_REGISTER_NONE) { /* the result from x0 or v0 (on the normal path only) */
            if (a64_vir_register_is_float(res)) {
                if (vd != 0)
                    a64_record_emit_word(
                        e,
                        (d ? 0x1e604000u : 0x1e204000u) |
                            static_cast<unsigned>(vd)); /* fmov d/s vd, d/s0 */
            } else if (rd != 0)
                a64_record_emit_move(e, 1, rd, 0);
        }
        /* (spilled at its definition: stored here, on the normal path, not after the branch) */
        if (res != vir::VIR_REGISTER_NONE &&
            L->allocation->slot[i] != VIR_BLOCK_NONE &&
            L->allocation->spill_defined[i])
            a64_vir_register_spill(L, res, L->allocation->slot[i], R_X16);
        if (a64_vir_edge_is_plain(L, b, 0))
            a64_vir_goto_emit(L, b, a64_vir_block_chase(L, normal));
        else
            a64_jump_emit(e, a64_vir_successor_label(L, b, 0, normal));
        return;
    }
    case vir::Op::
        Landingpad: /* (its label is the block's: entered with x0 the exception, x1 the selector) */
        return;
    case vir::Op::Proj:
        if (f->insns[in->a].op == vir::Op::Call ||
            f->insns[in->a].op == vir::Op::Invoke) {
            /* (the allocator put it in its result register: x0-x3 or v0-v3) */
            if (res != vir::VIR_REGISTER_NONE &&
                !a64_vir_register_is_float(res) &&
                rd != static_cast<int>(in->b))
                a64_record_emit_move(e, 1, rd, static_cast<int>(in->b));
            return;
        }
        if (f->insns[in->a].op == vir::Op::Asm) { /* (in its fixed register) */
            uint8_t r =
                codegen::vir_asm_output_register(f, &f->insns[in->a], in->b);

            if (res != vir::VIR_REGISTER_NONE)
                codegen::a64_vir_register_copy(L, res, r);
            return;
        }
        if (f->insns[in->a].op != vir::Op::Landingpad || in->b > 1)
            a64_vir_fail(L, VIRBUILD_FAILURE(exceptions_lowering));
        /* (the allocator put it in x0, the exception, or x1, the selector) */
        if (res != vir::VIR_REGISTER_NONE && rd != static_cast<int>(in->b))
            a64_record_emit_move(e, 1, rd, static_cast<int>(in->b));
        return;
    case vir::Op::Ehtypeid: /* the type's index in the function's type table */
        a64_record_emit_move_immediate(
            e, 0, rd,
            static_cast<int64_t>(codegen_eh_type_index(
                e, &e->eh_lsda, CODEGEN_REFERENCE_INDEX(in->a))));
        return;
    case vir::Op::Resume: { /* _Unwind_Resume(exception) */
        cc::Context *c = e->compile_context;
        int r = a64_vir_operand_general_register(L, 0, R_X16);
        uint32_t ref =
            CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, c->eh_resume_sym);

        if (!c->eh_resume_sym)
            a64_vir_fail(L, VIRBUILD_FAILURE(exceptions_lowering));
        if (r != 0)
            a64_record_emit_move(e, 1, 0, r);
        e->has_calls = true;
        codegen_reference_note(e, ref);
        /* (a call site without a pad: C++'s personality routine terminates at an address in none) */
        uint32_t site;
        if (e->eh_function) {
            site = a64_eh_site_begin(e, 0);
        } else {
            site = 0;
        }

        a64_record_emit(e, A64_OP_BL)->reference = ref;
        if (site)
            a64_eh_call_end(e, site);
        a64_record_emit(e, A64_OP_BRK)->immediate = 1;
        e->is_reachable = false;
        return;
    }
    default: {
        const char *selected_2;
        if (vir::opcode_info(in->op).name) {
            selected_2 = vir::opcode_info(in->op).name;
        } else {
            selected_2 = "?";
        }
        snprintf(L->context->vir_builder->failure_detail,
                 sizeof L->context->vir_builder->failure_detail, "%s",
                 selected_2);
        a64_vir_fail(L, VIRBUILD_FAILURE(unsupported_instruction));
    }
    }
}
