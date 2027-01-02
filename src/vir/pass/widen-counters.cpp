/*
 * widen-counters (-O1 and up, x86-64): an `int` that a loop counts with and extends to 64 bits
 * each round, to index with it, is counted in 64 bits.
 *
 *     b1(i:i32):                           b1(w:i64):
 *       e = ext.4s i                         p = ptradd a, (mul w, 4)
 *       p = ptradd a, (mul e, 4)             ...
 *       ...                           =>     n1 = add w, 1
 *       n = add i, 1 nsw                     n = trunc n1
 *       c = icmp.slt n, m                    c = icmp.slt n, m
 *       brif c, b1(n), out                   brif c, b1(n1), out
 *
 * The add (or sub, for one that counts down) is nsw, so w is i's value on every round (an overflow would have been undefined).  What
 * reads i otherwise reads the low half of w, which on x86-64 is no instruction
 * (x64_vir_copies_bypass).  An extension of a sum, difference or product (nsw) of i and values from
 * outside the loop is made in 64 bits as well: what does not change then leaves the loop
 * (hoist-loop-values).
 *
 * As LLVM's induction variable simplification.  induction-offsets does the same, and drops the old
 * counter, when the header compares it with a number from outside; here the test may be anywhere and
 * against anything (`while (i < files)`, a global read each round: McGill/queens), the count may go
 * down, and i may have other readers.  The loop: natural-loop.h's, with any number of back edges,
 * each of which passes `add i, constant`, `sub i, constant` or i.  Inner loops first: the extension of an outer
 * counter that an inner one starts from is then the outer loop's to widen, and an inner counter that is extended
 * only behind its loop is widened for that (fib inlined into itself: four loops, 12 % of its time).  One counter an edit,
 * WIDEN_EDITS edits to a function.
 *
 * Scratch: f->scratch per value: Linear, Widens, decided before the edit moves the blocks.
 */
#include <algorithm>
#include <array>

#include "../vir-internal.h"
#include "natural-loop.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t WIDEN_EDITS = 32, WIDEN_STEPS = 4, WIDEN_DEPTH = 4,
                   WIDEN_ARGUMENTS = 64;
/* per value: made of the counter and of what is outside; the extension of such a value */
constexpr uint32_t Linear = 1, Widens = 2;
constexpr uint16_t SignedWord = 2 | vir::VirInsnFlagMs;

struct WidenedCounter {
    LoopFinder *finder = nullptr;
    uint32_t header = 0, preheader = 0, blocks = 0;
    uint32_t index = 0; /* of the parameter among the header's */
    uint32_t value = 0; /* it */
    /* its next values, and the 64-bit number of each */
    std::array<uint32_t, WIDEN_STEPS> next = {}, wide_next = {};
    uint32_t next_count = 0;
    uint32_t wide = 0; /* the new parameter */
};

/* v is the counter, or its next value */
bool counts(const WidenedCounter &counter, uint32_t v)
{
    const uint32_t *next = counter.next.data(),
                   *end = next + counter.next_count;

    return v == counter.value || std::find(next, end, v) != end;
}

/* v is made of the counter and of values from outside the loop, by operations that 64 bits
   repeat exactly */
bool is_linear(const vir::Function *f, const WidenedCounter &counter,
               uint32_t v, uint32_t depth)
{
    if (counts(counter, v))
        return true;
    const vir::Insn &in = f->insns[v];

    if (!depth || v < f->constant_count || in.type != vir::Type::I32 ||
        (in.op != vir::Op::Add && in.op != vir::Op::Sub &&
         in.op != vir::Op::Mul) ||
        !(in.flags & vir::VirInsnFlagNsw))
        return false;
    if (counter.finder->is_outside(in.a))
        return is_linear(f, counter, in.b, depth - 1);
    return counter.finder->is_outside(in.b) &&
           is_linear(f, counter, in.a, depth - 1);
}

