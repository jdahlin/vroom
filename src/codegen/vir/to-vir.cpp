/* The pre-IR emitted as VIR instructions. */
#include <algorithm>
#include <array>
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"

/* pre-IR value v in VIR (constants made on first use) */
static uint32_t virbuild_to_vir_value(CodegenContext *e, uint32_t v)
{
    VirbuildContext *V = e->vir_builder;
    VirbuildPreirInsn *q;

    v = virbuild_value_resolve(V, v);
    if (V->value_map[v])
        return V->value_map[v];
    q = &V->insns[v];
    if (q->block != VIRBUILD_BLOCK_NONE) {
        V->failure_reason = VIRBUILD_FAILURE(use_before_definition);
        return 0;
    }
    if (q->insn.op == vir::Op::Slotaddr) {
        VirbuildPreirSlot *s = &V->slots[q->insn.a];

        if (s->final_slot == VIRBUILD_BLOCK_NONE)
            s->final_slot = vir::slot_add(
                &V->f, s->size, s->align,
                s->is_pinned ? vir::VirSlotFlagPinned : 0, s->off);
        uint32_t low = q->insn.b, high = q->insn.c;
        auto offset = static_cast<int64_t>(static_cast<uint64_t>(low) |
                                           static_cast<uint64_t>(high) << 32);
        /* an offset far outside the slot (arr[0xdeadbeefbeefdead] on a path never taken,
           folded by the simplifier) is undefined to compute, and no lowering places it
           (x86-64 refused the function at -O2: vcc/slot_offset_out_of_range.c): the slot's
           own address stands for it.  An offset inside the slot, up to one past its end,
           is kept however large the slot */
        bool inside = offset >= 0 && static_cast<uint64_t>(offset) <= s->size;
        if (!inside && (offset < INT32_MIN / 2 || offset > INT32_MAX / 2))
            low = high = 0;
        return V->value_map[v] =
                   vir::constant_add(&V->f, vir::Op::Slotaddr, vir::Type::Ptr,
                                     s->final_slot, low, high);
    }
    return V->value_map[v] = vir::constant_add(&V->f, q->insn.op, q->insn.type,
                                               q->insn.a, q->insn.b, q->insn.c);
}

static uint32_t virbuild_to_vir_block(VirbuildContext *V, uint32_t b)
{
    return V->blocks[b].final_block;
}

