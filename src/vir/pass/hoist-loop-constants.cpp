/*
 * hoist-loop-constants (-fhoist-loop-constants): the constants of a loop that cost an instruction
 * each time round are made once in front of it.
 *
 *     for (i = 0; i < n; i++) a[i] = b[i] + 1.0f;     leaq b(%rip) and the float's load, each round
 *
 * A symbol's address, a float but +0 and a number that is no immediate (the shared rules
 * are loop-constants.h's), as an operand that loop-constants.h names: a call's callee and a block
 * copy's size stay constants.  At most loop_constants (target-traits.h) to a loop, since each holds
 * a register, and in a loop with a call, an atomic or a barrier (the register would have to survive
 * it) only floats, where calls keep some.  The loop
 * is a natural loop with a preheader (natural-loop.h); a loop the vectorizer took has its own
 * constants made.
 *
 * A loop with loops inside it is taken whole when the constants of all its blocks are few
 * (nest_constants in general registers): Shootout/sieve reads its array in both.  With more of them the
 * loops inside are looked at each on its own.
 *
 * A loop that is no natural one, an interpreter's, whose blocks go to one indirect jump: the symbol that they read is
 * made in the function's first block, where a symbol is two instructions (arm64).
 *
 * hoist-small-constants does the same with the numbers that one instruction makes each time they are
 * read, and runs late: the passes in front of it look for such a number as an operand (`x * 7`).
 *
 * The preheader is rebuilt on the editing layer (vir/edit.h) with the pinned values at its end, and
 * each block of the loop that reads one is rebuilt with that read replaced.
 */
#include <array>

#include "../vir-internal.h"
#include "loop-constants.h"
#include "natural-loop.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"

