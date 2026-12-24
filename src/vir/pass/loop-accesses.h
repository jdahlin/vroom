/*
 * What a loop's loads read and its stores write, for the passes that take a load out of a loop:
 * hoist-loop-loads, loop-carried-loads, and rotate-loops, which asks what the other two could do.
 */
#pragma once
#include <array>

#include "../vir-internal.h"
#include "common/checked-arithmetic.h"
#include "natural-loop.h"
#include "vir/alias.h"

namespace vir
{

inline constexpr uint32_t HOIST_MOVED = 0x80000000u,
                          HOIST_NO_HOME = 0x7fffffffu, HOIST_WRITERS_MAX = 64,
                          HOIST_CHAIN_MAX = 8;
inline constexpr int64_t HOIST_OFFSET_MAX = int64_t{1} << 40;

struct LoopAccesses : vir::LoopFinder {
    /* f->scratch: per value its block, HOIST_NO_HOME: a constant */
    uint32_t *home = nullptr;
    /* per block: the stamp of the loop each round of which runs it */
    uint32_t *runs = nullptr;
    std::array<uint32_t, HOIST_WRITERS_MAX> writers = {};
    uint32_t writer_count = 0;
    alias::Pointers pointers = {}; /* (as the pass found the function) */
};

inline uint32_t hoist_home(const LoopAccesses *hoist, uint32_t v)
{
    return hoist->home[v] & ~HOIST_MOVED;
}

inline bool hoist_is_inside(const LoopAccesses *hoist, uint32_t v)
{
    uint32_t b = hoist_home(hoist, v);

    return b != HOIST_NO_HOME && hoist->in_loop[b] == hoist->stamp;
}

/* v is an iconst: its value */
inline bool hoist_constant(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn *c = &f->insns[v];

    if (v >= f->constant_count || c->op != vir::Op::Iconst)
        return false;
    *k = static_cast<int64_t>(c->b | static_cast<uint64_t>(c->c) << 32);
    return true;
}

/* the bytes an access reads or writes, 0: not known */
inline uint32_t hoist_access_bytes(const vir::Function *f, const vir::Insn *in)
{
    vir::Type t = in->type;

    if (in->op == vir::Op::Store)
        t = f->insns[in->b].type;
    if (t == vir::Type::I32 || t == vir::Type::I64)
        return 1u << VIR_INSN_FLAG_WIDTH_LOG2(in->flags);
    return vir::type_size(t);
}

/* address v as a root value and constant offsets; false: an offset out of reach */
inline bool hoist_address(const vir::Function *f, uint32_t v, uint32_t *root,
                          int64_t *off)
{
    int64_t k = 0, sum = 0;

    while (f->insns[v].op == vir::Op::Ptradd &&
           hoist_constant(f, f->insns[v].b, &k)) {
        if (!common::checked_add(sum, k, &sum))
            return false;
        if (sum <= -HOIST_OFFSET_MAX || sum >= HOIST_OFFSET_MAX)
            return false;
        v = f->insns[v].a;
    }
    *root = v;
    *off = sum;
    return true;
}

/* the same address: one value, or one addition made twice (address-sink makes one for each access) */
inline bool hoist_same_root(const vir::Function *f, uint32_t a, uint32_t b)
{
    const vir::Insn &x = f->insns[a], &y = f->insns[b];

    return a == b || (x.op == vir::Op::Ptradd && y.op == vir::Op::Ptradd &&
                      x.a == y.a && x.b == y.b);
}

/* the loop's stores into H->writers; false: something else may write memory, or too many stores */
inline bool hoist_writers_collect(LoopAccesses *hoist, uint32_t count)
{
    const vir::Function *f = hoist->f;

    hoist->writer_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        const vir::Block *k = &f->blocks[hoist->queue[i]];

        for (uint32_t v = k->first; v < k->first + k->insn_count; v++) {
            vir::Op op = f->insns[v].op;

            if (!(vir::opcode_info(op).effects &
                  (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)) &&
                op != vir::Op::Barrier && op != vir::Op::VaArg &&
                op != vir::Op::VaStart)
                continue;
            if (op != vir::Op::Store ||
                hoist->writer_count == HOIST_WRITERS_MAX)
                return false;
            hoist->writers[hoist->writer_count++] = v;
        }
    }
    return true;
}

/* no store of the loop may write the w bytes at root + off that a load reads */
inline bool hoist_bytes_unwritten(const LoopAccesses *hoist, uint32_t root,
                                  int64_t off, int64_t w, uint32_t tag)
{
    const vir::Function *f = hoist->f;

    for (uint32_t i = 0; i < hoist->writer_count; i++) {
        const vir::Insn *in = &f->insns[hoist->writers[i]];
        uint32_t r = 0;
        int64_t o = 0, sw = hoist_access_bytes(f, in);

        if (!vir::may_alias(tag, vir::access_tag(in)))
            continue; /* (a store of another C type: SPEC 7.2) */
        if (alias::pointers_distinct(hoist->pointers, in->a, root))
            continue;
        if (!sw || !hoist_address(f, in->a, &r, &o) ||
            !hoist_same_root(f, r, root) || !(o + sw <= off || off + w <= o))
            return false;
    }
    return true;
}

/* load v's address as constant offsets from a value outside the loop: the additions inside the
   loop into chain; false: it is not */
