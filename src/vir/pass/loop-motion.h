/*
 * Values moved out of a loop, to the end of the block in front of it: what hoist-loop-loads and
 * hoist-loop-values share once they have chosen them.
 */
#pragma once
#include "loop-accesses.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

struct LoopMotion : LoopAccesses {
    static constexpr uint32_t LEAVES = 1, COMES = 2;
    uint32_t *rebuild =
        nullptr; /* per block: whether values leave it, or come */
};

inline void motion_begin(LoopMotion *motion, uint32_t *rebuild)
{
    motion->rebuild = rebuild;
    for (uint32_t b = 0; b < motion->f->block_count; b++)
        rebuild[b] = 0;
}

/* v leaves its block for the end of block pre (the block it is in then is where it came from) */
inline void motion_move(LoopMotion *motion, uint32_t v, uint32_t pre)
{
    if (!(motion->home[v] & HOIST_MOVED))
        motion->rebuild[hoist_home(motion, v)] |= LoopMotion::LEAVES;
    motion->home[v] = pre | HOIST_MOVED;
    motion->rebuild[pre] |= LoopMotion::COMES;
}

/* v with its operands as the edit has them; false: it has a list of them, or is no pure value */
inline bool motion_value(const vir::Editor &ed, uint32_t v, vir::Insn *value)
{
    *value = ed.f->insns[v];
    if ((vir::opcode_info(value->op).effects &
         ~static_cast<uint32_t>(vir::VirEffectF | vir::VirEffectUf)) !=
        vir::VirEffectP)
        return false;
    vir::OperandIterator it = {};
    vir::operand_iterator_init(&it, ed.f, value, false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
        if (o != &value->a && o != &value->b && o != &value->c)
            return false;
        *o = ed.resolve(*o);
    }
    return true;
}

/* a value among the last of the open block that is v's too, else 0.  Copies of an address, one for
   each access that is to fold it, are one once they are in front of the loop: two would take two
   registers, and a store and the next round's load through different ones are not seen to meet by
   x86 cores that match them by register */
inline uint32_t motion_equal(const vir::Editor &ed, uint32_t v)
{
    constexpr uint32_t LAST = 64;
    const vir::Block &k = ed.f->blocks[ed.open];
    const uint32_t end = k.first + k.insn_count;
    uint32_t first = k.first + k.parameter_count;
    vir::Insn wanted = {}, other = {};

    if (end > first + LAST)
        first = end - LAST;
    if (!motion_value(ed, v, &wanted))
        return 0;
    for (uint32_t w = end; w-- > first;)
        if (ed.f->insns[w].op == wanted.op && motion_value(ed, w, &other) &&
            other.type == wanted.type && other.flags == wanted.flags &&
            other.a == wanted.a && other.b == wanted.b && other.c == wanted.c)
            return w;
    return 0;
}

/* the function with the moved values where they went; false: it could not be rebuilt */
inline bool motion_apply(const LoopMotion *motion, vir::PassContext *ctx)
{
    vir::Function *f = motion->f;
    const uint32_t values = f->insn_count, blocks = f->block_count;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t first = k->first, np = k->parameter_count,
                 t = vir::block_terminator(f, b);

        if (!motion->rebuild[b])
            continue;
        ed.block_restart(b);
        for (uint32_t v = first; v < first + np; v++)
            ed.copy(v);
        for (uint32_t v = first + np; v < t; v++)
            if (!(motion->home[v] & HOIST_MOVED))
                ed.copy(v);
        /* (in order of number, which keeps definitions before uses) */
        if (motion->rebuild[b] & LoopMotion::COMES)
            for (uint32_t v = f->constant_count; v < values; v++)
                if ((motion->home[v] & HOIST_MOVED) &&
                    hoist_home(motion, v) == b) {
                    const uint32_t made = motion_equal(ed, v);
                    if (made)
                        ed.replace(v, made);
                    else
                        ed.copy(v);
                }
        ed.copy(t);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
