/* x86-64 lowering of VIR: one instruction. */
#include <array>
#include <bit>

#include "lowering-internal.h"
#include "common/fail.h"

/* whether signature sig puts a 32- or 64-byte vector in a register: among its
   arguments, or (result) as its result */
static bool x64_vir_passes_wide(const vir::Function *f, uint32_t sig,
                                bool result)
{
    uint32_t first = 0, count = 1;
    if (!result)
        first = 1, count = VIR_SIGNATURE_GROUP_COUNT(f->extra[sig]);
    for (uint32_t k = first; k < first + count; k++) {
        uint32_t w0 = f->extra[sig + 1 + 2 * k];
        if (VIR_GROUP_KIND(w0) == vir::VIR_GROUP_REG &&
            VIR_GROUP_CLASS(w0, 0) >= vir::VIR_CLASS_V256)
            return true;
    }
    return false;
}

/* Carry a folded load address through its comparison or endian conversion. */
static void x64_vir_load_address(x64_vir_context *L, uint32_t value, int reg)
{
    if (L->memory_value == value) {
        L->memory_value = 0;
        return;
    }
    codegen_lvalue at = x64_vir_memory_operand(L, value, reg);
    uint32_t reference;
    L->memory_base = x64_memory_base_register(L->context, &at, &reference);
    L->memory_offset = at.offset;
    L->memory_is_indexed = false;
    L->memory_shift = 0;
}

/* The instruction behind the add or sub v is the compare that asks for its carry or borrow
 * (the builder's carry placement puts it there): v is emitted as add or sub, not lea, and the
 * compare reads CF, set by a carry and by a borrow alike. */
static bool x64_vir_carry_follows(x64_vir_context *L, uint32_t b, uint32_t v)
{
    const vir::Function *f = L->function;
    const vir::Insn *i = &f->insns[v], *k;
    vir::Carry kind;

    if (!L->context->unit->options->optimize.carry_flags ||
        v + 1 >= f->blocks[b].first + f->blocks[b].insn_count ||
        (i->type != vir::Type::I32 && i->type != vir::Type::I64))
        return false;
    k = &f->insns[v + 1];
    if (k->op != vir::Op::Icmp || L->compare_memory_value == v + 1)
        return false;
    kind = vir::carry_compare_kind(i->op, v, i->a, i->b, k->flags & 15, k->a,
                                   k->b);
    if (kind == vir::Carry::None)
        return false;
    L->carry_value = v + 1;
    L->carry_is_set = kind == vir::Carry::Set;
    return true;
}

/* the carry compare v finds the flags of its add or sub: nothing emitted since wrote them */
static bool x64_vir_carry_flags_hold(x64_vir_context *L, uint32_t v)
{
    codegen_context *e = L->context;

    if (L->carry_value != v)
        return false;
    L->carry_value = 0;
    for (uint32_t k = L->carry_record + 1; k < e->x64_context->record_count;
         k++)
        if (x64_record_effects(e, &e->x64_context->records[k]).flags &
            (RECORD_EFFECT_WRITES_FLAGS | RECORD_EFFECT_BARRIER |
             RECORD_EFFECT_CALL))
            return false;
    return true;
}

/* ---- exceptions (SPEC-vir.md 8.8): the walker's table state (arch/x64/codegen/eh.cpp prints it) ---- */

/* the walker's node standing for landing pad b: b + 1 */
static uint32_t x64_vir_eh_pad_node(x64_vir_context *L, uint32_t b)
{
    return b + 1;
}

/* the mark of landing pad b (node from x64_vir_eh_pad_node), made on first use */
static uint32_t x64_vir_eh_pad_mark(x64_vir_context *L, uint32_t b,
                                    uint32_t node)
{
    walk_state *W = L->context->walk_state;

    (void)b;
    if (!W->eh_pad[node]) {
        W->eh_pad[node] = ++W->eh_marks;
        W->eh_action[node] =
            codegen_eh_vir_action(L->context, &W->eh_lsda, L->function, b);
    }
    return W->eh_pad[node];
}

/* the pad's mark, before any edit of the block: the unwinder enters here, rax the exception, rdx the selector */
VPRIV void x64_vir_landing_pad_enter(x64_vir_context *L, uint32_t b)
{
    x64_record_emit(L->context, X64_OP_EHMARK)->label =
        x64_vir_eh_pad_mark(L, b, x64_vir_eh_pad_node(L, b));
}

static uint32_t x64_vir_eh_site_begin(x64_vir_context *L, const vir::Insn *in)
{
    walk_state *W = L->context->walk_state;
    const vir::Function *f = L->function;
    uint32_t unwind = f->extra[in->c + 2 + f->extra[in->c]];

    uint32_t node = x64_vir_eh_pad_node(L, unwind), k = x64_eh_site_new(W);

    x64_vir_eh_pad_mark(L, unwind, node);
    W->eh_sites[k].node = node;
    W->eh_sites[k].begin = ++W->eh_marks;
    x64_record_emit(L->context, X64_OP_EHMARK)->label = W->eh_sites[k].begin;
    return k + 1;
}

static void x64_vir_eh_site_end(x64_vir_context *L, uint32_t site)
{
    walk_state *W = L->context->walk_state;

    W->eh_sites[site - 1].end = ++W->eh_marks;
    x64_record_emit(L->context, X64_OP_EHMARK)->label =
        W->eh_sites[site - 1].end;
}

/* after an invoke's call: its result where it goes, then the normal edge (the unwind edge has no moves) */
static void x64_vir_invoke_finish(x64_vir_context *L, uint32_t b,
                                  const vir::Insn *in, uint8_t res, int d)
{
    const vir::Function *f = L->function;
    uint32_t normal = f->extra[in->c + 1 + f->extra[in->c]];
    uint32_t g =
        L->allocation->edge_indices[L->allocation->slot_offsets[b] + 1];

    if (g != VIR_BLOCK_NONE && L->allocation->edge[g].count) {
        uint32_t unwind = f->extra[in->c + 2 + f->extra[in->c]];
        snprintf(L->context->vir_builder->failure_detail,
                 sizeof L->context->vir_builder->failure_detail,
                 "unwind-edge count=%u preds=%u", L->allocation->edge[g].count,
                 f->blocks[unwind].predecessor_count);
        x64_vir_fail(L, VIRBUILD_FAILURE(exceptions_lowering));
    }
    if (in->type == vir::Type::Multi) {
        uint32_t g0 =
            L->allocation->edge_indices[L->allocation->slot_offsets[b]];
        if (g0 != VIR_BLOCK_NONE && L->allocation->edge[g0].count) {
            snprintf(L->context->vir_builder->failure_detail,
                     sizeof L->context->vir_builder->failure_detail,
                     "invoke-multi-edge");
            x64_vir_fail(L, VIRBUILD_FAILURE(exceptions_lowering));
        }
    }
    if (res !=
        vir::
            VIR_REGISTER_NONE) { /* the result from rax or xmm0 (on the normal path only) */
        int from = RAX;

        if (vir::register_class(in->type))
            from = XMM0;
        if (d != from)
            x64_mov(L->context, d, from);
    }
    /* (spilled at its definition: stored here, on the normal path, not after the branch) */
    auto v = static_cast<uint32_t>(in - f->insns);

    if (res != vir::VIR_REGISTER_NONE &&
        L->allocation->slot[v] != VIR_BLOCK_NONE &&
        L->allocation->spill_defined[v])
        x64_vir_slot_access(L, false, res, L->allocation->slot[v]);
    x64_vir_edge_emit(L, b, 0);
    x64_vir_goto_emit(L, b, normal);
}

namespace
{

/* an asm barrier's instruction (vir::BarrierKind) */
void x64_vir_barrier_text(x64_vir_context *L, vir::BarrierKind kind)
{
    switch (kind) {
    case vir::BarrierKind::Int3:
        x64_vir_text_append(L, "\tint3\n");
        break;
    case vir::BarrierKind::Ud2:
        x64_vir_text_append(L, "\tud2\n");
        break;
    case vir::BarrierKind::Pause:
        x64_vir_text_append(L, "\tpause\n");
        break;
    case vir::BarrierKind::Nop:
        x64_vir_text_append(L, "\tnop\n");
        break;
    default:
        break;
    }
}

} // namespace
namespace codegen
{
/* frameaddr, retaddr: rbp followed level times (a loop past 4), then the return address above
   it (x64_frame's sequence; the frame keeps rbp) */
static void x64_vir_frame_lower(x64_vir_context *L, const vir::Insn *i, int d)
{
    codegen_context *e = L->context;
    uint32_t level = i->a;
    codegen_lvalue l = {.kind = CODEGEN_LVALUE_REGISTER,
                        .register_number = static_cast<uint8_t>(d)};

    if (d == L->general_temporary)
        return; /* (no result) */
    x64_mov(e, d, RBP);
    if (level <= 4) {
        for (uint32_t k = 0; k < level; k++)
            x64_record_emit_memory(e, X64_OP_LD, 8, d, &l, false);
    } else {
        int count = L->general_temporary;
        uint32_t loop = virbuild_walk_label_new(e);
        record *j;

        x64_record_emit_move_immediate(e, count, level);
        x64_label(e, loop);
        x64_record_emit_memory(e, X64_OP_LD, 8, d, &l, false);
        x64_record_emit_three_registers(e, X64_OP_SUBI, 4, count, count,
                                        X64_REGISTER_NONE)
            ->immediate = 1;
        j = x64_record_emit(e, X64_OP_JCC);
        j->condition = X64_CONDITION_NE;
        j->label = loop;
    }
    if (i->op == vir::Op::Retaddr) {
        l.offset = 8;
        x64_record_emit_memory(e, X64_OP_LD, 8, d, &l, false);
    } else if (!level && CODEGEN_IS_WIN64(e->compile_context)) {
        /* Windows: the establisher frame (rbp less the save area, as clang's
           llvm.frameaddress), which MinGW's setjmp hands UCRT's unwinding longjmp */
        x64_record_emit_three_registers(e, X64_OP_FRAMEADDR, 8, d,
                                        X64_REGISTER_NONE, X64_REGISTER_NONE);
    }
}

/* setjmp: rbp, the resume address and rsp to the buffer at a (x64_setjmp's layout); 0 in d,
   1 when longjmp comes back (every register then lost: the allocator saved what lives) */
static void x64_vir_setjmp_lower(x64_vir_context *L, int a, int d)
{
    codegen_context *e = L->context;
    uint32_t resume = virbuild_walk_label_new(e),
             done = virbuild_walk_label_new(e);
    codegen_lvalue b0 = {.kind = CODEGEN_LVALUE_REGISTER,
                         .register_number = static_cast<uint8_t>(a)},
                   b1 = b0, b2 = b0;
    record *r;

    b1.offset = 8, b2.offset = 16;
    x64_record_emit_memory(e, X64_OP_ST, 8, RBP, &b0, false);
    r = x64_record_emit(e, X64_OP_LEAL);
    r->registers[0] = static_cast<uint8_t>(L->general_temporary);
    r->label = resume;
    x64_record_emit_memory(e, X64_OP_ST, 8, L->general_temporary, &b1, false);
    x64_record_emit_memory(e, X64_OP_ST, 8, RSP, &b2, false);
    x64_record_emit_move_immediate(e, d, 0);
    x64_jump(e, done);
    x64_label(e, resume);
    x64_record_emit(e, X64_OP_RESUME_FRAME);
    x64_record_emit_move_immediate(e, d, 1);
    x64_label(e, done);
}
} // namespace codegen

namespace
{
/* a result in st(0) (and st(1)) is xmm0 (and xmm1) in VIR (vir::GROUP_X87):
   moved between them through the stack below rsp, after the call or before
   the return */
void x64_vir_x87_result_move(x64_vir_context *L, uint32_t signature,
                             bool to_x87)
{
    uint32_t w0 = L->function->extra[signature + 1];
    if (VIR_GROUP_KIND(w0) != vir::VIR_GROUP_REG ||
        !(VIR_GROUP_FLAGS(w0) & vir::GROUP_X87))
        return;
    static const char *const text[2][2] = {
        {"\tsubq\t$16, %rsp\n\tfstpt\t(%rsp)\n\tmovups\t(%rsp), "
         "%xmm0\n\taddq\t$16, %rsp\n",
         "\tsubq\t$32, %rsp\n\tfstpt\t(%rsp)\n\tfstpt\t16(%rsp)\n"
         "\tmovups\t(%rsp), %xmm0\n\tmovups\t16(%rsp), %xmm1\n"
         "\taddq\t$32, %rsp\n"},
        {"\tsubq\t$16, %rsp\n\tmovups\t%xmm0, (%rsp)\n\tfldt\t(%rsp)\n"
         "\taddq\t$16, %rsp\n",
         "\tsubq\t$32, %rsp\n\tmovups\t%xmm0, (%rsp)\n"
         "\tmovups\t%xmm1, 16(%rsp)\n\tfldt\t16(%rsp)\n\tfldt\t(%rsp)\n"
         "\taddq\t$32, %rsp\n"}};
    int pieces = 0;
    if (VIR_GROUP_PIECE_COUNT(w0) == 2)
        pieces = 1;
    int direction = 0;
    if (to_x87)
        direction = 1;
    x64_vir_text_append(L, text[direction][pieces]);
}

/* the memory operand (r) */
codegen_lvalue x64_vir_x87_at(int r, int64_t offset)
{
    return VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_REGISTER,
                       .register_number = static_cast<uint8_t>(r),
                       .offset = static_cast<uint32_t>(offset), .align = 16);
}

/* an x87 instruction (SPEC-vir.md 7.6.3): its operands loaded from and its
   result stored to the objects at a and b, as the direct emitter's
   (arch/x64/codegen/fp.cpp); the x87 stack is empty before and after */
