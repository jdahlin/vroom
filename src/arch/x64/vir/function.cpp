/* Allocated VIR to x86-64 records.  Scalar/SSE2 operations and one-piece SysV calls.
 * Unusual ABI groups and unsupported vector operations fall back per function.
 * r11/xmm15 break edge cycles; xmm14 is a second FP scratch. R10 can be
 * allocated when the remaining GP scratch suffices for this function's edges.
 * Keep vector instructions in opaque records until the record vocabulary has SIMD ops.
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module codegen;

import :internal;
import :x64_lowering;

extern "C++" {

namespace codegen
{

static bool x64_vir_is_before_save_point(const X64VirContext *context,
                                         uint32_t b)
{
    return context->save_point != vir::BLOCK_NONE &&
           !vir::block_dominates(context->function, context->save_point, b);
}

/* The callbacks of the shared driver (codegen/vir/builder.cppm) */

static void vx_target_block_begin(void *ctx, uint32_t b)
{
    auto *l = static_cast<X64VirContext *>(ctx);

    l->map_block = b;
    l->skip = 0;
    l->high_byte_value = 0;
    l->bit_idiom = BitIdiom::None;
    l->compare_condition = UINT32_MAX;
    l->fsetcc_value = 0;
    l->memory_value = l->memory_skip = l->scaled_value = l->scaled_skip =
        l->test_value = l->compare_memory_value = l->vector_load =
            l->vector_skip = l->rmw_value = l->rmw_skip = l->rmw_skip_store =
                l->rmw_compare = 0;
    l->carry_value = l->carry_bit = 0;
    l->select_run.condition = 0;
    if (l->function->blocks[b].flags & vir::VirBlockFlagLpad)
        x64_vir_landing_pad_enter(l, b);
}

static void vx_target_block_enter(void *ctx, uint32_t b)
{
    auto *l = static_cast<X64VirContext *>(ctx);

    l->block_current = b;
    l->may_fall_through = true;
    if (b == l->save_point)
        x64_record_emit(l->context, X64OpPrologue);
}

static void vx_target_instruction(void *ctx, uint32_t b, uint32_t i,
                                  const uint8_t *opr, uint32_t nopr,
                                  uint8_t res)
{
    auto *l = static_cast<X64VirContext *>(ctx);
    vx_mark(l, true, 9, b, i, i, res, vir::VirRegisterNone, vir::BLOCK_NONE);
    x64_vir_insn_lower(l, b, i, opr, nopr, res);
    vx_mark(l, false, 9, 0, 0, 0, 0, 0, 0);
    l->map_block = b;
    l->map_value = i;
}

static void vx_target_result_spill(void *ctx, uint8_t res, uint32_t slot)
{
    auto *l = static_cast<X64VirContext *>(ctx);
    vx_mark(l, true, 8, l->map_block, l->map_value, l->map_value,
            vir::VirRegisterNone, res, vir::BLOCK_NONE);
    x64_vir_slot_access(l, false, res, slot);
    vx_probe(l, 8);
    vx_mark(l, false, 8, 0, 0, 0, 0, 0, 0);
}

static void vx_target_edit(void *ctx, const vir::Edit *x)
{
    vx_edit(static_cast<X64VirContext *>(ctx), x);
}

static void vx_target_edge_moves(void *ctx, uint32_t g)
{
    vx_edge_moves(static_cast<X64VirContext *>(ctx), g);
}

static void vx_target_label(void *ctx, uint32_t label)
{
    x64_label((static_cast<X64VirContext *>(ctx))->context, label);
}

static void vx_target_named_label(void *ctx, uint32_t reference)
{
    x64_named((static_cast<X64VirContext *>(ctx))->context, reference);
}

static void vx_target_loop_align(void *ctx)
{
    x64_vir_text_append(static_cast<X64VirContext *>(ctx),
                        codegen::x64_loop_alignment);
}

/* The epilogue in front of the seldom reached and the cold blocks, so that the last block that returns falls into it: only
   where something returned before them.  (Windows' unwinder and an interrupt handler's want it at the end.) */
static bool x64_vir_return_place(X64VirContext *l, uint32_t next)
{
    X64LoweringContext *x = l->context->x64_context;
    bool returns = false;

    if (x->winframe || x->interrupt || x64_tail_ref(l->context))
        return true;
    for (uint32_t k = 0; k < x->record_count; k++)
        returns = returns || (x->records[k].opcode == X64OpJmp &&
                              x->records[k].label == l->ret);
    if (!returns)
        return true;
    /* (the last block may end in a branch whose other way is the next one in the order) */
    if (next != vir::BLOCK_NONE && x->record_count &&
        x64_flow_table()[x->records[x->record_count - 1].opcode] !=
            RecordFlowStop)
        x64_jump(l->context, x64_vir_block_label(l, next));
    x64_label(l->context, l->ret);
    l->return_record = x->record_count;
    /* (where the hidden result pointer goes to rax: known when all is lowered) */
    x64_record_emit(l->context, X64OpBarrier);
    x64_record_emit(l->context, X64OpReturn);
    x->returns_in_body = true;
    return true;
}

static bool vx_target_before_cold(void *ctx, uint32_t b)
{
    auto *l = static_cast<X64VirContext *>(ctx);

    return !x64_vir_is_before_save_point(l, b) && x64_vir_return_place(l, b);
}

/* the edge blocks asked for: a label, the edge's moves, a jump.  A block copied
   in place of the jump may end in a branch that asks for the block of any
   edge, an earlier one too: again until each asked for is written, once */
static void vx_edge_blocks(X64VirContext *l)
{
    const vir::AllocOut *o = l->allocation;
    bool *written = l->edge_block_written;
    bool more = true;

    while (more) {
        more = false;
        for (uint32_t g = 0; g < o->edge_count; g++)
            if (l->edge_labels[g] && !written[g]) {
                const vir::AllocEdge *edge = &o->edge[g];

                more = written[g] = true;
                virbuild_lower_edge_block(&l->drv, l->edge_labels[g], g);
                l->may_fall_through = false;
                l->drv.mark_depth++; /* (a copy here marks nothing) */
                x64_vir_goto_emit(l, edge->from, edge->to);
                l->drv.mark_depth--;
            }
    }
    /* (what follows the prologue asks for its own) */
    for (uint32_t g = 0; g < o->edge_count; g++) {
        l->edge_labels[g] = 0;
        written[g] = false;
    }
}

