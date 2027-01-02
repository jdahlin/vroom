/* arm64 lowering of VIR: failing out, registers and constants, the allocator's moves, spills and reloads, labels and the edges of branches. */
module;

#include "port/jump.h"
#include <array>
#include <stdint.h>
#include "common/attributes.h"

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

VNORETURN VCOLD void a64_vir_fail(A64VirContext *context, const char *why)
{
    context->context->vir_failure_reason =
        why; /* (in ecx: L is not volatile across the jump) */
    VLONGJMP(context->context->bail_jump, 3);
}

/* constant v into general register rd */
static void a64_vir_constant_materialize(A64VirContext *context, uint32_t v,
                                         int rd)
{
    CodegenContext *e = context->context;
    const vir::Insn *k = &context->function->insns[v];

    switch (k->op) {
    case vir::Op::Iconst:
        a64_record_emit_move_immediate(
            e, 1, rd,
            k->type == vir::Type::I32
                ? static_cast<int64_t>(static_cast<uint32_t>(k->b))
                : a64_vir_constant_bits(k));
        return;
    case vir::Op::Fconst:
        a64_record_emit_move_immediate(e, 1, rd, a64_vir_constant_bits(k));
        return;
    case vir::Op::Symaddr:
        a64_reference_address_emit(e, rd, k->a, a64_vir_constant_bits(k));
        return;
    case vir::Op::Slotaddr:
        a64_record_emit_immediate(e, A64OpAddi, 1, rd, A64RegisterFrame,
                                  context->slot_offsets[k->a] +
                                      a64_vir_constant_bits(k));
        return;
    default:
        a64_vir_fail(context, virbuild_failure(
                                  VirbuildFailureConstantNotMaterializable));
    }
}

/* the 8 bits by which fmov writes the float, a double or not, of these bits; -1: it cannot.
   The sign, an exponent of -3 to 4 and 4 bits of the fraction */
static int a64_vir_float_immediate(uint64_t bits, bool is_double)
{
    if (!is_double) {
        const uint64_t exponent = bits >> 25 & 0x3f;
        if (bits >> 32 || (bits & 0x7ffff) ||
            (exponent != 0x1f && exponent != 0x20))
            return -1;
        return static_cast<int>((bits >> 24 & 0x80) | (bits >> 19 & 0x7f));
    }
    const uint64_t exponent = bits >> 54 & 0x1ff;
    if ((bits & 0xffffffffffffull) || (exponent != 0xff && exponent != 0x100))
        return -1;
    return static_cast<int>((bits >> 56 & 0x80) | (bits >> 48 & 0x7f));
}

/* the float of these bits into vd, through general register t where no one instruction makes it */
void a64_vir_float_bits_materialize(CodegenContext *e, uint64_t bits,
                                    bool is_double, int vd, int t)
{
    if (!bits) { /* movi vd.2d, #0 */
        a64_record_emit_word(e, 0x6f00e400u | static_cast<unsigned>(vd));
        return;
    }
    const int immediate = a64_vir_float_immediate(bits, is_double);
    if (immediate >= 0) { /* fmov */
        uint32_t word = 0x1e201000u;
        if (is_double)
            word = 0x1e601000u;
        a64_record_emit_word(e, word | static_cast<unsigned>(immediate) << 13 |
                                    static_cast<unsigned>(vd));
        return;
    }
    a64_record_emit_move_immediate(e, 1, t, static_cast<int64_t>(bits));
    a64_record_emit_word(e, a64_word_fmov_to_vector(is_double, vd, t));
}

/* constant v into float register vd, through general register t */
static void a64_vir_float_constant_materialize(A64VirContext *context,
                                               uint32_t v, int vd, int t)
{
    const vir::Insn *k = &context->function->insns[v];
    int d = k->type == vir::Type::F64;

    if (k->op != vir::Op::Fconst)
        a64_vir_fail(context,
                     virbuild_failure(VirbuildFailureFloatConstantNotFconst));
    a64_vir_float_bits_materialize(
        context->context, static_cast<uint64_t>(a64_vir_constant_bits(k)), d,
        vd, t);
}

