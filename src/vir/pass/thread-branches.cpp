/*
 * thread-branches: a branch that an earlier branch on the same condition decides goes its way
 * without the test, as LLVM's SimplifyCFG and jump threading do.
 *
 *     a: brif c, x, y                     a: brif c, x, y
 *     x: ...; br m(1)                     x: ...; br m1(1)
 *     y: ...; br m(2)              =>     y: ...; br m(2)
 *     m(p): k = p * 3                     m1(p'): k' = p' * 3;  br t     (t reads p' and k')
 *           brif c, t, e                  m(p):   k = p * 3;    br e
 *
 * `if (c) ...; work; if (c) ...` is that, and so is a flag that a condition is kept in
 * (bool left = in && !before; if (left) ...).
 *
 * A way into m knows c when it is a side of a brif on c, or lies behind a block that is a side of
 * one and has no other way in.  c is the same value, or its comparison with 0, either way round; a c
 * that is a parameter of m is what the way passes, and one that m computes from a parameter in a few steps
 * (condition-chain.h) is known where the way passes a constant.
 * A block that does nothing but test is jumped past first, which needs no copy (jump-past-tests.cpp).
 * When every way in agrees, m only loses its test.  Else those that know c to be true get a copy of
 * m that goes on to its true side (those that know it false, when none does), and the rest keep m: a
 * later round looks at it again.  No more instructions run than before, but the function grows by a
 * copy of m, which is at most THREAD_INSNS_MAX instructions and holds no call.
 *
 * What m computes is read behind it.  With every way in decided, each side of m has one copy of m
 * in front of it, and what is behind that side alone reads that copy.  Where the sides meet again (one
 * block, whose ways in lie behind one side each) such a value is a parameter.  With some way in not decided, the
 * side that the copy goes to is where they meet.
 *
 * A way that is one side of a choice between two values is none (way_is_choice): the choice is if-conversion's.
 *
 * A way knows a pointer too that it read or wrote through: it is not null (as null-checks has it).  CPython's
 * allocator ends in `if (ptr != NULL) return ptr;`, behind the way that took ptr off a list and one that did not.
 *
 * What an earlier comparison of a number with a constant says of another one is known too: x >= 0 is not -4.  CPython's
 * dictionary lookup hands a found index to such a test, and the next one asks whether it is negative.  Not where the way is one
 * half of an interval test and another way in stays open (way_is_half).
 *
 * m is not the header of a loop: a way into the loop past the header makes two entries of it.
 */
#include "../vir-internal.h"
#include "accessed-pointers.h"
#include "block-copy.h"
#include "condition-chain.h"
#include "interval.h"
#include "jump-past-tests.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t THREAD_INSNS_MAX = 8, THREAD_PARAMETERS_MAX = 16,
                   THREAD_WAYS_MAX = 32, THREAD_ABOVE_MAX = 64,
                   THREAD_ROUNDS_MAX = 64, THREAD_TOGETHER_MAX = 16;
static_assert(THREAD_INSNS_MAX + THREAD_PARAMETERS_MAX < BLOCK_COPY_MAX);

enum class Known : uint8_t { No, True, False };

/* a brif's condition: value != 0, or == 0 when `inverted` */
struct Condition {
    uint32_t value = 0;
    bool inverted = false;
};

/* where m and its copy have both been, and their values that are read from there on */
struct Meeting {
    uint32_t block = vir::BLOCK_NONE;
    std::array<uint32_t, BLOCK_COPY_MAX> value = {};
    uint32_t count = 0;

    bool add(uint32_t v)
    {
        for (uint32_t i = 0; i < count; i++)
            if (value[i] == v)
                return true;
        if (count == value.size())
            return false;
        value[count++] = v;
        return true;
    }
};

struct Thread {
    uint32_t block = 0;
    Known copied = Known::No; /* the ways that get the copy; No: none does */
    uint32_t side = 0, other = 0; /* the copy's way out, and m's other one */
    Meeting meeting;
    uint32_t ways = 0; /* its predecessors */
    std::array<Known, THREAD_WAYS_MAX> known = {};
    std::array<uint32_t, 3> count = {}; /* by Known */

    uint32_t of(Known k) const
    {
        return count[static_cast<size_t>(k)];
    }
};