/* the edge blocks of what runs in front of the save point stand in front of the prologue */
static void vx_target_before_label(void *ctx, uint32_t b)
{
    auto *l = static_cast<X64VirContext *>(ctx);

    if (b == l->save_point)
        vx_edge_blocks(l);
    l->is_before_save_point = x64_vir_is_before_save_point(l, b);
}

static void vx_target_order_adjust(void *ctx)
{
    auto *l = static_cast<X64VirContext *>(ctx);

    const X64LoweringContext *x = l->context->x64_context;

    /* (a failed stack guard's call and a jump in place of the return stand at the end, with the frame) */
    l->save_point = virbuild_save_point_order(
        &l->drv, l->save_point,
        !x->winframe && !x->interrupt && !x64_tail_ref(l->context) &&
            !l->context->walk_state->stack_pointer_needed);
}

/* the end of the code that has the frame: the edge blocks, and the copies of the returns that run without */
static void vx_frame_blocks_end(X64VirContext *l)
{
    vx_edge_blocks(l);
    if (l->save_point == vir::BLOCK_NONE)
        return;
    /* (asking for a label is no jump: the way may have become a return) */
    const X64LoweringContext *x = l->context->x64_context;
    common::Owned<common::vector<uint8_t>> used;
    uint32_t noted = 0;
    for (uint32_t b = 0; b < l->function->block_count; b++) {
        if (!l->copy_labels[b])
            continue;
        for (; noted < x->record_count; noted++) {
            const Record &r = x->records[noted];
            /* (a record of no jump has other things in the field) */
            if (!r.label || r.label > l->context->walk_state->label_count ||
                r.opcode == X64OpLabel)
                continue;
            if (r.label >= used.size())
                used.resize(size_t{r.label} + 1);
            used[r.label] = 1;
        }
        if (l->copy_labels[b] < used.size() && used[l->copy_labels[b]]) {
            x64_label(l->context, l->copy_labels[b]);
            l->block_current = b;
            l->drv.mark_depth++;
            virbuild_lower_block(&l->drv, b);
            l->drv.mark_depth--;
        }
    }
}

static void vx_target_after_blocks(void *ctx)
{
    auto *l = static_cast<X64VirContext *>(ctx);

    if (l->context->x64_context->frame_ends)
        vx_edge_blocks(l);
    else
        vx_frame_blocks_end(l);
}

/* what has the frame ends here, its return with it: at the end of the usual code where nothing cold followed that */
static void vx_target_before_frameless(void *ctx)
{
    auto *l = static_cast<X64VirContext *>(ctx);
    X64LoweringContext *x = l->context->x64_context;

    if (!x->returns_in_body)
        x64_vir_return_place(l, vir::BLOCK_NONE);
    vx_frame_blocks_end(l);
    if (!x->returns_in_body)
        x64_vir_return_place(l, vir::BLOCK_NONE);
    x64_record_emit(l->context, X64OpFrameless);
    x->frame_ends = true;
}

static const VirbuildLoweringTarget vx_lowering_target = {
    .block_begin = vx_target_block_begin,
    .block_enter = vx_target_block_enter,
    .instruction = vx_target_instruction,
    .result_spill = vx_target_result_spill,
    .edit = vx_target_edit,
    .edge_moves = vx_target_edge_moves,
    .label = vx_target_label,
    .named_label = vx_target_named_label,
    .loop_align = vx_target_loop_align,
    .order_adjust = vx_target_order_adjust,
    .before_cold = vx_target_before_cold,
    .before_frameless = vx_target_before_frameless,
    .before_label = vx_target_before_label,
    .after_blocks = vx_target_after_blocks,
    /* unresolved differences from arm64 (Q-VIRB-02) */
    .params_in_loop = true,
    .edits_at_block_end = true,
    .skip_multi_operands = false,
};

static void vx_entry(void *ctx, uint32_t b, uint32_t pred, uint32_t v,
                     uint8_t reg, bool stored, const char *decision)
{
    common::buffer_format_append(
        static_cast<common::Buffer *>(ctx),
        "vl-entry b=%u pred=%u v=%u reg=%u stored=%u decision=%s\n", b, pred, v,
        reg, stored, decision);
}

/* Whether every instruction that reads or writes a 512-bit value is one whose
 * x86-64 emission names zmm16-zmm31: loads, stores, splats, choices by bits,
 * gathers and the x86 operations on zmm, a narrower half of one included; and
 * what has its registers from the convention, where the allocator moves it. */
static bool x64_vir_high_vectors_fit(vir::Function *f)
{
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::Insn in = f->insns[v];
        bool result = vir::type_size(in.type) == 64, operand = false;
        uint32_t *p = nullptr;

        if (in.op == vir::Op::Br || in.op == vir::Op::Bparam)
            continue; /* the allocator's copies, at the value's width */
        vir::OperandIterator it = vir::operand_iterator(f, &in, false);
        while ((p = vir::operand_iterator_next(&it)))
            operand |= vir::type_size(f->insns[*p].type) == 64;
        if (!result && !operand)
            continue;
        switch (in.op) {
        case vir::Op::Load:
        case vir::Op::Store:
        case vir::Op::X86Dot:
        case vir::Op::Vsplat:
        case vir::Op::Vconst:
        case vir::Op::Vjoin:
        case vir::Op::Vhalf:
        case vir::Op::Vbitsel:
        case vir::Op::X86Gather:
        case vir::Op::X86GatherMask:
        case vir::Op::X86MaskLoad:
        case vir::Op::X86MaskStore:
        case vir::Op::X86:
        case vir::Op::Param:
        case vir::Op::Call:
        case vir::Op::Ret:
            break;
        default:
            return false;
        }
    }
    return true;
}

