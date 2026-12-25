/*
 * count-down (from -O1): a counter that nothing but its loop's test reads counts the rounds that are
 * left, down to zero (what LLVM's loop strength reduction makes of it).
 *
 *     br b1(0)                               br b1(v1)
 *   b1(v2:i32):                            b1(v2:i32):
 *     call ...                               call ...
 *     v3:i32 = add v2, 1             =>      v3:i32 = add v2, -1
 *     v4:i32 = icmp.slt v3, v1               v4:i32 = icmp.ne v3, 0
 *     brif v4, b2, b3                        brif v4, b2, b3
 *
 * A subtraction sets the flags the branch reads, so the compare goes; so does the register that
 * held the bound all through the loop.
 *
 * The rounds are bound - first, for a step of one and a test of the stepped value.  `next != bound`
 * needs nothing else: both sides wrap alike.  An order needs to be known in front of the loop,
 * `first < bound` for `next < bound`: from the constants, or a branch that the loop is behind.
 * Without it the loop still has its one round, and the difference would be some other number.
 * Two constants with another step are divided.
 *
 * What a debugger shows of the counter is gone with it.
 */
#include <stdlib.h>

#include <utility>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "natural-loop.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* v is a constant, as a signed number of its type */
bool signed_constant(const vir::Function *f, uint32_t v, int64_t *value)
{
    if (!vir::alias::integer_constant(f, v, value))
        return false;
    if (f->insns[v].type == vir::Type::I32)
        *value = static_cast<int32_t>(*value);
    return true;
}

/* the loop goes on while `next CONDITION bound`; next is counter + step */
struct DownCounter {
    uint32_t parameter = 0; /* its place among the header's */
    uint32_t next = 0, compare = 0, bound = 0, first = 0;
    vir::IntCondition condition = vir::IntCondition::Eq;
    int64_t step = 0;
    bool goes_on_if_true = false;
};

struct CountDown {
    /* how many branches in front of the loop are asked what they say of its bound */
    static constexpr uint32_t BRANCHES_ASKED = 8;

    vir::Function *f = nullptr;
    LoopFinder finder = {};
    uint32_t *uses = nullptr;

    bool in_loop(uint32_t b) const
    {
        return finder.in_loop[b] == finder.stamp;
    }
    /* the block of the loop that instruction v is in, else VIR_BLOCK_NONE */
    uint32_t loop_block_of(uint32_t v, uint32_t count) const
    {
        for (uint32_t i = 0; i < count; i++) {
            const vir::Block &k = f->blocks[finder.queue[i]];
            if (v >= k.first && v < k.first + k.insn_count)
                return finder.queue[i];
        }
        return VIR_BLOCK_NONE;
    }
    bool find_test(DownCounter *counter, uint32_t count) const;
    bool is_known_less(uint32_t pre, vir::IntCondition less, uint32_t a,
                       uint32_t b) const;
    bool rounds_constant(const DownCounter &counter, int64_t *rounds) const;
    bool is_counted(const DownCounter &counter, uint32_t pre,
                    int64_t *rounds) const;
};

/* the two instructions that read next, apart from the `br` back: a compare with a value the loop
   does not change, and a branch by it out of the loop */
bool CountDown::find_test(DownCounter *counter, uint32_t count) const
{
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t t = vir::block_terminator(f, finder.queue[i]);
        const vir::Insn &out = f->insns[t];

        if (out.op != vir::Op::Brif || in_loop(out.b) == in_loop(out.c) ||
            out.a < f->constant_count)
            continue;
        const vir::Insn &compare = f->insns[out.a];
        if (compare.op != vir::Op::Icmp || uses[out.a] != 1 ||
            (compare.a != counter->next && compare.b != counter->next) ||
            compare.a == compare.b)
            continue;
        counter->compare = out.a;
        counter->condition = vir::int_condition(&compare);
        counter->bound = compare.b;
        if (compare.b == counter->next) {
            counter->bound = compare.a;
            counter->condition = vir::int_condition_swapped(counter->condition);
        }
        counter->goes_on_if_true = in_loop(out.b);
        if (!counter->goes_on_if_true)
            counter->condition =
                vir::int_condition_inverted(counter->condition);
        return loop_block_of(out.a, count) == finder.queue[i] &&
               (counter->bound < f->constant_count ||
                loop_block_of(counter->bound, count) == VIR_BLOCK_NONE);
    }
    return false;
}