namespace vir
{

namespace
{

constexpr uint32_t HOIST_WORK = 256;

/* a constant to make in front of the loops whose preheader is pre, and the reads it replaces */
struct Pin {
    uint32_t pre, constant, made;
};
struct Read {
    uint32_t insn, slot, pin;
};

struct Work {
    std::array<Pin, HOIST_WORK> pins;
    std::array<Read, 4 * HOIST_WORK> reads;
    uint32_t pin_count, read_count;
};

/* the loop's reads of a constant worth a register, into W (the loop's pins first), of floats alone
   if it has calls, and outside the blocks covered already; false: some are left out, for want of
   registers */
bool hoist_loop_collect(const LoopFinder &finder, uint32_t pre, uint32_t count,
                        bool calls, bool small, const uint32_t *covered,
                        Work *work)
{
    const vir::Function *f = finder.f;
    uint32_t first_pin = work->pin_count, first_read = work->read_count;
    bool all = true;
    uint32_t pins_most = vir::target_traits(f).loop_constants;

    if (calls)
        pins_most = vir::target_traits(f).loop_floats_over_calls;
    for (uint32_t i = 0; i < count; i++) {
        const vir::Block *k = &f->blocks[finder.queue[i]];

        if (covered[finder.queue[i]])
            continue;
        for (uint32_t q = k->first + k->parameter_count;
             q < k->first + k->insn_count; q++) {
            const vir::Insn &in = f->insns[q];
            uint32_t m = vir::pinnable_operands(in);

            for (uint32_t s = 0; s < 3; s++) {
                uint32_t v = (&in.a)[s], j = first_pin;

                if (!(m >> s & 1) || v >= f->constant_count ||
                    !vir::constant_is_pinned(f, in, f->insns[v], small) ||
                    (calls && f->insns[v].op != vir::Op::Fconst))
                    continue;
                while (j < work->pin_count && work->pins[j].constant != v)
                    j++;
                if (j == work->pin_count) {
                    if (j - first_pin >= pins_most || j == HOIST_WORK) {
                        all = false;
                        continue;
                    }
                    work->pins[j] = Pin{.pre = pre, .constant = v, .made = 0};
                    work->pin_count++;
                }
                if (work->read_count == work->reads.size()) {
                    work->read_count = first_read;
                    work->pin_count = first_pin;
                    return false;
                }
                work->reads[work->read_count++] =
                    Read{.insn = q, .slot = s, .pin = j};
            }
        }
    }
    return all;
}

/* The loop of an interpreter: blocks that each end in the same indirect jump.  The symbol that most of them read, the
   table of their addresses, is made once, where the function starts */
void hoist_dispatch_collect(const vir::Function *f, Work *work)
{
    constexpr uint32_t BLOCKS = 8;
    uint32_t best = 0, most = 0;
    uint32_t *count = f->scratch;

    for (uint32_t v = 0; v < f->constant_count; v++)
        count[v] = 0;
    const auto goes_on = [&](uint32_t b) {
        const vir::Insn &out = f->insns[vir::block_terminator(f, b)];
        return b && out.op == vir::Op::Br &&
               f->insns[vir::block_terminator(f, out.a)].op == vir::Op::Ibr;
    };
    const auto each_read = [&](auto act) {
        for (uint32_t b = 0; b < f->block_count; b++) {
            const vir::Block &k = f->blocks[b];
            if (!vir::block_terminator(f, b) || !goes_on(b))
                continue;
            for (uint32_t q = k.first + k.parameter_count;
                 q < k.first + k.insn_count; q++)
                for (uint32_t s = 0; s < 3; s++) {
                    const uint32_t v = (&f->insns[q].a)[s];
                    if ((vir::pinnable_operands(f->insns[q]) >> s & 1) &&
                        v < f->constant_count &&
                        f->insns[v].op == vir::Op::Symaddr)
                        act(q, s, v);
                }
        }
    };
    each_read([&](uint32_t, uint32_t, uint32_t v) {
        if (++count[v] > most) {
            most = count[v];
            best = v;
        }
    });
    if (most < BLOCKS || work->pin_count == HOIST_WORK ||
        work->read_count + most > work->reads.size())
        return;
    const uint32_t pin = work->pin_count++;
    work->pins[pin] = Pin{.pre = 0, .constant = best, .made = 0};
    each_read([&](uint32_t q, uint32_t s, uint32_t v) {
        if (v == best)
            work->reads[work->read_count++] =
                Read{.insn = q, .slot = s, .pin = pin};
    });
}

/* of the pins from the first on, those that hold a general register */
uint32_t general_pins(const vir::Function *f, const Work &work, uint32_t first)
{
    uint32_t count = 0;

    for (uint32_t i = first; i < work.pin_count; i++)
        if (f->insns[work.pins[i].constant].op != vir::Op::Fconst)
            count++;
    return count;
}

/* `ptradd symbol, 0` is a pin that an earlier run made in front of a loop inside this one: it is
   this one's */
bool is_pin(const vir::Function *f, const vir::Insn &in)
{
    const vir::Insn &offset = f->insns[in.b];

    return in.op == vir::Op::Ptradd && offset.op == vir::Op::Iconst &&
           !offset.b && !offset.c;
}

/* the value that stands for constant c, made before instruction at (the preheader's br) */
uint32_t hoist_pin_make(vir::Editor &ed, const vir::Function *f, uint32_t c,
                        uint32_t at)
{
    const vir::Insn &k = f->insns[c];
    auto constant = [&](vir::Type ty, uint64_t u) {
        return ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                   .type = ty,
                                   .b = static_cast<uint32_t>(u),
                                   .c = static_cast<uint32_t>(u >> 32)},
                         at);
    };

    if (k.op == vir::Op::Symaddr)
        return ed.insert(vir::Insn{.op = vir::Op::Ptradd,
                                   .type = vir::Type::Ptr,
                                   .a = c,
                                   .b = constant(vir::Type::I64, 0)},
                         at);
    if (k.op == vir::Op::Iconst)
        return ed.insert(vir::Insn{.op = vir::Op::Add,
                                   .type = k.type,
                                   .a = c,
                                   .b = constant(k.type, 0)},
                         at);
    return vir::float_constant_make(ed, k, at);
}

