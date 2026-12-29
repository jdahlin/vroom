/*
 * Trivial block parameters (the pre-IR's virbuild_parameters_trivial_remove, which its rows
 * flagged ThenTrivial ran after them; on VIR the passes that were such rows call
 * it after their edits): a parameter all of whose arguments are one value (or itself) is that
 * value, to a fixed point; the parameter and its arguments go (one whose arguments are all
 * itself, in an unreachable cycle, stays), and one that is passed what another parameter of the
 * block is, every time, is that parameter.  A brif to an edge block whose target lost every
 * parameter goes to the target: on the pre-IR, split ran after this and made no block there.
 *
 * On the editing layer (vir/edit.h); f->scratch, a byte per value: the parameter goes.
 */
#include <algorithm>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "port/reserve.h"
#include "block-snapshot.h"

namespace vir::trivial_parameters
{

namespace
{

constexpr uint32_t NONE = vir::BLOCK_NONE;
/* how many parameters before one are compared with it */
constexpr uint32_t TWIN_DISTANCE = 8;

using vir::snapshot::blocks;
using vir::snapshot::blocks_save;
using vir::snapshot::br_argument;
using vir::snapshot::predecessor;
using vir::snapshot::terminator;

/* the value every argument to parameter p (of block b, index i) is, other than p itself: 0
   none, NONE two or more */
uint32_t trivial_value(const vir::Function *f, const vir::Editor *ed,
                       uint32_t b, uint32_t i)
{
    uint32_t p = blocks[b].first + i, same = 0;

    for (uint32_t j = 0; j < blocks[b].predecessor_count; j++) {
        uint32_t t = terminator(f, predecessor(f, b, j));

        if (!t || f->insns[t].op != vir::Op::Br)
            return NONE;
        uint32_t o = ed->resolve(br_argument(f, t, i));
        if (o == p || o == same)
            continue;
        if (same)
            return NONE;
        same = o;
    }
    return same;
}

/* the parameter before i that every predecessor passes the same as i (or itself where that
   passes itself); NONE */
uint32_t twin(const vir::Function *f, const vir::Editor *ed,
              const uint32_t *gone, uint32_t b, uint32_t i)
{
    const uint32_t first = blocks[b].first;

    for (uint32_t k = i - std::min(i, TWIN_DISTANCE); k < i; k++) {
        bool same = !gone[first + k] &&
                    f->insns[first + k].type == f->insns[first + i].type;
        for (uint32_t j = 0; same && j < blocks[b].predecessor_count; j++) {
            const uint32_t t = terminator(f, predecessor(f, b, j));
            if (!t || f->insns[t].op != vir::Op::Br)
                return NONE;
            const uint32_t x = ed->resolve(br_argument(f, t, i)),
                           y = ed->resolve(br_argument(f, t, k));
            same = x == y || (x == first + i && y == first + k);
        }
        if (same)
            return first + k;
    }
    return NONE;
}

/* e is an edge block (a br alone, one predecessor) into a block all of whose parameters go:
   that block; else NONE */
uint32_t edge_target(const vir::Function *f, const uint32_t *gone, uint32_t e)
{
    const vir::Block *k = &blocks[e];
    uint32_t t = terminator(f, e);

    if (k->parameter_count || k->insn_count != 1 || k->predecessor_count != 1 ||
        (k->flags & vir::VirBlockFlagAddr) || !t ||
        f->insns[t].op != vir::Op::Br)
        return NONE;
    const vir::Block *x = &blocks[f->insns[t].a];
    if (!x->parameter_count)
        return NONE;
    for (uint32_t i = 0; i < x->parameter_count; i++)
        if (!gone[x->first + i])
            return NONE;
    return f->insns[t].a;
}

/* where e leads: x when e is a block of nothing but a br without arguments to x (a block without
   parameters), reached only from its predecessor; else e itself.  A store the promotion on VIR
   removed was all such a block held: the pre-IR promoted before it split edges and had none */
uint32_t forwarded(const vir::Function *f, uint32_t e)
{
    const vir::Block *k = &blocks[e];
    uint32_t t = terminator(f, e);

    if (k->parameter_count || k->insn_count != 1 || k->predecessor_count != 1 ||
        (k->flags & vir::VirBlockFlagAddr) || !t ||
        f->insns[t].op != vir::Op::Br || blocks[f->insns[t].a].parameter_count)
        return e;
    return f->insns[t].a;
}

/* a brif whose two ways lead to one block, through such blocks: that block, else NONE */
uint32_t brif_collapses(const vir::Function *f, uint32_t t)
{
    if (!t || f->insns[t].op != vir::Op::Brif)
        return NONE;
    const vir::Insn &in = f->insns[t];
    uint32_t x = forwarded(f, in.b), y = forwarded(f, in.c);
    if (x != y || (x == in.b && y == in.c))
        return NONE;
    return x;
}

/* a rebuilt br's arguments: one per parameter its target keeps */
thread_local uint32_t *arguments;

} // namespace

} // namespace vir::trivial_parameters