/* operand k as a general register: its register, else the constant or its slot in t */
int a64_vir_operand_general_register(A64VirContext *context, uint32_t k, int t)
{
    uint8_t r = context->operand_registers[k];
    uint32_t v = context->operand_values[k];

    if (r != vir::VirRegisterNone)
        return a64_vir_general_register(r);
    if (a64_vir_value_is_zero(context->function, v))
        return Zr;
    if (a64_vir_value_is_constant(context->function, v)) {
        a64_vir_constant_materialize(context, v, t);
        return t;
    }
    if (context->allocation->slot[v] != vir::BLOCK_NONE) {
        a64_record_emit_memory(
            context->context, A64OpLd,
            a64_vir_slot_size_log2(context, context->allocation->slot[v]), 0, t,
            A64RegisterFrame,
            context->spill_offsets[context->allocation->slot[v]]);
        return t;
    }
    a64_vir_fail(context,
                 virbuild_failure(VirbuildFailureOperandWithoutLocation));
}

int a64_vir_operand_float_register(A64VirContext *context, uint32_t k)
{
    if (context->operand_registers[k] == vir::VirRegisterNone)
        a64_vir_fail(context, virbuild_failure(
                                  VirbuildFailureFloatOperandWithoutRegister));
    return a64_vir_vector_register(context->operand_registers[k]);
}

static void a64_vir_register_move(A64VirContext *context, uint8_t dst,
                                  uint8_t src)
{
    if (dst == src)
        return;
    if (a64_vir_register_is_float(dst) != a64_vir_register_is_float(src))
        a64_vir_fail(context, virbuild_failure(
                                  VirbuildFailureMoveBetweenRegisterClasses));
    if (a64_vir_register_is_float(dst))
        a64_record_emit_word(
            context->context,
            0x4ea01c00u |
                static_cast<unsigned>(a64_vir_vector_register(src)) << 16 |
                static_cast<unsigned>(a64_vir_vector_register(src)) << 5 |
                static_cast<unsigned>(a64_vir_vector_register(
                    dst))); /* mov v.16b, v.16b (a vector's upper half too) */
    else
        a64_record_emit_move(context->context, 1, a64_vir_general_register(dst),
                             a64_vir_general_register(src));
}

void a64_vir_register_copy(A64VirContext *context, uint8_t dst, uint8_t src)
{
    a64_vir_register_move(context, dst, src);
}

/* a vector register and its 16-byte spill slot: the slot's address in t, then ldr/str q */
static void a64_vir_vector_slot_access(A64VirContext *context, bool load, int v,
                                       uint32_t s, int t)
{
    a64_record_emit_immediate(context->context, A64OpAddi, 1, t,
                              A64RegisterFrame, context->spill_offsets[s]);
    a64_record_emit_word(context->context, (load ? 0x3dc00000u : 0x3d800000u) |
                                               static_cast<unsigned>(t) << 5 |
                                               static_cast<unsigned>(v));
}

/* register dst <- spill slot s, through general register t for a float */
static void a64_vir_register_reload(A64VirContext *context, uint8_t dst,
                                    uint32_t s, int t)
{
    int sz = a64_vir_slot_size_log2(context, s);

    if (context->allocation->slot_sizes[s] == 16) {
        a64_vir_vector_slot_access(context, true, a64_vir_vector_register(dst),
                                   s, t);
    } else if (a64_vir_register_is_float(dst)) {
        a64_record_emit_memory(context->context, A64OpLdf, sz, 0,
                               a64_vir_vector_register(dst), A64RegisterFrame,
                               context->spill_offsets[s]);
    } else {
        a64_record_emit_memory(context->context, A64OpLd, sz, 0,
                               a64_vir_general_register(dst), A64RegisterFrame,
                               context->spill_offsets[s]);
    }
}

