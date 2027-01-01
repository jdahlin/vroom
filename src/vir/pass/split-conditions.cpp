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
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint16_t HINTS = vir::VirInsnFlagLikely | vir::VirInsnFlagUnlikely;

/* v, in the block that begins at `first`, is a choice that one instruction reads and one of whose sides is a
   constant.  `readers`: how many instructions read each value */
bool is_choice(const vir::Function *f, uint32_t v, uint32_t first,
               const uint32_t *readers)
{
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    return in.op == vir::Op::Select && in.type == vir::Type::I32 &&
           readers[v] == 1 && v >= first &&
           vir::alias::signed_constant(f, in.b, &k) !=
               vir::alias::signed_constant(f, in.c, &k);
}

/* the choice that the branch of block b tests; 0: none */
uint32_t tested_choice(const vir::Function *f, uint32_t b,
                       const uint32_t *readers)
{
    const uint32_t jump = vir::block_terminator(f, b);
    if (!jump)
        return 0;
    const vir::Insn &out = f->insns[jump];

    if (out.op != vir::Op::Brif || !(out.flags & HINTS) || out.b == out.c ||
        !is_choice(f, out.a, f->blocks[b].first, readers))
        return 0;
    return out.a;
}

} // namespace

bool split_conditions_run(vir::Function *f, vir::PassContext *ctx)
{
    const uint32_t blocks = f->block_count;
    uint32_t *readers = f->scratch;
    bool found = false;

    vir::uses_count(f, readers);
    for (uint32_t b = 0; b < blocks && !found; b++) {
        found = tested_choice(f, b, readers);
    }
    if (!found)
        return false;

    vir::Editor ed(f);
    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t jump = vir::block_terminator(f, b);
        uint32_t choice = tested_choice(f, b, readers);

        if (!choice)
            continue;
        vir::Insn out = f->insns[jump], head = {};
        /* (the second condition may be such a choice itself: one block for each) */
        for (bool is_head = true; choice; is_head = false) {
            const vir::Insn select = f->insns[choice];
            int64_t k = 0;
            const bool decided_by_true =
                vir::alias::signed_constant(f, select.b, &k);
            if (!decided_by_true)
                vir::alias::signed_constant(f, select.c, &k);
            const uint32_t decided = k ? out.b : out.c;
            const bool expected =
                (decided == out.b) == !!(out.flags & vir::VirInsnFlagLikely);
            const uint32_t rest = f->block_count;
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
            if (is_head)
                head = first;
            else
                ed.insert(first, jump);
            readers[choice] = 0; /* (it goes) */
            ed.block_add(old.flags & vir::VirBlockFlagCold);
            out.a = decided_by_true ? select.c : select.b;
            choice = 0;
            if (is_choice(f, out.a, old.first, readers))
                choice = out.a;
        }
        /* (another choice is made where it is tested) */
        const uint32_t last = out.a;
        if (f->insns[last].op == vir::Op::Select && last >= old.first &&
            readers[last] == 1) {
            readers[last] = 0;
            out.a = ed.copy(last);
        }
        ed.insert(out, jump);

        ed.block_restart(b);
        for (uint32_t v = old.first; v < jump; v++)
            if (f->insns[v].op != vir::Op::Select || readers[v])
                ed.copy(v);
        ed.insert(head, jump);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