/* whether the function's last calls may be jumps, and what virbuild_call_is_sibling asks of its result */
static void x64_vir_tail_calls_note(X64VirContext *context, uint32_t sym)
{
    CodegenContext *e = context->context;
    const vir::Function *f = context->function;
    const cc::Ctype *ft =
        ast_type(e->compile_context,
                 SymbolInfo::of(e->compile_context, sym, false).type);
    auto *frame_address = static_cast<uint8_t *>(
        calloc(static_cast<size_t>(f->insn_count) + 1, 1));

    if (!frame_address)
        codegen_fatal_report(e, e->current_location, "out of memory");
    /* a parameter in memory is an address in the incoming arguments */
    for (uint32_t i = f->constant_count; i < f->insn_count; i++)
        if (f->insns[i].op == vir::Op::Param &&
            x64_vir_parameter(context, &f->insns[i]).object_size)
            frame_address[i] = 1;
    context->ret32 =
        ast_type_kind(e->compile_context, ft->base) != cc::AstTypeKind::Void &&
        codegen_type_is_integer(e->compile_context, ft->base) &&
        codegen_type_size(e->compile_context, ft->base) <= 4;
    /* (a result in memory: the return still loads its address) */
    context->tail =
        !context->ms &&
        vir::group_kind(f->extra[f->signature + 1]) != vir::VirGroupSret &&
        em_tail_caller_ok(e, sym) &&
        !virbuild_tail_call_reason(e, f, frame_address);
    free(frame_address);
}

/* jumps[i]: call i will be a jump, which needs no frame (the lowering's own test, before the registers are
   known).  Whether there is any */
static bool x64_vir_jumps_find(const X64VirContext *context,
                               common::vector<uint8_t> &jumps)
{
    const vir::Function *f = context->function;
    bool any = false;

    jumps.assign(size_t{f->insn_count} + 1, 0);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
            const vir::Insn &in = f->insns[i];

            if (in.op != vir::Op::Call || vir::signature_is_ms(f->extra[in.b]))
                continue;
            const vir::Insn &callee = f->insns[in.a];
            const bool jump =
                (in.flags & vir::VirInsnFlagCallMusttail) ||
                (!vir::signature_is_variadic(f->extra[in.b]) &&
                 !(callee.op == vir::Op::Symaddr &&
                   reference_kind(callee.a) == CodegenReferenceTlsGd) &&
                 virbuild_call_is_sibling(context->context, f, context->ret32,
                                          context->tail, b, i));
            if (!jump || x64::vir_call_has_stack_arguments(f, in))
                continue;
            jumps[i] = 1;
            any = true;
        }
    }
    return any;
}

/* saves[i]: call i is in a cold block and saves the registers that live across it itself, where the way
   past it would otherwise make a frame for them: CPython's _PyObject_Malloc, which calls only where a
   pool is full, pushed and popped three registers each time.  Not one with arguments on the stack, or
   more results than one register.  Whether there is any */
static bool x64_vir_cold_calls_find(const vir::Function *f,
                                    const uint8_t *jumps,
                                    common::vector<uint8_t> &saves)
{
    bool any = false;

    saves.assign(size_t{f->insn_count} + 1, 0);
    for (const vir::Block &k : common::vspan(f->blocks, f->block_count)) {
        if (!(k.flags & vir::VirBlockFlagCold))
            continue;
        for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
            const vir::Insn &in = f->insns[i];

            if (in.op != vir::Op::Call || in.type == vir::Type::Multi ||
                (jumps && jumps[i]) ||
                (in.flags & vir::VirInsnFlagCallMusttail) ||
                vir::signature_is_ms(f->extra[in.b]) ||
                vir::signature_preserves_none(f->extra[in.b]) ||
                f->extra[in.c] + 1 > vir::REGISTER_CONSTRAINT_MAX ||
                x64::vir_call_has_stack_arguments(f, in))
                continue;
            const vir::Insn &callee = f->insns[in.a];
            if (callee.op == vir::Op::Symaddr &&
                reference_kind(callee.a) == CodegenReferenceTlsGd)
                continue;
            saves[i] = 1;
            any = true;
        }
    }
    return any;
}

/* register byte r holds v: false when r is zmm16-zmm31 and v is not 512 bits */
static bool x64_vir_high_vector_fits(const vir::Function *f, uint32_t r,
                                     uint32_t v)
{
    if (r >= 128 || !vir::register_class_of(r) || vir::register_number(r) < 16)
        return true;
    return vir::type_size(f->insns[v].type) == 64;
}

/* The guard behind the allocator's rule (vir_target_registers.wide): every
 * place the allocation names a register.  A site the allocator misses then
 * costs the function VIR, not its correctness. */
static bool x64_vir_high_vectors_check(vir::Function *f, const vir::AllocOut *o)
{
    bool ok = true;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t at = o->block_offsets[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            vir::Insn in = f->insns[i];

            if (i < k->first + k->parameter_count) {
                ok &=
                    x64_vir_high_vector_fits(f, o->operand_registers[at++], i);
                continue;
            }
            uint32_t *p = nullptr;

            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while ((p = vir::operand_iterator_next(&it)))
                if (f->insns[*p].type != vir::Type::Multi)
                    ok &= x64_vir_high_vector_fits(
                        f, o->operand_registers[at++], *p);
            if (in.type != vir::Type::Void && in.type != vir::Type::Multi)
                ok &=
                    x64_vir_high_vector_fits(f, o->operand_registers[at++], i);
        }
    }
    for (const auto &edit : common::vspan(o->edit, o->edit_count)) {
        const vir::Edit *x = &edit;

        if (x->kind == vir::VirEditSwap)
            continue;
        if (x->kind == vir::VirEditStore || x->kind == vir::VirEditMove)
            ok &= x64_vir_high_vector_fits(f, x->src, x->value);
        if (x->kind != vir::VirEditStore)
            ok &= x64_vir_high_vector_fits(f, x->dst, x->value);
    }
    for (const auto &move : common::vspan(o->move, o->move_count)) {
        const vir::EdgeMove *m = &move;

        if (!(m->dst & vir::LOCATION_SLOT))
            ok &= x64_vir_high_vector_fits(f, m->dst, m->value);
        if (m->kind != vir::VirEditRematerialize &&
            !(m->src & vir::LOCATION_SLOT))
            ok &= x64_vir_high_vector_fits(f, m->src, m->value);
    }
    return ok;
}

namespace
{
/* -g (PLAN-debuginfo D5d): a mark at the next record */
void x64_vir_debug_mark(CodegenContext *e, uint32_t id)
{
    codegen::debug_mark_add(e, e->x64_context->record_count, id);
}
} // namespace

