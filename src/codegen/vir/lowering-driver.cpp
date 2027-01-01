/* The lowering driver (builder.cppm): the block loop, the allocator's edits, the edge blocks and the layout, for both targets. */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <utility>
#include "common/keep-extremum.h"

module codegen;

import :internal;
import :builder;

extern "C++" {

namespace codegen
{

/* callee k (a symbol's address) returns twice */
bool virbuild_call_returns_twice(CodegenContext *e, const vir::Insn *callee)
{
    cc::Unit *c = e->compile_context;
    uint32_t s = 0;

    if (callee->op != vir::Op::Symaddr ||
        reference_kind(callee->a) != CodegenReferenceSymbol)
        return false;
    s = codegen_symbol_canonical(c, reference_index(callee->a));
    return (codegen_symbol_attributes(c, s)->flags &
            CcAttributeFlagTailReturnsTwice) ||
           codegen_name_returns_twice(SymbolInfo::of(c, s, false).name_id);
}

/* the edits at position pos, from *ei on */
static void virbuild_edits(const VirbuildLowering *d, uint32_t *ei,
                           uint32_t end, uint32_t pos)
{
    const vir::AllocOut *o = d->o;

    for (; *ei < end && o->edit[*ei].pos == pos; ++*ei)
        d->target->edit(d->ctx, &o->edit[*ei]);
}

namespace
{
/* -g: the mark of point (instruction i, k), if a run starts or ends there (a block lowered
   twice, at a jump, has its marks in the first copy only) */
void virbuild_point_mark(const VirbuildLowering *d, uint32_t i,
                         vir::ObservePoint k)
{
    uint32_t point = i << 2 | std::to_underlying(k);

    if (!d->mark || d->mark_depth)
        return;
    const uint32_t *p =
        std::lower_bound(d->points, d->points + d->point_count, point,
                         [](uint32_t a, uint32_t b) { return a < b; });

    if (p == d->points + d->point_count || *p != point)
        return;
    auto id = static_cast<uint32_t>(p - d->points);

    if (d->point_done[id])
        return;
    d->point_done[id] = 1;
    d->mark(d->row_e, id);
}
} // namespace

namespace
{
/* the end point a terminator left pending, marked now (where it is lowered, or a copy starts) */
void virbuild_point_pending_mark(const VirbuildLowering *d)
{
    uint32_t point = d->mark_pending, depth = d->mark_depth;

    if (point == UINT32_MAX)
        return;
    d->mark_pending = UINT32_MAX;
    d->mark_depth = 0;
    virbuild_point_mark(d, point >> 2,
                        static_cast<vir::ObservePoint>(point & 3));
    d->mark_depth = depth;
}
uint32_t virbuild_records(const VirbuildLowering *d)
{
    if (!d->record_count)
        return 0;
    return *d->record_count;
}

/* -g: instruction i's lowering added no record to those before it: unless it only renames its
   operand's register, its value is never made (folded into what reads it) */
void virbuild_folded_note(const VirbuildLowering *d, uint32_t i,
                          uint32_t records, uint8_t operand, uint8_t result)
{
    if (!d->record_count || *d->record_count != records)
        return;
    /* (an extension in its operand's register holds the value, unless only its low half is
       read and nothing made the upper one) */
    if (d->f->insns[i].op == vir::Op::Ext && operand == result &&
        result != vir::VirRegisterNone && !(d->low32 && d->low32[i]))
        return;
    switch (d->f->insns[i].op) {
    case vir::Op::Load:
    case vir::Op::Ptradd:
    case vir::Op::Add:
    case vir::Op::Mul:
    case vir::Op::Shl:
    case vir::Op::Ext:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Icmp:
    case vir::Op::Fcmp:
        d->folded[i] = 1;
        break;
    default:
        break;
    }
}

void virbuild_skipped_mark(const VirbuildLowering *d, uint32_t i)
{
    virbuild_point_mark(d, i, vir::ObservePoint::BeforeEdits);
    virbuild_point_mark(d, i, vir::ObservePoint::Instruction);
    virbuild_point_mark(d, i, vir::ObservePoint::After);
}
} // namespace

/* The names a computed goto's targets go by, each where its edge leads: at the block itself, so that the goto
   costs one jump, or at the block of the edge's moves. */
static void virbuild_labels_place(const VirbuildLowering *d)
{
    VirbuildContext *context = d->labels;
    const vir::Function *f = d->f;

    context->label_places.clear();
    if (context->indirect_targets.empty() ||
        context->indirect_dispatch == VIRBUILD_BLOCK_NONE)
        return;
    context->label_places.assign(size_t{f->block_count} + d->o->edge_count, 0);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];
        if (!block.insn_count)
            continue;
        const vir::Insn &last = f->insns[block.first + block.insn_count - 1];

        if (last.op != vir::Op::Ibr)
            continue;
        for (uint32_t k = 0; k < f->extra[last.c]; k++) {
            uint32_t edge = d->o->edge_indices[d->o->slot_offsets[b] + k],
                     place = d->chase[f->extra[last.c + 1 + k]];

            if (edge != vir::BLOCK_NONE && d->o->edge[edge].count)
                place = f->block_count + edge;
            context->indirect_targets[k].next = context->label_places[place];
            context->label_places[place] = k + 1;
        }
        return; /* (one computed goto jumps for all: indirect_dispatch) */
    }
}

