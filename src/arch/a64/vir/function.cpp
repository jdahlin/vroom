/*
 * Allocated VIR to arm64 records (PLAN-vir.md V4, SPEC-vir.md 15.3): the
 * registers arm64 offers the allocator, the fixed operands of calls,
 * parameters and returns, then one pass over the blocks that writes the
 * emitter's records with the allocated registers, the edits and the edges'
 * moves.  a64_function_finish then runs the record clean-ups, lays out the frame
 * and prints or encodes, as for any function.
 *
 *   integer: x0-x15 and x19-x28 (callee-saved); x16 is VIR_REGISTER_SCRATCH0 and the
 *            lowering's own scratch, x17 the printer's (large immediates),
 *            x18 the platform's, x29/x30 the frame
 *   float:   v0-v7 and v16-v30, caller-saved, and v8-v15, whose low 64 bits a
 *            call keeps: offered when no vector lives across a call (a64_vir_vectors_cross_call)
 *            and saved and restored here, not by the prologue; v31 is VIR_REGISTER_SCRATCH1
 *
 * Floating-point operations are encoded words (A64_OP_WORD), as in fp.c.  A
 * value in a spill slot or a VIR slot is addressed from A64_REGISTER_FRAME, so the frame
 * layout stays a64_function_finish's.  Edge moves of a branch that is not a `br`
 * go into a small block after the branch's own (a label, the moves, a jump).
 */

#include <array>
#include "common/attributes.h"
#include "common/literal.h"
#include "lowering-internal.h"
#include "../../../codegen/walk/walk.h"
#include "common/span.h"
#include "port/cpu.h"

_Thread_local A64VirThreadState a64_vir_thread_state_instance;

/* The callbacks of the shared driver (codegen/vir/lowering-driver.h) */

static void vl_target_block_begin(void *ctx, uint32_t b)
{
    auto *L = static_cast<A64VirContext *>(ctx);
    const vir::AllocOut *o = L->allocation;

    L->flag_condition = -1, L->zero_test_register = -1, L->test_bit = -1;
    L->chain_high = 0;
    L->carry_value = VIR_BLOCK_NONE;
    L->folded_low = L->folded_high = 0;
    L->pointer_value = 0, L->index_value = 0,
    L->chain_consumer = VIR_BLOCK_NONE;
    L->edit_first = o->block_offsets[L->function->block_count + 1 + b],
    L->edit_end = o->block_offsets[L->function->block_count + 2 + b];
    L->edit_next = L->edit_first;
    L->edge_branch_count = 0;
    L->skip = 0;
}

/* the label defined by the layout loop: the prologue's nop, and what the code at it may do */
static void vl_target_block_enter(void *ctx, uint32_t b)
{
    auto *L = static_cast<A64VirContext *>(ctx);

    if (b == L->save_point)
        a64_record_emit(L->context, A64OpNop)->condition = A64NopPrologue;
    L->is_before_save_point =
        L->save_point != VIR_BLOCK_NONE &&
        !vir::block_dominates(L->function, L->save_point, b);
    L->at = b;
    L->fallok = true;
}

static void vl_target_instruction(void *ctx, uint32_t b, uint32_t i,
                                  const uint8_t *opr, uint32_t nopr,
                                  uint8_t res)
{
    auto *L = static_cast<A64VirContext *>(ctx);
    CodegenContext *e = L->context;

    (void)opr; /* (the driver filled L->ov and L->opr) */
    L->operand_count = nopr;
    if (L->flag_condition >= 0 && L->flag_value != L->function->insns[i].a &&
        !(i > L->folded_low && i < L->folded_high))
        L->flag_condition = -1;
    if (!e->is_reachable)
        a64_label_define_forced(
            e, a64_label_new(e)); /* (code after a trap: never reached) */
    a64_vir_insn_lower(L, b, i, res);
}

static void vl_target_result_spill(void *ctx, uint8_t res, uint32_t slot)
{
    a64_vir_register_spill(static_cast<A64VirContext *>(ctx), res, slot, RX16);
}

static void vl_target_edit(void *ctx, const vir::Edit *x)
{
    vl_edit(static_cast<A64VirContext *>(ctx), x);
}

static void vl_target_edge_moves(void *ctx, uint32_t g)
{
    a64_vir_edge_moves_emit(static_cast<A64VirContext *>(ctx), g);
}

static void vl_target_label(void *ctx, uint32_t label)
{
    a64_label_define_forced((static_cast<A64VirContext *>(ctx))->context,
                            label);
}