void x64_vir_x87_lower(x64_vir_context *L, const vir::Insn *i, int d, int a,
                       int b)
{
    codegen_context *e = L->context;
    codegen_lvalue ma = x64_vir_x87_at(a, 0), mb = x64_vir_x87_at(b, 0);
    int t = L->general_temporary;

    switch (vir::x87_code(i->c)) {
    case vir::X87Op::Add:
    case vir::X87Op::Subtract:
    case vir::X87Op::Multiply:
    case vir::X87Op::Divide: {
        static std::array<const int, 4> xf = {X64_X87_ADD, X64_X87_SUB,
                                              X64_X87_MUL, X64_X87_DIV};
        x64_x87(e, X64_X87_LDT, &ma, 10);
        x64_x87(e, X64_X87_LDT, &mb, 10);
        x64_x87(e, xf[std::to_underlying(vir::x87_code(i->c))], nullptr, 0);
        x64_x87(e, X64_X87_STPT, &ma, 10);
        return;
    }
    case vir::X87Op::Negate:
    case vir::X87Op::SquareRoot: {
        int op = X64_X87_CHS;
        if (vir::x87_code(i->c) == vir::X87Op::SquareRoot)
            op = X64_X87_SQRT;
        x64_x87(e, X64_X87_LDT, &mb, 10);
        x64_x87(e, op, nullptr, 0);
        x64_x87(e, X64_X87_STPT, &ma, 10);
        return;
    }
    case vir::X87Op::FromFloat: {
        int width = x64_vir_type_size(L->function->insns[i->b].type);
        x64_record_emit_memory(e, X64_OP_ST, width, b, &ma, false);
        x64_x87(e, X64_X87_LD, &ma, width);
        x64_x87(e, X64_X87_STPT, &ma, 10);
        return;
    }
    case vir::X87Op::FromInt:
        x64_record_emit_memory(e, X64_OP_ST, 8, b, &ma, false);
        x64_x87(e, X64_X87_ILD, &ma, 8);
        x64_x87(e, X64_X87_STPT, &ma, 10);
        return;
    case vir::X87Op::ToFloat: {
        int width = x64_vir_type_size(i->type);
        x64_x87(e, X64_X87_LDT, &ma, 10);
        x64_x87(e, X64_X87_STP, &mb, width);
        x64_record_emit_memory(e, X64_OP_LD, width, d, &mb, false);
        return;
    }
    case vir::X87Op::ToInt: {
        /* truncation: the control word's rounding set to zero around fistp
           (the scratch: the control word at 0, the changed one at 2, the
           integer at 8) */
        codegen_lvalue changed = x64_vir_x87_at(b, 2),
                       integer = x64_vir_x87_at(b, 8);
        x64_x87(e, X64_X87_STCW, &mb, 2);
        x64_record_emit_memory(e, X64_OP_LD, 2, t, &mb, false);
        x64_record_emit_three_registers(e, X64_OP_ORI, 4, t, t,
                                        X64_REGISTER_NONE)
            ->immediate = 0xc00;
        x64_record_emit_memory(e, X64_OP_ST, 2, t, &changed, false);
        x64_x87(e, X64_X87_LDCW, &changed, 2);
        x64_x87(e, X64_X87_LDT, &ma, 10);
        int width = static_cast<int>(vir::x87_condition(i->c));
        x64_x87(e, X64_X87_ISTP, &integer, width);
        x64_x87(e, X64_X87_LDCW, &mb, 2);
        x64_record_emit_memory(e, X64_OP_LD, width, d, &integer, false);
        return;
    }
    case vir::X87Op::Compare:
    case vir::X87Op::Test: {
        /* fucomip compares st0 with st1: st0 is the left of the comparison
           (a < b is b > a: "above" is false for NaN) */
        unsigned cc = vir::x87_condition(i->c);
        bool swap = cc == 2 || cc == 3;
        if (vir::x87_code(i->c) == vir::X87Op::Test) {
            cc = 1;
            x64_x87(e, X64_X87_LDZ, nullptr, 0);
            x64_x87(e, X64_X87_LDT, &ma, 10);
        } else if (swap) {
            x64_x87(e, X64_X87_LDT, &ma, 10);
            x64_x87(e, X64_X87_LDT, &mb, 10);
        } else {
            x64_x87(e, X64_X87_LDT, &mb, 10);
            x64_x87(e, X64_X87_LDT, &ma, 10);
        }
        x64_x87(e, X64_X87_UCOMIP, nullptr, 0);
        x64_x87(e, X64_X87_POP, nullptr, 0);
        if (cc < 2) {
            x64_record_emit_three_registers(
                e, X64_OP_FSETCC, 4, d, X64_REGISTER_NONE, X64_REGISTER_NONE)
                ->condition = static_cast<uint8_t>(cc);
            return;
        }
        uint8_t condition = X64_CONDITION_AE;
        if (cc == 6)
            condition = X64_CONDITION_P;
        else if (cc == 7)
            condition = X64_CONDITION_NE;
        else if (cc == 2 || cc == 4)
            condition = X64_CONDITION_A;
        x64_record_emit_three_registers(e, X64_OP_SETCC, 4, d,
                                        X64_REGISTER_NONE, X64_REGISTER_NONE)
            ->condition = condition;
        return;
    }
    }
    /* a code outside X87Op (a hand-written unit) */
    x64_vir_fail(L, VIRBUILD_FAILURE(unsupported_floating_type));
}
} // namespace