namespace
{
/* a register byte's DWARF number (System V's numbering: rax rdx rcx rbx rsi rdi rbp rsp,
   r8-r15, xmm0-xmm15 17-32); xmm16-xmm31: none yet */
int x64_vir_dwarf_register(uint8_t r)
{
    static constexpr std::array<int, 16> general = {
        0, 2, 1, 3, 7, 6, 4, 5, 8, 9, 10, 11, 12, 13, 14, 15};
    int n = x64_vir_register_number(r);

    if (n < 16)
        return general[static_cast<size_t>(n)];
    if (n >= Xmm0 && n <= Xmm15)
        return 17 + n - Xmm0;
    return -1;
}
/* no inline asm, whose operands may name a callee-saved register */
bool x64_vir_function_has_no_asm(const vir::Function *f)
{
    for (const auto &insn : common::vspan(f->insns, f->insn_count))
        if (insn.op == vir::Op::Asm || insn.op == vir::Op::Asmgoto)
            return false;
    return true;
}

/* rax: the address of the result in memory, which came in register `pointer`.  Record `store`, at
   the entry, keeps it in the frame when an instruction behind it writes the register (a call, an
   allocated value); without one the register still has it, and nothing is kept. */
void result_pointer_return(CodegenContext *e, uint32_t store, int pointer)
{
    const RecordRegisterMask mask = RecordRegisterMask{1} << pointer;
    bool is_kept = true;

    for (uint32_t k = store + 1; k < e->x64_context->record_count && is_kept;
         k++)
        is_kept = !(x64_record_effects(e, &e->x64_context->records[k]).defines &
                    mask);
    if (is_kept) {
        e->x64_context->records[store] = Record{.opcode = X64OpBarrier};
        x64_record_emit_three_registers(e, X64OpMov, 8, Rax, pointer,
                                        X64RegisterNone);
        return;
    }
    const CodegenLvalue at = {.kind = CodegenLvalueFrame,
                              .offset = virbuild_walk_slot_temporary(e, 8, 8)};
    e->x64_context->records[store].offset = static_cast<int32_t>(at.offset);
    x64_record_emit_memory(e, X64OpLd, 8, Rax, &at, false);
}
} // namespace

/* a frame's address is only compared, or a number is made of it that is: nobody can follow it to the
   caller's frame, so rbp need not point there and is a register like the others.  (Clang and GCC keep
   the frame pointer; CPython compares the address with the stack's limit in its interpreter loop) */
static bool frame_may_be_walked(vir::Function *f)
{
    common::Owned<common::vector<uint8_t>> derived;
    /* a parameter of a block in front of the jump to it is derived too, which takes another round */
    constexpr uint32_t ROUNDS_MAX = 8;
    bool again = true;

    derived.resize(f->insn_count);
    for (uint32_t round = 0; again; round++) {
        if (round == ROUNDS_MAX)
            return true;
        again = false;
        for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
            vir::Insn &in = f->insns[v];
            bool reads = false;

            if (in.op == vir::Op::Frameaddr) {
                if (in.a)
                    return true;
                derived[v] = 1;
                continue;
            }
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while (const uint32_t *o = vir::operand_iterator_next(&it))
                reads = reads || derived[*o];
            if (!reads)
                continue;
            switch (in.op) {
            case vir::Op::Icmp:
            case vir::Op::Trunc: /* (32 bits lead nowhere) */
            case vir::Op::Ext:
                break;
            case vir::Op::P2i:
            case vir::Op::Add:
            case vir::Op::Sub:
            case vir::Op::Ptradd:
            case vir::Op::And:
            case vir::Op::Lshr:
            case vir::Op::Ashr:
                derived[v] = 1;
                break;
            case vir::Op::Br: {
                const vir::Block &to = f->blocks[in.a];
                for (uint32_t i = 0; i < to.parameter_count; i++) {
                    if (!derived[f->extra[in.c + i]] || derived[to.first + i])
                        continue;
                    derived[to.first + i] = 1;
                    again = again || to.first < v;
                }
                break;
            }
            default:
                return true;
            }
        }
    }
    return false;
}