/* v extends the counter, or what is made of it */
bool is_widening(const vir::Function *f, const WidenedCounter &counter,
                 uint32_t v)
{
    const vir::Insn &in = f->insns[v];

    return in.op == vir::Op::Ext && in.type == vir::Type::I64 &&
           (in.flags & 7) == SignedWord &&
           f->insns[in.a].type == vir::Type::I32 &&
           is_linear(f, counter, in.a, WIDEN_DEPTH);
}

/* the loop starts from a sum, without overflow, of a parameter of another block and a number: an outer loop's
   counter.  The extension that widening puts in front of the loop is then the outer loop's to widen */
bool starts_from_counter(const vir::Function *f, const WidenedCounter &counter)
{
    const vir::Insn &entry =
        f->insns[vir::block_terminator(f, counter.preheader)];
    if (entry.op != vir::Op::Br)
        return false;
    const vir::Insn &start = f->insns[f->extra[entry.c + counter.index]];
    return (start.op == vir::Op::Add || start.op == vir::Op::Sub) &&
           (start.flags & vir::VirInsnFlagNsw) &&
           f->insns[start.a].op == vir::Op::Bparam &&
           f->insns[start.b].op == vir::Op::Iconst;
}

/* block k extends the counter, or what is made of it */
bool block_widens(const vir::Function *f, const WidenedCounter &counter,
                  const vir::Block &k)
{
    if (k.flags & vir::VirBlockFlagCold)
        return false;
    for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
        if (is_widening(f, counter, v))
            return true;
    return false;
}

/* parameter `index` of the loop's header counts, and something in the loop extends it, or behind one that starts
   from an outer loop's counter */
bool counter_find(vir::Function *f, WidenedCounter *counter)
{
    const vir::Block &header = f->blocks[counter->header];

    counter->value = header.first + counter->index;
    counter->next_count = 0;
    if (f->insns[counter->value].type != vir::Type::I32)
        return false;
    for (uint32_t j = 0; j < header.predecessor_count; j++) {
        const uint32_t p = f->extra[header.predecessor_first + j];

        if (p == counter->preheader)
            continue;
        const vir::Insn &br = f->insns[vir::block_terminator(f, p)];

        if (br.op != vir::Op::Br)
            return false;
        const uint32_t next = f->extra[br.c + counter->index];
        const vir::Insn &step = f->insns[next];

        if (counts(*counter, next))
            continue;
        if (counter->next_count == WIDEN_STEPS ||
            (step.op != vir::Op::Add && step.op != vir::Op::Sub) ||
            step.a != counter->value || !(step.flags & vir::VirInsnFlagNsw) ||
            f->insns[step.b].op != vir::Op::Iconst)
            return false;
        counter->next[counter->next_count++] = next;
    }
    if (!counter->next_count)
        return false;
    for (uint32_t i = 0; i < counter->blocks; i++)
        if (block_widens(f, *counter, f->blocks[counter->finder->queue[i]]))
            return true;
    if (!starts_from_counter(f, *counter))
        return false;
    for (uint32_t b = counter->header + 1; b < f->block_count; b++)
        if (counter->finder->dominates(counter->header, b) &&
            block_widens(f, *counter, f->blocks[b]))
            return true;
    return false;
}

void linear_mark(vir::Function *f, const WidenedCounter &counter, uint32_t v)
{
    f->scratch[v] |= Linear;
    if (counts(counter, v))
        return;
    for (const uint32_t o : {f->insns[v].a, f->insns[v].b})
        if (!counter.finder->is_outside(o))
            linear_mark(f, counter, o);
}

/* the extensions that go, wherever the counter can be read */
void widenings_mark(vir::Function *f, const WidenedCounter &counter)
{
    for (uint32_t v = 0; v < f->insn_count; v++)
        f->scratch[v] = 0;
    for (uint32_t b = counter.header; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        if (!counter.finder->dominates(counter.header, b))
            continue;
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
            if (is_widening(f, counter, v)) {
                f->scratch[v] |= Widens;
                linear_mark(f, counter, f->insns[v].a);
            }
    }
}

