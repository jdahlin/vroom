/*
 * strided-indexes: a loop's counter times a number that the loop does not change becomes a counter of its own, which
 * grows by that number (strength reduction, as LLVM's loop strength reduction does; induction-offsets has the scales
 * that are constants).
 *
 *     b1(i:i32):                             t = ext.4s s
 *       m = mul i, s nsw                     k1 = ext.4s k
 *       n = add m, k nsw              =>     br b1(0, k1)
 *       e = ext.4s n                       b1(i:i32, o:i64):
 *       p = ptradd a, (shl e, 3)             p = ptradd a, (shl o, 3)
 *       ...                                  ...
 *       i1 = add i, 1 nsw                    o1 = add o, t
 *       br b1(i1)                            br b1(i1, o1)
 *
 * `p[i * stride + k]`, of a matrix that knows its shape at run time or a view of an array: a multiplication, a sum and an
 * extension each round, which are one addition.
 *
 * The loop is an innermost one without calls, with one way back.  i steps by a constant.  What is replaced: `ext.4s` of a sum
 * of i * s and numbers from outside the loop, all of 32 bits without signed overflow, so that the extension of the sum
 * is the sum of the extensions; and i * s in 64 bits, which wraps as its replacement does, where i is a number of 64 bits or
 * the extension of one that does not overflow.  What constants add to e stays an addition behind o: an access has it
 * as its displacement, and `p[i * s + 1]` and `p[i * s + 2]` have one o.  A product that something else reads too would
 * stay, so then nothing is done.  At most STRIDES_MAX new counters for a loop: each is a register.
 */
#include <stdlib.h>

#include <array>
#include <utility>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "natural-loop.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t STRIDES_MAX = 4, STRIDED_VALUES = 16, TERMS_MAX = 4,
                   STRIDED_PARAMETERS = 32, STRIDED_LOOPS = 32;
constexpr uint16_t SIGNED_WORD = 6; /* ext.4s */

struct Term {
    uint32_t value = 0;
    bool subtracted = false;

    bool operator==(const Term &) const = default;
};

/* counter * stride + the terms; the counter goes from start by step */
struct Stride {
    uint32_t start = 0, stride = 0;
    int64_t step = 0;
    std::array<Term, TERMS_MAX> terms = {};
    uint32_t term_count = 0;

    bool operator==(const Stride &) const = default;
};

/* a value of the loop: one of the strides and a constant */
struct StridedValue {
    uint32_t value = 0, product = 0;
    uint32_t stride = 0; /* its place among the loop's */
    int64_t offset = 0;
};

struct StridedLoop {
    vir::Function *f = nullptr;
    const LoopFinder *finder = nullptr;
    uint32_t header = 0, before = 0, latch = 0, parameter_count = 0;
    std::array<Stride, STRIDES_MAX> strides = {};
    uint32_t stride_count = 0;
    std::array<StridedValue, STRIDED_VALUES> values = {};
    uint32_t value_count = 0;

    uint32_t argument(uint32_t block, uint32_t parameter) const
    {
        return f
            ->extra[f->insns[vir::block_terminator(f, block)].c + parameter];
    }
    bool find_counter(uint32_t v, Stride *out) const;
    bool find_product(uint32_t v, Stride *out) const;
    bool find_sum(uint32_t v, Stride *out, StridedValue *value) const;
    void add(const Stride &stride, StridedValue value);
    bool find(uint32_t blocks, const uint8_t *uses);
    uint32_t number(vir::Editor &ed, int64_t k, uint32_t at) const;
    uint32_t widened(vir::Editor &ed, uint32_t v, uint32_t at) const;
    void jump(vir::Editor &ed, uint32_t t, const uint32_t *added) const;
    void make_before(vir::Editor &ed, uint32_t *steps) const;
    bool apply(vir::PassContext *ctx) const;
};

/* v is a counter of the header, whose number of 64 bits grows by a constant each round */
bool StridedLoop::find_counter(uint32_t v, Stride *out) const
{
    const vir::Block &k = f->blocks[header];

    if (v < k.first || v >= k.first + k.parameter_count)
        return false;
    out->start = argument(before, v - k.first);
    const uint32_t next = argument(latch, v - k.first);
    return loop_step(f, v, next, &out->step) &&
           (f->insns[v].type == vir::Type::I64 ||
            (f->insns[v].type == vir::Type::I32 &&
             f->insns[next].flags & vir::VirInsnFlagNsw));
}

/* v = a counter * a value from outside the loop that is no constant */
bool StridedLoop::find_product(uint32_t v, Stride *out) const
{
    const vir::Insn &in = f->insns[v];

    if (in.op != vir::Op::Mul)
        return false;
    uint32_t counter = in.a, stride = in.b;
    if (finder->is_outside(counter))
        std::swap(counter, stride);
    if (stride < f->constant_count || !finder->is_outside(stride) ||
        finder->is_outside(counter))
        return false;
    const vir::Insn &extension = f->insns[counter];
    if (in.type == vir::Type::I64 && extension.op == vir::Op::Ext &&
        (extension.flags & 7) == SIGNED_WORD) {
        /* (the low half of a counter of 64 bits goes back where that goes on) */
        if (f->insns[extension.a].type != vir::Type::I32)
            return false;
        counter = extension.a;
    }
    out->stride = stride;
    return find_counter(counter, out);
}

