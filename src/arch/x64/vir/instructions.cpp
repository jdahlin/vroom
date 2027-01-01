/* x86-64 lowering of VIR: one instruction. */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <utility>
#include "common/fail.h"
#include "common/literal.h"

module codegen;

import :internal;
import :x64_lowering;

extern "C++" {

namespace codegen
{

/* whether signature sig puts a 32- or 64-byte vector in a register: among its
   arguments, or (result) as its result */
static bool x64_vir_passes_wide(const vir::Function *f, uint32_t sig,
                                bool result)
{
    uint32_t first = 0, count = 1;
    if (!result)
        first = 1, count = vir::signature_group_count(f->extra[sig]);
    for (uint32_t k = first; k < first + count; k++) {
        uint32_t w0 = f->extra[sig + 1 + 2 * k];
        if (vir::group_kind(w0) == vir::VirGroupReg &&
            vir::group_class(w0, 0) >= vir::VirClassV256)
            return true;
    }
    return false;
}

/* Carry a folded load address through its comparison or endian conversion. */
static void x64_vir_load_address(X64VirContext *context, uint32_t value,
                                 int reg)
{
    if (context->memory_value == value) {
        context->memory_value = 0;
        return;
    }
    CodegenLvalue at = x64_vir_memory_operand(context, value, reg);
    uint32_t reference = 0;
    context->memory_base =
        x64_memory_base_register(context->context, &at, &reference);
    context->memory_offset = at.offset;
    context->memory_reference = reference;
    context->memory_is_indexed = false;
    context->memory_shift = 0;
}

/* The instruction behind the add or sub v is the compare that asks for its carry or borrow
 * (the builder's carry placement puts it there): v is emitted as add or sub, not lea, and the
 * compare reads CF, set by a carry and by a borrow alike. */
static bool x64_vir_carry_follows(X64VirContext *context, uint32_t b,
                                  uint32_t v)
{
    const vir::Function *f = context->function;
    const vir::Insn *i = &f->insns[v], *k = nullptr;
    vir::Carry kind{};

    if (!context->context->unit->options->optimize.carry_flags ||
        v + 1 >= f->blocks[b].first + f->blocks[b].insn_count ||
        (i->type != vir::Type::I32 && i->type != vir::Type::I64))
        return false;
    k = &f->insns[v + 1];
    if (k->op == vir::Op::Carry) {
        context->carry_value = v + 1;
        context->carry_is_set = true;
        return true;
    }
    if (k->op != vir::Op::Icmp || context->compare_memory_value == v + 1 ||
        (k->flags & vir::VirInsnFlagLowHalf && i->type != vir::Type::I32))
        return false;
    kind = vir::carry_compare_kind(i->op, v, i->a, i->b, k->flags & 15, k->a,
                                   k->b);
    if (kind == vir::Carry::None)
        return false;
    context->carry_value = v + 1;
    context->carry_is_set = kind == vir::Carry::Set;
    return true;
}

/* cvtsi2ss, cvtss2sd and sqrtss write the low lane of d and keep the rest, so they wait for what
   wrote d last: in a loop the round before.  xorps d, d first, which waits for nothing, as LLVM's
   BreakFalseDeps does from -O1 (at -Oz not) */
static void x64_vir_float_wait_break(X64VirContext *context, int d, int source)
{
    const cc::Options *options = context->context->unit->options;

    if (options->opt && !options->minimum_size && d != source)
        x64_record_emit_three_registers(context->context, X64OpFxor, 16, d, d,
                                        d);
}

/* bsf, bsr, tzcnt and blsr's kin wait for what wrote d last on some CPUs (arch/x64/tuning.h): xor d, d in front.
   It writes the flags, as they do */
static void x64_vir_scan_wait_break(X64VirContext *context, int d, int source)
{
    const cc::Options *options = context->context->unit->options;

    if (options->opt && !options->minimum_size && d != source &&
        options->x86_tuning.scan_waits_for_destination)
        x64_record_emit_three_registers(context->context, X64OpXor, 4, d, d, d);
}

/* d, a float of `size` bytes, from the integer of `from` bytes in general register a */
static void x64_vir_float_from_integer(X64VirContext *context, int size, int d,
                                       int a, int from)
{
    x64_vir_float_wait_break(context, d, a);
    x64_record_emit_three_registers(context->context, X64OpCvti2f, size, d, a,
                                    X64RegisterNone)
        ->shift = static_cast<uint8_t>(from);
}

/* What v and the instruction behind it, its one reader, are together (BitIdiom): one operation
   that reads x, of two that wait for each other otherwise, in every round of a loop over the ones
   of a number */
static BitIdiom x64_vir_bit_idiom(X64VirContext *context, uint32_t b,
                                  uint32_t v)
{
    const vir::Function *f = context->function;
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (!context->bmi || !context->context->unit->options->opt ||
        (in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
        context->uses[v] != 1 ||
        context->allocation->slot[v] != vir::BLOCK_NONE ||
        v + 1 >= f->blocks[b].first + f->blocks[b].insn_count)
        return BitIdiom::None;
    const vir::Insn &next = f->insns[v + 1];
    const bool is_and = next.op == vir::Op::And;
    if ((!is_and && next.op != vir::Op::Xor) || next.type != in.type ||
        (next.a != v && next.b != v) ||
        !x64_vir_fold_edits_check(context, b, v + 1, X64RegisterNone))
        return BitIdiom::None;
    uint32_t other = next.a;
    if (other == v)
        other = next.b;
    if (in.op == vir::Op::Not ||
        (in.op == vir::Op::Xor && x64_vir_value_immediate(f, in.b, &k) &&
         k == -1)) {
        /* (a constant is the immediate of an `and`) */
        if (is_and && !x64_vir_value_immediate(f, other, &k))
            return BitIdiom::Complement;
        return BitIdiom::None;
    }
    if (other != in.a)
        return BitIdiom::None;
    if (in.op == vir::Op::Neg && is_and)
        return BitIdiom::LowestOneAlone;
    if ((in.op != vir::Op::Add && in.op != vir::Op::Sub) ||
        !x64_vir_value_immediate(f, in.b, &k) ||
        k != (in.op == vir::Op::Add ? -1 : 1))
        return BitIdiom::None;
    if (is_and)
        return BitIdiom::LowestOneCleared;
    return BitIdiom::LowestOneMask;
}

/* d = the idiom whose number is in context->bit_source; `other` is what a complement is and'ed
   with */
static void x64_vir_bit_idiom_emit(X64VirContext *context, int size, int d,
                                   int other)
{
    const BitIdiom idiom = context->bit_idiom;
    const int source = context->bit_source;
    auto opcode = X64OpBlsr;

    context->bit_idiom = BitIdiom::None;
    if (idiom == BitIdiom::Complement) {
        x64_record_emit_three_registers(context->context, X64OpAndn, size, d,
                                        source, other);
        return;
    }
    if (idiom == BitIdiom::LowestOneAlone)
        opcode = X64OpBlsi;
    else if (idiom == BitIdiom::LowestOneMask)
        opcode = X64OpBlsmsk;
    x64_vir_scan_wait_break(context, d, source);
    x64_record_emit_three_registers(context->context, opcode, size, d, source,
                                    X64RegisterNone);
}

/* the bytes that icmp `in` compares */
static int compare_size(const vir::Function *f, const vir::Insn &in)
{
    if (in.flags & vir::VirInsnFlagLowHalf)
        return 4;
    return x64_vir_type_size(f->insns[in.a].type);
}

/* the instruction behind v compares it with 0 or -1: v is an add, whose flags the compare may
   read (x64_vir_flags_are_of_result), not a lea */
static bool x64_vir_compared_next(X64VirContext *context, uint32_t b,
                                  uint32_t v)
{
    const vir::Function *f = context->function;
    int64_t k = 0;

    if (v + 1 >= f->blocks[b].first + f->blocks[b].insn_count)
        return false;
    const vir::Insn &next = f->insns[v + 1];
    return next.op == vir::Op::Icmp && next.a == v &&
           x64_vir_value_immediate(f, next.b, &k) && (k == 0 || k == -1);
}

/* no record behind `record` writes the flags */
static bool flags_hold_since(X64VirContext *context, uint32_t record)
{
    CodegenContext *e = context->context;

    for (uint32_t k = record + 1; k < e->x64_context->record_count; k++)
        if (x64_record_effects(e, &e->x64_context->records[k]).flags &
            (RecordEffectWritesFlags | RecordEffectBarrier | RecordEffectCall))
            return false;
    return true;
}

/* the carry compare v finds the flags of its add or sub: nothing emitted since wrote them */
static bool x64_vir_carry_flags_hold(X64VirContext *context, uint32_t v)
{
    if (context->carry_value != v)
        return false;
    context->carry_value = 0;
    return flags_hold_since(context, context->carry_record);
}

/* v is whether the flags' carry is set, or is not: setb d.  A branch, a choice or an adc behind it
   reads the flags, and the setb goes when nothing else reads v */
static void carry_flag_set(X64VirContext *context, uint32_t b, uint32_t v,
                           int d, bool is_set)
{
    CodegenContext *e = context->context;
    uint8_t carry = X64ConditionAe;

    if (is_set)
        carry = X64ConditionB;
    context->compare_condition = v;
    context->compare_block = b;
    context->setcc_record = e->x64_context->record_count;
    if (is_set) {
        context->carry_bit = v;
        /* (a branch may have taken the setb away: from it on) */
        context->carry_bit_record = context->setcc_record - 1;
    }
    x64_record_emit_three_registers(e, X64OpSetcc, 4, d, X64RegisterNone,
                                    X64RegisterNone)
        ->condition = carry;
}

/* compare v, of the result of the operation on memory before it with 0: its flags say it */
static void zero_flags_set(X64VirContext *context, uint32_t b, uint32_t v,
                           int d)
{
    CodegenContext *e = context->context;
    uint8_t condition = X64ConditionE;

    switch (vir::int_condition(&context->function->insns[v])) {
    case vir::IntCondition::Ne:
        condition = X64ConditionNe;
        break;
    case vir::IntCondition::Slt:
        condition = X64ConditionS;
        break;
    case vir::IntCondition::Sge:
        condition = X64ConditionNs;
        break;
    default:
        break;
    }
    context->compare_condition = v;
    context->compare_block = b;
    context->setcc_record = e->x64_context->record_count;
    x64_record_emit_three_registers(e, X64OpSetcc, 4, d, X64RegisterNone,
                                    X64RegisterNone)
        ->condition = condition;
}

/* the bit `value`, in register `bit`, is the flags' carry; false: it is 0, whatever they are */
static bool carry_flag_make(X64VirContext *context, uint32_t value, int bit)
{
    int64_t k = 0;

    if (x64_vir_value_immediate(context->function, value, &k) && !(k & 1))
        return false;
    if (context->carry_bit == value &&
        flags_hold_since(context, context->carry_bit_record)) {
        if (context->uses[value] == 1 &&
            context->setcc_record == context->carry_bit_record + 1 &&
            context->compare_condition == value &&
            context->allocation->slot[value] == vir::BLOCK_NONE) {
            x64::vir_setcc_take_back(context, value);
            context->compare_condition = UINT32_MAX;
            context->carry_bit = 0;
        }
    } else
        x64_record_emit_three_registers(context->context, X64OpBt, 4,
                                        X64RegisterNone, bit, X64RegisterNone);
    return true;
}

/* ---- exceptions (SPEC-vir.md 8.8): the walker's table state (arch/x64/codegen/eh.cpp prints it) ---- */

/* the walker's node standing for landing pad b: b + 1 */
static uint32_t x64_vir_eh_pad_node(X64VirContext *context, uint32_t b)
{
    return b + 1;
}

/* the mark of landing pad b (node from x64_vir_eh_pad_node), made on first use */
static uint32_t x64_vir_eh_pad_mark(X64VirContext *context, uint32_t b,
                                    uint32_t node)
{
    WalkState *state = context->context->walk_state;

    (void)b;
    if (!state->eh_pad[node]) {
        state->eh_pad[node] = ++state->eh_marks;
        state->eh_action[node] = codegen_eh_vir_action_record(
            context->context, &state->eh_lsda, context->function, b);
    }
    return state->eh_pad[node];
}

/* the pad's mark, before any edit of the block: the unwinder enters here, rax the exception, rdx the selector */
void x64_vir_landing_pad_enter(X64VirContext *context, uint32_t b)
{
    x64_record_emit(context->context, X64OpEhmark)->label =
        x64_vir_eh_pad_mark(context, b, x64_vir_eh_pad_node(context, b));
}

static uint32_t x64_vir_eh_site_begin(X64VirContext *context,
                                      const vir::Insn *in)
{
    WalkState *state = context->context->walk_state;
    const vir::Function *f = context->function;
    uint32_t unwind = f->extra[in->c + 2 + f->extra[in->c]];

    uint32_t node = x64_vir_eh_pad_node(context, unwind),
             k = x64_eh_call_site_new(state);

    x64_vir_eh_pad_mark(context, unwind, node);
    state->eh_sites[k].node = node;
    state->eh_sites[k].cs_start = ++state->eh_marks;
    x64_record_emit(context->context, X64OpEhmark)->label =
        state->eh_sites[k].cs_start;
    return k + 1;
}

static void x64_vir_eh_site_end(X64VirContext *context, uint32_t site)
{
    WalkState *state = context->context->walk_state;

    state->eh_sites[site - 1].cs_end = ++state->eh_marks;
    x64_record_emit(context->context, X64OpEhmark)->label =
        state->eh_sites[site - 1].cs_end;
}

/* after an invoke's call: its result where it goes, then the normal edge (the unwind edge has no moves) */
static void x64_vir_invoke_finish(X64VirContext *context, uint32_t b,
                                  const vir::Insn *in, uint8_t res, int d)
{
    const vir::Function *f = context->function;
    uint32_t normal = f->extra[in->c + 1 + f->extra[in->c]];
    uint32_t g = context->allocation
                     ->edge_indices[context->allocation->slot_offsets[b] + 1];

    if (g != vir::BLOCK_NONE && context->allocation->edge[g].count) {
        uint32_t unwind = f->extra[in->c + 2 + f->extra[in->c]];
        snprintf(context->context->vir_builder->failure_detail,
                 sizeof context->context->vir_builder->failure_detail,
                 "unwind-edge count=%u preds=%u",
                 context->allocation->edge[g].count,
                 f->blocks[unwind].predecessor_count);
        x64_vir_fail(context,
                     virbuild_failure(VirbuildFailureExceptionsLowering));
    }
    if (in->type == vir::Type::Multi) {
        uint32_t g0 = context->allocation
                          ->edge_indices[context->allocation->slot_offsets[b]];
        if (g0 != vir::BLOCK_NONE && context->allocation->edge[g0].count) {
            snprintf(context->context->vir_builder->failure_detail,
                     sizeof context->context->vir_builder->failure_detail,
                     "invoke-multi-edge");
            x64_vir_fail(context,
                         virbuild_failure(VirbuildFailureExceptionsLowering));
        }
    }
    if (res !=
        vir::
            VirRegisterNone) { /* the result from rax or xmm0 (on the normal path only) */
        int from = Rax;

        if (vir::register_class(in->type))
            from = Xmm0;
        x64_vir_value_move(context, d, from,
                           static_cast<uint32_t>(in - f->insns));
    }
    /* (spilled at its definition: stored here, on the normal path, not after the branch) */
    auto v = static_cast<uint32_t>(in - f->insns);

    if (res != vir::VirRegisterNone &&
        context->allocation->slot[v] != vir::BLOCK_NONE &&
        context->allocation->spill_defined[v])
        x64_vir_slot_access(context, false, res, context->allocation->slot[v]);
    x64_vir_edge_emit(context, b, 0);
    x64_vir_goto_emit(context, b, normal);
}

namespace
{

/* an asm barrier's instruction (vir::BarrierKind) */
void x64_vir_barrier_text(X64VirContext *context, vir::BarrierKind kind)
{
    switch (kind) {
    case vir::BarrierKind::Int3:
        x64_vir_text_append(context, "\tint3\n");
        break;
    case vir::BarrierKind::Ud2:
        x64_vir_text_append(context, "\tud2\n");
        break;
    case vir::BarrierKind::Pause:
        x64_vir_text_append(context, "\tpause\n");
        break;
    case vir::BarrierKind::Nop:
        x64_vir_text_append(context, "\tnop\n");
        break;
    default:
        break;
    }
}

} // namespace
/* frameaddr, retaddr: rbp followed level times (a loop past 4), then the return address above
   it (x64_frame's sequence; the frame keeps rbp) */
static void x64_vir_frame_lower(X64VirContext *context, const vir::Insn *i,
                                int d)
{
    CodegenContext *e = context->context;
    uint32_t level = i->a;
    CodegenLvalue l = {.kind = CodegenLvalueRegister,
                       .register_number = static_cast<uint8_t>(d)};

    if (d == context->general_temporary)
        return; /* (no result) */
    if (e->x64_context->stack_pointer_frame) {
        /* (vir/function.cpp frame_may_be_walked: the number alone) */
        const CodegenLvalue frame = {.kind = CodegenLvalueFrame};
        x64_record_emit_memory(e, X64OpLea, 8, d, &frame, false);
        return;
    }
    x64_mov(e, d, Rbp);
    if (level <= 4) {
        for (uint32_t k = 0; k < level; k++)
            x64_record_emit_memory(e, X64OpLd, 8, d, &l, false);
    } else {
        int count = context->general_temporary;
        uint32_t loop = virbuild_walk_label_new(e);
        Record *j = nullptr;

        x64_record_emit_move_immediate(e, count, level);
        x64_label(e, loop);
        x64_record_emit_memory(e, X64OpLd, 8, d, &l, false);
        x64_record_emit_three_registers(e, X64OpSubi, 4, count, count,
                                        X64RegisterNone)
            ->immediate = 1;
        j = x64_record_emit(e, X64OpJcc);
        j->condition = X64ConditionNe;
        j->label = loop;
    }
    if (i->op == vir::Op::Retaddr) {
        l.offset = 8;
        x64_record_emit_memory(e, X64OpLd, 8, d, &l, false);
    } else if (!level && target_is_win64(e->compile_context)) {
        /* Windows: the establisher frame (rbp less the save area, as clang's
           llvm.frameaddress), which MinGW's setjmp hands UCRT's unwinding longjmp */
        x64_record_emit_three_registers(e, X64OpFrameaddr, 8, d,
                                        X64RegisterNone, X64RegisterNone);
    }
}

/* result = the number of operand's bit that `scan` (bsf, bsr) finds, or
   `none` for an operand of 0, whose result the scan leaves undefined, with
   the flag z set */
static void x64_vir_bit_scan(X64VirContext *context, const vir::Insn &in,
                             uint8_t scan, int none, int result, int operand)
{
    CodegenContext *e = context->context;
    const int size = x64_vir_type_size(in.type);

    if (in.flags & vir::VirInsnFlagNz) {
        x64_vir_scan_wait_break(context, result, operand);
        x64_record_emit_three_registers(e, scan, size, result, operand,
                                        X64RegisterNone);
        return;
    }
    const int found = context->general_temporary;
    x64_vir_scan_wait_break(context, found, operand);
    x64_record_emit_three_registers(e, scan, size, found, operand,
                                    X64RegisterNone);
    x64_record_emit_three_registers(e, X64OpMovi, 4, result, X64RegisterNone,
                                    X64RegisterNone)
        ->immediate = none;
    x64_record_emit_three_registers(e, X64OpCmov, size, result, result, found)
        ->condition = X64ConditionNe;
}

/* setjmp: rbp, the resume address and rsp to the buffer at a (x64_setjmp's layout); 0 in d,
   1 when longjmp comes back (every register then lost: the allocator saved what lives) */
static void x64_vir_setjmp_lower(X64VirContext *context, int a, int d)
{
    CodegenContext *e = context->context;
    uint32_t resume = virbuild_walk_label_new(e),
             done = virbuild_walk_label_new(e);
    CodegenLvalue b0 = {.kind = CodegenLvalueRegister,
                        .register_number = static_cast<uint8_t>(a)},
                  b1 = b0, b2 = b0;
    Record *r = nullptr;

    b1.offset = 8, b2.offset = 16;
    x64_record_emit_memory(e, X64OpSt, 8, Rbp, &b0, false);
    r = x64_record_emit(e, X64OpLeal);
    r->registers[0] = static_cast<uint8_t>(context->general_temporary);
    r->label = resume;
    x64_record_emit_memory(e, X64OpSt, 8, context->general_temporary, &b1,
                           false);
    x64_record_emit_memory(e, X64OpSt, 8, Rsp, &b2, false);
    x64_record_emit_move_immediate(e, d, 0);
    x64_jump(e, done);
    x64_label(e, resume);
    x64_record_emit(e, X64OpResumeFrame);
    x64_record_emit_move_immediate(e, d, 1);
    x64_label(e, done);
}

namespace
{
/* a result in st(0) (and st(1)) is xmm0 (and xmm1) in VIR (vir::GROUP_X87):
   moved between them through the stack below rsp, after the call or before
   the return */
void x64_vir_x87_result_move(X64VirContext *context, uint32_t signature,
                             bool to_x87)
{
    uint32_t w0 = context->function->extra[signature + 1];
    if (vir::group_kind(w0) != vir::VirGroupReg ||
        !(vir::group_flags(w0) & vir::GROUP_X87))
        return;
    static constexpr const char *const text[2][2] = {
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
    if (vir::group_piece_count(w0) == 2)
        pieces = 1;
    int direction = 0;
    if (to_x87)
        direction = 1;
    x64_vir_text_append(context, text[direction][pieces]);
}

/* the memory operand (r) */
CodegenLvalue x64_vir_x87_at(int r, int64_t offset)
{
    return VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueRegister,
                       .register_number = static_cast<uint8_t>(r), .align = 16,
                       .offset = static_cast<uint32_t>(offset));
}

/* an x87 instruction (SPEC-vir.md 7.6.3): its operands loaded from and its
   result stored to the objects at a and b, as the direct emitter's
   (arch/x64/codegen/fp.cpp); the x87 stack is empty before and after */
void x64_vir_x87_lower(X64VirContext *context, const vir::Insn *i, int d, int a,
                       int b)
{
    CodegenContext *e = context->context;
    CodegenLvalue ma = x64_vir_x87_at(a, 0), mb = x64_vir_x87_at(b, 0);
    int t = context->general_temporary;

    switch (vir::x87_code(i->c)) {
    case vir::X87Op::Add:
    case vir::X87Op::Subtract:
    case vir::X87Op::Multiply:
    case vir::X87Op::Divide: {
        static std::array<const int, 4> xf = {X64X87Add, X64X87Sub, X64X87Mul,
                                              X64X87Div};
        x64_x87(e, X64X87Ldt, &ma, 10);
        x64_x87(e, X64X87Ldt, &mb, 10);
        x64_x87(e, xf[std::to_underlying(vir::x87_code(i->c))], nullptr, 0);
        x64_x87(e, X64X87Stpt, &ma, 10);
        return;
    }
    case vir::X87Op::Negate:
    case vir::X87Op::SquareRoot: {
        int op = X64X87Chs;
        if (vir::x87_code(i->c) == vir::X87Op::SquareRoot)
            op = X64X87Sqrt;
        x64_x87(e, X64X87Ldt, &mb, 10);
        x64_x87(e, op, nullptr, 0);
        x64_x87(e, X64X87Stpt, &ma, 10);
        return;
    }
    case vir::X87Op::FromFloat: {
        int width = x64_vir_type_size(context->function->insns[i->b].type);
        x64_record_emit_memory(e, X64OpSt, width, b, &ma, false);
        x64_x87(e, X64X87Ld, &ma, width);
        x64_x87(e, X64X87Stpt, &ma, 10);
        return;
    }
    case vir::X87Op::FromInt:
        x64_record_emit_memory(e, X64OpSt, 8, b, &ma, false);
        x64_x87(e, X64X87Ild, &ma, 8);
        x64_x87(e, X64X87Stpt, &ma, 10);
        return;
    case vir::X87Op::ToFloat: {
        int width = x64_vir_type_size(i->type);
        x64_x87(e, X64X87Ldt, &ma, 10);
        x64_x87(e, X64X87Stp, &mb, width);
        x64_record_emit_memory(e, X64OpLd, width, d, &mb, false);
        return;
    }
    case vir::X87Op::ToInt: {
        /* truncation: the control word's rounding set to zero around fistp
           (the scratch: the control word at 0, the changed one at 2, the
           integer at 8) */
        CodegenLvalue changed = x64_vir_x87_at(b, 2),
                      integer = x64_vir_x87_at(b, 8);
        x64_x87(e, X64X87Stcw, &mb, 2);
        x64_record_emit_memory(e, X64OpLd, 2, t, &mb, false);
        x64_record_emit_three_registers(e, X64OpOri, 4, t, t, X64RegisterNone)
            ->immediate = 0xc00;
        x64_record_emit_memory(e, X64OpSt, 2, t, &changed, false);
        x64_x87(e, X64X87Ldcw, &changed, 2);
        x64_x87(e, X64X87Ldt, &ma, 10);
        int width = static_cast<int>(vir::x87_condition(i->c));
        x64_x87(e, X64X87Istp, &integer, width);
        x64_x87(e, X64X87Ldcw, &mb, 2);
        x64_record_emit_memory(e, X64OpLd, width, d, &integer, false);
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
            x64_x87(e, X64X87Ldz, nullptr, 0);
            x64_x87(e, X64X87Ldt, &ma, 10);
        } else if (swap) {
            x64_x87(e, X64X87Ldt, &ma, 10);
            x64_x87(e, X64X87Ldt, &mb, 10);
        } else {
            x64_x87(e, X64X87Ldt, &mb, 10);
            x64_x87(e, X64X87Ldt, &ma, 10);
        }
        x64_x87(e, X64X87Ucomip, nullptr, 0);
        x64_x87(e, X64X87Pop, nullptr, 0);
        if (cc < 2) {
            x64_record_emit_three_registers(e, X64OpFsetcc, 4, d,
                                            X64RegisterNone, X64RegisterNone)
                ->condition = static_cast<uint8_t>(cc);
            return;
        }
        uint8_t condition = X64ConditionAe;
        if (cc == 6)
            condition = X64ConditionP;
        else if (cc == 7)
            condition = X64ConditionNe;
        else if (cc == 2 || cc == 4)
            condition = X64ConditionA;
        x64_record_emit_three_registers(e, X64OpSetcc, 4, d, X64RegisterNone,
                                        X64RegisterNone)
            ->condition = condition;
        return;
    }
    }
    /* a code outside X87Op (a hand-written unit) */
    x64_vir_fail(context,
                 virbuild_failure(VirbuildFailureUnsupportedFloatingType));
}
} // namespace

/* d = a op c, vectors; one operand may be the load the lowering left in memory */
static void vector_operation_emit(X64VirContext *context, const vir::Insn &in,
                                  int d, int a, int c)
{
    const char *op = x64_vir_vector_mnemonic(in);
    if (context->vector_load &&
        (in.a == context->vector_load || in.b == context->vector_load)) {
        int first = a;
        if (in.b != context->vector_load)
            first = c; /* (they trade places) */
        x64_vir_simd_memory_emit(context, op, d, first,
                                 context->vector_address);
        context->vector_load = 0;
        return;
    }
    x64_vir_simd_emit(context, op, d, a, c);
}

/* the moves of one side of the run, in order; how many there are (emit: writes them) */
static uint32_t x64_vir_select_moves(CodegenContext *e, const X64SelectRun &run,
                                     bool yes, bool emit)
{
    uint32_t moves = 0;

    for (uint32_t k = 0; k < run.count; k++) {
        const X64SelectRun::Choice &choice = run.choice[k];
        int from = choice.no;
        if (yes)
            from = choice.yes;
        if (from == choice.result)
            continue;
        moves++;
        if (emit)
            x64_record_emit_three_registers(
                e, X64OpMov, choice.size, choice.result, from, X64RegisterNone);
    }
    return moves;
}

/* whether the moves of the side that is not `yes` may be made in front of the branch: none of them
   writes a register that this side then reads */
static bool x64_vir_select_moves_first(const X64SelectRun &run, bool yes)
{
    for (uint32_t k = 0; k < run.count; k++)
        for (uint32_t j = 0; j <= k; j++) {
            int read = run.choice[j].no;
            if (yes)
                read = run.choice[j].yes;
            if (run.choice[k].result == read)
                return false;
        }
    return true;
}

/* A select of floats or vectors, which have no cmov: a branch around the moves of one side, those of
   the other in front of it.  Selects of one condition in a row (the fields of `c ? a : b`) are
   written again as one, with one branch. */
static void x64_vir_vector_select(X64VirContext *context, uint32_t b,
                                  uint32_t v,
                                  const X64SelectRun::Choice &choice,
                                  int condition_register)
{
    CodegenContext *e = context->context;
    X64SelectRun &run = context->select_run;
    const uint32_t condition = context->function->insns[v].a;

    if (run.condition == condition && run.end == e->x64_context->record_count &&
        run.count < run.choice.size()) {
        e->x64_context->record_count = run.start;
    } else {
        run.count = 0;
        run.condition = condition;
        run.compare_flags = false;
        const uint32_t before = e->x64_context->record_count;
        run.code = x64_vir_condition_lower(context, b, v, condition,
                                           condition_register);
        run.start = e->x64_context->record_count;
        run.compare_flags = run.start == before &&
                            context->compare_condition == condition &&
                            context->compare_block == b;
        run.label = virbuild_walk_label_new(e);
        run.label_else = virbuild_walk_label_new(e);
    }
    run.choice[run.count++] = choice;
    /* (the last read of a comparison whose flags were read: no setcc, as x64_vir_condition_lower
       for the only one) */
    if (run.compare_flags && context->uses[condition] == run.count &&
        run.count > 1 &&
        context->allocation->slot[condition] == vir::BLOCK_NONE) {
        const uint32_t setcc = context->setcc_record;
        memmove(&e->x64_context->records[setcc],
                &e->x64_context->records[setcc + 1],
                (run.start - setcc - 1) * sizeof(Record));
        run.start--;
        e->x64_context->record_count = run.start;
        run.compare_flags = false;
        codegen::debug_rows_record_delete(e, setcc);
        virbuild_value_unwritten(&context->drv, condition);
    }
    const uint32_t yes_moves = x64_vir_select_moves(e, run, true, false),
                   no_moves = x64_vir_select_moves(e, run, false, false);
    const bool no_first = x64_vir_select_moves_first(run, true),
               yes_first = x64_vir_select_moves_first(run, false);
    /* the side in front, if one may be: the shorter */
    bool side = true;
    bool first = false;
    if (no_first && (!yes_first || no_moves <= yes_moves)) {
        first = true;
    } else if (yes_first) {
        first = true;
        side = false;
    } else if (!yes_moves) {
        side = false;
    }
    /* `side` is behind the branch */
    if (first)
        x64_vir_select_moves(e, run, !side, true);
    uint32_t behind = no_moves, others = yes_moves;
    if (side) {
        behind = yes_moves;
        others = no_moves;
    }
    if (behind) {
        Record *branch = x64_record_emit(e, X64OpJcc);
        branch->condition = run.code;
        if (side)
            branch->condition ^= 1;
        branch->label = run.label;
        const bool two_sides = !first && others;
        if (two_sides)
            branch->label = run.label_else;
        x64_vir_select_moves(e, run, side, true);
        if (two_sides) {
            x64_record_emit(e, X64OpJmp)->label = run.label;
            x64_label(e, run.label_else);
            x64_vir_select_moves(e, run, !side, true);
        }
        x64_label(e, run.label);
    }
    run.end = e->x64_context->record_count;
}

/* the only reader of v, a float compare for equality, is the branch or the integer select right behind
   it, which reads the flags: equal is ZF set and PF not */
static bool x64_vir_equality_is_flags(const X64VirContext *context, uint32_t b,
                                      uint32_t v)
{
    const vir::Function *f = context->function;
    const vir::Block &block = f->blocks[b];

    if (context->uses[v] != 1 ||
        context->allocation->slot[v] != vir::BLOCK_NONE ||
        v + 1 >= block.first + block.insn_count)
        return false;
    const vir::Insn &next = f->insns[v + 1];
    return next.a == v &&
           (next.op == vir::Op::Brif ||
            (next.op == vir::Op::Select && !vir::register_class(next.type)));
}

/* registers of an integer select */
struct X64SelectOperands {
    int result, yes, no, size;
};

/* select v on the float equality in front of it: two conditional moves on its flags, for unequal
   and for unordered; false where they are not live */
static bool x64_vir_select_by_equality(X64VirContext *context, uint32_t b,
                                       uint32_t v, X64SelectOperands at)
{
    CodegenContext *e = context->context;
    X64LoweringContext *x = e->x64_context;
    const uint32_t compare = context->function->insns[v].a;

    if (context->fsetcc_value != compare || context->fsetcc_block != b ||
        v != compare + 1 || !x64_vir_equality_is_flags(context, b, compare) ||
        context->fsetcc_record + 1 != x->record_count)
        return false;
    /* (what an unequal or unordered compare selects is moved in) */
    int equal = at.yes, other = at.no;
    if (x->records[context->fsetcc_record].condition == 1) {
        equal = at.no;
        other = at.yes;
    }
    x->record_count--;
    context->fsetcc_value = 0;
    if (other == at.result && equal != at.result) {
        x64_record_emit_three_registers(e, X64OpMov, 8, R11, other,
                                        X64RegisterNone);
        other = R11;
    }
    x64_record_emit_three_registers(e, X64OpCmov, at.size, at.result, equal,
                                    other)
        ->condition = X64ConditionNe;
    x64_record_emit_three_registers(e, X64OpCmov, at.size, at.result, at.result,
                                    other)
        ->condition = X64ConditionP;
    return true;
}

/* condition, of a compare whose operands changed places */
static uint8_t x64_condition_exchanged(uint8_t condition)
{
    switch (condition) {
    case X64ConditionB:
        return X64ConditionA;
    case X64ConditionA:
        return X64ConditionB;
    case X64ConditionAe:
        return X64ConditionBe;
    case X64ConditionBe:
        return X64ConditionAe;
    case X64ConditionL:
        return X64ConditionG;
    case X64ConditionG:
        return X64ConditionL;
    case X64ConditionGe:
        return X64ConditionLe;
    case X64ConditionLe:
        return X64ConditionGe;
    default:
        return condition;
    }
}

/* The compare just emitted is the one before it in the block, whose flags nothing changed since: it
   goes.  With its operands exchanged too; *condition is then the exchanged one. */
static void compare_again_drop(X64VirContext *context, uint32_t b,
                               uint8_t *condition)
{
    X64LoweringContext *x = context->context->x64_context;
    const uint32_t made = context->setcc_record, last = x->record_count - 1;

    if (context->compare_block != b || !made || made > last)
        return;
    const Record &one = x->records[made - 1], &again = x->records[last];
    if (one.opcode != again.opcode || one.size != again.size ||
        (again.opcode != X64OpCmp && again.opcode != X64OpCmpi &&
         again.opcode != X64OpTest && again.opcode != X64OpTestr &&
         again.opcode != X64OpTesti) ||
        one.immediate != again.immediate)
        return;
    const bool same = one.registers[1] == again.registers[1] &&
                      one.registers[2] == again.registers[2];
    if (!same &&
        (again.opcode != X64OpCmp || one.registers[1] != again.registers[2] ||
         one.registers[2] != again.registers[1]))
        return;
    const uint64_t operands = x64_record_effects(context->context, &again).used;
    for (uint32_t j = made; j < last; j++) {
        const RecordEffects f =
            x64_record_effects(context->context, &x->records[j]);
        if (f.branch != RecordBranchNone || (f.defines & operands) ||
            (f.flags & (RecordEffectWritesFlags | RecordEffectLabel |
                        RecordEffectBarrier | RecordEffectCall)))
            return;
    }
    x->record_count--;
    if (!same)
        *condition = x64_condition_exchanged(*condition);
}

/* v is `x == 0`, x the comparison just made: the other condition of the same flags.  (Of two floats
   there is no such comparison on VIR: `!(a > b)` holds for a NaN, `a <= b` does not.) */
static bool negated_flags_set(X64VirContext *context, uint32_t b, uint32_t v,
                              int result)
{
    X64LoweringContext *x = context->context->x64_context;
    const vir::Insn &in = context->function->insns[v];
    int64_t zero = 0;

    if ((in.flags & 15) /* eq */ || context->compare_condition != in.a ||
        context->compare_block != b ||
        context->setcc_record + 1 != x->record_count ||
        !x64_vir_value_immediate(context->function, in.b, &zero) || zero)
        return false;
    const Record compared = x->records[context->setcc_record];
    if (compared.opcode != X64OpSetcc)
        return false;
    if (context->uses[in.a] == 1 &&
        context->allocation->slot[in.a] == vir::BLOCK_NONE) {
        x->record_count--;
        codegen::debug_rows_record_delete(context->context, x->record_count);
    }
    context->compare_condition = v;
    context->setcc_record = x->record_count;
    x64_record_emit_three_registers(context->context, X64OpSetcc, 4, result,
                                    X64RegisterNone, X64RegisterNone)
        ->condition = compared.condition ^ 1;
    return true;
}

/* The register that store `in` writes, `given` the stored value's: an xmm register's bits that were
   just moved to a general register for this store alone are stored from the xmm register. */
static int stored_register(X64VirContext *context, const vir::Insn &in,
                           int given)
{
    X64LoweringContext *x = context->context->x64_context;
    const vir::Function *f = context->function;

    if (f->insns[in.b].op != vir::Op::Bitcast || context->uses[in.b] != 1 ||
        context->allocation->slot[in.b] != vir::BLOCK_NONE || !x->record_count)
        return given;
    const Record &move = x->records[x->record_count - 1];
    const uint32_t bytes = 1U << vir::insn_width_log2(in.flags);
    if (move.opcode != X64OpMov || move.registers[0] != given ||
        given >= Xmm0 || move.registers[1] < Xmm0 ||
        move.registers[1] > Xmm15 || bytes < 4 || move.size < bytes)
        return given;
    const int source = move.registers[1];
    x->record_count--;
    codegen::debug_rows_record_delete(context->context, x->record_count);
    return source;
}

/* the lanes of an x86dot by a mask: the instruction's letter, and how the mask
   comes from its general register */
struct DotLanes {
    char letter, mask_letter;
    const char *const *names;
    unsigned bits; /* of a lane */
};
static DotLanes dot_lanes(uint32_t flags)
{
    switch (flags & vir::VirInsnFlagDotLanes) {
    case vir::VirInsnFlagDotBytes:
        return {.letter = 'b',
                .mask_letter = 'q',
                .names = x64_register_names_64,
                .bits = 8};
    case vir::VirInsnFlagDotWords:
        return {.letter = 'w',
                .mask_letter = 'd',
                .names = x64_register_names_32,
                .bits = 16};
    case vir::VirInsnFlagDotQwords:
        return {.letter = 'q',
                .mask_letter = 'w',
                .names = x64_register_names_32,
                .bits = 64};
    default:
        return {.letter = 'd',
                .mask_letter = 'w',
                .names = x64_register_names_32,
                .bits = 32};
    }
}

/* Address v, an index added to a local array's address, is the operand of the next instruction, a
   load or store, or of the one behind the constant added next: off(%rsp,index,scale).  The array's
   address needs no register then. */
static bool slot_index_fold(X64VirContext *context, uint32_t b, uint32_t v,
                            int index)
{
    const vir::Insn &in = context->function->insns[v];
    const vir::Insn &slot = context->function->insns[in.a];
    CodegenLvalue at = {.kind = CodegenLvalueFrame,
                        .offset = context->slot[slot.a] +
                                  x64_vir_constant_bits(&slot)};
    uint32_t reference = 0, folded = v;
    uint8_t shift = 0;
    int64_t more = 0;
    const int base =
        x64_memory_base_register(context->context, &at, &reference);

    if (context->scaled_value == in.b) {
        index = context->scaled_index;
        shift = context->scaled_shift;
    }
    if (x64::vir_memory_offset_fold(context, b, v, base, index, &more))
        folded = v + 1;
    else if (!x64_vir_memory_address_fold(context, b, v, base, index))
        return false;
    else
        more = 0;
    at.offset += more;
    /* (a frame base with an offset of its own sign is not the local's: the printer) */
    if (at.offset != static_cast<int32_t>(at.offset) ||
        (base != X64RegisterFrame && at.offset >= 0))
        return false;
    context->memory_value = folded;
    if (folded != v)
        context->memory_skip = folded;
    context->memory_base = base;
    context->memory_offset = at.offset;
    context->memory_is_indexed = true;
    context->memory_index = index;
    context->memory_shift = shift;
    return true;
}

/* the registers that live across call v below rsp in front of it (saves), or back behind it: the vector
   registers first, whose place is aligned.  Where rsp is, only the printer knows */
static void x64_vir_live_registers_save(X64VirContext *context, uint32_t v,
                                        bool saves)
{
    CodegenContext *e = context->context;
    const vir::AllocOut *o = context->allocation;
    const vir::AllocKept *kept = std::lower_bound(
        o->kept, o->kept + o->kept_count, v,
        [](const vir::AllocKept &k, uint32_t call) { return k.call < call; });
    const std::array<uint64_t, 2> live = kept->live;
    const int64_t bytes =
        8 * std::popcount(live[0]) + 16 * std::popcount(live[1]);
    CodegenLvalue at = {.kind = CodegenLvalueRegister, .register_number = Rsp};

    if (saves) {
        Record *lower = x64_record_emit(e, X64OpAdjsp);
        lower->immediate = -bytes;
        lower->condition = X64AdjustSaves;
    }
    for (uint32_t c : {1u, 0u}) {
        const int width = c ? 16 : 8;

        for (uint64_t left = live[c]; left; left &= left - 1) {
            const uint8_t r = vir::register_make(c, std::countr_zero(left));

            x64_record_emit_memory(e, saves ? X64OpSt : X64OpLd, width,
                                   x64_vir_register_number(r), &at, false);
            at.offset += width;
        }
    }
    if (!saves) {
        Record *raise = x64_record_emit(e, X64OpAdjsp);
        raise->immediate = bytes;
        raise->condition = X64AdjustRestores;
    }
}

void x64_vir_insn_lower(X64VirContext *context, uint32_t b, uint32_t v,
                        const uint8_t *p, uint32_t n, uint8_t res)
{
    CodegenContext *e = context->context;
    const vir::Insn *i = &context->function->insns[v];
    int d = 0;
    if (context->bit_idiom != BitIdiom::None && v != context->bit_value + 1)
        VBUG("x64 lowering: half of a bit idiom was left out");
    if (res == vir::VirRegisterNone) {
        if (vir::register_class(i->type)) {
            d = Xmm0 + 14;
        } else {
            d = context->general_temporary;
        }
    } else {
        d = x64_vir_register_number(res);
    }
    int a = n ? x64_vir_register_number(p[0]) : X64RegisterNone,
        c = n > 1 ? x64_vir_register_number(p[1]) : X64RegisterNone;
    int sz = x64_vir_type_size(i->type);
    /* the second operand's place among the function's constants, when it is read from there (c is
       then no register) */
    uint32_t pool_entry = 0;
    if (n > 1 && p[1] == vir::VirRegisterNone &&
        x64_vir_reads_float_constant(context, context->function, *i)) {
        /* (a load that is this instruction's memory operand already, or a full pool: from a
           register after all) */
        X64LoweringContext *x64 = e->x64_context;
        const int64_t bits =
            x64_vir_constant_bits(&context->function->insns[i->b]);
        const bool loads = context->vector_load && i->a == context->vector_load;
        if (loads || codegen::x64_float_pool_index(x64, bits) >=
                         x64->float_pool.size()) {
            c = Xmm0 + 15;
            x64_vir_constant_materialize(context, vir::register_make(1, 15),
                                         i->b);
        } else {
            pool_entry = codegen::x64_float_pool_index(x64, bits);
            c = X64RegisterNone;
        }
    }
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
    static constexpr auto alu = common::indexed_table<uint8_t, vir::op_count>(
        {{std::to_underlying(vir::Op::Add), X64OpAdd},
         {std::to_underlying(vir::Op::Ptradd), X64OpAdd},
         {std::to_underlying(vir::Op::Sub), X64OpSub},
         {std::to_underlying(vir::Op::Psub), X64OpSub},
         {std::to_underlying(vir::Op::Mul), X64OpImul},
         {std::to_underlying(vir::Op::And), X64OpAnd},
         {std::to_underlying(vir::Op::Or), X64OpOr},
         {std::to_underlying(vir::Op::Xor), X64OpXor},
         {std::to_underlying(vir::Op::Fadd), X64OpFadd},
         {std::to_underlying(vir::Op::Fsub), X64OpFsub},
         {std::to_underlying(vir::Op::Fmul), X64OpFmul},
         {std::to_underlying(vir::Op::Fdiv), X64OpFdiv}});
    if (context->test_value) {
        if (v < context->test_value)
            return;
        if (v == context->test_value) {
            /* (a branch on the loaded value itself, test_immediate -1: a compare with zero,
               whose immediate is a byte) */
            bool against_zero =
                context->test_immediate == -1 && i->op == vir::Op::Brif;
            auto test_op = X64OpTestm;

            if (against_zero)
                test_op = X64OpCmpm;
            Record *r = x64_record_emit_three_registers(
                e, test_op, context->test_size, X64RegisterNone,
                context->memory_base, X64RegisterNone);
            uint8_t selected = 0;
            if (context->memory_is_indexed) {
                selected = static_cast<uint8_t>(context->memory_index);
            } else {
                selected = X64RegisterNone;
            }
            r->registers[3] = selected;
            r->shift = context->memory_shift;
            r->offset = static_cast<int32_t>(context->memory_offset);
            if (context->memory_base == Rip)
                r->reference = context->memory_reference;
            if (against_zero) {
                r->condition = 0;
                x64_memory_immediate_set(r, 0);
            } else {
                x64_memory_immediate_set(
                    r, static_cast<int32_t>(context->test_immediate));
            }
            if (i->op != vir::Op::Brif) {
                context->test_value = 0;
                context->compare_condition = v;
                context->compare_block = b;
                context->setcc_record = e->x64_context->record_count;
                if ((i->flags & 15)) {
                    x64_record_emit_three_registers(
                        e, X64OpSetcc, 4, d, X64RegisterNone, X64RegisterNone)
                        ->condition = X64ConditionNe;
                } else {
                    x64_record_emit_three_registers(
                        e, X64OpSetcc, 4, d, X64RegisterNone, X64RegisterNone)
                        ->condition = X64ConditionE;
                }
                return;
            }
        }
    }
    if (context->memory_skip == v) {
        context->memory_skip = 0;
        return;
    }
    if (context->vector_skip == v) {
        context->vector_skip = 0;
        return;
    }
    if (context->scaled_skip == v) {
        context->scaled_skip = 0;
        return;
    }
    if (context->rmw_compare == v) {
        context->rmw_compare = 0;
        zero_flags_set(context, b, v, d);
        return;
    }
    if (context->rmw_skip && v >= context->rmw_skip &&
        v <= context->rmw_skip_store) {
        if (v == context->rmw_skip_store)
            context->rmw_skip = 0;
        return;
    }
    /* (a global's address is no register here, and these folds' records have room for a byte
       as the immediate next to its symbol, x64_memory_immediate_set: with another one the load of
       a global is lowered as a load, sym(%rip)) */
    bool global = (i->op == vir::Op::Load || i->op == vir::Op::Aload) &&
                  context->function->insns[i->a].op == vir::Op::Symaddr &&
                  x64::vir_is_direct_operand(context, context->function, i->a,
                                             x64::vir_is_integer_load(*i));
    /* (an initial-exec thread-local's address is a register that only the load itself makes) */
    const bool foldable =
        i->op == vir::Op::Load &&
        !(global && reference_kind(context->function->insns[i->a].a) ==
                        CodegenReferenceTlsIe);
    /* A single-use ordinary unsigned load, constant mask and zero test
	 * (a comparison or direct branch) can test memory. Preserve the address until
	 * the comparison; neither skipped definition may spill or have edits. */
    if (foldable && (i->type == vir::Type::I32 || i->type == vir::Type::I64) &&
        !(i->flags & (vir::VirInsnFlagVol | vir::VirInsnFlagMs)) &&
        v + 2 < context->function->blocks[b].first +
                    context->function->blocks[b].insn_count &&
        context->uses[v] == 1 &&
        context->allocation->slot[v] == vir::BLOCK_NONE) {
        const vir::Insn *mask = &context->function->insns[v + 1],
                        *cmp = &context->function->insns[v + 2];
        int64_t k = 0, zero = 0;
        if (mask->op == vir::Op::And && mask->type == i->type && mask->a == v &&
            x64_vir_value_immediate(context->function, mask->b, &k) &&
            x64_memory_immediate_fits(global, k) && context->uses[v + 1] == 1 &&
            context->allocation->slot[v + 1] == vir::BLOCK_NONE &&
            cmp->a == v + 1 &&
            (cmp->op == vir::Op::Brif ||
             (cmp->op == vir::Op::Icmp && (cmp->flags & 15) < 2 &&
              compare_size(context->function, *cmp) ==
                  x64_vir_type_size(i->type) &&
              x64_vir_value_immediate(context->function, cmp->b, &zero) &&
              !zero)) &&
            x64_vir_fold_edits_check(context, b, v + 1, X64RegisterNone) &&
            x64_vir_fold_edits_check(context, b, v + 2, X64RegisterNone)) {
            context->test_value = v + 2;
            context->test_size =
                static_cast<uint8_t>(1 << vir::insn_width_log2(i->flags));
            context->test_immediate = k;
            x64_vir_load_address(context, i->a, a);
            return;
        }
    }
    /* A single-use load branched on directly (`if (p[i])`): cmpl $0 on memory, no
       register.  Of an extended byte too: it is zero when the byte is. */
    if (foldable && context->context->unit->options->opt &&
        (i->type == vir::Type::I32 || i->type == vir::Type::I64) &&
        !(i->flags & vir::VirInsnFlagVol) &&
        v + 1 < context->function->blocks[b].first +
                    context->function->blocks[b].insn_count &&
        context->uses[v] == 1 &&
        context->allocation->slot[v] == vir::BLOCK_NONE &&
        context->function->insns[v + 1].op == vir::Op::Brif &&
        context->function->insns[v + 1].a == v &&
        x64_vir_fold_edits_check(context, b, v + 1, X64RegisterNone)) {
        context->test_value = v + 1;
        context->test_size =
            static_cast<uint8_t>(1 << vir::insn_width_log2(i->flags));
        context->test_immediate = -1;
        x64_vir_load_address(context, i->a, a);
        return;
    }
    /* `x = *p; x op= y; *p = x` with the load and the result used once: one add, sub, and, or or
     * xor on memory (zlib's `s->strstart++`, `s->dyn_ltree[lc].Freq++`).  The op does it; the
     * store after it emits nothing. */
    uint32_t store = 0, compare = 0;
    if (!global || (foldable && context->context->unit->options->opt))
        store = x64::vir_rmw_match(context, b, v, &compare);
    if (int64_t k = 0;
        store && global &&
        x64_vir_value_immediate(context->function,
                                context->function->insns[v + 1].b, &k) &&
        !x64_memory_immediate_fits(true, k))
        store = 0;
    if (store) {
        x64_vir_load_address(context, i->a, a);
        /* (not a frame slot at -O0: a variable's slot is read again soon, and a plain store's
           forward to that read is nearly free where an RMW's is not: matmul_f64_4x4's loop
           counter, addl $1, -156(%rbp), 1.3x the cycles of a load, add and store) */
        bool frame_slot = (context->memory_base == Rbp ||
                           context->memory_base == X64RegisterFrame) &&
                          !context->memory_is_indexed;
        if (!frame_slot || context->context->unit->options->opt) {
            context->rmw_value = v + 1;
            context->rmw_skip = v + 2;
            context->rmw_skip_store = store;
            context->rmw_compare = compare;
            context->rmw_size = static_cast<uint8_t>(
                1 << vir::insn_width_log2(
                    context->function->insns[store].flags));
            return;
        }
        x64_vir_load_address(context, i->a, a);
    }
    /* Fold an adjacent private scalar load into its comparison. Narrow
	 * equality with a representable immediate needs no promotion bits. */
    if (foldable && (!global || context->context->unit->options->opt) &&
        (i->type == vir::Type::I32 || i->type == vir::Type::I64) &&
        !(i->flags & vir::VirInsnFlagVol) && context->uses[v] == 1 &&
        context->allocation->slot[v] == vir::BLOCK_NONE &&
        v + 1 < context->function->blocks[b].first +
                    context->function->blocks[b].insn_count &&
        x64_vir_fold_edits_check(context, b, v + 1, X64RegisterNone)) {
        const vir::Insn *next = &context->function->insns[v + 1];
        unsigned width = 1 << vir::insn_width_log2(i->flags);
        int64_t k = 0;
        bool side = next->b == v, ok = false;
        bool narrow_unsigned = false;
        if (next->op == vir::Op::Icmp && (next->a == v || side)) {
            const auto compared =
                static_cast<unsigned>(compare_size(context->function, *next));
            uint32_t other = 0;
            if (side) {
                other = next->a;
            } else {
                other = next->b;
            }
            bool imm = x64_vir_value_immediate(context->function, other, &k);
            width = std::min(width, compared); /* (the low half comes first) */
            if (width == compared)
                ok = !imm ||
                     (!side && (width == 4 || k == static_cast<int32_t>(k)));
            else if (!side && imm && (next->flags & 15) < 2) {
                int64_t lo = 0;
                if ((i->flags & vir::VirInsnFlagMs)) {
                    lo = -(INT64_C(1) << (width * 8 - 1));
                } else {
                    lo = 0;
                }
                int64_t hi =
                    (INT64_C(1)
                     << (width * 8 - !!(i->flags & vir::VirInsnFlagMs))) -
                    1;
                ok = k >= lo && k <= hi;
            } else if (!(i->flags & vir::VirInsnFlagMs) && width < 4 &&
                       (imm ? !side && k >= 0 && k < (INT64_C(1) << (width * 8))
                            : x64_vir_value_fits_unsigned(context->function,
                                                          other, width))) {
                /* a zero-extended byte or word against another such value or an
				 * immediate in its range: the compare of the narrow bytes, with the
				 * unsigned condition (the signed one on non-negative values is the same) */
                ok = true;
                narrow_unsigned = true;
            }
        }
        if (ok && !(global &&
                    x64_vir_value_immediate(context->function, next->b, &k) &&
                    !x64_memory_immediate_fits(true, k))) {
            context->compare_memory_value = v + 1;
            context->compare_memory_unsigned = narrow_unsigned;
            context->compare_memory_size = static_cast<uint8_t>(width);
            context->compare_memory_side = side;
            x64_vir_load_address(context, i->a, a);
            return;
        }
    }
    if (n && p[0] == vir::VirRegisterNone &&
        x64_vir_indexes_slot(context->function, *i)) {
        if (slot_index_fold(context, b, v, c))
            return;
        a = context->general_temporary;
        x64_vir_constant_materialize(
            context, vir::register_make(0, context->general_temporary), i->a);
    }
    /* base + index, then + k, then the cast and the access, each folded into the next
       (x64::vir_folds_into_next): one operand k(base,index), p + i + 1 at -O0 */
    if (int64_t k = 0;
        i->op == vir::Op::Add && i->type == vir::Type::I64 &&
        !context->scaled_skip && x64::vir_folds_into_next(context, b, v) &&
        context->function->insns[v + 1].op == vir::Op::Add &&
        x64_vir_value_immediate(context->function,
                                context->function->insns[v + 1].b, &k) &&
        k == static_cast<int32_t>(k) &&
        x64_vir_memory_cast_fold(context, b, v + 1) &&
        x64::vir_offset_sum_fits(context, i->b, k)) {
        int64_t low = 0;
        bool indexed = !x64_vir_value_immediate(context->function, i->b, &low);

        context->memory_value = v + 2;
        context->memory_skip = v + 2;
        context->scaled_skip = v + 1;
        context->memory_base = a;
        context->memory_offset = low + k;
        context->memory_is_indexed = indexed;
        if (context->scaled_value == i->b) {
            context->memory_index = context->scaled_index;
            context->memory_shift = context->scaled_shift;
        } else {
            context->memory_index = c;
            context->memory_shift = 0;
        }
        return;
    }
    /* base + index cast, then + k as a pointer (a field of an indexed element, Oscar's
       z[i].ip at -O0): one operand k(base,index) */
    if (int64_t k = 0;
        i->op == vir::Op::Add && i->type == vir::Type::I64 &&
        context->uses[v] == 1 &&
        context->allocation->slot[v] == vir::BLOCK_NONE &&
        !context->scaled_skip &&
        v + 3 < context->function->blocks[b].first +
                    context->function->blocks[b].insn_count &&
        context->function->insns[v + 1].op == vir::Op::I2p &&
        context->function->insns[v + 1].a == v && context->uses[v + 1] == 1 &&
        context->allocation->slot[v + 1] == vir::BLOCK_NONE &&
        context->function->insns[v + 2].op == vir::Op::Ptradd &&
        context->function->insns[v + 2].a == v + 1 &&
        x64_vir_value_immediate(context->function,
                                context->function->insns[v + 2].b, &k) &&
        k == static_cast<int32_t>(k) &&
        x64_vir_fold_edits_check(context, b, v + 1, X64RegisterNone) &&
        x64_vir_fold_edits_check(context, b, v + 2, X64RegisterNone) &&
        x64_vir_memory_next_fold(context, b, v + 2) &&
        x64::vir_offset_sum_fits(context, i->b, k)) {
        int64_t low = 0;
        bool indexed = !x64_vir_value_immediate(context->function, i->b, &low);

        context->memory_value = v + 2;
        context->memory_skip = v + 2;
        context->scaled_skip = v + 1;
        context->memory_base = a;
        context->memory_offset = low + k;
        context->memory_is_indexed = indexed;
        if (context->scaled_value == i->b) {
            context->memory_index = context->scaled_index;
            context->memory_shift = context->scaled_shift;
        } else {
            context->memory_index = c;
            context->memory_shift = 0;
        }
        return;
    }
    if (x64_vir_memory_cast_fold(context, b, v)) {
        context->memory_value = v + 1;
        context->memory_skip = v + 1;
        context->memory_base = a;
        context->memory_offset = 0;
        context->memory_is_indexed = !x64_vir_value_immediate(
            context->function, i->b, &context->memory_offset);
        if (context->scaled_value == i->b) {
            context->memory_index = context->scaled_index;
        } else {
            context->memory_index = c;
        }
        if (context->scaled_value == i->b) {
            context->memory_shift = context->scaled_shift;
        } else {
            context->memory_shift = 0;
        }
        return;
    }
    if (i->op == vir::Op::Mul && i->type == vir::Type::I32x4) {
        /* the odd lanes' products in xmm14, the even ones' in d; a factor of four equal lanes is
           its own odd lanes */
        std::array<char, 400> text;
        int x = a - Xmm0, y = c - Xmm0;
        const int into = d - Xmm0;
        if (context->function->insns[i->a].op == vir::Op::Vsplat)
            std::swap(x, y);
        const bool alike =
            context->function->insns[i->a].op == vir::Op::Vsplat ||
            context->function->insns[i->b].op == vir::Op::Vsplat;
        auto length = static_cast<size_t>(snprintf(
            text.data(), sizeof text, "\tpshufd\t$245, %%xmm%d, %%xmm14\n", x));
        int odd = y;
        if (!alike) {
            odd = 15;
            length += static_cast<size_t>(
                snprintf(text.data() + length, sizeof text - length,
                         "\tpshufd\t$245, %%xmm%d, %%xmm15\n", y));
        }
        length += static_cast<size_t>(
            snprintf(text.data() + length, sizeof text - length,
                     "\tpmuludq\t%%xmm%d, %%xmm14\n", odd));
        if (into == y)
            std::swap(x, y);
        if (into != x)
            length += static_cast<size_t>(
                snprintf(text.data() + length, sizeof text - length,
                         "\tmovaps\t%%xmm%d, %%xmm%d\n", x, into));
        snprintf(
            text.data() + length, sizeof text - length,
            "\tpmuludq\t%%xmm%d, %%xmm%d\n\tpshufd\t$232, %%xmm%d, %%xmm%d\n"
            "\tpshufd\t$232, %%xmm14, %%xmm14\n\tpunpckldq\t%%xmm14, %%xmm%d\n",
            y, into, into, into, into);
        x64_vir_text_append(context, text.data());
        return;
    }
    /* Keep the unscaled signed index in the product's allocated register.
	 * The shared proof permits extending it before the hardware scale. */
    unsigned signed_scale = 0;
    if (i->op == vir::Op::Shl && i->type == vir::Type::I32 &&
        (i->flags & vir::VirInsnFlagNsw) &&
        vir::sign_extend_shift_match(context->function, v, &signed_scale) &&
        signed_scale <= 3 && context->uses[v] == 1 &&
        context->allocation->slot[v] == vir::BLOCK_NONE &&
        v + 3 < context->function->blocks[b].first +
                    context->function->blocks[b].insn_count &&
        context->uses[v + 1] == 1 &&
        context->allocation->slot[v + 1] == vir::BLOCK_NONE &&
        context->function->insns[v + 2].b == v + 1 &&
        x64_vir_address_memory_fold(context, b, v + 2) &&
        x64_vir_fold_edits_check(context, b, v + 1, X64RegisterNone) &&
        x64_vir_fold_edits_check(context, b, v + 2, d)) {
        if (x64_vir_value_is_sign_extended(context, i->a))
            x64_mov(e, d, a);
        else
            x64_record_emit_three_registers(e, X64OpExt, 4, d, a,
                                            X64RegisterNone)
                ->condition = 1;
        context->scaled_value = v + 1;
        context->scaled_skip = v + 1;
        context->scaled_index = d;
        context->scaled_shift = static_cast<uint8_t>(signed_scale);
        return;
    }
    if ((i->op == vir::Op::Mul || i->op == vir::Op::Shl) &&
        i->type == vir::Type::I64 && context->uses[v] == 1 &&
        context->allocation->slot[v] == vir::BLOCK_NONE &&
        v + 2 < context->function->blocks[b].first +
                    context->function->blocks[b].insn_count &&
        context->function->insns[v + 1].b == v &&
        (x64_vir_address_memory_fold(context, b, v + 1) ||
         /* (or an address of its own: lea with the scale, zlib's inflate_fast) */
         ((context->function->insns[v + 1].op == vir::Op::Ptradd ||
           context->function->insns[v + 1].op == vir::Op::Add) &&
          context->function->insns[v + 1].a != v &&
          !x64_vir_carry_follows(context, b, v + 1))) &&
        x64_vir_fold_edits_check(context, b, v + 1, a)) {
        int64_t k = 0;
        if (x64_vir_value_immediate(context->function, i->b, &k) &&
            (i->op == vir::Op::Shl ? k >= 0 && k <= 3
                                   : k == 1 || k == 2 || k == 4 || k == 8)) {
            context->scaled_value = v;
            context->scaled_index = a;
            uint8_t selected_2 = 0;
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
            context->scaled_shift = selected_2;
            return;
        }
    }
    int row_index = c;
    if (context->scaled_value == i->b)
        row_index = context->scaled_index;
    int64_t row_offset = 0;
    if (i->op == vir::Op::Ptradd &&
        !x64_vir_value_immediate(context->function, i->b, &row_offset) &&
        x64::vir_memory_offset_fold(context, b, v, a, row_index, &row_offset)) {
        /* (base + index * scale, then a constant: one operand with a displacement) */
        context->memory_value = v + 1;
        context->memory_skip = v + 1;
        context->memory_base = a;
        context->memory_offset = row_offset;
        context->memory_is_indexed = true;
        context->memory_index = row_index;
        if (context->scaled_value == i->b) {
            context->memory_shift = context->scaled_shift;
        } else {
            context->memory_shift = 0;
        }
        return;
    }
    if (i->op == vir::Op::Ptradd &&
        x64_vir_memory_address_fold(context, b, v, a, row_index)) {
        context->memory_value = v;
        context->memory_base = a;
        context->memory_offset = 0;
        context->memory_is_indexed = !x64_vir_value_immediate(
            context->function, i->b, &context->memory_offset);
        if (context->scaled_value == i->b) {
            context->memory_index = context->scaled_index;
        } else {
            context->memory_index = c;
        }
        if (context->scaled_value == i->b) {
            context->memory_shift = context->scaled_shift;
        } else {
            context->memory_shift = 0;
        }
        return;
    }
    if (context->rmw_value && context->rmw_value == v) {
        int64_t k = 0;
        uint8_t kind = X64OpXor;
        int other = c, index = X64RegisterNone;

        context->rmw_value = 0;
        if (i->b == v - 1)
            other = a;
        if (context->memory_is_indexed)
            index = context->memory_index;
        if (i->op == vir::Op::Add)
            kind = X64OpAdd;
        else if (i->op == vir::Op::Sub)
            kind = X64OpSub;
        else if (i->op == vir::Op::And)
            kind = X64OpAnd;
        else if (i->op == vir::Op::Or)
            kind = X64OpOr;
        Record *r = x64_record_emit_three_registers(
            e, X64OpRmw, context->rmw_size, X64RegisterNone,
            context->memory_base, other);
        r->registers[3] = static_cast<uint8_t>(index);
        r->shift = context->memory_shift;
        r->offset = static_cast<int32_t>(context->memory_offset);
        r->condition = kind;
        if (context->memory_base == Rip)
            r->reference = context->memory_reference;
        if (x64_vir_value_immediate(context->function, i->b, &k)) {
            r->registers[2] = X64RegisterNone;
            x64_memory_immediate_set(r, static_cast<int32_t>(k));
        }
        virbuild_value_unwritten(&context->drv, v);
        return;
    }
    if (context->vector_load &&
        (i->a == context->vector_load || i->b == context->vector_load) &&
        (i->type == vir::Type::F32 || i->type == vir::Type::F64) &&
        x64_vir_scalar_mnemonic(*i)) {
        /* the scalar float's operand is the load the lowering left in memory */
        int first = a;

        if (i->b != context->vector_load)
            first = c; /* (they trade places) */
        if (d != first && !context->avx &&
            (i->op == vir::Op::Fmul || i->op == vir::Op::Fadd)) {
            /* the first operand lives on: the load into d, not a copy of it there and the
               memory operand.  A loop's a * x[i] + y[i] took 1.35 cycles a round on Zen 5 for
               1.01 (Linpack/linpack-pc) */
            const char *load = "movsd";

            if (i->type == vir::Type::F32)
                load = "movss";
            std::array<char, 160> text = {};
            snprintf(text.data(), sizeof text, "\t%s\t%s, %%xmm%d\n", load,
                     context->vector_address, x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            x64_vir_simd_emit(context, x64_vir_scalar_mnemonic(*i), d, d,
                              first);
            context->vector_load = 0;
            return;
        }
        x64_vir_simd_memory_emit(context, x64_vir_scalar_mnemonic(*i), d, first,
                                 context->vector_address);
        context->vector_load = 0;
        return;
    }
    if (i->op == vir::Op::Fmin || i->op == vir::Op::Fmax) {
        if (vir::type_is_vector(i->type))
            vector_operation_emit(context, *i, d, a, c);
        else
            x64_vir_simd_emit(context, x64_vir_scalar_mnemonic(*i), d, a, c);
        return;
    }
    if (context->bit_idiom != BitIdiom::None) {
        int other = a;

        if (i->a == context->bit_value)
            other = c;
        else if (i->b != context->bit_value)
            VBUG("x64 lowering: a bit idiom in front of what does not read it");
        x64_vir_bit_idiom_emit(context, sz, d, other);
        return;
    }
    context->bit_idiom = x64_vir_bit_idiom(context, b, v);
    if (context->bit_idiom != BitIdiom::None) {
        context->bit_source = a;
        context->bit_value = v;
        return;
    }
    if (alu[std::to_underlying(i->op)]) {
        if (vir::register_class(i->type) && c == X64RegisterNone) {
            Record *r =
                x64_record_emit_three_registers(e, X64OpAlum, sz, d, Rip, a);
            r->condition = alu[std::to_underlying(i->op)];
            r->registers[3] = X64RegisterNone;
            r->label = pool_entry;
            return;
        }
        if (n > 1 && p[1] == vir::VirRegisterNone &&
            !vir::register_class(i->type)) {
            // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
            static constexpr auto immop =
                common::indexed_table<uint8_t, vir::op_count>(
                    {{std::to_underlying(vir::Op::Add), X64OpAddi},
                     {std::to_underlying(vir::Op::Ptradd), X64OpAddi},
                     {std::to_underlying(vir::Op::Sub), X64OpSubi},
                     {std::to_underlying(vir::Op::Psub), X64OpSubi},
                     {std::to_underlying(vir::Op::And), X64OpAndi},
                     {std::to_underlying(vir::Op::Or), X64OpOri},
                     {std::to_underlying(vir::Op::Xor), X64OpXori},
                     {std::to_underlying(vir::Op::Mul), X64OpImuli}});
            int64_t k = 0, count = 0;
            x64_vir_value_immediate(context->function, i->b, &k);
            /* (the mask of a 32-bit shift's every bit: the shift cleared the rest) */
            if (i->op == vir::Op::And && i->a == v - 1 &&
                ((x64::vir_shift_is_narrow(context, b, v - 1, &count) &&
                  k == (INT64_C(1) << (32 - count)) - 1) ||
                 context->high_byte_value == v - 1)) {
                x64_mov(e, d, a);
                return;
            }
            if (k == 0 && sz == 8 &&
                (i->op == vir::Op::Ptradd || i->op == vir::Op::Add)) {
                /* (a value pinned in a register, a symbol's address or a constant plus 0: a copy,
                   none when the register is the same) */
                if (d != a)
                    x64_mov(e, d, a);
            } else if (i->op == vir::Op::Add && d == a &&
                       x64_vir_compared_next(context, b, v)) {
                x64_record_emit_three_registers(e, X64OpAddi, sz, d, a,
                                                X64RegisterNone)
                    ->immediate = k;
            } else if (i->op == vir::Op::Ptradd || i->op == vir::Op::Add ||
                       (i->op == vir::Op::Sub && d != a && k > INT32_MIN &&
                        (sz == 4 || sz == 8))) {
                /* (a subtraction of a constant into another register: lea of the negation, as
                   an addition, which leaves the first operand alive without a copy) */
                CodegenLvalue at = {.kind = CodegenLvalueRegister,
                                    .register_number = static_cast<uint8_t>(a),
                                    .offset = k};
                if (i->op == vir::Op::Sub)
                    at.offset = -k;
                x64_record_emit_memory(e, X64OpLea, sz, d, &at, false);
            } else if (i->op == vir::Op::Mul && k > 1 &&
                       std::has_single_bit(static_cast<uint64_t>(k))) {
                x64_record_emit_three_registers(e, X64OpShli, sz, d, a,
                                                X64RegisterNone)
                    ->immediate = std::countr_zero(
                    static_cast<uint64_t>(static_cast<unsigned long long>(k)));
            } else if (i->op == vir::Op::And && d != a &&
                       (k == 0xff || k == 0xffff)) {
                /* movzx has a destination of its own: no copy before it.
                 * In place, the and stays, whose flags a test can use. */
                int bytes = 2;

                if (k == 0xff)
                    bytes = 1;
                x64_record_emit_three_registers(e, X64OpExt, bytes, d, a,
                                                X64RegisterNone);
            } else if (i->op == vir::Op::Mul && (k == 3 || k == 5 || k == 9)) {
                x64_record_emit_three_registers(e, X64OpLeascale, sz, d, a, a)
                    ->shift =
                    static_cast<uint8_t>(std::countr_zero(static_cast<uint64_t>(
                        static_cast<unsigned long long>(k - 1))));
            } else
                x64_record_emit_three_registers(
                    e, immop[std::to_underlying(i->op)], sz, d, a,
                    X64RegisterNone)
                    ->immediate = k;
            return;
        }
        if (vir::type_is_vector(i->type)) {
            vector_operation_emit(context, *i, d, a, c);
        } else if ((i->op == vir::Op::Add || i->op == vir::Op::Sub) &&
                   x64_vir_carry_follows(context, b, v)) {
            context->carry_record = e->x64_context->record_count;
            x64_record_emit_three_registers(e, alu[std::to_underlying(i->op)],
                                            sz, d, a, c);
        } else if ((i->op == vir::Op::Add || i->op == vir::Op::Ptradd) &&
                   context->scaled_value && context->scaled_value == i->b)
            x64_record_emit_three_registers(e, X64OpLeascale, sz, d, a,
                                            context->scaled_index)
                ->shift = context->scaled_shift;
        else if (i->op == vir::Op::Add || i->op == vir::Op::Ptradd)
            x64_record_emit_three_registers(e, X64OpLeascale, sz, d, a, c)
                ->shift = 0;
        else
            x64_record_emit_three_registers(e, alu[std::to_underlying(i->op)],
                                            sz, d, a, c);
        return;
    }
    switch (i->op) {
    case vir::Op::Crc32c64:
        x64_record_emit_three_registers(
            e, X64OpCrc32, 1 << vir::insn_width_log2(i->flags), d, a, c);
        return;
    case vir::Op::X87:
        x64_vir_x87_lower(context, i, d, a, c);
        return;
    case vir::Op::Debugtrap:
        codegen::x64_debugtrap(e, i->a);
        return;
    case vir::Op::Alloca: /* rounded up to 16, below rsp (the frame is rbp's) */
        if (d != a)
            x64_mov(e, d, a);
        x64_record_emit_three_registers(e, X64OpAddi, 8, d, d, X64RegisterNone)
            ->immediate = 15;
        x64_record_emit_three_registers(e, X64OpAndi, 8, d, d, X64RegisterNone)
            ->immediate = -16;
        if (target_is_win64(e->compile_context)) {
            /* Windows commits the stack a guard page at a time: ___chkstk_ms touches each
               page, rax the size (it keeps every register; rax's value waits in the
               scratch register) */
            /* (rax and d swapped by three xors, there and back: no scratch register, which d may be) */
            if (d != Rax) {
                x64_record_emit_three_registers(e, X64OpXor, 8, Rax, Rax, d);
                x64_record_emit_three_registers(e, X64OpXor, 8, d, d, Rax);
                x64_record_emit_three_registers(e, X64OpXor, 8, Rax, Rax, d);
            }
            x64_record_emit(e, X64OpProbe);
            if (d != Rax) {
                x64_record_emit_three_registers(e, X64OpXor, 8, Rax, Rax, d);
                x64_record_emit_three_registers(e, X64OpXor, 8, d, d, Rax);
                x64_record_emit_three_registers(e, X64OpXor, 8, Rax, Rax, d);
            }
        }
        x64_record_emit_three_registers(e, X64OpSub, 8, Rsp, Rsp, d);
        x64_mov(e, d, Rsp);
        return;
    case vir::Op::Stacksave:
        x64_mov(e, d, Rsp);
        return;
    case vir::Op::Stackrestore:
        x64_mov(e, Rsp, a);
        return;
    case vir::Op::Frameaddr:
    case vir::Op::Retaddr:
        codegen::x64_vir_frame_lower(context, i, d);
        return;
    case vir::Op::Setjmp:
        codegen::x64_vir_setjmp_lower(context, a, d);
        return;
    case vir::Op::VaStart: {
        /* System V: the register save area's va_list; Windows x64: the word after the named ones (the prologue stored the register words) */
        const vir::Function *f = context->function;
        if (!context->ms) {
            if (!e->x64_context->variadic_save_slot)
                x64_vir_fail(
                    context,
                    virbuild_failure(VirbuildFailureVariadicStartLowering));
            x64::vir_va_start_lower(context, a);
            return;
        }
        uint32_t named = vir::signature_group_count(f->extra[f->signature]);
        if (vir::group_kind(f->extra[f->signature + 1]) == vir::VirGroupSret)
            named++;
        CodegenLvalue first = {.kind = CodegenLvalueFrame,
                               .align = 8,
                               .offset = 16 + 8 * static_cast<int64_t>(named)};
        CodegenLvalue ap = {.kind = CodegenLvalueRegister,
                            .register_number = static_cast<uint8_t>(a)};
        x64_record_emit_memory(e, X64OpLea, 8, context->general_temporary,
                               &first, false);
        x64_record_emit_memory(e, X64OpSt, 8, context->general_temporary, &ap,
                               false);
        return;
    }
    case vir::Op::Prefetch: {
        std::array<char, 64> text;

        snprintf(text.data(), sizeof text, "\t%s\t(%%%s)\n",
                 x64_prefetch_name(static_cast<int>(i->b)),
                 x64_register_names_64[a]);
        x64_vir_text_append(context, text.data());
        return;
    }
    case vir::Op::X86MaskLoad:
    case vir::Op::X86MaskStore: {
        /* the address in a, the vector in the second operand's register, the mask in the third */
        const bool is_store = i->op == vir::Op::X86MaskStore;
        const DotLanes lanes = dot_lanes(i->flags);
        const uint32_t size =
            vir::type_size(context->function->insns[i->b].type);
        char reg = 'x';
        const char *copy = "vmovdqa";
        if (size == 64) {
            reg = 'z';
            copy = "vmovdqa64";
        } else if (size == 32) {
            reg = 'y';
        }
        std::array<char, 16> name = {};
        std::array<char, 160> text = {};
        if (i->flags & vir::VirInsnFlagDotCompress)
            snprintf(name.data(), name.size(), "vpcompress%c", lanes.letter);
        else if (i->flags & vir::VirInsnFlagDotExpand)
            snprintf(name.data(), name.size(), "vpexpand%c", lanes.letter);
        else
            snprintf(name.data(), name.size(), "vmovdqu%u", lanes.bits);
        snprintf(text.data(), text.size(), "\tkmov%c\t%%%s, %%k1\n",
                 lanes.mask_letter, lanes.names[x64_vir_register_number(p[2])]);
        x64_vir_text_append(context, text.data());
        if (is_store) {
            snprintf(text.data(), text.size(), "\t%s\t%%%cmm%d, (%%%s){%%k1}\n",
                     name.data(), reg, x64_vector_index(c),
                     x64_register_names_64[a]);
            x64_vir_text_append(context, text.data());
            return;
        }
        if (c != d) {
            snprintf(text.data(), text.size(), "\t%s\t%%%cmm%d, %%%cmm%d\n",
                     copy, reg, x64_vector_index(c), reg, x64_vector_index(d));
            x64_vir_text_append(context, text.data());
        }
        snprintf(text.data(), text.size(), "\t%s\t(%%%s), %%%cmm%d{%%k1}\n",
                 name.data(), x64_register_names_64[a], reg,
                 x64_vector_index(d));
        x64_vir_text_append(context, text.data());
        return;
    }
    case vir::Op::X86Gather:
    case vir::Op::X86GatherMask: {
        /* the index in a, the base in the second operand's register, the mask in the third; into a
           scratch register when the destination is the index (the instruction wants the two
           different).  It clears the mask it reads, a copy.  The destination is zero in front of
           it: the lanes left out, and no wait for what the register held */
        static constexpr std::array<const char *, 4> names = {
            "vpgatherdd", "vpgatherdq", "vgatherdps", "vgatherdpd"};
        std::array<char, 256> text;
        const uint32_t index_size =
            vir::type_size(context->function->insns[i->a].type);
        const char *name = names[i->flags >> 2 & 3];
        const unsigned scale = 1u << (i->flags & vir::VirInsnFlagGatherScale);
        char index_letter = 'x';
        int into = d;

        if (index_size == 64)
            index_letter = 'z';
        else if (index_size == 32)
            index_letter = 'y';
        /* (ymm14 has the mask, and is the destination of a gather that nobody reads) */
        if (d == a || d == Xmm0 + 14)
            into = Xmm0 + 15;
        const int number = x64_vector_index(into);
        if (i->type == vir::Type::I64x8) {
            snprintf(text.data(), sizeof text,
                     "\tkxnorw\t%%k1, %%k1, %%k1\n\tvpxord\t%%zmm%d, %%zmm%d, "
                     "%%zmm%d\n\t%s\t(%%%s,%%%cmm%d,%u), %%zmm%d{%%k1}\n",
                     number, number, number, name, x64_register_names_64[c],
                     index_letter, x64_vector_index(a), scale, number);
            x64_vir_text_append(context, text.data());
        } else {
            if (i->c)
                snprintf(text.data(), sizeof text,
                         "\tvmovdqa\t%%ymm%d, %%ymm14\n",
                         x64_vector_index(x64_vir_register_number(p[2])));
            else
                snprintf(text.data(), sizeof text,
                         "\tvpcmpeqd\t%%ymm14, %%ymm14, %%ymm14\n");
            x64_vir_text_append(context, text.data());
            snprintf(text.data(), sizeof text,
                     "\tvpxor\t%%xmm%d, %%xmm%d, %%xmm%d\n\t%s\t%%ymm14, "
                     "(%%%s,%%%cmm%d,%u), %%ymm%d\n",
                     number, number, number, name, x64_register_names_64[c],
                     index_letter, x64_vector_index(a), scale, number);
            x64_vir_text_append(context, text.data());
        }
        if (into != d) {
            /* (vmovdqa64 is AVX-512's: a ymm copy is AVX's vmovdqa) */
            const char *copy = "vmovdqa";
            char letter = 'y';
            if (i->type == vir::Type::I64x8) {
                copy = "vmovdqa64";
                letter = 'z';
            }
            snprintf(text.data(), sizeof text, "\t%s\t%%%cmm%d, %%%cmm%d\n",
                     copy, letter, number, letter, x64_vector_index(d));
            x64_vir_text_append(context, text.data());
        }
        return;
    }
    case vir::Op::X86:
        if (vir::type_is_vector(i->type) &&
            !vir::type_is_vector(context->function->insns[i->a].type)) {
            /* a broadcast of a general register, through an xmm one */
            std::array<char, 96> text;
            char r = 'y';
            int through = x64_vector_index(d);

            if (i->type == vir::Type::I64x8)
                r = 'z';
            if (x64_register_is_high_vector(d))
                through = 14;
            if (context->vector_load && i->a == context->vector_load) {
                /* (the load is its memory operand) */
                context->vector_load = 0;
                if (!strcmp(x64_x86_code_mnemonic(i->c), "movq"))
                    snprintf(text.data(), sizeof text, "\tmovq\t%s, %%xmm%d\n",
                             context->vector_address, x64_vector_index(d));
                else
                    snprintf(text.data(), sizeof text, "\tv%s\t%s, %%%cmm%d\n",
                             x64_x86_code_mnemonic(i->c),
                             context->vector_address, r, x64_vector_index(d));
                x64_vir_text_append(context, text.data());
                return;
            }
            if (!strcmp(x64_x86_code_mnemonic(i->c), "unpcklps")) {
                /* two floats to the low lanes; nothing reads the high half */
                int high = c;
                if (d == c && d != a) {
                    high = Xmm0 + 14;
                    x64_mov(e, high, c);
                }
                x64_mov(e, d, a);
                snprintf(text.data(), sizeof text,
                         "\tunpcklps\t%%xmm%d, %%xmm%d\n",
                         x64_vector_index(high), x64_vector_index(d));
                x64_vir_text_append(context, text.data());
                return;
            }
            if (!strcmp(x64_x86_code_mnemonic(i->c), "movq")) {
                /* 64 bits to the low lane; nothing reads the high one */
                x64_mov(e, d, a);
                return;
            }
            if (a >= Xmm0) { /* (a float is in a vector register already) */
                snprintf(text.data(), sizeof text, "\tv%s\t%%xmm%d, %%%cmm%d\n",
                         x64_x86_code_mnemonic(i->c), x64_vector_index(a), r,
                         x64_vector_index(d));
                x64_vir_text_append(context, text.data());
                return;
            }
            snprintf(text.data(), sizeof text,
                     "\tvmovd\t%%%s, %%xmm%d\n\tv%s\t%%xmm%d, %%%cmm%d\n",
                     x64_register_names_32[a], through,
                     x64_x86_code_mnemonic(i->c), through, r,
                     x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            return;
        }
        if (!vir::type_is_vector(i->type) &&
            !vir::type_is_vector(context->function->insns[i->a].type)) {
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
            x64_vir_text_append(context, text.data());
            return;
        }
        if (!vir::type_is_vector(i->type) &&
            vir::type_size(context->function->insns[i->a].type) == 64) {
            /* a compare of two zmm registers: its mask's bits */
            std::array<char, 128> text;

            std::array<char, 8> predicate = {};
            const char *mnemonic = x64_x86_code_mnemonic(i->c);
            const char *result = x64_register_names_32[d];
            /* (kmovd: the 32 lanes of a word compare) */
            char width = 'w';

            if (!strcmp(mnemonic, "pcmpw") || !strcmp(mnemonic, "pcmpuw") ||
                !strcmp(mnemonic, "pmovw2m"))
                width = 'd';
            if (i->type == vir::Type::I64) {
                width = 'q';
                result = x64_register_names_64[d];
            }
            if (i->c & X64X86Immediate)
                snprintf(predicate.data(), sizeof predicate, "$%u, ",
                         i->c >> 16 & 0xff);
            if (i->c & X64X86Unary)
                snprintf(text.data(), sizeof text,
                         "\tv%s\t%%zmm%d, %%k1\n\tkmov%c\t%%k1, %%%s\n",
                         mnemonic, x64_vector_index(a), width, result);
            else
                snprintf(text.data(), sizeof text,
                         "\tv%s\t%s%%zmm%d, %%zmm%d, %%k1\n"
                         "\tkmov%c\t%%k1, %%%s\n",
                         mnemonic, predicate.data(), x64_vector_index(c),
                         x64_vector_index(a), width, result);
            x64_vir_text_append(context, text.data());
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
            x64_vir_text_append(context, text.data());
            return;
        }
        if (!vir::type_is_vector(i->type)) { /* movmsk: to a general register */
            std::array<char, 64> text;

            if (context->function->insns[i->a].type == vir::Type::I64x4)
                snprintf(text.data(), sizeof text, "\tv%s\t%%ymm%d, %%%s\n",
                         x64_x86_code_mnemonic(i->c), a - Xmm0,
                         x64_register_names_32[d]);
            else
                snprintf(text.data(), sizeof text, "\t%s\t%%xmm%d, %%%s\n",
                         x64_x86_code_mnemonic(i->c), a - Xmm0,
                         x64_register_names_32[d]);
            x64_vir_text_append(context, text.data());
            return;
        }
        if (vir::type_is_vector(i->type) &&
            vir::type_size(context->function->insns[i->a].type) >
                vir::type_size(i->type)) {
            /* a half of a wider vector (vextractf128, vextracti64x4) */
            std::array<char, 96> text;
            const char *source = "ymm", *result = "xmm";

            /* (vextractf128 $0: the low half is there already) */
            if (a == d && (i->c & X64X86Immediate) && !(i->c >> 16 & 0xff) &&
                !strncmp(x64_x86_code_mnemonic(i->c), "extract", 7))
                return;
            if (vir::type_size(context->function->insns[i->a].type) == 64)
                source = "zmm";
            if (vir::type_size(i->type) == 32)
                result = "ymm";
            if (i->c & X64X86Immediate)
                snprintf(text.data(), sizeof text,
                         "\tv%s\t$%u, %%%s%d, %%%s%d\n",
                         x64_x86_code_mnemonic(i->c), i->c >> 16 & 0xff, source,
                         x64_vector_index(a), result, x64_vector_index(d));
            else
                snprintf(text.data(), sizeof text, "\tv%s\t%%%s%d, %%%s%d\n",
                         x64_x86_code_mnemonic(i->c), source,
                         x64_vector_index(a), result, x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            return;
        }
        if (vir::type_is_vector(i->type) && (i->c & X64X86Immediate) &&
            !(i->c & X64X86Unary) &&
            vir::type_size(context->function->insns[i->b].type) <
                vir::type_size(i->type)) {
            /* an insert: a narrower vector into a copy of a wider one */
            std::array<char, 128> text;
            const char *narrow = "xmm", *result = "ymm";

            if (vir::type_size(context->function->insns[i->b].type) == 32)
                narrow = "ymm";
            if (vir::type_size(i->type) == 64)
                result = "zmm";
            snprintf(text.data(), sizeof text,
                     "\tv%s\t$%u, %%%s%d, %%%s%d, %%%s%d\n",
                     x64_x86_code_mnemonic(i->c), i->c >> 16 & 0xff, narrow,
                     x64_vector_index(c), result, x64_vector_index(a), result,
                     x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            return;
        }
        if (vir::type_is_vector(i->type) &&
            vir::type_size(context->function->insns[i->a].type) <
                vir::type_size(i->type)) {
            /* a vector of a wider one from a narrower one (vcvtph2ps) */
            std::array<char, 96> text;
            const char *source = "xmm", *result = "ymm";

            if (vir::type_size(context->function->insns[i->a].type) == 32)
                source = "ymm";
            if (vir::type_size(i->type) == 64)
                result = "zmm";
            snprintf(text.data(), sizeof text, "\tv%s\t%%%s%d, %%%s%d\n",
                     x64_x86_code_mnemonic(i->c), source, x64_vector_index(a),
                     result, x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            return;
        }
        if (context->vector_load &&
            (i->a == context->vector_load || i->b == context->vector_load)) {
            int first = a;

            if (i->b != context->vector_load)
                first = c; /* (they trade places) */
            if (vir::type_size(i->type) == 16)
                x64_vir_x86_emit(context, i->c, d, first, X64RegisterNone,
                                 context->vector_address);
            else
                x64_vir_x86_wide_emit(context, i->c, d, first, X64RegisterNone,
                                      i->type, context->vector_address);
            context->vector_load = 0;
        } else if (vir::type_size(i->type) > 16)
            x64_vir_x86_wide_emit(context, i->c, d, a, c, i->type, nullptr);
        else
            x64_vir_x86_emit(context, i->c, d, a, c, nullptr);
        return;
    case vir::Op::Ehtypeid: /* the type's index in the function's type table */
        x64_record_emit_three_registers(e, X64OpMovi, 4, d, X64RegisterNone,
                                        X64RegisterNone)
            ->immediate = codegen_eh_ttype_index(e, &e->walk_state->eh_lsda,
                                                 reference_index(i->a));
        return;
    case vir::Op::Proj:
        if (context->function->insns[i->a].op == vir::Op::Asm &&
            res != vir::VirRegisterNone) { /* (in its fixed register) */
            int from = x64_vir_register_number(codegen::vir_asm_output_register(
                context->function, &context->function->insns[i->a], i->b));

            if (d != from)
                x64_mov(e, d, from);
        }
        return;
    case vir::Op::Nop:
    case vir::Op::Bparam:
        return;
    case vir::Op::Asm:
    case vir::Op::Asmgoto:
        codegen::x64_vir_asm_lower(context, b, i, p, n, res);
        return;
    case vir::Op::Barrier:
        x64_record_emit(e, X64OpBarrier);
        x64_vir_barrier_text(context, vir::barrier_kind(i->flags));
        return;
    case vir::Op::Memcpy:
    case vir::Op::Memset:
        if (x64_vir_memory_block_is_small(context->function, i)) {
            x64_vir_memory_block_lower(context, i, a, c);
            x64_vir_words_note(context, *i);
            return;
        }
        x64_record_emit(e, X64OpRep)->condition = i->op == vir::Op::Memset;
        return;
    case vir::Op::
        Landingpad: /* (its mark is the block's first: x64_vir_landing_pad_enter) */
        return;
    case vir::Op::Resume: { /* _Unwind_Resume(exception) */
        cc::Unit *c2 = e->compile_context;
        uint32_t ref =
            reference_make(CodegenReferenceSymbol, c2->eh_resume_sym);

        if (!c2->eh_resume_sym)
            x64_vir_fail(context,
                         virbuild_failure(VirbuildFailureExceptionsLowering));
        if (a != Rdi)
            x64_mov(e, Rdi, a);
        codegen_reference_note(e, ref);
        {
            /* (a call site without a pad: C++'s personality routine terminates at an address in none) */
            WalkState *state = e->walk_state;
            uint32_t k = x64_eh_call_site_new(state);

            state->eh_sites[k].node = 0;
            state->eh_sites[k].cs_start = ++state->eh_marks;
            x64_record_emit(e, X64OpEhmark)->label =
                state->eh_sites[k].cs_start;
            x64_record_emit(e, X64OpCall)->reference = ref;
            state->eh_sites[k].cs_end = ++state->eh_marks;
            x64_record_emit(e, X64OpEhmark)->label = state->eh_sites[k].cs_end;
        }
        x64_record_emit(e, X64OpUd2);
        e->has_calls = true;
        return;
    }
    case vir::Op::Call:
    case vir::Op::Invoke: {
        bool musttail =
            i->op == vir::Op::Call && (i->flags & vir::VirInsnFlagCallMusttail);
        /* (vzeroupper would clear the upper halves of the arguments) */
        if (context->uses_ymm &&
            !x64_vir_passes_wide(context->function, i->b, false))
            x64_vir_text_append(context, "\tvzeroupper\n");
        uint32_t ng = context->function->extra[i->c];
        bool callms = vir::signature_is_ms(context->function->extra[i->b]);
        int total = 0, nf = 0;
        bool stacked = false; /* (an argument on the stack) */
        bool late = false;    /* (one in memory whose place is a register) */
        X64Arguments counted(context->function, i->b, callms);
        for (uint32_t k = 0; k < ng; k++) {
            X64Argument argument = counted.next();
            if (argument.reg == vir::VirRegisterNone) {
                stacked = true;
                uint32_t bytes = argument.object_size;
                int word_bytes = 8;
                if (bytes)
                    word_bytes = static_cast<int>(bytes);
                else if (vir::type_is_vector(
                             context->function
                                 ->insns[context->function->extra[i->c + 1 + k]]
                                 .type))
                    word_bytes = static_cast<int>(vir::type_size(
                        context->function
                            ->insns[context->function->extra[i->c + 1 + k]]
                            .type));
                total = argument.stack - 16 + word_bytes;
            } else {
                late = late || k + 1 >= vir::REGISTER_CONSTRAINT_MAX;
                if (vir::register_class_of(argument.reg))
                    nf++;
            }
        }
        if (callms && total < 32)
            total = 32; /* the shadow space */
        int outgoing_align = static_cast<int>(
            x64::vir_stack_argument_alignment(context->function, i->b));
        if (callms)
            outgoing_align = 16;
        total = common::align_up_power(total, outgoing_align);
        /* (x86-64 System V and Windows x64: a musttail call jumps past the
           epilogue as clang's; stack arguments are staged below rsp and copied
           to the caller's own incoming argument slots at (%rbp + off)) */
        /* a sibling call: nothing on the stack, and al free for the callee's
           address (a variadic call through a pointer needs both) */
        const vir::Insn *target = &context->function->insns[i->a];
        bool tls_gd = target->op == vir::Op::Symaddr &&
                      reference_kind(target->a) == CodegenReferenceTlsGd;
        bool sibling =
            !musttail && !tls_gd && i->op == vir::Op::Call && !total &&
            !callms &&
            !(p[0] != vir::VirRegisterNone &&
              vir::signature_is_variadic(context->function->extra[i->b])) &&
            virbuild_call_is_sibling(e, context->function, context->ret32,
                                     context->tail, b, v);
        if (total && (!musttail || stacked))
            x64_record_emit(e, X64OpAdjsp)->immediate = -total;
        const bool saves =
            !sibling && context->saves_registers && context->saves_registers[v];
        if (saves)
            x64_vir_live_registers_save(context, v, true);
        X64Arguments stored(context->function, i->b, callms);
        for (uint32_t k = 0; k < ng; k++) {
            X64Argument argument = stored.next();
            if (argument.reg != vir::VirRegisterNone)
                continue;
            int off = argument.stack;
            uint32_t value = context->function->extra[i->c + 1 + k];
            uint8_t r = p[k + 1];
            uint32_t bytes = argument.object_size;
            if (bytes) {
                /* (past the constraint's operands: the record's address is in
                   memory, read again before each part of the copy, which may
                   take the one free register) */
                bool reload =
                    r == vir::VirRegisterNone &&
                    context->function->insns[value].op != vir::Op::Slotaddr;
                if (reload)
                    r = static_cast<uint8_t>(context->general_temporary);
                for (uint32_t pos = 0; pos < bytes;) {
                    uint32_t left = bytes - pos;
                    int width = 0;
                    if (reload && value < context->function->constant_count)
                        x64_vir_constant_materialize(context, r, value);
                    else if (reload)
                        x64_vir_slot_access(context, true, r,
                                            context->allocation->slot[value]);
                    /* (-mgeneral-regs-only, -mno-sse: no vector register) */
                    if (left >= 16 && !x64_target_has_no_simd(e)) {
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
                    int tmp = 0;
                    if (width == 16) {
                        tmp = Xmm0 + 14;
                    } else {
                        tmp = context->general_temporary;
                    }
                    CodegenLvalue src = {
                        .kind = CodegenLvalueRegister,
                        .register_number =
                            static_cast<uint8_t>(x64_vir_register_number(r)),
                        .offset = pos};
                    if (r == vir::VirRegisterNone) {
                        /* (a slot's address, left in memory: the slot) */
                        const vir::Insn *slot =
                            &context->function->insns[value];
                        src = {.kind = CodegenLvalueFrame,
                               .offset = context->slot[slot->a] +
                                         x64_vir_constant_bits(slot) + pos};
                    }
                    CodegenLvalue dst = {
                        .kind = CodegenLvalueRegister,
                        .register_number = Rsp,
                        .offset = static_cast<uint32_t>(off - 16) + pos};
                    x64_record_emit_memory(e, X64OpLd, width, tmp, &src, false);
                    x64_record_emit_memory(e, X64OpSt, width, tmp, &dst, false);
                    pos += static_cast<uint32_t>(width);
                }
                continue;
            }
            if (r == vir::VirRegisterNone) {
                r = static_cast<uint8_t>(
                    vir::register_class(context->function->insns[value].type)
                        ? vir::register_make(1, 14)
                        : context->general_temporary);
                if (value < context->function->constant_count)
                    x64_vir_constant_materialize(context, r, value);
                else
                    x64_vir_slot_access(context, true, r,
                                        context->allocation->slot[value]);
            }
            CodegenLvalue at = {.kind = CodegenLvalueRegister,
                                .register_number = Rsp,
                                .offset = off - 16};
            vir::Type value_type = context->function->insns[value].type;
            int width = x64_vir_type_size(value_type);
            if (vir::type_is_vector(value_type))
                width = static_cast<int>(vir::type_size(value_type));
            x64_record_emit_memory(e, X64OpSt, width,
                                   x64_vir_register_number(r), &at, false);
        }
        if (musttail && stacked) {
            /* x86-64 (System V & Windows): the stack arguments, stored below
               rsp first (a value may still be read from an incoming one), go
               to the caller's own incoming words at (%rbp + off), where the
               callee finds them after the jump (as clang) */
            X64Arguments moved(context->function, i->b, callms);
            for (uint32_t k = 0; k < ng; k++) {
                X64Argument argument = moved.next();
                if (argument.reg != vir::VirRegisterNone)
                    continue;
                int off = argument.stack;
                uint32_t value = context->function->extra[i->c + 1 + k];
                uint32_t bytes = argument.object_size;
                uint32_t width = 8;
                if (bytes)
                    width = bytes;
                vir::Type vt = context->function->insns[value].type;
                if (!bytes && vir::type_is_vector(vt))
                    width = vir::type_size(vt);
                for (uint32_t pos = 0; pos < width; pos += 8) {
                    CodegenLvalue from = {.kind = CodegenLvalueRegister,
                                          .register_number = Rsp,
                                          .offset =
                                              static_cast<uint32_t>(off - 16) +
                                              pos},
                                  to = {.kind = CodegenLvalueRegister,
                                        .register_number = Rbp,
                                        .offset =
                                            static_cast<uint32_t>(off) + pos};
                    x64_record_emit_memory(e, X64OpLd, 8,
                                           context->general_temporary, &from,
                                           false);
                    x64_record_emit_memory(
                        e, X64OpSt, 8, context->general_temporary, &to, false);
                }
            }
            x64_record_emit(e, X64OpAdjsp)->immediate = total;
        }
        bool indirect = p[0] != vir::VirRegisterNone;
        /* the callee's own register, as clang's callq *%rax; r11 when al is set for a variadic
           call (the callee may be in rax) or for a tail call */
        int callee_register = R11;
        if (indirect && !late &&
            !vir::signature_is_variadic(context->function->extra[i->b]) &&
            !musttail && !sibling)
            callee_register = a;
        else if (indirect && !late &&
                 !vir::signature_is_variadic(context->function->extra[i->b]) &&
                 !callms) {
            /* (a tail call: a register that the epilogue leaves alone; Windows' unwinder knows
               the jump to *%rax) */
            callee_register = Rax;
            if (!context->ms && ((X64_TEMPORARIES >> a & 1) ||
                                 (e->x64_context->preserves_none && a != Rbp)))
                callee_register = a;
            x64_mov(e, callee_register, a);
        } else if (indirect)
            x64_mov(e, R11, a);
        /* (last: nothing else is read from an argument's register now) */
        X64Arguments loaded(context->function, i->b, callms);
        /* (a constant may be built in the temporary, which can be r11, the
           callee's now; rax is no argument's, and al is set below) */
        int temporary = context->general_temporary;
        context->general_temporary = Rax;
        for (uint32_t k = 0; late && k < ng; k++) {
            uint8_t r = loaded.next().reg;
            if (k + 1 < vir::REGISTER_CONSTRAINT_MAX ||
                r == vir::VirRegisterNone)
                continue;
            uint32_t value = context->function->extra[i->c + 1 + k];
            if (value < context->function->constant_count)
                x64_vir_constant_materialize(context, r, value);
            else
                x64_vir_slot_access(context, true, r,
                                    context->allocation->slot[value]);
        }
        context->general_temporary = temporary;
        if (callms &&
            vir::signature_is_variadic(context->function->extra[i->b])) {
            X64Arguments arguments(context->function, i->b, true);
            for (uint32_t k = 0; k < ng && k < 4;
                 k++) { /* a float also in its integer register */
                uint8_t r = arguments.next().reg;
                if (vir::register_class_of(r))
                    x64_record_emit_three_registers(
                        e, X64OpMov, 8, x64w_argreg(static_cast<int>(k)),
                        x64_vir_register_number(r), X64RegisterNone);
            }
        } else if (vir::signature_is_variadic(context->function->extra[i->b]))
            x64_record_emit_move_immediate(e, Rax, nf);
        if (musttail || sibling) {
            /* (the epilogue checks the canary with r11; else al, set for a variadic callee, stays) */
            if (indirect && callee_register == R11 &&
                (context->ms || e->walk_state->stack_pointer_needed)) {
                callee_register = Rax;
                x64_mov(e, Rax, R11);
            }
            Record *jump = x64_record_emit(e, X64OpTailcall);
            jump->condition = indirect;
            if (indirect)
                jump->registers[1] = static_cast<uint8_t>(callee_register);
            if (!indirect) {
                const vir::Insn *callee = &context->function->insns[i->a];
                codegen_reference_note(e, callee->a);
                jump->reference = callee->a;
            }
            /* (the jump is behind the epilogue: it needs no aligned frame,
               and only stack arguments go below rsp before it) */
            if (stacked || callms)
                e->has_calls = true;
            context->skip = v + 1;
            return;
        }
        Record *call = nullptr;
        /* an invoke: the call between two marks, a site of the exception table */
        uint32_t eh_site = 0;
        if (i->op == vir::Op::Invoke)
            eh_site = x64_vir_eh_site_begin(context, i);
        if (indirect) {
            call = x64_record_emit_three_registers(
                e, X64OpCallr, 8, X64RegisterNone, callee_register,
                X64RegisterNone);
        } else if (tls_gd) {
            uint32_t variable = reference_make(CodegenReferenceSymbol,
                                               reference_index(target->a));
            codegen_reference_note(e, variable);
            call = x64_record_emit(e, X64OpTls);
            call->registers[0] = Rax;
            call->reference = variable;
            call->condition = 2;
        } else {
            const vir::Insn *callee = &context->function->insns[i->a];
            codegen_reference_note(e, callee->a);
            call = x64_record_emit(e, X64OpCall);
            call->reference = callee->a;
        }
        /* (what the callee writes: effects.cpp, print.cpp's save set) */
        call->shift = callms ? X64CalleeMicrosoft : X64CalleeStandard;
        if (vir::signature_preserves_none(context->function->extra[i->b]))
            call->shift = X64CalleePreserveNone;
        if (eh_site)
            x64_vir_eh_site_end(context, eh_site);
        if (total)
            x64_record_emit(e, X64OpAdjsp)->immediate = total;
        if (saves)
            x64_vir_live_registers_save(context, v, false);
        x64_vir_x87_result_move(context, i->b, false);
        /* (what has_calls says is that the frame keeps rsp aligned for them) */
        e->has_calls = e->has_calls || !saves;
        if (i->op == vir::Op::Invoke)
            x64_vir_invoke_finish(context, b, i, res, d);
        return;
    }
    case vir::Op::Param: {
        if (res == vir::VirRegisterNone || !context->uses[v])
            return; /* (nothing reads it) */
        X64Argument argument = x64_vir_parameter(context, i);
        if (argument.reg == vir::VirRegisterNone) {
            CodegenLvalue at = {.kind = CodegenLvalueFrame,
                                .offset = argument.stack};
            bool mem = argument.object_size != 0;
            int selected_3 = 0;
            if (mem) {
                selected_3 = X64OpLea;
            } else {
                selected_3 = X64OpLd;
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
        CodegenLvalue at = x64_vir_memory_operand(context, i->a, a);
        bool folded = context->memory_value == i->a;
        if (folded) {
            at.register_number = static_cast<uint8_t>(context->memory_base);
            at.offset = context->memory_offset;
            context->memory_value = 0;
        }
        bool load = i->op != vir::Op::Store;
        if (i->op == vir::Op::Store) {
            x64_vir_words_note(context, *i);
            c = stored_register(context, *i, c);
        }
        vir::Type ty{};
        if (load) {
            ty = i->type;
        } else {
            ty = context->function->insns[i->b].type;
        }
        const bool sign = load && i->flags & vir::VirInsnFlagMs;
        int width = 1 << vir::insn_width_log2(i->flags);
        if (vir::type_is_vector(ty) &&
            (load || !(i->flags & vir::VirInsnFlagLowLane)))
            width = static_cast<int>(vir::type_size(ty));
        /* (the frame's register has another name when the code is printed) */
        const bool in_frame =
            at.register_number == X64RegisterFrame ||
            (at.register_number == Rbp && !e->x64_context->stack_pointer_frame);
        if (i->op == vir::Op::Load && at.kind == CodegenLvalueRegister &&
            !(folded && in_frame)) {
            int index = X64RegisterNone;

            if (folded && context->memory_is_indexed)
                index = context->memory_index;
            if (x64_vir_vector_load_fold(context, b, v, at.register_number,
                                         index)) {
                int length = snprintf(
                    context->vector_address, sizeof context->vector_address,
                    "%lld(%%%s", static_cast<long long>(at.offset),
                    x64_register_names_64[at.register_number]);

                if (index != X64RegisterNone)
                    length += snprintf(context->vector_address + length,
                                       sizeof context->vector_address -
                                           static_cast<size_t>(length),
                                       ",%%%s,%d", x64_register_names_64[index],
                                       1 << context->memory_shift);
                snprintf(context->vector_address + length,
                         sizeof context->vector_address -
                             static_cast<size_t>(length),
                         ")");
                context->vector_load = v;
                const uint32_t lane = x64_vir_broadcast_embeds(
                    context, b, v, at.register_number, index);
                if (lane) {
                    /* (vector_address holds the longest operand and this) */
                    length = static_cast<int>(strlen(context->vector_address));
                    snprintf(context->vector_address + length,
                             sizeof context->vector_address -
                                 static_cast<size_t>(length),
                             "{1to%u}", 64 / lane);
                    context->vector_load = context->vector_skip = v + 1;
                }
                return;
            }
        }
        if (folded && context->memory_is_indexed) {
            int selected_4 = 0;
            if (load) {
                selected_4 = d;
            } else {
                selected_4 = X64RegisterNone;
            }
            int selected_5 = 0;
            if (load) {
                selected_5 = X64RegisterNone;
            } else {
                selected_5 = c;
            }
            /* a small constant is the store's immediate; a larger one (the allocator left it out of
               a register) goes through the scratch register */
            int64_t k = 0;
            bool immediate = false;
            if (x64::vir_store_immediate(context->function, i, &k)) {
                if (k >= -codegen::X64_INDEXED_IMMEDIATE_MAX - 1 &&
                    k <= codegen::X64_INDEXED_IMMEDIATE_MAX) {
                    immediate = true;
                } else {
                    selected_5 = context->general_temporary;
                    x64_record_emit_three_registers(e, X64OpMovi, 8, selected_5,
                                                    X64RegisterNone,
                                                    X64RegisterNone)
                        ->immediate = k;
                }
            }
            int selected_6 = 0;
            if (load) {
                selected_6 = X64OpLdx;
            } else if (immediate) {
                selected_6 = X64OpStxi;
            } else {
                selected_6 = X64OpStx;
            }
            Record *r = x64_record_emit_three_registers(
                e, selected_6, width, selected_4, at.register_number,
                selected_5);
            r->registers[3] = static_cast<uint8_t>(context->memory_index);
            r->shift = context->memory_shift;
            r->condition = sign;
            r->offset = static_cast<int32_t>(at.offset);
            /* (an integer load that dies at its one reader: codegen::x64_load_operand_fold_at) */
            if (load && context->context->unit->options->opt &&
                !(i->flags & (vir::VirInsnFlagVol | vir::VirInsnFlagMs)) &&
                !vir::register_class(i->type) &&
                x64::vir_value_dies_at_reader(context, b, v))
                r->registers[2] = codegen::X64IndexedLoadDiesAtReader;
            if (immediate)
                codegen::x64_indexed_store_immediate_set(r, k);
        } else if (int64_t k = 0;
                   x64::vir_store_immediate(context->function, i, &k)) {
            x64_record_emit_memory(e, X64OpSti, width, X64RegisterNone, &at,
                                   false);
            codegen::x64_store_immediate_set(
                &e->x64_context->records[e->x64_context->record_count - 1],
                static_cast<int32_t>(k));
        } else {
            x64_record_emit_memory(e, load ? X64OpLd : X64OpSt, width,
                                   load ? d : c, &at, sign);
            /* (the register dies at its one reader: codegen::x64_load_operand_fold_at) */
            Record *r =
                &e->x64_context->records[e->x64_context->record_count - 1];
            if (i->op == vir::Op::Load && r->opcode == X64OpLd &&
                !(i->flags & vir::VirInsnFlagVol) &&
                x64::vir_value_dies_at_reader(context, b, v))
                r->shift = codegen::X64LoadDiesAtReader;
        }
        return;
    }
    case vir::Op::Neg:
    case vir::Op::Not:
        if (vir::type_is_vector(i->type)) {
            std::array<char, 200> text;
            const char *selected_7 = nullptr;
            if (i->op == vir::Op::Neg) {
                selected_7 = "pxor";
            } else {
                selected_7 = "pcmpeqd";
            }
            const char *selected_8 = nullptr;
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
                     selected_7, selected_8, a - Xmm0, d - Xmm0);
            x64_vir_text_append(context, text.data());
        } else
            x64_record_emit_three_registers(
                e, i->op == vir::Op::Neg ? X64OpNeg : X64OpNot, sz, d, a,
                X64RegisterNone);
        return;
    case vir::Op::P2i:
    case vir::Op::I2p:
    case vir::Op::Trunc:
    case vir::Op::Bitcast:
        if (x64_vir_is_constant_float(context->function, *i)) {
            x64_vir_float_materialize(
                context, d, sz,
                x64_vir_constant_bits(&context->function->insns[i->a]));
            return;
        }
        /* An i32 value does not promise anything about the upper GPR bits;
		 * a later unsigned EXT is responsible for clearing them if needed. */
        if (d == a)
            return;
        if (vir::type_is_vector(i->type)) {
            x64_record_emit_three_registers(e, X64OpMov, 16, d, a,
                                            X64RegisterNone);
            return;
        }
        x64_record_emit_three_registers(e, X64OpMov, sz, d, a, X64RegisterNone);
        return;
    case vir::Op::Ext: {
        if (vir::insn_width_log2(i->flags) == 3) {
            x64_mov(e, d, a);
            return;
        }
        if (d == a && x64::vir_extension_is_unread(context, b, v))
            return;
        /* (a comparison's result is 0 or 1 in its whole register, setcc and movzbl: an
           unsigned extension of it is the value, !x's ext.1u before its xor) */
        if (!(i->flags & vir::VirInsnFlagMs) &&
            (context->function->insns[i->a].op == vir::Op::Icmp ||
             context->function->insns[i->a].op == vir::Op::Fcmp) &&
            !vir::type_is_vector(context->function->insns[i->a].type) &&
            context->allocation->slot[i->a] == vir::BLOCK_NONE) {
            x64_mov(e, d, a);
            return;
        }
        if (vir::insn_width_log2(i->flags) == 2 &&
            ((i->flags & vir::VirInsnFlagMs)
                 ? x64_vir_value_is_sign_extended(context, i->a)
                 : x64_vir_value_upper_half_is_clear(context->function, i->a) ||
                       x64::vir_extension_is_shifted(context, b, v))) {
            x64_mov(e, d, a);
            return;
        }
        Record *r = x64_record_emit_three_registers(
            e, X64OpExt, 1 << vir::insn_width_log2(i->flags), d, a,
            X64RegisterNone);
        r->condition = !!(i->flags & vir::VirInsnFlagMs);
        if (x64::vir_value_dies_at_reader(context, b, v))
            r->registers[2] = codegen::X64ExtensionDiesAtReader;
        return;
    }
    case vir::Op::Rotl: {
        int64_t count = 0;

        if (!x64_vir_value_immediate(context->function, i->b, &count))
            VBUG("x64 lowering: rotl by a count that is no immediate");
        x64_record_emit_three_registers(e, X64OpRoli, sz, d, a, X64RegisterNone)
            ->immediate = count;
        return;
    }
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr: {
        int64_t count = 0;
        if (vir::type_is_vector(i->type)) { /* (by a constant) */
            std::array<char, 48> text = {};
            const char *name = "psrad";
            x64_vir_value_immediate(context->function, i->b, &count);
            if (d != a)
                x64_record_emit_three_registers(e, X64OpMov, 16, d, a,
                                                X64RegisterNone);
            if (i->type == vir::Type::I16x8)
                name = "psrlw";
            else if (i->op == vir::Op::Shl)
                name = "pslld";
            else if (i->op == vir::Op::Lshr)
                name = "psrld";
            if (i->type == vir::Type::I64x2) {
                name = "psrlq"; /* (SSE has no psraq, and nothing makes one) */
                if (i->op == vir::Op::Shl)
                    name = "psllq";
            }
            snprintf(text.data(), sizeof text, "\t%s\t$%d, %%xmm%d\n", name,
                     static_cast<int>(count), d - Xmm0);
            x64_vir_text_append(context, text.data());
            return;
        }
        if (v > context->function->blocks[b].first && i->a == v - 1 &&
            x64::vir_half_is_swapped(context, b, v - 1)) {
            x64_record_emit_three_registers(e, X64OpBswap, 2, d, a,
                                            X64RegisterNone);
            return;
        }
        if (v > context->function->blocks[b].first && i->a == v - 1 &&
            x64::vir_extension_is_shifted(context, b, v - 1))
            sz = 4;
        if (x64::vir_shift_is_narrow(context, b, v, &count)) {
            int64_t m = 0;

            sz = 4; /* (the and after it keeps bits below 32 only) */
            x64_vir_value_immediate(context->function,
                                    context->function->insns[v + 1].b, &m);
            /* bits 8-15 of rax, rcx, rdx or rbx: its high byte register, into one
               that needs no REX prefix */
            if (count == 8 && m == 0xff && a >= 0 && a <= Rbx && d >= 0 &&
                d < 8) {
                Record *r = x64_record_emit_three_registers(e, X64OpExt, 1, d,
                                                            a, X64RegisterNone);
                r->condition = 0;
                r->shift = 1; /* (the high byte register) */
                context->high_byte_value = v;
                return;
            }
        }
        if (x64_vir_value_immediate(context->function, i->b, &count) &&
            count >= 0 && count < (i->type == vir::Type::I32 ? 32 : 64)) {
            int selected_9 = 0;
            if (i->op == vir::Op::Shl) {
                selected_9 = X64OpShli;
            } else if (i->op == vir::Op::Lshr) {
                selected_9 = X64OpShri;
            } else {
                selected_9 = X64OpSari;
            }
            x64_record_emit_three_registers(e, selected_9, sz, d, a,
                                            X64RegisterNone)
                ->immediate = count;
            return;
        }
        if (context->bmi2) {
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
            x64_vir_text_append(context, text.data());
            return;
        }
        /* The result may be rcx (the count's register): moving the first
		 * operand there would destroy cl.  Then shift in the reserved scratch
		 * and publish the result; else shift in the result's register. */
        int shifted = d;

        if (d == c)
            shifted = context->general_temporary;
        x64_mov(e, shifted, a);
        int selected_10 = 0;
        if (i->op == vir::Op::Shl) {
            selected_10 = X64OpShl;
        } else if (i->op == vir::Op::Lshr) {
            selected_10 = X64OpShr;
        } else {
            selected_10 = X64OpSar;
        }
        x64_record_emit_three_registers(e, selected_10, sz, shifted, shifted,
                                        c);
        if (shifted != d)
            x64_record_emit_three_registers(e, X64OpMov, sz, d, shifted,
                                            X64RegisterNone);
        return;
    }
    case vir::Op::Addc:
    case vir::Op::Subb: {
        std::array<uint8_t, 2> op = {X64OpAdd, X64OpAdc};
        if (i->op == vir::Op::Subb)
            op = {X64OpSub, X64OpSbb};
        const bool has_bit =
            carry_flag_make(context, i->c, x64_vir_register_number(p[2]));
        int64_t k = 0;
        if (p[1] == vir::VirRegisterNone) {
            c = X64RegisterNone;
            x64_vir_value_immediate(context->function, i->b, &k);
            if (!has_bit) { /* (the immediate's own forms) */
                op[0] = X64OpAddi;
                if (i->op == vir::Op::Subb)
                    op[0] = X64OpSubi;
            }
        }
        if (x64_vir_carry_follows(context, b, v))
            context->carry_record = e->x64_context->record_count;
        x64_record_emit_three_registers(e, op[has_bit], sz, d, a, c)
            ->immediate = k;
        return;
    }
    case vir::Op::Carry:
        if (!x64_vir_carry_flags_hold(context, v))
            VBUG("x64: a carry's flags were overwritten");
        carry_flag_set(context, b, v, d, true);
        return;
    case vir::Op::Icmp: {
        static const auto cc = std::to_array<const uint8_t>(
            {X64ConditionE, X64ConditionNe, X64ConditionL, X64ConditionLe,
             X64ConditionG, X64ConditionGe, X64ConditionB, X64ConditionBe,
             X64ConditionA, X64ConditionAe});
        bool narrow_unsigned = false;
        uint8_t selected_condition = cc[i->flags & 15];
        if (x64_vir_carry_flags_hold(context, v)) {
            carry_flag_set(context, b, v, d, context->carry_is_set);
            return;
        }
        if (negated_flags_set(context, b, v, d))
            return;
        if (context->compare_memory_value == v) {
            int other = 0;
            if (context->compare_memory_side) {
                other = a;
            } else {
                other = c;
            }
            narrow_unsigned = context->compare_memory_unsigned;
            Record *r = x64_record_emit_three_registers(
                e, X64OpCmpm, context->compare_memory_size, X64RegisterNone,
                context->memory_base, other);
            uint8_t selected_11 = 0;
            if (context->memory_is_indexed) {
                selected_11 = static_cast<uint8_t>(context->memory_index);
            } else {
                selected_11 = X64RegisterNone;
            }
            r->registers[3] = selected_11;
            r->shift = context->memory_shift;
            r->offset = static_cast<int32_t>(context->memory_offset);
            r->condition = context->compare_memory_side;
            if (context->memory_base == Rip)
                r->reference = context->memory_reference;
            if (!context->compare_memory_side && p[1] == vir::VirRegisterNone) {
                int64_t k = 0;
                x64_vir_value_immediate(context->function, i->b, &k);
                r->registers[2] = X64RegisterNone;
                x64_memory_immediate_set(r, static_cast<int32_t>(k));
            }
            context->compare_memory_value = 0;
        } else if (p[1] == vir::VirRegisterNone) {
            int64_t k = 0;
            x64_vir_value_immediate(context->function, i->b, &k);
            const int size = compare_size(context->function, *i);

            if (!codegen::x64_vir_flags_are_of_result(context, b, i->a, a, size,
                                                      k, &selected_condition))
                x64_vir_constant_compare_emit(context, a, size,
                                              static_cast<uint64_t>(k));
        } else
            x64_record_emit_three_registers(e, X64OpCmp,
                                            compare_size(context->function, *i),
                                            X64RegisterNone, a, c);
        compare_again_drop(context, b, &selected_condition);
        context->compare_condition = v;
        context->compare_block = b;
        context->setcc_record = e->x64_context->record_count;
        const unsigned condition = i->flags & 15;
        if (narrow_unsigned && condition >= 2 && condition <= 5)
            /* slt, sle, sgt, sge -> ult, ule, ugt, uge */
            selected_condition = cc[condition + 4];
        x64_record_emit_three_registers(e, X64OpSetcc, 4, d, X64RegisterNone,
                                        X64RegisterNone)
            ->condition = selected_condition;
        return;
    }
    case vir::Op::Fcmp: {
        int cc = i->flags & 15;
        /* (une x, x is uno x, x: only a NaN is unequal to itself, so jp, not jne and jp) */
        if (cc == 1 && i->a == i->b)
            cc = 6;
        /* (and oeq x, x is `ordered`: jnp) */
        const bool is_ordered = !cc && i->a == i->b;
        bool swap = cc == 2 || cc == 3;
        /* a value, not the flags of a branch: the mask's low bit, not setcc of two flags */
        if (cc < 2 && !is_ordered &&
            !x64_vir_equality_is_flags(context, b, v)) {
            const int mask = Xmm0 + 15;
            const int size =
                x64_vir_type_size(context->function->insns[i->a].type);

            x64_record_emit_three_registers(e, X64OpFequal, size, mask, a, c)
                ->condition = static_cast<uint8_t>(cc);
            x64_record_emit_three_registers(e, X64OpMov, 4, d, mask,
                                            X64RegisterNone);
            x64_record_emit_three_registers(e, X64OpAndi, 4, d, d,
                                            X64RegisterNone)
                ->immediate = 1;
            return;
        }
        int first = a, second = c;
        if (swap) {
            first = c;
            second = a;
        }
        x64_record_emit_three_registers(
            e, X64OpFcmp,
            x64_vir_type_size(context->function->insns[i->a].type),
            X64RegisterNone, first, second)
            ->label = pool_entry;
        if (cc < 2 && !is_ordered) {
            context->fsetcc_value = v;
            context->fsetcc_block = b;
            context->fsetcc_record = e->x64_context->record_count;
            x64_record_emit_three_registers(e, X64OpFsetcc, 4, d,
                                            X64RegisterNone, X64RegisterNone)
                ->condition = static_cast<uint8_t>(cc);
        } else {
            /* (a branch on it reads the flags the compare made) */
            context->compare_condition = v;
            context->compare_block = b;
            context->setcc_record = e->x64_context->record_count;
            if (is_ordered) {
                x64_record_emit_three_registers(
                    e, X64OpSetcc, 4, d, X64RegisterNone, X64RegisterNone)
                    ->condition = X64ConditionNp;
            } else if (cc == 6) {
                x64_record_emit_three_registers(
                    e, X64OpSetcc, 4, d, X64RegisterNone, X64RegisterNone)
                    ->condition = X64ConditionP;
            } else if (cc == 7) {
                x64_record_emit_three_registers(
                    e, X64OpSetcc, 4, d, X64RegisterNone, X64RegisterNone)
                    ->condition = X64ConditionNe;
            } else if (cc == 2 || cc == 4) {
                x64_record_emit_three_registers(
                    e, X64OpSetcc, 4, d, X64RegisterNone, X64RegisterNone)
                    ->condition = X64ConditionA;
            } else {
                x64_record_emit_three_registers(
                    e, X64OpSetcc, 4, d, X64RegisterNone, X64RegisterNone)
                    ->condition = X64ConditionAe;
            }
        }
        return;
    }
    case vir::Op::Select: {
        if (!vir::register_class(i->type)) {
            int no = x64_vir_register_number(p[2]);
            if (x64_vir_select_by_equality(
                    context, b, v,
                    {.result = d, .yes = c, .no = no, .size = sz}))
                return;
            uint8_t cc = x64_vir_condition_lower(context, b, v, i->a, a);
            if (d == c) {
                int swap = c;
                c = no;
                no = swap;
                cc ^= 1;
            }
            x64_record_emit_three_registers(e, X64OpCmov, sz, d, no, c)
                ->condition = cc;
            return;
        }
        x64_vir_vector_select(context, b, v,
                              {.result = d,
                               .yes = c,
                               .no = x64_vir_register_number(p[2]),
                               .size = sz},
                              a);
        return;
    }
    case vir::Op::Fext:
    case vir::Op::Ftrunc:
        x64_vir_float_wait_break(context, d, a);
        x64_record_emit_three_registers(e, X64OpCvtf2f, sz, d, a,
                                        X64RegisterNone);
        return;
    case vir::Op::U2f:
        if (context->function->insns[i->a].type == vir::Type::I64) {
            /* f64 of an unsigned 64-bit value: hi * 2^32 + lo, both halves exact, one rounding (in the add) */
            int t = context->general_temporary, x = Xmm0 + 14;

            x64_record_emit_three_registers(e, X64OpMov, 8, t, a,
                                            X64RegisterNone);
            x64_record_emit_three_registers(e, X64OpShri, 8, t, t,
                                            X64RegisterNone)
                ->immediate = 32;
            x64_vir_float_from_integer(context, 8, d, t, 8);
            x64_record_emit_move_immediate(e, t, static_cast<int64_t>(1) << 32);
            x64_vir_float_from_integer(context, 8, x, t, 8);
            x64_record_emit_three_registers(e, X64OpFmul, 8, d, d, x);
            x64_record_emit_three_registers(e, X64OpMov, 4, t, a,
                                            X64RegisterNone);
            x64_vir_float_from_integer(context, 8, x, t, 8);
            x64_record_emit_three_registers(e, X64OpFadd, 8, d, d, x);
            return;
        }
        [[fallthrough]];
    case vir::Op::S2f: {
        int from = x64_vir_type_size(context->function->insns[i->a].type);
        if (i->op == vir::Op::U2f) {
            x64_record_emit_three_registers(
                e, X64OpMov, 4, context->general_temporary, a, X64RegisterNone);
            a = context->general_temporary;
            from = 8;
        }
        x64_vir_float_from_integer(context, sz, d, a, from);
        return;
    }
    case vir::Op::F2s:
    case vir::Op::F2u: {
        int to = 0;
        if (i->op == vir::Op::F2u) {
            to = 8;
        } else {
            to = sz;
        }
        x64_record_emit_three_registers(e, X64OpCvtf2i, to, d, a,
                                        X64RegisterNone)
            ->shift = static_cast<uint8_t>(
            x64_vir_type_size(context->function->insns[i->a].type));
        if (i->op == vir::Op::F2u)
            x64_record_emit_three_registers(e, X64OpMov, 4, d, d,
                                            X64RegisterNone);
        return;
    }
    case vir::Op::Fneg:
    case vir::Op::Fabs: {
        if (x64_vir_sign_lower(context, i, d, a))
            return;
        bool wide = vir::type_element(i->type) == vir::Type::F64;
        std::array<char, 240> text;
        int selected_12 = 0;
        if (i->op == vir::Op::Fneg) {
            if (wide) {
                selected_12 = 63;
            } else {
                selected_12 = 31;
            }
        } else {
            selected_12 = 1;
        }
        const char *selected_13 = nullptr;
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
        const char *selected_14 = nullptr;
        if (i->op == vir::Op::Fneg) {
            selected_14 = "pxor";
        } else {
            selected_14 = "pand";
        }
        snprintf(text.data(), sizeof text,
                 "\tpcmpeqd %%xmm14, %%xmm14\n\t%s $%d, %%xmm14\n\t%s %%xmm%d, "
                 "%%xmm14\n\tmovaps %%xmm14, %%xmm%d\n",
                 selected_13, selected_12, selected_14, a - Xmm0, d - Xmm0);
        x64_vir_text_append(context, text.data());
        return;
    }
    case vir::Op::Fma:
        x64_vir_fma_emit(context, *i, d, a, c, x64_vir_register_number(p[2]));
        return;
    case vir::Op::Fsqrt:
        if (vir::type_is_vector(i->type)) {
            std::array<char, 100> text;
            const char *selected_15 = nullptr;
            if (i->type == vir::Type::F32x4) {
                selected_15 = "sqrtps";
            } else {
                selected_15 = "sqrtpd";
            }
            snprintf(text.data(), sizeof text, "\t%s %%xmm%d, %%xmm%d\n",
                     selected_15, a - Xmm0, d - Xmm0);
            x64_vir_text_append(context, text.data());
        } else {
            x64_vir_float_wait_break(context, d, a);
            x64_record_emit_three_registers(e, X64OpFsqrt, sz, d, a,
                                            X64RegisterNone);
        }
        return;
    case vir::Op::
        Vwiden: /* (each byte twice in its lane, the upper one kept) */
    case vir::Op::Vnarrow: {
        std::array<char, 64> text = {};
        const char *format =
            "\tpunpcklbw %%xmm%d, %%xmm%d\n\tpsrlw $8, %%xmm%d\n";

        if (i->op == vir::Op::Vnarrow)
            format = "\tpackuswb %%xmm%d, %%xmm%d\n";
        if (d != a)
            x64_record_emit_three_registers(e, X64OpMov, 16, d, a,
                                            X64RegisterNone);
        snprintf(text.data(), sizeof text, format, d - Xmm0, d - Xmm0,
                 d - Xmm0);
        x64_vir_text_append(context, text.data());
        return;
    }
    case vir::Op::Vf2s: {
        std::array<char, 48> text = {};
        snprintf(text.data(), sizeof text, "\tcvttps2dq %%xmm%d, %%xmm%d\n",
                 a - Xmm0, d - Xmm0);
        x64_vir_text_append(context, text.data());
        return;
    }
    case vir::Op::Vs2f:
        if (i->type == vir::Type::F32x4) {
            std::array<char, 100> text;
            snprintf(text.data(), sizeof text, "\tcvtdq2ps %%xmm%d, %%xmm%d\n",
                     a - Xmm0, d - Xmm0);
            x64_vir_text_append(context, text.data());
        } else {
            std::array<char, 100> text;
            snprintf(text.data(), sizeof text,
                     "\tpshufd $78, %%xmm%d, %%xmm14\n", a - Xmm0);
            x64_vir_text_append(context, text.data());
            x64_record_emit_three_registers(
                e, X64OpMov, 8, context->general_temporary, a, X64RegisterNone);
            x64_vir_float_from_integer(context, 8, d,
                                       context->general_temporary, 8);
            x64_record_emit_three_registers(e, X64OpMov, 8,
                                            context->general_temporary,
                                            Xmm0 + 14, X64RegisterNone);
            x64_vir_float_from_integer(context, 8, Xmm15,
                                       context->general_temporary, 8);
            snprintf(text.data(), sizeof text, "\tunpcklpd %%xmm15, %%xmm%d\n",
                     d - Xmm0);
            x64_vir_text_append(context, text.data());
        }
        return;
    /* the accumulator is the destination; vpdpbusd is as wide as its vectors, and
     * the others of 256 bits are computed on zmm, whose upper lanes nothing reads */
    case vir::Op::X86Dot: {
        std::array<char, 160> text;
        int third = x64_vir_register_number(p[2]);
        int into = d;
        bool memory = context->vector_load && i->c == context->vector_load;
        const char *copy = "vmovdqa64";
        char letter = 'z';
        const bool narrow = !i->flags && vir::type_size(i->type) == 32;
        if (narrow) {
            copy = "vmovdqa";
            letter = 'y';
        }
        if (i->flags &
            (vir::VirInsnFlagDotMaskBlendPs | vir::VirInsnFlagDotMaskBlendD)) {
            /* the mask's 16 bits to k1, then b where they are set, else a */
            const DotLanes lanes = dot_lanes(i->flags);
            std::array<char, 12> blend = {"vblendmps"};

            if (i->flags & vir::VirInsnFlagDotMaskBlendD)
                snprintf(blend.data(), sizeof blend, "vpblendm%c",
                         lanes.letter);
            snprintf(text.data(), sizeof text,
                     "\tkmov%c\t%%%s, %%k1\n\t%s\t%%zmm%d, %%zmm%d, "
                     "%%zmm%d{%%k1}\n",
                     lanes.mask_letter, lanes.names[third], blend.data(),
                     x64_vector_index(c), x64_vector_index(a),
                     x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            return;
        }
        if (i->flags &
            (vir::VirInsnFlagDotBlend | vir::VirInsnFlagDotBlendPd)) {
            /* the four-operand form writes only its destination */
            const char *blend = "vblendvps";

            if (i->flags & vir::VirInsnFlagDotBlendPd)
                blend = "vblendvpd";
            snprintf(text.data(), sizeof text,
                     "\t%s\t%%ymm%d, %%ymm%d, %%ymm%d, %%ymm%d\n", blend,
                     x64_vector_index(third), x64_vector_index(c),
                     x64_vector_index(a), x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            return;
        }
        if (i->flags & vir::VirInsnFlagDotFma) {
            x64_vir_fused_emit(context, i, d, a, c, third);
            return;
        }
        if (d != a && (d == c || (!memory && d == third)))
            into = Xmm0 + 15;
        if (into != a) {
            snprintf(text.data(), sizeof text, "\t%s\t%%%cmm%d, %%%cmm%d\n",
                     copy, letter, x64_vector_index(a), letter,
                     x64_vector_index(into));
            x64_vir_text_append(context, text.data());
        }
        const DotLanes lanes = dot_lanes(i->flags);
        std::array<char, 12> permute = {};
        std::array<char, 8> table = {};
        const char *accumulate = "vpdpbusd";
        /* (the assembler's own choice of encoding is AVX-512's) */
        if (narrow && context->avx_vnni)
            accumulate = "{vex} vpdpbusd";
        char reg = letter;
        if (i->flags & vir::VirInsnFlagDotPermi2pd) {
            accumulate = "vpermi2pd";
        } else if (i->flags & vir::VirInsnFlagDotPermi2d) {
            snprintf(permute.data(), sizeof permute, "vpermi2%c", lanes.letter);
            accumulate = permute.data();
        } else if (i->flags & vir::VirInsnFlagDotTernary) {
            accumulate = "vpternlogd";
            snprintf(table.data(), sizeof table, "$%d, ", i->flags >> 8);
        }
        if (i->flags >= vir::VirInsnFlagDotCompress &&
            !(i->flags & vir::VirInsnFlagDotTernary)) {
            const char *moved = "compress";
            if (i->flags & vir::VirInsnFlagDotExpand)
                moved = "expand";
            snprintf(text.data(), sizeof text,
                     "\tkmov%c\t%%%s, %%k1\n"
                     "\tvp%s%c\t%%zmm%d, %%zmm%d{%%k1}\n",
                     lanes.mask_letter, lanes.names[third], moved, lanes.letter,
                     x64_vector_index(c), x64_vector_index(into));
        } else if (memory)
            snprintf(text.data(), sizeof text,
                     "\t%s\t%s%s, %%%cmm%d, %%%cmm%d\n", accumulate,
                     table.data(), context->vector_address, reg,
                     x64_vector_index(c), reg, x64_vector_index(into));
        else
            snprintf(text.data(), sizeof text,
                     "\t%s\t%s%%%cmm%d, %%%cmm%d, %%%cmm%d\n", accumulate,
                     table.data(), reg, x64_vector_index(third), reg,
                     x64_vector_index(c), reg, x64_vector_index(into));
        context->vector_load = 0;
        x64_vir_text_append(context, text.data());
        if (into != d) {
            snprintf(text.data(), sizeof text, "\t%s\t%%%cmm%d, %%%cmm%d\n",
                     copy, letter, x64_vector_index(into), letter,
                     x64_vector_index(d));
            x64_vir_text_append(context, text.data());
        }
        return;
    }
    case vir::Op::Vbitsel: {
        std::array<char, 300> text;
        const int mask = x64_vector_index(a), set = x64_vector_index(c);
        const int clear = x64_vector_index(x64_vir_register_number(p[2]));
        const int into = x64_vector_index(d);
        if (i->type == vir::Type::I64x8) {
            /* the immediate is the table of the three's bits; the first is the destination's */
            if (into == set && into != mask) {
                snprintf(text.data(), sizeof text,
                         "\tvpternlogd\t$226, %%zmm%d, %%zmm%d, %%zmm%d\n",
                         clear, mask, into);
            } else if (into == clear && into != mask) {
                snprintf(text.data(), sizeof text,
                         "\tvpternlogd\t$184, %%zmm%d, %%zmm%d, %%zmm%d\n", set,
                         mask, into);
            } else {
                if (into != mask) {
                    snprintf(text.data(), sizeof text,
                             "\tvmovdqa64\t%%zmm%d, %%zmm%d\n", mask, into);
                    x64_vir_text_append(context, text.data());
                }
                snprintf(text.data(), sizeof text,
                         "\tvpternlogd\t$202, %%zmm%d, %%zmm%d, %%zmm%d\n",
                         clear, set, into);
            }
            x64_vir_text_append(context, text.data());
            return;
        }
        if (i->type == vir::Type::I64x4) {
            snprintf(text.data(), sizeof text,
                     "\tvandps\t%%ymm%d, %%ymm%d, %%ymm14\n"
                     "\tvandnps\t%%ymm%d, %%ymm%d, %%ymm15\n"
                     "\tvorps\t%%ymm14, %%ymm15, %%ymm%d\n",
                     set, mask, clear, mask, into);
            x64_vir_text_append(context, text.data());
            return;
        }
        if (context->avx) {
            snprintf(text.data(), sizeof text,
                     "\tvpand\t%%xmm%d, %%xmm%d, %%xmm14\n"
                     "\tvpandn\t%%xmm%d, %%xmm%d, %%xmm%d\n"
                     "\tvpor\t%%xmm14, %%xmm%d, %%xmm%d\n",
                     set, mask, clear, mask, into, into, into);
        } else if (vir::type_element(i->type) == vir::Type::F32 ||
                   vir::type_element(i->type) == vir::Type::F64) {
            /* (mask & set) | (~mask & clear), as clang: two operations behind either value where
               the exclusive ors below are three, and none leaves the unit of floats */
            size_t length = 0;
            if (into == mask)
                length =
                    static_cast<size_t>(snprintf(text.data(), sizeof text,
                                                 "\tmovaps\t%%xmm%d, %%xmm14\n"
                                                 "\tandps\t%%xmm%d, %%xmm14\n"
                                                 "\tandnps\t%%xmm%d, %%xmm%d\n",
                                                 set, mask, clear, into));
            else if (into == set)
                length =
                    static_cast<size_t>(snprintf(text.data(), sizeof text,
                                                 "\tmovaps\t%%xmm%d, %%xmm14\n"
                                                 "\tandnps\t%%xmm%d, %%xmm14\n"
                                                 "\tandps\t%%xmm%d, %%xmm%d\n",
                                                 mask, clear, mask, into));
            else
                length = static_cast<size_t>(
                    snprintf(text.data(), sizeof text,
                             "\tmovaps\t%%xmm%d, %%xmm14\n"
                             "\tandnps\t%%xmm%d, %%xmm14\n"
                             "\tmovaps\t%%xmm%d, %%xmm%d\n"
                             "\tandps\t%%xmm%d, %%xmm%d\n",
                             mask, clear, mask, into, set, into));
            snprintf(text.data() + length, sizeof text - length,
                     "\torps\t%%xmm14, %%xmm%d\n", into);
        } else if (into == mask) {
            snprintf(text.data(), sizeof text,
                     "\tmovaps\t%%xmm%d, %%xmm14\n"
                     "\tpand\t%%xmm%d, %%xmm14\n"
                     "\tpandn\t%%xmm%d, %%xmm%d\n"
                     "\tpor\t%%xmm14, %%xmm%d\n",
                     set, mask, clear, into, into);
        } else {
            /* clear ^ ((set ^ clear) & mask), made in the result's register, or beside it
               where that holds clear */
            int made = into, last = clear;
            if (into == clear)
                made = 14, last = 14;
            x64_mov(e, Xmm0 + made, Xmm0 + set);
            snprintf(text.data(), sizeof text,
                     "\tpxor\t%%xmm%d, %%xmm%d\n"
                     "\tpand\t%%xmm%d, %%xmm%d\n"
                     "\tpxor\t%%xmm%d, %%xmm%d\n",
                     clear, made, mask, made, last, into);
        }
        x64_vir_text_append(context, text.data());
        return;
    }
    case vir::Op::Vfcmp: {
        int cc = i->flags & 15;
        bool swap = cc == 4 || cc == 5;
        int pred = 0;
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
        const char *op = nullptr;
        if (i->type == vir::Type::I32x4) {
            op = "cmpps";
        } else {
            op = "cmppd";
        }
        std::array<char, 300> text;
        int left = a, right = c;
        if (swap)
            std::swap(left, right);
        if (cc != 7 && (d != right || left == right)) {
            x64_mov(e, d, left);
            snprintf(text.data(), sizeof text, "\t%s $%d, %%xmm%d, %%xmm%d\n",
                     op, pred, right - Xmm0, d - Xmm0);
            x64_vir_text_append(context, text.data());
            return;
        }
        snprintf(text.data(), sizeof text,
                 "\tmovaps %%xmm%d, %%xmm14\n\t%s $%d, %%xmm%d, %%xmm14\n",
                 left - Xmm0, op, pred, right - Xmm0);
        x64_vir_text_append(context, text.data());
        if (cc == 7) {
            snprintf(text.data(), sizeof text,
                     "\tmovaps %%xmm%d, %%xmm15\n\t%s $7, %%xmm%d, "
                     "%%xmm15\n\tpand %%xmm15, %%xmm14\n",
                     a - Xmm0, op, c - Xmm0);
            x64_vir_text_append(context, text.data());
        }
        x64_mov(e, d, Xmm0 + 14);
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
        if (i->type == vir::Type::I64x2) { /* (SSE4.2, or nothing makes one) */
            equal = "pcmpeqq";
            greater = "pcmpgtq";
            sign_bits = "psllq $63";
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
                     sign_bits, a - Xmm0, c - Xmm0);
            x64_vir_text_append(context, text.data());
            /* xmm14: a', xmm15: c' */
            if (swapped)
                snprintf(text.data(), sizeof text,
                         "\t%s %%xmm14, %%xmm15\n\tmovaps %%xmm15, %%xmm14\n",
                         greater);
            else
                snprintf(text.data(), sizeof text, "\t%s %%xmm15, %%xmm14\n",
                         greater);
            x64_vir_text_append(context, text.data());
            if (inverted)
                x64_vir_text_append(
                    context,
                    "\tpcmpeqd %xmm15, %xmm15\n\tpxor %xmm15, %xmm14\n");
            x64_mov(e, d, Xmm0 + 14);
            return;
        }
        bool swap = cc == 2 || cc == 5, invert = cc == 1 || cc == 3 || cc == 5;
        std::array<char, 260> text;
        const char *selected_16 = nullptr;
        if (cc < 2) {
            selected_16 = equal;
        } else {
            selected_16 = greater;
        }
        snprintf(text.data(), sizeof text,
                 "\tmovaps %%xmm%d, %%xmm14\n\t%s %%xmm%d, %%xmm14\n",
                 (swap ? c : a) - Xmm0, selected_16, (swap ? a : c) - Xmm0);
        x64_vir_text_append(context, text.data());
        if (invert)
            x64_vir_text_append(
                context, "\tpcmpeqd %xmm15, %xmm15\n\tpxor %xmm15, %xmm14\n");
        x64_mov(e, d, Xmm0 + 14);
        return;
    }
    case vir::Op::Vshuffle:
        x64_vir_shuffle_lower(context, i, d, a, c);
        return;
    case vir::Op::Vconst:
        x64_vir_constant_vector_lower(context, b, v, i, d);
        return;
    case vir::Op::Vsplat: {
        std::array<char, 160> s;
        int lane = x64_vir_type_size(vir::type_element(i->type));

        if (x64_vir_is_constant_splat(context->function, i)) {
            if (x64_vir_constant_splat_fold(context, b, v))
                return;
            x64_vir_constant_splat_lower(context, i, d);
            return;
        }
        if (vir::type_size(i->type) > 16) { /* the 64 bits to all lanes */
            char r = 'y';

            if (i->type == vir::Type::I64x8) {
                snprintf(s.data(), sizeof s, "\tvpbroadcastq\t%%%s, %%zmm%d\n",
                         x64_register_names_64[a], x64_vector_index(d));
                x64_vir_text_append(context, s.data());
                return;
            }
            x64_record_emit_three_registers(e, X64OpMov, 8, d, a,
                                            X64RegisterNone);
            snprintf(s.data(), sizeof s, "\tvpbroadcastq\t%%xmm%d, %%%cmm%d\n",
                     d - Xmm0, r, d - Xmm0);
            x64_vir_text_append(context, s.data());
            return;
        }
        if (d != a)
            x64_record_emit_three_registers(e, X64OpMov, lane, d, a,
                                            X64RegisterNone);
        /* (read only by the insert into the upper 64 bits that follows, which keeps the
           low ones: they are there.  Its lanes may be narrower than the splat's: one of 4
           bytes leaves the upper 64 bits to the splat) */
        if (lane == 8 && context->uses[v] == 1 &&
            v + 1 < context->function->insn_count) {
            const vir::Insn &next = context->function->insns[v + 1];

            if (next.op == vir::Op::Vinsert && next.a == v && next.c == 1 &&
                x64_vir_type_size(vir::type_element(next.type)) == 8)
                return;
        }
        if (i->type == vir::Type::I16x8) { /* the low word to all eight */
            snprintf(s.data(), sizeof s, "\tpshuflw\t$0, %%xmm%d, %%xmm%d\n",
                     d - Xmm0, d - Xmm0);
            x64_vir_text_append(context, s.data());
        }
        const char *selected_17 = nullptr;
        if (lane == 4) {
            selected_17 = "pshufd";
        } else {
            selected_17 = "shufpd";
        }
        snprintf(s.data(), sizeof s, "\t%s\t$0, %%xmm%d, %%xmm%d\n",
                 selected_17, d - Xmm0, d - Xmm0);
        x64_vir_text_append(context, s.data());
        return;
    }
    case vir::Op::Vseries: {
        /* Construct the lane numbers with SSE2, without a constant pool. */
        std::array<char, 240> s;
        int64_t selected_18 = 0;
        if (i->type == vir::Type::I32x4) {
            selected_18 = 0x0000000100000000LL;
        } else {
            selected_18 = 0;
        }
        x64_record_emit_move_immediate(e, context->general_temporary,
                                       selected_18);
        x64_record_emit_three_registers(
            e, X64OpMov, 8, d, context->general_temporary, X64RegisterNone);
        int64_t selected_19 = 0;
        if (i->type == vir::Type::I32x4) {
            selected_19 = 0x0000000300000002LL;
        } else {
            selected_19 = 1;
        }
        x64_record_emit_move_immediate(e, context->general_temporary,
                                       selected_19);
        x64_record_emit_three_registers(e, X64OpMov, 8, (Xmm0 + 14),
                                        context->general_temporary,
                                        X64RegisterNone);
        snprintf(s.data(), sizeof s, "\tpunpcklqdq\t%%xmm14, %%xmm%d\n",
                 d - Xmm0);
        x64_vir_text_append(context, s.data());
        return;
    }
    case vir::Op::Umulwide: /* (its projs name rax and rdx) */
        x64_record_emit_three_registers(e, X64OpMulw, 8, X64RegisterNone, c,
                                        X64RegisterNone);
        return;
    case vir::Op::Smulhi:
    case vir::Op::Umulhi: {
        if (vir::type_is_vector(i->type)) {
            vector_operation_emit(context, *i, d, a, c);
            return;
        }
        /* (c may be rdx, or rax: it is read before either is written) */
        auto multiply = X64OpMulw;
        if (i->op == vir::Op::Smulhi)
            multiply = X64OpSmulw;
        x64_record_emit_three_registers(e, multiply, sz, X64RegisterNone, c,
                                        X64RegisterNone);
        return;
    }
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
    case vir::Op::Srem:
    case vir::Op::Urem: {
        bool sign = i->op == vir::Op::Sdiv || i->op == vir::Op::Srem;
        /* (a divisor that ends here may be in edx, which the dividend's upper half takes) */
        if (c == Rdx) {
            x64_record_emit_three_registers(e, X64OpMov, sz, R11, c,
                                            X64RegisterNone);
            c = R11;
        }
        if (sign)
            x64_record_emit_three_registers(e, X64OpCqo, sz, Rdx, Rax,
                                            X64RegisterNone);
        else
            x64_record_emit_three_registers(e, X64OpXor, 4, Rdx, Rdx, Rdx);
        int selected_21 = 0;
        if (sign) {
            selected_21 = X64OpIdiv;
        } else {
            selected_21 = X64OpDiv;
        }
        x64_record_emit_three_registers(e, selected_21, sz, X64RegisterNone, c,
                                        X64RegisterNone);
        return;
    }
    case vir::Op::Vinsert: {
        std::array<char, 320> text;
        int width = x64_vir_type_size(vir::type_element(i->type));
        static std::array<const unsigned, 4> swap32 = {228, 225, 198, 39};
        unsigned perm = 0;
        if (width == 4) {
            perm = swap32[i->c];
        } else {
            perm = 228;
        }

        /* zero into the upper 64-bit lane: movq keeps the lower and clears
		 * it, as the movsd of an 8-byte load did already */
        if (x64::vir_clears_upper_lane(context->function, *i)) {
            const vir::Insn &low = context->function->insns[i->a];
            /* (a splat of them, or the movq that x86-operators made of it; one of 4 bytes has filled
               the upper lane) */
            const bool spread =
                (low.op == vir::Op::Vsplat &&
                 x64_vir_type_size(vir::type_element(low.type)) == 8) ||
                (low.op == vir::Op::X86 &&
                 low.c == x64_x86_operator_code("movq") &&
                 !vir::type_is_vector(context->function->insns[low.a].type));
            if (spread && i->a + 1 == v && context->uses[i->a] == 1 &&
                context->function->insns[low.a].op == vir::Op::Load) {
                x64_mov(e, d, a);
                return;
            }
            snprintf(text.data(), sizeof text, "\tmovq\t%%xmm%d, %%xmm%d\n",
                     a - Xmm0, d - Xmm0);
            x64_vir_text_append(context, text.data());
            return;
        }
        if (width == 8 && i->c) { /* the two low lanes joined */
            int high = c;

            if (high < Xmm0 || (high == d && d != a)) {
                high = Xmm0 + 14;
                x64_record_emit_three_registers(e, X64OpMov, 8, high, c,
                                                X64RegisterNone);
            }
            x64_mov(e, d, a);
            snprintf(text.data(), sizeof text, "\tunpcklpd\t%%xmm%d, %%xmm%d\n",
                     x64_vector_index(high), x64_vector_index(d));
            x64_vir_text_append(context, text.data());
            return;
        }
        /* The scalar from its own register, unless the result shares that. Swap the
		 * destination lane to lane zero, replace just that lane, then swap back. */
        int scalar = c;
        if (c < Xmm0 || c == d) {
            scalar = Xmm0 + 14;
            x64_record_emit_three_registers(e, X64OpMov, width, scalar, c,
                                            X64RegisterNone);
        }
        const char *selected_22 = nullptr;
        if (width == 4) {
            selected_22 = "movss";
        } else {
            selected_22 = "movsd";
        }
        if (width == 4 && i->c == 1) { /* the low half joined, then the high */
            int made = d;
            if (d == a)
                made = Xmm0 + 15;
            x64_mov(e, made, a);
            snprintf(text.data(), sizeof text,
                     "\tunpcklps %%xmm%d, %%xmm%d\n"
                     "\tshufps $228, %%xmm%d, %%xmm%d\n",
                     scalar - Xmm0, made - Xmm0, a - Xmm0, made - Xmm0);
            x64_vir_text_append(context, text.data());
            x64_mov(e, d, made);
            return;
        }
        if (!i->c) { /* the low lane: none to swap down */
            x64_mov(e, d, a);
            snprintf(text.data(), sizeof text, "\t%s %%xmm%d, %%xmm%d\n",
                     selected_22, scalar - Xmm0, d - Xmm0);
            x64_vir_text_append(context, text.data());
            return;
        }
        snprintf(text.data(), sizeof text,
                 "\tpshufd $%u, %%xmm%d, %%xmm%d\n\t%s %%xmm%d, "
                 "%%xmm%d\n\tpshufd $%u, %%xmm%d, %%xmm%d\n",
                 perm, a - Xmm0, d - Xmm0, selected_22, scalar - Xmm0, d - Xmm0,
                 perm, d - Xmm0, d - Xmm0);
        x64_vir_text_append(context, text.data());
        return;
    }
    case vir::Op::Vjoin:
        x64_vir_join_lower(context, i, d, a, c);
        return;
    case vir::Op::Vhalf:
        x64_vir_half_lower(context, i, d, a);
        return;
    case vir::Op::Vextract: {
        std::array<char, 160> text;
        if (!i->b) { /* (the register's low lane is the scalar) */
            if (d == a)
                return;
            x64_record_emit_three_registers(
                e, X64OpMov, x64_vir_type_size(i->type), d, a, X64RegisterNone);
            return;
        }
        if (d >= Xmm0) { /* the lane to the low one of the result */
            unsigned order = i->b;
            if (x64_vir_type_size(i->type) == 8)
                order = 0xee;
            snprintf(text.data(), sizeof text,
                     "\tpshufd $%u, %%xmm%d, %%xmm%d\n", order, a - Xmm0,
                     d - Xmm0);
            x64_vir_text_append(context, text.data());
            return;
        }
        unsigned order = i->b; /* (the lane to the low one of a scratch) */
        if (x64_vir_type_size(i->type) == 8)
            order = 0xee;
        snprintf(text.data(), sizeof text, "\tpshufd $%u, %%xmm%d, %%xmm14\n",
                 order, a - Xmm0);
        x64_vir_text_append(context, text.data());
        x64_record_emit_three_registers(e, X64OpMov, x64_vir_type_size(i->type),
                                        d, Xmm0 + 14, X64RegisterNone);
        return;
    }
    case vir::Op::Vrev: {
        std::array<char, 160> s;
        snprintf(s.data(), sizeof s, "\tpshufd\t$%d, %%xmm%d, %%xmm%d\n",
                 x64_vir_type_size(vir::type_element(i->type)) == 4 ? 27 : 78,
                 a - Xmm0, d - Xmm0);
        x64_vir_text_append(context, s.data());
        return;
    }
    case vir::Op::Vreduce: {
        std::array<char, 320> s;
        bool narrow = i->type == vir::Type::I32;
        const char *selected_23 = nullptr;
        if (narrow) {
            selected_23 = "paddd";
        } else {
            selected_23 = "paddq";
        }
        snprintf(s.data(), sizeof s,
                 "\tpshufd\t$78, %%xmm%d, %%xmm14\n\t%s\t%%xmm%d, %%xmm14\n",
                 a - Xmm0, selected_23, a - Xmm0);
        x64_vir_text_append(context, s.data());
        if (narrow) {
            x64_vir_text_append(
                context,
                "\tpshufd\t$177, %xmm14, %xmm15\n\tpaddd\t%xmm15, %xmm14\n");
        }
        x64_record_emit_three_registers(e, X64OpMov, sz, d, (Xmm0 + 14),
                                        X64RegisterNone);
        return;
    }
    case vir::Op::Axadd:
    case vir::Op::Axchg: {
        int w = 1 << vir::insn_width_log2(i->flags);

        x64_record_emit_three_registers(
            e, X64OpMov, sz, context->general_temporary, c, X64RegisterNone);
        int selected_24 = 0;
        if (i->op == vir::Op::Axadd) {
            selected_24 = X64OpXadd;
        } else {
            selected_24 = X64OpXchg;
        }
        x64_record_emit_three_registers(
            e, selected_24, w, context->general_temporary, a, X64RegisterNone);
        if (w <
            sz) /* a narrower access: the old value extended as a load's (flag S) */
            x64_record_emit_three_registers(
                e, X64OpExt, w, d, context->general_temporary, X64RegisterNone)
                ->condition = (i->flags & vir::VirInsnFlagMs) != 0;
        else
            x64_record_emit_three_registers(e, X64OpMov, sz, d,
                                            context->general_temporary,
                                            X64RegisterNone);
        return;
    }
    case vir::Op::Acas: {
        int w = 1 << vir::insn_width_log2(i->flags);

        x64_record_emit_three_registers(e, X64OpCmpxchg, w, X64RegisterNone, a,
                                        x64_vir_register_number(p[2]));
        if (w < sz) /* the old value in rax, extended as a load's (flag S) */
            x64_record_emit_three_registers(e, X64OpExt, w, Rax, Rax,
                                            X64RegisterNone)
                ->condition = (i->flags & vir::VirInsnFlagMs) != 0;
        return;
    }
    case vir::Op::Afence:
        /* (64 bytes into the red zone, as clang: nothing waits for a store to the stack's top) */
        if (!e->unit->options->x86_tuning.fence_by_lock)
            x64_record_emit(e, X64OpMfence);
        else if (e->unit->options->no_red_zone || context->ms)
            x64_vir_text_append(context, "\tlock orl\t$0, (%rsp)\n");
        else
            x64_vir_text_append(context, "\tlock orl\t$0, -64(%rsp)\n");
        return;
    case vir::Op::Astore:
        /* (a sequentially consistent one: x64_vir_atomics_plain) */
        x64_record_emit_three_registers(
            e, X64OpMov,
            sz = x64_vir_type_size(context->function->insns[i->b].type),
            context->general_temporary, c, X64RegisterNone);
        x64_record_emit_three_registers(
            e, X64OpXchg, 1 << vir::insn_width_log2(i->flags),
            context->general_temporary, a, X64RegisterNone);
        return;
    case vir::Op::Popcnt:
        x64_record_emit_three_registers(e, X64OpPopcnt, sz, d, a,
                                        X64RegisterNone);
        return;
    case vir::Op::Bswap:
        if (x64::vir_half_is_swapped(context, b, v)) {
            x64_mov(e, d, a); /* (rorw is the shift's) */
            return;
        }
        x64_record_emit_three_registers(e, X64OpBswap, sz, d, a,
                                        X64RegisterNone);
        return;
    case vir::Op::Ctz:
        if (context->bmi) {
            x64_vir_scan_wait_break(context, d, a);
            x64_record_emit_three_registers(e, X64OpTzcnt, sz, d, a,
                                            X64RegisterNone);
            return;
        }
        x64_vir_bit_scan(context, *i, X64OpBsf, sz * 8, d, a);
        return;
    case vir::Op::Clz:
        if (context->lzcnt) {
            x64_record_emit_three_registers(e, X64OpLzcnt, sz, d, a,
                                            X64RegisterNone);
            return;
        }
        /* (the bit's distance from the top: 2n-1 ^ n-1 is n) */
        x64_vir_bit_scan(context, *i, X64OpBsr, sz * 16 - 1, d, a);
        x64_record_emit_three_registers(e, X64OpXori, 4, d, d, X64RegisterNone)
            ->immediate = sz * 8 - 1;
        return;
    case vir::Op::Longjmp: { /* (the buffer as x64_longjmp reads it) */
        CodegenLvalue b0 = {.kind = CodegenLvalueRegister,
                            .register_number = static_cast<uint8_t>(a)},
                      b1 = b0, b2 = b0;
        b1.offset = 8, b2.offset = 16;
        x64_record_emit_memory(e, X64OpLd, 8, context->general_temporary, &b1,
                               false);
        x64_record_emit_memory(e, X64OpLd, 8, Rsp, &b2, false);
        x64_record_emit_memory(e, X64OpLd, 8, Rbp, &b0, false);
        x64_record_emit_three_registers(e, X64OpJmpr, 8, X64RegisterNone,
                                        context->general_temporary,
                                        X64RegisterNone);
        return;
    }
    case vir::Op::Ibr:
        x64_record_emit_three_registers(e, X64OpJmpr, 8, X64RegisterNone, a,
                                        X64RegisterNone);
        if (context->dup) /* (the names are the block's own, not a copy's) */
            return;
        /* What &&label and static initializers name is where each edge leads (virbuild_labels_place): the edges
           with moves need their blocks. */
        for (uint32_t k = 0; k < context->function->extra[i->c]; k++)
            x64_vir_edge_target(context, b, k,
                                context->function->extra[i->c + 1 + k]);
        return;
    case vir::Op::Switch:
        x64_vir_switch_lower(context, b, i, a);
        return;
    case vir::Op::Br:
        x64_vir_edge_emit(context, b, 0);
        x64_vir_goto_emit(context, b, i->a);
        return;
    case vir::Op::Brif: {
        const uint32_t next = x64_vir_block_next(context);
        const std::array<uint32_t, 2> asked = {
            x64_vir_edge_label(context, b, 0),
            x64_vir_edge_label(context, b, 1)};
        uint32_t yes = x64_vir_edge_target(context, b, 0, i->b),
                 no = x64_vir_edge_target(context, b, 1, i->c), nt = i->c;
        uint8_t cc = 0;
        /* an equal or unequal float compare in front of this branch, its
           flags still live: jumps on the flags, not a boolean tested */
        if (context->fsetcc_value == i->a && context->fsetcc_block == b &&
            v == i->a + 1 && context->uses[i->a] == 1 &&
            context->allocation->slot[i->a] == vir::BLOCK_NONE &&
            context->test_value != v) {
            bool intact = true;

            for (uint32_t k = context->fsetcc_record + 1;
                 k < e->x64_context->record_count; k++)
                if (x64_record_effects(e, &e->x64_context->records[k]).flags &
                    (RecordEffectWritesFlags | RecordEffectBarrier |
                     RecordEffectCall)) {
                    intact = false;
                    break;
                }
            if (intact) {
                bool unequal =
                    e->x64_context->records[context->fsetcc_record].condition ==
                    1;
                uint32_t go = yes;
                uint32_t other_target = i->c;

                memmove(&e->x64_context->records[context->fsetcc_record],
                        &e->x64_context->records[context->fsetcc_record + 1],
                        (e->x64_context->record_count - context->fsetcc_record -
                         1) *
                            sizeof(Record));
                e->x64_context->record_count--;
                virbuild_value_unwritten(&context->drv, i->a);
                context->fsetcc_value = 0;
                context->test_value = 0;
                /* une: not equal or unordered goes to yes; oeq: those go to no */
                if (!unequal) {
                    go = no;
                    other_target = i->b;
                }
                Record *r1 = x64_record_emit(e, X64OpJcc);

                r1->condition = X64ConditionNe;
                r1->label = go;
                Record *r2 = x64_record_emit(e, X64OpJcc);

                r2->condition = X64ConditionP;
                r2->label = go;
                const uint32_t way = other_target == i->c ? 1 : 0;
                x64_vir_edge_go(context, b, way, other_target, asked[way]);
                return;
            }
        }
        if (context->test_value == v) {
            cc = X64ConditionNe;
        } else {
            cc = x64_vir_condition_lower(context, b, v, i->a, a);
        }
        context->test_value = 0;
        /* Let the next placed block fall through, including the true edge.
		 * A deferred edge-copy stub is a different label and cannot fall through. */
        if (next != vir::BLOCK_NONE && yes == context->label[next]) {
            uint32_t swap = yes;
            yes = no;
            no = swap;
            cc ^= 1;
            nt = i->b;
        } else if ((next == vir::BLOCK_NONE || no != context->label[next]) &&
                   nt == i->c &&
                   context->position[context->chase[i->c]] <=
                       context->position[b] &&
                   context->position[context->chase[i->b]] >
                       context->position[b]) {
            /* neither falls through and the false edge goes back: the
			 * conditional jump takes it, one branch per iteration */
            uint32_t swap = yes;
            yes = no;
            no = swap;
            cc ^= 1;
            nt = i->b;
        }
        /* a way with moves of its own is written here, not jumped to: on the way to the next block, where
           neither way goes there, and back to a loop's top, for which what follows the loop gets the jump */
        const uint32_t jumps_to = nt == i->c ? i->b : i->c;
        if (yes != x64_vir_block_label(context, context->chase[jumps_to])) {
            const uint32_t at = context->position[b];
            const bool no_is_plain =
                no == x64_vir_block_label(context, context->chase[nt]);
            const bool no_is_next =
                next != vir::BLOCK_NONE && no == context->label[next];
            if (context->chase[jumps_to] == next ||
                (no_is_plain && !no_is_next) ||
                (no_is_plain &&
                 context->position[context->chase[jumps_to]] <= at)) {
                std::swap(yes, no);
                cc ^= 1;
                nt = jumps_to;
            }
        }
        Record *r = x64_record_emit(e, X64OpJcc);
        r->condition = cc;
        r->label = yes;
        const uint32_t way = nt == i->c ? 1 : 0;
        x64_vir_edge_go(context, b, way, nt, asked[way]);
        return;
    }
    case vir::Op::Ret:
        x64_vir_x87_result_move(context, context->function->signature, true);
        if (context->uses_ymm &&
            !x64_vir_passes_wide(context->function,
                                 context->function->signature, true))
            x64_vir_text_append(context, "\tvzeroupper\n");
        if (context->is_before_save_point)
            x64_record_emit(e, X64OpReturn)->condition = 1;
        else
            x64_jump(e, context->ret);
        return;
    case vir::Op::Trap:
        x64_record_emit(e, X64OpUd2);
        return;
    default:
        VBUG("unhandled opcode in x64 lowering");
    }
}
} // namespace codegen

} // extern "C++"
