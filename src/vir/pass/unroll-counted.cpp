/*
 * unroll-counted (-O2): a small loop whose number of rounds is known only when it starts runs 2, 4
 * or 8 of them at a time, while that many are left, and then the rest one by one:
 *
 *     for (; i < n; i++)            for (; i < n - 3; i += 4) { round; round; round; round; }
 *         round;             =>     for (; i < n; i++)
 *                                       round;
 *
 * A round pays for the counter's step, its test and the branch: three instructions around the
 * two stores of Skia's memset.  The rounds in a row also read their addresses off one counter.
 *
 * The loop is LoopRounds' (loop-rounds.h): a header with the test, one block, no calls.  Its test
 * compares a parameter p that each round steps by a constant c with a value from outside, and the
 * loop goes on while
 *     p < n, p <= n (signed or unsigned, c > 0), p > n, p >= n (c < 0): then U rounds are left
 *         while p is on the same side of n - (U - 1) * c, a bound made once in front.  Where that
 *         wraps around (a test in front, or known from constants) the loop runs as it was;
 *     p != n: while (n - p) / c, unsigned, is at least U.  n is then not met before, also where c
 *         does not divide the distance and p would go round;
 *     p < n of pointers: while the distance n - p, signed, is above (U - 1) * c.
 *
 * As clang's run-time unrolling for x86-64, U is the largest that keeps the rounds within 28
 * instructions, so a loop of more than 14 stays.  A loop marked `short` stays: the vectorizer's
 * rest, of fewer rounds than lanes.  So does one that constants show to run less than twice U.
 */
#include <array>

#include "loop-rounds.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t UNROLL_INSTRUCTIONS = 28, UNROLL_COUNT = 8,
                   UNROLL_LOOPS = 16, NEW_BLOCKS = 5;

struct Counted : LoopRounds {
    uint32_t counter = 0; /* the index of p */
    uint32_t bound = 0;   /* n */
    int64_t by = 0;       /* c */
    uint32_t rounds = 0;  /* U */
    vir::IntCondition condition{};
};

/* in is an instruction of its own: not what an address or a register's name takes */
bool counts(const vir::Function *f, const vir::Insn &in)
{
    uint64_t k = 0;

    switch (in.op) {
    case vir::Op::Trunc:
    case vir::Op::Bitcast:
        return false;
    case vir::Op::Ptradd:
        return !vir::alias::integer_constant(f, in.b, &k);
    case vir::Op::Mul:
        return !vir::alias::integer_constant(f, in.b, &k) ||
               (k != 2 && k != 4 && k != 8);
    default:
        return true;
    }
}

bool is_in_block(const vir::Block &k, uint32_t v)
{
    return v >= k.first && v < k.first + k.insn_count;
}

/* n is not computed in the loop */
bool is_outside(const vir::Function *f, const Counted &loop, uint32_t n)
{
    return !is_in_block(f->blocks[loop.header], n) &&
           !is_in_block(f->blocks[loop.body], n);
}

/* the direction c must have for the condition: 1 up, -1 down, 0 either, 2: not a counted loop */
int direction(vir::IntCondition condition)
{
    switch (condition) {
    case vir::IntCondition::Slt:
    case vir::IntCondition::Sle:
    case vir::IntCondition::Ult:
    case vir::IntCondition::Ule:
        return 1;
    case vir::IntCondition::Sgt:
    case vir::IntCondition::Sge:
    case vir::IntCondition::Ugt:
    case vir::IntCondition::Uge:
        return -1;
    case vir::IntCondition::Ne:
        return 0;
    default:
        return 2;
    }
}

/* n is no constant from which the unrolled loop's bound, n - (U - 1) * c, would wrap around */
bool bound_fits(const vir::Function *f, const Counted &loop, vir::Type type)
{
    uint64_t n = 0;

    if (loop.condition == vir::IntCondition::Ne || type == vir::Type::Ptr ||
        !vir::alias::integer_constant(f, loop.bound, &n))
        return true;
    const bool is_signed = loop.condition < vir::IntCondition::Ult;
    const common::Int128 bound = round_value(n, type, is_signed) -
                                 (common::Int128{loop.rounds} - 1) * loop.by;
    return bound == round_value(static_cast<uint64_t>(bound), type, is_signed);
}