bool x64_vir_function_lower(CodegenContext *e, uint32_t sym, const char **why)
{
    VirbuildContext *context = e->vir_builder;
    vir::Function *f = &context->f;
    if (e->unit->options->opt) {
        x64::x64_vir_atomics_plain(f);
        x64::x64_vir_copies_bypass(f);
    }
    /* Windows (PLAN-win64.md): the Microsoft convention, rsi, rdi and xmm6-xmm15 callee-saved
	   too, and always a frame pointer (print.c's Windows frame; the unwinder reads rbp) */
    /* (the function's own convention: ms_abi on x86_64-linux-gnu too, as clang) */
    bool ms = vir::signature_is_ms(f->extra[f->signature]);
    /* an exception function keeps rbp: an invoke with stack arguments lowers rsp around its call, and
       the unwinder enters the pad with rsp as at the call ([except.handle]/9: the stack is as at the
       try), which the pad's frame-relative code and epilogue (add rsp) would not undo */
    /* -fstack-protector* (vir::needs_canary).  The printer stores and checks the canary
       relative to rbp, so the frame keeps its pointer. */
    const bool guarded = e->walk_state->stack_pointer_needed;
    const bool naked = codegen_function_is_naked(e->compile_context, sym);
    /* the stack pointer moved (alloca, stackrestore), rbp read (frameaddr, retaddr) or
       restored (setjmp's resume): the frame is rbp's */
    bool moves_stack = false, builtin_setjmp = false, reads_frame = false;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++)
        switch (f->insns[i].op) {
        case vir::Op::Setjmp:
            builtin_setjmp = true;
            moves_stack = true;
            break;
        case vir::Op::Alloca:
        case vir::Op::Stacksave:
        case vir::Op::Stackrestore:
        case vir::Op::Retaddr:
            moves_stack = true;
            break;
        case vir::Op::Frameaddr:
            reads_frame = true;
            break;
        default:
            break;
        }
    if (reads_frame && frame_may_be_walked(f))
        moves_stack = true;
    /* (a variadic function's va_start: the incoming stack arguments from rbp) */
    bool variadic = !naked && (f->flags & vir::VirFunctionFlagVariadic) != 0;
    /* __attribute__((interrupt)): the printer saves every general register (and the FP state with
       fxsave), keeps the hardware frame at rbp and realigns the locals' frame to r12 (print.cpp) */
    const Attrs *fattrs = codegen_symbol_attributes(e->compile_context, sym);
    bool interrupt = fattrs && fattrs->interrupt;
    /* (a musttail call's stack arguments go to the incoming ones, from rbp) */
    bool musttail_stack = false;
    for (const auto &insn : common::vspan(f->insns, f->insn_count))
        if (insn.op == vir::Op::Call &&
            (insn.flags & vir::VirInsnFlagCallMusttail) &&
            x64::vir_call_has_stack_arguments(f, insn))
            musttail_stack = true;
    bool spframe = !interrupt && e->unit->options->omit_frame_pointer &&
                   !guarded && !variadic && !e->unit->cleanups_disabled &&
                   !ms && !moves_stack && !musttail_stack &&
                   !(f->flags & vir::VirFunctionFlagEh);
    if (naked)
        spframe = true;
    bool r10 = true;
    uint64_t cs =
        (1u << Rbx) | (1u << R12) | (1u << R13) | (1u << R14) | (1u << R15);
    /* a slot aligned past 16 (a 32-byte vector): the printer realigns the
       frame, with r12 its base */
    bool realigned = false;
    for (const auto &slot : common::vspan(f->slot, f->slot_count))
        realigned = realigned || slot.align > 16;
    /* a call passing a stack argument aligned to 32 or 64 bytes: the frame
       realigned as much, so is the outgoing area (clang) */
    uint32_t outgoing_align = 16;
    if (!ms)
        for (const auto &insn : common::vspan(f->insns, f->insn_count))
            if (insn.op == vir::Op::Call || insn.op == vir::Op::Invoke) {
                uint32_t a = x64::vir_stack_argument_alignment(f, insn.b);
                common::keep_max(outgoing_align, a);
            }
    if (interrupt && outgoing_align < 32)
        outgoing_align = 32;
    realigned = realigned || outgoing_align > 16;
    if (realigned) {
        spframe = false;
        cs &= ~(UINT64_C(1) << R12);
    }
    /* preserve_none: the callee keeps rbp alone.  A caller of one, of another convention, saves
       what its own caller expects back. */
    const PreserveNoneUse preserve_none =
        virbuild_preserve_none_use(f, x64_vir_preserve_none_fits);
    const bool none = preserve_none.is_function;
    /* (r12 is the base of a realigned frame, and an argument) */
    if (!preserve_none.fits || (none && ms) ||
        (realigned && preserve_none.is_used)) {
        *why = virbuild_failure(VirbuildFailurePreserveNone);
        return false;
    }
    if (spframe)
        cs |= 1u << Rbp;
    if (ms)
        cs |= (1u << Rsi) | (1u << Rdi);
    X64VirContext x64_vir_context = {.context = e,
                                     .function = f,
                                     .allocation = &context->allocation,
                                     .ms = ms};
    x64_vir_parameters_place(context, &x64_vir_context);
    x64_vir_context.has_returns_twice = builtin_setjmp;
    x64_vir_context.avx = x86_feature_has(
        cc::x86_features_get(e->compile_context, sym), X86_FEATURE_AVX);
    x64_vir_context.avx_vnni = x86_feature_has(
        cc::x86_features_get(e->compile_context, sym), X86_FEATURE_AVXVNNI);
    x64_vir_context.bmi = x86_feature_has(
        cc::x86_features_get(e->compile_context, sym), X86_FEATURE_BMI);
    x64_vir_context.lzcnt = x86_feature_has(
        cc::x86_features_get(e->compile_context, sym), X86_FEATURE_LZCNT);
    x64_vir_context.bmi2 = x86_feature_has(
        cc::x86_features_get(e->compile_context, sym), X86_FEATURE_BMI2);
    vir::TargetRegisters regs = {
        .alloc = {(X64_TEMPORARIES & ~(1u << R10)) | cs, (1u << 14) - 1},
        .callee = {cs, ms ? ((1u << 14) - 1) & ~((1u << 6) - 1) : 0},
        .fixed = x64_vir_fixed_registers_get,
        .context = &x64_vir_context};
    if (naked)
        regs.callee[0] = regs.callee[1] = 0;
    if (none)
        regs.callee[0] &= 1u << Rbp;
    x64_vir_context.vector_size = 16;
    for (const auto &insn : common::vspan(f->insns, f->insn_count))
        x64_vir_context.vector_size =
            std::max(static_cast<int>(vir::type_size(insn.type)),
                     x64_vir_context.vector_size);
    x64_vir_ms_wide_registers_restrict(f, x64_vir_context.vector_size, ms,
                                       &regs);
    /* zmm16-zmm31, for 512-bit values only; none is kept across a call */
    if (x64_vir_context.vector_size == 64 &&
        x86_feature_has(cc::x86_features_get(e->compile_context, sym),
                        X86_FEATURE_AVX512BW) &&
        x64_vir_high_vectors_fit(f)) {
        regs.wide[1] = X64_VIR_HIGH_VECTORS;
        regs.alloc[1] |= X64_VIR_HIGH_VECTORS;
    }
    /* no SSE2 (-mno-sse2, -mgeneral-regs-only): integers only, no vector register allocated */
    if (x64_target_has_no_simd(e)) {
        regs.alloc[1] = 0;
        regs.callee[1] = 0;
        for (uint32_t i = 1; i < f->insn_count; i++) {
            vir::Type ty = f->insns[i].type;
            if (ty == vir::Type::F32 || ty == vir::Type::F64 ||
                vir::type_is_vector(ty)) {
                *why =
                    virbuild_failure(VirbuildFailureX64UnsupportedTargetOption);
                return false;
            }
        }
    }
    for (uint32_t i = 1; i < f->constant_count; i++)
        if (f->insns[i].op != vir::Op::Iconst &&
            f->insns[i].op != vir::Op::Fconst &&
            f->insns[i].op != vir::Op::Slotaddr &&
            f->insns[i].op != vir::Op::Symaddr) {
            *why = virbuild_failure(VirbuildFailureX64ConstantKind);
            return false;
        }
    for (uint32_t i = 1; i < f->constant_count; i++)
        if (f->insns[i].op == vir::Op::Slotaddr &&
            (x64_vir_constant_bits(&f->insns[i]) < INT32_MIN / 2 ||
             x64_vir_constant_bits(&f->insns[i]) > INT32_MAX / 2)) {
            *why = virbuild_failure(VirbuildFailureX64ConstantRange);
            return false;
        }
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        if ((f->insns[i].op == vir::Op::Call ||
             f->insns[i].op == vir::Op::Invoke) &&
            virbuild_call_returns_twice(e, &f->insns[f->insns[i].a])) {
            x64_vir_context.has_returns_twice = true;
        }
        if (f->insns[i].op == vir::Op::Popcnt &&
            !x86_feature_has(cc::x86_features_get(e->compile_context, sym),
                             X86_FEATURE_POPCNT)) {
            snprintf(context->failure_detail, sizeof context->failure_detail,
                     "popcnt without POPCNT");
            *why = virbuild_failure(VirbuildFailureX64UnsupportedInstruction);
            return false;
        }
        if (!x64_vir_value_is_supported(f, i)) {
            snprintf(context->failure_detail, sizeof context->failure_detail,
                     "%s.%s", vir::opcode_info(f->insns[i].op).name,
                     vir::type_name(f->insns[i].type));
            *why = virbuild_failure(VirbuildFailureX64UnsupportedInstruction);
            return false;
        }
    }
    uint64_t framesz =
        static_cast<uint64_t>(f->insn_count) * 16; /* worst-case spill slots */
    for (const auto &slot : common::vspan(f->slot, f->slot_count)) {
        if (slot.align > 65536 || slot.size > INT32_MAX / 4) {
            *why = virbuild_failure(VirbuildFailureX64SlotSize);
            return false;
        }
        framesz += slot.size + 16;
    }
    if (framesz > INT32_MAX / 2) {
        *why = virbuild_failure(VirbuildFailureX64FrameSize);
        return false;
    }
    context->lowering_uses.resize_for_overwrite(f->insn_count + 1);
    x64_vir_context.uses = context->lowering_uses.data();
    vir::uses_count(f, x64_vir_context.uses);
    x64_vir_loaded_operands_exchange(&x64_vir_context, f);
    x64_vir_context.scratch_register10 = r10;
    if (r10)
        regs.alloc[0] |= 1u << R10;
    if (!vir::block_ranges_build(f, &context->loops)) {
        *why = virbuild_failure(VirbuildFailureX64LoopAnalysis);
        return false;
    }
    /* -fvir-map, -fvir-probe, -fvir-map-function (doc/OPTIMIZATION.md) */
    const cc::VirAids *aid = &e->unit->options->vir_aid;
    const port::Vident *name =
        &port::intern_ents[SymbolInfo::of(e->compile_context, sym, false)
                               .name_id];
    bool selected =
        !aid->map_function || (strlen(aid->map_function) == name->len &&
                               !memcmp(aid->map_function, name->s, name->len));
    x64_vir_context.map = selected && aid->map;
    if (selected) {
        x64_vir_context.probe = static_cast<unsigned>(aid->probe);
    } else {
        x64_vir_context.probe = 0;
    }
    common::Buffer entries = {.p = nullptr};
    void (*selected_2)(void *, uint32_t, uint32_t, uint32_t, uint8_t, bool,
                       const char *) = nullptr;
    if (x64_vir_context.map) {
        selected_2 = vx_entry;
    } else {
        selected_2 = nullptr;
    }
    /* -O0: a value live across a call goes to its spill slot, as clang keeps it in its
       variable's: a callee-saved register costs its save and restore beside the two moves
       (ackermann's M - 1 across the inner Ack) */
    if (e->unit->options->opt == 0 && !x64_vir_context.has_returns_twice &&
        !ms && !preserve_none.is_used && x64_vir_function_has_no_asm(f))
        regs.alloc[0] &= ~cs;
    vir::AllocOptions options = {.private_spills =
                                     x64_vir_context.has_returns_twice,
                                 .entry = selected_2,
                                 .entry_context = &entries};
    /* (a result in memory: its address is kept in the frame from the entry on) */
    options.shrink =
        spframe && e->unit->options->optimize.shrink_wrap &&
        !x64_vir_context.has_returns_twice &&
        vir::group_kind(f->extra[f->signature + 1]) != vir::VirGroupSret;
    options.shrink_spills = options.shrink;
    x64_vir_tail_calls_note(&x64_vir_context, sym);
    if (options.shrink &&
        x64_vir_jumps_find(&x64_vir_context, context->lowering_jumps))
        options.no_frame = context->lowering_jumps.data();
    if (options.shrink && x64_vir_context.vector_size == 16 &&
        x64_vir_cold_calls_find(f, options.no_frame, context->lowering_saves)) {
        options.saves_registers = context->lowering_saves.data();
        x64_vir_context.saves_registers = options.saves_registers;
    }
    const vir::AllocOptions *dopt = nullptr;
    if (options.shrink || x64_vir_context.map ||
        x64_vir_context.has_returns_twice) {
        dopt = &options;
    } else {
        dopt = nullptr;
    }
    bool allocated =
             vir::alloc(f, &context->loops, &regs, dopt, &context->allocation),
         scratch = false;
    if (allocated && r10)
        for (const auto &move : common::vspan(context->allocation.move,
                                              context->allocation.move_count)) {
            const vir::EdgeMove *m = &move;
            if (m->src == vir::VirRegisterScratch0 ||
                m->dst == vir::VirRegisterScratch0) {
                scratch = true;
                break;
            }
        }
    if (r10 && (!allocated || scratch)) {
        /* A cycle may need the allocator's GP scratch at the same time as
		 * a slot-to-slot copy. Keep the second reserve for those functions. */
        r10 = x64_vir_context.scratch_register10 = false;
        regs.alloc[0] &= ~(UINT64_C(1) << R10);
        entries.n = 0;
        allocated =
            vir::alloc(f, &context->loops, &regs, dopt, &context->allocation);
    }
    if (allocated && e->unit->options->opt)
        vir::dying_reloads_mark(f, &context->allocation);
    if (x64_vir_context.map && allocated) {
        const vir::AllocStatistics *s = &context->allocation.statistics;
        fprintf(stderr,
                "vl-function %.*s reloads=%u remats=%u moves=%u stores=%u "
                "swaps=%u ereloads=%u eremats=%u emoves=%u estores=%u edges=%u "
                "xchg=%u spills=%u slots=%u callee=%u linear=%u pool=%u\n",
                static_cast<int>(name->len), name->s, s->reloads, s->remats,
                s->moves, s->stores, s->swaps, s->edge_reloads,
                s->edge_rematerializations, s->edge_moves, s->edge_stores,
                s->edges, s->exchanges, s->spills, s->slots, s->callee,
                s->linear, s->pool);
        if (entries.n)
            fwrite(entries.p, 1, entries.n, stderr);
        for (uint32_t v = 1; v < f->insn_count; v++)
            if (context->allocation.slot[v] != vir::BLOCK_NONE)
                fprintf(stderr, "vl-slot v=%u slot=%u sdef=%u\n", v,
                        context->allocation.slot[v],
                        context->allocation.spill_defined[v]);
    }
    free(entries.p);
    if (x64_vir_context.map && allocated) {
        common::Buffer pb = {.p = nullptr};
        vir::alloc_print(&pb, nullptr, f, &context->loops,
                         &context->allocation);
        const char *selected_3 = nullptr;
        if (pb.p) {
            selected_3 = pb.p;
        } else {
            selected_3 = "";
        }
        fprintf(stderr, "%.*s", static_cast<int>(pb.n), selected_3);
        free(pb.p);
    }
    x64_vir_context.save_point = vir::BLOCK_NONE;
    if (options.shrink && allocated)
        x64_vir_context.save_point = context->allocation.save_point;
    if (r10) {
        x64_vir_context.general_temporary = R11;
    } else {
        x64_vir_context.general_temporary = R10;
    }
    if (!allocated) {
        *why = virbuild_failure(VirbuildFailureX64AllocationFailed);
        snprintf(context->failure_detail, sizeof context->failure_detail, "%s",
                 context->allocation.error_message);
        return false;
    }
    if (!virbuild_allocation_check(e, f, &regs,
                                   x64_vir_context.has_returns_twice)) {
        *why = virbuild_failure(VirbuildFailureAllocationCheckFailed);
        return false;
    }
    codegen::debug_locations_build(e, f, &regs, sym);
    if (regs.wide[1] && !x64_vir_high_vectors_check(f, &context->allocation)) {
        snprintf(context->failure_detail, sizeof context->failure_detail,
                 "a narrow value in xmm16-xmm31");
        *why = virbuild_failure(VirbuildFailureX64AllocationCheckFailed);
        return false;
    }
    /* No partial function is published before x64_finish; a failed lowering retries the walker. */
    context->lowering_edge_labels.assign(
        size_t{context->allocation.edge_count} + 1, 0);
    x64_vir_context.edge_labels = context->lowering_edge_labels.data();
    context->lowering_edge_written.assign(
        size_t{context->allocation.edge_count} + 1, false);
    x64_vir_context.edge_block_written = context->lowering_edge_written.data();
    context->lowering_slots.resize_for_overwrite(f->slot_count + 1);
    x64_vir_context.slot = context->lowering_slots.data();
    context->lowering_spills.resize_for_overwrite(
        context->allocation.spill_count + 1);
    x64_vir_context.spill = context->lowering_spills.data();
    context->lowering_labels.resize_for_overwrite(f->block_count + 1);
    x64_vir_context.label = context->lowering_labels.data();
    e->is_reachable = true;
    x64_begin(e, sym);
    e->x64_context->preserves_none = none;
    e->x64_context->stack_pointer_frame = spframe;
    e->x64_context->interrupt = 0;
    if (interrupt)
        e->x64_context->interrupt = static_cast<int>(
            ast_type(e->compile_context,
                     SymbolInfo::of(e->compile_context, sym, false).type)
                ->n);
    e->walk_state->statement_depth =
        e->walk_state->temporary_slot_in_use_count =
            e->walk_state->temporary_slot_free_count = 0;
    e->walk_state->frame_offset = 0;
    e->walk_state->frame_alignment = outgoing_align;
    e->walk_state->label_count = 0;
    e->walk_state->stack_pointer_needed = false;
    e->walk_state->canary = 0;
    if (spframe && outgoing_align <= 16)
        x64_pushes_reserve(e, context->allocation.callee[0]);
    if (interrupt) {
        /* the hardware frame's address in rdi, the error code (or vector) in rsi: where the
           parameters' constraints expect them (rbp + 8: the error code, if any) */
        int frame_offset = 8;
        if (e->x64_context->interrupt == 2)
            frame_offset = 16;
        CodegenLvalue frame = {.kind = CodegenLvalueRegister,
                               .register_number = Rbp,
                               .offset = frame_offset};
        x64_record_emit_memory(e, X64OpLea, 8, Rdi, &frame, false);
        if (e->x64_context->interrupt == 2) {
            frame.offset = 8;
            x64_record_emit_memory(e, X64OpLd, 8, Rsi, &frame, false);
        }
    }
    /* exceptions: the walker's table state, filled per invoke and landing pad (instructions.cpp) */
    {
        WalkState *state = e->walk_state;

        state->eh_sites.clear();
        state->eh_marks = state->eh_term = 0;
        state->eh_vir = 1;
        state->eh_lsda.clear();
        state->eh_in_pads = 0;
        state->eh_fn = (f->flags & vir::VirFunctionFlagEh) != 0;
        /* (per block, no limit: a function of thousands of invokes) */
        if (state->eh_fn) {
            state->eh_pad.assign(size_t{f->block_count} + 1, 0);
            state->eh_action.assign(size_t{f->block_count} + 1, 0);
        }
    }
    if (ms && !naked && vir::signature_is_variadic(f->extra[f->signature]))
        /* the register words to the caller's shadow space, where va_arg reads every argument
           (a float's too: a variadic call passes it in both registers) */
        for (int p = 0; p < 4; p++) {
            CodegenLvalue home = {
                .kind = CodegenLvalueFrame, .align = 8, .offset = 16 + 8 * p};
            x64_record_emit_memory(e, X64OpSt, 8, x64w_argreg(p), &home, false);
        }
    if (guarded) {
        /* the canary's slot first, above every local (as the walker's, statement.cpp) */
        e->walk_state->canary =
            static_cast<int32_t>(virbuild_walk_slot_temporary(e, 8, 8));
        e->walk_state->stack_pointer_needed = true;
    }
    /* (where the address of a result in memory is kept, unless its register keeps it: known
       once the function is lowered) */
    const bool result_in_memory =
        !naked &&
        vir::group_kind(f->extra[f->signature + 1]) == vir::VirGroupSret;
    const uint32_t result_pointer_record = e->x64_context->record_count;
    int result_pointer = Rdi;
    if (result_in_memory) {
        result_pointer = X64Arguments(f, f->signature, ms).next().reg;
        const CodegenLvalue at = {.kind = CodegenLvalueFrame};
        x64_record_emit_memory(e, X64OpSt, 8, result_pointer, &at, false);
    }
    e->x64_context->variadic_save_slot = 0;
    if (variadic && !ms)
        x64::vir_variadic_save_area_store(&x64_vir_context);
    x64_vir_context.uses_ymm = x64_vir_context.vector_size > 16;
    /* (32-byte block moves are ymm instructions too, in a function of no wider value) */
    for (const auto &insn : common::vspan(f->insns, f->insn_count))
        if (x64_vir_context.avx &&
            (insn.op == vir::Op::Memcpy || insn.op == vir::Op::Memset) &&
            x64_vir_memory_block_is_small(f, &insn) &&
            x64_vir_constant_bits(&f->insns[insn.c]) >= 32)
            x64_vir_context.uses_ymm = true;
    codegen::virbuild_slots_place(e, f, x64_vir_context.slot,
                                  virbuild_walk_slot_temporary);
    virbuild_debug_locals_place(e, x64_vir_context.slot);
    /* spill slots, the largest first (no padding between them) */
    for (uint32_t want = 64; want >= 4; want >>= 1)
        for (uint32_t k = 0; k < context->allocation.spill_count; k++)
            if (context->allocation.slot_sizes[k] == want)
                x64_vir_context.spill[k] = virbuild_walk_slot_temporary(
                    e, want, std::min<uint32_t>(want, 16));
    for (auto &entry : common::vspan(x64_vir_context.label, f->block_count))
        entry = virbuild_walk_label_new(e);
    x64_vir_context.ret = virbuild_walk_label_new(e);
    e->x64_context->return_label = x64_vir_context.ret;
    e->x64_context->returns_in_body = false;
    e->x64_context->frame_ends = false;
    context->lowering_layout.resize_for_overwrite(6 * f->block_count);
    uint32_t *layout = context->lowering_layout.data();
    x64_vir_context.copy_labels = layout + 5 * f->block_count;
    memset(x64_vir_context.copy_labels, 0,
           f->block_count * sizeof *x64_vir_context.copy_labels);
    x64_vir_context.order = layout;
    x64_vir_context.position = layout + f->block_count;
    x64_vir_context.rotations = layout + 2 * f->block_count;
    x64_vir_context.chase = layout + 3 * f->block_count;
    x64_vir_context.loops = &context->loops;
    x64_vir_context.drv = VCC_LITERAL(
        VirbuildLowering, .target = &vx_lowering_target,
        .ctx = &x64_vir_context, .f = f, .o = &context->allocation,
        .lp = &context->loops, .labels = context,
        .order = x64_vir_context.order, .position = x64_vir_context.position,
        .rotation = x64_vir_context.rotations, .chase = x64_vir_context.chase,
        .path = layout + 4 * f->block_count,
        .block_label = x64_vir_context.label,
        .optimize = !e->unit->cleanups_disabled,
        .rotate = e->unit->options->optimize.rotate_loops,
        .reorder = e->unit->options->optimize.reorder_blocks,
        .skip_at = &x64_vir_context.skip,
        .row = e->unit->options->debug ? x64_dbgrow : NULL, .row_e = e);
    codegen::debug_points_lower(e, &x64_vir_context.drv, x64_vir_debug_mark,
                                &e->x64_context->record_count);

    /* __builtin_setjmp: the caller's callee-saved registers as they were, after a longjmp */
    if (preserve_none.is_used && !none)
        context->allocation.callee[0] |= X64_PRESERVE_NONE_WRITTEN;
    if (builtin_setjmp && !none) {
        context->allocation.callee[0] |= cs & ~(UINT64_C(1) << Rbp);
        /* (xmm6 to xmm15, also those this function does not allocate) */
        if (ms)
            context->allocation.callee[1] |= 0x3ffu << 6;
    }
    /* (an asm writes registers that its text need not name, as cpuid does) */
    const bool all_saved = builtin_setjmp || !x64_vir_function_has_no_asm(f);
    const uint64_t callee_saved =
        context->allocation.callee[0] | context->allocation.callee[1] << Xmm0;
    if (!interrupt && !all_saved)
        e->x64_context->allocated_callee_saved = callee_saved;
    for (int r = 0; r < 32 && !interrupt && all_saved; r++)
        if (callee_saved >> r & 1)
            x64_callee_save_use(e, r);
    virbuild_lower_body(&x64_vir_context.drv);
    codegen::debug_ranges_make(e, f, x64_vir_context.slot,
                               x64_vir_context.spill, x64_vir_dwarf_register);
    /* labels whose address is taken with no goto * in the function: nothing jumps to them, so
       each name is a ud2 behind the blocks, apart from the others */
    if (context->indirect_dispatch == VIRBUILD_BLOCK_NONE)
        for (auto &indirect_target : context->indirect_targets) {
            x64_named(e, indirect_target.reference);
            x64_record_emit(e, X64OpUd2);
        }
    if (!e->x64_context->returns_in_body)
        x64_label(e, x64_vir_context.ret);
    if (result_in_memory)
        result_pointer_return(e, result_pointer_record, result_pointer);
    if (result_in_memory && e->x64_context->returns_in_body) {
        X64LoweringContext *x = e->x64_context;
        x->records[x64_vir_context.return_record] =
            x->records[--x->record_count];
    }
    x64_finish(e, sym, x64_vir_result_registers(f));
    *why = nullptr;
    return true;
}
} // namespace codegen

} // extern "C++"