inline bool hoist_chain(const LoopAccesses *hoist, uint32_t v,
                        std::array<uint32_t, HOIST_CHAIN_MAX> *chain,
                        uint32_t *n)
{
    const vir::Function *f = hoist->f;
    uint32_t x = f->insns[v].a;
    int64_t k = 0;

    *n = 0;
    while (hoist_is_inside(hoist, x)) {
        const vir::Insn *in = &f->insns[x];

        if (in->op != vir::Op::Ptradd || *n == chain->size() ||
            !hoist_constant(f, in->b, &k))
            return false;
        (*chain)[(*n)++] = x;
        x = in->a;
    }
    return true;
}

/* marks the blocks of the loop that every round runs, to its end or out of the loop; the exit of block
   `without` not counted (the header's, of a loop whose test is about to go to its bottom;
   VIR_BLOCK_NONE: none).  *inner_cycle: a cycle in the loop that is not its own */
inline bool hoist_runs_mark(LoopAccesses *hoist, uint32_t header,
                            uint32_t count, uint32_t without,
                            bool *inner_cycle_found)
{
    vir::Function *f = hoist->f;
    uint32_t ncd = VIR_BLOCK_NONE;
    bool inner_cycle = false;

    /* the blocks that dominate every block with a back edge, an exit edge or no successor: the
       dominator chain from their common dominator up to the header */
    for (uint32_t i = 0; i < count; i++) {
        uint32_t b = hoist->queue[i], t = vir::block_terminator(f, b);
        vir::OperandIterator it = {};
        const uint32_t *o = nullptr;
        bool leaves = false, successors = false;

        if (!t)
            return false;
        if (b == without)
            continue;
        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        while ((o = vir::operand_iterator_next(&it))) {
            successors = true;
            leaves =
                leaves || *o == header || hoist->in_loop[*o] != hoist->stamp;
            /* (blocks are numbered so that an edge to a lower or the same number closes a cycle) */
            inner_cycle =
                inner_cycle ||
                (*o != header && hoist->in_loop[*o] == hoist->stamp && *o <= b);
        }
        if (!leaves && successors)
            continue;
        if (ncd == VIR_BLOCK_NONE) {
            ncd = b;
            continue;
        }
        for (uint32_t a = b; a != ncd;) {
            if (a > ncd) {
                a = f->blocks[a].immediate_dominator;
            } else {
                ncd = f->blocks[ncd].immediate_dominator;
            }
        }
    }
    if (ncd == VIR_BLOCK_NONE)
        return false;
    for (uint32_t x = ncd;; x = f->blocks[x].immediate_dominator) {
        hoist->runs[x] = hoist->stamp;
        if (x == header || x == f->blocks[x].immediate_dominator)
            break;
    }
    *inner_cycle_found = inner_cycle;
    return true;
}

/* every value's block, and no loop marked: before the first loop is looked at */
inline void hoist_values_home(LoopAccesses *hoist, vir::Function *f)
{
    vir::Context *x = vir::context_get();

    hoist->f = f;
    hoist->pointers = alias::pointers_describe(f);
    hoist->home = f->scratch;
    hoist->in_loop = x->bs[6];
    hoist->queue = x->bs[7];
    hoist->runs = x->bs[9];
    for (uint32_t b = 0; b < f->block_count; b++)
        hoist->in_loop[b] = hoist->runs[b] = 0;
    for (uint32_t v = 0; v < f->insn_count; v++)
        hoist->home[v] = HOIST_NO_HOME;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t v = f->blocks[b].first;
             v < f->blocks[b].first + f->blocks[b].insn_count; v++)
            hoist->home[v] = b;
}

/* a runs in front of b in a round, which runs both */
inline bool hoist_is_before(const LoopAccesses *hoist, uint32_t a, uint32_t b)
{
    const uint32_t from = hoist_home(hoist, a), to = hoist_home(hoist, b);

    if (from == to)
        return a < b;
    return hoist->dominates(from, to);
}

/* load v of a block that every round runs reads what a store of the loop wrote that every round runs
   too: the last one in front of it, *same_round, or else the round's last, of the round before
   (`sum[x] += ...`).  That store; 0: no such store, or another may write the bytes.  For a loop
   without a cycle inside */
inline uint32_t hoist_carried_store(const LoopAccesses *hoist, uint32_t v,
                                    bool *same_round)
{
    const vir::Function *f = hoist->f;
    const vir::Insn &load = f->insns[v];
    const int64_t w = hoist_access_bytes(f, &load);
    uint32_t root = 0, last = 0, in_front = 0;
    int64_t off = 0;

    *same_round = false;
    if (w != vir::type_size(load.type) ||
        !hoist_address(f, load.a, &root, &off))
        return 0;
    for (uint32_t i = 0; i < hoist->writer_count; i++) {
        const uint32_t s = hoist->writers[i];
        const vir::Insn &store = f->insns[s];
        const int64_t sw = hoist_access_bytes(f, &store);
        uint32_t r = 0;
        int64_t o = 0;
        const bool known = sw && hoist_address(f, store.a, &r, &o) &&
                           hoist_same_root(f, r, root);

        if (known && (o + sw <= off || off + w <= o))
            continue;
        if (known && o == off && sw == w &&
            f->insns[store.b].type == load.type &&
            !(store.flags & vir::VirInsnFlagVol) &&
            hoist->runs[hoist_home(hoist, s)] == hoist->stamp) {
            if (!last || hoist_is_before(hoist, last, s))
                last = s;
            if (hoist_is_before(hoist, s, v) &&
                (!in_front || hoist_is_before(hoist, in_front, s)))
                in_front = s;
            continue;
        }
        if (vir::may_alias(vir::access_tag(&load), vir::access_tag(&store)) &&
            !alias::pointers_distinct(hoist->pointers, load.a, store.a))
            return 0;
    }
    *same_round = in_front != 0;
    if (in_front)
        return in_front;
    return last;
}

} // namespace vir
