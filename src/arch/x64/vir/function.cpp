/* Allocated VIR to x86-64 records.  Scalar/SSE2 operations and one-piece SysV calls.
 * Unusual ABI groups and unsupported vector operations fall back per function.
 * r11/xmm15 break edge cycles; xmm14 is a second FP scratch. R10 can be
 * allocated when the remaining GP scratch suffices for this function's edges.
 * Keep vector instructions in opaque records until the record vocabulary has SIMD ops.
 */

#include "port/jump.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include "common/literal.h"
#include "lowering-internal.h"
#include "common/span.h"
namespace codegen
{

static bool x64_vir_is_before_save_point(const X64VirContext *context,
                                         uint32_t b)
{
    return context->save_point != VIR_BLOCK_NONE &&
           !vir::block_dominates(context->function, context->save_point, b);
}

/* The callbacks of the shared driver (codegen/vir/lowering-driver.h) */

static void vx_target_block_begin(void *ctx, uint32_t b)
{
    auto *l = static_cast<X64VirContext *>(ctx);

    l->map_block = b;
    l->skip = 0;
    l->high_byte_value = 0;
    l->compare_condition = UINT32_MAX;
    l->fsetcc_value = 0;
    l->memory_value = l->memory_skip = l->scaled_value = l->scaled_skip =
        l->big_endian_value = l->test_value = l->compare_memory_value =
            l->vector_load = l->vector_skip = l->rmw_value = l->rmw_skip =
                l->rmw_skip_store = 0;
    l->carry_value = 0;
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
    vx_mark(l, true, 9, b, i, i, res, vir::VirRegisterNone, VIR_BLOCK_NONE);
    x64_vir_insn_lower(l, b, i, opr, nopr, res);
    vx_mark(l, false, 9, 0, 0, 0, 0, 0, 0);
    l->map_block = b;
    l->map_value = i;
}

static void vx_target_result_spill(void *ctx, uint8_t res, uint32_t slot)
{
    auto *l = static_cast<X64VirContext *>(ctx);
    vx_mark(l, true, 8, l->map_block, l->map_value, l->map_value,
            vir::VirRegisterNone, res, VIR_BLOCK_NONE);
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

static void vx_target_loop_align(void *ctx)
{
    x64_vir_text_append(static_cast<X64VirContext *>(ctx),
                        codegen::x64_loop_alignment);
}

/* The epilogue in front of the cold blocks, so that the last block that returns falls into it: only
   where something returned before them.  (Windows' unwinder and an interrupt handler's want it at the end.) */
static bool vx_target_before_cold(void *ctx, uint32_t b)
{
    auto *l = static_cast<X64VirContext *>(ctx);
    X64LoweringContext *x = l->context->x64_context;
    bool returns = false;

    if (x64_vir_is_before_save_point(l, b))
        return false;
    if (x->winframe || x->interrupt || x64_tail_ref(l->context))
        return true;
    for (uint32_t k = 0; k < x->record_count; k++)
        returns = returns || (x->records[k].opcode == X64OpJmp &&
                              x->records[k].label == l->ret);
    if (!returns)
        return true;
    /* (the last block may end in a branch whose other way is b, the next one in the order) */
    if (x->record_count &&
        x64_flow_table()[x->records[x->record_count - 1].opcode] !=
            RecordFlowStop)
        x64_jump(l->context, x64_vir_block_label(l, b));
    x64_label(l->context, l->ret);
    l->return_record = x->record_count;
    /* (where the hidden result pointer goes to rax: known when all is lowered) */
    x64_record_emit(l->context, X64OpBarrier);
    x64_record_emit(l->context, X64OpReturn);
    x->returns_in_body = true;
    return true;
}

/* the edge blocks asked for: a label, the edge's moves, a jump */
static void vx_edge_blocks(X64VirContext *l)
{
    const vir::AllocOut *o = l->allocation;

    for (uint32_t g = 0; g < o->edge_count; g++)
        if (l->edge_labels[g]) {
            const vir::AllocEdge *edge = &o->edge[g];

            virbuild_lower_edge_block(&l->drv, l->edge_labels[g], g);
            l->edge_labels[g] = 0;
            l->may_fall_through = false;
            l->drv.mark_depth++; /* (a copy here marks nothing) */
            x64_vir_goto_emit(l, edge->from, edge->to);
            l->drv.mark_depth--;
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

    l->save_point = virbuild_save_point_order(&l->drv, l->save_point);
}

/* after the last block: the edge blocks, and the copies of the returns in front of the save point */
static void vx_target_after_blocks(void *ctx)
{
    auto *l = static_cast<X64VirContext *>(ctx);

    vx_edge_blocks(l);
    if (l->save_point == VIR_BLOCK_NONE)
        return;
    for (uint32_t b = 0; b < l->function->block_count; b++)
        if (l->copy_labels[b]) {
            x64_label(l->context, l->copy_labels[b]);
            l->block_current = b;
            l->drv.mark_depth++;
            virbuild_lower_block(&l->drv, b);
            l->drv.mark_depth--;
        }
}

static const VirbuildLoweringTarget vx_lowering_target = {
    .block_begin = vx_target_block_begin,
    .block_enter = vx_target_block_enter,
    .instruction = vx_target_instruction,
    .result_spill = vx_target_result_spill,
    .edit = vx_target_edit,
    .edge_moves = vx_target_edge_moves,
    .label = vx_target_label,
    .loop_align = vx_target_loop_align,
    .order_adjust = vx_target_order_adjust,
    .before_cold = vx_target_before_cold,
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
        vir::OperandIterator it;
        uint32_t *p = nullptr;

        if (in.op == vir::Op::Br || in.op == vir::Op::Bparam)
            continue; /* the allocator's copies, at the value's width */
        vir::operand_iterator_init(&it, f, &in, false);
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

/* register byte r holds v: false when r is zmm16-zmm31 and v is not 512 bits */
static bool x64_vir_high_vector_fits(const vir::Function *f, uint32_t r,
                                     uint32_t v)
{
    if (r >= 128 || !VIR_REGISTER_CLASS(r) || VIR_REGISTER_NUMBER(r) < 16)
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
            vir::OperandIterator it;
            uint32_t *p = nullptr;

            vir::operand_iterator_init(&it, f, &in, false);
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

        if (!(m->dst & VIR_LOCATION_SLOT))
            ok &= x64_vir_high_vector_fits(f, m->dst, m->value);
        if (m->kind != vir::VirEditRematerialize &&
            !(m->src & VIR_LOCATION_SLOT))
            ok &= x64_vir_high_vector_fits(f, m->src, m->value);
    }
    return ok;
}

/* a call's arguments past the register constraint's operands are all on
   the stack (VIR_CONSTRAINT_FLAG_REST_MEMORY) */
namespace
{
bool x64_vir_call_rest_on_stack(const vir::Function *f, const vir::Insn *in)
{
    X64Arguments arguments(f, in->b, vir::signature_is_ms(f->extra[in->b]));
    uint32_t n = f->extra[in->c];
    for (uint32_t k = 0; k < n; k++) {
        X64Argument argument = arguments.next();
        if (k < VIR_REGISTER_CONSTRAINT_MAX - 1)
            continue;
        if (argument.reg != vir::VirRegisterNone)
            return false;
        /* (a record copied to the stack: its address needs a register,
           unless it is a slot's) */
        if (argument.object_size &&
            f->insns[f->extra[in->c + 1 + k]].op != vir::Op::Slotaddr)
            return false;
    }
    return true;
}
} // namespace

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

VPRIV bool x64_vir_function_lower(CodegenContext *e, uint32_t sym,
                                  const char **why)
{
    VirbuildContext *context = e->vir_builder;
    vir::Function *f = &context->f;
    if (e->unit->options->opt)
        x64::x64_vir_copies_bypass(f);
    /* Windows (PLAN-win64.md): the Microsoft convention, rsi, rdi and xmm6-xmm15 callee-saved
	   too, and always a frame pointer (print.c's Windows frame; the unwinder reads rbp) */
    /* (the function's own convention: ms_abi on x86_64-linux-gnu too, as clang) */
    bool ms = vir::signature_is_ms(f->extra[f->signature]);
    /* an exception function keeps rbp: an invoke with stack arguments lowers rsp around its call, and
       the unwinder enters the pad with rsp as at the call ([except.handle]/9: the stack is as at the
       try), which the pad's frame-relative code and epilogue (add rsp) would not undo */
    /* -fstack-protector*: whether the builder's walk of the function asked for a canary
       (walk_local_slot_t: arrays, aggregates, address-taken locals, alloca; all under -all).
       The printer stores and checks it relative to rbp, so the frame keeps its pointer. */
    bool guarded = e->unit->options->sprot && e->walk_state->canary &&
                   e->walk_state->stack_pointer_needed;
    /* the stack pointer moved (alloca, stackrestore), rbp read (frameaddr, retaddr) or
       restored (setjmp's resume): the frame is rbp's */
    bool moves_stack = false, builtin_setjmp = false;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++)
        switch (f->insns[i].op) {
        case vir::Op::Setjmp:
            builtin_setjmp = true;
            moves_stack = true;
            break;
        case vir::Op::Alloca:
        case vir::Op::Stacksave:
        case vir::Op::Stackrestore:
        case vir::Op::Frameaddr:
        case vir::Op::Retaddr:
            moves_stack = true;
            break;
        default:
            break;
        }
    /* (a variadic function's va_start: the incoming stack arguments from rbp) */
    bool variadic = (f->flags & vir::VirFunctionFlagVariadic) != 0;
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
    x64_vir_context.bmi2 = x86_feature_has(
        cc::x86_features_get(e->compile_context, sym), X86_FEATURE_BMI2);
    vir::TargetRegisters regs = {
        .alloc = {(X64_TEMPORARIES & ~(1u << R10)) | cs, (1u << 14) - 1},
        .callee = {cs, ms ? ((1u << 14) - 1) & ~((1u << 6) - 1) : 0},
        .fixed = x64_vir_fixed_registers_get,
        .context = &x64_vir_context};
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
                *why = VIRBUILD_FAILURE(x64_unsupported_target_option);
                return false;
            }
        }
    }
    for (uint32_t i = 1; i < f->constant_count; i++)
        if (f->insns[i].op != vir::Op::Iconst &&
            f->insns[i].op != vir::Op::Fconst &&
            f->insns[i].op != vir::Op::Slotaddr &&
            f->insns[i].op != vir::Op::Symaddr) {
            *why = VIRBUILD_FAILURE(x64_constant_kind);
            return false;
        }
    for (uint32_t i = 1; i < f->constant_count; i++)
        if (f->insns[i].op == vir::Op::Slotaddr &&
            (x64_vir_constant_bits(&f->insns[i]) < INT32_MIN / 2 ||
             x64_vir_constant_bits(&f->insns[i]) > INT32_MAX / 2)) {
            *why = VIRBUILD_FAILURE(x64_constant_range);
            return false;
        }
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        if (vir::op_is_call(f->insns[i].op) &&
            !x64_vir_call_rest_on_stack(f, &f->insns[i])) {
            *why = VIRBUILD_FAILURE(x64_too_many_call_arguments);
            return false;
        }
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
            *why = VIRBUILD_FAILURE(x64_unsupported_instruction);
            return false;
        }
        if (!x64_vir_value_is_supported(f, i)) {
            snprintf(context->failure_detail, sizeof context->failure_detail,
                     "%s.%s", vir::opcode_info(f->insns[i].op).name,
                     vir::type_name(f->insns[i].type));
            *why = VIRBUILD_FAILURE(x64_unsupported_instruction);
            return false;
        }
    }
    uint64_t framesz =
        static_cast<uint64_t>(f->insn_count) * 16; /* worst-case spill slots */
    for (const auto &slot : common::vspan(f->slot, f->slot_count)) {
        if (slot.align > 65536 || slot.size > INT32_MAX / 4) {
            *why = VIRBUILD_FAILURE(x64_slot_size);
            return false;
        }
        framesz += slot.size + 16;
    }
    if (framesz > INT32_MAX / 2) {
        *why = VIRBUILD_FAILURE(x64_frame_size);
        return false;
    }
    x64_vir_context.uses = context->lowering_uses =
        static_cast<uint8_t *>(common::vector_reserve(
            context->lowering_uses, &context->lowering_uses_capacity,
            f->insn_count + 1, 1));
    vir::uses_count(f, x64_vir_context.uses);
    x64_vir_context.scratch_register10 = r10;
    if (r10)
        regs.alloc[0] |= 1u << R10;
    if (!vir::loops_build(f, &context->loops)) {
        *why = VIRBUILD_FAILURE(x64_loop_analysis);
        return false;
    }
    /* -fvir-map, -fvir-probe, -fvir-map-function (doc/OPTIMIZATION.md) */
    const cc::VirAids *aid = &e->unit->options->vir_aid;
    const common::Vident *name =
        &common::intern_ents[SymbolInfo::of(e->compile_context, sym, false)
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
        !ms && x64_vir_function_has_no_asm(f))
        regs.alloc[0] &= ~cs;
    vir::AllocOptions options = {.private_spills =
                                     x64_vir_context.has_returns_twice,
                                 .entry = selected_2,
                                 .entry_context = &entries};
    /* (a result in memory: its address is kept in the frame from the entry on) */
    options.shrink =
        spframe && e->unit->options->optimize.shrink_wrap &&
        !x64_vir_context.has_returns_twice &&
        VIR_GROUP_KIND(f->extra[f->signature + 1]) != vir::VirGroupSret;
    options.shrink_spills = options.shrink;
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
            if (context->allocation.slot[v] != VIR_BLOCK_NONE)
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
    x64_vir_context.save_point = VIR_BLOCK_NONE;
    if (options.shrink && allocated)
        x64_vir_context.save_point = context->allocation.save_point;
    if (r10) {
        x64_vir_context.general_temporary = R11;
    } else {
        x64_vir_context.general_temporary = R10;
    }
    if (!allocated) {
        *why = VIRBUILD_FAILURE(x64_allocation_failed);
        snprintf(context->failure_detail, sizeof context->failure_detail, "%s",
                 context->allocation.error_message);
        return false;
    }
    if (!virbuild_allocation_check(e, f, &regs,
                                   x64_vir_context.has_returns_twice)) {
        *why = VIRBUILD_FAILURE(allocation_check_failed);
        return false;
    }
    codegen::debug_locations_build(e, f, &regs);
    if (regs.wide[1] && !x64_vir_high_vectors_check(f, &context->allocation)) {
        snprintf(context->failure_detail, sizeof context->failure_detail,
                 "a narrow value in xmm16-xmm31");
        *why = VIRBUILD_FAILURE(x64_allocation_check_failed);
        return false;
    }
    /* No partial function is published before x64_finish; a failed lowering retries the walker. */
    x64_vir_context.edge_labels = context->lowering_edge_labels =
        static_cast<uint32_t *>(common::vector_reserve(
            context->lowering_edge_labels,
            &context->lowering_edge_label_capacity,
            context->allocation.edge_count + 1, sizeof(uint32_t)));
    memset(x64_vir_context.edge_labels, 0,
           context->allocation.edge_count * sizeof(uint32_t));
    x64_vir_context.slot = context->lowering_slots =
        static_cast<int64_t *>(common::vector_reserve(
            context->lowering_slots, &context->lowering_slot_capacity,
            f->slot_count + 1, sizeof *x64_vir_context.slot));
    x64_vir_context.spill = context->lowering_spills =
        static_cast<int64_t *>(common::vector_reserve(
            context->lowering_spills, &context->lowering_spill_capacity,
            context->allocation.spill_count + 1,
            sizeof *x64_vir_context.spill));
    x64_vir_context.label = context->lowering_labels =
        static_cast<uint32_t *>(common::vector_reserve(
            context->lowering_labels, &context->lowering_label_capacity,
            f->block_count + 1, sizeof *x64_vir_context.label));
    e->vir_try = true;
    e->vir_failure_reason = nullptr;
    if (VSETJMP(e->bail_jump)) {
        *why = e->vir_failure_reason ? e->vir_failure_reason
                                     : VIRBUILD_FAILURE(x64_lowering_failed);
        e->vir_try = false;
        return false;
    }
    e->is_reachable = true;
    x64_begin(e, sym);
    e->x64_context->stack_pointer_frame = spframe;
    e->x64_context->interrupt = 0;
    if (interrupt)
        e->x64_context->interrupt = static_cast<int>(
            T(e->compile_context,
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

        state->eh_nsites = state->eh_marks = state->eh_term = 0;
        state->eh_vir = 1;
        memset(&state->eh_lsda, 0, sizeof state->eh_lsda);
        state->eh_in_pads = 0;
        state->eh_fn = (f->flags & vir::VirFunctionFlagEh) != 0;
        /* (per block, no limit: a function of thousands of invokes) */
        if (state->eh_fn) {
            state->eh_pad = static_cast<uint32_t *>(common::vector_reserve(
                state->eh_pad, &state->eh_pad_capacity, f->block_count + 1,
                sizeof *state->eh_pad));
            memset(state->eh_pad, 0,
                   (f->block_count + 1) * sizeof *state->eh_pad);
            state->eh_action = static_cast<uint32_t *>(common::vector_reserve(
                state->eh_action, &state->eh_action_capacity,
                f->block_count + 1, sizeof *state->eh_action));
            memset(state->eh_action, 0,
                   (f->block_count + 1) * sizeof *state->eh_action);
        }
    }
    if (ms && VIR_SIGNATURE_IS_VARIADIC(f->extra[f->signature]))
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
        VIR_GROUP_KIND(f->extra[f->signature + 1]) == vir::VirGroupSret;
    const uint32_t result_pointer_record = e->x64_context->record_count;
    int result_pointer = Rdi;
    if (ms)
        result_pointer = Rcx;
    if (result_in_memory) {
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
    uint32_t *layout = context->lowering_layout =
        static_cast<uint32_t *>(common::vector_reserve(
            context->lowering_layout, &context->lowering_layout_capacity,
            6 * f->block_count, sizeof(uint32_t)));
    x64_vir_context.copy_labels = layout + 5 * f->block_count;
    memset(x64_vir_context.copy_labels, 0,
           f->block_count * sizeof *x64_vir_context.copy_labels);
    x64_vir_context.order = layout;
    x64_vir_context.position = layout + f->block_count;
    x64_vir_context.rotations = layout + 2 * f->block_count;
    x64_vir_context.chase = layout + 3 * f->block_count;
    x64_vir_context.loops = &context->loops;
    {
        const cc::Ctype *ft =
            T(e->compile_context,
              SymbolInfo::of(e->compile_context, sym, false).type);
        auto *frame_address = static_cast<uint8_t *>(
            calloc(static_cast<size_t>(f->insn_count) + 1, 1));

        if (!frame_address)
            codegen_fatal_report(e, e->current_location, "out of memory");
        /* a parameter in memory is an address in the incoming arguments */
        for (uint32_t i = f->constant_count; i < f->insn_count; i++)
            if (f->insns[i].op == vir::Op::Param &&
                x64_vir_parameter(&x64_vir_context, &f->insns[i]).object_size)
                frame_address[i] = 1;
        x64_vir_context.ret32 =
            KIND(e->compile_context, ft->base) != cc::AstTypeVoid &&
            codegen_type_is_integer(e->compile_context, ft->base) &&
            codegen_type_size(e->compile_context, ft->base) <= 4;
        /* (a result in memory: the return still loads its address) */
        x64_vir_context.tail = !ms && !result_in_memory &&
                               em_tail_caller_ok(e, sym) &&
                               !virbuild_tail_call_reason(e, f, frame_address);
        free(frame_address);
    }
    x64_vir_context.drv = VCC_LITERAL(
        VirbuildLowering, .target = &vx_lowering_target,
        .ctx = &x64_vir_context, .f = f, .o = &context->allocation,
        .lp = &context->loops, .order = x64_vir_context.order,
        .position = x64_vir_context.position,
        .rotation = x64_vir_context.rotations, .chase = x64_vir_context.chase,
        .path = layout + 4 * f->block_count,
        .block_label = x64_vir_context.label,
        .optimize = !e->unit->cleanups_disabled,
        .rotate = e->unit->options->optimize.rotate_loops,
        .skip_at = &x64_vir_context.skip,
        .row = e->unit->options->debug ? x64_dbgrow : NULL, .row_e = e);
    codegen::debug_points_lower(e, &x64_vir_context.drv, x64_vir_debug_mark,
                                &e->x64_context->record_count);

    /* __builtin_setjmp: the caller's callee-saved registers as they were, after a longjmp */
    if (builtin_setjmp)
        context->allocation.callee[0] |= cs & ~(UINT64_C(1) << Rbp);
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
        for (uint32_t k = 0; k < context->indirect_count; k++) {
            x64_named(e, context->indirect_targets[k].reference);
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
    e->vir_try = false;
    *why = nullptr;
    return true;
}
} // namespace codegen