/* what the address-taken labels at place (label_places) are called, here */
static void virbuild_labels_name(const VirbuildLowering *d, uint32_t place)
{
    const VirbuildContext *context = d->labels;

    if (context->label_places.empty())
        return;
    for (uint32_t k = context->label_places[place]; k;
         k = context->indirect_targets[k - 1].next)
        d->target->named_label(d->ctx,
                               context->indirect_targets[k - 1].reference);
}

void virbuild_lower_edge_block(const VirbuildLowering *d, uint32_t label,
                               uint32_t g)
{
    d->target->label(d->ctx, label);
    virbuild_labels_name(d, d->f->block_count + g);
    d->target->edge_moves(d->ctx, g);
}

void virbuild_lower_block(const VirbuildLowering *d, uint32_t b)
{
    const VirbuildLoweringTarget *t = d->target;
    void *ctx = d->ctx;
    vir::Function *f = d->f;
    const vir::AllocOut *o = d->o;
    const vir::Block *k = &f->blocks[b];
    uint32_t pos = o->block_offsets[b],
             ei = o->block_offsets[f->block_count + 1 + b],
             eend = o->block_offsets[f->block_count + 2 + b];
    uint32_t first = k->first + (t->params_in_loop ? 0 : k->parameter_count),
             last = k->first + k->insn_count;
    uint32_t run =
        0; /* -g: the run of f->locations of instruction i (the last that starts at or before it) */

    if (d->row && f->location_count) {
        uint32_t lo = 0, hi = f->location_count;

        while (hi - lo > 1) {
            uint32_t m = lo + (hi - lo) / 2;

            if (f->locations[m].first <= first)
                lo = m;
            else
                hi = m;
        }
        run = lo;
    }

    virbuild_point_pending_mark(
        d); /* (a copy at a jump: the jumping block ends here) */
    /* (the block's first point before its label: one address, and a run that ended where
       the label is joins the next) */
    if (k->parameter_count < k->insn_count)
        virbuild_point_mark(d, k->first + k->parameter_count,
                            vir::ObservePoint::BeforeEdits);
    t->block_begin(ctx, b);
    if (!t->params_in_loop)
        for (uint32_t q = 0; q < k->parameter_count; q++) {
            uint8_t r = o->operand_registers[pos++];
            uint32_t v = k->first + q;

            if (o->slot[v] != vir::BLOCK_NONE && o->spill_defined[v] &&
                r != vir::VirRegisterNone)
                t->result_spill(ctx, r, o->slot[v]);
        }
    for (uint32_t i = first; i < last; i++) {
        vir::Insn x = f->insns[i];
        vir::OperandIterator it{};
        uint32_t *p = nullptr, n = 0;
        uint8_t res = vir::VirRegisterNone;
        bool result = x.type != vir::Type::Void && x.type != vir::Type::Multi;

        if (d->skip_at && i == *d->skip_at) {
            /* (what a sibling call left, up to the ret: a run to the end of it ends after
               the transfer) */
            for (uint32_t q = i; q < last; q++)
                virbuild_skipped_mark(d, q);
            break;
        }
        if (d->row &&
            f->location_count) { /* (before the edits: they are this instruction's) */
            bool start = i == first;

            while (run + 1 < f->location_count &&
                   f->locations[run + 1].first <= i)
                run++, start = true;
            if (start && f->locations[run].first <= i)
                d->row(d->row_e, f->locations[run].source_location);
        }
        bool parameter = i < k->first + k->parameter_count;

        if (!parameter)
            virbuild_point_mark(d, i, vir::ObservePoint::BeforeEdits);
        virbuild_edits(d, &ei, eend, i);
        if (!parameter)
            virbuild_point_mark(d, i, vir::ObservePoint::Instruction);
        /* the block's end: after its terminator, or where a copy of the block a jump goes to
           starts (vir_layout_duplicate, inside the jump's lowering) */
        bool terminator = !parameter && i + 1 == last && d->mark;

        if (terminator) {
            if (!d->mark_depth) /* (a copy's terminator marks nothing) */
                d->mark_pending =
                    i << 2 | std::to_underlying(vir::ObservePoint::After);
            d->mark_depth++;
        }
        it = vir::operand_iterator(f, &x, false);
        if (t->skip_multi_operands) {
            while ((p = vir::operand_iterator_next(&it))) {
                if (f->insns[*p].type == vir::Type::Multi)
                    continue;
                if (n == d->max_operands)
                    t->fail(ctx,
                            virbuild_failure(VirbuildFailureTooManyOperands));
                d->operand_value[n] = *p;
                d->operand_reg[n++] = o->operand_registers[pos++];
            }
            if (result)
                res = o->operand_registers[pos++];
            uint32_t records = virbuild_records(d);

            t->instruction(ctx, b, i, d->operand_reg, n, res);
            virbuild_folded_note(d, i, records, d->operand_reg[0], res);
        } else {
            while ((p = vir::operand_iterator_next(&it)))
                n += f->insns[*p].type != vir::Type::Multi;
            if (result)
                res = o->operand_registers[pos + n];
            uint32_t records = virbuild_records(d);

            t->instruction(ctx, b, i, &o->operand_registers[pos], n, res);
            virbuild_folded_note(d, i, records, o->operand_registers[pos], res);
            pos += n + result;
        }
        if (terminator) {
            d->mark_depth--;
            virbuild_point_pending_mark(d);
        }
        /* (an invoke ends its block: its lowering stores the result, before the jump) */
        if (res != vir::VirRegisterNone && o->slot[i] != vir::BLOCK_NONE &&
            o->spill_defined[i] && x.op != vir::Op::Invoke)
            t->result_spill(ctx, res, o->slot[i]);
        if (!parameter && i + 1 < last)
            virbuild_point_mark(d, i, vir::ObservePoint::After);
    }
    if (t->edits_at_block_end)
        virbuild_edits(d, &ei, eend, last);
    if (t->block_end)
        t->block_end(ctx, b);
}