uint32_t extended(vir::Editor &ed, uint32_t v, uint32_t at)
{
    const vir::Insn in = ed.f->insns[v];

    if (in.op != vir::Op::Iconst)
        return ed.insert({.op = vir::Op::Ext,
                          .type = vir::Type::I64,
                          .flags = SignedWord,
                          .a = v},
                         at);
    const auto k =
        static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(in.b)));
    return ed.insert({.op = vir::Op::Iconst,
                      .type = vir::Type::I64,
                      .b = static_cast<uint32_t>(k),
                      .c = static_cast<uint32_t>(k >> 32)},
                     at);
}

/* the 64-bit number of the counter or a next value of it; 0: v is neither */
uint32_t wide_of(const WidenedCounter &counter, uint32_t v)
{
    if (v == counter.value)
        return counter.wide;
    for (uint32_t i = 0; i < counter.next_count; i++)
        if (counter.next[i] == v)
            return counter.wide_next[i];
    return 0;
}

/* v, Linear or from outside, in 64 bits, at the end of the open block */
uint32_t linear_make(vir::Editor &ed, const WidenedCounter &counter, uint32_t v,
                     uint32_t at)
{
    if (!(ed.f->scratch[v] & Linear))
        return extended(ed, v, at);
    if (const uint32_t wide = wide_of(counter, v))
        return wide;
    const vir::Insn in = ed.f->insns[v];
    const uint32_t a = linear_make(ed, counter, in.a, at),
                   b = linear_make(ed, counter, in.b, at);

    return ed.insert({.op = in.op,
                      .type = vir::Type::I64,
                      .flags = in.flags,
                      .a = a,
                      .b = b},
                     at);
}

/* i or a next value of it for one reader: a half of its own, which the reader alone keeps */
uint32_t low_half(vir::Editor &ed, uint32_t wide, uint32_t at)
{
    return ed.insert({.op = vir::Op::Trunc, .type = vir::Type::I32, .a = wide},
                     at);
}

/* br v (at the end of its block), with the halves its arguments need made in front of it, and the
   64-bit number in the counter's place when it goes to the loop's header */
void branch_make(vir::Editor &ed, const WidenedCounter &counter, uint32_t v)
{
    vir::Function *f = ed.f;
    const vir::Insn br = f->insns[v];
    const uint32_t count = f->blocks[br.a].parameter_count;
    std::array<uint32_t, WIDEN_ARGUMENTS> arguments = {};

    if (count > arguments.size()) {
        ed.failed = true;
        return;
    }
    for (uint32_t j = 0; j < count; j++) {
        const uint32_t argument = f->extra[br.c + j],
                       wide = wide_of(counter, argument);

        arguments[j] = argument;
        if (br.a != counter.header || j != counter.index) {
            if (wide)
                arguments[j] = low_half(ed, wide, v);
        } else if (wide) {
            arguments[j] = wide;
        } else {
            arguments[j] = extended(ed, argument, v);
        }
    }
    const uint32_t made = vir::extra_add(f, arguments.data(), count);
    if (!made && count) {
        ed.failed = true;
        return;
    }
    const uint32_t copy = ed.copy(v);
    if (count)
        f->insns[copy].c = made;
}

