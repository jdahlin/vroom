/* The function as the walker builds it, straight in VIR: instructions, constants, blocks and
   terminators (PLAN-vir.md V2). */
#include "port/jump.h"
#include "common/attributes.h"
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "vir/edit.h"
#include "builder.h"
namespace codegen
{

VPRIV VirbuildContext *virbuild_context_get(CodegenContext *e)
{
    if (!e->vir_builder) {
        e->vir_builder =
            static_cast<VirbuildContext *>(calloc(1, sizeof(VirbuildContext)));
        if (!e->vir_builder)
            common::out_of_memory();
    }
    return e->vir_builder;
}

VPRIV VNORETURN VCOLD void virbuild_fail(CodegenContext *e, const char *why)
{
    if (!e->vir_failure_reason)
        e->vir_failure_reason = why;
    VLONGJMP(e->bail_jump, 1);
}

/* Each request invalidates earlier views into this worker's scratch storage. */
VPRIV void *virbuild_pass_scratch_get(CodegenContext *e, uint64_t bytes)
{
    void *buf = nullptr;
    if (bytes <= SIZE_MAX) {
        buf = common::vscratch_get(&e->vir_builder->pass_scratch,
                                   static_cast<size_t>(bytes));
    } else {
        buf = nullptr;
    }
    if (!buf)
        virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
    return buf;
}

/* a new function in V->f; a walker block is a VIR block from the start */
VPRIV void virbuild_function_start(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;
    cc::Context *c = e->compile_context;
    uint32_t flags = 0;
    uint32_t symbol = e->walk_state->function_symbol;

    if (T(c, SymbolInfo::of(c, symbol, false).type)->flags &
        cc::AstTypeFlagVariadic)
        flags = vir::VirFunctionFlagVariadic;
    if (codegen_body_flags(c, symbol) & cc::AstBodyFlagFenvAccess)
        flags |= vir::VirFunctionFlagFenv;
    /* (a failure's longjmp can leave the last function's) */
    context->editor = nullptr;
    vir::Target target = vir::Target::A64Linux;
    if (CODEGEN_IS_X64(c))
        target = vir::Target::X8664linux;
    else if (CODEGEN_IS_DARWIN(c))
        target = vir::Target::A64Darwin;
    vir::function_begin(&context->f, target,
                        CODEGEN_REFERENCE_MAKE(CodegenReferenceSymbol, symbol),
                        flags);
}

/* an instruction at the end of block b.  The walker appends to one block after the other; a
   block's range holds the constants made meanwhile, which canon moves out */
VPRIV uint32_t virbuild_block_insn_append(CodegenContext *e, uint32_t b,
                                          vir::Op op, vir::Type ty, uint32_t fl,
                                          uint32_t a, uint32_t bb, uint32_t c)
{
    VirbuildContext *context = e->vir_builder;
    vir::Function *f = &context->f;

    if (context->editor) /* (a join's store, into a finished block) */
        return context->editor->insert({.op = op,
                                        .type = ty,
                                        .flags = static_cast<uint16_t>(fl),
                                        .a = a,
                                        .b = bb,
                                        .c = c},
                                       context->edit_at);
    vir::location_add(f,
                      codegen::debug_location_encode(e, e->current_location));
    /* (insn_add counts an instruction into the last block) */
    vir::Block &last = f->blocks[f->block_count - 1];
    uint32_t count = last.insn_count;
    uint32_t v = vir::insn_add(f, op, ty, fl, a, bb, c);

    last.insn_count = count;
    if (!v)
        virbuild_fail(e, VIRBUILD_FAILURE(build_failed));
    vir::Block &k = f->blocks[b];

    if (k.first != VIRBUILD_BLOCK_NONE && k.insn_count) {
        uint32_t l = k.first + k.insn_count - 1;

        for (uint32_t x = l + 1; x < v; x++)
            if (!vir::opcode_is_constant(f->insns[x].op))
                VBUG("the walker went back to a block");
        if (vir::opcode_is_terminator(f->insns[l].op))
            VBUG("an instruction after a block's terminator");
    }
    if (k.first == VIRBUILD_BLOCK_NONE)
        k.first = v;
    k.insn_count = v - k.first + 1;
    return v;
}

VPRIV uint32_t virbuild_insn_append(CodegenContext *e, vir::Op op, vir::Type ty,
                                    uint32_t fl, uint32_t a, uint32_t b,
                                    uint32_t c)
{
    return virbuild_block_insn_append(e, e->vir_builder->current_block, op, ty,
                                      fl, a, b, c);
}

/* the VIR slot of walker slot s, made at its first address */
static uint32_t virbuild_slot_final(CodegenContext *e, uint32_t s)
{
    VirbuildContext *context = e->vir_builder;
    VirbuildSlot &k = context->slots[s];

    if (k.final_slot == VIRBUILD_BLOCK_NONE) {
        uint32_t flags = 0;

        if (k.is_pinned)
            flags = vir::VirSlotFlagPinned;
        k.final_slot =
            vir::slot_add(&context->f, k.size, k.align, flags, k.off);
        if (k.final_slot == VIRBUILD_BLOCK_NONE)
            virbuild_fail(e, VIRBUILD_FAILURE(build_failed));
        context->slot_of = static_cast<uint32_t *>(
            common::vector_reserve(context->slot_of, &context->slot_of_capacity,
                                   k.final_slot + 1, sizeof *context->slot_of));
        context->slot_of[k.final_slot] = s;
    }
    return k.final_slot;
}

VPRIV void virbuild_slots_note(CodegenContext *e, uint32_t first)
{
    VirbuildContext *context = e->vir_builder;

    context->slot_of = static_cast<uint32_t *>(common::vector_reserve(
        context->slot_of, &context->slot_of_capacity, context->f.slot_count + 1,
        sizeof *context->slot_of));
    for (uint32_t s = first; s < context->f.slot_count; s++)
        context->slot_of[s] = VIRBUILD_BLOCK_NONE;
}

/* (a Slotaddr's a: the walker's slot here, the VIR slot in the constant) */
VPRIV uint32_t virbuild_constant_make(CodegenContext *e, vir::Op op,
                                      vir::Type ty, uint32_t a, uint32_t b,
                                      uint32_t c)
{
    VirbuildContext *context = e->vir_builder;
    vir::Function *f = &context->f;

    if (op == vir::Op::Slotaddr) {
        uint64_t size = context->slots[a].size;
        auto offset = static_cast<int64_t>(static_cast<uint64_t>(b) |
                                           static_cast<uint64_t>(c) << 32);
        /* an offset far outside the slot (arr[0xdeadbeefbeefdead] on a path never taken,
           folded by the simplifier) is undefined to compute, and no lowering places it
           (x86-64 refused the function at -O2: vcc/slot_offset_out_of_range.c): the slot's
           own address stands for it.  An offset inside the slot, up to one past its end,
           is kept however large the slot */
        bool inside = offset >= 0 && static_cast<uint64_t>(offset) <= size;

        if (!inside && (offset < INT32_MIN / 2 || offset > INT32_MAX / 2))
            b = c = 0;
        a = virbuild_slot_final(e, a);
    }
    vir::Block &last = f->blocks[f->block_count - 1];
    uint32_t count = last.insn_count;
    uint32_t v = vir::constant_add(f, op, ty, a, b, c);

    last.insn_count = count;
    if (!v)
        virbuild_fail(e, VIRBUILD_FAILURE(build_failed));
    if (context->editor)
        context->editor->map[v] = v;
    return v;
}

VPRIV uint32_t virbuild_constant_integer(CodegenContext *e, vir::Type ty,
                                         int64_t v)
{
    if (ty == vir::Type::I32)
        return virbuild_constant_make(e, vir::Op::Iconst, vir::Type::I32, 0,
                                      static_cast<uint32_t>(v), 0);
    return virbuild_constant_make(
        e, vir::Op::Iconst, ty, 0, static_cast<uint32_t>(v),
        static_cast<uint32_t>(static_cast<uint64_t>(v) >> 32));
}

/* n extra words, w's or zeros */
VPRIV uint32_t virbuild_extra_append(CodegenContext *e, const uint32_t *w,
                                     uint32_t n)
{
    vir::Function *f = &e->vir_builder->f;
    uint32_t o = f->extra_count;

    if (w) {
        vir::extra_add(f, w, n);
    } else {
        for (uint32_t i = 0; i < n; i++) {
            uint32_t zero = 0;

            vir::extra_add(f, &zero, 1);
        }
    }
    if (vir::is_failed())
        virbuild_fail(e, VIRBUILD_FAILURE(build_failed));
    return o;
}

VPRIV uint32_t virbuild_block_new(CodegenContext *e)
{
    vir::Function *f = &e->vir_builder->f;
    uint32_t b = vir::block_add(f, 0);

    if (b == VIR_BLOCK_NONE)
        virbuild_fail(e, VIRBUILD_FAILURE(build_failed));
    f->blocks[b].first = VIRBUILD_BLOCK_NONE; /* (no instruction yet) */
    return b;
}

VPRIV uint32_t virbuild_label_block(CodegenContext *e, uint32_t l)
{
    VirbuildContext *context = e->vir_builder;

    if (l >= context->label_capacity) {
        uint32_t nc = 0;
        if (context->label_capacity) {
            nc = context->label_capacity;
        } else {
            nc = 256;
        }

        while (nc <= l)
            nc *= 2;
        context->labels = static_cast<uint32_t *>(
            realloc(context->labels, nc * sizeof *context->labels));
        if (!context->labels)
            virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
        memset(context->labels + context->label_capacity, 0xff,
               (nc - context->label_capacity) * sizeof *context->labels);
        context->label_capacity = nc;
    }
    if (l >= context->label_high)
        context->label_high = l + 1;
    if (context->labels[l] == VIRBUILD_BLOCK_NONE)
        context->labels[l] = virbuild_block_new(e);
    return context->labels[l];
}

/* ends the current block with terminator t; code after it goes to a block nothing reaches */
VPRIV void virbuild_block_terminate(CodegenContext *e, vir::Op op, uint32_t a,
                                    uint32_t b, uint32_t c, uint32_t fl)
{
    VirbuildContext *context = e->vir_builder;

    virbuild_insn_append(e, op, vir::Type::Void, fl, a, b, c);
    context->current_block = virbuild_block_new(e);
}

VPRIV void virbuild_branch_emit(CodegenContext *e, uint32_t blk)
{
    uint32_t flags = 0;

    if (e->finite_back_edge)
        flags = vir::VirInsnFlagFinite;
    virbuild_block_terminate(e, vir::Op::Br, blk, 0, 0, flags);
}
} // namespace codegen