/* v, of 32 bits, is a product and what is added to it, without overflow */
bool StridedLoop::find_sum(uint32_t v, Stride *out, StridedValue *value) const
{
    while (!finder->is_outside(v)) {
        const vir::Insn &in = f->insns[v];

        if (in.type != vir::Type::I32 || !(in.flags & vir::VirInsnFlagNsw))
            return false;
        if (in.op == vir::Op::Mul) {
            value->product = v;
            return find_product(v, out);
        }
        if (in.op != vir::Op::Add && in.op != vir::Op::Sub)
            return false;
        uint32_t sum = in.a, term = in.b;
        const bool subtracted = in.op == vir::Op::Sub;
        if (!subtracted && finder->is_outside(sum))
            std::swap(sum, term);
        int64_t k = 0;
        if (vir::alias::signed_constant(f, term, &k)) {
            if (subtracted)
                k = -k;
            value->offset += k;
        } else if (out->term_count == TERMS_MAX || !finder->is_outside(term)) {
            return false;
        } else {
            out->terms[out->term_count++] = {.value = term,
                                             .subtracted = subtracted};
        }
        v = sum;
    }
    return false;
}

void StridedLoop::add(const Stride &stride, StridedValue value)
{
    uint32_t k = 0;

    while (k < stride_count && !(strides[k] == stride))
        k++;
    if (k == STRIDES_MAX || value_count == STRIDED_VALUES)
        return;
    if (k == stride_count)
        strides[stride_count++] = stride;
    value.stride = k;
    values[value_count++] = value;
}

/* what the loop just found has to replace */
bool StridedLoop::find(uint32_t blocks, const uint8_t *uses)
{
    const vir::Block &k = f->blocks[header];

    if (k.predecessor_count != 2 || !k.parameter_count ||
        k.parameter_count + STRIDES_MAX > STRIDED_PARAMETERS)
        return false;
    parameter_count = k.parameter_count;
    latch = f->extra[k.predecessor_first];
    if (latch == before)
        latch = f->extra[k.predecessor_first + 1];
    if (f->insns[vir::block_terminator(f, latch)].op != vir::Op::Br)
        return false;
    for (uint32_t i = 0; i < blocks; i++) {
        const vir::Block &block = f->blocks[finder->queue[i]];

        if (block.flags & vir::VirBlockFlagCold)
            continue;
        for (uint32_t v = block.first; v < block.first + block.insn_count;
             v++) {
            const vir::Insn &in = f->insns[v];
            Stride stride;
            StridedValue value = {.value = v, .product = v};

            if (in.type != vir::Type::I64)
                continue;
            if ((in.op == vir::Op::Ext && (in.flags & 7) == SIGNED_WORD &&
                 find_sum(in.a, &stride, &value)) ||
                find_product(v, &stride))
                add(stride, value);
        }
    }
    for (uint32_t i = 0; i < value_count; i++) {
        uint32_t readers = 0;

        for (uint32_t j = 0; j < value_count; j++)
            readers += values[j].product == values[i].product;
        if (values[i].product != values[i].value &&
            uses[values[i].product] > readers)
            return false;
    }
    return value_count != 0;
}

uint32_t StridedLoop::number(vir::Editor &ed, int64_t k, uint32_t at) const
{
    return ed.insert(
        {.op = vir::Op::Iconst,
         .type = vir::Type::I64,
         .b = static_cast<uint32_t>(k),
         .c = static_cast<uint32_t>(static_cast<uint64_t>(k) >> 32)},
        at);
}

/* v from outside the loop as a number of 64 bits, signed */
uint32_t StridedLoop::widened(vir::Editor &ed, uint32_t v, uint32_t at) const
{
    int64_t k = 0;

    if (f->insns[v].type == vir::Type::I64)
        return v;
    if (vir::alias::signed_constant(f, v, &k))
        return number(ed, k, at);
    return ed.insert({.op = vir::Op::Ext,
                      .type = vir::Type::I64,
                      .flags = SIGNED_WORD,
                      .a = v},
                     at);
}

/* the br t to the header again, with the strides' values too */
void StridedLoop::jump(vir::Editor &ed, uint32_t t, const uint32_t *added) const
{
    std::array<uint32_t, STRIDED_PARAMETERS> arguments = {};
    const uint32_t list = f->insns[t].c;
    uint32_t count = 0;

    for (; count < parameter_count; count++)
        arguments[count] = f->extra[list + count];
    for (uint32_t s = 0; s < stride_count; s++)
        arguments[count++] = added[s];
    const uint32_t made = vir::extra_add(f, arguments.data(), count);
    if (!made)
        ed.failed = true;
    ed.insert({.op = vir::Op::Br,
               .type = vir::Type::Void,
               .flags = f->insns[t].flags,
               .a = header,
               .c = made},
              t);
}

