/*
 * falling-indexes (-O1 and up, x86-64): what is left of a number from outside a loop when the
 * loop's counter is taken from it counts down by itself.
 *
 *     b0: ...; br b1(0)                        b0: ...; br b1(0, k)
 *     b1(i:i64):                               b1(i:i64, t:i64):
 *       t = sub k, i                      =>     x = load (ptradd r, (mul t, 8))
 *       x = load (ptradd r, (mul t, 8))          ...
 *       i1 = add i, 1                            i1 = add i, 1
 *       br b1(i1)                                t1 = add t, -1
 *                                                br b1(i1, t1)
 *
 * x86-64 subtracts into its first operand: k is copied each round to keep it, where the counter
 * of its own is one addition, in the register that k had.  As LLVM's loop strength reduction
 * (Polybench/durbin's r[k - i - 1]).  Behind widen-counters, which makes such an index in 64 bits.
 *
 * The loop: natural-loop.h's, with one way back.  i: a parameter of the header whose argument
 * from the latch is `add i, constant`.  One loop an edit, FALLING_EDITS to a function, at most
 * FALLING_VALUES in each.
 */
#include <array>

#include "../vir-internal.h"
#include "natural-loop.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t FALLING_EDITS = 16, FALLING_VALUES = 4,
                   FALLING_PARAMETERS = 32;

struct Falling {
    uint32_t value = 0;     /* t */
    uint32_t parameter = 0; /* i's place among the header's */
    uint64_t step = 0;      /* what i gets each round */
};

struct FallingLoop {
    uint32_t header = 0, before = 0, latch = 0;
    std::array<Falling, FALLING_VALUES> falling = {};
    uint32_t count = 0;
};

/* the constant that parameter j of the header grows by each round, 0: it is no counter */
uint64_t step_of(const vir::Function *f, const FallingLoop &loop, uint32_t j)
{
    const vir::Insn &br = f->insns[vir::block_terminator(f, loop.latch)];
    const vir::Insn &next = f->insns[f->extra[br.c + j]];

    if (next.op != vir::Op::Add || next.type != vir::Type::I64 ||
        next.a != f->blocks[loop.header].first + j ||
        f->insns[next.b].op != vir::Op::Iconst)
        return 0;
    const vir::Insn &k = f->insns[next.b];
    return k.b | static_cast<uint64_t>(k.c) << 32;
}

/* the loop of `header`: its one latch, and the differences to make counters of */
bool falling_find(const vir::Function *f, const LoopFinder &finder,
                  uint32_t blocks, FallingLoop *loop)
{
    const vir::Block &header = f->blocks[loop->header];

    if (header.predecessor_count != 2 || !header.parameter_count ||
        header.parameter_count + FALLING_VALUES > FALLING_PARAMETERS)
        return false;
    loop->latch = f->extra[header.predecessor_first];
    if (loop->latch == loop->before)
        loop->latch = f->extra[header.predecessor_first + 1];
    if (f->insns[vir::block_terminator(f, loop->latch)].op != vir::Op::Br ||
        f->insns[vir::block_terminator(f, loop->before)].op != vir::Op::Br)
        return false;
    loop->count = 0;
    for (uint32_t i = 0; i < blocks; i++) {
        const vir::Block &k = f->blocks[finder.queue[i]];

        if (k.flags & vir::VirBlockFlagCold)
            continue;
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            const vir::Insn &in = f->insns[v];

            /* (a number that is made in front of the loop comes before its header) */
            if (in.op != vir::Op::Sub || in.type != vir::Type::I64 ||
                in.a >= header.first || in.b < header.first ||
                in.b >= header.first + header.parameter_count)
                continue;
            const uint32_t j = in.b - header.first;
            const uint64_t step = step_of(f, *loop, j);
            if (step && loop->count < FALLING_VALUES)
                loop->falling[loop->count++] = {
                    .value = v, .parameter = j, .step = step};
        }
    }
    return loop->count != 0;
}

uint32_t number_insert(vir::Editor &ed, uint64_t k, uint32_t at)
{
    return ed.insert({.op = vir::Op::Iconst,
                      .type = vir::Type::I64,
                      .b = static_cast<uint32_t>(k),
                      .c = static_cast<uint32_t>(k >> 32)},
                     at);
}

/* the edit of one loop */
struct FallingEdit {
    vir::Editor &ed;
    const FallingLoop &loop;
    uint32_t parameters = 0; /* the header's, before the edit */
    std::array<uint32_t, FALLING_VALUES> counters = {};

