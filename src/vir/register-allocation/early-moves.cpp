/*
 * early-moves.cpp: moves on the ways out of a branch that are better made in front of its compare.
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

/* the edge that block s, which holds only its `br`, passes on; NULL: another block, or one whose
   edge moves nothing */
AllocEdge *alloc_lone_edge(const Allocator *a, uint32_t s)
{
    const vir::Function *f = a->function;
    const vir::Block &k = f->blocks[s];
    const uint32_t *edits = &ax.boff[f->block_count + 1 + s];

    if (k.predecessor_count != 1 || k.insn_count != 1 ||
        (k.flags & vir::VirBlockFlagAddr) || edits[0] != edits[1] ||
        f->insns[k.first].op != vir::Op::Br ||
        ax.eidx[ax.soff[s]] == vir::BLOCK_NONE)
        return nullptr;
    return &ax.edge[ax.eidx[ax.soff[s]]];
}

/* the move of the edge that makes constant v in register dst, when no other of its moves has to do
   with dst; NULL: none */
EdgeMove *alloc_edge_constant(const AllocEdge *edge, EdgeMove *moves,
                              uint32_t dst, uint32_t v)
{
    EdgeMove *found = nullptr;

    for (EdgeMove &m : common::vspan(&moves[edge->first], edge->count)) {
        if (m.dst != dst && (m.kind == VirEditRematerialize || m.src != dst))
            continue;
        if (found || m.kind != VirEditRematerialize || m.value != v)
            return nullptr;
        found = &m;
    }
    return found;
}

/* register r is free for a constant from position `from` in block b to the block's end: neither
   the instructions from there on nor the edits between them have to do with it */
bool alloc_register_is_idle(const Allocator *a, uint32_t b, uint32_t from,
                            uint32_t r)
{
    const vir::Function *f = a->function;
    const uint32_t nb = f->block_count;
    uint32_t operands = 0;

    for (uint32_t i = from; i <= alloc_block_last(f, b); i++)
        operands += ax.nop[i] + (f->insns[i].type != vir::Type::Void);
    for (uint32_t j = ax.boff[b + 1] - operands; j < ax.boff[b + 1]; j++)
        if (ax.opr[j] == r)
            return false;
    for (uint32_t e = ax.boff[nb + 2 + b];
         e-- > ax.boff[nb + 1 + b] && ax.edit[e].pos >= from;)
        if (ax.edit[e].dst == r || ax.edit[e].src == r)
            return false;
    return true;
}

/* what register r holds in front of instruction `from` of block b it still holds at the block's end */
bool alloc_register_is_kept(const Allocator *a, uint32_t b, uint32_t from,
                            uint32_t r)
{
    const vir::Function *f = a->function;
    const uint32_t nb = f->block_count;
    uint32_t operand = ax.boff[b + 1];

    for (uint32_t i = alloc_block_last(f, b) + 1; i-- > from;) {
        if (f->insns[i].type != vir::Type::Void && ax.opr[--operand] == r)
            return false;
        operand -= ax.nop[i];
    }
    /* (one at `from` itself is made in front of what is added there) */
    for (uint32_t e = ax.boff[nb + 2 + b];
         e-- > ax.boff[nb + 1 + b] && ax.edit[e].pos > from;)
        if (ax.edit[e].dst == r ||
            (ax.edit[e].kind == VirEditExchange && ax.edit[e].src == r))
            return false;
    return true;
}

/* r may be written in block b as well: it is no callee-saved register, or b is one of the blocks
   that have the frame */
bool alloc_register_may_be_written(const Allocator *a, uint32_t r, uint32_t b)
{
    const uint64_t saved = a->registers->callee[vir::register_class_of(r)];

    return !(saved >> vir::register_number(r) & 1) ||
           a->save_point == vir::BLOCK_NONE ||
           vir::block_dominates(a->function, a->save_point, b);
}

/* what the ends of block b make early, from ax.edit[a->edit_count] on until alloc_edits_insert */
struct EarlyMoves {
    Allocator *a = nullptr;
    uint32_t block = 0, at = 0; /* in front of instruction at of the block */
    uint32_t made = 0;

    void add(const EdgeMove &move);
    void constants_of_both(AllocEdge *yes, AllocEdge *no);
    void next_round(AllocEdge *edge, uint32_t out);
    void one_way(uint32_t *index, uint32_t to, uint32_t out,
                 const AllocEdge *other);
};