/* whether a block of b's loop that the layout puts at or after b jumps back to it: the top
 * of a loop as laid out (after rotation, not the loop's header) */
static bool virbuild_block_tops_loop(const VirbuildLowering *d, uint32_t b)
{
    const vir::Function *f = d->f;
    const vir::Block *k = &f->blocks[b];

    if (d->lp->inner[b] == vir::BLOCK_NONE)
        return false;
    for (uint32_t i = 0; i < k->predecessor_count; i++)
        if (d->position[f->extra[k->predecessor_first + i]] >= d->position[b])
            return true;
    return false;
}

/* whether block k is a return and nothing else: code behind the save point gets a copy of it */
static bool virbuild_block_only_returns(const vir::Function *f,
                                        const vir::Block &k)
{
    return !(k.flags & vir::VirBlockFlagAddr) &&
           k.insn_count - k.parameter_count == 1 &&
           f->insns[k.first + k.insn_count - 1].op == vir::Op::Ret;
}

uint32_t virbuild_save_point_order(VirbuildLowering *d, uint32_t save,
                                   bool returns_to_frameless)
{
    vir::Function *f = d->f;
    uint32_t n = f->block_count, before = 0, behind = 0, usual = n;
    uint32_t seldom = 0;

    if (save == vir::BLOCK_NONE)
        return save;
    for (uint32_t p = 0; p < n; p++) {
        const uint32_t b = d->order[p];
        if (p == d->usual)
            usual = behind;
        if (vir::block_dominates(f, save, b))
            d->path[behind++] = b;
        else if (returns_to_frameless && (behind || p >= d->usual))
            d->path[n - ++seldom] = b; /* (from the end, turned round below) */
        else
            d->order[before++] = b;
    }
    std::reverse(d->path + n - seldom, d->path + n);
    /* (a run that the layout moved may stand behind what its first block leads to) */
    uint32_t *first = std::find(d->path, d->path + behind, save);
    if (first - d->path >= usual)
        usual++;
    std::rotate(d->path, first, first + 1);
    /* (the usual blocks that have the frame: those in front of it return without one) */
    d->usual = before + std::min(usual, behind);
    memcpy(&d->order[before], d->path,
           static_cast<size_t>(behind) * sizeof *d->path);
    memcpy(&d->order[before + behind], d->path + n - seldom,
           static_cast<size_t>(seldom) * sizeof *d->path);
    for (uint32_t p = 0; p < n; p++)
        d->position[d->order[p]] = p;
    /* (never the case in dominator order; the order stays) */
    if (d->chase[save] != save || d->order[before] != save)
        return vir::BLOCK_NONE;
    for (uint32_t p = before; p < before + behind; p++) {
        const vir::Block &k = f->blocks[d->order[p]];
        vir::Insn t = f->insns[k.first + k.insn_count - 1];
        uint32_t *x = nullptr;

        vir::OperandIterator it = vir::operand_iterator(f, &t, true);
        while ((x = vir::operand_iterator_next(&it)))
            if (!vir::block_dominates(f, save, d->chase[*x]) &&
                !virbuild_block_only_returns(f, f->blocks[d->chase[*x]]))
                return vir::BLOCK_NONE;
    }
    d->frameless = before + behind;
    return save;
}

