/*
 * layout.c: block placement shared by the lowerings: chase blocks that only jump, order blocks,
 * rotate tested loop headers below their bodies, and decide which entry tests to duplicate
 * (include/vir/layout.h).
 *
 * The order is the one the code is emitted in: loops stay contiguous, a loop whose header is only a
 * test is rotated so the back edge is the conditional branch, and `chase` skips empty blocks so that
 * a branch targets the real destination.  The module allocates nothing (the caller owns the arrays,
 * f->block_count entries each) and emits no CPU code: the lowering still emits its own instructions and edge
 * copies from this plan.  -fno-rotate-loops turns rotation off.  A lowering that follows the plan
 * without duplicating the test on entry edges when vir_layout_duplicate asks produces wrong
 * control flow.
 */
#include "vir-internal.h"
#include "vir/layout.h"
#include "common/span.h"

namespace vir
{

struct LayoutState {
    const vir::Function *function;
    const vir::Loops *loops;
    const uint32_t *chase;
    uint32_t *order, *rotation;
};

static bool layout_block_is_lone_branch(const vir::Function *f,
                                        const vir::AllocOut *o, uint32_t t)
{
    const vir::Block *k = &f->blocks[t];
    const vir::Insn *in = &f->insns[k->first];
    /* The save point may have allocator edits even in a lone branch. */
    if (k->parameter_count || k->insn_count != 1 || in->op != vir::Op::Br ||
        (k->flags & vir::VirBlockFlagAddr) ||
        o->block_offsets[f->block_count + 1 + t] !=
            o->block_offsets[f->block_count + 2 + t])
        return false;
    uint32_t g = o->edge_indices[o->slot_offsets[t]];
    return g == vir::BLOCK_NONE || !o->edge[g].count;
}

/* The target of every block; in a cycle of lone brs the block the walk reaches twice stays */
void layout_chases_compute(const vir::Function *f, const vir::AllocOut *o,
                           uint32_t *c, uint32_t *path)
{
    uint32_t nb = f->block_count;
    const uint32_t todo = UINT32_MAX, busy = UINT32_MAX - 1;

    for (auto &entry : common::vspan(c, nb))
        entry = todo;
    for (uint32_t b = 0; b < nb; b++) {
        uint32_t t = b, n = 0, r = 0;

        for (;;) {
            if (c[t] == busy) {
                r = t;
                break;
            }
            if (c[t] != todo) {
                r = c[t];
                break;
            }
            if (!vir::layout_block_is_lone_branch(f, o, t)) {
                r = t;
                break;
            }
            c[t] = busy;
            path[n++] = t;
            t = f->insns[f->blocks[t].first].a;
        }
        if (c[t] == busy || c[t] == todo) {
            c[t] = r;
        }
        while (n)
            c[path[--n]] = r;
    }
}

static bool layout_block_is_plain(const vir::Function *f, uint32_t b,
                                  vir::Op term)
{
    const vir::Block *k = &f->blocks[b];

    if ((k->flags & vir::VirBlockFlagAddr) ||
        k->insn_count - k->parameter_count > 8 ||
        f->insns[k->first + k->insn_count - 1].op != term)
        return false;
    for (uint32_t i = k->first + k->parameter_count;
         i < k->first + k->insn_count; i++)
        switch (f->insns[i].op) {
        case vir::Op::Call:
        case vir::Op::Invoke:
        case vir::Op::Asm:
        case vir::Op::Asmgoto:
        case vir::Op::Memcpy:
        case vir::Op::Memset:
        case vir::Op::Switch:
            return false;
        default:
            break;
        }
    return true;
}

static bool layout_block_is_rotatable(const vir::Function *f, uint32_t b)
{
    return vir::layout_block_is_plain(f, b, vir::Op::Brif);
}

/* the header's test leaves the loop: at the end it is the branch back.  One between two blocks of
   the loop (its end tests already, or its middle) would only be jumped to there. */
static bool layout_header_leaves(const vir::LayoutState &state, uint32_t b,
                                 uint32_t end)
{
    const vir::Block &k = state.function->blocks[b];
    const vir::Insn &test = state.function->insns[k.first + k.insn_count - 1];
    const uint32_t taken = state.chase[test.b], other = state.chase[test.c];

    return taken < b || taken > end || other < b || other > end;
}

static void layout_order_range(vir::LayoutState *state, uint32_t lo,
                               uint32_t hi, uint32_t *n)
{
    const vir::Function *f = state->function;

    for (uint32_t b = lo; b <= hi;) {
        uint32_t l = state->rotation[b], at = *n, last = 0;
        const vir::Insn *t = nullptr;

        if (l == vir::BLOCK_NONE || !b || state->loops->loops[l].end <= b ||
            state->loops->loops[l].end > hi ||
            !vir::layout_block_is_rotatable(f, b) ||
            !vir::layout_header_leaves(*state, b, state->loops->loops[l].end)) {
            state->rotation[b] = vir::BLOCK_NONE;
            state->order[(*n)++] = b++;
            continue;
        }
        vir::layout_order_range(state, b + 1, state->loops->loops[l].end, n);
        for (last = *n; last > at && (state->order[last - 1] &&
                                      state->chase[state->order[last - 1]] !=
                                          state->order[last - 1]);
             last--)
            ;
        if (last > at) {
            t = &f->insns[f->blocks[state->order[last - 1]].first +
                          f->blocks[state->order[last - 1]].insn_count - 1];
        } else {
            t = nullptr;
        }
        if (t && t->op == vir::Op::Br && state->chase[t->a] == b) {
            state->order[(*n)++] = b;
        } else {
            memmove(&state->order[at + 1], &state->order[at],
                    static_cast<size_t>(*n - at) * sizeof *state->order);
            state->order[at] = b;
            state->rotation[b] = vir::BLOCK_NONE;
            ++*n;
        }
        b = state->loops->loops[l].end + 1;
    }
}

/* whether block b ends in a branch between target and another block, and if the source says that
   target is the unlikely one */
static bool layout_branches_to(const vir::LayoutState &state, uint32_t b,
                               uint32_t target, uint32_t *other, bool *unlikely)
{
    const vir::Block &k = state.function->blocks[b];
    const vir::Insn &test = state.function->insns[k.first + k.insn_count - 1];

    if (test.op != vir::Op::Brif)
        return false;
    const uint32_t taken = state.chase[test.b], fails = state.chase[test.c];
    *unlikely = test.flags & (taken == target ? vir::VirInsnFlagUnlikely
                                              : vir::VirInsnFlagLikely);
    *other = taken == target ? fails : taken;
    return (taken == target) != (fails == target);
}

/*
 * The step of loop l in front of its header, where a branch of the body skips the rest of it:
 *
 *     head: test a; if so, step              step: i++; test i; if not, out
 *     rest: test b; if so, out        =>     head: test a; if so, step
 *     step: i++; test i; if so, head         rest: test b; if not, step
 *
 * A round that skips the rest took two jumps, over it and back to the top, and takes one; the
 * others take one as before.  Only where the last block of the rest ends in a branch: one that
 * runs on into the step would need a jump, 1 to 2 % of TSVC's ControlFlow.  As LLVM's block placement (it turns a loop so that its exit falls
 * out of the bottom).
 */
static void layout_step_first(const vir::LayoutState &state,
                              const vir::Loop &loop, uint32_t *position)
{
    const vir::Function *f = state.function;
    const uint32_t head = loop.head, first = position[head],
                   last = first + (loop.end - head);
    uint32_t other = 0;
    bool unlikely = false;

    if (!head || state.rotation[head] != vir::BLOCK_NONE)
        return;
    for (uint32_t p = first; p <= last; p++) {
        const uint32_t b = state.order[p];
        if (b < head || b > loop.end ||
            (f->blocks[b].flags &
             (vir::VirBlockFlagCold | vir::VirBlockFlagAddr)))
            return;
    }
    uint32_t at = last;
    while (at > first && state.chase[state.order[at]] != state.order[at])
        at--;
    const uint32_t step = state.order[at];
    if (step == head ||
        !vir::layout_branches_to(state, step, head, &other, &unlikely) ||
        (other >= head && other <= loop.end))
        return;
    /* (a body that runs on into the step would need a jump to it) */
    uint32_t before = at - 1;
    while (before > first &&
           state.chase[state.order[before]] != state.order[before])
        before--;
    const vir::Block &body = f->blocks[state.order[before]];
    if (f->insns[body.first + body.insn_count - 1].op == vir::Op::Br)
        return;
    bool skips = false;
    for (uint32_t p = first; p < at && !skips; p++) {
        const uint32_t b = state.order[p];
        skips = state.chase[b] == b &&
                vir::layout_branches_to(state, b, step, &other, &unlikely) &&
                !unlikely && other >= head && other <= loop.end;
    }
    if (!skips)
        return;
    /* (with the empty blocks on the way to it: one behind the header would count as a jump back) */
    uint32_t moved = 0;
    for (uint32_t p = first; p <= last; p++) {
        const uint32_t b = state.order[p];
        if (b != step && state.chase[b] == b)
            continue;
        memmove(&state.order[first + moved + 1], &state.order[first + moved],
                static_cast<size_t>(p - first - moved) * sizeof *state.order);
        state.order[first + moved++] = b;
    }
    for (uint32_t p = first; p <= last; p++)
        position[state.order[p]] = p;
}

void layout_order(const vir::Function *f, const vir::Loops *lp,
                  const uint32_t *chase, bool rotate, uint32_t *order,
                  uint32_t *position, uint32_t *rotation)
{
    vir::LayoutState state = {.function = f,
                              .loops = lp,
                              .chase = chase,
                              .order = order,
                              .rotation = rotation};
    uint32_t n = 0;

    for (uint32_t b = 0; b < f->block_count; b++)
        rotation[b] = vir::BLOCK_NONE;
    /* Bound recursion as in the original ARM lowering. */
    if (rotate && f->block_count < 60000)
        for (uint32_t l = 0; l < lp->count; l++) {
            uint32_t h = lp->loops[l].head;

            if (rotation[h] == vir::BLOCK_NONE ||
                lp->loops[rotation[h]].end < lp->loops[l].end)
                rotation[h] = l;
        }
    if (f->block_count)
        vir::layout_order_range(&state, 0, f->block_count - 1, &n);
    for (uint32_t p = 0; p < n; p++)
        position[order[p]] = p;
    /* (an innermost loop: the next one starts behind it) */
    for (uint32_t l = 0; rotate && l < lp->count; l++)
        if (l + 1 == lp->count || lp->loops[l + 1].head > lp->loops[l].end)
            vir::layout_step_first(state, lp->loops[l], position);
    /* the cold blocks behind the others, each in the order it has: a branch past one falls through */
    uint32_t *cold = position, colds = 0, hot = 0;
    for (uint32_t p = 0; p < n; p++) {
        const uint32_t b = order[p];
        if (b && (f->blocks[b].flags & vir::VirBlockFlagCold))
            cold[colds++] = b;
        else
            order[hot++] = b;
    }
    for (uint32_t p = 0; p < colds; p++)
        order[hot + p] = cold[p];
    for (uint32_t p = 0; p < n; p++)
        position[order[p]] = p;
}

bool layout_duplicate(const vir::Function *f, const vir::Loops *lp,
                      const uint32_t *rotation, uint32_t from, uint32_t to,
                      uint32_t vir_parse_token_next, unsigned depth,
                      bool optimize)
{
    if (to == vir_parse_token_next || to == from)
        return false;
    if (rotation[to] != vir::BLOCK_NONE && depth < 8 &&
        (from < to || from > lp->loops[rotation[to]].end))
        return true;
    const vir::Block *k = &f->blocks[to];
    uint32_t n = k->insn_count - k->parameter_count;
    vir::Op op = f->insns[k->first + k->insn_count - 1].op;

    /* (a function has one `ibr`, whose block every computed goto jumps to: a copy at each is shorter than the
       jump, and gives the processor a branch to predict for each) */
    if (!(k->flags & vir::VirBlockFlagAddr) && n == 1 &&
        (op == vir::Op::Ret || op == vir::Op::Ibr ||
         (optimize && op == vir::Op::Br && depth < 8)))
        return true;
    return optimize && to > from && depth < 2 && n <= 2 &&
           !(f->blocks[from].flags & vir::VirBlockFlagCold) &&
           (vir::layout_block_is_rotatable(f, to) ||
            vir::layout_block_is_plain(f, to, vir::Op::Br));
}

} // namespace vir