void EarlyMoves::add(const EdgeMove &move)
{
    const uint32_t r = move.dst;
    Edit edit{.pos = at,
              .kind = move.kind,
              .dst = static_cast<uint8_t>(r),
              .src = static_cast<uint8_t>(VirRegisterNone),
              .value = move.value};

    if (move.kind == VirEditRematerialize) {
        a->out->statistics.remats++;
        a->out->statistics.edge_rematerializations--;
    } else {
        edit.src = static_cast<uint8_t>(move.src);
        a->out->statistics.moves++;
        a->out->statistics.edge_moves--;
    }
    ax.edit[a->edit_count + made++] = edit;
    if (ax.cfirst[r] != vir::BLOCK_NONE && ax.cfirst[r] > block)
        ax.cfirst[r] = block;
}

/* A constant that both ways out of a branch make in one register is made once, in front of the
   compare: a loop's start value, and what its result is when it does not run.  The way past the
   loop is empty then, so the branch goes there itself; it was a move and a jump on one way in two
   of a recursive function (Shootout/fib2 at -O1: 1.09 of clang's cycles, now 1.00). */
void EarlyMoves::constants_of_both(AllocEdge *yes, AllocEdge *no)
{
    for (uint32_t m = yes->first; m < yes->first + yes->count;) {
        const EdgeMove move = ax.move[m++];
        const uint32_t r = move.dst;

        if (move.kind != VirEditRematerialize || r >= 128 ||
            !alloc_register_may_be_written(a, r, block))
            continue;
        EdgeMove *first = alloc_edge_constant(yes, ax.move, r, move.value);
        EdgeMove *second = alloc_edge_constant(no, ax.move, r, move.value);
        if (!first || !second || !alloc_register_is_idle(a, block, at, r))
            continue;
        add(move);
        a->out->statistics.edge_rematerializations--;
        std::copy(first + 1, &ax.move[yes->first + yes->count], first);
        std::copy(second + 1, &ax.move[no->first + no->count], second);
        yes->count--;
        no->count--;
        m--;
    }
}

/* What a loop's next round needs in other registers moves there in front of the compare, when the
   way out of the loop, to block `out`, reads none of those registers: the branch goes back to the
   header itself, where it left the loop over a block of the moves and a jump.  The last round
   makes the moves for nothing. */
void EarlyMoves::next_round(AllocEdge *edge, uint32_t out)
{
    constexpr uint32_t most = 6;

    if (edge->count > most)
        return;
    for (const EdgeMove &m :
         common::vspan(&ax.move[edge->first], edge->count)) {
        if (m.dst >= 128 || !alloc_register_may_be_written(a, m.dst, block) ||
            !alloc_register_is_idle(a, block, at, m.dst) ||
            (m.kind != VirEditRematerialize &&
             (m.kind != VirEditMove || m.src >= 128)))
            return;
        for (uint32_t j = 0; j < ax.ent_n[out]; j++)
            if (ax.pr[ax.ent_off[out] + j] == m.dst)
                return;
    }
    for (const EdgeMove &m : common::vspan(&ax.move[edge->first], edge->count))
        add(m);
    edge->count = 0;
}

/* Registers that only one way out of the branch moves, on to block `to`: in front of the compare when the
   other way, to block `out`, has nothing in the registers written.  The branch then goes to the block itself,
   where it went to the moves behind the function's code and jumped back from there: CPython's interpreter has
   that where a reference is dropped, 1 % of its jumps.  The other way makes the moves for nothing, so: few of
   them, and not on the way out of a loop or to a cold block. */
