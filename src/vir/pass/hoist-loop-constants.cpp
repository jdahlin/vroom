/*
 * hoist-loop-constants (-fhoist-loop-constants): the constants of an innermost loop that cost an
 * instruction each time round are made once in front of it.
 *
 *     for (i = 0; i < n; i++) a[i] = b[i] + 1.0f;     leaq b(%rip) and the float's load, each round
 *
 * A symbol's address, a float but +0 and a compare's bound that is no immediate (the shared rules
 * are loop-constants.h's), as an operand that loop-constants.h names: a call's callee and a block
 * copy's size stay constants.  At most HOIST_PINS to a loop, since each holds a register, and none
 * in a loop with a call, an atomic or a barrier (the register would have to survive it).  The loop
 * is a natural loop with a preheader (natural-loop.h) that has no loop inside it and whose header
 * tests at its top (a `brif`); a loop the vectorizer took has its own constants made.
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

namespace vir
{

namespace
{

constexpr uint32_t HOIST_PINS = 6, HOIST_WORK = 256;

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

/* the loop's blocks hold no call, atomic, barrier or asm (a pinned value would have to live
   across it) */
bool hoist_loop_is_plain(const vir::Function *f, const LoopFinder &L,
                         uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        const vir::Block *k = &f->blocks[L.queue[i]];

        for (uint32_t v = k->first; v < vir::block_terminator(f, L.queue[i]);
             v++)
            if (vir::opcode_info(f->insns[v].op).effects &
                (vir::VirEffectC | vir::VirEffectA | vir::VirEffectT))
                return false;
    }
    return true;
}

/* no other loop inside the loop of header h: a block of it with a back edge to another block */
bool hoist_loop_is_innermost(const LoopFinder &L, uint32_t h, uint32_t count)
{
    const vir::Function *f = L.f;

    for (uint32_t i = 1; i < count; i++) {
        const vir::Block *k = &f->blocks[L.queue[i]];

        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t p = f->extra[k->predecessor_first + j];

            if (L.dominates(L.queue[i], p))
                return false;
        }
    }
    return L.queue[0] == h;
}

/* the loop's reads of a constant worth a register, into W (the loop's pins first) */
void hoist_loop_collect(const LoopFinder &L, bool x64, uint32_t pre,
                        uint32_t count, Work *W)
{
    const vir::Function *f = L.f;
    uint32_t first_pin = W->pin_count, first_read = W->read_count;

    for (uint32_t i = 0; i < count; i++) {
        const vir::Block *k = &f->blocks[L.queue[i]];

        for (uint32_t q = k->first + k->parameter_count;
             q < k->first + k->insn_count; q++) {
            const vir::Insn &in = f->insns[q];
            uint32_t m = vir::pinnable_operands(in);

            for (uint32_t s = 0; s < 3; s++) {
                uint32_t v = (&in.a)[s], j = first_pin;

                if (!(m >> s & 1) || v >= f->constant_count ||
                    !vir::constant_is_pinned(x64, in, f->insns[v]))
                    continue;
                while (j < W->pin_count && W->pins[j].constant != v)
                    j++;
                if (j == W->pin_count) {
                    if (j - first_pin == HOIST_PINS || j == HOIST_WORK)
                        continue;
                    W->pins[j] = Pin{.pre = pre, .constant = v, .made = 0};
                    W->pin_count++;
                }
                if (W->read_count == W->reads.size()) {
                    W->read_count = first_read;
                    W->pin_count = first_pin;
                    return;
                }
                W->reads[W->read_count++] =
                    Read{.insn = q, .slot = s, .pin = j};
            }
        }
    }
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
    if (k.type == vir::Type::F32)
        return ed.insert(vir::Insn{.op = vir::Op::Bitcast,
                                   .type = vir::Type::F32,
                                   .a = constant(vir::Type::I32, k.b)},
                         at);
    return ed.insert(
        vir::Insn{.op = vir::Op::Bitcast,
                  .type = vir::Type::F64,
                  .a = constant(vir::Type::I64, static_cast<uint64_t>(k.b) |
                                                    static_cast<uint64_t>(k.c)
                                                        << 32)},
        at);
}

/* the blocks that change rebuilt, the preheaders in front of their loops (a lower number) */
bool hoist_apply(vir::Function *f, vir::PassContext *ctx, Work *W,
                 uint32_t *rebuild)
{
    uint32_t nb = f->block_count;

    for (uint32_t b = 0; b < nb; b++)
        rebuild[b] = 0;
    for (uint32_t i = 0; i < W->pin_count; i++)
        rebuild[W->pins[i].pre] = 1;
    for (uint32_t i = 0; i < W->read_count; i++)
        for (uint32_t b = 0; b < nb; b++)
            if (W->reads[i].insn >= f->blocks[b].first &&
                W->reads[i].insn < f->blocks[b].first + f->blocks[b].insn_count)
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
            vir::Insn y = f->insns[v];
            bool changed = false;

            for (uint32_t i = 0; i < W->read_count; i++)
                if (W->reads[i].insn == v) {
                    (&y.a)[W->reads[i].slot] = W->pins[W->reads[i].pin].made;
                    changed = true;
                }
            if (changed)
                ed.replace(v, ed.insert(y, v));
            else
                ed.copy(v);
        }
        for (uint32_t i = 0; i < W->pin_count; i++)
            if (W->pins[i].pre == b && !W->pins[i].made)
                W->pins[i].made = hoist_pin_make(ed, f, W->pins[i].constant, t);
        ed.copy(t);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

bool hoist_loop_constants_run(vir::Function *f, vir::PassContext *ctx)
{
    if (ctx->no_hoist_loop_constants || !vir::dominators_build(f))
        return false;
    vir::Context *x = vir::context_get();
    static thread_local Work W;
    LoopFinder L = {.f = f, .in_loop = x->bs[6], .queue = x->bs[7], .stamp = 0};
    uint32_t nb = f->block_count;
    bool x64 = f->target == vir::Target::X8664linux;

    W.pin_count = W.read_count = 0;
    for (uint32_t b = 0; b < nb; b++)
        L.in_loop[b] = 0;
    for (uint32_t h = nb; h-- > 1;) {
        uint32_t pre = 0, count = 0, t = vir::block_terminator(f, h);

        if (f->blocks[h].predecessor_count != 2 || !t ||
            f->insns[t].op != vir::Op::Brif || !(count = L.find(h, &pre)) ||
            !hoist_loop_is_innermost(L, h, count) ||
            !hoist_loop_is_plain(f, L, count))
            continue;
        hoist_loop_collect(L, x64, pre, count, &W);
    }
    if (!W.read_count)
        return false;
    hoist_apply(f, ctx, &W, x->bs[10]); /* (a failure is vir::is_failed) */
    return true;
}

} // namespace vir