/* a branch that block pre is behind has found `a LESS b` (Slt or Ult) */
bool CountDown::is_known_less(uint32_t pre, vir::IntCondition less, uint32_t a,
                              uint32_t b) const
{
    int64_t low = 0;
    const bool from_zero = signed_constant(f, a, &low) && !low;

    for (uint32_t i = 0; i < BRANCHES_ASKED; i++) {
        const vir::Block &k = f->blocks[pre];
        if (k.immediate_dominator == VIR_BLOCK_NONE || pre == 0)
            return false;
        const uint32_t way = pre;
        pre = k.immediate_dominator;
        const vir::Insn &out = f->insns[vir::block_terminator(f, pre)];
        if (k.predecessor_count != 1 || out.op != vir::Op::Brif ||
            out.b == out.c || out.a < f->constant_count)
            continue;
        const vir::Insn &test = f->insns[out.a];
        if (test.op != vir::Op::Icmp)
            continue;
        vir::IntCondition condition = vir::int_condition(&test);
        if (out.c == way)
            condition = vir::int_condition_inverted(condition);
        uint32_t left = test.a, right = test.b;
        if (left == b) {
            std::swap(left, right);
            condition = vir::int_condition_swapped(condition);
        }
        if (right != b)
            continue;
        int64_t with = 0;
        if (left == a && (condition == less ||
                          (from_zero && less == vir::IntCondition::Ult &&
                           condition == vir::IntCondition::Ne)))
            return true;
        /* (a constant below b that is not below a) */
        if (signed_constant(f, a, &low) && signed_constant(f, left, &with) &&
            less == vir::IntCondition::Slt &&
            ((condition == vir::IntCondition::Slt && with >= low) ||
             (condition == vir::IntCondition::Sle && with > low)))
            return true;
    }
    return false;
}

/* the rounds between two constants */
bool CountDown::rounds_constant(const DownCounter &counter,
                                int64_t *rounds) const
{
    int64_t first = 0, bound = 0, distance = 0;
    int64_t step = counter.step;

    if (!signed_constant(f, counter.first, &first) ||
        !signed_constant(f, counter.bound, &bound) || first < INT32_MIN ||
        first > INT32_MAX || bound < INT32_MIN || bound > INT32_MAX ||
        step < INT32_MIN || step > INT32_MAX)
        return false;
    distance = bound - first;
    if (step < 0) {
        step = -step;
        distance = -distance;
    }
    if (distance <= 0)
        return false;
    switch (counter.condition) {
    case vir::IntCondition::Ne:
        if (distance % step)
            return false;
        break;
    case vir::IntCondition::Ult:
    case vir::IntCondition::Ugt:
        if (first < 0 || bound < 0)
            return false;
        break;
    case vir::IntCondition::Slt:
    case vir::IntCondition::Sgt:
        break;
    default:
        return false;
    }
    if (distance + step > INT32_MAX)
        return false;
    *rounds = (distance + step - 1) / step;
    /* (the value that ends the loop is past the bound: one that wraps there goes on) */
    const int64_t last = first + *rounds * counter.step;
    return last >= INT32_MIN && last <= INT32_MAX &&
           (counter.condition != vir::IntCondition::Ugt || last >= 0);
}

/* the loop runs bound - first rounds (first - bound for a step of -1); *rounds: they are constant,
   else 0 */
bool CountDown::is_counted(const DownCounter &counter, uint32_t pre,
                           int64_t *rounds) const
{
    const bool up = counter.step == 1;
    int64_t zero = 0;

    switch (counter.condition) {
    case vir::IntCondition::Slt:
    case vir::IntCondition::Ult:
        if (counter.step < 0)
            return false;
        break;
    case vir::IntCondition::Sgt:
    case vir::IntCondition::Ugt:
        if (counter.step > 0)
            return false;
        break;
    case vir::IntCondition::Ne:
        break;
    default:
        return false;
    }
    if (counter.step < 0 && signed_constant(f, counter.bound, &zero) && !zero)
        return false; /* (it does already) */
    if (rounds_constant(counter, rounds))
        return true;
    *rounds = 0;
    if (!up && counter.step != -1)
        return false;
    if (counter.condition == vir::IntCondition::Ne)
        return true;
    if (up)
        return is_known_less(pre, counter.condition, counter.first,
                             counter.bound);
    return is_known_less(pre, vir::int_condition_swapped(counter.condition),
                         counter.bound, counter.first);
}

