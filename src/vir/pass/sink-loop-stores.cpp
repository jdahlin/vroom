/*
 * sink-loop-stores (-O1 and up): what every round of a loop stores in one place is stored when the
 * loop ends.
 *
 *     b0: br h(0)                              b0: t = load p; store $s, t; br h(0)
 *     h(i): t = load p                         h(i): t = load $s
 *         u = t * 3                                u = t * 3
 *         store p, u                =>             store $s, u
 *         brif ..., l, x                           brif ..., l, x
 *     x: ...                                   x: v = load $s; store p, v; ...
 *
 * A global a loop computes with (`last = (last * 3877 + 29573) % 139968`, `J = !J`) went through
 * memory each round, five cycles from the store to the next round's load.  Clang promotes it to
 * a register.  The bytes become a slot here, and the promotion of slots that follows makes that a
 * value, with block parameters where paths join.
 *
 * The bytes are at one address made outside the loop.  Every round stores them, whichever way it
 * goes, and the loop touches them by whole loads and stores of one type only
 * (hoist_store_sinks); it has no call, atomic or barrier.  A loop that tests first runs a round
 * when it is entered, which guard-loops makes sure of.  The outer loop first: its slot serves the
 * loops inside.
 *
 * Every way out of the loop gets the store: in the block it goes to when only the loop goes there,
 * else in a block of its own on the way.
 */
#include <array>

#include "loop-accesses.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* (a value each for the whole loop, of the registers there are) */
constexpr uint32_t SINK_CELLS_MAX = 8, SINK_EXITS_MAX = 8, SINK_LOOPS_MAX = 32;

/* bytes that the loop keeps in a slot */
struct Cell {
    uint32_t store = 0; /* one of its stores */
    uint32_t root = 0;
    int64_t offset = 0;
    uint32_t slot = 0;
};

/* a way out of the loop */
struct Exit {
    uint32_t from = 0, to = 0;
    bool is_own = false; /* only the loop goes to `to` */
    uint32_t block = 0;  /* else the block between the two */
};

struct SunkStores {
    LoopAccesses *loop = nullptr;
    uint32_t before = 0, count = 0;
    std::array<Cell, SINK_CELLS_MAX> cells = {};
    std::array<Exit, SINK_EXITS_MAX> exits = {};
    uint32_t cell_count = 0, exit_count = 0;

    bool exits_find();
    bool exit_add(uint32_t from, uint32_t to);
    bool cells_find(uint32_t slots, uint32_t without);
    const Cell *cell_of(const vir::Insn &in) const;
    bool find(uint32_t h, uint32_t slots);
    bool apply(vir::PassContext *ctx);
    static uint32_t moved(vir::Editor *ed, uint32_t v, const Cell &cell);
    void loop_block_again(vir::Editor *ed, uint32_t b) const;
    void stores_make(vir::Editor *ed) const;
};

bool SunkStores::exit_add(uint32_t from, uint32_t to)
{
    const vir::Function *f = loop->f;
    const vir::Block &k = f->blocks[to];
    bool is_own = true;

    if (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr))
        return false;
    for (uint32_t i = 0; i < k.predecessor_count; i++)
        is_own = is_own && loop->in_loop[f->extra[k.predecessor_first + i]] ==
                               loop->stamp;
    for (uint32_t i = 0; i < exit_count; i++)
        if (exits[i].to == to && (is_own || exits[i].from == from))
            return true;
    if (exit_count == exits.size())
        return false;
    exits[exit_count++] = {.from = from, .to = to, .is_own = is_own};
    return is_own ||
           f->insns[vir::block_terminator(f, from)].op == vir::Op::Brif;
}

bool SunkStores::exits_find()
{
    vir::Function *f = loop->f;

    exit_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t b = loop->queue[i], t = vir::block_terminator(f, b);
        vir::OperandIterator it = {};

        if (!t)
            return false;
        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        for (const uint32_t *o = nullptr;
             (o = vir::operand_iterator_next(&it));)
            if (loop->in_loop[*o] != loop->stamp && !exit_add(b, *o))
                return false;
    }
    return exit_count != 0;
}

/* the cell that load or store `in` touches */
const Cell *SunkStores::cell_of(const vir::Insn &in) const
{
    const vir::Function *f = loop->f;
    uint32_t root = 0;
    int64_t off = 0;

    if ((in.op != vir::Op::Load && in.op != vir::Op::Store) ||
        !hoist_address(f, in.a, &root, &off))
        return nullptr;
    for (uint32_t i = 0; i < cell_count; i++)
        if (hoist_same_root(f, root, cells[i].root) &&
            off + hoist_root_offset(f, root) ==
                cells[i].offset + hoist_root_offset(f, cells[i].root))
            return &cells[i];
    return nullptr;
}

/* slots: how many the function had before this pass, whose slots are not to go round again */
bool SunkStores::cells_find(uint32_t slots, uint32_t without)
{
    const vir::Function *f = loop->f;

    cell_count = 0;
    for (uint32_t i = 0; i < loop->writer_count; i++) {
        const uint32_t s = loop->writers[i];
        Cell cell = {.store = s};

        if (cell_of(f->insns[s]) ||
            !hoist_store_sinks(loop, s, count, without) ||
            !hoist_address(f, f->insns[s].a, &cell.root, &cell.offset))
            continue;
        const vir::Insn &root = f->insns[cell.root];
        if (root.op == vir::Op::Slotaddr && root.a >= slots)
            continue;
        if (cell_count == cells.size())
            break;
        cells[cell_count++] = cell;
    }
    return cell_count != 0;
}