/* the block's branches' edges with moves: a small block each after it (a label, the moves, a jump) */
static void vl_target_block_end(void *ctx, uint32_t b)
{
    auto *L = static_cast<A64VirContext *>(ctx);

    if (L->context->is_reachable)
        a64_vir_fail(L, VIRBUILD_FAILURE(lowering_block_without_terminator));
    if (L->edge_branch_count) { /* (a copy in a64_vir_goto_emit reuses L->tr) */
        uint32_t n = L->edge_branch_count;
        struct {
            uint32_t l, e, to;
        } *tr = VALLOCA(__typeof__(*tr), n);

        memcpy(tr, L->edge_branches, n * sizeof *tr);
        L->edge_branch_count = 0;
        bool fo = L->fallok;

        for (uint32_t t = 0; t < n; t++) {
            virbuild_lower_edge_block(&L->drv, tr[t].l, tr[t].e);
            L->fallok = fo && t == n - 1;
            L->drv.mark_depth++; /* (a copy here marks nothing) */
            a64_vir_goto_emit(L, b, a64_vir_block_chase(L, tr[t].to));
            L->drv.mark_depth--;
        }
        L->fallok = fo;
    }
    L->edge_branch_count = 0;
}

static void vl_target_body_begin(void *ctx)
{
    a64_vir_callee_saved_float_save(static_cast<A64VirContext *>(ctx), false,
                                    RX16);
}

static void vl_target_after_blocks(void *ctx)
{
    auto *L = static_cast<A64VirContext *>(ctx);

    for (uint32_t b = 0;
         b < L->function->block_count && L->save_point != VIR_BLOCK_NONE; b++)
        if (a64_vir_thread_state_instance.epilogue_labels
                [b]) { /* a return in front of the save point, for the code behind it */
            a64_label_define_forced(
                L->context, a64_vir_thread_state_instance.epilogue_labels[b]);
            L->is_before_save_point = false;
            L->at = b;
            L->fallok = false;
            virbuild_lower_block(&L->drv, b);
        }
    /* labels whose address is taken with no goto * in the function: nothing jumps to them,
       so each name is a brk behind the blocks, apart from the others (as distinct addresses) */
    const VirbuildContext *V = L->context->vir_builder;
    if (V->indirect_dispatch == VIRBUILD_BLOCK_NONE)
        for (uint32_t k = 0; k < V->indirect_count; k++) {
            CodegenContext *e = L->context;
            uint32_t entry = a64_label_new(e);

            e->label_reference_counts[entry] |= CODEGEN_LABEL_EXTERNAL;
            a64_label_define_forced(e, entry);
            A64Record *r = a64_record_emit(e, A64OpRaw);
            r->offset = static_cast<int32_t>(e->raw.n);
            codegen_reference_name_append(e->compile_context, &e->raw,
                                          V->indirect_targets[k].reference);
            common::vtext_char_append(&e->raw, ':');
            r->reference = static_cast<uint32_t>(e->raw.n) -
                           static_cast<uint32_t>(r->offset);
            a64_record_emit(e, A64OpBrk)->immediate = 1;
            e->is_reachable = false;
        }
}

static __attribute__((noreturn)) void vl_target_fail(void *ctx, const char *why)
{
    a64_vir_fail(static_cast<A64VirContext *>(ctx), why);
}

static void vl_target_order_adjust(void *ctx);

static const VirbuildLoweringTarget vl_lowering_target = {
    .block_begin = vl_target_block_begin,
    .block_enter = vl_target_block_enter,
    .instruction = vl_target_instruction,
    .result_spill = vl_target_result_spill,
    .edit = vl_target_edit,
    .edge_moves = vl_target_edge_moves,
    .label = vl_target_label,
    .block_end = vl_target_block_end,
    .order_adjust = vl_target_order_adjust,
    .body_begin = vl_target_body_begin,
    .after_blocks = vl_target_after_blocks,
    .fail = vl_target_fail,
    /* unresolved differences from x86-64 (Q-VIRB-02) */
    .params_in_loop = false,
    .edits_at_block_end = false,
    .skip_multi_operands = true,
};