void a64_vir_register_spill(A64VirContext *context, uint8_t src, uint32_t s,
                            int t)
{
    int sz = a64_vir_slot_size_log2(context, s);

    if (context->allocation->slot_sizes[s] == 16) {
        a64_vir_vector_slot_access(context, false, a64_vir_vector_register(src),
                                   s, t);
    } else if (a64_vir_register_is_float(src)) {
        a64_record_emit_memory(context->context, A64OpStf, sz, 0,
                               a64_vir_vector_register(src), A64RegisterFrame,
                               context->spill_offsets[s]);
    } else {
        a64_record_emit_memory(context->context, A64OpSt, sz, 0,
                               a64_vir_general_register(src), A64RegisterFrame,
                               context->spill_offsets[s]);
    }
}

static void a64_vir_register_rematerialize(A64VirContext *context, uint8_t dst,
                                           uint32_t v, int t)
{
    if (a64_vir_register_is_float(dst))
        a64_vir_float_constant_materialize(context, v,
                                           a64_vir_vector_register(dst), t);
    else
        a64_vir_constant_materialize(context, v, a64_vir_general_register(dst));
}

void a64_vir_register_load(A64VirContext *context, uint8_t dst, uint32_t v,
                           int t)
{
    if (a64_vir_value_is_constant(context->function, v))
        a64_vir_register_rematerialize(context, dst, v, t);
    else if (context->allocation->slot[v] != vir::BLOCK_NONE)
        a64_vir_register_reload(context, dst, context->allocation->slot[v], t);
    else
        a64_vir_fail(context,
                     virbuild_failure(VirbuildFailureOperandWithoutLocation));
}

/* -fvir-probe=MASK (measuring): a nop after every allocator edit of the kinds in MASK, so
 * that instructions retired minus an unprobed run's is how often that kind executes.
 * Bits: 0 reload, 1 remat, 2 move, 3 store (edits before an instruction); 4 remat, 5 store,
 * 6 reload, 7 move (on an edge).  An upper bound: the nop also stops the record folds. */
#define A64_VIR_PROBE(bit)                                                     \
    do {                                                                       \
        if (context->context->unit->options->vir_aid.probe >> (bit) & 1)       \
            a64_record_emit_word(context->context, 0xd503201f);                \
    } while (0)

/* one allocator edit, before the instruction it is positioned at */
void vl_edit(A64VirContext *context, const vir::Edit *x)
{
    const vir::AllocOut *o = context->allocation;

    context->edit_next =
        static_cast<uint32_t>(x - o->edit) +
        1; /* (the next edit: what the instruction's folds look past) */
    switch (x->kind) {
    case vir::VirEditReload:
        a64_vir_register_reload(context, x->dst, o->slot[x->value], RX16);
        A64_VIR_PROBE(0);
        break;
    case vir::VirEditRematerialize:
        a64_vir_register_rematerialize(context, x->dst, x->value, RX16);
        A64_VIR_PROBE(1);
        break;
    case vir::VirEditMove:
        a64_vir_register_move(context, x->dst, static_cast<uint8_t>(x->src));
        A64_VIR_PROBE(2);
        break;
    case vir::VirEditStore:
        a64_vir_register_spill(context, x->src, o->slot[x->value], RX16);
        A64_VIR_PROBE(3);
        break;
    default:
        a64_vir_fail(context, virbuild_failure(VirbuildFailureSwappedOperands));
    }
}

