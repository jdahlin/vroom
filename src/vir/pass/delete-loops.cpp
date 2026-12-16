/*
 * delete-loops: a loop that ends, has no effect and computes nothing read after it goes, as
 * clang's loop-deletion: `for (i = 0; i < n; ++i);`, a sum nothing reads.  The header branches
 * to the loop's exit instead, and canon drops what is no longer reached.
 *
 * A loop here has one back edge and no cycle inside (an inner loop goes first, then the outer
 * one).  That it ends is proven, not assumed (VIR does not say whether the source's language
 * lets a loop be taken to end): a branch of the header or the latch leaves the loop on a
 * header parameter the latch advances by a constant, compared with a value from outside.
 */
#include <array>
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t NONE = VIR_BLOCK_NONE;
/* a larger loop is left alone (has_inner_cycle recurses once per block) */
constexpr uint32_t LOOP_BLOCKS = 64;

/* a block's state in Loop::mark */
constexpr uint32_t OUTSIDE = 0, INSIDE = 1, ON_PATH = 2, DONE = 3;

struct Loop {
    uint32_t header = 0, latch = 0;
    uint32_t *mark = nullptr; /* per block */
    uint32_t *list = nullptr; /* the loop's blocks */
    uint32_t count = 0;
    uint32_t exit = NONE,
             exit_branch = 0; /* the block behind it and a br or brif to it */
};

uint32_t predecessor(const vir::Function *f, uint32_t b, uint32_t i)
{
    return f->extra[f->blocks[b].predecessor_first + i];
}

bool in_loop(const vir::Function *f, const Loop *L, uint32_t v)
{
    if (v < f->constant_count)
        return false;
    for (uint32_t i = 0; i < L->count; i++) {
        const vir::Block &k = f->blocks[L->list[i]];

        if (v >= k.first && v < k.first + k.insn_count)
            return true;
    }
    return false;
}

/* the blocks that reach the latch without passing the header */
void loop_collect(const vir::Function *f, Loop *L)
{
    L->count = 0;
    L->mark[L->header] = INSIDE;
    L->list[L->count++] = L->header;
    if (L->latch != L->header) {
        L->mark[L->latch] = INSIDE;
        L->list[L->count++] = L->latch;
    }
    for (uint32_t i = 1; i < L->count; i++) {
        uint32_t b = L->list[i];

        for (uint32_t j = 0; j < f->blocks[b].predecessor_count; j++) {
            uint32_t p = predecessor(f, b, j);

            if (L->mark[p] == OUTSIDE) {
                L->mark[p] = INSIDE;
                L->list[L->count++] = p;
            }
        }
    }
}

/* whether a cycle that does not pass the header is reachable from b */
bool has_inner_cycle(vir::Function *f, Loop *L, uint32_t b)
{
    uint32_t t = vir::block_terminator(f, b);
    vir::OperandIterator it = {};

    L->mark[b] = ON_PATH;
    vir::operand_iterator_init(&it, f, &f->insns[t], true);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
        uint32_t s = *o;

        if (s == L->header || L->mark[s] == OUTSIDE || L->mark[s] == DONE)
            continue;
        if (L->mark[s] == ON_PATH || has_inner_cycle(f, L, s))
            return true;
    }
    L->mark[b] = DONE;
    return false;
}

/* whether the loop only computes, and every edge out of it goes to one block */
bool effect_free(vir::Function *f, Loop *L)
{
    L->exit = NONE;
    for (uint32_t i = 0; i < L->count; i++) {
        uint32_t b = L->list[i];
        const vir::Block &k = f->blocks[b];
        uint32_t t = vir::block_terminator(f, b);

        if (!t || (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
            return false;
        for (uint32_t v = k.first + k.parameter_count; v < t; v++)
            if (f->insns[v].op != vir::Op::Nop && !vir::value_removable(f, v))
                return false;
        vir::Op op = f->insns[t].op;

        if (op != vir::Op::Br && op != vir::Op::Brif && op != vir::Op::Switch)
            return false;
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
            if (L->mark[*o] != OUTSIDE)
                continue;
            /* (an exit with parameters is reached through a br of its own, which passes them) */
            if (L->exit != NONE &&
                (L->exit != *o || f->blocks[*o].parameter_count))
                return false;
            L->exit = *o;
            L->exit_branch = t;
        }
    }
    if (L->exit == NONE)
        return false;
    /* what the exit is given is from before the loop */
    const vir::Insn &out = f->insns[L->exit_branch];

    for (uint32_t i = 0; i < f->blocks[L->exit].parameter_count; i++)
        if (out.op != vir::Op::Br || in_loop(f, L, f->extra[out.c + i]))
            return false;
    return true;
}

/* nothing outside the loop reads what it defines */
bool values_unused_outside(vir::Function *f, const Loop *L)
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        if (L->mark[b] != OUTSIDE)
            continue;
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            vir::OperandIterator it = {};

            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                if (in_loop(f, L, *o))
                    return false;
        }
    }
    return true;
}

/* whether v is header parameter p advanced: p + step, or p - step */
bool advances(const vir::Function *f, uint32_t v, uint32_t p, int64_t *step)
{
    const vir::Insn &in = f->insns[v];

    if ((in.op != vir::Op::Add && in.op != vir::Op::Sub) || in.a != p ||
        !vir::alias::integer_constant(f, in.b, step) || !*step ||
        *step == INT64_MIN)
        return false;
    if (in.op == vir::Op::Sub)
        *step = -*step;
    return true;
}