/*
 * The layout (L->ord): VIR's block order, except that a loop whose header is a test (a
 * `brif` after a few plain instructions: a while or for loop) has the header after its
 * last block when that block ends in a `br` to it.  The latch then falls into the test and
 * the test's branch goes back to the body: one branch a round instead of two.  The edges
 * into the loop get a copy of the test (a64_vir_goto_emit), not a jump to it: with the jump,
 * speedtest1 ran more instructions than without the rotation (short loops).  a64_vir_thread_state_instance.hl[b] is
 * the loop of a header placed so, else VIR_BLOCK_NONE.  -fno-rotate-loops: VIR's order.  The driver
 * makes that layout; this puts the blocks in front of the save point first.
 */
static void vl_target_order_adjust(void *ctx)
{
    auto *L = static_cast<A64VirContext *>(ctx);
    const vir::Function *f = L->function;
    uint32_t n = f->block_count;

    if (L->save_point != VIR_BLOCK_NONE) {
        /* the blocks in front of the save point first, then it and what it dominates:
		 * the prologue stands between them (a64_vir_thread_state_instance.path: scratch here) */
        uint32_t np = 0, nq = 0, *q = a64_vir_thread_state_instance.path;

        for (auto entry : common::vspan(L->order, n))
            if (vir::block_dominates(f, L->save_point, entry))
                q[nq++] = entry;
            else
                L->order[np++] = entry;
        memcpy(&L->order[np], q, static_cast<size_t>(nq) * sizeof *q);
        if (a64_vir_block_is_skipped(L, L->save_point) ||
            L->order[np] != L->save_point)
            L->save_point =
                VIR_BLOCK_NONE; /* (never the case in dominator order; the order stays) */
        /* from behind the save point back in front of it only to a block that is a return */
        for (uint32_t p = np; p < n && L->save_point != VIR_BLOCK_NONE; p++) {
            vir::Insn t = f->insns[f->blocks[L->order[p]].first +
                                   f->blocks[L->order[p]].insn_count - 1];
            vir::OperandIterator it;
            uint32_t *x;

            vir::operand_iterator_init(&it, VUNCONST(vir::Function *, f), &t,
                                       true);
            while (L->save_point != VIR_BLOCK_NONE &&
                   (x = vir::operand_iterator_next(&it))) {
                const vir::Block *k = &f->blocks[a64_vir_block_chase(L, *x)];

                if (!vir::block_dominates(f, L->save_point,
                                          a64_vir_block_chase(L, *x)) &&
                    ((k->flags & vir::VirBlockFlagAddr) ||
                     k->insn_count - k->parameter_count != 1 ||
                     f->insns[k->first + k->insn_count - 1].op != vir::Op::Ret))
                    L->save_point = VIR_BLOCK_NONE;
            }
        }
    }
    for (uint32_t p = 0; p < n; p++)
        L->order_positions[L->order[p]] = p;
}

namespace
{
/* -g (PLAN-debuginfo D5d): a mark at the next record */
void a64_vir_debug_mark(CodegenContext *e, uint32_t id)
{
    codegen::debug_mark_add(e, e->record_count, id);
}
} // namespace

namespace
{
/* a register byte's DWARF number: x0-x30 0-30, v0-v31 64-95 */
int a64_vir_dwarf_register(uint8_t r)
{
    if (a64_vir_register_is_float(r))
        return 64 + a64_vir_vector_register(r);
    return a64_vir_general_register(r);
}
} // namespace

VPRIV void a64_vir_function_body_lower(A64VirContext *L)
{
    virbuild_lower_body(&L->drv);
}

/* does a vector live across a call?  (A call keeps only the low half of v8-v15: such a function
 * is not offered them.)  Liveness of the vector values alone, a bit each */