void virbuild_lower_body(VirbuildLowering *d)
{
    const VirbuildLoweringTarget *t = d->target;
    vir::Function *f = d->f;

    vir::layout_chases_compute(f, d->o, d->chase, d->path);
    d->usual = vir::layout_order(f, d->lp, d->chase, d->rotate && d->optimize,
                                 d->reorder && d->optimize, d->order,
                                 d->position, d->rotation);
    d->frameless = f->block_count;
    virbuild_labels_place(d);
    if (t->order_adjust)
        t->order_adjust(d->ctx);
    if (t->body_begin)
        t->body_begin(d->ctx);
    bool cold = false, frameless = false;
    for (uint32_t p = 0; p < f->block_count; p++) {
        const uint32_t b = d->order[p];

        if (b && d->chase[b] != b)
            continue; /* (a block every branch goes past: not emitted) */
        if (!cold && b && p >= d->usual)
            cold = !t->before_cold || t->before_cold(d->ctx, b);
        if (!frameless && p >= d->frameless) {
            t->before_frameless(d->ctx);
            frameless = true;
        }
        if (t->before_label)
            t->before_label(d->ctx, b);
        if (t->loop_align && d->optimize && virbuild_block_tops_loop(d, b))
            t->loop_align(d->ctx);
        t->label(d->ctx, d->block_label[b]);
        virbuild_labels_name(d, b);
        t->block_enter(d->ctx, b);
        virbuild_lower_block(d, b);
    }
    if (t->after_blocks)
        t->after_blocks(d->ctx);
}

PreserveNoneUse virbuild_preserve_none_use(const vir::Function *f,
                                           bool (*fits)(const vir::Function *,
                                                        uint32_t))
{
    PreserveNoneUse use;

    use.is_function = vir::signature_preserves_none(f->extra[f->signature]);
    use.is_used = use.is_function;
    use.fits = !use.is_function || fits(f, f->signature);
    for (const auto &in : common::vspan(f->insns, f->insn_count))
        if (vir::op_is_call(in.op) &&
            vir::signature_preserves_none(f->extra[in.b])) {
            use.is_used = true;
            use.fits = use.fits && fits(f, in.b);
        }
    return use;
}

/* what an escape in a block reaches: every block behind it, from its first instruction on */
static void virbuild_escapes_spread(const vir::Function *f,
                                    common::vector<uint32_t> &until)
{
    common::Owned<common::vector<uint32_t>> waiting;

    for (uint32_t b = 0; b < f->block_count; b++)
        if (until[b] != UINT32_MAX)
            waiting.push_back(b);
    while (!waiting.empty()) {
        const uint32_t b = waiting.back();
        waiting.pop_back();
        const vir::Block &k = f->blocks[b];
        vir::OperandIterator it =
            vir::operand_iterator(const_cast<vir::Function *>(f),
                                  &f->insns[k.first + k.insn_count - 1], true);
        while (const uint32_t *to = vir::operand_iterator_next(&it)) {
            const uint32_t first = f->blocks[*to].first;
            if (until[*to] <= first)
                continue;
            until[*to] = first;
            waiting.push_back(*to);
        }
    }
}