/* edge g's sequenced parallel move */
void a64_vir_edge_moves_emit(A64VirContext *context, uint32_t g)
{
    const vir::AllocOut *o = context->allocation;
    const vir::AllocEdge *ed = &o->edge[g];
    int t = RX16;

    for (uint32_t m = 0; m < ed->count; m++) {
        const vir::EdgeMove *mv = &o->move[ed->first + m];

        if ((!(mv->dst & vir::LOCATION_SLOT) &&
             mv->dst == vir::VirRegisterScratch0) ||
            (mv->kind != vir::VirEditRematerialize &&
             !(mv->src & vir::LOCATION_SLOT) &&
             mv->src == vir::VirRegisterScratch0))
            t = RX17;
    }
    for (uint32_t m = 0; m < ed->count; m++) {
        const vir::EdgeMove *mv = &o->move[ed->first + m];
        bool ds = mv->dst & vir::LOCATION_SLOT,
             ss = mv->src & vir::LOCATION_SLOT;
        uint32_t dn = mv->dst & ~vir::LOCATION_SLOT,
                 sn = mv->src & ~vir::LOCATION_SLOT;

        if (t == RX17 && (ds || ss || mv->kind == vir::VirEditRematerialize))
            context->frame_is_at_risk = true;
        switch (mv->kind) {
        case vir::VirEditRematerialize:
            if (ds) {
                a64_vir_constant_materialize(context, mv->value, t);
                a64_record_emit_memory(context->context, A64OpSt,
                                       a64_vir_slot_size_log2(context, dn), 0,
                                       t, A64RegisterFrame,
                                       context->spill_offsets[dn]);
            } else {
                a64_vir_register_rematerialize(
                    context, static_cast<uint8_t>(dn), mv->value, t);
            }
            A64_VIR_PROBE(4);
            break;
        case vir::VirEditMove:
            if (ds && ss &&
                context->allocation->slot_sizes[sn] ==
                    16) { /* (through v31: no move of this edge may hold it) */
                for (uint32_t k = 0; k < ed->count; k++) {
                    const vir::EdgeMove *o2 = &o->move[ed->first + k];

                    if ((!(o2->dst & vir::LOCATION_SLOT) &&
                         o2->dst == vir::VirRegisterScratch1) ||
                        (o2->kind != vir::VirEditRematerialize &&
                         !(o2->src & vir::LOCATION_SLOT) &&
                         o2->src == vir::VirRegisterScratch1))
                        a64_vir_fail(
                            context,
                            virbuild_failure(
                                VirbuildFailureVectorSpillMoveScratchTaken));
                }
                a64_vir_vector_slot_access(context, true, 31, sn, t);
                a64_vir_vector_slot_access(context, false, 31, dn, t);
            } else if (ds && ss) {
                a64_record_emit_memory(context->context, A64OpLd,
                                       a64_vir_slot_size_log2(context, sn), 0,
                                       t, A64RegisterFrame,
                                       context->spill_offsets[sn]);
                a64_record_emit_memory(context->context, A64OpSt,
                                       a64_vir_slot_size_log2(context, dn), 0,
                                       t, A64RegisterFrame,
                                       context->spill_offsets[dn]);
            } else if (ds) {
                a64_vir_register_spill(context, static_cast<uint8_t>(sn), dn,
                                       t);
                A64_VIR_PROBE(5);
            } else if (ss) {
                a64_vir_register_reload(context, static_cast<uint8_t>(dn), sn,
                                        t);
                A64_VIR_PROBE(6);
            } else {
                a64_vir_register_move(context, static_cast<uint8_t>(dn),
                                      static_cast<uint8_t>(sn));
                A64_VIR_PROBE(7);
            }
            break;
        case vir::VirEditExchange:
            if (ds || ss ||
                a64_vir_register_is_float(static_cast<uint8_t>(dn)) !=
                    a64_vir_register_is_float(static_cast<uint8_t>(sn)))
                a64_vir_fail(context,
                             virbuild_failure(VirbuildFailureExchangeWithSlot));
            if (a64_vir_register_is_float(static_cast<uint8_t>(dn))) {
                auto a = static_cast<unsigned>(
                         a64_vir_vector_register(static_cast<uint8_t>(dn))),
                     b = static_cast<unsigned>(
                         a64_vir_vector_register(static_cast<uint8_t>(sn)));

                a64_record_emit_word(context->context,
                                     0x6e201c00u | b << 16 | a << 5 |
                                         a); /* eor a.16b, a.16b, b.16b */
                a64_record_emit_word(context->context,
                                     0x6e201c00u | a << 16 | b << 5 | b);
                a64_record_emit_word(context->context,
                                     0x6e201c00u | b << 16 | a << 5 | a);
            } else {
                int a = a64_vir_general_register(static_cast<uint8_t>(dn)),
                    b = a64_vir_general_register(static_cast<uint8_t>(sn));

                a64_record_emit_three_registers(context->context, A64OpEor, 1,
                                                a, a, b);
                a64_record_emit_three_registers(context->context, A64OpEor, 1,
                                                b, b, a);
                a64_record_emit_three_registers(context->context, A64OpEor, 1,
                                                a, a, b);
            }
            break;
        default:
            a64_vir_fail(context,
                         virbuild_failure(VirbuildFailureUnknownEdgeMove));
        }
    }
}