Condition condition_of(const vir::Function *f, uint32_t v)
{
    Condition c{.value = v};

    for (;;) {
        const vir::Insn &in = f->insns[c.value];
        int64_t k = 0;

        if (in.op != vir::Op::Icmp ||
            !vir::alias::integer_constant(f, in.b, &k) || k)
            return c;
        const vir::IntCondition code = vir::int_condition(&in);
        if (code == vir::IntCondition::Eq)
            c.inverted = !c.inverted;
        else if (code != vir::IntCondition::Ne)
            return c;
        c.value = in.a;
    }
}

/* what going from block `from` to its successor `to` says of c */
Known side_known(const vir::Function *f, uint32_t from, uint32_t to,
                 const Condition &c)
{
    const uint32_t t = vir::block_terminator(f, from);

    if (!t || f->insns[t].op != vir::Op::Brif || f->insns[t].b == f->insns[t].c)
        return Known::No;
    const Condition tested = condition_of(f, f->insns[t].a);
    if (tested.value != c.value)
        return Known::No;
    const bool taken = f->insns[t].b == to;
    if (taken == (tested.inverted == c.inverted))
        return Known::True;
    return Known::False;
}

/* what m's branch does with the constant that the way from p passes for the parameter it tests */
Known way_passes(const vir::Function *f, uint32_t p, uint32_t m)
{
    const vir::Block &k = f->blocks[m];
    const vir::Insn &from = f->insns[vir::block_terminator(f, p)];
    const uint32_t v = f->insns[vir::block_terminator(f, m)].a;
    const Chain chain = chain_find(f, v, k);
    int64_t constant = 0;
    bool taken = false;

    if (!chain.parameter || from.op != vir::Op::Br ||
        !vir::alias::signed_constant(
            f, f->extra[from.c + chain.parameter - k.first], &constant) ||
        !chain_branches(f, chain, f->insns[v].type, constant, &taken))
        return Known::No;
    if (taken)
        return Known::True;
    return Known::False;
}

/* the way to the end of block p accessed pointer v, which is defined on it */
bool way_accesses(const vir::Function *f, uint32_t p, uint32_t v)
{
    constexpr uint32_t looked_at_most = 128;
    const uint32_t root = pointer_root(f, v);
    uint32_t looked_at = 0;

    if (!root)
        return false;
    for (uint32_t b = p; b != vir::BLOCK_NONE;
         b = f->blocks[b].immediate_dominator) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t q = k.first + k.insn_count; q-- > k.first;) {
            if (q == root || ++looked_at > looked_at_most)
                return false;
            std::array<uint32_t, 2> to = {};
            const uint32_t n = accessed_pointers(f, f->insns[q], &to);
            for (uint32_t i = 0; i < n; i++)
                if (pointer_root(f, to[i]) == root)
                    return true;
        }
    }
    return false;
}

/* an integer compared with a constant; value 0: something else */
struct Comparison {
    uint32_t value = 0;
    vir::IntCondition code = vir::IntCondition::Ne;
    int64_t constant = 0;

    Interval holds_for(uint64_t mask) const
    {
        return interval_of(code, static_cast<uint64_t>(constant) & mask, mask);
    }
    Interval fails_for(uint64_t mask) const
    {
        return interval_of(vir::int_condition_inverted(code),
                           static_cast<uint64_t>(constant) & mask, mask);
    }
};

Comparison comparison_of(const vir::Function *f, const Condition &c)
{
    const vir::Insn &in = f->insns[c.value];
    Comparison compared{.value = c.value};

    if (in.op == vir::Op::Icmp) {
        if (!vir::alias::signed_constant(f, in.b, &compared.constant))
            return {};
        compared.value = in.a;
        compared.code = vir::int_condition(&in);
    }
    const vir::Type type = f->insns[compared.value].type;
    if (type != vir::Type::I32 && type != vir::Type::I64)
        return {};
    if (c.inverted)
        compared.code = vir::int_condition_inverted(compared.code);
    return compared;
}