/* parameter `at` of header h counts rounds for the test alone */
bool counter_find(const CountDown &down, uint32_t h, uint32_t at, uint32_t pre,
                  uint32_t count, DownCounter *counter)
{
    const vir::Function *f = down.f;
    const vir::Block &k = f->blocks[h];
    const uint32_t p = k.first + at;
    uint32_t latch = VIR_BLOCK_NONE;

    if ((f->insns[p].type != vir::Type::I32 &&
         f->insns[p].type != vir::Type::I64) ||
        down.uses[p] != 1 || k.predecessor_count != 2)
        return false;
    for (uint32_t i = 0; i < 2; i++)
        if (const uint32_t from = f->extra[k.predecessor_first + i];
            from != pre)
            latch = from;
    const vir::Insn &back = f->insns[vir::block_terminator(f, latch)];
    if (back.op != vir::Op::Br)
        return false;
    counter->parameter = at;
    counter->first = f->extra[f->insns[vir::block_terminator(f, pre)].c + at];
    counter->next = f->extra[back.c + at];
    if (counter->next < f->constant_count)
        return false;
    const vir::Insn &next = f->insns[counter->next];
    if (next.op != vir::Op::Add || next.a != p ||
        !signed_constant(f, next.b, &counter->step) || !counter->step ||
        counter->step == INT64_MIN || down.uses[counter->next] != 2 ||
        !down.find_test(counter, count))
        return false;
    /* (stepped and tested in every round: the test's block is on the way to the way back) */
    const uint32_t tested = down.loop_block_of(counter->compare, count);
    return down.finder.dominates(tested, latch);
}

} // namespace

bool count_down_run(vir::Function *f, vir::PassContext *ctx)
{
    if (f->block_count < 2 || !vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    common::AutoFree uses =
        static_cast<uint32_t *>(calloc(f->insn_count, sizeof(uint32_t)));
    common::AutoFree blocks = static_cast<uint32_t *>(
        calloc(size_t{f->block_count} * 2, sizeof(uint32_t)));
    if (!uses || !blocks)
        return false;
    for (const vir::Block &k : f->blocks_range())
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            vir::OperandIterator it = {};
            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            while (const uint32_t *o = vir::operand_iterator_next(&it))
                uses[*o]++;
        }
    CountDown down = {.f = f, .uses = uses};
    down.finder.f = f;
    down.finder.in_loop = blocks;
    down.finder.queue = blocks + f->block_count;
    vir::Editor ed(f);

    for (uint32_t h = 1; h < f->block_count; h++) {
        uint32_t pre = VIR_BLOCK_NONE;
        const uint32_t count = down.finder.find(h, &pre);

        for (uint32_t at = 0; count && at < f->blocks[h].parameter_count;
             at++) {
            DownCounter counter;
            int64_t rounds = 0;
            if (!counter_find(down, h, at, pre, count, &counter) ||
                !down.is_counted(counter, pre, &rounds))
                continue;
            const vir::Block before = f->blocks[pre];
            const vir::Type type = f->insns[counter.next].type;
            const uint32_t end = before.first + before.insn_count - 1;
            const uint32_t place = f->insns[end].c + at;
            auto constant = [&](int64_t value) {
                vir::Insn in = {.op = vir::Op::Iconst,
                                .type = type,
                                .b = static_cast<uint32_t>(value)};
                if (type == vir::Type::I64)
                    in.c = static_cast<uint32_t>(static_cast<uint64_t>(value) >>
                                                 32);
                return ed.insert(in, end);
            };
            ed.block_restart(pre);
            for (uint32_t v = before.first; v < end; v++)
                ed.copy(v);
            uint32_t left = 0;
            if (rounds) {
                left = constant(rounds);
            } else {
                uint32_t from = counter.bound, take = counter.first;
                if (counter.step < 0)
                    std::swap(from, take);
                int64_t k = 0;
                left = from;
                if (!signed_constant(f, take, &k) || k)
                    left = ed.insert({.op = vir::Op::Sub,
                                      .type = type,
                                      .a = from,
                                      .b = take},
                                     end);
            }
            const uint32_t minus_one = constant(-1), zero = constant(0);
            f->extra[place] = left;
            ed.copy(end);
            vir::Insn &next = f->insns[counter.next];
            next.b = minus_one;
            next.flags = 0;
            vir::Insn &compare = f->insns[counter.compare];
            compare.a = counter.next;
            compare.b = zero;
            compare.flags = static_cast<uint16_t>(vir::IntCondition::Eq);
            if (counter.goes_on_if_true)
                compare.flags = static_cast<uint16_t>(vir::IntCondition::Ne);
            break; /* (the preheader has moved: one for each loop) */
        }
    }
    if (!ed.changes)
        return false;
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