bool SunkStores::find(uint32_t h, uint32_t slots)
{
    count = loop->find(h, &before);
    if (!count || !hoist_writers_collect(loop, count) || !loop->writer_count)
        return false;
    uint32_t without = VIR_BLOCK_NONE;
    if (loop_first_round_runs(loop, h, before))
        without = h;
    return cells_find(slots, without) && exits_find();
}

/* load or store v of the cell's bytes, on its slot */
uint32_t SunkStores::moved(vir::Editor *ed, uint32_t v, const Cell &cell)
{
    vir::Insn in = ed->f->insns[v];

    in.a = cell.slot;
    /* (nothing else is in the slot) */
    if (in.op == vir::Op::Load)
        in.b = 0;
    else
        in.c = 0;
    return ed->insert(in, v);
}

void SunkStores::loop_block_again(vir::Editor *ed, uint32_t b) const
{
    vir::Function *f = loop->f;
    const vir::Block old = f->blocks[b];
    const uint32_t end = old.first + old.insn_count;
    bool changes = false;

    for (uint32_t v = old.first; v < end && !changes; v++)
        changes = cell_of(f->insns[v]) != nullptr;
    for (uint32_t i = 0; i < exit_count; i++)
        changes = changes || (!exits[i].is_own && exits[i].from == b);
    if (!changes)
        return;
    ed->block_restart(b);
    for (uint32_t v = old.first; v + 1 < end; v++) {
        const Cell *cell = cell_of(f->insns[v]);

        if (cell)
            ed->replace(v, moved(ed, v, *cell));
        else
            ed->copy(v);
    }
    vir::Insn last = f->insns[end - 1];
    for (uint32_t i = 0; i < exit_count; i++) {
        if (exits[i].is_own || exits[i].from != b)
            continue;
        if (last.b == exits[i].to)
            last.b = exits[i].block;
        if (last.c == exits[i].to)
            last.c = exits[i].block;
    }
    ed->replace(end - 1, ed->insert(last, end - 1));
}

/* the cells' values stored where they belong, at the end of the open block */
void SunkStores::stores_make(vir::Editor *ed) const
{
    const vir::Function *f = loop->f;

    for (uint32_t i = 0; i < cell_count; i++) {
        const Cell &cell = cells[i];
        vir::Insn store = f->insns[cell.store];
        vir::Insn load = {.op = vir::Op::Load,
                          .type = f->insns[store.b].type,
                          .flags = store.flags,
                          .a = cell.slot};

        store.b = ed->insert(load, cell.store);
        store.a = vir::address_past(*ed, cell.root, cell.offset, cell.store);
        ed->insert(store, cell.store);
    }
}

bool SunkStores::apply(vir::PassContext *ctx)
{
    vir::Function *f = loop->f;
    vir::Editor ed(f);
    const vir::Block pre = f->blocks[before];
    const uint32_t end = vir::block_terminator(f, before);

    ed.block_restart(before);
    for (uint32_t v = pre.first; v < end; v++)
        ed.copy(v);
    for (uint32_t i = 0; i < cell_count; i++) {
        const uint32_t bytes = hoist_access_bytes(f, &f->insns[cells[i].store]);
        const uint32_t slot = vir::slot_add(f, bytes, bytes, 0, INT64_MIN);
        cells[i].slot = ed.insert(vir::Insn{.op = vir::Op::Slotaddr,
                                            .type = vir::Type::Ptr,
                                            .a = slot},
                                  cells[i].store);
    }
    uint32_t blocks = f->block_count;
    for (uint32_t i = 0; i < exit_count; i++)
        if (!exits[i].is_own)
            exits[i].block = blocks++;

    for (uint32_t i = 0; i < cell_count; i++) {
        const Cell &cell = cells[i];
        vir::Insn store = f->insns[cell.store];
        vir::Insn load = {.op = vir::Op::Load,
                          .type = f->insns[store.b].type,
                          .flags = store.flags,
                          .b = store.c};

        load.a = vir::address_past(ed, cell.root, cell.offset, cell.store);
        store.b = ed.insert(load, cell.store);
        store.a = cell.slot;
        store.c = 0;
        ed.insert(store, cell.store);
    }
    ed.copy(end);
    for (uint32_t i = 0; i < count; i++)
        loop_block_again(&ed, loop->queue[i]);
    for (uint32_t i = 0; i < exit_count; i++) {
        if (!exits[i].is_own)
            continue;
        const vir::Block old = f->blocks[exits[i].to];

        ed.block_restart(exits[i].to);
        for (uint32_t v = old.first; v < old.first + old.parameter_count; v++)
            ed.copy(v);
        stores_make(&ed);
        for (uint32_t v = old.first + old.parameter_count;
             v < old.first + old.insn_count; v++)
            ed.copy(v);
    }
    for (uint32_t i = 0; i < exit_count; i++) {
        if (exits[i].is_own)
            continue;
        ed.block_add(f->blocks[exits[i].to].flags & vir::VirBlockFlagCold);
        stores_make(&ed);
        ed.insert(vir::Insn{.op = vir::Op::Br,
                            .type = vir::Type::Void,
                            .a = exits[i].to},
                  cells[0].store);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

bool sink_loop_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    const uint32_t slots = f->slot_count;
    bool changed = false;

    for (uint32_t round = 0; round < SINK_LOOPS_MAX; round++) {
        if (!vir::dominators_build(f))
            break;
        LoopAccesses loop = {};
        SunkStores stores = {.loop = &loop};
        bool found = false;

        hoist_values_home(&loop, f, ctx);
        /* (an outer loop's header is in front) */
        for (uint32_t h = 1; h < f->block_count && !found; h++)
            found = stores.find(h, slots);
        if (!found)
            break;
        if (!stores.apply(ctx))
            return changed;
        changed = true;
    }
    if (changed)
        vir::blocks_reverse_postorder(f);
    return changed;
}

} // namespace vir
