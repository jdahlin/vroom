/*
 * separate-loops (-O1 and up): two loops of one header become an inner one and an outer one.
 *
 *     b0: br h(1, l, 0)                        b0: br o(1, l, 0)
 *     h(i, j, k): ...                          o(i', j, k): br h(i')
 *         brif i1 > j, x, a            =>      h(i): ...
 *     a: br h(i1, j, k)                            brif i1 > j, x, a
 *     x: ...                                   a: br h(i1)
 *         br h(i1, j1, j)                      x: ...
 *                                                  br o(i1, j1, j)
 *
 * `do { do ... while (i <= j); k = j; j += l; } while (...)`: the outer loop has nothing in front of
 * the inner one, so that its block there is empty and both go back to the inner one's header.  A
 * parameter that one back edge passes on as it is and another changes is what tells the two apart:
 * it does not change in the inner loop, whose passes can now see that, and that there is a block in
 * front of it (the ones that know a loop by its two ways in: Stanford/Oscar's Fft and what it indexes
 * by k and j).
 *
 * As LLVM's loop-simplify (separateNestedLoop).  The new header is no instruction where its values
 * keep their registers.  A header at a time, up to SEPARATE_LOOPS_MAX, each again until its back
 * edges agree: three loops of one header are two edits.
 *
 * A header that ends in `ibr` is left: it is where an interpreter's operations come back to, and
 * each has a copy of that jump (layout.cpp) as long as it is the block's only instruction.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t SEPARATE_LOOPS_MAX = 32, SEPARATE_EDGES_MAX = 16,
                   SEPARATE_PARAMETERS_MAX = 64;

struct SharedHeader {
    uint32_t header = 0;
    /* the brs of the inner loop's back edges, and of every other way in */
    std::array<uint32_t, SEPARATE_EDGES_MAX> inner = {}, other = {};
    uint32_t inner_count = 0, other_count = 0;
};

/* header parameter i, as the br t passes it, is the parameter */
bool passes_itself(const vir::Function *f, uint32_t h, uint32_t t, uint32_t i)
{
    return f->extra[f->insns[t].c + i] == f->blocks[h].first + i;
}

/* the ways into h told apart by parameter i */
bool split_by(const vir::Function *f, uint32_t h, uint32_t i, SharedHeader *out)
{
    const vir::Block &k = f->blocks[h];
    bool outer_back_edge = false;

    *out = {.header = h};
    if (k.predecessor_count > SEPARATE_EDGES_MAX)
        return false;
    for (uint32_t j = 0; j < k.predecessor_count; j++) {
        const uint32_t p = f->extra[k.predecessor_first + j];
        const uint32_t t = vir::block_terminator(f, p);
        const bool back = vir::block_dominates(f, h, p);

        if (f->insns[t].op != vir::Op::Br)
            return false;
        if (back && passes_itself(f, h, t, i)) {
            out->inner[out->inner_count++] = t;
            continue;
        }
        outer_back_edge = outer_back_edge || back;
        out->other[out->other_count++] = t;
    }
    return out->inner_count && outer_back_edge;
}

bool shared_header_find(const vir::Function *f, SharedHeader *out)
{
    /* (a later header is the inner one) */
    for (uint32_t h = f->block_count; h-- > 1;) {
        const vir::Block &k = f->blocks[h];

        if (k.predecessor_count < 3 ||
            k.parameter_count > SEPARATE_PARAMETERS_MAX ||
            f->insns[vir::block_terminator(f, h)].op == vir::Op::Ibr)
            continue;
        for (uint32_t i = 0; i < k.parameter_count; i++)
            if (split_by(f, h, i, out))
                return true;
    }
    return false;
}

bool separate(vir::Function *f, const SharedHeader &shared,
              vir::PassContext *ctx)
{
    vir::Editor ed(f);
    const uint32_t h = shared.header;
    const vir::Block old = f->blocks[h];
    std::array<uint32_t, SEPARATE_PARAMETERS_MAX> passed = {}, kept = {};
    uint32_t kept_count = 0;
    const uint32_t outer = ed.block_add(old.flags);

    for (uint32_t i = 0; i < old.parameter_count; i++) {
        bool unchanged = true;

        for (uint32_t j = 0; j < shared.inner_count; j++)
            unchanged = unchanged && passes_itself(f, h, shared.inner[j], i);
        const uint32_t v = ed.insert(f->insns[old.first + i], old.first + i);
        if (unchanged) {
            ed.replace(old.first + i, v);
        } else {
            kept[kept_count] = i;
            passed[kept_count++] = v;
        }
    }
    uint32_t arguments = 0;
    if (kept_count)
        arguments = vir::extra_add(f, passed.data(), kept_count);
    ed.insert(
        {.op = vir::Op::Br, .type = vir::Type::Void, .a = h, .c = arguments},
        old.first);
    for (uint32_t j = 0; j < shared.other_count; j++)
        f->insns[shared.other[j]].a = outer;
    for (uint32_t j = 0; j < shared.inner_count; j++) {
        const uint32_t t = shared.inner[j];

        arguments = 0;
        for (uint32_t i = 0; i < kept_count; i++)
            passed[i] = f->extra[f->insns[t].c + kept[i]];
        if (kept_count)
            arguments = vir::extra_add(f, passed.data(), kept_count);
        f->insns[t].c = arguments;
    }
    ed.block_restart(h);
    for (uint32_t i = 0; i < kept_count; i++)
        ed.copy(old.first + kept[i]);
    for (uint32_t v = old.first + old.parameter_count;
         v < old.first + old.insn_count; v++)
        ed.copy(v);
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

bool separate_loops_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    for (uint32_t round = 0; round < SEPARATE_LOOPS_MAX; round++) {
        SharedHeader shared;

        if (!vir::cfg_build(f) || !vir::dominators_build(f) ||
            !shared_header_find(f, &shared))
            break;
        changed = true;
        if (!separate(f, shared, ctx))
            break;
    }
    /* (the new headers are the last blocks: canon would put what follows a loop inside it) */
    if (changed && !vir::is_failed())
        vir::blocks_reverse_postorder(f);
    return changed;
}

} // namespace vir