/* what going from block `from` to its successor `to` says of a comparison of the same number */
Known side_implies(const vir::Function *f, uint32_t from, uint32_t to,
                   const Comparison &asked)
{
    const vir::Insn &out = f->insns[vir::block_terminator(f, from)];

    if (out.op != vir::Op::Brif || out.b == out.c)
        return Known::No;
    const Comparison tested = comparison_of(f, condition_of(f, out.a));
    if (tested.value != asked.value)
        return Known::No;
    const uint64_t mask =
        ~uint64_t{0} >> (64 - 8 * vir::type_size(f->insns[asked.value].type));
    const Interval numbers =
        out.b == to ? tested.holds_for(mask) : tested.fails_for(mask);
    if (interval_is_within(numbers, asked.holds_for(mask), mask))
        return Known::True;
    if (interval_is_within(numbers, asked.fails_for(mask), mask))
        return Known::False;
    return Known::No;
}

/* what the way from p into m knows of c by comparisons of the number that c compares */
Known way_implies(const vir::Function *f, uint32_t p, uint32_t m,
                  const Condition &c)
{
    const vir::Block &k = f->blocks[m];
    Comparison asked = comparison_of(f, c);

    if (asked.value >= k.first && asked.value < k.first + k.parameter_count) {
        const vir::Insn &from = f->insns[vir::block_terminator(f, p)];

        if (from.op != vir::Op::Br)
            return Known::No;
        asked.value = f->extra[from.c + asked.value - k.first];
    }
    if (!asked.value || asked.value < f->constant_count)
        return Known::No;
    Known known = side_implies(f, p, m, asked);
    for (uint32_t b = p, n = 0; known == Known::No && b && n < THREAD_ABOVE_MAX;
         b = f->blocks[b].immediate_dominator, n++)
        if (f->blocks[b].predecessor_count == 1)
            known = side_implies(f, f->extra[f->blocks[b].predecessor_first], b,
                                 asked);
    return known;
}

/* what the way from p into m knows of c, m's condition; `accesses`: also by the pointers it accessed */
Known way_known(const vir::Function *f, uint32_t p, uint32_t m, Condition c,
                bool accesses)
{
    const vir::Block &k = f->blocks[m];

    if (const Known passed = way_passes(f, p, m); passed != Known::No)
        return passed;

    if (c.value >= k.first && c.value < k.first + k.parameter_count) {
        const vir::Insn &from = f->insns[vir::block_terminator(f, p)];

        if (from.op != vir::Op::Br)
            return Known::No;
        const Condition further =
            condition_of(f, f->extra[from.c + c.value - k.first]);
        c.value = further.value;
        c.inverted = c.inverted != further.inverted;
    }
    Known known = side_known(f, p, m, c);

    for (uint32_t b = p, n = 0; known == Known::No && b && n < THREAD_ABOVE_MAX;
         b = f->blocks[b].immediate_dominator, n++)
        if (f->blocks[b].predecessor_count == 1)
            known =
                side_known(f, f->extra[f->blocks[b].predecessor_first], b, c);
    if (known == Known::No && accesses &&
        f->insns[c.value].type == vir::Type::Ptr && way_accesses(f, p, c.value))
        known = c.inverted ? Known::False : Known::True;
    return known;
}

/* p only passes m a value, and the branch in front of p goes to m on its other side too: that is a choice between two
   values, which if-conversion makes a select, a minimum or a maximum of (x < lo ? lo : x), and no way of its own */
bool way_is_choice(const vir::Function *f, uint32_t p, uint32_t m)
{
    const vir::Block &k = f->blocks[p];

    if (k.predecessor_count != 1 || k.insn_count != 1)
        return false;
    const vir::Insn &from =
        f->insns[vir::block_terminator(f, f->extra[k.predecessor_first])];
    if (from.op != vir::Op::Brif)
        return false;
    uint32_t other = from.b;
    if (other == p)
        other = from.c;
    const vir::Insn &out = f->insns[vir::block_terminator(f, other)];
    return other == m || (f->blocks[other].insn_count == 1 &&
                          out.op == vir::Op::Br && out.a == m);
}

/* the way from p into m is one half of an interval test, whose other half goes to m too (`lo <= x && x <= hi`, else m):
   condition-merge makes one comparison of the two when both still go to one place */