/*
 * Which of the function's calls may be sibling calls.  The callee must not see the frame: a slot's address that
 * leaves the loads, stores and copies that use it may be known to whatever runs behind that (as LLVM's TailCallElim: no
 * escaped alloca), and to nothing in front of it.  `until` gets for each block its first instruction that comes behind
 * such an escape, or is one.  An address stored in the frame itself does not escape, but then what is loaded from that
 * slot counts as such an address.  d (one byte per instruction) may arrive with the instructions already marked that are
 * addresses in the frame.  Returns why no call at all can be one (NULL: some may).
 */
static const char *virbuild_tail_call_scan(CodegenContext *e,
                                           const vir::Function *f, uint8_t *d,
                                           uint64_t *points,
                                           common::vector<uint32_t> &until)
{
    bool ch = true;
    /* which slots each address in the frame may point to (bit 63: some slot not known) and which
       addresses each slot may hold: a load through an address whose slots hold none is no
       address (a vector copied out of a slot that holds only values) */
    constexpr uint64_t unknown = uint64_t{1} << 63;
    std::array<uint64_t, 64> contents = {};
    auto in_frame = [&](uint32_t v) {
        return f->insns[v].op == vir::Op::Slotaddr || d[v];
    };
    auto slots_of = [&](uint32_t v) {
        const vir::Insn &x = f->insns[v];

        if (x.op == vir::Op::Slotaddr) {
            if (x.a >= 63)
                return unknown;
            return uint64_t{1} << x.a;
        }
        if (points[v])
            return points[v];
        return unknown;
    };
    auto read_contents = [&](uint64_t slots) {
        uint64_t all = 0;

        for (uint32_t s = 0; s < 64; s++)
            if (slots >> s & 1 || slots & unknown)
                all |= contents[s];
        return all;
    };
    auto write_contents = [&](uint64_t slots, uint64_t what) {
        for (uint32_t s = 0; s < 64; s++)
            if ((slots >> s & 1 || slots & unknown) &&
                (contents[s] & what) != what) {
                contents[s] |= what;
                ch = true;
            }
    };
    auto point_add = [&](uint32_t v, uint64_t what) {
        if (!what || (points[v] & what) == what)
            return;
        points[v] |= what;
        ch = true;
    };

    while (ch) {
        ch = false;
        for (uint32_t b = 0; b < f->block_count; b++) {
            const vir::Block &block = f->blocks[b];
            for (uint32_t i = block.first; i < block.first + block.insn_count;
                 i++) {
                vir::Insn x = f->insns[i];
                uint32_t *p = nullptr;

                /* (inline assembly reaches the frame through its operands alone, seen below) */
                if (x.op == vir::Op::Retaddr || x.op == vir::Op::Stacksave ||
                    x.op == vir::Op::VaStart)
                    return "the frame's address";
                /* (an address in the frame like a slot's, of no slot known: CPython's check for too deep a recursion
                   reads it, on ways of its own) */
                if (x.op == vir::Op::Frameaddr && !d[i]) {
                    d[i] = 1;
                    ch = true;
                }
                if (x.op == vir::Op::Setjmp)
                    return "a call that returns twice";
                if (x.op == vir::Op::Alloca || x.op == vir::Op::Stackrestore)
                    return "memory below the frame (alloca)";
                if (vir::op_is_call(x.op) &&
                    virbuild_call_returns_twice(e, &f->insns[x.a]))
                    return "a call that returns twice";
                if (x.op == vir::Op::Load && in_frame(x.a) &&
                    (x.type == vir::Type::I64 || x.type == vir::Type::Ptr ||
                     (x.type == vir::Type::I32 &&
                      f->target == vir::Target::Wasm32) ||
                     x.type == vir::Type::I64x2 || x.type == vir::Type::I64x4 ||
                     x.type == vir::Type::I64x8)) {
                    uint64_t held = read_contents(slots_of(x.a));

                    /* (the load's points only grow: a later store may add an address) */
                    if (held) {
                        ch |= !d[i];
                        d[i] = 1;
                        point_add(i, held);
                    }
                }
                if (x.op == vir::Op::Memcpy && in_frame(x.b)) {
                    uint64_t held = read_contents(slots_of(x.b));

                    if (held && !in_frame(x.a))
                        common::keep_min(until[b], i);
                    else if (held)
                        write_contents(slots_of(x.a), held);
                }
                vir::OperandIterator it = vir::operand_iterator(
                    const_cast<vir::Function *>(f), &x, false);
                while ((p = vir::operand_iterator_next(&it))) {
                    if (!in_frame(*p))
                        continue;
                    if (x.op == vir::Op::Store && it.pos == 1 &&
                        in_frame(x.a)) {
                        write_contents(slots_of(x.a), slots_of(*p));
                    } else if (x.op == vir::Op::Br) {
                        /* (to a block parameter, which is such an address too) */
                        const vir::Block *next = &f->blocks[x.a];

                        for (uint32_t q = 0; q < next->parameter_count; q++)
                            if (f->extra[x.c + q] == *p) {
                                if (!d[next->first + q]) {
                                    d[next->first + q] = 1;
                                    ch = true;
                                }
                                point_add(next->first + q, slots_of(*p));
                            }
                    } else if ((x.op == vir::Op::Ptradd ||
                                x.op == vir::Op::P2i || x.op == vir::Op::I2p) &&
                               it.pos == 0) {
                        ch |= !d[i];
                        d[i] = 1;
                        point_add(i, slots_of(*p));
                    } else if (!(((x.op == vir::Op::Load ||
                                   x.op == vir::Op::Store ||
                                   x.op == vir::Op::Memset) &&
                                  it.pos == 0) ||
                                 (x.op == vir::Op::Memcpy && it.pos <= 1))) {
                        common::keep_min(until[b], i);
                    }
                }
            }
        }
    }
    virbuild_escapes_spread(f, until);
    return nullptr;
}