static bool a64_vir_vectors_cross_call(vir::Function *f)
{
    uint32_t nv = 0, W, *ix;
    uint64_t *in, *out, *live;
    bool calls = false, hit = false;

    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = f->blocks[b].first;
             i < f->blocks[b].first + f->blocks[b].insn_count; i++) {
            nv += vir::type_is_vector(f->insns[i].type);
            calls |= vir::op_is_call(f->insns[i].op) ||
                     ((f->insns[i].op == vir::Op::Memcpy ||
                       f->insns[i].op == vir::Op::Memset) &&
                      a64_vir_insn_is_big_memory(f, &f->insns[i]));
        }
    if (!nv || !calls)
        return false;
    W = (nv + 63) / 64;
    ix = static_cast<uint32_t *>(
        malloc(static_cast<size_t>(f->insn_count) * sizeof *ix));
    in = static_cast<uint64_t *>(
        calloc(static_cast<size_t>(2 * f->block_count + 1) * W, sizeof *in));
    if (!ix || !in) {
        free(ix), free(in);
        return true;
    }
    out = in + static_cast<size_t>(f->block_count) * W,
    live = out + static_cast<size_t>(f->block_count) * W;
    nv = 0;
    for (uint32_t i = 0; i < f->insn_count; i++)
        ix[i] = vir::type_is_vector(f->insns[i].type) ? nv++ : UINT32_MAX;
    for (int pass = 0, ch = 1; ch || pass < 2;
         pass +=
         !ch) { /* to a fixed point, then once more to look at the calls */
        ch = 0;
        for (uint32_t b = f->block_count; b-- > 0;) {
            const vir::Block *k = &f->blocks[b];
            vir::Insn t = f->insns[k->first + k->insn_count - 1];
            vir::OperandIterator it;
            uint32_t *p;

            memset(live, 0, W * sizeof *live);
            vir::operand_iterator_init(&it, f, &t, true);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < f->block_count)
                    for (uint32_t w = 0; w < W; w++)
                        live[w] |= in[static_cast<size_t>(*p) * W + w];
            for (uint32_t w = 0; w < W; w++)
                if (out[static_cast<size_t>(b) * W + w] != live[w])
                    out[static_cast<size_t>(b) * W + w] = live[w], ch = 1;
            for (uint32_t i = k->first + k->insn_count; i-- > k->first;) {
                vir::Insn x = f->insns[i];

                if (ix[i] != UINT32_MAX)
                    live[ix[i] / 64] &= ~(1ull << (ix[i] & 63));
                if (pass && (vir::op_is_call(x.op) || x.op == vir::Op::Memcpy ||
                             x.op == vir::Op::Memset))
                    for (auto entry : common::vspan(live, W))
                        hit |= entry != 0;
                vir::operand_iterator_init(&it, f, &x, false);
                while ((p = vir::operand_iterator_next(&it)))
                    if (*p < f->insn_count && ix[*p] != UINT32_MAX)
                        live[ix[*p] / 64] |= 1ull << (ix[*p] & 63);
            }
            for (uint32_t w = 0; w < W; w++)
                if (in[static_cast<size_t>(b) * W + w] != live[w])
                    in[static_cast<size_t>(b) * W + w] = live[w], ch = 1;
        }
        if (pass && !ch)
            break;
    }
    free(ix), free(in);
    return hit;
}