namespace vir
{

bool parameters_trivial_remove(vir::Function *f, vir::PassContext *ctx)
{
    using vir::trivial_parameters::arguments;
    using vir::trivial_parameters::blocks;
    using vir::trivial_parameters::blocks_save;
    using vir::trivial_parameters::br_argument;
    using vir::trivial_parameters::brif_collapses;
    using vir::trivial_parameters::edge_target;
    using vir::trivial_parameters::NONE;
    using vir::trivial_parameters::predecessor;
    using vir::trivial_parameters::terminator;
    using vir::trivial_parameters::trivial_value;
    using vir::trivial_parameters::twin;

    if (!vir::cfg_build(f))
        return false;
    blocks_save(f);
    if (!arguments)
        arguments = static_cast<uint32_t *>(port::vreserve(
            static_cast<size_t>(vir::MAX_BPARAM) * sizeof(uint32_t),
            "vir: trivial parameters"));
    vir::Editor ed(f);
    uint32_t *gone = f->scratch; /* per value: 1 when the parameter goes */
    bool any = false;

    for (uint32_t v = 0; v < f->insn_count; v++)
        gone[v] = 0;
    /* at most budget rounds (SPEC-vir 10.4): each replacement made is sound, so an unsettled
       rest only keeps parameters */
    uint32_t rounds = ctx->budget;
    for (bool again = true; again && rounds; rounds--) {
        again = false;
        for (uint32_t b = 1; b < f->block_count; b++)
            for (uint32_t i = 0; i < blocks[b].parameter_count; i++) {
                uint32_t p = blocks[b].first + i, same = 0;

                if (gone[p])
                    continue;
                same = trivial_value(f, &ed, b, i);
                if (same == NONE)
                    same = twin(f, &ed, gone, b, i);
                if (same == NONE)
                    continue;
                if (!same)
                    continue; /* (only itself: an unreachable cycle, left) */
                ed.replace(p, same);
                gone[p] = 1;
                again = any = true;
            }
    }
    bool collapse = false;
    for (uint32_t b = 0; b < f->block_count && !collapse; b++)
        collapse = brif_collapses(f, terminator(f, b)) != NONE;
    if (!any && !collapse)
        return false;
    /* each block that loses a parameter, and each br passing to one, rebuilt */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &blocks[b];
        uint32_t t = terminator(f, b), start = k->first, n = k->insn_count;
        bool lose = false, feeds = false;

        for (uint32_t i = 0; i < k->parameter_count; i++)
            lose |= gone[start + i] != 0;
        if (t && f->insns[t].op == vir::Op::Br) {
            const vir::Block *x = &blocks[f->insns[t].a];

            for (uint32_t i = 0; i < x->parameter_count; i++)
                feeds |= gone[x->first + i] != 0;
        }
        /* a brif to an edge block whose target has no parameter left: to the target (the
           pre-IR split after this, and made no block there) */
        vir::Insn brif{};
        bool skips = false;
        if (t && f->insns[t].op == vir::Op::Brif) {
            brif = f->insns[t];
            for (uint32_t *target : {&brif.b, &brif.c}) {
                uint32_t x = edge_target(f, gone, *target);

                if (x != NONE)
                    *target = x, skips = true;
            }
            uint32_t to = brif_collapses(f, t);
            if (to != NONE) {
                brif.b = brif.c = to;
                skips = true;
            }
            /* both ways to one block: a br */
            if (skips && brif.b == brif.c)
                brif = vir::Insn{
                    .op = vir::Op::Br, .type = vir::Type::Void, .a = brif.b};
        }
        if (!lose && !feeds && !skips)
            continue;
        ed.block_restart(b);
        for (uint32_t q = start; q < start + n; q++) {
            if (q < start + k->parameter_count && gone[q])
                continue;
            if (q == t && skips) {
                ed.insert(brif, t);
                continue;
            }
            if (q != t || !feeds) {
                ed.copy(q);
                continue;
            }
            const vir::Block *x = &blocks[f->insns[t].a];
            uint32_t m = 0;

            for (uint32_t i = 0; i < x->parameter_count; i++)
                if (!gone[x->first + i])
                    arguments[m++] = br_argument(f, t, i);
            vir::Insn br = f->insns[t];
            br.c = 0;
            if (m)
                br.c = vir::extra_add(f, arguments, m);
            ed.insert(br, t);
        }
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