VPRIV void x64_vir_insn_lower(x64_vir_context *L, uint32_t b, uint32_t v,
                              const uint8_t *p, uint32_t n, uint8_t res)
{
    codegen_context *e = L->context;
    const vir::Insn *i = &L->function->insns[v];
    int d;
    if (res == vir::VIR_REGISTER_NONE) {
        if (vir::register_class(i->type)) {
            d = XMM0 + 14;
        } else {
            d = L->general_temporary;
        }
    } else {
        d = x64_vir_register_number(res);
    }
    int a = n ? x64_vir_register_number(p[0]) : X64_REGISTER_NONE,
        c = n > 1 ? x64_vir_register_number(p[1]) : X64_REGISTER_NONE;
    int sz = x64_vir_type_size(i->type);
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
    static const uint8_t alu[vir::op_count] = {
        [std::to_underlying(vir::Op::Add)] = X64_OP_ADD,
        [std::to_underlying(vir::Op::Ptradd)] = X64_OP_ADD,
        [std::to_underlying(vir::Op::Sub)] = X64_OP_SUB,
        [std::to_underlying(vir::Op::Psub)] = X64_OP_SUB,
        [std::to_underlying(vir::Op::Mul)] = X64_OP_IMUL,
        [std::to_underlying(vir::Op::And)] = X64_OP_AND,
        [std::to_underlying(vir::Op::Or)] = X64_OP_OR,
        [std::to_underlying(vir::Op::Xor)] = X64_OP_XOR,
        [std::to_underlying(vir::Op::Fadd)] = X64_OP_FADD,
        [std::to_underlying(vir::Op::Fsub)] = X64_OP_FSUB,
        [std::to_underlying(vir::Op::Fmul)] = X64_OP_FMUL,
        [std::to_underlying(vir::Op::Fdiv)] = X64_OP_FDIV};
    if (L->load_op && L->load_op == v) {
        L->load_op = 0;
        /* the operand that is not the folded load */
        int other = a;

        if (i->a == v - 1)
            other = c;
        int into = d;

        if (d != other && (d == L->load_op_base || d == L->load_op_index))
            into = L->general_temporary;
        x64_mov(e, into, other);
        record *r = x64_record_emit_three_registers(e, X64_OP_ALUM, sz, into,
                                                    L->load_op_base, into);
        r->registers[3] = static_cast<uint8_t>(L->load_op_index);
        r->shift = L->load_op_shift;
        r->offset = static_cast<int32_t>(L->load_op_offset);
        r->condition = alu[std::to_underlying(i->op)];
        if (into != d)
            x64_mov(e, d, into);
        return;
    }
    if (L->test_value) {
        if (v < L->test_value)
            return;
        if (v == L->test_value) {
            record *r = x64_record_emit_three_registers(
                e, X64_OP_TESTM, L->test_size, X64_REGISTER_NONE,
                L->memory_base, X64_REGISTER_NONE);
            uint8_t selected;
            if (L->memory_is_indexed) {
                selected = static_cast<uint8_t>(L->memory_index);
            } else {
                selected = X64_REGISTER_NONE;
            }
            r->registers[3] = static_cast<uint8_t>(selected);
            r->shift = L->memory_shift;
            r->offset = static_cast<int32_t>(L->memory_offset);
            r->reference = static_cast<uint32_t>(L->test_immediate);
            if (i->op != vir::Op::Brif) {
                L->test_value = 0;
                L->compare_condition = v;
                L->compare_block = b;
                L->setcc_record = e->x64_context->record_count;
                if ((i->flags & 15)) {
                    x64_record_emit_three_registers(e, X64_OP_SETCC, 4, d,
                                                    X64_REGISTER_NONE,
                                                    X64_REGISTER_NONE)
                        ->condition = X64_CONDITION_NE;
                } else {
                    x64_record_emit_three_registers(e, X64_OP_SETCC, 4, d,
                                                    X64_REGISTER_NONE,
                                                    X64_REGISTER_NONE)
                        ->condition = X64_CONDITION_E;
                }
                return;
            }
        }
    }
    if (L->memory_skip == v) {
        L->memory_skip = 0;
        return;
    }
    if (L->scaled_skip == v) {
        L->scaled_skip = 0;
        return;
    }
    if (L->big_endian_value) {
        if (v < L->big_endian_value)
            return;
        if (v == L->big_endian_value) {
            codegen_lvalue at = {.kind = CODEGEN_LVALUE_REGISTER,
                                 .register_number =
                                     static_cast<uint8_t>(L->big_endian_base),
                                 .offset = L->big_endian_offset};
            if (L->big_endian_is_indexed) {
                record *r = x64_record_emit_three_registers(
                    e, X64_OP_LDX, L->big_endian_width, d, at.register_number,
                    X64_REGISTER_NONE);
                r->registers[3] = static_cast<uint8_t>(L->big_endian_index);
                r->shift = L->big_endian_shift;
                r->offset = static_cast<int32_t>(at.offset);
            } else
                x64_record_emit_memory(e, X64_OP_LD, L->big_endian_width, d,
                                       &at, false);
            x64_record_emit_three_registers(
                e, X64_OP_BSWAP, L->big_endian_width, d, d, X64_REGISTER_NONE);
            L->big_endian_value = 0;
            return;
        }
    }
    /* A single-use ordinary unsigned load, constant mask and zero test
	 * (a comparison or direct branch) can test memory. Preserve the address until
	 * the comparison; neither skipped definition may spill or have edits. */
    if (i->op == vir::Op::Load &&
        (i->type == vir::Type::I32 || i->type == vir::Type::I64) &&
        !(i->flags & (vir::VIR_INSN_FLAG_VOL | vir::VIR_INSN_FLAG_MS)) &&
        v + 2 <
            L->function->blocks[b].first + L->function->blocks[b].insn_count &&
        L->uses[v] == 1 && L->allocation->slot[v] == VIR_BLOCK_NONE) {
        const vir::Insn *mask = &L->function->insns[v + 1],
                        *cmp = &L->function->insns[v + 2];
        int64_t k, zero;
        if (mask->op == vir::Op::And && mask->type == i->type && mask->a == v &&
            x64_vir_value_immediate(L->function, mask->b, &k) &&
            L->uses[v + 1] == 1 &&
            L->allocation->slot[v + 1] == VIR_BLOCK_NONE && cmp->a == v + 1 &&
            (cmp->op == vir::Op::Brif ||
             (cmp->op == vir::Op::Icmp && (cmp->flags & 15) < 2 &&
              x64_vir_value_immediate(L->function, cmp->b, &zero) && !zero)) &&
            x64_vir_fold_edits_check(L, b, v + 1, X64_REGISTER_NONE) &&
            x64_vir_fold_edits_check(L, b, v + 2, X64_REGISTER_NONE)) {
            L->test_value = v + 2;
            L->test_size =
                static_cast<uint8_t>(1 << VIR_INSN_FLAG_WIDTH_LOG2(i->flags));
            L->test_immediate = k;
            x64_vir_load_address(L, i->a, a);
            return;
        }
    }
    /* Fold an adjacent private scalar load into its comparison. Narrow
	 * equality with a representable immediate needs no promotion bits. */
    if (i->op == vir::Op::Load &&
        (i->type == vir::Type::I32 || i->type == vir::Type::I64) &&
        !(i->flags & vir::VIR_INSN_FLAG_VOL) && L->uses[v] == 1 &&
        L->allocation->slot[v] == VIR_BLOCK_NONE &&
        v + 1 <
            L->function->blocks[b].first + L->function->blocks[b].insn_count &&
        x64_vir_fold_edits_check(L, b, v + 1, X64_REGISTER_NONE)) {
        const vir::Insn *next = &L->function->insns[v + 1];
        unsigned width = 1 << VIR_INSN_FLAG_WIDTH_LOG2(i->flags);
        int64_t k = 0;
        bool side = next->b == v, ok = false;
        bool narrow_unsigned = false;
        if (next->op == vir::Op::Icmp && (next->a == v || side)) {
            uint32_t other;
            if (side) {
                other = next->a;
            } else {
                other = next->b;
            }
            bool imm = x64_vir_value_immediate(L->function, other, &k);
            if (width == static_cast<unsigned>(x64_vir_type_size(i->type)))
                ok = !imm ||
                     (!side && (width == 4 || k == static_cast<int32_t>(k)));
            else if (!side && imm && (next->flags & 15) < 2) {
                int64_t lo;
                if ((i->flags & vir::VIR_INSN_FLAG_MS)) {
                    lo = -(INT64_C(1) << (width * 8 - 1));
                } else {
                    lo = 0;
                }
                int64_t hi =
                    (INT64_C(1)
                     << (width * 8 - !!(i->flags & vir::VIR_INSN_FLAG_MS))) -
                    1;
                ok = k >= lo && k <= hi;
            } else if (!(i->flags & vir::VIR_INSN_FLAG_MS) && width < 4 &&
                       (imm ? !side && k >= 0 && k < (INT64_C(1) << (width * 8))
                            : x64_vir_value_fits_unsigned(L->function, other,
                                                          width))) {
                /* a zero-extended byte or word against another such value or an
				 * immediate in its range: the compare of the narrow bytes, with the
				 * unsigned condition (the signed one on non-negative values is the same) */
                ok = true;
                narrow_unsigned = true;
            }
        }
        if (ok) {
            L->compare_memory_value = v + 1;
            L->compare_memory_unsigned = narrow_unsigned;
            L->compare_memory_size = static_cast<uint8_t>(width);
            L->compare_memory_side = side;
            x64_vir_load_address(L, i->a, a);
            return;
        }
    }
    if (i->op == vir::Op::Load) {
        uint32_t end;
        unsigned width = x64_vir_word_read_match(L, b, v, &end);
        if (width) {
            x64_vir_load_address(L, i->a, a);
            L->big_endian_value = end;
            L->big_endian_width = static_cast<uint8_t>(width);
            L->big_endian_base = L->memory_base;
            L->big_endian_offset = L->memory_offset;
            L->big_endian_is_indexed = L->memory_is_indexed;
            L->big_endian_index = L->memory_index;
            L->big_endian_shift = L->memory_shift;
            return;
        }
    }
    /* The walker also spells pointer arithmetic as add.i64 + i2p. The
	 * cast is an identity; keep both inputs until the immediate memory use. */
    if (i->op == vir::Op::Add || i->op == vir::Op::Ptradd) {
        uint32_t end;
        unsigned width = x64_vir_big_endian_address_match(L, b, v, &end);
        if (width) {
            L->big_endian_value = end;
            L->big_endian_width = static_cast<uint8_t>(width);
            L->big_endian_base = a;
            L->big_endian_offset = 0;
            L->big_endian_is_indexed = !x64_vir_value_immediate(
                L->function, i->b, &L->big_endian_offset);
            if (L->scaled_value == i->b) {
                L->big_endian_index = L->scaled_index;
            } else {
                L->big_endian_index = c;
            }
            if (L->scaled_value == i->b) {
                L->big_endian_shift = L->scaled_shift;
            } else {
                L->big_endian_shift = 0;
            }
            return;
        }
    }
    if (x64_vir_memory_cast_fold(L, b, v)) {
        L->memory_value = v + 1;
        L->memory_skip = v + 1;
        L->memory_base = a;
        L->memory_offset = 0;
        L->memory_is_indexed =
            !x64_vir_value_immediate(L->function, i->b, &L->memory_offset);
        if (L->scaled_value == i->b) {
            L->memory_index = L->scaled_index;
        } else {
            L->memory_index = c;
        }
        if (L->scaled_value == i->b) {
            L->memory_shift = L->scaled_shift;
        } else {
            L->memory_shift = 0;
        }
        return;
    }
    if (i->op == vir::Op::Mul && i->type == vir::Type::I32x4) {
        std::array<char, 600> text;
        snprintf(
            text.data(), sizeof text,
            "\tmovaps %%xmm%d, %%xmm14\n\tmovaps %%xmm%d, %%xmm15\n"
            "\tpsrldq $4, %%xmm14\n\tpsrldq $4, %%xmm15\n\tpmuludq %%xmm15, "
            "%%xmm14\n\tpshufd $8, %%xmm14, %%xmm14\n"
            "\tmovaps %%xmm%d, %%xmm15\n\tmovaps %%xmm%d, %%xmm%d\n\tpmuludq "
            "%%xmm15, %%xmm%d\n"
            "\tpshufd $8, %%xmm%d, %%xmm%d\n\tpunpckldq %%xmm14, %%xmm%d\n",
            a - XMM0, c - XMM0, c - XMM0, a - XMM0, d - XMM0, d - XMM0,
            d - XMM0, d - XMM0, d - XMM0);
        x64_vir_text_append(L, text.data());
        return;
    }
    /* Keep the unscaled signed index in the product's allocated register.
	 * The shared proof permits extending it before the hardware scale. */
    unsigned signed_scale;
    if (i->op == vir::Op::Shl && i->type == vir::Type::I32 &&
        (i->flags & vir::VIR_INSN_FLAG_NSW) &&
        vir::sign_extend_shift_match(L->function, v, &signed_scale) &&
        signed_scale <= 3 && L->uses[v] == 1 &&
        L->allocation->slot[v] == VIR_BLOCK_NONE &&
        v + 3 <
            L->function->blocks[b].first + L->function->blocks[b].insn_count &&
        L->uses[v + 1] == 1 && L->allocation->slot[v + 1] == VIR_BLOCK_NONE &&
        L->function->insns[v + 2].b == v + 1 &&
        x64_vir_address_memory_fold(L, b, v + 2) &&
        x64_vir_fold_edits_check(L, b, v + 1, X64_REGISTER_NONE) &&
        x64_vir_fold_edits_check(L, b, v + 2, d)) {
        if (x64_vir_value_is_sign_extended(L, i->a))
            x64_mov(e, d, a);
        else
            x64_record_emit_three_registers(e, X64_OP_EXT, 4, d, a,
                                            X64_REGISTER_NONE)
                ->condition = 1;
        L->scaled_value = v + 1;
        L->scaled_skip = v + 1;
        L->scaled_index = d;
        L->scaled_shift = static_cast<uint8_t>(signed_scale);
        return;
    }
    if ((i->op == vir::Op::Mul || i->op == vir::Op::Shl) &&
        i->type == vir::Type::I64 && L->uses[v] == 1 &&
        L->allocation->slot[v] == VIR_BLOCK_NONE &&
        v + 2 <
            L->function->blocks[b].first + L->function->blocks[b].insn_count &&
        L->function->insns[v + 1].b == v &&
        x64_vir_address_memory_fold(L, b, v + 1) &&
        x64_vir_fold_edits_check(L, b, v + 1, a)) {
        int64_t k;
        if (x64_vir_value_immediate(L->function, i->b, &k) &&
            (i->op == vir::Op::Shl ? k >= 0 && k <= 3
                                   : k == 1 || k == 2 || k == 4 || k == 8)) {
            L->scaled_value = v;
            L->scaled_index = a;
            uint8_t selected_2;
            if (i->op == vir::Op::Shl) {
                selected_2 = static_cast<uint8_t>(k);
            } else if (k == 8) {
                selected_2 = 3;
            } else if (k == 4) {
                selected_2 = 2;
            } else if (k == 2) {
                selected_2 = 1;
            } else {
                selected_2 = 0;
            }
            L->scaled_shift = static_cast<uint8_t>(selected_2);
            return;
        }
    }
    if (i->op == vir::Op::Ptradd &&
        x64_vir_memory_address_fold(L, b, v, a, c)) {
        L->memory_value = v;
        L->memory_base = a;
        L->memory_offset = 0;
        L->memory_is_indexed =
            !x64_vir_value_immediate(L->function, i->b, &L->memory_offset);
        if (L->scaled_value == i->b) {
            L->memory_index = L->scaled_index;
        } else {
            L->memory_index = c;
        }
        if (L->scaled_value == i->b) {
            L->memory_shift = L->scaled_shift;
        } else {
            L->memory_shift = 0;
        }
        return;
    }
    if (alu[std::to_underlying(i->op)]) {
        if (n > 1 && p[1] == vir::VIR_REGISTER_NONE &&
            !vir::register_class(i->type)) {
            // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
            static const uint8_t immop[vir::op_count] = {
                [std::to_underlying(vir::Op::Add)] = X64_OP_ADDI,
                [std::to_underlying(vir::Op::Ptradd)] = X64_OP_ADDI,
                [std::to_underlying(vir::Op::Sub)] = X64_OP_SUBI,
                [std::to_underlying(vir::Op::Psub)] = X64_OP_SUBI,
                [std::to_underlying(vir::Op::And)] = X64_OP_ANDI,
                [std::to_underlying(vir::Op::Or)] = X64_OP_ORI,
                [std::to_underlying(vir::Op::Xor)] = X64_OP_XORI,
                [std::to_underlying(vir::Op::Mul)] = X64_OP_IMULI};
            int64_t k;
            x64_vir_value_immediate(L->function, i->b, &k);
            if (i->op == vir::Op::Ptradd || i->op == vir::Op::Add) {
                codegen_lvalue at = {.kind = CODEGEN_LVALUE_REGISTER,
                                     .register_number = static_cast<uint8_t>(a),
                                     .offset = k};
                x64_record_emit_memory(e, X64_OP_LEA, sz, d, &at, false);
            } else if (i->op == vir::Op::Mul && k > 1 && !(k & (k - 1))) {
                x64_record_emit_three_registers(e, X64_OP_SHLI, sz, d, a,
                                                X64_REGISTER_NONE)
                    ->immediate = std::countr_zero(
                    static_cast<uint64_t>(static_cast<unsigned long long>(k)));
            } else if (i->op == vir::Op::And && d != a &&
                       (k == 0xff || k == 0xffff)) {
                /* movzx has a destination of its own: no copy before it.
                 * In place, the and stays, whose flags a test can use. */
                int bytes = 2;

                if (k == 0xff)
                    bytes = 1;
                x64_record_emit_three_registers(e, X64_OP_EXT, bytes, d, a,
                                                X64_REGISTER_NONE);
            } else if (i->op == vir::Op::Mul && (k == 3 || k == 5 || k == 9)) {
                x64_record_emit_three_registers(e, X64_OP_LEASCALE, sz, d, a, a)
                    ->shift =
                    static_cast<uint8_t>(std::countr_zero(static_cast<uint64_t>(
                        static_cast<unsigned long long>(k - 1))));
            } else
                x64_record_emit_three_registers(
                    e, immop[std::to_underlying(i->op)], sz, d, a,
                    X64_REGISTER_NONE)
                    ->immediate = k;
            return;
        }
        if (vir::type_is_vector(i->type)) {
            if (i->type == vir::Type::I16x8 &&
                (i->op == vir::Op::Add || i->op == vir::Op::Sub)) {
                const char *words = "psubw";

                if (i->op == vir::Op::Add)
                    words = "paddw";
                x64_vir_simd_emit(L, words, d, a, c);
                return;
            }
            const char *op;
            if (i->op == vir::Op::Add) {
                if (i->type == vir::Type::I32x4) {
                    op = "paddd";
                } else {
                    op = "paddq";
                }
            } else if (i->op == vir::Op::Sub) {
                if (i->type == vir::Type::I32x4) {
                    op = "psubd";
                } else {
                    op = "psubq";
                }
            } else if (i->op == vir::Op::And) {
                op = "pand";
            } else if (i->op == vir::Op::Or) {
                op = "por";
            } else if (i->op == vir::Op::Xor) {
                op = "pxor";
            } else if (i->op == vir::Op::Fadd) {
                if (i->type == vir::Type::F32x4) {
                    op = "addps";
                } else {
                    op = "addpd";
                }
            } else if (i->op == vir::Op::Fsub) {
                if (i->type == vir::Type::F32x4) {
                    op = "subps";
                } else {
                    op = "subpd";
                }
            } else if (i->op == vir::Op::Fmul) {
                if (i->type == vir::Type::F32x4) {
                    op = "mulps";
                } else {
                    op = "mulpd";
                }
            } else if (i->type == vir::Type::F32x4) {
                op = "divps";
            } else {
                op = "divpd";
            }
            x64_vir_simd_emit(L, op, d, a, c);
        } else if ((i->op == vir::Op::Add || i->op == vir::Op::Sub) &&
                   x64_vir_carry_follows(L, b, v)) {
            L->carry_record = e->x64_context->record_count;
            x64_record_emit_three_registers(e, alu[std::to_underlying(i->op)],
                                            sz, d, a, c);
        } else if (i->op == vir::Op::Add || i->op == vir::Op::Ptradd)
            x64_record_emit_three_registers(e, X64_OP_LEASCALE, sz, d, a, c)
                ->shift = 0;
        else
            x64_record_emit_three_registers(e, alu[std::to_underlying(i->op)],
                                            sz, d, a, c);
        return;
    }
    switch (i->op) {
    case vir::Op::Crc32c64:
        x64_record_emit_three_registers(
            e, X64_OP_CRC32, 1 << VIR_INSN_FLAG_WIDTH_LOG2(i->flags), d, a, c);
        return;
    case vir::Op::X87:
        x64_vir_x87_lower(L, i, d, a, c);
        return;
    case vir::Op::Debugtrap:
        codegen::x64_debugtrap(e, i->a);
        return;
    case vir::Op::Alloca: /* rounded up to 16, below rsp (the frame is rbp's) */
        if (d != a)
            x64_mov(e, d, a);
        x64_record_emit_three_registers(e, X64_OP_ADDI, 8, d, d,
                                        X64_REGISTER_NONE)
            ->immediate = 15;
        x64_record_emit_three_registers(e, X64_OP_ANDI, 8, d, d,
                                        X64_REGISTER_NONE)
            ->immediate = -16;
        if (CODEGEN_IS_WIN64(e->compile_context)) {
            /* Windows commits the stack a guard page at a time: ___chkstk_ms touches each
               page, rax the size (it keeps every register; rax's value waits in the
               scratch register) */
            if (d != RAX) {
                x64_mov(e, L->general_temporary, RAX);
                x64_mov(e, RAX, d);
            }
            x64_record_emit(e, X64_OP_PROBE);
            if (d != RAX)
                x64_mov(e, RAX, L->general_temporary);
        }
        x64_record_emit_three_registers(e, X64_OP_SUB, 8, RSP, RSP, d);
        x64_mov(e, d, RSP);
        return;
    case vir::Op::Stacksave:
        x64_mov(e, d, RSP);
        return;
    case vir::Op::Stackrestore:
        x64_mov(e, RSP, a);
        return;
    case vir::Op::Frameaddr:
    case vir::Op::Retaddr:
        codegen::x64_vir_frame_lower(L, i, d);
        return;
    case vir::Op::Setjmp:
        codegen::x64_vir_setjmp_lower(L, a, d);
        return;
    case vir::Op::VaStart: {
        /* System V: the register save area's va_list; Windows x64: the word after the named ones (the prologue stored the register words) */
        const vir::Function *f = L->function;
        if (!L->ms) {
            if (!e->x64_context->variadic_save_slot)
                x64_vir_fail(L, VIRBUILD_FAILURE(variadic_start_lowering));
            x64::vir_va_start_lower(L, a);
            return;
        }
        uint32_t named = VIR_SIGNATURE_GROUP_COUNT(f->extra[f->signature]);
        if (VIR_GROUP_KIND(f->extra[f->signature + 1]) == vir::VIR_GROUP_SRET)
            named++;
        codegen_lvalue first = {.kind = CODEGEN_LVALUE_FRAME,
                                .align = 8,
                                .offset = 16 + 8 * static_cast<int64_t>(named)};
        codegen_lvalue ap = {.kind = CODEGEN_LVALUE_REGISTER,
                             .register_number = static_cast<uint8_t>(a)};
        x64_record_emit_memory(e, X64_OP_LEA, 8, L->general_temporary, &first,
                               false);
        x64_record_emit_memory(e, X64_OP_ST, 8, L->general_temporary, &ap,
                               false);
        return;
    }
    case vir::Op::Prefetch: {
        std::array<char, 64> text;

        snprintf(text.data(), sizeof text, "\t%s\t(%%%s)\n",
                 x64_prefetch_name(static_cast<int>(i->b)),
                 x64_register_names_64[a]);
        x64_vir_text_append(L, text.data());
        return;
    }
    case vir::Op::X86Gather: {
        /* the index in a, the base in the second operand's register; into a
           scratch register when the destination is the index (the
           instruction wants the two different) */
        std::array<char, 256> text;
        uint32_t index_size = vir::type_size(L->function->insns[i->a].type);
        char index_letter = 'x', letter = 'y';
        int into = d;
        const char *name = x64_x86_code_mnemonic(i->c);
        unsigned scale = i->c >> 16 & 0xff;

        if (index_size == 64)
            index_letter = 'z';
        else if (index_size == 32)
            index_letter = 'y';
        if (i->type == vir::Type::I64x8)
            letter = 'z';
        if (d == a)
            into = XMM0 + 15;
        if (letter == 'z') {
            snprintf(text.data(), sizeof text,
                     "\tkxnorw\t%%k1, %%k1, %%k1\n\tv%s\t(%%%s,%%%cmm%d,%u), "
                     "%%zmm%d{%%k1}\n",
                     name, x64_register_names_64[c], index_letter,
                     x64_vector_index(a), scale, x64_vector_index(into));
        } else {
            snprintf(text.data(), sizeof text,
                     "\tvpcmpeqd\t%%ymm14, %%ymm14, %%ymm14\n\tv%s\t%%ymm14, "
                     "(%%%s,%%%cmm%d,%u), %%ymm%d\n",
                     name, x64_register_names_64[c], index_letter,
                     x64_vector_index(a), scale, x64_vector_index(into));
        }
        x64_vir_text_append(L, text.data());
        if (into != d) {
            /* (vmovdqa64 is AVX-512's: a ymm copy is AVX's vmovdqa) */
            const char *copy = "vmovdqa";
            if (letter == 'z')
                copy = "vmovdqa64";
            snprintf(text.data(), sizeof text, "\t%s\t%%%cmm%d, %%%cmm%d\n",
                     copy, letter, x64_vector_index(into), letter,
                     x64_vector_index(d));
            x64_vir_text_append(L, text.data());
        }
        return;
    }
    case vir::Op::X86:
        if (vir::type_is_vector(i->type) &&
            !vir::type_is_vector(L->function->insns[i->a].type)) {
            /* a broadcast of a general register, through an xmm one */
            std::array<char, 96> text;
            char r = 'y';
            int through = x64_vector_index(d);

            if (i->type == vir::Type::I64x8)
                r = 'z';
            if (X64_REGISTER_IS_HIGH_VECTOR(d))
                through = 14;
            snprintf(text.data(), sizeof text,
                     "\tvmovd\t%%%s, %%xmm%d\n\tv%s\t%%xmm%d, %%%cmm%d\n",
                     x64_register_names_32[a], through,
                     x64_x86_code_mnemonic(i->c), through, r,
                     x64_vector_index(d));
            x64_vir_text_append(L, text.data());
            return;
        }
        if (!vir::type_is_vector(i->type) &&
            !vir::type_is_vector(L->function->insns[i->a].type)) {
            /* pext, pdep: three general registers */
            std::array<char, 96> text;
            const char *const *names = x64_register_names_32;
            char suffix = 'l';

            if (i->type == vir::Type::I64) {
                names = x64_register_names_64;
                suffix = 'q';
            }
            snprintf(text.data(), sizeof text, "\t%s%c\t%%%s, %%%s, %%%s\n",
                     x64_x86_code_mnemonic(i->c), suffix, names[c], names[a],
                     names[d]);
            x64_vir_text_append(L, text.data());
            return;
        }
        if (!vir::type_is_vector(i->type) &&
            vir::type_size(L->function->insns[i->a].type) == 64) {
            /* a compare of two zmm registers: its mask's bits */
            std::array<char, 128> text;

            snprintf(text.data(), sizeof text,
                     "\tv%s\t%%zmm%d, %%zmm%d, %%k1\n\tkmovw\t%%k1, %%%s\n",
                     x64_x86_code_mnemonic(i->c), x64_vector_index(c),
                     x64_vector_index(a), x64_register_names_32[d]);
            x64_vir_text_append(L, text.data());
            return;
        }
        if (!vir::type_is_vector(i->type) &&
            (!strcmp(x64_x86_code_mnemonic(i->c), "ptestz") ||
             !strcmp(x64_x86_code_mnemonic(i->c), "ptestc"))) {
            std::array<char, 128> text;
            const char *cond = "z";
            if (!strcmp(x64_x86_code_mnemonic(i->c), "ptestc"))
                cond = "c";

            snprintf(text.data(), sizeof text,
                     "\tvptest\t%%ymm%d, "
                     "%%ymm%d\n\tset%s\t%%%s\n\tmovzbl\t%%%s, %%%s\n",
                     x64_vector_index(c), x64_vector_index(a), cond,
                     x64_register_names_8[d], x64_register_names_8[d],
                     x64_register_names_32[d]);
            x64_vir_text_append(L, text.data());
            return;
        }
        if (!vir::type_is_vector(i->type)) { /* movmsk: to a general register */
            std::array<char, 64> text;

            if (L->function->insns[i->a].type == vir::Type::I64x4)
                snprintf(text.data(), sizeof text, "\tv%s\t%%ymm%d, %%%s\n",
                         x64_x86_code_mnemonic(i->c), a - XMM0,
                         x64_register_names_32[d]);
            else
                snprintf(text.data(), sizeof text, "\t%s\t%%xmm%d, %%%s\n",
                         x64_x86_code_mnemonic(i->c), a - XMM0,
                         x64_register_names_32[d]);
            x64_vir_text_append(L, text.data());
            return;
        }
        if (vir::type_is_vector(i->type) &&
            vir::type_size(L->function->insns[i->a].type) >
                vir::type_size(i->type)) {
            /* a half of a wider vector (vextractf128, vextracti64x4) */
            std::array<char, 96> text;
            const char *source = "ymm", *result = "xmm";

            if (vir::type_size(L->function->insns[i->a].type) == 64)
                source = "zmm";
            if (vir::type_size(i->type) == 32)
                result = "ymm";
            if (i->c & X64_X86_IMMEDIATE)
                snprintf(text.data(), sizeof text,
                         "\tv%s\t$%u, %%%s%d, %%%s%d\n",
                         x64_x86_code_mnemonic(i->c), i->c >> 16 & 0xff, source,
                         x64_vector_index(a), result, x64_vector_index(d));
            else
                snprintf(text.data(), sizeof text, "\tv%s\t%%%s%d, %%%s%d\n",
                         x64_x86_code_mnemonic(i->c), source,
                         x64_vector_index(a), result, x64_vector_index(d));
            x64_vir_text_append(L, text.data());
            return;
        }
        if (vir::type_is_vector(i->type) && (i->c & X64_X86_IMMEDIATE) &&
            !(i->c & X64_X86_UNARY) &&
            vir::type_size(L->function->insns[i->b].type) <
                vir::type_size(i->type)) {
            /* an insert: a narrower vector into a copy of a wider one */
            std::array<char, 128> text;
            const char *narrow = "xmm", *result = "ymm";

            if (vir::type_size(L->function->insns[i->b].type) == 32)
                narrow = "ymm";
            if (vir::type_size(i->type) == 64)
                result = "zmm";
            snprintf(text.data(), sizeof text,
                     "\tv%s\t$%u, %%%s%d, %%%s%d, %%%s%d\n",
                     x64_x86_code_mnemonic(i->c), i->c >> 16 & 0xff, narrow,
                     x64_vector_index(c), result, x64_vector_index(a), result,
                     x64_vector_index(d));
            x64_vir_text_append(L, text.data());
            return;
        }
        if (vir::type_is_vector(i->type) &&
            vir::type_size(L->function->insns[i->a].type) <
                vir::type_size(i->type)) {
            /* a vector of a wider one from a narrower one (vcvtph2ps) */
            std::array<char, 96> text;
            const char *source = "xmm", *result = "ymm";

            if (vir::type_size(L->function->insns[i->a].type) == 32)
                source = "ymm";
            if (vir::type_size(i->type) == 64)
                result = "zmm";
            snprintf(text.data(), sizeof text, "\tv%s\t%%%s%d, %%%s%d\n",
                     x64_x86_code_mnemonic(i->c), source, x64_vector_index(a),
                     result, x64_vector_index(d));
            x64_vir_text_append(L, text.data());
            return;
        }
        if (L->vector_load &&
            (i->a == L->vector_load || i->b == L->vector_load)) {
            int first = a;

            if (i->b != L->vector_load)
                first = c; /* (they trade places) */
            x64_vir_x86_wide_emit(L, i->c, d, first, X64_REGISTER_NONE, i->type,
                                  L->vector_address);
            L->vector_load = 0;
        } else if (vir::type_size(i->type) > 16)
            x64_vir_x86_wide_emit(L, i->c, d, a, c, i->type, nullptr);
        else
            x64_vir_x86_emit(L, i->c, d, a, c);
        return;
    case vir::Op::Ehtypeid: /* the type's index in the function's type table */
        x64_record_emit_three_registers(e, X64_OP_MOVI, 4, d, X64_REGISTER_NONE,
                                        X64_REGISTER_NONE)
            ->immediate = codegen_eh_type_index(e, &e->walk_state->eh_lsda,
                                                CODEGEN_REFERENCE_INDEX(i->a));
        return;
    case vir::Op::Proj:
        if (L->function->insns[i->a].op == vir::Op::Asm &&
            res != vir::VIR_REGISTER_NONE) { /* (in its fixed register) */
            int from = x64_vir_register_number(codegen::vir_asm_output_register(
                L->function, &L->function->insns[i->a], i->b));

            if (d != from)
                x64_mov(e, d, from);
        }
        return;
    case vir::Op::Nop:
    case vir::Op::Bparam:
        return;
    case vir::Op::Asm:
    case vir::Op::Asmgoto:
        codegen::x64_vir_asm_lower(L, b, i, p, n, res);
        return;
    case vir::Op::Barrier:
        x64_record_emit(e, X64_OP_BARRIER);
        x64_vir_barrier_text(L, vir::barrier_kind(i->flags));
        return;
    case vir::Op::Memcpy:
    case vir::Op::Memset:
        if (x64_vir_memory_block_is_small(L->function, i)) {
            x64_vir_memory_block_lower(L, i, a, c);
            return;
        }
        x64_record_emit(e, X64_OP_REP)->condition = i->op == vir::Op::Memset;
        return;
    case vir::Op::
        Landingpad: /* (its mark is the block's first: x64_vir_landing_pad_enter) */
        return;
    case vir::Op::Resume: { /* _Unwind_Resume(exception) */
        cc::Context *c2 = e->compile_context;
        uint32_t ref =
            CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, c2->eh_resume_sym);

        if (!c2->eh_resume_sym)
            x64_vir_fail(L, VIRBUILD_FAILURE(exceptions_lowering));
        if (a != RDI)
            x64_mov(e, RDI, a);
        codegen_reference_note(e, ref);
        {
            /* (a call site without a pad: C++'s personality routine terminates at an address in none) */
            walk_state *W = e->walk_state;
            uint32_t k = x64_eh_site_new(W);

            W->eh_sites[k].node = 0;
            W->eh_sites[k].begin = ++W->eh_marks;
            x64_record_emit(e, X64_OP_EHMARK)->label = W->eh_sites[k].begin;
            x64_record_emit(e, X64_OP_CALL)->reference = ref;
            W->eh_sites[k].end = ++W->eh_marks;
            x64_record_emit(e, X64_OP_EHMARK)->label = W->eh_sites[k].end;
        }
        x64_record_emit(e, X64_OP_UD2);
        e->has_calls = true;
        return;
    }
    case vir::Op::Call:
    case vir::Op::Invoke: {
        bool musttail = i->op == vir::Op::Call &&
                        (i->flags & vir::VIR_INSN_FLAG_CALL_MUSTTAIL);
        /* (vzeroupper would clear the upper halves of the arguments) */
        if (L->uses_ymm && !x64_vir_passes_wide(L->function, i->b, false))
            x64_vir_text_append(L, "\tvzeroupper\n");
        uint32_t ng = L->function->extra[i->c];
        bool callms = vir::signature_is_ms(L->function->extra[i->b]);
        int total = 0, nf = 0;
        bool stacked = false; /* (an argument on the stack) */
        for (uint32_t k = 0; k < ng; k++) {
            int off;
            uint8_t r =
                x64_vir_argument_register(L->function, i->b, k, &off, callms);
            if (r == vir::VIR_REGISTER_NONE) {
                stacked = true;
                uint32_t bytes =
                    x64_vir_stack_object_size(L->function, i->b, k, callms);
                int word_bytes = 8;
                if (bytes)
                    word_bytes = static_cast<int>(bytes);
                else if (vir::type_is_vector(
                             L->function
                                 ->insns[L->function->extra[i->c + 1 + k]]
                                 .type))
                    word_bytes = static_cast<int>(vir::type_size(
                        L->function->insns[L->function->extra[i->c + 1 + k]]
                            .type));
                total = off - 16 + word_bytes;
            } else if (VIR_REGISTER_CLASS(r))
                nf++;
        }
        if (callms && total < 32)
            total = 32; /* the shadow space */
        int outgoing_align = static_cast<int>(
            x64::vir_stack_argument_alignment(L->function, i->b));
        if (callms)
            outgoing_align = 16;
        total = (total + outgoing_align - 1) & -outgoing_align;
        /* (Windows x64: a musttail call jumps past the epilogue as clang's; the shadow space is
           the caller's caller's, stack arguments go to the caller's own incoming words) */
        if (musttail && total && !callms) /* the direct emitter says why */
            x64_vir_fail(L, VIRBUILD_FAILURE(musttail));
        /* a sibling call: nothing on the stack, and al free for the callee's
           address (a variadic call through a pointer needs both) */
        const vir::Insn *target = &L->function->insns[i->a];
        bool tls_gd =
            target->op == vir::Op::Symaddr &&
            CODEGEN_REFERENCE_KIND(target->a) == CODEGEN_REFERENCE_TLS_GD;
        bool sibling =
            !musttail && !tls_gd && i->op == vir::Op::Call && !total &&
            !callms &&
            !(p[0] != vir::VIR_REGISTER_NONE &&
              VIR_SIGNATURE_IS_VARIADIC(L->function->extra[i->b])) &&
            virbuild_call_is_sibling(e, L->function, L->ret32, L->tail, b, v);
        if (total && (!musttail || stacked))
            x64_record_emit(e, X64_OP_ADJSP)->immediate = -total;
        for (uint32_t k = 0; k < ng; k++) {
            int off;
            if (x64_vir_argument_register(L->function, i->b, k, &off, callms) !=
                vir::VIR_REGISTER_NONE)
                continue;
            uint32_t value = L->function->extra[i->c + 1 + k];
            uint8_t r = p[k + 1];
            uint32_t bytes =
                x64_vir_stack_object_size(L->function, i->b, k, callms);
            if (bytes) {
                for (uint32_t pos = 0; pos < bytes;) {
                    uint32_t left = bytes - pos;
                    int width;
                    if (left >= 16) {
                        width = 16;
                    } else if (left >= 8) {
                        width = 8;
                    } else if (left >= 4) {
                        width = 4;
                    } else if (left >= 2) {
                        width = 2;
                    } else {
                        width = 1;
                    }
                    int tmp;
                    if (width == 16) {
                        tmp = XMM0 + 14;
                    } else {
                        tmp = L->general_temporary;
                    }
                    codegen_lvalue src = {
                        .kind = CODEGEN_LVALUE_REGISTER,
                        .register_number =
                            static_cast<uint8_t>(x64_vir_register_number(r)),
                        .offset = pos};
                    if (r == vir::VIR_REGISTER_NONE) {
                        /* (a slot's address, left in memory: the slot) */
                        const vir::Insn *slot = &L->function->insns[value];
                        src = {.kind = CODEGEN_LVALUE_FRAME,
                               .offset = L->slot[slot->a] +
                                         x64_vir_constant_bits(slot) + pos};
                    }
                    codegen_lvalue dst = {
                        .kind = CODEGEN_LVALUE_REGISTER,
                        .register_number = RSP,
                        .offset = static_cast<uint32_t>(off - 16) + pos};
                    x64_record_emit_memory(e, X64_OP_LD, width, tmp, &src,
                                           false);
                    x64_record_emit_memory(e, X64_OP_ST, width, tmp, &dst,
                                           false);
                    pos += static_cast<uint32_t>(width);
                }
                continue;
            }
            if (r == vir::VIR_REGISTER_NONE) {
                r = static_cast<uint8_t>(
                    vir::register_class(L->function->insns[value].type)
                        ? VIR_REGISTER_MAKE(1, 14)
                        : L->general_temporary);
                if (value < L->function->constant_count)
                    x64_vir_constant_materialize(L, r, value);
                else
                    x64_vir_slot_access(L, true, r, L->allocation->slot[value]);
            }
            codegen_lvalue at = {.kind = CODEGEN_LVALUE_REGISTER,
                                 .register_number = RSP,
                                 .offset = off - 16};
            vir::Type value_type = L->function->insns[value].type;
            int width = x64_vir_type_size(value_type);
            if (vir::type_is_vector(value_type))
                width = static_cast<int>(vir::type_size(value_type));
            x64_record_emit_memory(e, X64_OP_ST, width,
                                   x64_vir_register_number(r), &at, false);
        }
        if (musttail && stacked) {
            /* Windows x64: the stack arguments, stored below rsp first (a value may still be
               read from an incoming one), go to the caller's own incoming words, where the
               callee finds them after the jump (as clang) */
            for (uint32_t k = 0; k < ng; k++) {
                int off;
                if (x64_vir_argument_register(L->function, i->b, k, &off,
                                              callms) != vir::VIR_REGISTER_NONE)
                    continue;
                codegen_lvalue from = {.kind = CODEGEN_LVALUE_REGISTER,
                                       .register_number = RSP,
                                       .offset = off - 16},
                               to = {.kind = CODEGEN_LVALUE_REGISTER,
                                     .register_number = RBP,
                                     .offset = off};
                x64_record_emit_memory(e, X64_OP_LD, 8, L->general_temporary,
                                       &from, false);
                x64_record_emit_memory(e, X64_OP_ST, 8, L->general_temporary,
                                       &to, false);
            }
            x64_record_emit(e, X64_OP_ADJSP)->immediate = total;
        }
        bool indirect = p[0] != vir::VIR_REGISTER_NONE;
        if (indirect)
            x64_mov(e, R11, a); /* al is set for variadic calls */
        if (callms && VIR_SIGNATURE_IS_VARIADIC(L->function->extra[i->b]))
            for (uint32_t k = 0; k < ng && k < 4;
                 k++) { /* a float also in its integer register */
                int off;
                uint8_t r =
                    x64_vir_argument_register(L->function, i->b, k, &off, true);
                if (VIR_REGISTER_CLASS(r))
                    x64_record_emit_three_registers(
                        e, X64_OP_MOV, 8, x64w_argreg(static_cast<int>(k)),
                        x64_vir_register_number(r), X64_REGISTER_NONE);
            }
        else if (VIR_SIGNATURE_IS_VARIADIC(L->function->extra[i->b]))
            x64_record_emit_move_immediate(e, RAX, nf);
        if (musttail || sibling) {
            if (indirect)
                x64_mov(e, RAX, R11);
            record *jump = x64_record_emit(e, X64_OP_TAILCALL);
            jump->condition = indirect;
            if (!indirect) {
                const vir::Insn *callee = &L->function->insns[i->a];
                codegen_reference_note(e, callee->a);
                jump->reference = callee->a;
            }
            e->has_calls = true;
            L->skip = v + 1;
            return;
        }
        record *call;
        /* an invoke: the call between two marks, a site of the exception table */
        uint32_t eh_site = 0;
        if (i->op == vir::Op::Invoke)
            eh_site = x64_vir_eh_site_begin(L, i);
        if (indirect) {
            call = x64_record_emit_three_registers(
                e, X64_OP_CALLR, 8, X64_REGISTER_NONE, R11, X64_REGISTER_NONE);
        } else if (tls_gd) {
            uint32_t variable = CODEGEN_REFERENCE_MAKE(
                CODEGEN_REFERENCE_SYMBOL, CODEGEN_REFERENCE_INDEX(target->a));
            codegen_reference_note(e, variable);
            call = x64_record_emit(e, X64_OP_TLS);
            call->registers[0] = RAX;
            call->reference = variable;
            call->condition = 2;
        } else {
            const vir::Insn *callee = &L->function->insns[i->a];
            codegen_reference_note(e, callee->a);
            call = x64_record_emit(e, X64_OP_CALL);
            call->reference = callee->a;
        }
        call->shift = callms; /* (a Microsoft callee: print.c's save set) */
        if (eh_site)
            x64_vir_eh_site_end(L, eh_site);
        if (total)
            x64_record_emit(e, X64_OP_ADJSP)->immediate = total;
        x64_vir_x87_result_move(L, i->b, false);
        e->has_calls = true;
        if (i->op == vir::Op::Invoke)
            x64_vir_invoke_finish(L, b, i, res, d);
        return;
    }
    case vir::Op::Param: {
        int stack;
        uint32_t word = x64_vir_param_word(L->function, i);
        if (x64_vir_argument_register(L->function, L->function->signature, word,
                                      &stack,
                                      L->ms) == vir::VIR_REGISTER_NONE) {
            codegen_lvalue at = {.kind = CODEGEN_LVALUE_FRAME, .offset = stack};
            bool mem =
                x64_vir_stack_object_size(L->function, L->function->signature,
                                          word, L->ms) != 0;
            int selected_3;
            if (mem) {
                selected_3 = X64_OP_LEA;
            } else {
                selected_3 = X64_OP_LD;
            }
            int width = sz;
            if (!mem && vir::type_is_vector(i->type))
                width = static_cast<int>(vir::type_size(i->type));
            x64_record_emit_memory(e, selected_3, width, d, &at, false);
        }
        return;
    }
    case vir::Op::Aload:
    case vir::Op::Load:
    case vir::Op::Store: {
        codegen_lvalue at = x64_vir_memory_operand(L, i->a, a);
        bool folded = L->memory_value == i->a;
        if (folded) {
            at.register_number = static_cast<uint8_t>(L->memory_base);
            at.offset = L->memory_offset;
            L->memory_value = 0;
        }
        bool load = i->op != vir::Op::Store;
        vir::Type ty;
        if (load) {
            ty = i->type;
        } else {
            ty = L->function->insns[i->b].type;
        }
        int width;
        if (vir::type_is_vector(ty)) {
            width = static_cast<int>(vir::type_size(ty));
        } else {
            width = 1 << VIR_INSN_FLAG_WIDTH_LOG2(i->flags);
        }
        if (i->op == vir::Op::Load && at.kind == CODEGEN_LVALUE_REGISTER) {
            int index = X64_REGISTER_NONE;

            if (folded && L->memory_is_indexed)
                index = L->memory_index;
            if (x64_vir_vector_load_fold(L, b, v, at.register_number, index)) {
                int length =
                    snprintf(L->vector_address, sizeof L->vector_address,
                             "%lld(%%%s", static_cast<long long>(at.offset),
                             x64_register_names_64[at.register_number]);

                if (index != X64_REGISTER_NONE)
                    length += snprintf(L->vector_address + length,
                                       sizeof L->vector_address -
                                           static_cast<size_t>(length),
                                       ",%%%s,%d", x64_register_names_64[index],
                                       1 << L->memory_shift);
                snprintf(L->vector_address + length,
                         sizeof L->vector_address - static_cast<size_t>(length),
                         ")");
                L->vector_load = v;
                return;
            }
            if (codegen::x64_vir_load_op_fold(L, b, v, at.register_number,
                                              index)) {
                L->load_op = v + 1;
                L->load_op_base = at.register_number;
                L->load_op_index = index;
                L->load_op_offset = at.offset;
                L->load_op_shift = L->memory_shift;
                return;
            }
        }
        if (folded && L->memory_is_indexed) {
            int selected_4;
            if (load) {
                selected_4 = d;
            } else {
                selected_4 = X64_REGISTER_NONE;
            }
            int selected_5;
            if (load) {
                selected_5 = X64_REGISTER_NONE;
            } else {
                selected_5 = c;
            }
            int selected_6;
            if (load) {
                selected_6 = X64_OP_LDX;
            } else {
                selected_6 = X64_OP_STX;
            }
            record *r = x64_record_emit_three_registers(
                e, selected_6, width, selected_4, at.register_number,
                selected_5);
            r->registers[3] = static_cast<uint8_t>(L->memory_index);
            r->shift = L->memory_shift;
            r->condition = !!(i->flags & vir::VIR_INSN_FLAG_MS);
            r->offset = static_cast<int32_t>(at.offset);
        } else
            x64_record_emit_memory(e, load ? X64_OP_LD : X64_OP_ST, width,
                                   load ? d : c, &at,
                                   i->flags & vir::VIR_INSN_FLAG_MS);
        return;
    }
    case vir::Op::Neg:
    case vir::Op::Not:
        if (vir::type_is_vector(i->type)) {
            std::array<char, 200> text;
            const char *selected_7;
            if (i->op == vir::Op::Neg) {
                selected_7 = "pxor";
            } else {
                selected_7 = "pcmpeqd";
            }
            const char *selected_8;
            if (i->op == vir::Op::Not) {
                selected_8 = "pxor";
            } else if (i->type == vir::Type::I32x4) {
                selected_8 = "psubd";
            } else {
                selected_8 = "psubq";
            }
            snprintf(text.data(), sizeof text,
                     "\t%s %%xmm14, %%xmm14\n\t%s %%xmm%d, %%xmm14\n\tmovaps "
                     "%%xmm14, %%xmm%d\n",
                     selected_7, selected_8, a - XMM0, d - XMM0);
            x64_vir_text_append(L, text.data());
        } else
            x64_record_emit_three_registers(
                e, i->op == vir::Op::Neg ? X64_OP_NEG : X64_OP_NOT, sz, d, a,
                X64_REGISTER_NONE);
        return;
    case vir::Op::P2i:
    case vir::Op::I2p:
    case vir::Op::Trunc:
    case vir::Op::Bitcast:
        /* An i32 value does not promise anything about the upper GPR bits;
		 * a later unsigned EXT is responsible for clearing them if needed. */
        if (d == a)
            return;
        if (vir::type_is_vector(i->type)) {
            x64_record_emit_three_registers(e, X64_OP_MOV, 16, d, a,
                                            X64_REGISTER_NONE);
            return;
        }
        x64_record_emit_three_registers(e, X64_OP_MOV, sz, d, a,
                                        X64_REGISTER_NONE);
        return;
    case vir::Op::Ext: {
        if (VIR_INSN_FLAG_WIDTH_LOG2(i->flags) == 3) {
            x64_mov(e, d, a);
            return;
        }
        if (VIR_INSN_FLAG_WIDTH_LOG2(i->flags) == 2 &&
            ((i->flags & vir::VIR_INSN_FLAG_MS)
                 ? x64_vir_value_is_sign_extended(L, i->a)
                 : x64_vir_value_upper_half_is_clear(L->function, i->a))) {
            x64_mov(e, d, a);
            return;
        }
        record *r = x64_record_emit_three_registers(
            e, X64_OP_EXT, 1 << VIR_INSN_FLAG_WIDTH_LOG2(i->flags), d, a,
            X64_REGISTER_NONE);
        r->condition = !!(i->flags & vir::VIR_INSN_FLAG_MS);
        return;
    }
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr: {
        int64_t count;
        if (x64_vir_value_immediate(L->function, i->b, &count) && count >= 0 &&
            count < (i->type == vir::Type::I32 ? 32 : 64)) {
            int selected_9;
            if (i->op == vir::Op::Shl) {
                selected_9 = X64_OP_SHLI;
            } else if (i->op == vir::Op::Lshr) {
                selected_9 = X64_OP_SHRI;
            } else {
                selected_9 = X64_OP_SARI;
            }
            x64_record_emit_three_registers(e, selected_9, sz, d, a,
                                            X64_REGISTER_NONE)
                ->immediate = count;
            return;
        }
        if (L->bmi2) {
            const char *name = "shlx";
            const char *const *names = x64_register_names_32;
            char suffix = 'l';
            std::array<char, 96> text;

            if (i->op == vir::Op::Lshr)
                name = "shrx";
            else if (i->op == vir::Op::Ashr)
                name = "sarx";
            if (sz == 8) {
                names = x64_register_names_64;
                suffix = 'q';
            }
            snprintf(text.data(), sizeof text, "\t%s%c\t%%%s, %%%s, %%%s\n",
                     name, suffix, names[c], names[a], names[d]);
            x64_vir_text_append(L, text.data());
            return;
        }
        /* The result may be rcx (the count's register): moving the first
		 * operand there would destroy cl.  Then shift in the reserved scratch
		 * and publish the result; else shift in the result's register. */
        int shifted = d;

        if (d == c)
            shifted = L->general_temporary;
        x64_mov(e, shifted, a);
        int selected_10;
        if (i->op == vir::Op::Shl) {
            selected_10 = X64_OP_SHL;
        } else if (i->op == vir::Op::Lshr) {
            selected_10 = X64_OP_SHR;
        } else {
            selected_10 = X64_OP_SAR;
        }
        x64_record_emit_three_registers(e, selected_10, sz, shifted, shifted,
                                        c);
        if (shifted != d)
            x64_record_emit_three_registers(e, X64_OP_MOV, sz, d, shifted,
                                            X64_REGISTER_NONE);
        return;
    }
    case vir::Op::Icmp: {
        static const auto cc = std::to_array<const uint8_t>(
            {X64_CONDITION_E, X64_CONDITION_NE, X64_CONDITION_L,
             X64_CONDITION_LE, X64_CONDITION_G, X64_CONDITION_GE,
             X64_CONDITION_B, X64_CONDITION_BE, X64_CONDITION_A,
             X64_CONDITION_AE});
        bool narrow_unsigned = false;
        if (x64_vir_carry_flags_hold(L, v)) {
            uint8_t carry = X64_CONDITION_AE;

            if (L->carry_is_set)
                carry = X64_CONDITION_B;
            L->compare_condition = v;
            L->compare_block = b;
            L->setcc_record = e->x64_context->record_count;
            x64_record_emit_three_registers(
                e, X64_OP_SETCC, 4, d, X64_REGISTER_NONE, X64_REGISTER_NONE)
                ->condition = carry;
            return;
        }
        if (L->compare_memory_value == v) {
            int other;
            if (L->compare_memory_side) {
                other = a;
            } else {
                other = c;
            }
            narrow_unsigned = L->compare_memory_unsigned;
            record *r = x64_record_emit_three_registers(
                e, X64_OP_CMPM, L->compare_memory_size, X64_REGISTER_NONE,
                L->memory_base, other);
            uint8_t selected_11;
            if (L->memory_is_indexed) {
                selected_11 = static_cast<uint8_t>(L->memory_index);
            } else {
                selected_11 = X64_REGISTER_NONE;
            }
            r->registers[3] = static_cast<uint8_t>(selected_11);
            r->shift = L->memory_shift;
            r->offset = static_cast<int32_t>(L->memory_offset);
            r->condition = L->compare_memory_side;
            if (!L->compare_memory_side && p[1] == vir::VIR_REGISTER_NONE) {
                int64_t k;
                x64_vir_value_immediate(L->function, i->b, &k);
                r->registers[2] = X64_REGISTER_NONE;
                r->reference = static_cast<uint32_t>(k);
            }
            L->compare_memory_value = 0;
        } else if (p[1] == vir::VIR_REGISTER_NONE) {
            int64_t k;
            x64_vir_value_immediate(L->function, i->b, &k);
            int size = x64_vir_type_size(L->function->insns[i->a].type);

            /* (conditions 0 and 1: eq and ne) */
            if (k || !codegen::x64_vir_flags_are_of_result(L, a, size,
                                                           (i->flags & 15) < 2))
                x64_vir_constant_compare_emit(L, a, size,
                                              static_cast<uint64_t>(k));
        } else
            x64_record_emit_three_registers(
                e, X64_OP_CMP, x64_vir_type_size(L->function->insns[i->a].type),
                X64_REGISTER_NONE, a, c);
        L->compare_condition = v;
        L->compare_block = b;
        L->setcc_record = e->x64_context->record_count;
        unsigned condition = i->flags & 15;
        if (narrow_unsigned && condition >= 2 && condition <= 5)
            condition += 4; /* slt, sle, sgt, sge -> ult, ule, ugt, uge */
        x64_record_emit_three_registers(e, X64_OP_SETCC, 4, d,
                                        X64_REGISTER_NONE, X64_REGISTER_NONE)
            ->condition = cc[condition];
        return;
    }
    case vir::Op::Fcmp: {
        int cc = i->flags & 15;
        bool swap = cc == 2 || cc == 3;
        x64_record_emit_three_registers(
            e, X64_OP_FCMP, x64_vir_type_size(L->function->insns[i->a].type),
            X64_REGISTER_NONE, swap ? c : a, swap ? a : c);
        if (cc < 2) {
            L->fsetcc_value = v;
            L->fsetcc_block = b;
            L->fsetcc_record = e->x64_context->record_count;
            x64_record_emit_three_registers(
                e, X64_OP_FSETCC, 4, d, X64_REGISTER_NONE, X64_REGISTER_NONE)
                ->condition = static_cast<uint8_t>(cc);
        } else {
            /* (a branch on it reads the flags the compare made) */
            L->compare_condition = v;
            L->compare_block = b;
            L->setcc_record = e->x64_context->record_count;
            if (cc == 6) {
                x64_record_emit_three_registers(
                    e, X64_OP_SETCC, 4, d, X64_REGISTER_NONE, X64_REGISTER_NONE)
                    ->condition = X64_CONDITION_P;
            } else if (cc == 7) {
                x64_record_emit_three_registers(
                    e, X64_OP_SETCC, 4, d, X64_REGISTER_NONE, X64_REGISTER_NONE)
                    ->condition = X64_CONDITION_NE;
            } else if (cc == 2 || cc == 4) {
                x64_record_emit_three_registers(
                    e, X64_OP_SETCC, 4, d, X64_REGISTER_NONE, X64_REGISTER_NONE)
                    ->condition = X64_CONDITION_A;
            } else {
                x64_record_emit_three_registers(
                    e, X64_OP_SETCC, 4, d, X64_REGISTER_NONE, X64_REGISTER_NONE)
                    ->condition = X64_CONDITION_AE;
            }
        }
        return;
    }
    case vir::Op::Select: {
        if (!vir::register_class(i->type)) {
            uint8_t cc = x64_vir_condition_lower(L, b, v, i->a, a);
            int no = x64_vir_register_number(p[2]);
            if (d == c) {
                int swap = c;
                c = no;
                no = swap;
                cc ^= 1;
            }
            x64_record_emit_three_registers(e, X64_OP_CMOV, sz, d, no, c)
                ->condition = cc;
            return;
        }
        int tmp;
        if (vir::register_class(i->type)) {
            tmp = XMM0 + 14;
        } else {
            tmp = L->general_temporary;
        }
        uint32_t done = virbuild_walk_label_new(e);
        x64_record_emit_three_registers(
            e, X64_OP_TEST, x64_vir_type_size(L->function->insns[i->a].type),
            X64_REGISTER_NONE, a, a);
        x64_record_emit_three_registers(e, X64_OP_MOV, sz, tmp,
                                        x64_vir_register_number(p[2]),
                                        X64_REGISTER_NONE);
        record *r = x64_record_emit(e, X64_OP_JCC);
        r->condition = X64_CONDITION_E;
        r->label = done;
        x64_record_emit_three_registers(e, X64_OP_MOV, sz, tmp, c,
                                        X64_REGISTER_NONE);
        x64_label(e, done);
        x64_record_emit_three_registers(e, X64_OP_MOV, sz, d, tmp,
                                        X64_REGISTER_NONE);
        return;
    }
    case vir::Op::Fext:
    case vir::Op::Ftrunc:
        x64_record_emit_three_registers(e, X64_OP_CVTF2F, sz, d, a,
                                        X64_REGISTER_NONE);
        return;
    case vir::Op::U2f:
        if (L->function->insns[i->a].type == vir::Type::I64) {
            /* f64 of an unsigned 64-bit value: hi * 2^32 + lo, both halves exact, one rounding (in the add) */
            int t = L->general_temporary, x = XMM0 + 14;

            x64_record_emit_three_registers(e, X64_OP_MOV, 8, t, a,
                                            X64_REGISTER_NONE);
            x64_record_emit_three_registers(e, X64_OP_SHRI, 8, t, t,
                                            X64_REGISTER_NONE)
                ->immediate = 32;
            x64_record_emit_three_registers(e, X64_OP_CVTI2F, 8, d, t,
                                            X64_REGISTER_NONE)
                ->shift = 8;
            x64_record_emit_move_immediate(e, t, static_cast<int64_t>(1) << 32);
            x64_record_emit_three_registers(e, X64_OP_CVTI2F, 8, x, t,
                                            X64_REGISTER_NONE)
                ->shift = 8;
            x64_record_emit_three_registers(e, X64_OP_FMUL, 8, d, d, x);
            x64_record_emit_three_registers(e, X64_OP_MOV, 4, t, a,
                                            X64_REGISTER_NONE);
            x64_record_emit_three_registers(e, X64_OP_CVTI2F, 8, x, t,
                                            X64_REGISTER_NONE)
                ->shift = 8;
            x64_record_emit_three_registers(e, X64_OP_FADD, 8, d, d, x);
            return;
        }
        __attribute__((fallthrough));
    case vir::Op::S2f: {
        int from = x64_vir_type_size(L->function->insns[i->a].type);
        if (i->op == vir::Op::U2f) {
            x64_record_emit_three_registers(
                e, X64_OP_MOV, 4, L->general_temporary, a, X64_REGISTER_NONE);
            a = L->general_temporary;
            from = 8;
        }
        x64_record_emit_three_registers(e, X64_OP_CVTI2F, sz, d, a,
                                        X64_REGISTER_NONE)
            ->shift = static_cast<uint8_t>(from);
        return;
    }
    case vir::Op::F2s:
    case vir::Op::F2u: {
        int to;
        if (i->op == vir::Op::F2u) {
            to = 8;
        } else {
            to = sz;
        }
        x64_record_emit_three_registers(e, X64_OP_CVTF2I, to, d, a,
                                        X64_REGISTER_NONE)
            ->shift = static_cast<uint8_t>(
            x64_vir_type_size(L->function->insns[i->a].type));
        if (i->op == vir::Op::F2u)
            x64_record_emit_three_registers(e, X64_OP_MOV, 4, d, d,
                                            X64_REGISTER_NONE);
        return;
    }
    case vir::Op::Fneg:
    case vir::Op::Fabs: {
        bool wide = vir::type_element(i->type) == vir::Type::F64;
        std::array<char, 240> text;
        int selected_12;
        if (i->op == vir::Op::Fneg) {
            if (wide) {
                selected_12 = 63;
            } else {
                selected_12 = 31;
            }
        } else {
            selected_12 = 1;
        }
        const char *selected_13;
        if (i->op == vir::Op::Fneg) {
            if (wide) {
                selected_13 = "psllq";
            } else {
                selected_13 = "pslld";
            }
        } else if (wide) {
            selected_13 = "psrlq";
        } else {
            selected_13 = "psrld";
        }
        const char *selected_14;
        if (i->op == vir::Op::Fneg) {
            selected_14 = "pxor";
        } else {
            selected_14 = "pand";
        }
        snprintf(text.data(), sizeof text,
                 "\tpcmpeqd %%xmm14, %%xmm14\n\t%s $%d, %%xmm14\n\t%s %%xmm%d, "
                 "%%xmm14\n\tmovaps %%xmm14, %%xmm%d\n",
                 selected_13, selected_12, selected_14, a - XMM0, d - XMM0);
        x64_vir_text_append(L, text.data());
        return;
    }
    case vir::Op::Fsqrt:
        if (vir::type_is_vector(i->type)) {
            std::array<char, 100> text;
            const char *selected_15;
            if (i->type == vir::Type::F32x4) {
                selected_15 = "sqrtps";
            } else {
                selected_15 = "sqrtpd";
            }
            snprintf(text.data(), sizeof text, "\t%s %%xmm%d, %%xmm%d\n",
                     selected_15, a - XMM0, d - XMM0);
            x64_vir_text_append(L, text.data());
        } else
            x64_record_emit_three_registers(e, X64_OP_FSQRT, sz, d, a,
                                            X64_REGISTER_NONE);
        return;
    case vir::Op::Vs2f:
        if (i->type == vir::Type::F32x4) {
            std::array<char, 100> text;
            snprintf(text.data(), sizeof text, "\tcvtdq2ps %%xmm%d, %%xmm%d\n",
                     a - XMM0, d - XMM0);
            x64_vir_text_append(L, text.data());
        } else {
            std::array<char, 100> text;
            snprintf(text.data(), sizeof text,
                     "\tpshufd $78, %%xmm%d, %%xmm14\n", a - XMM0);
            x64_vir_text_append(L, text.data());
            x64_record_emit_three_registers(
                e, X64_OP_MOV, 8, L->general_temporary, a, X64_REGISTER_NONE);
            x64_record_emit_three_registers(
                e, X64_OP_CVTI2F, 8, d, L->general_temporary, X64_REGISTER_NONE)
                ->shift = 8;
            x64_record_emit_three_registers(e, X64_OP_MOV, 8,
                                            L->general_temporary, XMM0 + 14,
                                            X64_REGISTER_NONE);
            x64_record_emit_three_registers(e, X64_OP_CVTI2F, 8, XMM15,
                                            L->general_temporary,
                                            X64_REGISTER_NONE)
                ->shift = 8;
            snprintf(text.data(), sizeof text, "\tunpcklpd %%xmm15, %%xmm%d\n",
                     d - XMM0);
            x64_vir_text_append(L, text.data());
        }
        return;
    /* the accumulator is the destination; a 256-bit one is computed on zmm,
	 * whose upper lanes nothing reads */
    case vir::Op::X86Dot: {
        std::array<char, 160> text;
        int third = x64_vir_register_number(p[2]);
        int into = d;
        bool memory = L->vector_load && i->c == L->vector_load;
        const char *copy = "vmovdqa64";
        char letter = 'z';
        if (i->flags & (vir::VIR_INSN_FLAG_DOT_MASK_BLEND_PS |
                        vir::VIR_INSN_FLAG_DOT_MASK_BLEND_D)) {
            /* the mask's 16 bits to k1, then b where they are set, else a */
            const char *blend = "vblendmps";

            if (i->flags & vir::VIR_INSN_FLAG_DOT_MASK_BLEND_D)
                blend = "vpblendmd";
            snprintf(text.data(), sizeof text,
                     "\tkmovw\t%%%s, %%k1\n\t%s\t%%zmm%d, %%zmm%d, "
                     "%%zmm%d{%%k1}\n",
                     x64_register_names_32[third], blend, x64_vector_index(c),
                     x64_vector_index(a), x64_vector_index(d));
            x64_vir_text_append(L, text.data());
            return;
        }
        if (i->flags & vir::VIR_INSN_FLAG_DOT_BLEND) {
            /* the four-operand form writes only its destination */
            snprintf(text.data(), sizeof text,
                     "\tvblendvps\t%%ymm%d, %%ymm%d, %%ymm%d, %%ymm%d\n",
                     x64_vector_index(third), x64_vector_index(c),
                     x64_vector_index(a), x64_vector_index(d));
            x64_vir_text_append(L, text.data());
            return;
        }
        if ((i->flags & vir::VIR_INSN_FLAG_DOT_FMA) &&
            i->type == vir::Type::I64x4) {
            copy = "vmovaps";
            letter = 'y';
        }

        if (d != a && (d == c || (!memory && d == third)))
            into = XMM0 + 15;
        if (into != a) {
            snprintf(text.data(), sizeof text, "\t%s\t%%%cmm%d, %%%cmm%d\n",
                     copy, letter, x64_vector_index(a), letter,
                     x64_vector_index(into));
            x64_vir_text_append(L, text.data());
        }
        const char *accumulate = "vpdpbusd";
        /* (the fused multiply-add of a ymm value is the VEX instruction;
           a 256-bit vpdpbusd is computed on zmm) */
        char reg = 'z';
        if (i->flags & vir::VIR_INSN_FLAG_DOT_PERMI2PD) {
            accumulate = "vpermi2pd";
        } else if (i->flags & vir::VIR_INSN_FLAG_DOT_FMA) {
            accumulate = "vfmadd231ps";
            if (i->type == vir::Type::I64x4)
                reg = 'y';
        }
        if (memory)
            snprintf(text.data(), sizeof text, "\t%s\t%s, %%%cmm%d, %%%cmm%d\n",
                     accumulate, L->vector_address, reg, x64_vector_index(c),
                     reg, x64_vector_index(into));
        else
            snprintf(text.data(), sizeof text,
                     "\t%s\t%%%cmm%d, %%%cmm%d, %%%cmm%d\n", accumulate, reg,
                     x64_vector_index(third), reg, x64_vector_index(c), reg,
                     x64_vector_index(into));
        L->vector_load = 0;
        x64_vir_text_append(L, text.data());
        if (into != d) {
            snprintf(text.data(), sizeof text, "\t%s\t%%%cmm%d, %%%cmm%d\n",
                     copy, letter, x64_vector_index(into), letter,
                     x64_vector_index(d));
            x64_vir_text_append(L, text.data());
        }
        return;
    }
    case vir::Op::Vbitsel: {
        std::array<char, 300> text;
        snprintf(text.data(), sizeof text,
                 "\tmovaps %%xmm%d, %%xmm14\n\tmovaps %%xmm%d, %%xmm15\n"
                 "\tpand %%xmm%d, %%xmm14\n\tpandn %%xmm%d, %%xmm15\n\tpor "
                 "%%xmm14, %%xmm15\n\tmovaps %%xmm15, %%xmm%d\n",
                 a - XMM0, a - XMM0, c - XMM0,
                 x64_vir_register_number(p[2]) - XMM0, d - XMM0);
        x64_vir_text_append(L, text.data());
        return;
    }
    case vir::Op::Vfcmp: {
        int cc = i->flags & 15;
        bool swap = cc == 4 || cc == 5;
        int pred;
        if (cc == 0) {
            pred = 0;
        } else if (cc == 1 || cc == 7) {
            pred = 4;
        } else if (cc == 2 || cc == 4) {
            pred = 1;
        } else if (cc == 6) {
            pred = 3;
        } else {
            pred = 2;
        }
        const char *op;
        if (i->type == vir::Type::I32x4) {
            op = "cmpps";
        } else {
            op = "cmppd";
        }
        std::array<char, 300> text;
        snprintf(text.data(), sizeof text,
                 "\tmovaps %%xmm%d, %%xmm14\n\t%s $%d, %%xmm%d, %%xmm14\n",
                 (swap ? c : a) - XMM0, op, pred, (swap ? a : c) - XMM0);
        x64_vir_text_append(L, text.data());
        if (cc == 7) {
            snprintf(text.data(), sizeof text,
                     "\tmovaps %%xmm%d, %%xmm15\n\t%s $7, %%xmm%d, "
                     "%%xmm15\n\tpand %%xmm15, %%xmm14\n",
                     a - XMM0, op, c - XMM0);
            x64_vir_text_append(L, text.data());
        }
        x64_mov(e, d, XMM0 + 14);
        return;
    }
    case vir::Op::Vicmp: {
        int cc = i->flags & 15;
        bool words = i->type == vir::Type::I16x8;
        const char *equal = "pcmpeqd", *greater = "pcmpgtd";
        const char *sign_bits = "pslld $31";
        if (words) {
            equal = "pcmpeqw";
            greater = "pcmpgtw";
            sign_bits = "psllw $15";
        }
        if (cc >= 6) {
            /* ult ule ugt uge: slt sle sgt sge of the operands with their
               sign bits flipped (SSE2 has no unsigned compare) */
            int signed_cc = cc - 4;
            bool swapped = signed_cc == 2 || signed_cc == 5;
            bool inverted = signed_cc == 3 || signed_cc == 5;
            std::array<char, 400> text;
            snprintf(text.data(), sizeof text,
                     "\tpcmpeqd %%xmm15, %%xmm15\n\t%s, %%xmm15\n"
                     "\tmovaps %%xmm%d, %%xmm14\n\tpxor %%xmm15, %%xmm14\n"
                     "\tpxor %%xmm%d, %%xmm15\n",
                     sign_bits, a - XMM0, c - XMM0);
            x64_vir_text_append(L, text.data());
            /* xmm14: a', xmm15: c' */
            if (swapped)
                snprintf(text.data(), sizeof text,
                         "\t%s %%xmm14, %%xmm15\n\tmovaps %%xmm15, %%xmm14\n",
                         greater);
            else
                snprintf(text.data(), sizeof text, "\t%s %%xmm15, %%xmm14\n",
                         greater);
            x64_vir_text_append(L, text.data());
            if (inverted)
                x64_vir_text_append(
                    L, "\tpcmpeqd %xmm15, %xmm15\n\tpxor %xmm15, %xmm14\n");
            x64_mov(e, d, XMM0 + 14);
            return;
        }
        bool swap = cc == 2 || cc == 5, invert = cc == 1 || cc == 3 || cc == 5;
        std::array<char, 260> text;
        const char *selected_16;
        if (cc < 2) {
            selected_16 = equal;
        } else {
            selected_16 = greater;
        }
        snprintf(text.data(), sizeof text,
                 "\tmovaps %%xmm%d, %%xmm14\n\t%s %%xmm%d, %%xmm14\n",
                 (swap ? c : a) - XMM0, selected_16, (swap ? a : c) - XMM0);
        x64_vir_text_append(L, text.data());
        if (invert)
            x64_vir_text_append(
                L, "\tpcmpeqd %xmm15, %xmm15\n\tpxor %xmm15, %xmm14\n");
        x64_mov(e, d, XMM0 + 14);
        return;
    }
    case vir::Op::Vsplat: {
        std::array<char, 160> s;
        int lane = x64_vir_type_size(vir::type_element(i->type));
        int64_t k;

        if (vir::type_size(i->type) > 16) { /* the 64 bits to all lanes */
            char r = 'y';

            if (i->type == vir::Type::I64x8) {
                snprintf(s.data(), sizeof s, "\tvpbroadcastq\t%%%s, %%zmm%d\n",
                         x64_register_names_64[a], x64_vector_index(d));
                x64_vir_text_append(L, s.data());
                return;
            }
            x64_record_emit_three_registers(e, X64_OP_MOV, 8, d, a,
                                            X64_REGISTER_NONE);
            snprintf(s.data(), sizeof s, "\tvpbroadcastq\t%%xmm%d, %%%cmm%d\n",
                     d - XMM0, r, d - XMM0);
            x64_vir_text_append(L, s.data());
            return;
        }
        if (x64_vir_value_immediate(L->function, i->a, &k) && !k) {
            snprintf(s.data(), sizeof s, "\tpxor\t%%xmm%d, %%xmm%d\n", d - XMM0,
                     d - XMM0);
            x64_vir_text_append(L, s.data());
            return;
        }
        x64_record_emit_three_registers(e, X64_OP_MOV, lane, d, a,
                                        X64_REGISTER_NONE);
        if (i->type == vir::Type::I16x8) { /* the low word to all eight */
            snprintf(s.data(), sizeof s, "\tpshuflw\t$0, %%xmm%d, %%xmm%d\n",
                     d - XMM0, d - XMM0);
            x64_vir_text_append(L, s.data());
        }
        const char *selected_17;
        if (lane == 4) {
            selected_17 = "pshufd";
        } else {
            selected_17 = "shufpd";
        }
        snprintf(s.data(), sizeof s, "\t%s\t$0, %%xmm%d, %%xmm%d\n",
                 selected_17, d - XMM0, d - XMM0);
        x64_vir_text_append(L, s.data());
        return;
    }
    case vir::Op::Vseries: {
        /* Construct the lane numbers with SSE2, without a constant pool. */
        std::array<char, 240> s;
        int64_t selected_18;
        if (i->type == vir::Type::I32x4) {
            selected_18 = 0x0000000100000000LL;
        } else {
            selected_18 = 0;
        }
        x64_record_emit_move_immediate(e, L->general_temporary, selected_18);
        x64_record_emit_three_registers(
            e, X64_OP_MOV, 8, d, L->general_temporary, X64_REGISTER_NONE);
        int64_t selected_19;
        if (i->type == vir::Type::I32x4) {
            selected_19 = 0x0000000300000002LL;
        } else {
            selected_19 = 1;
        }
        x64_record_emit_move_immediate(e, L->general_temporary, selected_19);
        x64_record_emit_three_registers(e, X64_OP_MOV, 8, (XMM0 + 14),
                                        L->general_temporary,
                                        X64_REGISTER_NONE);
        snprintf(s.data(), sizeof s, "\tpunpcklqdq\t%%xmm14, %%xmm%d\n",
                 d - XMM0);
        x64_vir_text_append(L, s.data());
        return;
    }
    case vir::Op::Smulhi:
    case vir::Op::Umulhi:
        x64_record_emit_three_registers(e, X64_OP_MOV, sz, R11, c,
                                        X64_REGISTER_NONE);
        int selected_20;
        if (i->op == vir::Op::Smulhi) {
            selected_20 = X64_OP_SMULW;
        } else {
            selected_20 = X64_OP_MULW;
        }
        x64_record_emit_three_registers(e, selected_20, sz, X64_REGISTER_NONE,
                                        R11, X64_REGISTER_NONE);
        return;
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Srem:
    case vir::Op::Urem: {
        bool sign = i->op == vir::Op::Sdiv || i->op == vir::Op::Srem;
        x64_record_emit_three_registers(e, X64_OP_MOV, sz, R11, c,
                                        X64_REGISTER_NONE);
        if (sign)
            x64_record_emit_three_registers(e, X64_OP_CQO, sz, RDX, RAX,
                                            X64_REGISTER_NONE);
        else
            x64_record_emit_three_registers(e, X64_OP_XOR, 4, RDX, RDX, RDX);
        int selected_21;
        if (sign) {
            selected_21 = X64_OP_IDIV;
        } else {
            selected_21 = X64_OP_DIV;
        }
        x64_record_emit_three_registers(e, selected_21, sz, X64_REGISTER_NONE,
                                        R11, X64_REGISTER_NONE);
        return;
    }
    case vir::Op::Vinsert: {
        std::array<char, 320> text;
        int width = x64_vir_type_size(vir::type_element(i->type));
        static std::array<const unsigned, 4> swap32 = {228, 225, 198, 39};
        unsigned perm;
        if (width == 4) {
            perm = swap32[i->c];
        } else if (i->c) {
            perm = 78;
        } else {
            perm = 228;
        }
        int64_t k;

        /* zero into the upper 64-bit lane: movq keeps the lower and clears
		 * it (the zero extension of an 8-byte load) */
        if (width == 8 && i->c &&
            x64_vir_value_immediate(L->function, i->b, &k) && !k) {
            snprintf(text.data(), sizeof text, "\tmovq\t%%xmm%d, %%xmm%d\n",
                     a - XMM0, d - XMM0);
            x64_vir_text_append(L, text.data());
            return;
        }
        /* Save the scalar first: the result may share its register. Swap the
		 * destination lane to lane zero, replace just that lane, then swap back. */
        x64_record_emit_three_registers(e, X64_OP_MOV, width, XMM0 + 14, c,
                                        X64_REGISTER_NONE);
        const char *selected_22;
        if (width == 4) {
            selected_22 = "movss";
        } else {
            selected_22 = "movsd";
        }
        snprintf(text.data(), sizeof text,
                 "\tpshufd $%u, %%xmm%d, %%xmm15\n\t%s %%xmm14, "
                 "%%xmm15\n\tpshufd $%u, %%xmm15, %%xmm%d\n",
                 perm, a - XMM0, selected_22, perm, d - XMM0);
        x64_vir_text_append(L, text.data());
        return;
    }
    case vir::Op::Vextract: {
        std::array<char, 160> text;
        snprintf(text.data(), sizeof text,
                 "\tmovaps %%xmm%d, %%xmm14\n\tpsrldq $%d, %%xmm14\n", a - XMM0,
                 static_cast<int>(i->b) * x64_vir_type_size(i->type));
        x64_vir_text_append(L, text.data());
        x64_record_emit_three_registers(e, X64_OP_MOV,
                                        x64_vir_type_size(i->type), d,
                                        XMM0 + 14, X64_REGISTER_NONE);
        return;
    }
    case vir::Op::Vrev: {
        std::array<char, 160> s;
        snprintf(s.data(), sizeof s, "\tpshufd\t$%d, %%xmm%d, %%xmm%d\n",
                 x64_vir_type_size(vir::type_element(i->type)) == 4 ? 27 : 78,
                 a - XMM0, d - XMM0);
        x64_vir_text_append(L, s.data());
        return;
    }
    case vir::Op::Vreduce: {
        std::array<char, 320> s;
        bool narrow = i->type == vir::Type::I32;
        const char *selected_23;
        if (narrow) {
            selected_23 = "paddd";
        } else {
            selected_23 = "paddq";
        }
        snprintf(s.data(), sizeof s,
                 "\tpshufd\t$78, %%xmm%d, %%xmm14\n\t%s\t%%xmm%d, %%xmm14\n",
                 a - XMM0, selected_23, a - XMM0);
        x64_vir_text_append(L, s.data());
        if (narrow) {
            x64_vir_text_append(
                L, "\tpshufd\t$177, %xmm14, %xmm15\n\tpaddd\t%xmm15, %xmm14\n");
        }
        x64_record_emit_three_registers(e, X64_OP_MOV, sz, d, (XMM0 + 14),
                                        X64_REGISTER_NONE);
        return;
    }
    case vir::Op::Axadd:
    case vir::Op::Axchg: {
        int w = 1 << VIR_INSN_FLAG_WIDTH_LOG2(i->flags);

        x64_record_emit_three_registers(e, X64_OP_MOV, sz, L->general_temporary,
                                        c, X64_REGISTER_NONE);
        int selected_24;
        if (i->op == vir::Op::Axadd) {
            selected_24 = X64_OP_XADD;
        } else {
            selected_24 = X64_OP_XCHG;
        }
        x64_record_emit_three_registers(e, selected_24, w, L->general_temporary,
                                        a, X64_REGISTER_NONE);
        if (w <
            sz) /* a narrower access: the old value extended as a load's (flag S) */
            x64_record_emit_three_registers(
                e, X64_OP_EXT, w, d, L->general_temporary, X64_REGISTER_NONE)
                ->condition = (i->flags & vir::VIR_INSN_FLAG_MS) != 0;
        else
            x64_record_emit_three_registers(
                e, X64_OP_MOV, sz, d, L->general_temporary, X64_REGISTER_NONE);
        return;
    }
    case vir::Op::Acas: {
        int w = 1 << VIR_INSN_FLAG_WIDTH_LOG2(i->flags);

        x64_record_emit_three_registers(e, X64_OP_CMPXCHG, w, X64_REGISTER_NONE,
                                        a, x64_vir_register_number(p[2]));
        if (w < sz) /* the old value in rax, extended as a load's (flag S) */
            x64_record_emit_three_registers(e, X64_OP_EXT, w, RAX, RAX,
                                            X64_REGISTER_NONE)
                ->condition = (i->flags & vir::VIR_INSN_FLAG_MS) != 0;
        return;
    }
    case vir::Op::Afence:
        x64_record_emit(e, X64_OP_MFENCE);
        return;
    case vir::Op::Astore:
        x64_record_emit_three_registers(
            e, X64_OP_MOV,
            sz = x64_vir_type_size(L->function->insns[i->b].type),
            L->general_temporary, c, X64_REGISTER_NONE);
        x64_record_emit_three_registers(
            e, X64_OP_XCHG, 1 << VIR_INSN_FLAG_WIDTH_LOG2(i->flags),
            L->general_temporary, a, X64_REGISTER_NONE);
        return;
    case vir::Op::Popcnt:
        x64_record_emit_three_registers(e, X64_OP_POPCNT, sz, d, a,
                                        X64_REGISTER_NONE);
        return;
    case vir::Op::Bswap:
        x64_record_emit_three_registers(e, X64_OP_BSWAP, sz, d, a,
                                        X64_REGISTER_NONE);
        return;
    case vir::Op::Ctz:
    case vir::Op::Clz: {
        int selected_25;
        if (i->op == vir::Op::Ctz) {
            selected_25 = X64_OP_BSF;
        } else {
            selected_25 = X64_OP_BSR;
        }
        x64_record_emit_three_registers(e, selected_25, sz, d, a,
                                        X64_REGISTER_NONE);
    }
        if (i->op == vir::Op::Clz)
            x64_record_emit_three_registers(e, X64_OP_XORI, 4, d, d,
                                            X64_REGISTER_NONE)
                ->immediate = sz * 8 - 1;
        return;
    case vir::Op::Longjmp: { /* (the buffer as x64_longjmp reads it) */
        codegen_lvalue b0 = {.kind = CODEGEN_LVALUE_REGISTER,
                             .register_number = static_cast<uint8_t>(a)},
                       b1 = b0, b2 = b0;
        b1.offset = 8, b2.offset = 16;
        x64_record_emit_memory(e, X64_OP_LD, 8, L->general_temporary, &b1,
                               false);
        x64_record_emit_memory(e, X64_OP_LD, 8, RSP, &b2, false);
        x64_record_emit_memory(e, X64_OP_LD, 8, RBP, &b0, false);
        x64_record_emit_three_registers(e, X64_OP_JMPR, 8, X64_REGISTER_NONE,
                                        L->general_temporary,
                                        X64_REGISTER_NONE);
        return;
    }
    case vir::Op::Ibr:
        x64_record_emit_three_registers(e, X64_OP_JMPR, 8, X64_REGISTER_NONE, a,
                                        X64_REGISTER_NONE);
        /* Static initializers and &&label name these entry points. A normal
		 * branch to the same C label has its own parallel copies. */
        for (uint32_t k = 0; k < L->function->extra[i->c]; k++) {
            uint32_t target = L->function->extra[i->c + 1 + k];
            x64_named(e, e->vir_builder->indirect_targets[k].reference);
            x64_jump(e, x64_vir_edge_target(L, b, k, target));
        }
        return;
    case vir::Op::Switch:
        x64_vir_switch_lower(L, b, i, a);
        return;
    case vir::Op::Br:
        x64_vir_edge_emit(L, b, 0);
        x64_vir_goto_emit(L, b, i->a);
        return;
    case vir::Op::Brif: {
        uint32_t yes = x64_vir_edge_target(L, b, 0, i->b),
                 no = x64_vir_edge_target(L, b, 1, i->c), nt = i->c;
        uint32_t next = x64_vir_block_next(L);
        uint8_t cc;
        /* an equal or unequal float compare in front of this branch, its
           flags still live: jumps on the flags, not a boolean tested */
        if (L->fsetcc_value == i->a && L->fsetcc_block == b && v == i->a + 1 &&
            L->uses[i->a] == 1 && L->allocation->slot[i->a] == VIR_BLOCK_NONE &&
            L->test_value != v) {
            bool intact = true;

            for (uint32_t k = L->fsetcc_record + 1;
                 k < e->x64_context->record_count; k++)
                if (x64_record_effects(e, &e->x64_context->records[k]).flags &
                    (RECORD_EFFECT_WRITES_FLAGS | RECORD_EFFECT_BARRIER |
                     RECORD_EFFECT_CALL)) {
                    intact = false;
                    break;
                }
            if (intact) {
                bool unequal =
                    e->x64_context->records[L->fsetcc_record].condition == 1;
                uint32_t go = yes, other = no;
                uint32_t other_target = i->c;

                memmove(&e->x64_context->records[L->fsetcc_record],
                        &e->x64_context->records[L->fsetcc_record + 1],
                        (e->x64_context->record_count - L->fsetcc_record - 1) *
                            sizeof(record));
                e->x64_context->record_count--;
                L->fsetcc_value = 0;
                L->test_value = 0;
                /* une: not equal or unordered goes to yes; oeq: those go to no */
                if (!unequal) {
                    go = no;
                    other = yes;
                    other_target = i->b;
                }
                record *r1 = x64_record_emit(e, X64_OP_JCC);

                r1->condition = X64_CONDITION_NE;
                r1->label = go;
                record *r2 = x64_record_emit(e, X64_OP_JCC);

                r2->condition = X64_CONDITION_P;
                r2->label = go;
                if (other == L->label[L->chase[other_target]])
                    x64_vir_goto_emit(L, b, other_target);
                else
                    x64_jump(e, other);
                return;
            }
        }
        if (L->test_value == v) {
            cc = X64_CONDITION_NE;
        } else {
            cc = x64_vir_condition_lower(L, b, v, i->a, a);
        }
        L->test_value = 0;
        /* Let the next placed block fall through, including the true edge.
		 * A deferred edge-copy stub is a different label and cannot fall through. */
        if (next != VIR_BLOCK_NONE && yes == L->label[next]) {
            uint32_t swap = yes;
            yes = no;
            no = swap;
            cc ^= 1;
            nt = i->b;
        } else if ((next == VIR_BLOCK_NONE || no != L->label[next]) &&
                   nt == i->c && L->position[i->c] <= L->position[b] &&
                   L->position[i->b] > L->position[b]) {
            /* neither falls through and the false edge goes back: the
			 * conditional jump takes it, one branch per iteration */
            uint32_t swap = yes;
            yes = no;
            no = swap;
            cc ^= 1;
            nt = i->b;
        }
        record *r = x64_record_emit(e, X64_OP_JCC);
        r->condition = cc;
        r->label = yes;
        if (no == L->label[L->chase[nt]])
            x64_vir_goto_emit(L, b, nt);
        else
            x64_jump(e, no);
        return;
    }
    case vir::Op::Ret:
        x64_vir_x87_result_move(L, L->function->signature, true);
        if (L->uses_ymm &&
            !x64_vir_passes_wide(L->function, L->function->signature, true))
            x64_vir_text_append(L, "\tvzeroupper\n");
        x64_jump(e, L->ret);
        return;
    case vir::Op::Trap:
        x64_record_emit(e, X64_OP_UD2);
        return;
    default:
        VBUG("unhandled opcode in x64 lowering");
    }
}