/* whether `x <stay> bound` with x advancing by step cannot hold for ever */
bool ends(vir::IntCondition stay, int64_t step, uint16_t flags)
{
    bool one = step == 1 || step == -1, nsw = flags & vir::VirInsnFlagNsw,
         nuw = flags & vir::VirInsnFlagNuw;

    switch (stay) {
    case vir::IntCondition::Ne:
        return one;
    case vir::IntCondition::Slt:
        return step > 0 && (one || nsw);
    case vir::IntCondition::Ult:
        return step > 0 && (one || nuw);
    case vir::IntCondition::Sgt:
        return step < 0 && (one || nsw);
    case vir::IntCondition::Ugt:
        return step < 0 && (one || nuw);
    case vir::IntCondition::Sle:
        return step > 0 && nsw;
    case vir::IntCondition::Sge:
        return step < 0 && nsw;
    case vir::IntCondition::Ule:
        return step > 0 && nuw;
    default: /* x >= 0 unsigned and x == bound: nothing to conclude */
        return false;
    }
}

vir::IntCondition inverse(vir::IntCondition c)
{
    using enum vir::IntCondition;
    static constexpr std::array table = {Ne,  Eq,  Sge, Sgt, Sle,
                                         Slt, Uge, Ugt, Ule, Ult};

    return table[std::to_underlying(c)];
}

vir::IntCondition swapped(vir::IntCondition c)
{
    using enum vir::IntCondition;
    static constexpr std::array table = {Eq,  Ne,  Sgt, Sge, Slt,
                                         Sle, Ugt, Uge, Ult, Ule};

    return table[std::to_underlying(c)];
}

/* whether the branch that ends b leaves the loop sooner or later */
bool exit_is_reached(const vir::Function *f, const Loop *L, uint32_t b)
{
    uint32_t t = vir::block_terminator(f, b);
    const vir::Insn &branch = f->insns[t];

    if (branch.op != vir::Op::Brif ||
        (L->mark[branch.b] == OUTSIDE) == (L->mark[branch.c] == OUTSIDE))
        return false;
    const vir::Insn &compare = f->insns[branch.a];

    if (compare.op != vir::Op::Icmp)
        return false;
    vir::IntCondition stay = vir::int_condition(&compare);

    if (L->mark[branch.b] == OUTSIDE)
        stay = inverse(stay);
    const vir::Block &header = f->blocks[L->header];
    const vir::Insn &latch = f->insns[vir::block_terminator(f, L->latch)];

    for (uint32_t side = 0; side < 2; side++) {
        uint32_t x = compare.a, bound = compare.b;
        vir::IntCondition c = stay;

        if (side)
            x = compare.b, bound = compare.a, c = swapped(stay);
        if (in_loop(f, L, bound))
            continue;
        for (uint32_t i = 0; i < header.parameter_count; i++) {
            uint32_t p = header.first + i, next = 0;
            int64_t step = 0;

            if (latch.op == vir::Op::Br)
                next = f->extra[latch.c + i];
            else
                continue;
            if ((x == p || x == next) && advances(f, next, p, &step) &&
                ends(c, step, f->insns[next].flags))
                return true;
        }
    }
    return false;
}

/* whether a block every round passes (it dominates the latch) leaves the loop in the end */
bool loop_ends(const vir::Function *f, const Loop *L)
{
    for (uint32_t i = 0; i < L->count; i++)
        if (vir::block_dominates(f, L->list[i], L->latch) &&
            exit_is_reached(f, L, L->list[i]))
            return true;
    return false;
}

/* the header passes nothing on and branches to the exit */
bool loop_delete(vir::Function *f, const Loop *L)
{
    const vir::Insn &out = f->insns[L->exit_branch];
    uint32_t args = 0, n = f->blocks[L->exit].parameter_count,
             terminator = vir::block_terminator(f, L->header);

    if (n)
        args = out.c; /* (the same values, a list of its own is not needed) */
    vir::Editor ed(f);
    vir::Block header = f->blocks[L->header];

    for (uint32_t i = 0; i < L->count; i++)
        ed.debug_values_none(L->list[i], false);
    ed.block_restart(L->header);
    for (uint32_t i = 0; i < header.parameter_count; i++)
        ed.copy(header.first + i);
    ed.insert(vir::Insn{.op = vir::Op::Br,
                        .type = vir::Type::Void,
                        .a = L->exit,
                        .c = args},
              terminator);
    return ed.finish();
}

/* deletes one loop of f; false when none can go */
bool delete_one(vir::Function *f)
{
    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    Loop L = {.mark = vir::context_get()->auxiliary, .list = f->scratch};

    for (L.header = 0; L.header < f->block_count; L.header++) {
        const vir::Block &k = f->blocks[L.header];
        uint32_t back_edges = 0;

        for (uint32_t j = 0; j < k.predecessor_count; j++) {
            uint32_t p = predecessor(f, L.header, j);

            if (vir::block_dominates(f, L.header, p))
                back_edges++, L.latch = p;
        }
        if (back_edges != 1)
            continue;
        for (uint32_t b = 0; b < f->block_count; b++)
            L.mark[b] = OUTSIDE;
        loop_collect(f, &L);
        if (L.count > LOOP_BLOCKS || !effect_free(f, &L) || !loop_ends(f, &L) ||
            has_inner_cycle(f, &L, L.header) || !values_unused_outside(f, &L))
            continue;
        return loop_delete(f, &L);
    }
    return false;
}

} // namespace

bool delete_loops_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    while (delete_one(f)) {
        ctx->changes++;
        changed = true;
    }
    return changed;
}

} // namespace vir