bool counted_find(const vir::Function *f, uint32_t h, Counted *loop)
{
    if ((f->blocks[h].flags &
         (vir::VirBlockFlagShort | vir::VirBlockFlagCold)) ||
        !loop->find(f, h) ||
        !round_condition(f, h, loop->body, &loop->condition))
        return false;
    const vir::Insn &compare =
        f->insns[f->insns[vir::block_terminator(f, h)].a];
    loop->counter = compare.a - loop->header_first;
    loop->bound = compare.b;
    uint64_t constant = 0;
    if (loop->counter >= loop->parameter_count || !loop->step[loop->counter] ||
        !is_outside(f, *loop, loop->bound) ||
        !vir::alias::integer_constant(f, loop->step[loop->counter], &constant))
        return false;
    const vir::Type type = f->insns[compare.a].type;
    loop->by = static_cast<int64_t>(constant);
    if (type == vir::Type::I32)
        loop->by = static_cast<int32_t>(constant);
    if (loop->subtracts[loop->counter] && loop->by != INT64_MIN)
        loop->by = -loop->by;
    const int way = direction(loop->condition);
    if (!loop->by || loop->by > 4096 || loop->by < -4096 || way == 2 ||
        (way == 1 && loop->by < 0) || (way == -1 && loop->by > 0))
        return false;
    /* (pointers: up to the end, below it or unlike it) */
    if (type == vir::Type::Ptr && loop->condition != vir::IntCondition::Ult &&
        loop->condition != vir::IntCondition::Ne)
        return false;

    uint32_t size = 1; /* (the branch) */
    for (uint32_t b : {loop->header, loop->body})
        for (uint32_t v = f->blocks[b].first + f->blocks[b].parameter_count;
             v < vir::block_terminator(f, b); v++)
            size += counts(f, f->insns[v]);
    loop->rounds = UNROLL_COUNT;
    while (loop->rounds * size > UNROLL_INSTRUCTIONS)
        loop->rounds /= 2;
    if (loop->rounds < 2)
        return false;
    if (!bound_fits(f, *loop, type))
        return false;
    const int64_t trips = loop->trips(f, loop->counter);
    return !trips || trips >= int64_t{2} * loop->rounds;
}

/* builds what is in front of the rounds and tests that enough are left */
struct Entry {
    vir::Editor &ed;
    const Counted &loop;
    uint32_t at; /* (the source location) */
    vir::Type type;

    uint32_t constant(vir::Type t, int64_t k) const
    {
        uint32_t high = 0;
        if (t == vir::Type::I64)
            high = static_cast<uint32_t>(static_cast<uint64_t>(k) >> 32);
        return ed.insert({.op = vir::Op::Iconst,
                          .type = t,
                          .b = static_cast<uint32_t>(k),
                          .c = high},
                         at);
    }
    uint32_t compare(vir::IntCondition code, uint32_t a, uint32_t b) const
    {
        return ed.insert(
            {.op = vir::Op::Icmp,
             .type = vir::Type::I32,
             .flags = static_cast<uint16_t>(std::to_underlying(code)),
             .a = a,
             .b = b},
            at);
    }
    bool by_distance() const
    {
        return loop.condition == vir::IntCondition::Ne ||
               type == vir::Type::Ptr;
    }
    /* what lies between p's first value that has U rounds left and n: (U - 1) * c */
    int64_t ahead() const
    {
        return (int64_t{loop.rounds} - 1) * loop.by;
    }
    uint64_t ahead_bits() const
    {
        return static_cast<uint64_t>(ahead());
    }
    /* n - (U - 1) * c, and in *fits whether that is no further round (0: known to be) */
    uint32_t bound(uint32_t *fits) const
    {
        uint64_t n = 0;

        *fits = 0;
        if (vir::alias::integer_constant(ed.f, loop.bound,
                                         &n)) /* (bound_fits) */
            return constant(type, static_cast<int64_t>(n - ahead_bits()));
        const uint32_t made = ed.insert({.op = vir::Op::Add,
                                         .type = type,
                                         .a = loop.bound,
                                         .b = constant(type, -ahead())},
                                        at);
        vir::IntCondition code = vir::IntCondition::Slt;
        const bool is_unsigned = loop.condition >= vir::IntCondition::Ult;

        if (is_unsigned && loop.by > 0)
            code = vir::IntCondition::Ult;
        else if (is_unsigned)
            code = vir::IntCondition::Ugt;
        else if (loop.by < 0)
            code = vir::IntCondition::Sgt;
        *fits = compare(code, made, loop.bound);
        return made;
    }
    /* U rounds are left at counter p */
    uint32_t enough(uint32_t p, uint32_t limit) const
    {
        if (!by_distance())
            return compare(loop.condition, p, limit);
        uint32_t to = loop.bound, from = p;
        vir::Op op = vir::Op::Sub;
        vir::Type t = type;
        if (loop.by < 0)
            std::swap(to, from);
        if (type == vir::Type::Ptr) {
            op = vir::Op::Psub;
            t = vir::Type::I64;
        }
        const uint32_t distance =
            ed.insert({.op = op, .type = t, .a = to, .b = from}, at);
        if (loop.condition == vir::IntCondition::Ult)
            return compare(vir::IntCondition::Sgt, distance,
                           constant(t, ahead()));
        int64_t all = ahead() + loop.by;
        if (all < 0)
            all = -all;
        return compare(vir::IntCondition::Uge, distance, constant(t, all));
    }
};