/* the blocks that change rebuilt, the preheaders in front of their loops (a lower number) */
bool hoist_apply(vir::Function *f, vir::PassContext *ctx, Work *work,
                 uint32_t *rebuild)
{
    uint32_t nb = f->block_count;

    for (uint32_t b = 0; b < nb; b++)
        rebuild[b] = 0;
    for (uint32_t i = 0; i < work->pin_count; i++)
        rebuild[work->pins[i].pre] = 1;
    for (uint32_t i = 0; i < work->read_count; i++)
        for (uint32_t b = 0; b < nb; b++)
            if (work->reads[i].insn >= f->blocks[b].first &&
                work->reads[i].insn <
                    f->blocks[b].first + f->blocks[b].insn_count)
                rebuild[b] = 1;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t first = k->first, np = k->parameter_count,
                 t = vir::block_terminator(f, b);

        if (!rebuild[b])
            continue;
        ed.block_restart(b);
        for (uint32_t v = first; v < first + np; v++)
            ed.copy(v);
        for (uint32_t v = first + np; v < t; v++) {
            uint32_t pinned = 0;

            for (uint32_t i = 0; i < work->read_count; i++)
                if (work->reads[i].insn == v && is_pin(f, f->insns[v]))
                    pinned = work->pins[work->reads[i].pin].made;
            if (pinned) {
                ed.replace(v, pinned);
                continue;
            }
            /* (a copy keeps the instruction's debug anchor; its operands are read afterwards) */
            uint32_t c = ed.copy(v);

            for (uint32_t i = 0; i < work->read_count; i++)
                if (work->reads[i].insn == v)
                    (&f->insns[c].a)[work->reads[i].slot] =
                        work->pins[work->reads[i].pin].made;
        }
        for (uint32_t i = 0; i < work->pin_count; i++)
            if (work->pins[i].pre == b && !work->pins[i].made)
                work->pins[i].made =
                    hoist_pin_make(ed, f, work->pins[i].constant, t);
        ed.copy(t);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

bool loop_constants_hoist(vir::Function *f, vir::PassContext *ctx, bool small)
{
    if (ctx->no_hoist_loop_constants || !vir::dominators_build(f))
        return false;
    vir::Context *x = vir::context_get();
    static thread_local Work work;
    LoopFinder finder = {
        .f = f, .in_loop = x->bs[6], .queue = x->bs[7], .stamp = 0};
    uint32_t nb = f->block_count;
    const vir::TargetTraits &traits = vir::target_traits(f);

    uint32_t *covered = x->bs[10]; /* the block is in a loop that was taken */

    work.pin_count = work.read_count = 0;
    for (uint32_t b = 0; b < nb; b++)
        finder.in_loop[b] = covered[b] = 0;
    /* (the loops with calls last: what is left outside the loops in them) */
    for (const bool calls : {false, true}) {
        if (calls && !traits.loop_floats_over_calls)
            break;
        for (uint32_t h = 1; h < nb; h++) {
            uint32_t pre = 0, count = 0;

            if (covered[h] || f->blocks[h].predecessor_count != 2 ||
                !(count = finder.find(h, &pre)) ||
                loop_is_plain(f, finder, count) == calls)
                continue;
            const uint32_t pins = work.pin_count, reads = work.read_count;
            const bool all = hoist_loop_collect(finder, pre, count, calls,
                                                small, covered, &work);
            if (!calls &&
                (!all || general_pins(f, work, pins) > traits.nest_constants) &&
                !loop_is_innermost(finder, h, count)) {
                work.pin_count = pins;
                work.read_count = reads;
                continue;
            }
            for (uint32_t i = 0; i < count; i++)
                covered[finder.queue[i]] = 1;
        }
    }
    if (!small && traits.symbols_cost_two)
        hoist_dispatch_collect(f, &work);
    if (!work.read_count)
        return false;
    hoist_apply(f, ctx, &work, x->bs[10]); /* (a failure is vir::is_failed) */
    return true;
}

} // namespace

bool hoist_loop_constants_run(vir::Function *f, vir::PassContext *ctx)
{
    return loop_constants_hoist(f, ctx, false);
}

bool hoist_small_constants_run(vir::Function *f, vir::PassContext *ctx)
{
    return vir::target_traits(f).small_constants_cost &&
           loop_constants_hoist(f, ctx, true);
}

} // namespace vir
