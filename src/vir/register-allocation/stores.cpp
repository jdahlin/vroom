/*
 * stores.cpp: a value's stores become one where that runs no more often.
 */
#include <algorithm>
#include <array>
#include <bit>
#include "common/keep-extremum.h"
#include "common/literal.h"
#include "common/scoped-cleanup.h"
#include "common/span.h"
#include "state.h"

namespace vir
{

namespace
{

/* where the stores of a value become one */
struct StorePlace {
    uint64_t runs = 0;                /* of the stores, together */
    uint32_t stores = 0;              /* how many there are */
    uint32_t defined = 0;             /* the block of its definition */
    uint32_t block = vir::BLOCK_NONE; /* dominates them all */
    uint32_t next = 0; /* the next value stored at the end of that block */
    bool own = false;  /* the block has a store already */
};

/* a store of the value that runs `runs` times, in block b or on an edge from it */
void alloc_store_note(const Allocator *a, StorePlace *place, uint32_t b,
                      uint64_t runs)
{
    const Function *f = a->function;

    place->runs += runs;
    place->stores++;
    if (place->block == vir::BLOCK_NONE)
        place->block = b;
    while (!block_dominates(f, place->block, b))
        place->block = f->blocks[place->block].immediate_dominator;
}

/* the register that holds v at the end of block b */
uint32_t alloc_end_register(const Allocator *a, uint32_t b, uint32_t v)
{
    for (uint32_t x = ax.end_off[b]; x < ax.end_off[b] + ax.end_n[b]; x++)
        if (ax.pv[x] == v)
            return ax.pr[x];
    return VirRegisterNone;
}

/* the move stores its value in the value's own slot */
bool alloc_move_is_store(const Allocator *a, const EdgeMove *move)
{
    return (move->dst & vir::LOCATION_SLOT) &&
           !(move->src & vir::LOCATION_SLOT) && move->kind == VirEditMove &&
           (move->dst & ~vir::LOCATION_SLOT) == ax.slot[move->value];
}

/* block b has an edit that stores v */
bool alloc_block_stores(const Allocator *a, uint32_t b, uint32_t v)
{
    const uint32_t nb = a->function->block_count;

    for (uint32_t e = ax.boff[nb + 1 + b]; e < ax.boff[nb + 2 + b]; e++)
        if (ax.edit[e].kind == VirEditStore && ax.edit[e].value == v)
            return true;
    return false;
}

/* v can be stored at the end of block b, which its definition dominates */
bool alloc_store_fits(const Allocator *a, uint32_t b, uint32_t v)
{
    const Function *f = a->function;
    const Op last = f->insns[block_terminator(f, b)].op;

    return (last == Op::Br || last == Op::Brif) &&
           (alloc_end_register(a, b, v) != VirRegisterNone ||
            alloc_block_stores(a, b, v));
}

/* the block where one store of v does for all: of those that dominate them the one that runs least, the nearest of
   equals, or v's definition.  None when the stores run less than that, or in front of the save point, where there is
   no frame yet */
void alloc_store_place(const Allocator *a, const uint64_t *frequency,
                       StorePlace *place, uint32_t v)
{
    constexpr uint32_t steps = 256; /* up the dominator tree */
    const Function *f = a->function;
    const bool framed =
        a->save_point != vir::BLOCK_NONE && !ax.inp[place->block];
    uint32_t best = vir::BLOCK_NONE;
    uint32_t b = place->block;

    for (uint32_t k = 0; k < steps && b != place->defined; k++) {
        if (framed && ax.inp[b])
            break;
        if ((best == vir::BLOCK_NONE || frequency[b] < frequency[best]) &&
            alloc_store_fits(a, b, v))
            best = b;
        b = f->blocks[b].immediate_dominator;
    }
    b = place->defined;
    if (!(framed && ax.inp[b]) &&
        (best == vir::BLOCK_NONE || frequency[b] < frequency[best]))
        best = b;
    /* (the shares of a branch's ways are rounded: together a little less than the branch) */
    const uint64_t runs = place->runs + place->runs / 256;
    if (best == vir::BLOCK_NONE || frequency[best] > runs ||
        (frequency[best] >= place->runs && place->stores == 1)) {
        place->block = vir::BLOCK_NONE;
        return;
    }
    place->block = best;
    if (best == place->defined) {
        ax.sdef[v] = 1;
        place->block = vir::BLOCK_NONE;
    }
}

/* a store of v in block b, or on an edge from it, is one too many: its slot is current */
bool alloc_store_is_covered(const Allocator *a, const StorePlace &place,
                            uint32_t v, uint32_t b)
{
    return ax.sdef[v] || (place.block != vir::BLOCK_NONE &&
                          block_dominates(a->function, place.block, b));
}

} // namespace

/*
 * The stores of a value (evictions' and edges') are one instead, where that runs no more often than they do together:
 * a value is never written again, so its slot stays current.  So stores in a loop go in front of it, and those on
 * the ways to several calls in front of the branch.
 */
bool alloc_stores_hoist(Allocator *a)
{
    const Function *f = a->function;
    const uint32_t nb = f->block_count;

    if (!a->spill_count)
        return true;
    const common::AutoFree places = static_cast<StorePlace *>(
        malloc(static_cast<size_t>(f->insn_count) * sizeof(StorePlace)));
    const common::AutoFree first =
        static_cast<uint32_t *>(calloc(nb, sizeof(uint32_t)));
    StorePlace *place = places;
    uint32_t *stored = first; /* per block: the values stored at its end */

    const uint64_t *frequency = a->frequency;

    if (!place || !stored)
        return false;
    for (uint32_t b = 0; b < nb; b++) {
        const Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            place[i] = StorePlace{.defined = b};
    }
    for (uint32_t b = 0; b < nb; b++)
        for (uint32_t e = ax.boff[nb + 1 + b]; e < ax.boff[nb + 2 + b]; e++)
            if (ax.edit[e].kind == VirEditStore)
                alloc_store_note(a, &place[ax.edit[e].value], b, frequency[b]);
    for (uint32_t g = 0; g < a->edge_count; g++) {
        const AllocEdge *edge = &ax.edge[g];
        const uint64_t runs =
            std::min(frequency[edge->from], frequency[edge->to]);

        for (uint32_t m = edge->first; m < edge->first + edge->count; m++)
            if (alloc_move_is_store(a, &ax.move[m]))
                alloc_store_note(a, &place[ax.move[m].value], edge->from, runs);
    }
    for (uint32_t b = 0; b < nb; b++) {
        const Block *k = &f->blocks[b];

        for (uint32_t v = k->first; v < k->first + k->insn_count; v++) {
            if (place[v].block != vir::BLOCK_NONE && !ax.sdef[v])
                alloc_store_place(a, frequency, &place[v], v);
            else
                place[v].block = vir::BLOCK_NONE;
        }
    }
    /* the stores that makes redundant */
    uint32_t kept = 0;
    uint32_t e = 0;

    for (uint32_t b = 0; b < nb; b++) {
        const uint32_t end = ax.boff[nb + 2 + b];

        ax.boff[nb + 1 + b] = kept;
        for (; e < end; e++) {
            const uint32_t v = ax.edit[e].value;

            if (ax.edit[e].kind == VirEditStore) {
                const bool first_there = place[v].block == b && !place[v].own;

                if (!first_there && alloc_store_is_covered(a, place[v], v, b))
                    continue;
                place[v].own |= first_there;
            }
            ax.edit[kept++] = ax.edit[e];
        }
    }
    ax.boff[2 * nb + 1] = kept;
    for (uint32_t g = 0; g < a->edge_count; g++) {
        AllocEdge *edge = &ax.edge[g];
        uint32_t n = edge->first;

        for (uint32_t m = edge->first; m < edge->first + edge->count; m++) {
            const uint32_t v = ax.move[m].value;

            if (!alloc_move_is_store(a, &ax.move[m]) ||
                !alloc_store_is_covered(a, place[v], v, edge->from))
                ax.move[n++] = ax.move[m];
        }
        edge->count = n - edge->first;
    }
    /* the new ones, each behind its block's edits: from the last block back, in place */
    uint32_t made = 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        if (place[v].block == vir::BLOCK_NONE || place[v].own)
            continue;
        place[v].next = stored[place[v].block];
        stored[place[v].block] = v;
        made++;
    }
    a->edit_count = kept + made;
    for (uint32_t b = nb; b-- > 0 && made;) {
        const uint32_t from = ax.boff[nb + 1 + b];
        const uint32_t end = ax.boff[nb + 2 + b];

        ax.boff[nb + 2 + b] = end + made;
        for (uint32_t v = stored[b]; v; v = place[v].next)
            ax.edit[end + --made] =
                Edit{.pos = alloc_block_last(f, b),
                     .kind = VirEditStore,
                     .dst = VirRegisterNone,
                     .src = static_cast<uint8_t>(alloc_end_register(a, b, v)),
                     .value = v};
        memmove(&ax.edit[from + made], &ax.edit[from],
                static_cast<size_t>(end - from) * sizeof(Edit));
    }
    return true;
}

} // namespace vir