/* the loop of U rounds between the block in front and the header */
bool counted_apply(vir::Editor &ed, vir::Function *f, Counted *loop)
{
    const uint32_t np = loop->parameter_count, h = loop->header;
    const uint32_t entry = vir::block_terminator(f, loop->front),
                   front_first = f->blocks[loop->front].first,
                   test = vir::block_terminator(f, h);
    const Entry make{.ed = ed,
                     .loop = *loop,
                     .at = test,
                     .type = f->insns[loop->header_first + loop->counter].type};

    for (uint32_t j = 0; j < np; j++)
        loop->start[j] = f->extra[f->insns[entry].c + j];
    /* (the blocks blocks_make put in front of the header) */
    const uint32_t around = h - 5, enter = h - 4, head = h - 3, rounds = h - 2,
                   rest = h - 1;
    f->blocks[head].flags = f->blocks[h].flags;
    f->blocks[rounds].flags = f->blocks[loop->body].flags;

    ed.block_restart(loop->front);
    for (uint32_t v = front_first; v < entry; v++)
        ed.copy(v);
    uint32_t limit = 0, fits = 0;
    if (!make.by_distance())
        limit = make.bound(&fits);
    if (fits)
        ed.insert({.op = vir::Op::Brif,
                   .type = vir::Type::Void,
                   .a = fits,
                   .b = enter,
                   .c = around},
                  entry);
    else
        ed.insert({.op = vir::Op::Br, .type = vir::Type::Void, .a = enter},
                  entry);
    ed.block_restart(around);
    if (!loop->jump_add(ed, h))
        return false;
    ed.block_restart(enter);
    if (!loop->jump_add(ed, head))
        return false;

    ed.block_restart(head);
    for (uint32_t j = 0; j < np; j++)
        loop->start[j] = loop->base[j] =
            ed.insert(f->insns[loop->header_first + j], loop->header_first);
    ed.insert({.op = vir::Op::Brif,
               .type = vir::Type::Void,
               .a = make.enough(loop->base[loop->counter], limit),
               .b = rounds,
               .c = rest},
              test);
    ed.block_restart(rest);
    if (!loop->jump_add(ed, h))
        return false;
    ed.block_restart(rounds);
    for (uint32_t k = 0; k < loop->rounds; k++)
        loop->round_add(ed, k);
    if (!loop->jump_add(ed, head))
        return false;
    f->blocks[h].flags |= vir::VirBlockFlagShort;
    return true;
}

/* five empty blocks in front of each loop's header, where the layout is to have them; false: no
   room */
bool blocks_make(vir::Function *f, std::array<Counted, UNROLL_LOOPS> &loops,
                 uint32_t count)
{
    uint32_t *order = vir::context_get()->bs[2], m = 0, made = f->block_count,
             moved = 0;
    const uint32_t old = f->block_count;

    for (uint32_t k = 0; k < NEW_BLOCKS * count; k++)
        if (vir::block_add(f, 0) == vir::BLOCK_NONE)
            return false;
    for (uint32_t b = 0; b < old; b++) {
        if (moved < count && loops[moved].header == b) {
            moved++;
            for (uint32_t k = 0; k < NEW_BLOCKS; k++)
                order[m++] = made++;
        }
        order[m++] = b;
    }
    vir::blocks_reorder(f, order);
    const uint32_t *place = vir::context_get()->bs[3]; /* (blocks_reorder's) */
    for (Counted &loop : common::vspan(loops.data(), count))
        for (uint32_t *b : {&loop.header, &loop.front, &loop.body})
            *b = place[*b];
    return true;
}

} // namespace

bool unroll_counted_run(vir::Function *f, vir::PassContext *ctx)
{
    std::array<Counted, UNROLL_LOOPS> loops{};
    uint32_t n = 0;

    if (!vir::cfg_build(f))
        return false;
    for (uint32_t h = 1; h < f->block_count && n < loops.size(); h++)
        if (counted_find(f, h, &loops[n]))
            n++;
    if (!n)
        return false;
    if (!blocks_make(f, loops, n))
        return false;
    vir::Editor ed(f);
    for (uint32_t i = 0; i < n && !ed.failed; i++)
        if (!counted_apply(ed, f, &loops[i]))
            ed.failed = true;
    ctx->changes += ed.changes;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