bool way_is_half(const vir::Function *f, uint32_t p, uint32_t m)
{
    const vir::Block &k = f->blocks[m];
    const vir::Insn &from = f->insns[vir::block_terminator(f, p)];

    if (from.op != vir::Op::Brif)
        return false;
    const uint32_t value = comparison_of(f, condition_of(f, from.a)).value;
    for (uint32_t i = 0; value && i < k.predecessor_count; i++) {
        const uint32_t q = f->extra[k.predecessor_first + i];
        const vir::Insn &out = f->insns[vir::block_terminator(f, q)];

        if (q == p || out.op != vir::Op::Brif ||
            comparison_of(f, condition_of(f, out.a)).value != value)
            continue;
        /* (the later one of the two only tests) */
        if (((out.b == p || out.c == p) && f->blocks[p].insn_count <= 2) ||
            ((from.b == q || from.c == q) && f->blocks[q].insn_count <= 2))
            return true;
    }
    return false;
}

/* the ways in that take the copy can: copy_make gives a br or a brif its new target, and nothing
   else (a switch, an invoke and an asm goto keep their targets in a list) */
bool ways_can_move(const vir::Function *f, const Thread &way)
{
    const vir::Block &m = f->blocks[way.block];

    for (uint32_t i = 0; i < way.ways; i++) {
        const uint32_t p = f->extra[m.predecessor_first + i];
        const vir::Op op = f->insns[vir::block_terminator(f, p)].op;

        if (way.known[i] == way.copied && op != vir::Op::Br &&
            op != vir::Op::Brif)
            return false;
    }
    return true;
}

/* m may be made twice, and is no loop's header */
bool block_is_copyable(const vir::Function *f, uint32_t m)
{
    const vir::Block &k = f->blocks[m];

    if (k.parameter_count > THREAD_PARAMETERS_MAX ||
        k.insn_count - k.parameter_count > THREAD_INSNS_MAX + 1)
        return false;
    for (uint32_t v = k.first + k.parameter_count; v < k.first + k.insn_count;
         v++) {
        const vir::Op op = f->insns[v].op;

        if ((vir::opcode_info(op).effects & vir::VirEffectC) ||
            op == vir::Op::Alloca || op == vir::Op::Barrier ||
            op == vir::Op::VaStart || op == vir::Op::VaArg)
            return false;
    }
    return true;
}

/* block b lies behind m's way out to `side` alone */
bool is_behind(const vir::Function *f, uint32_t side, uint32_t b)
{
    return f->blocks[side].predecessor_count == 1 &&
           vir::block_dominates(f, side, b);
}

/* where the ways out of m meet above b, which lies behind m but behind no side alone: right below m
   among the dominators.  Each way in is a jump from behind one side, or m's own */
bool meeting_find(const vir::Function *f, uint32_t b, Thread *way)
{
    while (f->blocks[b].immediate_dominator != way->block)
        b = f->blocks[b].immediate_dominator;
    if (way->meeting.block != vir::BLOCK_NONE)
        return way->meeting.block == b;
    const vir::Block &k = f->blocks[b];

    if (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr))
        return false;
    for (uint32_t i = 0; i < k.predecessor_count; i++) {
        const uint32_t p = f->extra[k.predecessor_first + i];

        const vir::Insn &out = f->insns[vir::block_terminator(f, p)];

        if ((out.op != vir::Op::Br &&
             (out.op != vir::Op::Brif || out.b == out.c)) ||
            (p != way->block && !is_behind(f, way->side, p) &&
             !is_behind(f, way->other, p)))
            return false;
    }
    way->meeting.block = b;
    return true;
}