/* lower V->f (allocated in V->ao) for function s; false: why in *why, nothing emitted */
VPRIV bool a64_vir_function_lower(CodegenContext *e, uint32_t s,
                                  const char **why)
{
    VirbuildContext *V = e->vir_builder;
    vir::Function *f = &V->f;
    vir::TargetRegisters regs;
    bool returns_twice = false;
    A64VirContext L = {.context = nullptr};
    cc::Context *c = e->compile_context;
    const cc::Ctype *ft = T(c, c->syms[s].ty);

    *why = nullptr;
    /* Keep the allocation policy the same with and without CFI at -O0 and
     * -O1. The unwinder cannot yet describe saved d registers. */
    a64_vir_registers_describe(&regs, CODEGEN_IS_DARWIN(c),
                               e->unit->options->opt >= 2 &&
                                   !e->unit->options->cfi &&
                                   !a64_vir_vectors_cross_call(f));
    /* an over-aligned slot in a frame that sp moves in (a VLA, alloca) is
       addressed from x28, which the allocation then leaves alone */
    bool over_aligned = false, moves_sp = false;
    for (uint32_t k = 0; k < f->slot_count; k++)
        over_aligned = over_aligned || f->slot[k].align > 16;
    for (uint32_t k = f->constant_count; k < f->insn_count; k++)
        moves_sp = moves_sp || f->insns[k].op == vir::Op::Alloca ||
                   f->insns[k].op == vir::Op::Stackrestore;
    if (over_aligned && moves_sp)
        regs.alloc[0] &= ~(1ull << A64_REGISTER_FRAME_BASE);
    if (!vir::loops_build(f, &V->loops)) {
        *why = VIRBUILD_FAILURE(loop_analysis);
        return false;
    }
    /* i2p and p2i are copies here: their users read the operand (a load's address an add,
	 * to fold), and they go unemitted */
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = f->blocks[b].first;
             i < f->blocks[b].first + f->blocks[b].insn_count; i++) {
            vir::OperandIterator it;
            uint32_t *p;

            vir::operand_iterator_init(&it, f, &f->insns[i], false);
            while ((p = vir::operand_iterator_next(&it)))
                while (f->insns[*p].op == vir::Op::I2p ||
                       f->insns[*p].op == vir::Op::P2i)
                    *p = f->insns[*p].a;
        }
    /* shrink-wrapping (SPEC-vir.md 15.12): the allocator is told which calls will be sibling
	 * calls, which need no frame.  Not with unwind tables (the rows would have to follow the
	 * prologue into the body).  -fno-shrink-wrap: off */
    {
        vir::AllocOptions ao = {.pool = 0};

        /* a returns-twice call (libc setjmp) or __builtin_setjmp resumes
           after its ordinary live range: no spill slot is shared, as x86-64's
           lowering does and the allocation checker requires */
        for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
            if (f->insns[i].op == vir::Op::Setjmp)
                returns_twice = true;
            if (f->insns[i].op == vir::Op::Call &&
                virbuild_call_returns_twice(e, &f->insns[f->insns[i].a]))
                returns_twice = true;
        }
        ao.private_spills = returns_twice;

        L.context = e, L.function = f;
        a64_vir_thread_state_instance.low32 =
            static_cast<uint8_t *>(common::vector_reserve(
                a64_vir_thread_state_instance.low32,
                &a64_vir_thread_state_instance.low32_capacity,
                f->insn_count + 1, 1));
        a64_vir_thread_state_instance.needs_fallthrough =
            static_cast<uint8_t *>(common::vector_reserve(
                a64_vir_thread_state_instance.needs_fallthrough,
                &a64_vir_thread_state_instance.fallthrough_capacity,
                f->insn_count + 1, 1));
        L.ret32 = KIND(c, ft->base) != cc::AstTypeVoid &&
                  codegen_type_is_integer(c, ft->base) &&
                  codegen_type_size(c, ft->base) == 4;
        L.tail =
            !(ft->flags & cc::AstTypeFlagVariadic) && em_tail_caller_ok(e, s) &&
            !virbuild_tail_call_reason(
                e, f,
                static_cast<uint8_t *>(memset(
                    a64_vir_thread_state_instance.low32, 0, f->insn_count)));
        /* (a variadic function's save areas are stored at the entry, in the frame) */
        bool variadic_saves =
            (ft->flags & cc::AstTypeFlagVariadic) && !CODEGEN_IS_DARWIN(c);
        if (e->unit->options->optimize.shrink_wrap &&
            !e->unit->cleanups_disabled && !variadic_saves &&
            !(e->unit->options->cfi && !CODEGEN_IS_DARWIN(c))) {
            memset(a64_vir_thread_state_instance.needs_fallthrough, 0,
                   f->insn_count);
            for (uint32_t b = 0; b < f->block_count; b++)
                for (uint32_t i = f->blocks[b].first;
                     i < f->blocks[b].first + f->blocks[b].insn_count; i++)
                    if (f->insns[i].op == vir::Op::Call) {
                        a64_vir_thread_state_instance.needs_fallthrough[i] =
                            (f->insns[i].flags &
                             vir::VirInsnFlagCallMusttail) ||
                            (L.tail &&
                             a64_vir_call_is_sibling_candidate(&L, b, i));
                    }
            ao.shrink = true;
            ao.no_frame = a64_vir_thread_state_instance.needs_fallthrough;
        }
        if (!vir::alloc(f, &V->loops, &regs, &ao, &V->allocation)) {
            *why = VIRBUILD_FAILURE(allocation_failed);
            snprintf(V->failure_detail, sizeof V->failure_detail, "%s",
                     V->allocation.error_message);
            return false;
        }
        L.save_point = ao.shrink ? V->allocation.save_point : VIR_BLOCK_NONE;
    }
    if (e->unit->options->vir_aid.check) {
        common::Buffer msg = {.p = nullptr};
        uint32_t n =
            vir::alloc_check(f, &regs, &V->allocation, &msg, returns_twice);

        if (n) {
            const char *selected;
            if (msg.p) {
                selected = static_cast<char *>(msg.p);
            } else {
                selected = "";
            }
            fprintf(stderr, "vir: allocation check: %u failures\n%.*s", n,
                    static_cast<int>(msg.n), selected);
            free(msg.p);
            *why = VIRBUILD_FAILURE(allocation_check_failed);
            return false;
        }
        free(msg.p);
    }
    codegen::debug_locations_build(e, f, &regs);
    L.context = e, L.function = f, L.allocation = &V->allocation;
    a64_vir_thread_state_instance.slot_offsets =
        static_cast<int64_t *>(common::vector_reserve(
            a64_vir_thread_state_instance.slot_offsets,
            &a64_vir_thread_state_instance.slot_offset_capacity,
            f->slot_count + 1, sizeof(int64_t)));
    a64_vir_thread_state_instance.spill_offsets =
        static_cast<int64_t *>(common::vector_reserve(
            a64_vir_thread_state_instance.spill_offsets,
            &a64_vir_thread_state_instance.spill_offset_capacity,
            V->allocation.spill_count + 1, sizeof(int64_t)));
    a64_vir_thread_state_instance.labels = static_cast<uint32_t *>(
        common::vector_reserve(a64_vir_thread_state_instance.labels,
                               &a64_vir_thread_state_instance.label_capacity,
                               f->block_count + 1, sizeof(uint32_t)));
    a64_vir_thread_state_instance.uses = static_cast<uint8_t *>(
        common::vector_reserve(a64_vir_thread_state_instance.uses,
                               &a64_vir_thread_state_instance.uses_capacity,
                               f->insn_count + 1, 1));
    a64_vir_thread_state_instance.low32 = static_cast<uint8_t *>(
        common::vector_reserve(a64_vir_thread_state_instance.low32,
                               &a64_vir_thread_state_instance.low32_capacity,
                               f->insn_count + 1, 1));
    a64_vir_thread_state_instance.chases = static_cast<uint32_t *>(
        common::vector_reserve(a64_vir_thread_state_instance.chases,
                               &a64_vir_thread_state_instance.chase_capacity,
                               f->block_count + 1, sizeof(uint32_t)));
    a64_vir_thread_state_instance.path = static_cast<uint32_t *>(
        common::vector_reserve(a64_vir_thread_state_instance.path,
                               &a64_vir_thread_state_instance.path_capacity,
                               f->block_count + 1, sizeof(uint32_t)));
    L.slot_offsets = a64_vir_thread_state_instance.slot_offsets,
    L.spill_offsets = a64_vir_thread_state_instance.spill_offsets,
    L.labels = a64_vir_thread_state_instance.labels,
    L.uses = a64_vir_thread_state_instance.uses,
    L.low32 = a64_vir_thread_state_instance.low32;
    L.chases = a64_vir_thread_state_instance.chases;
    a64_vir_thread_state_instance.order = static_cast<uint32_t *>(
        common::vector_reserve(a64_vir_thread_state_instance.order,
                               &a64_vir_thread_state_instance.order_capacity,
                               f->block_count + 1, sizeof(uint32_t)));
    a64_vir_thread_state_instance.order_positions =
        static_cast<uint32_t *>(common::vector_reserve(
            a64_vir_thread_state_instance.order_positions,
            &a64_vir_thread_state_instance.order_position_capacity,
            f->block_count + 1, sizeof(uint32_t)));
    a64_vir_thread_state_instance.head_labels =
        static_cast<uint32_t *>(common::vector_reserve(
            a64_vir_thread_state_instance.head_labels,
            &a64_vir_thread_state_instance.head_label_capacity,
            f->block_count + 1, sizeof(uint32_t)));
    a64_vir_thread_state_instance.epilogue_labels =
        static_cast<uint32_t *>(common::vector_reserve(
            a64_vir_thread_state_instance.epilogue_labels,
            &a64_vir_thread_state_instance.epilogue_label_capacity,
            f->block_count + 1, sizeof(uint32_t)));
    memset(a64_vir_thread_state_instance.epilogue_labels, 0,
           static_cast<size_t>(f->block_count + 1) * sizeof(uint32_t));
    L.order = a64_vir_thread_state_instance.order,
    L.order_positions = a64_vir_thread_state_instance.order_positions,
    L.loops = &V->loops;
    L.drv = VCC_LITERAL(
        VirbuildLowering, .target = &vl_lowering_target, .ctx = &L, .f = f,
        .o = L.allocation, .lp = L.loops, .order = L.order,
        .position = L.order_positions,
        .rotation = a64_vir_thread_state_instance.head_labels,
        .chase = L.chases, .path = a64_vir_thread_state_instance.path,
        .block_label = L.labels, .optimize = !e->unit->cleanups_disabled,
        .rotate = e->unit->options->optimize.rotate_loops,
        .operand_value = L.operand_values, .operand_reg = L.operand_registers,
        .max_operands = A64_VIR_OPERAND_MAX, .skip_at = &L.skip,
        .row = e->unit->options->debug ? codegen_debug_row_add : NULL,
        .row_e = e, );
    codegen::debug_points_lower(e, &L.drv, a64_vir_debug_mark,
                                &e->record_count);
    L.drv.low32 = L.low32;
    L.ret32 = KIND(c, ft->base) != cc::AstTypeVoid &&
              codegen_type_is_integer(c, ft->base) &&
              codegen_type_size(c, ft->base) == 4;
    L.tail = !(ft->flags & cc::AstTypeFlagVariadic) &&
             em_tail_caller_ok(e, s) &&
             !virbuild_tail_call_reason(
                 e, f,
                 static_cast<uint8_t *>(
                     memset(a64_vir_thread_state_instance.low32, 0,
                            f->insn_count))); /* (scratch until filled) */
    vir::uses_count(f, L.uses);
    vir::demand_low32_compute(f, L.ret32, L.low32);

    /* Keep result tables queued by the VIR walker: end_function emits them. */
    /* the emitter's per-function state, as emit_function1 sets it */
    e->record_count = 0;
    e->debug_row_count = 0;
    e->raw.n = 0;
    e->label_count = 0;
    e->frame_offset = e->frame_maximum = e->outgoing_argument_bytes_max =
        e->compound_literal_top = 0;
    e->slot_allocation_count = e->live_slot_count = 0;
    e->frame_alignment = 16, e->temporaries_reserved = 0, e->vla_size_count = 0;
    e->dynamic_frame = e->has_calls = false;
    e->temporaries_in_use = 0;
    e->callee_saved_used = 0;
    e->saves_d8_d15 = e->saves_x29 = false;
    e->loop_count = e->cleanup_count = 0;
    /* exceptions: the call sites and landing pads of the table (arch/a64/codegen/eh.cpp) */
    e->eh_site_count = e->eh_node_count = e->eh_terminate_pad = 0;
    memset(&e->eh_lsda, 0, sizeof e->eh_lsda);
    e->eh_in_pads = false;
    e->eh_cleanup_limit = INT32_MAX;
    e->eh_function = (f->flags & vir::VirFunctionFlagEh) &&
                     e->unit->options->cfi && !CODEGEN_IS_DARWIN(c);
    if ((f->flags & vir::VirFunctionFlagEh) && !e->eh_function)
        a64_vir_fail(&L, VIRBUILD_FAILURE(exceptions_lowering));
    e->case_count = 0;
    e->jump_table_count = e->jump_table_label_count = 0;
    e->is_reachable = true;
    e->top_symbol = s;
    e->asm_statement_count = 0;
    e->inline_depth = 0;
    e->is_variadic = (ft->flags & cc::AstTypeFlagVariadic) != 0;
    e->local_register_candidate_count = 0;
    e->function_instance = nullptr;
    e->vir_failure_reason = nullptr;
    e->vir_try = true; /* efatal, eerror: back here */
    switch (_setjmp(e->bail_jump)) {
    case 0:
        break;
    default:
        *why = e->vir_failure_reason ? e->vir_failure_reason
                                     : VIRBUILD_FAILURE(lowering_failed);
        e->vir_try = false;
        return false;
    }
    /* -fstack-protector*: whether the builder's walk asked for a canary (walk_local_slot_t:
       arrays, aggregates, address-taken locals, alloca; every function under -all); its slot
       first, above every local, the guard stored at the entry and checked at each return */
    e->returns_in_register = false;
    for (uint32_t i = 1; i < L.function->insn_count; i++)
        if (L.function->insns[i].op == vir::Op::Ret &&
            L.function->extra[L.function->insns[i].c])
            e->returns_in_register = true;
    e->canary_needed = e->unit->options->sprot && e->walk_state->canary &&
                       e->walk_state->stack_pointer_needed;
    if (e->canary_needed) {
        e->canary_slot = a64_frame_slot_allocate(e, 8, 8);
        codegen::a64_canary_store_emit(e);
    }
    /* __builtin_setjmp: a longjmp back leaves x19-x28 and d8-d15 as the code between had them,
       so the function keeps the caller's in its frame */
    for (uint32_t k = f->constant_count; k < f->insn_count; k++)
        if (f->insns[k].op == vir::Op::Setjmp) {
            V->allocation.callee[0] |= (1ull << 29) - (1ull << 19);
            V->allocation.callee[1] |= 0xff00;
        }
    /* alloca, VLAs: sp moves, so the frame is addressed from x29 (a64_function_finish) */
    for (uint32_t k = f->constant_count; k < f->insn_count; k++)
        if (f->insns[k].op == vir::Op::Alloca ||
            f->insns[k].op == vir::Op::Stackrestore)
            e->dynamic_frame = true;
    /* over-aligned slots: the prologue realigns sp (a64_function_finish); with sp moving too
       the realigned frame's base is x28, which the allocation must have left alone */
    for (uint32_t k = 0; k < f->slot_count; k++)
        if (f->slot[k].align > 16 && e->dynamic_frame &&
            (V->allocation.callee[0] >> A64_REGISTER_FRAME_BASE & 1))
            a64_vir_fail(&L, VIRBUILD_FAILURE(over_aligned_slot));
    codegen::virbuild_slots_place(e, f, L.slot_offsets,
                                  a64_frame_slot_allocate);
    virbuild_debug_locals_place(e, L.slot_offsets);
    /* spill slots, the largest first (no padding between them) */
    for (uint32_t want = 64; want >= 4; want >>= 1)
        for (uint32_t k = 0; k < V->allocation.spill_count; k++)
            if (V->allocation.slot_sizes[k] == want)
                L.spill_offsets[k] = a64_frame_slot_allocate(e, want, want);
    /* an asm's clobbers of d8-d15 (lower-asm.cpp): the prologue saves q8-q15,
       with their unwind rules (a64_function_finish) */
    std::array<uint64_t, 2> asm_clobbers = {0, 0}; /* (integer, float) */
    for (const auto &in : common::vspan(f->insns, f->insn_count))
        if (in.op == vir::Op::Asm || in.op == vir::Op::Asmgoto) {
            uint32_t at = in.b + 2 + f->extra[in.b] + 2 * f->extra[in.b + 1];

            asm_clobbers[0] |= f->extra[at];
            asm_clobbers[1] |= f->extra[at + 1];
        }
    if (asm_clobbers[1] & 0xff00u)
        e->saves_d8_d15 = true;
    /* fp (clang's rule): kept only where the function needs no frame record
       (no call, nothing addressed from x29), which then saves it with the
       callee-saved registers, addressed from sp; else the function falls
       back */
    bool clobbers_fp = asm_clobbers[0] >> 29 & 1;
    /* (a function that calls has a frame record: the asm keeps x29 on the
       stack around its text, so the record stays valid) */
    L.fp_kept_on_stack = false;
    for (const auto &in : common::vspan(f->insns, f->insn_count))
        if (clobbers_fp && vir::op_is_call(in.op))
            L.fp_kept_on_stack = true;
    if (L.fp_kept_on_stack)
        clobbers_fp = false;
    for (int r = 8; r < 16; r++)
        if (V->allocation.callee[1] >> r & 1)
            L.callee_saved_float_offsets[r - 8] =
                a64_frame_slot_allocate(e, 8, 8);
    for (uint32_t b = 0; b < f->block_count; b++) {
        L.labels[b] = a64_label_new(e);
        /* a landing pad: entered by the unwinder, kept by the record passes */
        if (f->blocks[b].flags & vir::VirBlockFlagLpad)
            e->label_reference_counts[L.labels[b]] |= CODEGEN_LABEL_EXTERNAL;
    }
    L.return_label = a64_label_new(e);
    /* the register save areas only for a va_start to point into (clang saves nothing in a
       variadic function without one) */
    bool starts_va_list = false;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++)
        starts_va_list |= f->insns[v].op == vir::Op::VaStart;
    if (e->is_variadic && !CODEGEN_IS_DARWIN(c) && starts_va_list)
        a64::vir_variadic_save_areas_store(&L);
    a64_vir_function_body_lower(&L);
    codegen::debug_ranges_make(e, f, L.slot_offsets, L.spill_offsets,
                               a64_vir_dwarf_register);
    a64_label_define_forced(e, L.return_label);
    if (L.frame_is_at_risk &&
        e->frame_maximum + e->outgoing_argument_bytes_max + 128 > 4000)
        a64_vir_fail(&L, VIRBUILD_FAILURE(large_frame_scratch));
    for (int r = 19; r <= 28; r++)
        if (V->allocation.callee[0] >> r & 1)
            e->callee_saved_used |= 1u << r;
    if (clobbers_fp && (e->dynamic_frame || e->frame_alignment > 16 ||
                        e->outgoing_argument_bytes_max ||
                        e->frame_maximum + 8 * 12 + 16 > 480))
        a64_vir_fail(&L, VIRBUILD_FAILURE(inline_assembly));
    e->saves_x29 = clobbers_fp;
    a64_function_finish(e, s);
    e->vir_try = false;
    return true;
}
