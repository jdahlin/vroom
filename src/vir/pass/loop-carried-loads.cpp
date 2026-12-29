/*
 * loop-carried-loads: a load that reads what the round before stored takes the value stored.
 *
 *     b0: br b(0)                              b0: t0 = load p
 *     b(i): t = load p                             br b(0, t0)
 *         u = t + f(i)                  =>     b(i, t): u = t + f(i)
 *         store p, u                               store p, u
 *         brif ..., l, x                           brif ..., l, x
 *     l:  br b(i + 1)                          l:  br b(i + 1, u)
 *
 * `for (i...) sum[x] += a[i] * w[i];` waited each round for the store of the one before to reach the
 * load, which takes longer than the addition.  The store stays where it is: a load of the loop
 * may read the same bytes through another pointer.
 *
 * A load behind a store of its own round reads that one, as in rounds that unroll-counted put in a
 * row; the first one then reads the last store of the round before.
 *
 * The load and the stores are at one address made outside the loop, of one type, in blocks that
 * every round runs; no other store of the loop may write the bytes, and there is no call and no
 * cycle inside (loop-accesses.h).  The loop is entered by a `br` and goes round by
 * `br`s, and its first load moves in front of it: rotate-loops makes that right for a loop that
 * tests first.  A load at a time, up to CARRY_LOADS_MAX.
 */
#include "loop-accesses.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t CARRY_PARAMETERS_MAX = 32, CARRY_LOADS_MAX = 32;

struct Carried {
    uint32_t header = 0, before = 0, load = 0, store = 0;
    bool one_block = false;  /* the header is a latch */
    bool same_round = false; /* the store is in front of the load */
};

bool carried_find(LoopAccesses *loop, uint32_t h, Carried *c)
{
    const vir::Function *f = loop->f;
    const uint32_t count = loop->find(h, &c->before);
    const vir::Block &header = f->blocks[h];
    bool inner_cycle = false;

    c->one_block = false;
    if (!count || header.parameter_count >= CARRY_PARAMETERS_MAX ||
        !hoist_writers_collect(loop, count) || !loop->writer_count ||
        !hoist_runs_mark(loop, h, count, vir::BLOCK_NONE, &inner_cycle) ||
        inner_cycle)
        return false;
    for (uint32_t i = 0; i < header.predecessor_count; i++) {
        const uint32_t p = f->extra[header.predecessor_first + i];

        if (f->insns[vir::block_terminator(f, p)].op != vir::Op::Br)
            return false;
        c->one_block = c->one_block || p == h;
    }
    for (uint32_t i = 0; i < count; i++) {
        const vir::Block &k = f->blocks[loop->queue[i]];

        if (loop->runs[loop->queue[i]] != loop->stamp)
            continue;
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            const vir::Insn &in = f->insns[v];
            std::array<uint32_t, HOIST_CHAIN_MAX> chain = {};
            uint32_t links = 0;

            if (in.op != vir::Op::Load || (in.flags & vir::VirInsnFlagVol) ||
                !hoist_chain(loop, v, &chain, &links))
                continue;
            c->store = hoist_carried_store(loop, v, &c->same_round);
            if (!c->store)
                continue;
            c->header = h;
            c->load = v;
            return true;
        }
    }
    return false;
}

/* the parameter that carries the value, behind the header's others */
void parameter_add(vir::Editor *ed, uint32_t load)
{
    ed->replace(load, ed->insert(vir::Insn{.op = vir::Op::Bparam,
                                           .type = ed->f->insns[load].type},
                                 load));
}

/* block p, which ends in a `br` to the header, passing v too (0: the bytes loaded there) */
void pass_one_more(vir::Editor *ed, const Carried &c, uint32_t p, uint32_t v)
{
    vir::Function *f = ed->f;
    const vir::Block old = f->blocks[p];
    const uint32_t t = vir::block_terminator(f, p),
                   count = f->blocks[c.header].parameter_count;
    std::array<uint32_t, CARRY_PARAMETERS_MAX> argument = {};
    vir::Insn branch = f->insns[t];

    for (uint32_t i = 0; i < count; i++)
        argument[i] = f->extra[branch.c + i];
    ed->block_restart(p);
    for (uint32_t q = old.first; q < old.first + old.insn_count; q++) {
        if (p == c.header && q == old.first + old.parameter_count)
            parameter_add(ed, c.load);
        if (q != t && q != c.load)
            ed->copy(q);
    }
    if (!v) {
        uint32_t root = 0;
        int64_t off = 0;

        hoist_address(f, f->insns[c.load].a, &root, &off);
        vir::Insn load = f->insns[c.load];
        load.a = root;
        if (off)
            load.a = vir::address_past(*ed, root, off, c.load);
        v = ed->insert(load, c.load);
    }
    argument[count] = v;
    branch.c = vir::extra_add(f, argument.data(), count + 1);
    ed->replace(t, ed->insert(branch, t));
}

/* block b again without the load; the header with the parameter in its place */
void block_without_load(vir::Editor *ed, const Carried &c, uint32_t b)
{
    const vir::Block old = ed->f->blocks[b];

    ed->block_restart(b);
    for (uint32_t q = old.first; q < old.first + old.insn_count; q++) {
        if (b == c.header && q == old.first + old.parameter_count)
            parameter_add(ed, c.load);
        if (q != c.load)
            ed->copy(q);
    }
}

bool carry(const LoopAccesses &loop, const Carried &c, vir::PassContext *ctx)
{
    vir::Function *f = loop.f;
    vir::Editor ed(f);
    const vir::Block header = f->blocks[c.header];
    const uint32_t stored = f->insns[c.store].b,
                   load_block = hoist_home(&loop, c.load);
    bool load_done = load_block == c.header;

    if (c.same_round) {
        const vir::Block old = f->blocks[load_block];

        ed.block_restart(load_block);
        for (uint32_t q = old.first; q < old.first + old.insn_count; q++)
            if (q != c.load)
                ed.copy(q);
        ed.replace(c.load, stored);
        ctx->changes += ed.changes;
        return ed.finish();
    }
    /* (the header last: the others read how many parameters it has) */
    for (uint32_t i = 0; i < header.predecessor_count; i++) {
        const uint32_t p = f->extra[header.predecessor_first + i];
        uint32_t v = stored;

        if (p == c.before)
            v = 0;
        load_done = load_done || p == load_block;
        pass_one_more(&ed, c, p, v);
    }
    if (!load_done)
        block_without_load(&ed, c, load_block);
    if (!c.one_block)
        block_without_load(&ed, c, c.header);
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

bool loop_carried_loads_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    for (uint32_t round = 0; round < CARRY_LOADS_MAX; round++) {
        if (!vir::dominators_build(f))
            break;
        LoopAccesses loop = {};
        Carried c = {};
        bool found = false;

        hoist_values_home(&loop, f, ctx);
        for (uint32_t h = f->block_count; h-- > 1 && !found;)
            found = carried_find(&loop, h, &c);
        if (!found)
            break;
        changed = true;
        if (!carry(loop, c, ctx))
            return changed;
    }
    if (changed)
        vir::dead_values_remove(f); /* the addresses of the loads */
    return changed;
}

} // namespace vir