/* m's values that are read behind it have a copy of m in front of them, or a place to meet */
bool readers_find(vir::Function *f, Thread *way)
{
    const vir::Block &m = f->blocks[way->block];
    const bool decided = !way->of(Known::No);

    if (m.insn_count == 1)
        return true;
    if (!decided && f->blocks[way->side].predecessor_count == 1 &&
        !(f->blocks[way->side].flags &
          (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        way->meeting.block = way->side;
    for (uint32_t b = 0; b < f->block_count; b++) {
        if (b == way->block || !vir::block_dominates(f, way->block, b) ||
            is_behind(f, way->other, b) ||
            (decided && is_behind(f, way->side, b)))
            continue;
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {

            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            for (const uint32_t *o = nullptr;
                 (o = vir::operand_iterator_next(&it));) {
                if (*o < m.first || *o >= m.first + m.insn_count)
                    continue;
                if (!decided && !is_behind(f, way->side, b))
                    return false;
                if ((decided && !meeting_find(f, b, way)) ||
                    way->meeting.block == vir::BLOCK_NONE ||
                    !way->meeting.add(*o))
                    return false;
            }
        }
    }
    return true;
}

bool thread_find(vir::Function *f, uint32_t m, bool accesses, Thread *way)
{
    const vir::Block &k = f->blocks[m];
    const uint32_t t = vir::block_terminator(f, m);

    if (!t || f->insns[t].op != vir::Op::Brif ||
        f->insns[t].b == f->insns[t].c || !k.predecessor_count ||
        k.predecessor_count > THREAD_WAYS_MAX ||
        (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return false;
    const Condition c = condition_of(f, f->insns[t].a);

    std::array<bool, THREAD_WAYS_MAX> implied = {};

    *way = Thread{.block = m, .ways = k.predecessor_count};
    for (uint32_t i = 0; i < way->ways; i++) {
        const uint32_t p = f->extra[k.predecessor_first + i];

        if (vir::block_dominates(f, m, p))
            return false;
        way->known[i] = way_known(f, p, m, c, accesses);
        if (way->known[i] == Known::No) {
            way->known[i] = way_implies(f, p, m, c);
            implied[i] = way->known[i] != Known::No;
        }
        way->count[static_cast<size_t>(way->known[i])]++;
    }
    for (uint32_t i = 0; i < way->ways && way->of(Known::No); i++) {
        const uint32_t p = f->extra[k.predecessor_first + i];

        if (way->known[i] == Known::No ||
            (!way_is_choice(f, p, m) && !(implied[i] && way_is_half(f, p, m))))
            continue;
        way->count[static_cast<size_t>(way->known[i])]--;
        way->count[static_cast<size_t>(Known::No)]++;
        way->known[i] = Known::No;
    }
    if (way->of(Known::No) == way->ways)
        return false;
    if (way->of(Known::True) == way->ways || way->of(Known::False) == way->ways)
        return true;
    way->copied = Known::True;
    way->side = f->insns[t].b;
    way->other = f->insns[t].c;
    if (!way->of(Known::True)) {
        way->copied = Known::False;
        std::swap(way->side, way->other);
    }
    return ways_can_move(f, *way) && block_is_copyable(f, m) &&
           readers_find(f, way);
}

/* the copy of m, and the ways in that take it */
void copy_make(BlockCopy *copy, const Thread &way)
{
    vir::Function *f = copy->ed->f;
    const uint32_t block = f->block_count;
    const vir::Block &m = copy->old;
    const uint32_t last = m.first + m.insn_count - 1;

    copy->ed->block_add(m.flags);
    for (uint32_t v = m.first; v < last; v++) {
        copy->debug_values_make(v);
        copy->value[v - m.first] = copy->ed->insert(copy->renamed(v), v);
    }
    copy->debug_values_make(last);
    copy->ed->insert(
        vir::Insn{.op = vir::Op::Br, .type = vir::Type::Void, .a = way.side},
        last);
    for (uint32_t i = 0; i < way.ways; i++) {
        vir::Insn &from = f->insns[vir::block_terminator(
            f, f->extra[m.predecessor_first + i])];

        if (way.known[i] != way.copied)
            continue;
        if (from.op == vir::Op::Br)
            from.a = block;
        else if (from.b == way.block)
            from.b = block;
        else
            from.c = block;
    }
}

/* the readers of m's values behind it, in place: behind the copy alone its values, from the
   meeting on `parameter`s.  A variable whose value is none of them has none */
void readers_rename(const BlockCopy &copy, const BlockCopy &parameter,
                    const Thread &way, uint32_t b, const vir::Block &k)
{
    vir::Function *f = copy.ed->f;
    const BlockCopy *to = nullptr;
    const bool met = way.meeting.block != vir::BLOCK_NONE &&
                     vir::block_dominates(f, way.meeting.block, b);

    if (met)
        to = &parameter;
    else if (!way.of(Known::No) && is_behind(f, way.side, b))
        to = &copy;
    else if (is_behind(f, way.other, b))
        return;
    for (uint32_t v = k.first; to && v < k.first + k.insn_count; v++) {

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            *o = to->of(*o);
    }
    for (uint32_t i = copy.ed->debug_value_from(k.first);
         i < copy.ed->old_debug_value_count &&
         f->debug_values[i].before < k.first + k.insn_count;
         i++) {
        vir::DebugValue &d = f->debug_values[i];

        if (!copy.holds(d.value))
            continue;
        if (to)
            d.value = to->of(d.value);
        else
            d.value = 0;
        if (!d.value)
            d.constant = vir::Insn{};
    }
}

/* the jump t to the meeting passes these too, as m has them */
void meeting_arguments_add(vir::Function *f, const Meeting &meeting,
                           uint32_t parameters, uint32_t t,
                           const BlockCopy *from)
{
    std::array<uint32_t, size_t{2} * BLOCK_COPY_MAX> argument = {};

    for (uint32_t i = 0; i < parameters; i++)
        argument[i] = f->extra[f->insns[t].c + i];
    for (uint32_t i = 0; i < meeting.count; i++) {
        argument[parameters + i] = meeting.value[i];
        if (from)
            argument[parameters + i] = from->of(meeting.value[i]);
    }
    f->insns[t].c =
        vir::extra_add(f, argument.data(), parameters + meeting.count);
}

/* the branch t goes to the meeting through a block of its own, which passes the values as `from` has
   them (m itself: none) */
bool meeting_edge_make(vir::Editor &ed, const Meeting &meeting, uint32_t t,
                       const BlockCopy *from)
{
    vir::Function *f = ed.f;
    const uint32_t edge = f->block_count;

    if (ed.block_add(0) != edge)
        return false;
    const uint32_t jump = ed.insert(vir::Insn{.op = vir::Op::Br,
                                              .type = vir::Type::Void,
                                              .a = meeting.block},
                                    t);
    if (f->insns[t].b == meeting.block)
        f->insns[t].b = edge;
    else
        f->insns[t].c = edge;
    meeting_arguments_add(f, meeting, 0, jump, from);
    return true;
}

/* some ways get a copy of m; `blocks`: how many the function had before the round */
bool copy_thread(vir::Editor &ed, const Thread &way, uint32_t blocks)
{
    vir::Function *f = ed.f;
    const uint32_t m = way.block, t = vir::block_terminator(f, m);
    const Meeting &meeting = way.meeting;
    BlockCopy copy{.ed = &ed, .old = f->blocks[m]};
    BlockCopy parameter{.ed = &ed, .old = f->blocks[m]};
    vir::Block met = {};

    copy_make(&copy, way);
    const uint32_t copy_jump = f->insn_count - 1;
    if (!way.of(Known::No))
        f->insns[t] = vir::Insn{
            .op = vir::Op::Br, .type = vir::Type::Void, .a = way.other};
    if (meeting.count) {
        met = f->blocks[meeting.block];
        ed.block_restart(meeting.block);
        for (uint32_t v = met.first; v < met.first + met.parameter_count; v++)
            ed.copy(v);
        for (uint32_t i = 0; i < meeting.count; i++) {
            const uint32_t v = meeting.value[i];

            parameter.value[v - parameter.old.first] = ed.insert(
                vir::Insn{.op = vir::Op::Bparam, .type = f->insns[v].type}, v);
        }
        /* The jumps there, before anything is renamed: how long a jump's list is, its target's
           parameters say, and the rename below would go on into the list behind it.  It also
           gives a jump behind the copy the copy's values. */
        for (uint32_t i = 0; i < met.predecessor_count; i++) {
            const uint32_t from =
                vir::block_terminator(f, f->extra[met.predecessor_first + i]);
            /* (m itself may go only the other way now) */
            if (f->insns[from].op == vir::Op::Br &&
                f->insns[from].a == meeting.block)
                meeting_arguments_add(f, meeting, met.parameter_count, from,
                                      nullptr);
        }
        if (way.side == meeting.block)
            meeting_arguments_add(f, meeting, met.parameter_count, copy_jump,
                                  &copy);
    }
    for (uint32_t b = 0; b < blocks; b++) {
        if (b == m || !vir::block_dominates(f, m, b))
            continue;
        if (meeting.count && b == meeting.block)
            readers_rename(copy, parameter, way, b, met);
        else
            readers_rename(copy, parameter, way, b, f->blocks[b]);
    }
    if (!meeting.count)
        return true;
    for (uint32_t v = met.first + met.parameter_count;
         v < met.first + met.insn_count; v++)
        ed.copy(v);
    /* the branches there, m's and those behind either side */
    bool passed = true;
    for (uint32_t i = 0; i < met.predecessor_count && passed; i++) {
        const uint32_t p = f->extra[met.predecessor_first + i];
        const uint32_t from = vir::block_terminator(f, p);
        const BlockCopy *values = nullptr;

        if (f->insns[from].op != vir::Op::Brif)
            continue;
        if (p != m && is_behind(f, way.side, p))
            values = &copy;
        passed = meeting_edge_make(ed, meeting, from, values);
    }
    return passed;
}

/* the branch that every way in decides */
void branch_decide(vir::Function *f, const Thread &way)
{
    vir::Insn &branch = f->insns[vir::block_terminator(f, way.block)];
    uint32_t to = branch.c;

    if (way.of(Known::True))
        to = branch.b;
    branch = vir::Insn{.op = vir::Op::Br, .type = vir::Type::Void, .a = to};
    vir::analyses_invalidate(f);
}

/* no way into either block, nor the block itself, lies behind the other: what one's copy changes
   the other's does not read */
bool are_apart(const vir::Function *f, const Thread &a, const Thread &b)
{
    if (vir::block_dominates(f, a.block, b.block) ||
        vir::block_dominates(f, b.block, a.block))
        return false;
    for (uint32_t i = 0; i < a.ways; i++)
        if (vir::block_dominates(
                f, b.block, f->extra[f->blocks[a.block].predecessor_first + i]))
            return false;
    for (uint32_t i = 0; i < b.ways; i++)
        if (vir::block_dominates(
                f, a.block, f->extra[f->blocks[b.block].predecessor_first + i]))
            return false;
    return true;
}

/* what one round does: each round numbers the whole function again */
struct Round {
    std::array<Thread, THREAD_TOGETHER_MAX> copied;
    uint32_t copies = 0;
    uint32_t decided = 0;

    void add(const vir::Function *f, const Thread &way)
    {
        for (uint32_t i = 0; i < copies; i++)
            if (!are_apart(f, copied[i], way))
                return;
        copied[copies++] = way;
    }
};

/* every branch that all ways in decide, else blocks made twice that are apart from each other.
   (With a branch gone fewer ways are left, so what the dominators said of the others is still
   so.)  False: a limit was reached */
bool round_run(vir::Function *f, vir::PassContext *ctx, Round *round)
{
    for (uint32_t b = 1;
         b < f->block_count && round->copies < THREAD_TOGETHER_MAX; b++) {
        Thread way;

        if (!thread_find(f, b, !ctx->null_is_memory, &way))
            continue;
        if (way.copied == Known::No) {
            branch_decide(f, way);
            round->decided++;
        } else if (!round->decided) {
            round->add(f, way);
        }
    }
    if (round->decided)
        round->copies = 0;
    if (!round->decided && !round->copies)
        return true;
    vir::Editor ed(f);
    const uint32_t blocks = f->block_count;

    for (uint32_t i = 0; i < round->copies; i++)
        if (!copy_thread(ed, round->copied[i], blocks))
            return false;
    ctx->changes += round->decided + ed.changes;
    return ed.finish();
}

} // namespace

bool thread_branches_run(vir::Function *f, vir::PassContext *ctx)
{
    bool passes_alone = false;

    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    bool changed = jumps_past_tests(f, ctx);
    for (uint32_t round = 0; round < THREAD_ROUNDS_MAX; round++) {
        Round work;

        if (!vir::cfg_build(f) || !vir::dominators_build(f))
            return changed;
        if (!round_run(f, ctx, &work))
            return true;
        if (work.decided || work.copies) {
            changed = passes_alone = true;
            continue;
        }
        /* (what one way passes alone, a constant maybe, may decide another) */
        if (!passes_alone || !vir::parameters_trivial_remove(f, ctx))
            break;
        passes_alone = false;
    }
    if (changed) {
        vir::join_blocks_run(f, ctx);
        vir::dead_values_remove(f);
    }
    return changed;
}

} // namespace vir