const char *virbuild_tail_call_reason(CodegenContext *e, const vir::Function *f,
                                      uint8_t *d)
{
    auto *points = static_cast<uint64_t *>(
        calloc(static_cast<size_t>(f->insn_count) + 1, sizeof(uint64_t)));

    if (!points)
        return "out of memory";
    common::vector<uint32_t> &until = virbuild_context_get(e)->tail_calls_until;
    until.assign(f->block_count, UINT32_MAX);
    const char *why = virbuild_tail_call_scan(e, f, d, points, until);

    free(points);
    return why;
}

/* from j in block k: past the instructions that only pass *res on (i2p, p2i; under ret32
 * trunc to i32 and ext.4: the low half is the result, the upper half unspecified), *res
 * following them; the first other instruction */
static uint32_t virbuild_pass_through_skip(const vir::Function *f, bool ret32,
                                           const vir::Block *k, uint32_t j,
                                           uint32_t *res)
{

    for (; j < k->first + k->insn_count && f->insns[j].a == *res; j++) {
        const vir::Insn *x = &f->insns[j];

        if (!(x->op == vir::Op::I2p || x->op == vir::Op::P2i ||
              (ret32 &&
               ((x->op == vir::Op::Trunc && x->type == vir::Type::I32) ||
                (x->op == vir::Op::Ext &&
                 vir::insn_width_log2(x->flags) == 2)))))
            break;
        *res = j;
    }
    return j;
}

/* v without the instructions that only pass a value on (virbuild_pass_through_skip's): a reader may name the
 * value under them, since the lowering reads through i2p and p2i */
static uint32_t virbuild_pass_through_value(const vir::Function *f, bool ret32,
                                            uint32_t v)
{
    for (;;) {
        const vir::Insn *x = &f->insns[v];

        if (!(x->op == vir::Op::I2p || x->op == vir::Op::P2i ||
              (ret32 &&
               ((x->op == vir::Op::Trunc && x->type == vir::Type::I32) ||
                (x->op == vir::Op::Ext &&
                 vir::insn_width_log2(x->flags) == 2)))))
            return v;
        v = x->a;
    }
}

/* a call of several results (a record in two registers) at i, in b, is a sibling call: the
 * results taken out in order, and returned in that order and no other (so each is already in
 * the register this function returns it in), also through brs to blocks that only pass them on */
