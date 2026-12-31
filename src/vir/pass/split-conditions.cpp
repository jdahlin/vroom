/*
 * split-conditions (from -O1): a branch on `a && b` or `a || b` whose way is expected is a branch on
 * each (what LLVM's SelectionDAGBuilder does with them, FindMergedConditions).
 *
 *     v3:i32 = select v1, v2, 0              brif v1, b3, b2 likely
 *     brif v3, b1, b2 likely          =>   b3:
 *                                            brif v2, b1, b2 likely
 *
 * The usual source is an inline function that returns such a condition: alone, it makes a value of
 * it (if-conversion); its caller only branches.  The value costs a setcc, a cmov and a test, and
 * the branch waits for both conditions.
 *
 * Only where the branch has a hint: then each condition nearly always goes one way too.  Without
 * one, either may be the unpredictable half that if-conversion made a value of on purpose.
 *
 * In front of branch-sink, which then makes the second condition on its own way.
 */
#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

#include <stdlib.h>

namespace vir
{

namespace
{

constexpr uint16_t HINTS = vir::VirInsnFlagLikely | vir::VirInsnFlagUnlikely;

/* the choice of block b that its branch alone tests and one of whose sides is a constant; 0: none.
   `readers`: how many instructions read each value */
uint32_t tested_choice(const vir::Function *f, uint32_t b,
                       const uint32_t *readers)
{
    const uint32_t jump = vir::block_terminator(f, b);
    if (!jump)
        return 0;
    const vir::Insn &out = f->insns[jump];

    if (out.op != vir::Op::Brif || !(out.flags & HINTS) || out.b == out.c)
        return 0;
    const vir::Insn &in = f->insns[out.a];
    int64_t k = 0;
    if (in.op != vir::Op::Select || in.type != vir::Type::I32 ||
        readers[out.a] != 1 || out.a < f->blocks[b].first)
        return 0;
    return vir::alias::signed_constant(f, in.b, &k) !=
                   vir::alias::signed_constant(f, in.c, &k)
               ? out.a
               : 0;
}

/* one round: the second condition may be such a choice itself */
bool conditions_split(vir::Function *f, vir::PassContext *ctx)
{
    const uint32_t blocks = f->block_count;
    common::AutoFree memory =
        static_cast<uint32_t *>(calloc(f->insn_count, sizeof(uint32_t)));
    uint32_t *readers = memory;
    bool found = false;

    if (!readers)
        return false;
    for (uint32_t v = 0; v < f->insn_count; v++) {
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        while (const uint32_t *o = vir::operand_iterator_next(&it))
            readers[*o]++;
    }
    for (uint32_t b = 0; b < blocks && !found; b++) {
        found = tested_choice(f, b, readers);
    }
    if (!found)
        return false;

    vir::Editor ed(f);
    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t jump = vir::block_terminator(f, b);
        const uint32_t choice = tested_choice(f, b, readers);
        int64_t k = 0;

        if (!choice)
            continue;
        const vir::Insn out = f->insns[jump], select = f->insns[choice];
        const bool decided_by_true =
            vir::alias::signed_constant(f, select.b, &k);
        if (!decided_by_true)
            vir::alias::signed_constant(f, select.c, &k);
        const uint32_t decided = k ? out.b : out.c;
        const bool expected =
            (decided == out.b) == !!(out.flags & vir::VirInsnFlagLikely);

        const uint32_t rest = ed.block_add(old.flags & vir::VirBlockFlagCold);
        vir::Insn second = out;
        second.a = decided_by_true ? select.c : select.b;
        /* a choice itself: it goes along, and the next round finds it */
        const uint32_t inner = second.a;
        const bool goes_along = f->insns[inner].op == vir::Op::Select &&
                                inner >= old.first && readers[inner] == 1;
        if (goes_along)
            second.a = ed.copy(inner);
        ed.insert(second, jump);

        ed.block_restart(b);
        for (uint32_t v = old.first; v < jump; v++)
            if (v != choice && !(goes_along && v == inner))
                ed.copy(v);
        vir::Insn first = out;
        first.a = select.a;
        first.b = decided_by_true ? decided : rest;
        first.c = decided_by_true ? rest : decided;
        /* the way that decides alone is not the expected one: the other is.  Where it is, either
           condition may be what decides */
        first.flags = static_cast<uint16_t>(first.flags & ~HINTS);
        if (!expected)
            first.flags |= decided_by_true ? vir::VirInsnFlagUnlikely
                                           : vir::VirInsnFlagLikely;
        ed.insert(first, jump);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

bool split_conditions_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    while (conditions_split(f, ctx))
        changed = true;
    return changed;
}

} // namespace vir
