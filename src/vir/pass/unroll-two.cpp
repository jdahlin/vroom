/*
 * unroll-two: a small vector loop of an even, constant trip count runs its body twice a round, as
 * clang's partial unrolling does with such a loop.
 *
 *     b1(o:i64):                         b1(o:i64):
 *       c = icmp.uge o, 6144               c = icmp.uge o, 6144
 *       brif c, out, body                  brif c, out, body
 *     body:                       =>     body:
 *       ... reads o ...                    ... reads o ...
 *       o1 = add o, 32                     o1 = add o, 32
 *       br b1(o1)                          ... reads o1 ...
 *                                          o2 = add o1, 32
 *                                          br b1(o2)
 *
 * Stockfish's NNUE accumulator update runs 192 rounds of four vector instructions; the counter's
 * add, compare and branch were a third of each round, where clang's loop pays them every other
 * vector.  The test between the two copies is left out: the count is even, so the first copy is
 * never the last.
 *
 * The loop: a header h with two predecessors, the preheader P (a br) and the body B (a br back),
 * where h ends in a brif of `icmp p, N` to B and to a block outside, B's only predecessor is h,
 * p is h's parameter with a constant from P and `add p, c` from B (c > 0), and N is a constant.
 * The rounds stay while p < N or p <= N (signed or unsigned, on either edge of the brif); their
 * count T comes from the constants, and p's last value must not wrap.  Only when T is even and at
 * least UNROLL_TWO_TRIPS_MIN, B has a vector value (the scalar loops are left as they are for now)
 * and h's and B's instructions are at most LoopRounds::SIZE, none with an effect beyond memory
 * reads and writes (no call, asm, atomic, volatile access) and none with an operand list.
 *
 * The rewrite rebuilds B on the editing layer: its instructions, then h's and B's again with h's
 * parameters read as B's arguments to them (the second round), then the br with the second
 * round's arguments; the second round's step is `add p, 2c`.  h's copy of the compare is left
 * unread (dead_values_remove).  Every loop of the function is found first and unrolled in one
 * edit (at most UNROLL_TWO_EDITS), so none is unrolled twice.
 */
#include <array>

#include "loop-rounds.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t UNROLL_TWO_EDITS = 16;
constexpr int64_t UNROLL_TWO_TRIPS_MIN = 4;

/* whether h heads a loop to unroll, into *rounds */
bool two_loop(vir::Function *f, uint32_t h, LoopRounds *rounds)
{
    if (!rounds->find(f, h) || rounds->size > LoopRounds::SIZE ||
        !rounds->vector)
        return false;
    for (uint32_t j = 0; j < rounds->parameter_count; j++) {
        const int64_t trips = rounds->trips(f, j);

        if (trips >= UNROLL_TWO_TRIPS_MIN && !(trips & 1))
            return true;
    }
    return false;
}

/* the body rebuilt with the two rounds; false if its argument list could not be made */
bool two_apply(vir::Editor &ed, vir::Function *f, LoopRounds *rounds)
{
    const uint32_t end = vir::block_terminator(f, rounds->body),
                   first = f->blocks[rounds->body].first;

    ed.block_restart(rounds->body);
    for (uint32_t v = first; v < end; v++)
        ed.copy(v);
    /* the second round: h's parameters are the first round's arguments (old values: the
       editor's map takes them to the copies), the steps start from h's own */
    for (uint32_t j = 0; j < rounds->parameter_count; j++) {
        rounds->base[j] = rounds->header_first + j;
        rounds->start[j] = f->extra[rounds->list + j];
    }
    rounds->round_add(ed, 1);
    return rounds->jump_add(ed, rounds->header);
}

} // namespace

bool unroll_two_run(vir::Function *f, vir::PassContext *ctx)
{
    /* every loop at once, in one edit: a loop unrolled once is not found again */
    std::array<LoopRounds, UNROLL_TWO_EDITS> loops{};
    uint32_t n = 0;

    if (!vir::cfg_build(f))
        return false;
    for (uint32_t h = 1; h < f->block_count && n < loops.size(); h++)
        if (!(f->blocks[h].flags & vir::VirBlockFlagCold) &&
            two_loop(f, h, &loops[n]))
            n++;
    if (!n)
        return false;
    vir::Editor ed(f);

    for (uint32_t i = 0; i < n; i++)
        if (!two_apply(ed, f, &loops[i]))
            ed.failed = true;
    ctx->changes += ed.changes;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