static bool virbuild_call_results_returned(const vir::Function *f, uint32_t b,
                                           uint32_t i)
{
    const vir::Block *k = &f->blocks[b];
    std::array<uint32_t, 8> value;
    uint32_t count = 0;
    uint32_t j = 0;

    for (j = i + 1; j < k->first + k->insn_count && count < 8 &&
                    f->insns[j].op == vir::Op::Proj && f->insns[j].a == i &&
                    f->insns[j].b == count;
         j++)
        value[count++] = j;
    if (!count)
        return false;
    for (int hop = 0; hop <= 4; hop++) {
        const vir::Insn *t = nullptr;

        /* a store to this frame's own slot (the results kept in the
           walker's record): nothing reads it once the function returns */
        while (j < k->first + k->insn_count &&
               f->insns[j].op == vir::Op::Store &&
               !(f->insns[j].flags & vir::VirInsnFlagVol) &&
               f->insns[f->insns[j].a].op == vir::Op::Slotaddr)
            j++;
        if (j >= k->first + k->insn_count)
            return false;
        t = &f->insns[j];
        if (t->op == vir::Op::Ret) {
            if (f->extra[t->c] != count)
                return false;
            for (uint32_t n = 0; n < count; n++)
                if (f->extra[t->c + 1 + n] != value[n])
                    return false;
            return true;
        }
        if (t->op != vir::Op::Br)
            return false;
        const vir::Block *next = &f->blocks[t->a];

        for (auto &entry : common::vspan(value.data(), count)) {
            uint32_t q = 0;

            while (q < next->parameter_count && f->extra[t->c + q] != entry)
                q++;
            if (q == next->parameter_count)
                return false;
            entry = next->first + q;
        }
        k = next;
        j = next->first + next->parameter_count;
    }
    return false;
}

/* the call at i, in b, is a sibling call: what the ret after it returns is its result (or
 * nothing), also through brs to blocks of only what passes the result on */
bool virbuild_call_is_sibling(CodegenContext *e, const vir::Function *f,
                              bool ret32, bool tail, uint32_t b, uint32_t i)
{
    const vir::Block *k = &f->blocks[b];
    const vir::Insn *r = nullptr, *t = &f->insns[f->insns[i].a];
    uint32_t res = i, j = 0;

    if (f->insns[i].op ==
        vir::Op::Invoke) /* (its frame must stay for the landing pad) */
        return false;
    /* (a preserve_none callee keeps none of what this function's caller expects) */
    if (vir::signature_preserves_none(f->extra[f->insns[i].b]) &&
        !vir::signature_preserves_none(f->extra[f->signature]))
        return false;
    if (!tail || i >= virbuild_context_get(e)->tail_calls_until[b] ||
        (t->op == vir::Op::Symaddr &&
         reference_kind(t->a) == CodegenReferenceSymbol &&
         !em_tail_target_ok(e, codegen_symbol_canonical(
                                   e->compile_context, reference_index(t->a)))))
        return false;
    /* a result in memory: the callee writes where this call says, which a
       jump would not tell it (arm64's x8 is no argument register of a tail
       call; x86-64 would return that address, not this function's own) */
    if (vir::group_kind(f->extra[f->insns[i].b + 1]) == vir::VirGroupSret)
        return false;
    if (f->insns[i].type == vir::Type::Multi)
        return virbuild_call_results_returned(f, b, i);
    j = virbuild_pass_through_skip(f, ret32, k, i + 1, &res);
    for (int hop = 0;; hop++) {
        uint32_t q = 0;

        if (j >= k->first + k->insn_count)
            return false;
        r = &f->insns[j];
        if (r->op != vir::Op::Br || hop == 4)
            break;
        k = &f->blocks[r->a];
        for (q = 0; q < k->parameter_count &&
                    virbuild_pass_through_value(f, ret32, f->extra[r->c + q]) !=
                        virbuild_pass_through_value(f, ret32, res);
             q++)
            ;
        if (q < k->parameter_count)
            res = k->first + q; /* (else the ret may name the value itself) */
        j = virbuild_pass_through_skip(f, ret32, k,
                                       k->first + k->parameter_count, &res);
    }
    if (r->op != vir::Op::Ret)
        return false;
    return !f->extra[r->c] ||
           (f->extra[r->c] == 1 &&
            virbuild_pass_through_value(f, ret32, f->extra[r->c + 1]) ==
                virbuild_pass_through_value(f, ret32, res));
}
} // namespace codegen

} // extern "C++"