void EarlyMoves::one_way(uint32_t *index, uint32_t to, uint32_t out,
                         const AllocEdge *other)
{
    constexpr uint32_t most = 2;
    const vir::Function *f = a->function;
    AllocEdge *edge = &ax.edge[*index];
    const uint32_t loop = a->loops->inner[block];

    if (!edge->count || edge->count > most ||
        (f->blocks[to].flags & vir::VirBlockFlagCold) ||
        (loop != vir::BLOCK_NONE &&
         (to < a->loops->loops[loop].head || to > a->loops->loops[loop].end)))
        return;
    for (const EdgeMove &m :
         common::vspan(&ax.move[edge->first], edge->count)) {
        if (m.kind != VirEditMove || m.dst >= 128 || m.src >= 128 ||
            !alloc_register_may_be_written(a, m.dst, block) ||
            !alloc_register_is_idle(a, block, at, m.dst) ||
            !alloc_register_is_kept(a, block, at, m.src))
            return;
        for (uint32_t j = 0; j < ax.ent_n[out]; j++)
            if (ax.pr[ax.ent_off[out] + j] == m.dst)
                return;
        if (other)
            for (const EdgeMove &o :
                 common::vspan(&ax.move[other->first], other->count))
                if (o.src == m.dst || o.dst == m.dst)
                    return;
    }
    for (const EdgeMove &m : common::vspan(&ax.move[edge->first], edge->count))
        add(m);
    edge->count = 0;
    *index = vir::BLOCK_NONE;
}

/* the `made` edits behind the others into their blocks, from the last block back */
void alloc_edits_insert(Allocator *a, uint32_t made)
{
    const vir::Function *f = a->function;
    const uint32_t nb = f->block_count, count = a->edit_count;

    std::copy_backward(&ax.edit[count], &ax.edit[count + made],
                       &ax.edit[count + 2 * static_cast<size_t>(made)]);
    const Edit *fresh = &ax.edit[count + made];
    uint32_t left = made, old = count;
    a->edit_count = count + made;
    for (uint32_t b = nb; b-- > 0;) {
        const uint32_t from = ax.boff[nb + 1 + b];

        ax.boff[nb + 2 + b] = old + left;
        while (old > from ||
               (left && fresh[left - 1].pos >= f->blocks[b].first)) {
            const bool takes_fresh =
                left && fresh[left - 1].pos >= f->blocks[b].first &&
                (old == from || fresh[left - 1].pos >= ax.edit[old - 1].pos);
            const uint32_t to = old + left - 1;

            if (takes_fresh)
                ax.edit[to] = fresh[--left];
            else
                ax.edit[to] = ax.edit[--old];
        }
    }
}

} // namespace

/* the moves on a branch's ways that are better made in front of its compare */
void alloc_edge_moves_hoist(Allocator *a)
{
    const vir::Function *f = a->function;
    EarlyMoves early{.a = a};

    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t last = alloc_block_last(f, b);
        const vir::Insn &t = f->insns[last];
        if (t.op != vir::Op::Brif || t.b == t.c ||
            ax.soff[b + 1] - ax.soff[b] != 2)
            continue;
        early.block = b;
        early.at = last;
        if (t.a + 1 == last && f->insns[t.a].op == vir::Op::Icmp)
            early.at = t.a;
        uint32_t *ways = &ax.eidx[ax.soff[b]];
        AllocEdge *yes = nullptr, *no = nullptr;
        if (ways[0] == vir::BLOCK_NONE && ways[1] == vir::BLOCK_NONE) {
            yes = alloc_lone_edge(a, t.b);
            no = alloc_lone_edge(a, t.c);
        }
        size_t moves = 0;
        for (const uint32_t way : common::vspan(ways, 2))
            if (way != vir::BLOCK_NONE)
                moves += ax.edge[way].count;
        if (yes)
            moves += yes->count;
        if (no)
            moves += no->count;
        if (!moves || a->edit_count + 2 * (early.made + moves) > edits_most)
            continue;
        for (uint32_t k = 0; k < 2; k++)
            if (ways[k] != vir::BLOCK_NONE &&
                !(t.flags &
                  (k ? vir::VirInsnFlagLikely : vir::VirInsnFlagUnlikely)))
                early.one_way(&ways[k], k ? t.c : t.b, k ? t.b : t.c,
                              ways[1 - k] == vir::BLOCK_NONE
                                  ? nullptr
                                  : &ax.edge[ways[1 - k]]);
        if (yes && no)
            early.constants_of_both(yes, no);
        if (yes && yes->to <= b)
            early.next_round(yes, t.c);
        else if (no && no->to <= b)
            early.next_round(no, t.b);
        if (yes && !yes->count)
            ax.eidx[ax.soff[t.b]] = vir::BLOCK_NONE;
        if (no && !no->count)
            ax.eidx[ax.soff[t.c]] = vir::BLOCK_NONE;
    }
    if (early.made)
        alloc_edits_insert(a, early.made);
}

} // namespace vir