VPRIV bool virbuild_to_vir_insn_emit(CodegenContext *e, uint32_t i, uint32_t b)
{
    VirbuildContext *V = e->vir_builder;
    vir::Function *f = &V->f;
    vir::Insn in = V->insns[i].insn;
    const vir::OpcodeInfo *oi = &vir::opcode_info(in.op);
    std::array<uint32_t, 3> w = {in.a, in.b, in.c};

    for (int k = 0; k < 3; k++)
        if (virbuild_operand_kind_is_value(oi->operand_kinds[k]) &&
            !(in.op == vir::Op::Brif && k > 0))
            w[static_cast<size_t>(k)] =
                virbuild_to_vir_value(e, w[static_cast<size_t>(k)]);
    switch (in.op) {
    case vir::Op::Call:
    case vir::Op::Invoke: {
        uint32_t n = V->extra[in.c], o, successors = 0;

        if (in.op == vir::Op::Invoke)
            successors = 2;
        w[1] =
            vir::extra_add(f, &V->extra[in.b],
                           3 + 2 * VIR_SIGNATURE_GROUP_COUNT(V->extra[in.b]));
        o = vir::extra_add(f, &V->extra[in.c], 1 + n + successors);
        for (uint32_t k = 0; k < n; k++)
            f->extra[o + 1 + k] =
                virbuild_to_vir_value(e, V->extra[in.c + 1 + k]);
        for (uint32_t k = 0; k < successors; k++)
            f->extra[o + 1 + n + k] =
                virbuild_to_vir_block(V, V->extra[in.c + 1 + n + k]);
        w[2] = o;
        break;
    }
    case vir::Op::
        Landingpad: /* flags, clause count, clauses (no symbols from the builder yet) */
        w[0] = vir::extra_add(f, &V->extra[in.a], 2 + V->extra[in.a + 1]);
        break;
    case vir::Op::Asm:
    case vir::Op::Asmgoto: { /* (preir.h: the descriptors and values joined) */
        uint32_t no = V->extra[in.b], ni = V->extra[in.b + 1];
        uint32_t o = vir::extra_add(f, &V->extra[in.b], 2 + no);

        for (uint32_t k = 0; k < ni; k++) {
            std::array<uint32_t, 2> pair = {
                V->extra[in.b + 2 + no + k],
                virbuild_to_vir_value(e, V->extra[in.c + 1 + k])};

            vir::extra_add(f, pair.data(), 2);
        }
        vir::extra_add(f, &V->extra[in.b + 2 + no + ni], 2);
        w[1] = o;
        w[2] = 0;
        if (in.op == vir::Op::Asmgoto) { /* n, the fallthrough, the labels */
            uint32_t s = in.c + 1 + ni, n = V->extra[s];

            w[2] = vir::extra_add(f, &n, 1);
            f->extra[w[2]] = n - 1;
            for (uint32_t k = 0; k < n; k++) {
                uint32_t t = virbuild_to_vir_block(V, V->extra[s + 1 + k]);

                vir::extra_add(f, &t, 1);
            }
        }
        break;
    }
    case vir::Op::Ret: {
        uint32_t n = V->extra[in.c],
                 o = vir::extra_add(f, &V->extra[in.c], 1 + n);

        for (uint32_t k = 0; k < n; k++)
            f->extra[o + 1 + k] =
                virbuild_to_vir_value(e, V->extra[in.c + 1 + k]);
        w[2] = o;
        break;
    }
    case vir::Op::Br: {
        uint32_t t = in.a, n = 0, j = 0, o = 0;

        while (j < V->blocks[t].predecessor_count &&
               V->predecessors[V->blocks[t].predecessor_first + j] != b)
            j++;
        for (uint32_t p = V->blocks[t].first_parameter; p; p = V->insns[p].next)
            if (V->forward[p] == p) {
                uint32_t a =
                    virbuild_to_vir_value(e, V->extra[V->insns[p].insn.b + j]);

                if (!n)
                    o = vir::extra_add(f, &a, 1);
                else
                    vir::extra_add(f, &a, 1);
                n++;
            }
        w[0] = virbuild_to_vir_block(V, t);
        if (n) {
            w[2] = o;
        } else {
            w[2] = 0;
        }
        break;
    }
    case vir::Op::Brif:
        w[1] = virbuild_to_vir_block(V, in.b),
        w[2] = virbuild_to_vir_block(V, in.c);
        break;
    case vir::Op::Ibr: {
        uint32_t n = V->extra[in.c];
        w[2] = vir::extra_add(f, &V->extra[in.c], n + 1);
        for (uint32_t k = 0; k < n; k++)
            f->extra[w[2] + 1 + k] =
                virbuild_to_vir_block(V, V->extra[in.c + 1 + k]);
        break;
    }
    case vir::Op::Switch: {
        uint32_t n = V->extra[in.c],
                 st = vir::switch_stride(V->insns[in.a].insn.type),
                 o = vir::extra_add(f, &V->extra[in.c], 1 + n * st);

        for (uint32_t k = 0; k < n; k++)
            f->extra[o + 1 + k * st + st - 1] =
                virbuild_to_vir_block(V, V->extra[in.c + 1 + k * st + st - 1]);
        w[1] = virbuild_to_vir_block(V, in.b), w[2] = o;
        break;
    }
    case vir::Op::Load:
        w[1] = V->insns[i].alias_class; /* (the tag, SPEC-vir.md 7.2) */
        break;
    case vir::Op::Store:
        w[2] = V->insns[i].alias_class;
        break;
    default:
        break;
    }
    if (V->failure_reason)
        return false;
    {
        uint32_t v =
            vir::insn_add(f, in.op, in.type, in.flags, w[0], w[1], w[2]);

        if (!v)
            return false;
        V->value_map[i] = v;
    }
    return true;
}

/* ---------------- debug values (PLAN-debuginfo D5b) ---------------- */