/* Block t's label for the code being emitted.  With a save point (shrink-wrapping), code
 * behind the prologue that goes to a block in front of it (a return: a64_vir_blocks_order saw to that)
 * gets a second copy of the block, with the epilogue (a64_vir_thread_state_instance.lbf, emitted last by a64_vir_function_body_lower). */
uint32_t a64_vir_block_label(A64VirContext *context, uint32_t t)
{
    if (context->save_point != vir::BLOCK_NONE &&
        !context->is_before_save_point &&
        !vir::block_dominates(context->function, context->save_point, t)) {
        if (!a64_vir_thread_state_instance.epilogue_labels[t])
            a64_vir_thread_state_instance.epilogue_labels[t] =
                a64_label_new(context->context);
        return a64_vir_thread_state_instance.epilogue_labels[t];
    }
    return context->labels[t];
}

/* a block every branch goes past (a64_vir_block_chase): not emitted */
bool a64_vir_block_is_skipped(A64VirContext *context, uint32_t b)
{
    return b && a64_vir_block_chase(context, b) != b;
}

static uint32_t a64_vir_block_next(A64VirContext *context,
                                   uint32_t b) /* the block emitted after b */
{
    uint32_t p = context->order_positions[b],
             nb = context->function->block_count;

    while (++p < nb && a64_vir_block_is_skipped(context, context->order[p]))
        ;
    if (p < nb) {
        return context->order[p];
    }
    return nb;
}

/* the block the code being emitted falls through to (none: UINT32_MAX) */
uint32_t a64_vir_block_fallthrough(A64VirContext *context)
{
    return context->fallok ? a64_vir_block_next(context, context->at)
                           : UINT32_MAX;
}

/* the label a branch from block b to its successor k (block to) takes: the block's, or a
 * new one whose moves follow the block */
uint32_t a64_vir_successor_label(A64VirContext *context, uint32_t b, uint32_t k,
                                 uint32_t to)
{
    const vir::AllocOut *o = context->allocation;
    uint32_t g = o->edge_indices[o->slot_offsets[b] + k];

    if (g == vir::BLOCK_NONE || !o->edge[g].count)
        return a64_vir_block_label(context, a64_vir_block_chase(context, to));
    if (context->edge_branch_count == std::size(context->edge_branches))
        a64_vir_fail(context,
                     virbuild_failure(VirbuildFailureTooManyEdgeMoves));
    context->edge_branches[context->edge_branch_count].l =
        a64_label_new(context->context);
    context->edge_branches[context->edge_branch_count].e = g;
    context->edge_branches[context->edge_branch_count].to = to;
    return context->edge_branches[context->edge_branch_count++].l;
}

bool a64_vir_edge_is_plain(A64VirContext *context, uint32_t b,
                           uint32_t k) /* the edge has no moves */
{
    uint32_t g = context->allocation
                     ->edge_indices[context->allocation->slot_offsets[b] + k];

    return g == vir::BLOCK_NONE || !context->allocation->edge[g].count;
}
} // namespace codegen

} // extern "C++"