    void branch_make(uint32_t at, bool enters);
    void block_make(uint32_t b);
};

/* the br `at` to the header, with the first or the next value of each */
void FallingEdit::branch_make(uint32_t at, bool enters)
{
    vir::Function *f = ed.f;
    const vir::Insn br = f->insns[at];
    std::array<uint32_t, FALLING_PARAMETERS> arguments = {};

    for (uint32_t j = 0; j < parameters; j++)
        arguments[j] = f->extra[br.c + j];
    for (uint32_t i = 0; i < loop.count; i++) {
        const Falling &t = loop.falling[i];
        vir::Insn next = {.op = vir::Op::Sub,
                          .type = vir::Type::I64,
                          .a = f->insns[t.value].a,
                          .b = f->extra[br.c + t.parameter]};

        if (!enters) {
            next.op = vir::Op::Add;
            next.a = counters[i];
            next.b = number_insert(ed, uint64_t{0} - t.step, at);
        }
        /* (most counters start at 0) */
        const vir::Insn &first = f->insns[next.b];
        if (enters && first.op == vir::Op::Iconst && !first.b && !first.c)
            arguments[parameters + i] = next.a;
        else
            arguments[parameters + i] = ed.insert(next, at);
    }
    const uint32_t made =
        vir::extra_add(f, arguments.data(), parameters + loop.count);
    if (!made) {
        ed.failed = true;
        return;
    }
    f->insns[ed.copy(at)].c = made;
}

void FallingEdit::block_make(uint32_t b)
{
    vir::Function *f = ed.f;
    const vir::Block k = f->blocks[b];
    uint32_t v = k.first;

    ed.block_restart(b);
    for (; v < k.first + k.parameter_count; v++)
        ed.copy(v);
    if (b == loop.header)
        for (uint32_t i = 0; i < loop.count; i++) {
            const uint32_t t = loop.falling[i].value;

            counters[i] =
                ed.insert({.op = vir::Op::Bparam, .type = vir::Type::I64}, t);
            ed.replace(t, counters[i]);
        }
    for (; v < k.first + k.insn_count; v++) {
        const bool ends = v + 1 == k.first + k.insn_count;
        bool goes = false;

        for (uint32_t i = 0; i < loop.count; i++)
            goes = goes || loop.falling[i].value == v;
        if (ends && (b == loop.before || b == loop.latch))
            branch_make(v, b == loop.before);
        else if (!goes)
            ed.copy(v);
    }
}

bool falling_edit(vir::Function *f, vir::PassContext *ctx,
                  const FallingLoop &loop)
{
    std::array<uint32_t, FALLING_VALUES + 3> made = {loop.header, loop.latch,
                                                     loop.before};
    uint32_t count = 3;

    for (uint32_t i = 0; i < loop.count; i++)
        for (uint32_t b = 0; b < f->block_count; b++)
            if (loop.falling[i].value - f->blocks[b].first <
                f->blocks[b].insn_count)
                made[count++] = b;
    vir::Editor ed(f);
    FallingEdit edit = {.ed = ed,
                        .loop = loop,
                        .parameters = f->blocks[loop.header].parameter_count};
    for (uint32_t i = 0; i < count; i++) {
        bool again = false;

        for (uint32_t j = 0; j < i; j++)
            again = again || made[j] == made[i];
        if (!again)
            edit.block_make(made[i]);
    }
    ctx->changes += loop.count;
    return ed.finish();
}

} // namespace

bool falling_indexes_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    for (uint32_t edit = 0; edit < FALLING_EDITS; edit++) {
        if (!vir::cfg_build(f) || !vir::dominators_build(f))
            break;
        vir::Context *x = vir::context_get();
        LoopFinder finder = {
            .f = f, .in_loop = x->bs[6], .queue = x->bs[7], .stamp = 0};
        FallingLoop loop = {};
        bool found = false;

        for (uint32_t b = 0; b < f->block_count; b++)
            finder.in_loop[b] = 0;
        for (uint32_t h = f->block_count; h-- > 1 && !found;) {
            if (!f->blocks[h].parameter_count)
                continue;
            const uint32_t blocks = finder.find(h, &loop.before);
            loop.header = h;
            found = blocks && falling_find(f, finder, blocks, &loop);
        }
        if (!found)
            break;
        changed = true;
        if (!falling_edit(f, ctx, loop))
            break;
    }
    return changed;
}

} // namespace vir