/* instruction v of the loop or behind it, with 64-bit numbers for the extensions */
void insn_make(vir::Editor &ed, WidenedCounter &counter, uint32_t v)
{
    vir::Function *f = ed.f;

    if (f->insns[v].op == vir::Op::Br) {
        branch_make(ed, counter, v);
        return;
    }
    for (uint32_t i = 0; i < counter.next_count; i++)
        if (counter.next[i] == v) {
            const uint32_t step = extended(ed, f->insns[v].b, v);

            counter.wide_next[i] = ed.insert({.op = f->insns[v].op,
                                              .type = vir::Type::I64,
                                              .a = counter.wide,
                                              .b = step},
                                             v);
            /* (for the readers whose operands are in a list) */
            ed.replace(v, low_half(ed, counter.wide_next[i], v));
            return;
        }
    if (f->scratch[v] & Widens) {
        ed.replace(v, linear_make(ed, counter, f->insns[v].a, v));
        return;
    }
    std::array<uint32_t, 3> halves = {};
    vir::Insn in = f->insns[v];

    vir::OperandIterator it = vir::operand_iterator(f, &in, false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
        const uint32_t wide = wide_of(counter, *o);

        if (!wide)
            continue;
        if (o == &in.a)
            halves[0] = low_half(ed, wide, v);
        else if (o == &in.b)
            halves[1] = low_half(ed, wide, v);
        else if (o == &in.c)
            halves[2] = low_half(ed, wide, v);
    }
    const uint32_t copy = ed.copy(v);
    if (halves[0])
        f->insns[copy].a = halves[0];
    if (halves[1])
        f->insns[copy].b = halves[1];
    if (halves[2])
        f->insns[copy].c = halves[2];
}

bool counter_widen(vir::Function *f, vir::PassContext *ctx,
                   WidenedCounter &counter)
{
    const uint32_t blocks = f->block_count;
    uint32_t *order = vir::context_get()->bs[8], count = 0;

    /* what may read the counter: the blocks the header dominates, a definition before its
       readers (canonical functions are in reverse postorder) */
    for (uint32_t b = 0; b < blocks; b++)
        if (b == counter.preheader ||
            counter.finder->dominates(counter.header, b))
            order[count++] = b;
    widenings_mark(f, counter);
    vir::Editor ed(f);

    for (uint32_t i = 0; i < count; i++) {
        const uint32_t b = order[i];
        const vir::Block k = f->blocks[b];
        uint32_t v = k.first;

        ed.block_restart(b);
        for (; v < k.first + k.parameter_count; v++) {
            const uint32_t copy = ed.copy(v);

            if (v == counter.value) {
                f->insns[copy].type = vir::Type::I64;
                counter.wide = copy;
            }
        }
        if (b == counter.header)
            ed.replace(counter.value,
                       low_half(ed, counter.wide, counter.value));
        for (; v < k.first + k.insn_count; v++)
            insn_make(ed, counter, v);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

/* the first counter of the innermost loop that has one */
bool counter_next(vir::Function *f, LoopFinder *finder, WidenedCounter *counter)
{
    counter->finder = finder;
    for (uint32_t h = f->block_count; h-- > 1;) {
        const uint32_t parameters = f->blocks[h].parameter_count;

        if (!parameters || parameters > WIDEN_ARGUMENTS)
            continue;
        counter->blocks = finder->find(h, &counter->preheader);
        if (!counter->blocks)
            continue;
        counter->header = h;
        for (counter->index = 0; counter->index < parameters; counter->index++)
            if (counter_find(f, counter))
                return true;
    }
    return false;
}

} // namespace

bool widen_counters_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    for (uint32_t edit = 0; edit < WIDEN_EDITS; edit++) {
        if (!vir::cfg_build(f) || !vir::dominators_build(f))
            break;
        vir::Context *x = vir::context_get();
        LoopFinder finder = {
            .f = f, .in_loop = x->bs[6], .queue = x->bs[7], .stamp = 0};
        WidenedCounter counter = {};

        for (uint32_t b = 0; b < f->block_count; b++)
            finder.in_loop[b] = 0;
        if (!counter_next(f, &finder, &counter))
            break;
        changed = true;
        if (!counter_widen(f, ctx, counter))
            return true;
    }
    if (changed)
        vir::dead_values_remove(f);
    return changed;
}

} // namespace vir