namespace codegen
{

/* the noted values by block and place, in the order noted (to-vir emits a block's in its
   turn) */
VPRIV void debug_values_sort(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;

    std::sort(V->debug_values, V->debug_values + V->debug_value_count,
              [](const VirbuildDebugValue &x, const VirbuildDebugValue &y) {
                  if (x.block != y.block)
                      return x.block < y.block;
                  if (x.after != y.after)
                      return x.after < y.after;
                  return x.sequence < y.sequence;
              });
}

/* -g at -O1 and up: a named local's variable of the function itself (not an inlined copy's,
   D7) has value v in block b after pre-IR instruction after */
VPRIV void debug_value_note(CodegenContext *e, uint32_t var, uint32_t v,
                            uint32_t b, uint32_t after)
{
    VirbuildContext *V = e->vir_builder;

    if (!e->unit->options->debug || !e->unit->options->opt)
        return;
    const VirbuildLocation &l =
        V->locations[var - VIRBUILD_LOCAL_VARIABLE_FIRST];

    if (l.instance)
        return;
    if (V->debug_value_count == V->debug_value_capacity) {
        uint32_t capacity = 256;

        if (V->debug_value_capacity)
            capacity = V->debug_value_capacity * 2;
        void *grown =
            realloc(V->debug_values, capacity * sizeof *V->debug_values);

        if (!grown)
            virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
        V->debug_values = static_cast<VirbuildDebugValue *>(grown);
        V->debug_value_capacity = capacity;
    }
    V->debug_values[V->debug_value_count++] =
        VirbuildDebugValue{.block = b,
                           .after = after,
                           .symbol = l.symbol,
                           .value = v,
                           .sequence = V->debug_value_count};
}

/* a noted value as a VIR debug value before the next instruction: a constant is copied (a slot's
   address is none: making its slot for a debugger would change the frame), a value not emitted
   is none */
static void debug_value_add_noted(CodegenContext *e,
                                  const VirbuildDebugValue &d)
{
    VirbuildContext *V = e->vir_builder;
    vir::Function *f = &V->f;
    uint32_t v = d.value;

    vir::debug_value_add(f, d.symbol, 0);
    if (!v)
        return;
    v = virbuild_value_resolve(V, v);
    const VirbuildPreirInsn &q = V->insns[v];

    if (q.block != VIRBUILD_BLOCK_NONE) {
        f->debug_values[f->debug_value_count - 1].value = V->value_map[v];
    } else if (q.insn.op != vir::Op::Slotaddr) {
        f->debug_values[f->debug_value_count - 1].constant = q.insn;
    }
}

/* the noted values of block b (sorted by block from *next on) that come before its pre-IR
   instruction q (0: all that are left) */
VPRIV void debug_values_emit(CodegenContext *e, uint32_t b, uint32_t *next,
                             uint32_t q)
{
    VirbuildContext *V = e->vir_builder;

    for (; *next < V->debug_value_count && V->debug_values[*next].block == b &&
           (!q || V->debug_values[*next].after < q);
         ++*next)
        debug_value_add_noted(e, V->debug_values[*next]);
}

/* the named locals left in frame slots: a `mem` record at the entry (their scope's blocks say
   where they are seen), which promotion on VIR turns into values; not at -O0, where the slot
   is the debugger's (debug-frame.cpp) */
VPRIV void debug_locals_in_memory(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;
    vir::Function *f = &V->f;

    if (!e->unit->options->debug || !e->unit->options->opt || !f->block_count ||
        !e->debug_local_count)
        return;
    SlotAtOffset *index = slots_by_offset(V);

    for (const auto &l : common::vspan(e->debug_locals, e->debug_local_count)) {
        uint32_t limit = V->slot_count;

        if (l.is_indirect)
            continue;
        if (l.slot_limit && l.slot_limit < limit)
            limit = l.slot_limit;
        /* the latest slot at its offset, whatever it is */
        uint32_t k = slot_at_offset_find(index, V->slot_count, l.offset, limit,
                                         [](uint32_t) { return true; });

        if (k != VIRBUILD_BLOCK_NONE) {
            const VirbuildPreirSlot &s = V->slots[k];

            if (s.final_slot != VIRBUILD_BLOCK_NONE && !s.incoming_object) {
                uint32_t end = f->insn_count;

                f->insn_count =
                    f->blocks[0].first; /* (before the entry's first) */
                vir::debug_value_add(f, l.symbol, 0);
                f->insn_count = end;
                f->debug_values[f->debug_value_count - 1].constant =
                    vir::Insn{.op = vir::Op::Slotaddr,
                              .type = vir::Type::Ptr,
                              .flags = vir::VIR_DEBUG_VALUE_MEMORY,
                              .a = s.final_slot,
                              .b = 0,
                              .c = 0};
            }
        }
    }
    free(index);
    vir::debug_values_sort(f);
}

VPRIV void debug_locations_build(CodegenContext *e, vir::Function *f,
                                 const vir::TargetRegisters *regs)
{
    VirbuildContext *V = e->vir_builder;

    vir::debug_locations_free(&V->debug_locations);
    if (e->unit->options->debug && f->debug_value_count)
        vir::debug_locations_build(f, regs, &V->allocation,
                                   &V->debug_locations);
}

} // namespace codegen