/* the block in front of the loop: what each stride starts at, and by what it grows */
void StridedLoop::make_before(vir::Editor &ed, uint32_t *steps) const
{
    const uint32_t first = f->blocks[before].first,
                   t = vir::block_terminator(f, before);
    std::array<uint32_t, STRIDES_MAX> starts = {};
    const auto two = [&](vir::Op op, uint32_t a, uint32_t b) {
        return ed.insert({.op = op, .type = vir::Type::I64, .a = a, .b = b}, t);
    };

    ed.block_restart(before);
    for (uint32_t v = first; v < t; v++)
        ed.copy(v);
    for (uint32_t s = 0; s < stride_count; s++) {
        const Stride &stride = strides[s];
        const uint32_t wide = widened(ed, stride.stride, t);
        int64_t k = 0;

        steps[s] = wide;
        if (stride.step != 1)
            steps[s] = two(vir::Op::Mul, wide, number(ed, stride.step, t));
        if (vir::alias::signed_constant(f, stride.start, &k) && !k)
            starts[s] = number(ed, 0, t);
        else
            starts[s] = two(vir::Op::Mul, widened(ed, stride.start, t), wide);
        for (uint32_t i = 0; i < stride.term_count; i++) {
            vir::Op op = vir::Op::Add;
            if (stride.terms[i].subtracted)
                op = vir::Op::Sub;
            starts[s] =
                two(op, starts[s], widened(ed, stride.terms[i].value, t));
        }
    }
    jump(ed, t, starts.data());
}

bool StridedLoop::apply(vir::PassContext *ctx) const
{
    std::array<uint32_t, STRIDES_MAX> steps = {}, now = {}, next = {};
    std::array<uint32_t, STRIDED_VALUES> homes = {};
    const uint32_t block_count = f->block_count;

    for (uint32_t i = 0; i < value_count; i++)
        homes[i] = vir::block_holding(f, values[i].value);
    vir::Editor ed(f);
    make_before(ed, steps.data());
    for (uint32_t b = header; b < block_count; b++) {
        bool changes = b == header || b == latch;
        for (uint32_t i = 0; i < value_count; i++)
            changes = changes || homes[i] == b;
        if (!changes)
            continue;
        const vir::Block block = f->blocks[b];
        const uint32_t t = vir::block_terminator(f, b);
        uint32_t v = block.first;

        ed.block_restart(b);
        for (; v < block.first + block.parameter_count; v++)
            ed.copy(v);
        for (uint32_t s = 0; b == header && s < stride_count; s++)
            now[s] = ed.insert({.op = vir::Op::Bparam, .type = vir::Type::I64},
                               block.first);
        for (; v < t; v++) {
            const StridedValue *value = nullptr;

            for (uint32_t i = 0; i < value_count; i++)
                if (values[i].value == v)
                    value = &values[i];
            if (!value) {
                ed.copy(v);
                continue;
            }
            uint32_t made = now[value->stride];
            if (value->offset)
                made = ed.insert({.op = vir::Op::Add,
                                  .type = vir::Type::I64,
                                  .a = made,
                                  .b = number(ed, value->offset, v)},
                                 v);
            ed.replace(v, made);
        }
        if (b != latch) {
            ed.copy(t);
            continue;
        }
        for (uint32_t s = 0; s < stride_count; s++)
            next[s] = ed.insert({.op = vir::Op::Add,
                                 .type = vir::Type::I64,
                                 .a = now[s],
                                 .b = steps[s]},
                                t);
        jump(ed, t, next.data());
    }
    ctx->changes += value_count;
    return ed.finish();
}

/* the next loop with such a value; whether there was one */
bool strided_round(vir::Function *f, vir::PassContext *ctx)
{
    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    vir::Context *x = vir::context_get();
    LoopFinder finder = {
        .f = f, .in_loop = x->bs[6], .queue = x->bs[7], .stamp = 0};
    common::AutoFree uses = static_cast<uint8_t *>(calloc(f->insn_count, 1));

    if (!uses)
        return false;
    vir::uses_count(f, uses);
    for (uint32_t b = 0; b < f->block_count; b++)
        finder.in_loop[b] = 0;
    for (uint32_t h = 1; h < f->block_count; h++) {
        StridedLoop loop = {.f = f, .finder = &finder, .header = h};
        const uint32_t blocks = finder.find(h, &loop.before);

        if (blocks && loop_is_innermost(finder, h, blocks) &&
            loop_is_plain(f, finder, blocks) && loop.find(blocks, uses))
            return loop.apply(ctx);
    }
    return false;
}

} // namespace

bool strided_indexes_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    for (uint32_t i = 0; i < STRIDED_LOOPS && strided_round(f, ctx); i++)
        changed = true;
    if (changed)
        vir::dead_values_remove(f);
    return changed;
}

} // namespace vir
