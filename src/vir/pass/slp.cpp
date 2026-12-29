/*
 * slp (from -O2; x86-64): what straight code computes several times alike is computed once, in the
 * lanes of vectors.
 *
 *     v2 = load.8 p                       v2:f64x2 = load.8 p
 *     v3 = fmul v2, v0                    v3 = fmul v2, (v0, v0)
 *     store.8 q, v3                =>     store.8 q, v3
 *     v4 = load.8 p+8
 *     v5 = fmul v4, v0
 *     store.8 q+8, v5
 *
 * Two doubles or longs, four floats or ints, or two floats: the lower half of a vector, an x and a
 * y, which is loaded and stored as 8 bytes and whose upper lanes nothing reads (so no division,
 * which would be slow in them).  It starts from
 *   - stores side by side in memory,
 *   - two floats joined to one number of 8 bytes, a class of two that is copied or returned,
 *   - two compares of floats of which both have to hold, or one (`a.x < b.x && a.y < b.y`: whether
 *     two rectangles overlap), also when the second is behind a branch on the first: one compare
 *     and one branch, where the processor guessed each,
 *   - two numbers that a loop carries round, the bounds of points or a sum of each coordinate
 *     (below), and
 *   - the terms of a sum of doubles (`s + f(x) + f(y)`: the sum itself keeps its order), and
 *   - the terms of a sum of integers, which has none (`v[0] + v[1] + ... + v[7]`, a round of an
 *     unrolled loop): the vectors are added, their lanes and what is left at the end,
 * and goes from their values back to the operands.  Each set of values, one a lane, is a group:
 *   - one operation, or additions in some lanes and subtractions in the others (a - b is a + -b,
 *     and the signs are one xor),
 *   - loads side by side,
 *   - lanes of other groups in another order, one shuffle,
 *   - lanes of a vector that was there before, or the halves of 8 bytes,
 *   - selects between two such, by compares that are alike, or
 *   - gathered: put together of scalars or constants.
 * A value is in one group at most, and a group serves every reader, so all that starts in a block
 * makes one graph: the butterfly of a Fourier transform stores eight numbers made of the same
 * eight.  A value that something else still reads is taken out of its lane.
 *
 * What hangs together is made when it is fewer instructions than the scalars are (costs below;
 * a division counts for several).  If it is not, the starts that gain least alone are given up
 * and the rest looked at again.
 *
 * Then the block is written again with each group as one instruction.  A group is made where its
 * last member was, or earlier when something reads it before, behind everything that it depends on:
 * its operands and the accesses of the same memory.  When two groups wait for each other there is
 * no such order, and a start is given up likewise.
 *
 * Within a block, between calls and other effects.  A load of what the block stored in smaller
 * pieces is no group: the processor cannot forward those to it.
 *
 * What a loop carries comes first, for one loop at a time:
 *
 *   b1(v1:f32 l, v2:f32 t):                   b1(v1:f32x4 lt):
 *     ...                                       ...
 *     v3 = load.4 p                             v3:f64 = load.8 p
 *     v4 = fmin v1, v3                =>        v4:f32x4 = fmin v1, v3 (two lanes)
 *     v5 = load.4 p+4                           br b1(v4)
 *     v6 = fmin v2, v5                        b2:
 *     br b1(v4, v6)                             l = vextract v4, 0; t = vextract v4, 1
 *
 * The graph starts from what the latch passes for two parameters of the header, and those are lanes
 * in it.  Every use of the two in the loop has to be in the graph, so that nothing is taken out of
 * a vector in it; behind the loop the lanes are taken out once, in the one block that it leaves to.
 *
 * As LLVM's SLP vectorizer, whose graph this is.
 */
#include <algorithm>
#include <array>

#include "common/scoped-cleanup.h"
#include "vir/alias.h"
#include "vir/byte-shuffle.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"
#include "accessed-bytes.h"
#include "halves.h"
#include "natural-loop.h"

namespace vir
{

namespace
{

constexpr uint32_t LANES_MAX = 4, GROUPS_MAX = 512, STARTS_MAX = 64,
                   REGION_MAX = 4096, ACCESSES_MAX = 512, ROOTS_MAX = 128,
                   DEPTH_MAX = 24, SCORE_DEPTH = 2, PARAMETERS_MAX = 32,
                   LOOPS_MAX = 16;
constexpr uint32_t NONE = ~uint32_t{0}, NOT_ALIKE = NONE - 1;
/* what a graph has to save: the move out of the upper lane of a sum's term is on the way to the
   result, where the scalar was there at once */
constexpr uint32_t TERMS_MAX = 128;
constexpr int GAIN_LEAST = 1, GAIN_LEAST_SUM = 3, GAIN_LEAST_REDUCED = 4,
              NOT_MADE = INT32_MIN;

using Lanes = std::array<uint32_t, LANES_MAX>;
using Terms = std::array<uint32_t, TERMS_MAX>;

enum class GroupKind : uint8_t {
    Operation,
    Load,
    Store,
    Join, /* the instructions that join two floats to 8 bytes; the last is that value */
    Test,    /* the compare of a chain, or two and what joins them */
    Sum,     /* of the lanes of one vector and of what is in none */
    Partial, /* the addition of two vectors for a sum; no lane is a value */
    Gather
};

struct Group {
    GroupKind kind = GroupKind::Gather;
    uint8_t negated = 0; /* the lanes that subtract among additions */
    vir::Op op = vir::Op::Nop;
    vir::Type type = vir::Type::Void; /* of the vector */
    uint32_t count = 0;               /* lanes */
    Lanes lanes = {};
    std::array<uint32_t, 3> operands = {NONE, NONE, NONE}; /* groups */
    uint32_t part = 0; /* the first group of what hangs together */
    uint32_t value = 0;
    uint8_t state = 0;
};

/* the values that a graph starts from: stores, a join, compares, or terms of a sum */
struct Start {
    Lanes lanes = {};
    uint32_t count = 0;
    int alone = 0; /* what it gains without the others, once tried */
    bool tried = false;
    bool loses = false;
    uint32_t part = 0;
};

/* two parameters of a loop's header that are one vector when start number i is made */
struct Carried {
    Lanes lanes = {};
    uint32_t parameter = 0; /* the vector */
    std::array<uint32_t, 2> read =
        {}; /* how many of their uses read the vector */
    bool assumed = false;
};

/* the branch at the end of the block goes on to a second compare */
struct Chain {
    uint32_t first = 0, second = 0; /* the compares */
    uint32_t to = 0, other = 0;     /* where both hold, or neither does; else */
    uint32_t jump =
        0; /* the chain is a value: the `br` that passes the second */
    bool any = false; /* a || b */
};

struct Access {
    uint32_t insn = 0;
    Bytes bytes;
};

vir::Type vector_type(vir::Type lane)
{
    switch (lane) {
    case vir::Type::F64:
        return vir::Type::F64x2;
    case vir::Type::F32:
        return vir::Type::F32x4;
    case vir::Type::I32:
        return vir::Type::I32x4;
    case vir::Type::I64:
        return vir::Type::I64x2;
    default:
        return vir::Type::Void;
    }
}

bool is_float(vir::Type lane)
{
    return lane == vir::Type::F64 || lane == vir::Type::F32;
}

bool is_shift(vir::Op op)
{
    return op == vir::Op::Shl || op == vir::Op::Lshr || op == vir::Op::Ashr;
}

bool is_unary(vir::Op op)
{
    return op == vir::Op::Fneg || op == vir::Op::Fabs || op == vir::Op::Fsqrt;
}

/* a and b may change places (an fma's: its factors) */
bool commutes(vir::Op op)
{
    return op == vir::Op::Fadd || op == vir::Op::Fmul || op == vir::Op::Fma ||
           op == vir::Op::Add || op == vir::Op::Mul || op == vir::Op::And ||
           op == vir::Op::Or || op == vir::Op::Xor;
}

/* the lower two lanes of four */
bool is_half(vir::Type lane, uint32_t count)
{
    return count * vir::type_size(lane) == 8;
}

/* whether op is done lane by lane on vectors of `lane` */
bool has_lanes(vir::Op op, vir::Type lane)
{
    switch (op) {
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fma:
    case vir::Op::Fdiv:
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt:
    case vir::Op::Fmin:
    case vir::Op::Fmax:
    case vir::Op::Select:
        return is_float(lane);
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
        return lane == vir::Type::I32 || lane == vir::Type::I64;
    case vir::Op::Mul:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        return lane == vir::Type::I32;
    default:
        return false;
    }
}

bool are_opposite(vir::Op x, vir::Op y)
{
    return (x == vir::Op::Fadd && y == vir::Op::Fsub) ||
           (x == vir::Op::Fsub && y == vir::Op::Fadd);
}

struct LaneBuilder;

struct Slp {
    vir::Function *f = nullptr;
    const uint8_t *escaped = nullptr;
    const uint32_t *uses = nullptr;
    /* the instructions looked at, and the first value of the loop they are in */
    uint32_t first = 0, end = 0, loop_first = 0;

    Group *groups = nullptr;
    uint32_t group_count = 0;
    /* per instruction of the region */
    uint32_t *group_of = nullptr;  /* its group, NONE */
    uint32_t *in_lanes = nullptr;  /* its uses that read its group instead */
    uint32_t *access_of = nullptr; /* its number in accesses, NONE */
    uint8_t *state = nullptr;

    std::array<Access, ACCESSES_MAX> accesses = {};
    uint32_t access_count = 0;
    std::array<Address, ROOTS_MAX> roots = {};
    uint32_t root_count = 0;
    std::array<Start, STARTS_MAX> starts = {};
    uint32_t start_count = 0;
    bool aligned_accesses = false;

    uint32_t block = 0;
    Chain chain = {};

    /* the loop whose parameters are paired: start i and pair i are of each other */
    std::array<Carried, PARAMETERS_MAX / 2> carried = {};
    uint32_t carried_count = 0;
    uint32_t header = 0, preheader = 0, latch = 0, exit = VIR_BLOCK_NONE;
    uint32_t parameter_first = 0, parameter_count = 0; /* the header's */
    /* more pairs are to come, which may be what still reads a value */
    bool pairs_grow = false;
    /* per parameter: its uses in the loop (and those that nothing can serve behind it) */
    std::array<uint32_t, PARAMETERS_MAX> inside = {};

    bool in_region(uint32_t v) const
    {
        return v >= first && v < end;
    }
    bool is_constant(uint32_t v) const
    {
        const vir::Op op = f->insns[v].op;
        return op == vir::Op::Iconst || op == vir::Op::Fconst;
    }
    uint32_t group(uint32_t v) const
    {
        if (!in_region(v))
            return NONE;
        return group_of[v - first];
    }

    bool access_add(uint32_t v);
    bool accesses_find();
    bool conflict(uint32_t x, uint32_t y) const;
    int64_t apart(uint32_t x, uint32_t y) const;
    bool are_beside(const Lanes &lanes, uint32_t count) const;
    bool was_stored(const Lanes &lanes, uint32_t count) const;

    uint32_t vector_of(const Lanes &lanes, uint32_t count) const;
    uint32_t number_of(const Lanes &lanes, uint32_t count) const;
    uint32_t carried_of(const Lanes &lanes, uint32_t count) const;
    uint32_t score(uint32_t x, uint32_t y, uint32_t depth) const;
    bool operation_match(const Lanes &lanes, uint32_t count,
                         uint8_t *negated) const;
    bool are_independent(const Lanes &lanes, uint32_t count);
    void operands_order(const Lanes &lanes, uint32_t count, Lanes *a,
                        Lanes *b) const;
    uint32_t group_add(const Group &made);
    uint32_t build(const Lanes &lanes, uint32_t count, uint32_t depth);
    uint32_t compares_build(const Lanes &selects, uint32_t count,
                            uint32_t depth);
    bool start_build(const Start &start);

    bool shuffle_find(const Group &g, std::array<uint32_t, 2> *from,
                      ByteShuffle *bytes) const;
    int operation_cost(vir::Op op, vir::Type lane, bool is_vector) const;
    int gather_cost(const Group &g) const;
    bool is_overwritten(uint32_t v) const;
    int folded_loads(const Group &g) const;
    int gain(const Group &g) const;
    uint32_t part_of(uint32_t g) const;
    void parts_join(uint32_t x, uint32_t y);
    void parts_find();
    bool still_read(uint32_t v) const;

    void clear();
    void starts_find();
    void start_add(const Lanes &lanes, uint32_t count);
    bool stores_start(const Lanes &stores, uint32_t count);
    void halves_start(const Lanes &stores, uint32_t count);
    void join_start(uint32_t v);
    bool are_testable(uint32_t x, uint32_t y) const;
    bool is_any(uint32_t joined) const;
    void test_start(uint32_t v);
    void chain_start();
    bool test_build(const Start &start);
    uint32_t test_make(const LaneBuilder &make, const Group &g) const;
    bool chain_is_made() const
    {
        return chain.second && group(chain.first) != NONE &&
               groups[group(chain.first)].kind == GroupKind::Test;
    }
    void chain_end(vir::Editor *ed) const;

    bool is_partial(uint32_t v, vir::Type type) const;
    uint32_t terms_find(uint32_t root, Terms *terms, uint32_t mark) const;
    uint32_t load_of(uint32_t v) const;
    void sums_start();
    bool sum_build(uint32_t root);
    bool is_in_sum(uint32_t v, const Group &sum) const;
    int sum_gain(const Group &g) const;
    uint32_t sum_make(vir::Editor *ed, const Group &g) const;
    bool starts_build(uint32_t start, uint32_t count);
    bool starts_judge();
    void starts_try_alone();
    void starts_drop();
    bool choose();

    bool value_place(vir::Editor *ed, uint32_t v);
    bool scalar_place(vir::Editor *ed, uint32_t v);
    bool group_place(vir::Editor *ed, uint32_t number);
    bool accesses_place(vir::Editor *ed, uint32_t v);
    bool place(vir::Editor *ed);
    void group_make(vir::Editor *ed, Group *g);
    uint32_t gathered(vir::Editor *ed, const Group &g) const;

    bool loop_find(LoopFinder &finder, uint32_t h);
    void uses_count(const LoopFinder &finder);
    int carried_gain();
    bool carried_find();
    void branch_make(vir::Editor *ed, const vir::Insn &branch, bool is_latch,
                     uint32_t at);
    bool carried_make(vir::PassContext *ctx);
};

/* ---- memory ---- */

bool Slp::access_add(uint32_t v)
{
    if (access_count == ACCESSES_MAX)
        return false;
    const vir::Insn &in = f->insns[v];
    Bytes bytes = accessed_bytes(f, in, escaped);
    if (!bytes.is_private && bytes.root < f->insn_count) {
        const Address address = address_split(f, in.a);
        uint32_t r = 0;
        while (r < root_count && (roots[r].base != address.base ||
                                  roots[r].index != address.index ||
                                  roots[r].extension != address.extension ||
                                  roots[r].scale != address.scale))
            r++;
        if (r == ROOTS_MAX)
            return false;
        if (r == root_count)
            roots[root_count++] = address;
        /* (behind the values and the slots that accessed_bytes names) */
        bytes.root = f->insn_count + f->slot_count + r;
        bytes.offset = static_cast<int64_t>(address.offset);
    }
    access_of[v - first] = access_count;
    accesses[access_count++] = {.insn = v, .bytes = bytes};
    return true;
}

bool Slp::accesses_find()
{
    access_count = root_count = 0;
    for (uint32_t v = first; v < end; v++) {
        access_of[v - first] = NONE;
        const vir::Op op = f->insns[v].op;
        if ((op == vir::Op::Load || op == vir::Op::Store) && !access_add(v))
            return false;
    }
    return true;
}

/* accesses number x and y, one of them a store, may be of the same bytes */
bool Slp::conflict(uint32_t x, uint32_t y) const
{
    const Access &p = accesses[x], &q = accesses[y];
    return (f->insns[p.insn].op == vir::Op::Store ||
            f->insns[q.insn].op == vir::Op::Store) &&
           may_overlap(p.bytes, q.bytes);
}

/* how many bytes y is behind x in memory, 0 when that is not known */
int64_t Slp::apart(uint32_t x, uint32_t y) const
{
    const Bytes &p = accesses[access_of[x - first]].bytes,
                &q = accesses[access_of[y - first]].bytes;
    if (p.root != q.root || p.is_private != q.is_private)
        return 0;
    return static_cast<int64_t>(static_cast<uint64_t>(q.offset) -
                                static_cast<uint64_t>(p.offset));
}

/* loads, or stores, of whole lanes, one behind the other */
bool Slp::are_beside(const Lanes &lanes, uint32_t count) const
{
    for (uint32_t i = 0; i < count; i++) {
        const vir::Insn &in = f->insns[lanes[i]];
        vir::Type lane = in.type;
        if (in.op == vir::Op::Store)
            lane = f->insns[in.b].type;
        if (!in_region(lanes[i]) || access_of[lanes[i] - first] == NONE ||
            in.op != f->insns[lanes[0]].op ||
            (1u << VIR_INSN_FLAG_WIDTH_LOG2(in.flags)) != vir::type_size(lane))
            return false;
        if (i && apart(lanes[i - 1], lanes[i]) != vir::type_size(lane))
            return false;
    }
    return true;
}

/* a store in front of the loads wrote some of their bytes */
bool Slp::was_stored(const Lanes &lanes, uint32_t count) const
{
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t load = access_of[lanes[i] - first];
        for (uint32_t j = 0; j < load; j++)
            if (accesses[j].bytes.root == accesses[load].bytes.root &&
                conflict(j, load))
                return true;
    }
    return false;
}

/* ---- the graph ---- */

/* the vector of which the values are the lanes from a multiple of `count` on, NONE */
uint32_t Slp::vector_of(const Lanes &lanes, uint32_t count) const
{
    const vir::Insn &low = f->insns[lanes[0]];
    if (low.op != vir::Op::Vextract || low.b % count ||
        vir::type_size(f->insns[low.a].type) != 16)
        return NONE;
    for (uint32_t i = 1; i < count; i++) {
        const vir::Insn &in = f->insns[lanes[i]];
        if (in.op != vir::Op::Vextract || in.type != low.type ||
            in.a != low.a || in.b != low.b + i)
            return NONE;
    }
    return low.a;
}

/* the i64 of which the two floats are the halves, NONE */
uint32_t Slp::number_of(const Lanes &lanes, uint32_t count) const
{
    std::array<uint32_t, 2> parts = {};
    if (count != 2)
        return NONE;
    for (uint32_t i = 0; i < 2; i++) {
        const vir::Insn &cast = f->insns[lanes[i]];
        if (cast.op != vir::Op::Bitcast || cast.type != vir::Type::F32)
            return NONE;
        const vir::Insn &part = f->insns[cast.a];
        if (part.op != vir::Op::Trunc || part.type != vir::Type::I32 ||
            f->insns[part.a].type != vir::Type::I64)
            return NONE;
        parts[i] = part.a;
    }
    const vir::Insn &shift = f->insns[parts[1]];
    uint64_t k = 0;
    if (shift.op != vir::Op::Lshr || shift.a != parts[0] ||
        !address_integer(f, shift.b, &k) || k != 32)
        return NONE;
    return parts[0];
}

/* the number of the loop's pair that the values are, NONE */
uint32_t Slp::carried_of(const Lanes &lanes, uint32_t count) const
{
    for (uint32_t i = 0; i < carried_count && count == 2; i++)
        if (carried[i].assumed && carried[i].lanes == lanes)
            return i;
    return NONE;
}

/* how well x and y go side by side in two lanes */
uint32_t Slp::score(uint32_t x, uint32_t y, uint32_t depth) const
{
    const vir::Insn &p = f->insns[x], &q = f->insns[y];

    if (x == y || (is_constant(x) && is_constant(y)))
        return 2;
    if (carried_of({x, y}, 2) != NONE)
        return 4;
    if (p.op == vir::Op::Vextract && q.op == vir::Op::Vextract)
        return 4 * (p.a == q.a && p.type == q.type && q.b == p.b + 1);
    if (!in_region(x) || !in_region(y) || p.type != q.type)
        return 0;
    if (p.op == vir::Op::Load && q.op == vir::Op::Load) {
        const int64_t distance = apart(x, y);
        if (distance == vir::type_size(p.type))
            return 4;
        return 3 * (distance == -int64_t{vir::type_size(p.type)});
    }
    const bool alike = p.op == q.op;
    if ((!alike && !are_opposite(p.op, q.op)) || !has_lanes(p.op, p.type))
        return 0;
    uint32_t sum = 1 + alike;
    if (!depth)
        return sum;
    if (is_unary(p.op) || is_shift(p.op))
        return sum + score(p.a, q.a, depth - 1);
    uint32_t operands = score(p.a, q.a, depth - 1) + score(p.b, q.b, depth - 1);
    if (commutes(p.op) || commutes(q.op))
        operands = std::max(operands, score(p.a, q.b, depth - 1) +
                                          score(p.b, q.a, depth - 1));
    if (p.op == vir::Op::Fma)
        operands += score(p.c, q.c, depth - 1);
    return sum + operands;
}

/* the values are one operation, or additions and subtractions, done in this region */
bool Slp::operation_match(const Lanes &lanes, uint32_t count,
                          uint8_t *negated) const
{
    const vir::Insn &low = f->insns[lanes[0]];
    uint8_t subtracts = 0;
    bool mixed = false;

    if (!has_lanes(low.op, low.type) ||
        (is_half(low.type, count) &&
         (low.op == vir::Op::Fdiv || low.op == vir::Op::Fsqrt)))
        return false;
    for (uint32_t i = 0; i < count; i++) {
        const vir::Insn &in = f->insns[lanes[i]];
        if (!in_region(lanes[i]) || in.type != low.type)
            return false;
        if (in.op != low.op) {
            if (!are_opposite(low.op, in.op))
                return false;
            mixed = true;
        }
        if (in.op == vir::Op::Fsub)
            subtracts |= static_cast<uint8_t>(1u << i);
        /* (what an integer operation promises of its result is dropped) */
        if (is_float(in.type) && in.flags != low.flags)
            return false;
        uint64_t k = 0;
        if (is_shift(in.op) && (in.b != low.b || !address_integer(f, in.b, &k)))
            return false;
        for (uint32_t j = 0; j < i; j++)
            if (lanes[i] == lanes[j])
                return false;
    }
    *negated = 0;
    if (mixed)
        *negated = subtracts;
    return true;
}

/* no value is computed from another one of them */
bool Slp::are_independent(const Lanes &lanes, uint32_t count)
{
    const auto [low, high] =
        std::minmax_element(lanes.begin(), lanes.begin() + count);
    uint8_t *read = state;

    std::fill(read + (*low - first), read + (*high - first) + 1, uint8_t{0});
    for (uint32_t v = *high; v >= *low; v--) {
        const bool member = std::find(lanes.begin(), lanes.begin() + count,
                                      v) != lanes.begin() + count;
        if (member && read[v - first])
            return false;
        if (!member && !read[v - first])
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        for (const uint32_t *o = nullptr;
             (o = vir::operand_iterator_next(&it));)
            if (*o >= *low && *o < *high)
                read[*o - first] = 1;
    }
    return true;
}

/* the operands lane by lane, those of an operation that commutes in the better order */
void Slp::operands_order(const Lanes &lanes, uint32_t count, Lanes *a,
                         Lanes *b) const
{
    for (uint32_t i = 0; i < count; i++) {
        const vir::Insn &in = f->insns[lanes[i]];
        (*a)[i] = in.a, (*b)[i] = in.b;
        if (!i)
            continue;
        uint32_t &x = (*a)[i - 1], &y = (*b)[i - 1];
        const uint32_t straight = score(x, in.a, SCORE_DEPTH) +
                                  score(y, in.b, SCORE_DEPTH),
                       crossed = score(x, in.b, SCORE_DEPTH) +
                                 score(y, in.a, SCORE_DEPTH);
        if (crossed <= straight)
            continue;
        if (commutes(in.op))
            (*a)[i] = in.b, (*b)[i] = in.a;
        else if (i == 1 && commutes(f->insns[lanes[0]].op))
            std::swap(x, y);
    }
}

uint32_t Slp::group_add(const Group &made)
{
    if (group_count == GROUPS_MAX)
        return NONE;
    groups[group_count] = made;
    if (made.kind != GroupKind::Gather)
        for (uint32_t i = 0; i < made.count; i++)
            group_of[made.lanes[i] - first] = group_count;
    return group_count++;
}

/* the group of these values; NONE: too many */
uint32_t Slp::build(const Lanes &lanes, uint32_t count, uint32_t depth)
{
    for (uint32_t g = 0; g < group_count; g++)
        if (groups[g].count == count && groups[g].lanes == lanes &&
            groups[g].kind != GroupKind::Store)
            return g;
    const vir::Type lane = f->insns[lanes[0]].type;
    Group made = {.type = vector_type(lane), .count = count, .lanes = lanes};
    bool is_free = depth < DEPTH_MAX;
    for (uint32_t i = 0; i < count; i++)
        is_free = is_free && in_region(lanes[i]) && group(lanes[i]) == NONE;
    if (!is_free)
        return group_add(made);
    const bool loads = are_beside(lanes, count) && !was_stored(lanes, count);
    if (!loads && count == 2 &&
        score(lanes[1], lanes[0], SCORE_DEPTH) >
            score(lanes[0], lanes[1], SCORE_DEPTH)) {
        /* (the other way round, and then shuffled) */
        if (build({lanes[1], lanes[0]}, count, depth + 1) == NONE)
            return NONE;
        return group_add(made);
    }
    if (loads) {
        made.kind = GroupKind::Load;
        return group_add(made);
    }
    if (!operation_match(lanes, count, &made.negated) ||
        !are_independent(lanes, count))
        return group_add(made);
    made.op = f->insns[lanes[0]].op;
    Lanes a = {}, b = {};
    if (made.op == vir::Op::Select) {
        const uint32_t mask = compares_build(lanes, count, depth);
        if (mask == NONE)
            return NONE;
        if (mask == NOT_ALIKE)
            return group_add(made);
        made.operands[2] = mask;
        for (uint32_t i = 0; i < count; i++)
            a[i] = f->insns[lanes[i]].b, b[i] = f->insns[lanes[i]].c;
    } else {
        operands_order(lanes, count, &a, &b);
    }
    made.kind = GroupKind::Operation;
    if (made.negated)
        made.op = vir::Op::Fadd;
    const uint32_t g = group_add(made);
    if (g == NONE)
        return NONE;
    const uint32_t x = build(a, count, depth + 1);
    uint32_t y = NONE;
    groups[g].operands[0] = x;
    if (x == NONE || is_unary(made.op) || is_shift(made.op)) {
        if (x == NONE)
            return NONE;
        return g;
    }
    y = build(b, count, depth + 1);
    groups[g].operands[1] = y;
    if (y == NONE)
        return NONE;
    if (made.op == vir::Op::Fma) {
        Lanes addends = {};
        for (uint32_t i = 0; i < count; i++)
            addends[i] = f->insns[lanes[i]].c;
        const uint32_t z = build(addends, count, depth + 1);
        groups[g].operands[2] = z;
        if (z == NONE)
            return NONE;
    }
    return g;
}

/* the mask of what the selects ask, when those are compares alike; NOT_ALIKE */
uint32_t Slp::compares_build(const Lanes &selects, uint32_t count,
                             uint32_t depth)
{
    const vir::Type type = f->insns[selects[0]].type;
    const vir::Insn &low = f->insns[f->insns[selects[0]].a];
    Group made = {.kind = GroupKind::Operation,
                  .op = vir::Op::Vfcmp,
                  .type = vir::Type::I32x4,
                  .count = count};
    Lanes a = {}, b = {};

    if (type == vir::Type::F64)
        made.type = vir::Type::I64x2;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t v = f->insns[selects[i]].a;
        const vir::Insn &in = f->insns[v];
        if (in.op != vir::Op::Fcmp || in.flags != low.flags || !in_region(v) ||
            f->insns[in.a].type != type)
            return NOT_ALIKE;
        for (uint32_t j = 0; j < i; j++)
            if (made.lanes[j] == v)
                return NOT_ALIKE;
        made.lanes[i] = v, a[i] = in.a, b[i] = in.b;
    }
    const uint32_t before = group(made.lanes[0]);
    if (before != NONE && groups[before].lanes == made.lanes)
        return before;
    for (uint32_t i = 0; i < count; i++)
        if (group(made.lanes[i]) != NONE)
            return NOT_ALIKE;
    if (!are_independent(made.lanes, count))
        return NOT_ALIKE;
    const uint32_t g = group_add(made);
    if (g == NONE)
        return NONE;
    const uint32_t x = build(a, count, depth + 1);
    if (x == NONE)
        return NONE;
    const uint32_t y = build(b, count, depth + 1);
    groups[g].operands = {x, y, NONE};
    if (y == NONE)
        return NONE;
    return g;
}

/* v is an addition that only another one of the sum reads */
bool Slp::is_partial(uint32_t v, vir::Type type) const
{
    return in_region(v) && f->insns[v].op == vir::Op::Add &&
           f->insns[v].type == type && uses[v] == 1;
}

/* the terms of the sum, in order, and `mark` as the group of its additions; how many, 0: too many */
uint32_t Slp::terms_find(uint32_t root, Terms *terms, uint32_t mark) const
{
    const vir::Type type = f->insns[root].type;
    Terms stack = {root};
    uint32_t top = 1, count = 0;

    while (top) {
        const uint32_t v = stack[--top];
        group_of[v - first] = mark;
        for (const uint32_t o : {f->insns[v].b, f->insns[v].a}) {
            if (top == TERMS_MAX || count == TERMS_MAX)
                return 0;
            if (is_partial(o, type))
                stack[top++] = o;
            else
                (*terms)[count++] = o;
        }
    }
    return count;
}

/* the first load that v is computed from, NONE */
uint32_t Slp::load_of(uint32_t v) const
{
    for (uint32_t depth = 0; depth < SCORE_DEPTH + 2; depth++) {
        if (!in_region(v))
            return NONE;
        const vir::Insn &in = f->insns[v];
        if (in.op == vir::Op::Load)
            return v;
        if (!has_lanes(in.op, in.type))
            return NONE;
        v = in.a;
    }
    return NONE;
}

/* the terms in the order of what they are and load, four (or two) alike as a vector, and all of
   those added; false: too large */
bool Slp::sum_build(uint32_t root)
{
    struct Term {
        uint32_t value = 0, access = 0;
    };
    const vir::Type type = f->insns[root].type;
    const uint32_t lane_count = 16 / vir::type_size(type);
    Terms terms;
    std::array<Term, TERMS_MAX> sorted;
    const uint32_t g = group_add(
        {.kind = GroupKind::Sum, .type = type, .count = 1, .lanes = {root}});

    if (g == NONE)
        return false;
    const uint32_t count = terms_find(root, &terms, g);
    uint32_t sorted_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t load = load_of(terms[i]);
        if (load != NONE && uses[terms[i]] == 1 && group(terms[i]) == NONE)
            sorted[sorted_count++] = {.value = terms[i],
                                      .access = access_of[load - first]};
    }
    std::sort(sorted.begin(), sorted.begin() + sorted_count,
              [this](const Term &x, const Term &y) {
                  const vir::Op p = f->insns[x.value].op,
                                q = f->insns[y.value].op;
                  if (p != q)
                      return p < q;
                  if (x.access != y.access) {
                      const Bytes &a = accesses[x.access].bytes,
                                  &b = accesses[y.access].bytes;
                      if (a.root != b.root)
                          return a.root < b.root;
                      if (a.offset != b.offset)
                          return a.offset < b.offset;
                  }
                  return x.value < y.value;
              });
    uint32_t total = NONE;
    for (uint32_t i = 0; i + lane_count <= sorted_count;) {
        Lanes lanes = {};
        uint8_t negated = 0;
        for (uint32_t k = 0; k < lane_count; k++)
            lanes[k] = sorted[i + k].value;
        if (!operation_match(lanes, lane_count, &negated) &&
            (!are_beside(lanes, lane_count) || was_stored(lanes, lane_count))) {
            i++;
            continue;
        }
        i += lane_count;
        const uint32_t made = build(lanes, lane_count, 0);
        if (made == NONE)
            return false;
        if (total == NONE) {
            total = made;
            continue;
        }
        total = group_add({.kind = GroupKind::Partial,
                           .type = groups[made].type,
                           .lanes = {root},
                           .operands = {total, made, NONE}});
        if (total == NONE)
            return false;
    }
    groups[g].operands[0] = total;
    return true;
}

/* the sum reads v as a lane */
bool Slp::is_in_sum(uint32_t v, const Group &sum) const
{
    for (uint32_t g = sum.operands[0]; g != NONE;) {
        const bool is_partial = groups[g].kind == GroupKind::Partial;
        uint32_t vector = g;
        if (is_partial)
            vector = groups[g].operands[1];
        const Group &of = groups[vector];
        if (std::find(of.lanes.begin(), of.lanes.begin() + of.count, v) !=
            of.lanes.begin() + of.count)
            return true;
        if (!is_partial)
            return false;
        g = groups[g].operands[0];
    }
    return false;
}

bool Slp::test_build(const Start &start)
{
    uint32_t second = start.lanes[1];
    if (start.count == 1)
        second = chain.second;
    const vir::Insn &x = f->insns[start.lanes[0]], &y = f->insns[second];
    Lanes a = {x.a, y.a}, b = {x.b, y.b};
    /* (either is the lower lane) */
    if (score(y.a, x.a, SCORE_DEPTH) + score(y.b, x.b, SCORE_DEPTH) >
        score(x.a, y.a, SCORE_DEPTH) + score(x.b, y.b, SCORE_DEPTH))
        a = {y.a, x.a}, b = {y.b, x.b};
    const uint32_t g = group_add({.kind = GroupKind::Test,
                                  .type = vir::Type::I32,
                                  .count = start.count,
                                  .lanes = start.lanes});
    if (g == NONE)
        return false;
    const uint32_t left = build(a, 2, 0);
    if (left == NONE)
        return false;
    const uint32_t right = build(b, 2, 0);
    groups[g].operands = {left, right, NONE};
    return right != NONE;
}

bool Slp::start_build(const Start &start)
{
    for (uint32_t i = 0; i < start.count; i++)
        if (group(start.lanes[i]) != NONE)
            return true; /* (in the group of another already) */
    const vir::Insn &low = f->insns[start.lanes[0]];
    if (low.op == vir::Op::Vsplat) {
        const uint32_t join = group_add({.kind = GroupKind::Join,
                                         .type = vir::Type::F64,
                                         .count = start.count,
                                         .lanes = start.lanes});
        if (join == NONE)
            return false;
        const uint32_t halves =
            build({low.a, f->insns[start.lanes[1]].b}, 2, 0);
        groups[join].operands[0] = halves;
        return halves != NONE;
    }
    if (low.op == vir::Op::Fcmp)
        return test_build(start);
    if (start.count == 1)
        return sum_build(start.lanes[0]);
    if (low.op != vir::Op::Store)
        return build(start.lanes, start.count, 0) != NONE;
    Lanes values = {};
    for (uint32_t i = 0; i < start.count; i++)
        values[i] = f->insns[start.lanes[i]].b;
    const Group store = {.kind = GroupKind::Store,
                         .type = vector_type(f->insns[values[0]].type),
                         .count = start.count,
                         .lanes = start.lanes};
    const uint32_t g = group_add(store);
    if (g == NONE)
        return false;
    groups[g].operands[0] = build(values, start.count, 0);
    return groups[g].operands[0] != NONE;
}

/* ---- costs, in instructions ---- */

/* every lane of a gathered group is one of at most two others: the shuffle */
bool Slp::shuffle_find(const Group &g, std::array<uint32_t, 2> *from,
                       ByteShuffle *bytes) const
{
    const uint32_t size = vir::type_size(f->insns[g.lanes[0]].type);

    if (g.kind != GroupKind::Gather)
        return false;
    *from = {NONE, NONE};
    for (uint32_t i = 0; i < g.count; i++) {
        const uint32_t source = group(g.lanes[i]);
        if (source == NONE || groups[source].kind == GroupKind::Join ||
            groups[source].kind == GroupKind::Test ||
            groups[source].kind == GroupKind::Sum ||
            groups[source].op == vir::Op::Vfcmp)
            return false;
        uint32_t side = 0;
        while (side < 2 && (*from)[side] != NONE && (*from)[side] != source)
            side++;
        if (side == 2)
            return false;
        (*from)[side] = source;
        uint32_t lane = 0;
        while (groups[source].lanes[lane] != g.lanes[i])
            lane++;
        for (uint32_t k = 0; k < size; k++)
            (*bytes)[i * size + k] =
                static_cast<uint8_t>(side * 16 + lane * size + k);
    }
    /* (the upper lanes are free: what one shuffle has there) */
    for (uint32_t i = g.count * size; i < 16; i++) {
        const uint32_t low = (*bytes)[i - 8], side = low / 16;
        uint32_t ahead = 8;
        if ((*from)[1] != NONE)
            ahead = size;
        (*bytes)[i] = static_cast<uint8_t>(side * 16 + (low + ahead) % 16);
    }
    return byte_shuffle_classify(*bytes).kind != ByteShuffleKind::None;
}

int Slp::operation_cost(vir::Op op, vir::Type lane, bool is_vector) const
{
    if (op == vir::Op::Fdiv || op == vir::Op::Fsqrt)
        return 6; /* (the divider is busy that long, and for a vector no longer) */
    if (op == vir::Op::Mul && lane == vir::Type::I32 && is_vector)
        return 6;              /* (SSE2 multiplies two lanes at a time) */
    if (op == vir::Op::Select) /* (a branch and a move; andps, andnps, orps) */
        return 2 + is_vector;
    return 1;
}

int Slp::gather_cost(const Group &g) const
{
    std::array<uint32_t, 2> from = {};
    ByteShuffle bytes = {};
    bool constants = true, invariant = loop_first != 0, equal = true;

    for (uint32_t i = 0; i < g.count; i++) {
        constants = constants && is_constant(g.lanes[i]);
        invariant = invariant && g.lanes[i] < loop_first;
        equal = equal && g.lanes[i] == g.lanes[0];
    }
    /* (in front of the loop: hoist-loop-values) */
    if (constants || invariant || carried_of(g.lanes, g.count) != NONE)
        return 0;
    if (shuffle_find(g, &from, &bytes))
        return 1;
    const vir::Type lane = f->insns[g.lanes[0]].type;
    const bool floats = is_float(lane);
    /* (the extracts go) */
    if (vector_of(g.lanes, g.count) != NONE)
        return 1 - static_cast<int>(g.count);
    if (number_of(g.lanes, g.count) != NONE)
        return 1 - 3 * (uses[g.lanes[0]] == 1 && uses[g.lanes[1]] == 1);
    if (equal)
        return 2 - floats;
    if (floats)
        return static_cast<int>(g.count) - 1;
    return 2 * static_cast<int>(g.count) - 1;
}

/* only one instruction reads the scalar v, which may then compute in its register */
bool Slp::is_overwritten(uint32_t v) const
{
    if (carried_count && v >= parameter_first &&
        v < parameter_first + parameter_count)
        return inside[v - parameter_first] == 1;
    return in_region(v) && !is_constant(v) && uses[v] == 1;
}

/* the loads that are the memory operand of a scalar operation, and no instruction of their own */
int Slp::folded_loads(const Group &g) const
{
    int count = 0;

    if ((g.kind != GroupKind::Operation && g.kind != GroupKind::Test) ||
        g.op == vir::Op::Select || g.operands[1] == NONE)
        return 0;
    for (uint32_t i = 0; i < groups[g.operands[0]].count; i++) {
        const uint32_t a = groups[g.operands[0]].lanes[i],
                       b = groups[g.operands[1]].lanes[i];
        count += is_overwritten(a) && is_overwritten(b) &&
                 (f->insns[b].op == vir::Op::Load ||
                  (f->insns[a].op == vir::Op::Load && commutes(g.op)));
    }
    return count;
}

/* something reads v that no group is made for */
bool Slp::still_read(uint32_t v) const
{
    return !pairs_grow && uses[v] > in_lanes[v - first];
}

/* the additions there were, less those there are.  (A load that an addition takes from memory
   counts as an instruction all the same: they wait for each other, and that is what takes the
   time) */
int Slp::sum_gain(const Group &g) const
{
    Terms terms;
    const uint32_t count = terms_find(g.lanes[0], &terms, group(g.lanes[0]));
    int saved = static_cast<int>(count) - 1;

    if (g.operands[0] == NONE)
        return NOT_MADE / 2;
    for (uint32_t i = 0; i < count; i++)
        saved -= !is_in_sum(terms[i], g);
    if (g.type == vir::Type::I32)
        return saved - 5;
    return saved - 3;
}

/* how many instructions the group saves */
int Slp::gain(const Group &g) const
{
    if (g.kind == GroupKind::Gather)
        return -gather_cost(g);
    const int count = static_cast<int>(g.count);
    if (g.kind == GroupKind::Store)
        return count - 1;
    if (g.kind == GroupKind::Join)
        return 1; /* (the unpcklps) */
    if (g.kind == GroupKind::Partial)
        return -1;
    if (g.kind == GroupKind::Sum)
        return sum_gain(g);
    if (g.kind == GroupKind::Test) /* (cmpps, movq and cmp; the branches) */
        return -folded_loads(g);
    const vir::Type lane = f->insns[g.lanes[0]].type;
    int saved = count - 1;
    if (g.kind == GroupKind::Operation)
        saved = count * operation_cost(g.op, lane, false) -
                operation_cost(g.op, lane, true) - (g.negated != 0) -
                folded_loads(g);
    for (uint32_t i = 0; i < g.count; i++)
        if (still_read(g.lanes[i])) {
            /* (the lowest float is where a scalar is; an integer has to move, and a mask to
               become 1) */
            if (g.op == vir::Op::Vfcmp)
                saved -= 3;
            else if (!is_float(lane))
                saved -= 1 + (i != 0);
            else if (i)
                saved--;
        }
    return saved;
}

uint32_t Slp::part_of(uint32_t g) const
{
    while (groups[g].part != g)
        g = groups[g].part;
    return g;
}

void Slp::parts_join(uint32_t x, uint32_t y)
{
    x = part_of(x), y = part_of(y);
    groups[std::max(x, y)].part = std::min(x, y);
}

/* which groups hang together, and which uses of their values are in lanes */
void Slp::parts_find()
{
    std::array<uint32_t, 2> from = {};
    ByteShuffle bytes = {};

    for (uint32_t g = 0; g < group_count; g++)
        groups[g].part = g;
    /* (the latch passes them on) */
    for (uint32_t s = 0; s < carried_count; s++) {
        carried[s].read = {};
        for (uint32_t i = 0; i < 2 && carried[s].assumed; i++)
            in_lanes[starts[s].lanes[i] - first]++;
    }
    for (uint32_t g = 0; g < group_count; g++) {
        for (const uint32_t source : groups[g].operands) {
            if (source == NONE)
                continue;
            const Group &read = groups[source];
            const bool shuffled = shuffle_find(read, &from, &bytes);
            if (read.kind != GroupKind::Gather || shuffled)
                parts_join(g, source);
            for (const uint32_t other : from)
                if (shuffled && other != NONE)
                    parts_join(g, other);
            const uint32_t pair = carried_of(read.lanes, read.count);
            if (pair != NONE)
                carried[pair].read[0]++, carried[pair].read[1]++;
            if (read.kind == GroupKind::Gather && !shuffled)
                continue;
            for (uint32_t i = 0; i < read.count; i++)
                in_lanes[read.lanes[i] - first]++;
        }
    }
    /* (scalars put together for several: the first pays) */
    for (uint32_t g = 0; g < group_count; g++)
        for (const uint32_t source : groups[g].operands)
            if (source != NONE && groups[source].part == source &&
                groups[source].kind == GroupKind::Gather && source > g)
                groups[source].part = part_of(g);
}

/* ---- where to start ---- */

void Slp::start_add(const Lanes &lanes, uint32_t count)
{
    if (start_count < STARTS_MAX)
        starts[start_count++] = {.lanes = lanes, .count = count};
}

/* starts from these stores, when what they store is computed alike */
bool Slp::stores_start(const Lanes &stores, uint32_t count)
{
    Lanes values = {};
    for (uint32_t i = 0; i < count; i++)
        values[i] = f->insns[stores[i]].b;
    uint8_t negated = 0;
    if (!operation_match(values, count, &negated) &&
        vector_of(values, count) == NONE)
        return false;
    start_add(stores, count);
    return true;
}

/* ... from the pairs of floats among them */
void Slp::halves_start(const Lanes &stores, uint32_t count)
{
    if (f->insns[f->insns[stores[0]].b].type != vir::Type::F32)
        return;
    for (uint32_t i = 0; i + 1 < count; i++)
        if ((!aligned_accesses ||
             VIR_INSN_FLAG_ALIGN_LOG2(f->insns[stores[i]].flags) >= 3) &&
            stores_start({stores[i], stores[i + 1]}, 2))
            i++;
}

/* two compares alike of floats, which one instruction reads each */
bool Slp::are_testable(uint32_t x, uint32_t y) const
{
    const vir::Insn &p = f->insns[x], &q = f->insns[y];
    return x != y && p.op == vir::Op::Fcmp && q.op == vir::Op::Fcmp &&
           p.flags == q.flags && uses[x] == 1 && uses[y] == 1 &&
           f->insns[p.a].type == vir::Type::F32 &&
           f->insns[q.a].type == vir::Type::F32;
}

/* what joins two compares is their `or`, else it is their `and` */
bool Slp::is_any(uint32_t joined) const
{
    const vir::Insn &in = f->insns[joined];
    return in.op == vir::Op::Or ||
           (in.op == vir::Op::Select && is_constant(in.b));
}

/* v joins two such compares: x & y, x | y, x ? y : 0, x ? 1 : y */
void Slp::test_start(uint32_t v)
{
    const vir::Insn &in = f->insns[v];
    uint32_t second = in.b;

    if (in.type != vir::Type::I32)
        return;
    if (in.op == vir::Op::Select) {
        uint32_t constant = in.c;
        uint64_t k = 0;
        if (is_any(v))
            constant = in.b, second = in.c;
        if (!address_integer(f, constant, &k) || k != uint64_t{is_any(v)})
            return;
    } else if (in.op != vir::Op::And && in.op != vir::Op::Or) {
        return;
    }
    if (are_testable(in.a, second) && in_region(in.a) && in_region(second))
        start_add({in.a, second, v}, 3);
}

/* the block an empty one without parameters leads on to, else b itself */
uint32_t led_on(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];
    const vir::Insn &out = f->insns[vir::block_terminator(f, b)];

    if (k.insn_count == 1 && out.op == vir::Op::Br &&
        !f->blocks[out.a].parameter_count)
        return out.a;
    return b;
}

/* `jump` passes the compare once, and the block `away`, a jump to the same place, passes the
   constant `known` there and otherwise the same */
bool value_passed(const vir::Function *f, uint32_t jump, uint32_t compare,
                  uint32_t away, uint64_t known)
{
    const vir::Insn &in = f->insns[jump];
    const vir::Insn &out = f->insns[vir::block_terminator(f, away)];

    if (f->blocks[away].insn_count != 1 || out.op != vir::Op::Br ||
        out.a != in.a || f->blocks[in.a].parameter_count > PARAMETERS_MAX)
        return false;
    for (uint32_t i = 0; i < f->blocks[in.a].parameter_count; i++) {
        const uint32_t x = f->extra[in.c + i], y = f->extra[out.c + i];
        uint64_t k = 0;
        if (x == compare) {
            if (!address_integer(f, y, &k) || k != known)
                return false;
        } else if (x != y) {
            return false;
        }
    }
    return true;
}

/* the block ends in a branch on the first of two such compares */
void Slp::chain_start()
{
    const vir::Insn &out = f->insns[end];

    if (end != vir::block_terminator(f, block) || out.op != vir::Op::Brif ||
        !in_region(out.a))
        return;
    /* (`x || y`: the second compare is on the way where the first does not hold) */
    for (const bool any : {false, true}) {
        uint32_t next = out.b, away = out.c;
        if (any)
            std::swap(next, away);
        const vir::Block &n = f->blocks[next];
        if (n.predecessor_count != 1 || n.insn_count != 2 ||
            (n.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)) ||
            !are_testable(out.a, n.first))
            continue;
        const vir::Insn &branch = f->insns[n.first + 1];
        chain = {.first = out.a, .second = n.first, .any = any};
        if (branch.op == vir::Op::Brif && branch.a == n.first) {
            chain.to = branch.b, chain.other = branch.c;
            if (any)
                std::swap(chain.to, chain.other);
            if (led_on(f, away) != led_on(f, chain.other))
                continue;
        } else if (branch.op == vir::Op::Br &&
                   value_passed(f, n.first + 1, n.first, away, any)) {
            chain.jump = n.first + 1;
        } else {
            continue;
        }
        start_add({out.a}, 1);
        return;
    }
}

/* v is the lower 8 bytes of two floats that were put together for it (HalfBuilder::pair) */
void Slp::join_start(uint32_t v)
{
    const vir::Insn &in = f->insns[v];
    if (in.op != vir::Op::Vextract || in.type != vir::Type::F64 || in.b)
        return;
    const uint32_t cast = in.a;
    if (f->insns[cast].op != vir::Op::Bitcast || uses[cast] != 1)
        return;
    const uint32_t insert = f->insns[cast].a;
    const vir::Insn &joined = f->insns[insert];
    if (joined.op != vir::Op::Vinsert || joined.type != vir::Type::F32x4 ||
        joined.c != 1 || uses[insert] != 1)
        return;
    const uint32_t splat = joined.a;
    if (f->insns[splat].op != vir::Op::Vsplat || uses[splat] != 1 ||
        !in_region(splat) || !in_region(insert) || !in_region(cast))
        return;
    const Lanes values = {f->insns[splat].a, joined.b};
    uint8_t negated = 0;
    if (operation_match(values, 2, &negated) || vector_of(values, 2) != NONE ||
        are_beside(values, 2))
        start_add({splat, insert, cast, v}, 4);
}

/* the sums of integers with terms for two vectors, last first: an addition inside one is none */
void Slp::sums_start()
{
    Terms terms;

    for (uint32_t v = end; v-- > first;) {
        const vir::Insn &in = f->insns[v];
        if (in.op != vir::Op::Add || group(v) != NONE ||
            (in.type != vir::Type::I32 && in.type != vir::Type::I64))
            continue;
        const uint32_t count = terms_find(v, &terms, 0);
        uint32_t loaded = 0;
        for (uint32_t i = 0; i < count; i++)
            loaded += load_of(terms[i]) != NONE;
        if (loaded >= 32 / vir::type_size(in.type))
            start_add({v}, 1);
    }
    std::fill(group_of, group_of + (end - first), NONE);
}

void Slp::starts_find()
{
    start_count = 0;
    /* the stores in the order of their addresses: runs of them side by side */
    std::array<uint32_t, ACCESSES_MAX> stores;
    uint32_t store_count = 0;
    for (uint32_t j = 0; j < access_count; j++)
        if (f->insns[accesses[j].insn].op == vir::Op::Store)
            stores[store_count++] = j;
    std::sort(stores.begin(), stores.begin() + store_count,
              [this](uint32_t x, uint32_t y) {
                  const Bytes &p = accesses[x].bytes, &q = accesses[y].bytes;
                  if (p.is_private != q.is_private)
                      return q.is_private;
                  if (p.root != q.root)
                      return p.root < q.root;
                  if (p.offset != q.offset)
                      return p.offset < q.offset;
                  return x < y;
              });
    Lanes run = {};
    uint32_t found = 0;
    for (uint32_t j = 0; j < store_count; j++) {
        const uint32_t store = accesses[stores[j]].insn;
        const vir::Type lane = f->insns[f->insns[store].b].type;
        if (found && (f->insns[f->insns[run[0]].b].type != lane ||
                      !are_beside({run[found - 1], store}, 2))) {
            halves_start(run, found);
            found = 0;
        }
        if (vector_type(lane) == vir::Type::Void)
            continue;
        if (!found)
            run = {};
        run[found++] = store;
        if (found < 16 / vir::type_size(lane))
            continue;
        if (!stores_start(run, found))
            halves_start(run, found);
        found = 0;
    }
    if (found)
        halves_start(run, found);
    for (uint32_t v = first; v < end; v++) {
        join_start(v);
        test_start(v);
    }
    chain_start();

    sums_start();
    /* two terms added one after the other */
    for (uint32_t v = first; v < end; v++) {
        const vir::Insn &sum = f->insns[v];
        if (sum.type != vir::Type::F64 ||
            (sum.op != vir::Op::Fadd && sum.op != vir::Op::Fsub))
            continue;
        Lanes best = {};
        uint32_t most = 0;
        for (uint32_t side = 0; side < 1u + (sum.op == vir::Op::Fadd); side++) {
            uint32_t before = sum.a, term = sum.b;
            if (side)
                std::swap(before, term);
            const vir::Insn &in = f->insns[before];
            if (!in_region(before) || uses[before] != 1 ||
                (in.op != vir::Op::Fadd && in.op != vir::Op::Fsub))
                continue;
            for (uint32_t k = 0; k < 1u + (in.op == vir::Op::Fadd); k++) {
                uint32_t other = in.b;
                if (k)
                    other = in.a;
                uint8_t negated = 0;
                const Lanes lanes = {other, term};
                if (!in_region(other) || !in_region(term) || uses[other] != 1 ||
                    uses[term] != 1 || group(other) != NONE ||
                    group(term) != NONE ||
                    !operation_match(lanes, 2, &negated) || negated)
                    continue;
                const uint32_t fit = score(other, term, SCORE_DEPTH);
                if (fit > most)
                    most = fit, best = lanes;
            }
        }
        if (!most)
            continue;
        /* (nothing reads the lanes of a sum's terms in their order: the better one) */
        if (score(best[1], best[0], SCORE_DEPTH) > most)
            std::swap(best[0], best[1]);
        start_add(best, 2);
        group_of[best[0] - first] = group_of[best[1] - first] = 0;
    }
    std::fill(group_of, group_of + (end - first), NONE);
}

/* ---- which to make ---- */

void Slp::clear()
{
    Terms terms;

    for (uint32_t g = 0; g < group_count; g++)
        if (groups[g].kind == GroupKind::Sum)
            terms_find(groups[g].lanes[0], &terms, NONE);
    for (uint32_t g = 0; g < group_count; g++)
        for (uint32_t i = 0; i < groups[g].count; i++)
            if (in_region(groups[g].lanes[i])) {
                group_of[groups[g].lanes[i] - first] = NONE;
                in_lanes[groups[g].lanes[i] - first] = 0;
            }
    group_count = 0;
}

/* the graph of `count` starts; false: too large */
bool Slp::starts_build(uint32_t start, uint32_t count)
{
    clear();
    for (uint32_t s = 0; s < carried_count; s++)
        carried[s].assumed = s >= start && s < start + count;
    for (uint32_t s = start; s < start + count; s++)
        if (!start_build(starts[s]))
            return false;
    parts_find();
    return true;
}

/* notes each start's part and whether that loses; whether one does */
bool Slp::starts_judge()
{
    std::array<int, GROUPS_MAX> sums;
    std::array<int, GROUPS_MAX> least;
    std::fill(sums.begin(), sums.begin() + group_count, 0);
    int usual = GAIN_LEAST_SUM;
    if (carried_count)
        usual = GAIN_LEAST;
    std::fill(least.begin(), least.begin() + group_count, usual);
    for (uint32_t g = 0; g < group_count; g++) {
        const uint32_t part = part_of(g);
        sums[part] += gain(groups[g]);
        if (groups[g].kind == GroupKind::Store ||
            groups[g].kind == GroupKind::Join ||
            groups[g].kind == GroupKind::Test)
            least[part] = GAIN_LEAST;
        else if (groups[g].kind == GroupKind::Sum && least[part] != GAIN_LEAST)
            least[part] = GAIN_LEAST_REDUCED;
    }
    bool loses = false;
    for (uint32_t s = 0; s < start_count; s++) {
        const uint32_t g = group(starts[s].lanes[0]);
        /* (no group: its values are computed of each other) */
        starts[s].part = NONE;
        starts[s].loses = true;
        if (g != NONE) {
            starts[s].part = part_of(g);
            starts[s].loses = sums[starts[s].part] < least[starts[s].part];
        }
        loses = loses || starts[s].loses;
    }
    return loses;
}

/* what each start of a losing part gains without the others; the graph is then no more */
void Slp::starts_try_alone()
{
    for (uint32_t s = 0; s < start_count; s++) {
        if (!starts[s].loses || starts[s].tried)
            continue;
        uint32_t others = 0;
        for (uint32_t t = 0; t < start_count; t++)
            others += t != s && starts[t].part == starts[s].part;
        if (!others || starts[s].part == NONE)
            continue; /* (given up whatever it gains) */
        starts[s].tried = true;
        if (!starts_build(s, 1))
            continue;
        starts[s].alone = 0;
        for (uint32_t g = 0; g < group_count; g++)
            starts[s].alone += gain(groups[g]);
    }
}

/* gives up a quarter of the starts of each losing part, those that gain least alone, and all
   that are no group.  Four floats are tried as two and two then */
void Slp::starts_drop()
{
    std::array<bool, STARTS_MAX> dropped = {};
    for (uint32_t s = 0; s < start_count; s++) {
        if (!starts[s].loses || dropped[s])
            continue;
        const uint32_t part = starts[s].part;
        uint32_t members = 0;
        for (uint32_t t = s; t < start_count; t++)
            members += starts[t].part == part;
        uint32_t drops = std::max(members / 4, 1u);
        if (part == NONE)
            drops = members;
        for (; drops; drops--) {
            uint32_t worst = NONE;
            for (uint32_t t = s; t < start_count; t++)
                if (starts[t].part == part && !dropped[t] &&
                    (worst == NONE || starts[t].alone < starts[worst].alone))
                    worst = t;
            dropped[worst] = true;
        }
        for (uint32_t t = s; t < start_count; t++)
            if (starts[t].part == part)
                starts[t].loses = false; /* (the part is done) */
    }
    const std::array<Start, STARTS_MAX> all = starts;
    const uint32_t count = start_count;
    start_count = 0;
    for (uint32_t s = 0; s < count; s++)
        if (!dropped[s])
            starts[start_count++] = all[s];
    for (uint32_t s = 0; s < count; s++)
        if (dropped[s] && all[s].count == 4 &&
            f->insns[all[s].lanes[0]].op == vir::Op::Store)
            halves_start(all[s].lanes, 4);
}

/* leaves the groups that are worth it and have an order.  The graph of all starts is made again
   only when a part of it loses, and placed when none does: most blocks take one round */
bool Slp::choose()
{
    while (start_count) {
        if (!starts_build(0, start_count)) {
            start_count /= 2;
            continue;
        }
        if (starts_judge()) {
            starts_try_alone();
            starts_drop();
            continue;
        }
        if (place(nullptr))
            return true;
        /* two groups wait for each other: first without the starts for which that is so alone */
        uint32_t kept = 0;
        const uint32_t all = start_count;
        for (uint32_t s = 0; s < all; s++)
            if (starts_build(s, 1) && place(nullptr))
                starts[kept++] = starts[s];
        start_count = kept - (kept == all);
    }
    return false;
}

/* ---- the block written again; without an editor, whether there is an order ---- */

constexpr uint8_t STARTED = 1, PLACED = 2;

bool Slp::value_place(vir::Editor *ed, uint32_t v)
{
    if (!in_region(v))
        return true;
    if (group(v) != NONE)
        return group_place(ed, group(v));
    return scalar_place(ed, v);
}

/* the accesses in front of v that may be of the same bytes */
bool Slp::accesses_place(vir::Editor *ed, uint32_t v)
{
    const uint32_t access = access_of[v - first];
    if (access == NONE)
        return true;
    for (uint32_t j = 0; j < access; j++) {
        const uint32_t before = accesses[j].insn;
        if (conflict(j, access) &&
            (group(v) == NONE || group(before) != group(v)) &&
            !value_place(ed, before))
            return false;
    }
    return true;
}

bool Slp::scalar_place(vir::Editor *ed, uint32_t v)
{
    uint8_t &placed = state[v - first];
    if (placed)
        return placed == PLACED;
    placed = STARTED;
    vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
    for (const uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
        if (!value_place(ed, *o))
            return false;
    if (!accesses_place(ed, v))
        return false;
    if (ed)
        ed->copy(v);
    placed = PLACED;
    return true;
}

bool Slp::group_place(vir::Editor *ed, uint32_t number)
{
    Group *g = &groups[number];
    if (g->state)
        return g->state == PLACED;
    g->state = STARTED;
    std::array<uint32_t, 2> from = {};
    ByteShuffle bytes = {};
    if (shuffle_find(*g, &from, &bytes)) {
        for (const uint32_t source : from)
            if (source != NONE && !group_place(ed, source))
                return false;
    } else if (g->kind == GroupKind::Gather) {
        for (uint32_t i = 0; i < g->count; i++)
            if (!value_place(ed, g->lanes[i]))
                return false;
    }
    for (const uint32_t source : g->operands)
        if (source != NONE && !group_place(ed, source))
            return false;
    if (g->kind == GroupKind::Sum) {
        Terms terms;
        const uint32_t count = terms_find(g->lanes[0], &terms, number);
        for (uint32_t i = 0; i < count; i++)
            if (!is_in_sum(terms[i], *g) && !value_place(ed, terms[i]))
                return false;
    }
    if (g->kind == GroupKind::Load || g->kind == GroupKind::Store) {
        if (!value_place(ed, f->insns[g->lanes[0]].a))
            return false;
        for (uint32_t i = 0; i < g->count; i++)
            if (!accesses_place(ed, g->lanes[i]))
                return false;
    }
    if (ed)
        group_make(ed, g);
    g->state = PLACED;
    return true;
}

bool Slp::place(vir::Editor *ed)
{
    std::fill(state, state + (end - first), uint8_t{0});
    for (uint32_t g = 0; g < group_count; g++)
        groups[g].state = 0;
    for (uint32_t v = first; v < end; v++) {
        const uint32_t g = group(v);
        if (g == NONE) {
            if (!scalar_place(ed, v))
                return false;
            continue;
        }
        const Lanes &lanes = groups[g].lanes;
        if (v == *std::max_element(lanes.begin(),
                                   lanes.begin() + groups[g].count) &&
            !group_place(ed, g))
            return false;
    }
    return true;
}

/* instructions made at the source location of `at` */
struct LaneBuilder {
    vir::Editor *ed = nullptr;
    uint32_t at = 0;
    bool goes_round = false; /* in a vector that a loop carries */

    uint32_t insn(vir::Op op, vir::Type type, uint32_t a, uint32_t b = 0,
                  uint32_t c = 0, uint16_t flags = 0) const
    {
        return ed->insert(
            vir::Insn{
                .op = op, .type = type, .flags = flags, .a = a, .b = b, .c = c},
            at);
    }
    uint32_t as(uint32_t v, vir::Type type) const
    {
        if (ed->f->insns[v].type == type)
            return v;
        return insn(vir::Op::Bitcast, type, v);
    }
    uint32_t constant(const std::array<uint32_t, 4> &words,
                      vir::Type type) const
    {
        return as(insn(vir::Op::Vconst, vir::Type::I64x2,
                       vir::extra_add(ed->f, words.data(), 4)),
                  type);
    }
    /* 8 bytes as the lower two lanes.  Those above are read by nothing, but a load leaves 0 there
       anyway, and a loop that carries them, or a compare, would take the time to make a copy */
    uint32_t lower(uint32_t v, vir::Type type) const
    {
        uint32_t both = insn(vir::Op::Vsplat, vir::Type::F64x2, v);
        const vir::Insn &from = ed->f->insns[v];
        if ((goes_round && !is_constant(from)) || from.op == vir::Op::Load) {
            const uint32_t zero = insn(vir::Op::Fconst, vir::Type::F64, 0);
            both = insn(vir::Op::Vinsert, vir::Type::F64x2, both, zero, 1);
        }
        return as(both, type);
    }
    /* two scalars */
    uint32_t pair(uint32_t x, uint32_t y, vir::Type type) const
    {
        const HalfBuilder halves = {.ed = ed, .at = at};
        if (ed->f->insns[x].type == vir::Type::F64)
            return halves.vector_pair(x, y, type);
        return lower(halves.pair(x, y, vir::Type::F64), type);
    }
    /* ... and back */
    uint32_t low_bytes(uint32_t v) const
    {
        return insn(vir::Op::Vextract, vir::Type::F64, as(v, vir::Type::F64x2));
    }
};

/* whether both lanes hold, or one does; for a chain that ends in a branch, whether to go where it
   goes for that (`to`) */
uint32_t Slp::test_make(const LaneBuilder &make, const Group &g) const
{
    const vir::Insn &x = f->insns[g.lanes[0]];
    const bool is_chain = g.count == 1;
    bool any = chain.any;
    if (!is_chain)
        any = is_any(g.lanes[2]);
    const uint32_t lanes =
        make.insn(vir::Op::Vfcmp, vir::Type::I32x4, groups[g.operands[0]].value,
                  groups[g.operands[1]].value, 0, x.flags);
    const uint32_t both = make.insn(vir::Op::Vextract, vir::Type::I64,
                                    make.as(lanes, vir::Type::I64x2));
    uint32_t bits = ~uint32_t{0};
    if (any)
        bits = 0;
    const uint32_t wanted =
        make.insn(vir::Op::Iconst, vir::Type::I64, 0, bits, bits);
    /* (neither lane: the value is that one does) */
    auto condition = vir::IntCondition::Eq;
    if (any && (!is_chain || chain.jump))
        condition = vir::IntCondition::Ne;
    return make.insn(vir::Op::Icmp, vir::Type::I32, both, wanted, 0,
                     static_cast<uint16_t>(condition));
}

/* the end of the block whose chain is one compare now */
void Slp::chain_end(vir::Editor *ed) const
{
    const LaneBuilder make = {.ed = ed, .at = end};
    const uint32_t holds = groups[group(chain.first)].value;

    if (!chain.jump) {
        make.insn(vir::Op::Brif, vir::Type::Void, holds, chain.to, chain.other);
        return;
    }
    const vir::Insn jump = f->insns[chain.jump];
    std::array<uint32_t, PARAMETERS_MAX> passed = {};
    const uint32_t count = f->blocks[jump.a].parameter_count;
    for (uint32_t i = 0; i < count; i++) {
        passed[i] = holds;
        if (f->extra[jump.c + i] != chain.second)
            passed[i] = ed->resolve(f->extra[jump.c + i]);
    }
    make.insn(vir::Op::Br, vir::Type::Void, jump.a, jump.b,
              vir::extra_add(f, passed.data(), count));
}

/* the lanes added up, then what is in none; a value that a loop carries comes last, one addition a
   round */
uint32_t Slp::sum_make(vir::Editor *ed, const Group &g) const
{
    const uint32_t root = g.lanes[0];
    const LaneBuilder make = {.ed = ed, .at = root};
    Terms terms;
    const uint32_t count = terms_find(root, &terms, group(root));
    uint32_t total =
        make.insn(vir::Op::Vreduce, g.type, groups[g.operands[0]].value);

    for (const bool is_last : {false, true})
        for (uint32_t i = 0; i < count; i++)
            if ((f->insns[terms[i]].op == vir::Op::Bparam) == is_last &&
                !is_in_sum(terms[i], g))
                total = make.insn(vir::Op::Add, g.type, total,
                                  ed->resolve(terms[i]));
    return total;
}

/* the vector of scalars, or of lanes of other groups */
uint32_t Slp::gathered(vir::Editor *ed, const Group &g) const
{
    const LaneBuilder make = {
        .ed = ed, .at = g.lanes[0], .goes_round = carried_count != 0};
    const uint32_t round = carried_of(g.lanes, g.count);
    std::array<uint32_t, 2> from = {};
    ByteShuffle bytes = {};
    std::array<uint32_t, 4> words = {};

    if (round != NONE)
        return carried[round].parameter;
    if (shuffle_find(g, &from, &bytes)) {
        if (from[1] == NONE)
            from[1] = from[0];
        for (uint32_t i = 0; i < 16; i++)
            words[i / 4] |= uint32_t{bytes[i]} << (i % 4 * 8);
        const uint32_t x = make.as(groups[from[0]].value, vir::Type::I64x2),
                       y = make.as(groups[from[1]].value, vir::Type::I64x2);
        return make.as(make.insn(vir::Op::Vshuffle, vir::Type::I64x2, x, y,
                                 vir::extra_add(ed->f, words.data(), 4)),
                       g.type);
    }
    const vir::Insn &low = f->insns[g.lanes[0]];
    const uint32_t whole = vector_of(g.lanes, g.count);
    if (whole != NONE) {
        const uint32_t v = ed->resolve(whole);
        uint32_t doubled = v;
        while (ed->f->insns[doubled].op == vir::Op::Bitcast)
            doubled = ed->resolve(ed->f->insns[doubled].a);
        /* (one number of 8 bytes twice, of which the lower is read: a load leaves 0 above it) */
        if (is_half(low.type, g.count) &&
            ed->f->insns[doubled].op == vir::Op::Vsplat &&
            ed->f->insns[doubled].type == vir::Type::F64x2)
            return make.lower(ed->resolve(ed->f->insns[doubled].a), g.type);
        if (!low.b)
            return make.as(v, g.type);
        return make.lower(make.insn(vir::Op::Vextract, vir::Type::F64,
                                    make.as(v, vir::Type::F64x2),
                                    low.b / g.count),
                          g.type);
    }
    const uint32_t number = number_of(g.lanes, g.count);
    if (number != NONE)
        return make.lower(make.as(ed->resolve(number), vir::Type::F64), g.type);
    if (is_half(low.type, g.count))
        return make.pair(ed->resolve(g.lanes[0]), ed->resolve(g.lanes[1]),
                         g.type);
    bool constants = true, equal = true;
    for (uint32_t i = 0; i < g.count; i++) {
        constants = constants && is_constant(g.lanes[i]);
        equal = equal && g.lanes[i] == g.lanes[0];
    }
    if (constants && !equal) {
        for (uint32_t i = 0; i < g.count; i++) {
            const vir::Insn &in = f->insns[g.lanes[i]];
            if (g.count == 4)
                words[i] = in.b;
            else
                words[2 * i] = in.b, words[2 * i + 1] = in.c;
        }
        return make.constant(words, g.type);
    }
    if (low.type == vir::Type::F32 && !equal) {
        /* (each two joined, and the two: a lane put into four is two instructions) */
        const HalfBuilder halves = {.ed = ed, .at = g.lanes[0]};
        const uint32_t x = halves.pair(ed->resolve(g.lanes[0]),
                                       ed->resolve(g.lanes[1]), vir::Type::F64);
        const uint32_t y = halves.pair(ed->resolve(g.lanes[2]),
                                       ed->resolve(g.lanes[3]), vir::Type::F64);
        return halves.vector_pair(x, y, g.type);
    }
    uint32_t v = make.insn(vir::Op::Vsplat, g.type, ed->resolve(g.lanes[0]));
    for (uint32_t i = 1; i < g.count && !equal; i++)
        v = make.insn(vir::Op::Vinsert, g.type, v, ed->resolve(g.lanes[i]), i);
    return v;
}

/* the flags of an access of 8 bytes, as aligned as the lower 4 are */
uint16_t eight_bytes(uint16_t flags)
{
    uint32_t alignment = VIR_INSN_FLAG_ALIGN_LOG2(flags);
    if (!alignment)
        alignment = 2;
    return static_cast<uint16_t>(3u | alignment << 4);
}

void Slp::group_make(vir::Editor *ed, Group *g)
{
    const vir::Insn low = f->insns[g->lanes[0]];
    const LaneBuilder make = {
        .ed = ed, .at = g->lanes[0], .goes_round = carried_count != 0};

    if (g->kind == GroupKind::Gather) {
        g->value = gathered(ed, *g);
        return;
    }
    if (g->kind == GroupKind::Operation) {
        const uint32_t a = groups[g->operands[0]].value;
        uint32_t b = 0, c = 0;
        uint16_t flags = 0;
        if (is_float(low.type) || g->op == vir::Op::Vfcmp)
            flags = low.flags;
        if (is_shift(g->op))
            b = low.b;
        else if (g->operands[1] != NONE)
            b = groups[g->operands[1]].value;
        if (g->operands[2] != NONE)
            c = groups[g->operands[2]].value;
        if (g->negated) {
            std::array<uint32_t, 4> signs = {};
            const uint32_t size = vir::type_size(low.type) / 4;
            for (uint32_t i = 0; i < g->count; i++)
                if (g->negated >> i & 1)
                    signs[(i + 1) * size - 1] = 0x80000000;
            /* (one after the other: arguments that each make an instruction have no order) */
            const uint32_t bits = make.as(b, vir::Type::I64x2);
            const uint32_t mask = make.constant(signs, vir::Type::I64x2);
            b = make.as(make.insn(vir::Op::Xor, vir::Type::I64x2, bits, mask),
                        g->type);
        }
        if (g->op == vir::Op::Select)
            g->value = make.insn(vir::Op::Vbitsel, g->type, c, a, b);
        else
            g->value = make.insn(g->op, g->type, a, b, c, flags);
    } else if (g->kind == GroupKind::Partial) {
        g->value =
            make.insn(vir::Op::Add, g->type, groups[g->operands[0]].value,
                      groups[g->operands[1]].value);
        return;
    } else if (g->kind == GroupKind::Sum) {
        g->value = sum_make(ed, *g);
        ed->replace(g->lanes[0], g->value);
        return;
    } else if (g->kind == GroupKind::Test) {
        g->value = test_make(make, *g);
        if (g->count == 3)
            ed->replace(g->lanes[2], g->value);
        return;
    } else if (g->kind == GroupKind::Join) {
        ed->replace(g->lanes[3], make.low_bytes(groups[g->operands[0]].value));
        return;
    } else if (g->kind == GroupKind::Store &&
               is_half(f->insns[low.b].type, g->count)) {
        make.insn(vir::Op::Store, vir::Type::Void, ed->resolve(low.a),
                  make.low_bytes(groups[g->operands[0]].value), 0,
                  eight_bytes(low.flags));
        return;
    } else if (g->kind == GroupKind::Load && is_half(low.type, g->count)) {
        g->value = make.lower(make.insn(vir::Op::Load, vir::Type::F64,
                                        ed->resolve(low.a), 0, 0,
                                        eight_bytes(low.flags)),
                              g->type);
    } else {
        /* (as aligned as the lowest; a vector's access has no alias tag) */
        const uint16_t flags =
            low.flags & static_cast<uint16_t>(~vir::VirInsnFlagMs);
        if (g->kind == GroupKind::Store) {
            make.insn(vir::Op::Store, vir::Type::Void, ed->resolve(low.a),
                      groups[g->operands[0]].value, 0, flags);
            return;
        }
        g->value =
            make.insn(vir::Op::Load, g->type, ed->resolve(low.a), 0, 0, flags);
    }
    for (uint32_t i = 0; i < g->count; i++) {
        if (!still_read(g->lanes[i]))
            continue;
        if (g->op != vir::Op::Vfcmp) {
            ed->replace(g->lanes[i],
                        make.insn(vir::Op::Vextract, low.type, g->value, i));
            continue;
        }
        /* (a lane is all ones or 0, a compare 1 or 0) */
        const uint32_t words = make.as(g->value, vir::Type::I32x4);
        const uint32_t words_each = vir::type_lane_size(g->type) / 4;
        const uint32_t ones =
            make.insn(vir::Op::Vextract, vir::Type::I32, words, i * words_each);
        const uint32_t zero = make.insn(vir::Op::Iconst, vir::Type::I32, 0);
        ed->replace(g->lanes[i],
                    make.insn(vir::Op::Sub, vir::Type::I32, zero, ones));
    }
}

/* v ends a region: a call, an atomic, a volatile access, anything that is more than its value */
bool is_boundary(const vir::Insn &in)
{
    if (in.op == vir::Op::Load || in.op == vir::Op::Store)
        return in.flags & vir::VirInsnFlagVol;
    /* (no fenv function: what an operation raises is not seen; a division that would trap
       still does) */
    const uint32_t effects =
        vir::opcode_info(in.op).effects &
        ~static_cast<uint32_t>(vir::VirEffectUf | vir::VirEffectF);
    return effects != vir::VirEffectP;
}

/* ---- what a loop carries ---- */

/* the uses of the header's parameters in the loop.  One behind it that is not behind `exit` counts
   as well: no lane is taken out for it */
void Slp::uses_count(const LoopFinder &finder)
{
    inside = {};
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];
        if (finder.in_loop[b] != finder.stamp && exit != VIR_BLOCK_NONE &&
            finder.dominates(exit, b))
            continue;
        for (uint32_t v = k.first + k.parameter_count;
             v < k.first + k.insn_count; v++) {
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            while (const uint32_t *o = vir::operand_iterator_next(&it))
                if (*o >= parameter_first &&
                    *o < parameter_first + parameter_count)
                    inside[*o - parameter_first]++;
        }
    }
}

/* the loop of header h, when it has one latch, which ends in a `br`, and parameters to pair; the
   region is the end of the latch */
bool Slp::loop_find(LoopFinder &finder, uint32_t h)
{
    const vir::Block &k = f->blocks[h];
    uint32_t doubles = 0, floats = 0;

    if (k.parameter_count > PARAMETERS_MAX || k.predecessor_count < 2)
        return false;
    for (uint32_t i = 0; i < k.parameter_count; i++) {
        doubles += f->insns[k.first + i].type == vir::Type::F64;
        floats += f->insns[k.first + i].type == vir::Type::F32;
    }
    if ((doubles < 2 && floats < 2) || !finder.find(h, &preheader))
        return false;
    header = h;
    parameter_first = k.first, parameter_count = k.parameter_count;
    latch = exit = VIR_BLOCK_NONE;
    uint32_t latches = 0;
    for (uint32_t i = 0; i < k.predecessor_count; i++) {
        const uint32_t p = f->extra[k.predecessor_first + i];
        if (finder.in_loop[p] == finder.stamp)
            latch = p, latches++;
    }
    if (latches != 1 || latch == h ||
        f->insns[vir::block_terminator(f, latch)].op != vir::Op::Br)
        return false;
    /* the block it leaves to, when that is one, entered from the loop alone */
    uint32_t leaves = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &out = f->blocks[b];
        uint32_t from = 0;
        if (finder.in_loop[b] == finder.stamp)
            continue;
        for (uint32_t i = 0; i < out.predecessor_count; i++)
            from += finder.in_loop[f->extra[out.predecessor_first + i]] ==
                    finder.stamp;
        leaves += from != 0;
        if (from && from == out.predecessor_count &&
            !(out.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
            exit = b;
    }
    if (leaves != 1)
        exit = VIR_BLOCK_NONE;
    uses_count(finder);

    const vir::Block &last = f->blocks[latch];
    end = first = vir::block_terminator(f, latch);
    while (first > last.first + last.parameter_count &&
           !is_boundary(f->insns[first - 1]) && end - first < REGION_MAX)
        first--;
    loop_first = k.first;
    return end - first >= 2;
}

/* what the pairs of all starts gain together, NOT_MADE: one of them is not a group */
int Slp::carried_gain()
{
    if (!starts_build(0, start_count))
        return NOT_MADE;
    for (uint32_t s = 0; s < start_count; s++) {
        const uint32_t g = group(starts[s].lanes[0]);
        if (g == NONE || groups[g].lanes != starts[s].lanes)
            return NOT_MADE;
    }
    int sum = 0;
    for (uint32_t g = 0; g < group_count; g++)
        sum += gain(groups[g]);
    return sum;
}

/* the pairs of the loop's parameters, one after the other as they gain */
bool Slp::carried_find()
{
    const uint32_t passed = f->insns[vir::block_terminator(f, latch)].c;
    std::array<bool, PARAMETERS_MAX> paired = {};
    int most = 0;

    start_count = carried_count = 0;
    pairs_grow = true;
    for (uint32_t i = 0; i < parameter_count; i++)
        for (uint32_t j = i + 1; j < parameter_count && !paired[i]; j++) {
            const vir::Type lane = f->insns[parameter_first + i].type;
            if (paired[j] || !is_float(lane) ||
                f->insns[parameter_first + j].type != lane)
                continue;
            /* (either may be the lower one) */
            Carried best;
            Start start;
            for (const auto &[low, high] :
                 std::array<std::array<uint32_t, 2>, 2>{{{i, j}, {j, i}}}) {
                const Lanes next = {f->extra[passed + low],
                                    f->extra[passed + high]};
                uint8_t negated = 0;
                if (!in_region(next[0]) || !in_region(next[1]) ||
                    next[0] == next[1] ||
                    (!operation_match(next, 2, &negated) &&
                     !are_beside(next, 2)))
                    continue;
                carried[carried_count++] = {
                    .lanes = {parameter_first + low, parameter_first + high}};
                starts[start_count++] = {.lanes = next, .count = 2};
                const int all = carried_gain();
                carried_count--, start_count--;
                if (all <= most)
                    continue;
                most = all;
                best = carried[carried_count], start = starts[start_count];
            }
            if (!start.count)
                continue;
            carried[carried_count++] = best, starts[start_count++] = start;
            paired[i] = paired[j] = true;
        }
    pairs_grow = false;
    /* those that lose go, or that the loop reads one of, and what was made of them */
    while (carried_count) {
        const bool are_made = carried_gain() != NOT_MADE;
        starts_judge();
        uint32_t kept = 0;
        for (uint32_t s = 0; s < carried_count; s++) {
            const Carried pair = carried[s];
            if (!are_made || starts[s].loses ||
                inside[pair.lanes[0] - parameter_first] != pair.read[0] ||
                inside[pair.lanes[1] - parameter_first] != pair.read[1])
                continue;
            starts[kept] = starts[s];
            carried[kept++] = pair;
        }
        if (kept == carried_count)
            return place(nullptr);
        carried_count = start_count = kept;
    }
    return false;
}

/* a `br` to the header with the pairs behind its other arguments */
void Slp::branch_make(vir::Editor *ed, const vir::Insn &branch, bool is_latch,
                      uint32_t at)
{
    const LaneBuilder make = {.ed = ed, .at = at, .goes_round = true};
    const uint32_t from = parameter_first;
    std::array<uint32_t, PARAMETERS_MAX> passed = {};
    uint32_t count = 0;

    for (uint32_t i = 0; i < parameter_count; i++) {
        bool stays = true;
        for (uint32_t s = 0; s < carried_count; s++)
            stays = stays && carried[s].lanes[0] != from + i &&
                    carried[s].lanes[1] != from + i;
        if (stays)
            passed[count++] = ed->resolve(f->extra[branch.c + i]);
    }
    for (uint32_t s = 0; s < carried_count; s++) {
        if (is_latch) {
            passed[count++] = groups[group(starts[s].lanes[0])].value;
            continue;
        }
        const uint32_t x = f->extra[branch.c + carried[s].lanes[0] - from],
                       y = f->extra[branch.c + carried[s].lanes[1] - from];
        const vir::Type type = vector_type(f->insns[x].type);
        passed[count++] = make.pair(ed->resolve(x), ed->resolve(y), type);
    }
    make.insn(branch.op, branch.type, branch.a, branch.b,
              vir::extra_add(f, passed.data(), count), branch.flags);
}

/* the parameters, what is passed for them and the latch's region written again */
bool Slp::carried_make(vir::PassContext *ctx)
{
    vir::Editor ed(f);
    const vir::Block front = f->blocks[preheader], top = f->blocks[header],
                     round = f->blocks[latch];
    const uint32_t enter = vir::block_terminator(f, preheader),
                   again = vir::block_terminator(f, latch);

    /* the parameters' variables have no value of their own any more */
    for (auto &record : common::vspan(f->debug_values, f->debug_value_count))
        for (uint32_t s = 0; s < carried_count; s++)
            if (record.value == carried[s].lanes[0] ||
                record.value == carried[s].lanes[1])
                record.value = 0;

    ed.block_restart(preheader);
    for (uint32_t v = front.first; v < enter; v++)
        ed.copy(v);
    const vir::Insn entering = f->insns[enter];
    branch_make(&ed, entering, false, enter);

    ed.block_restart(header);
    for (uint32_t v = top.first; v < top.first + top.insn_count; v++) {
        if (v == parameter_first + parameter_count)
            for (uint32_t s = 0; s < carried_count; s++) {
                const uint32_t low = carried[s].lanes[0];
                carried[s].parameter = ed.insert(
                    vir::Insn{.op = vir::Op::Bparam,
                              .type = vector_type(f->insns[low].type)},
                    low);
            }
        bool stays = true;
        for (uint32_t s = 0; s < carried_count; s++)
            stays =
                stays && v != carried[s].lanes[0] && v != carried[s].lanes[1];
        if (stays)
            ed.copy(v);
    }

    ed.block_restart(latch);
    for (uint32_t v = round.first; v < first; v++)
        ed.copy(v);
    place(&ed);
    const vir::Insn closing = f->insns[again];
    branch_make(&ed, closing, true, again);

    if (exit != VIR_BLOCK_NONE) {
        const vir::Block out = f->blocks[exit];
        ed.block_restart(exit);
        for (uint32_t v = out.first; v < out.first + out.insn_count; v++) {
            if (v == out.first + out.parameter_count)
                for (uint32_t s = 0; s < carried_count; s++)
                    for (uint32_t i = 0; i < 2; i++) {
                        const uint32_t lane = carried[s].lanes[i];
                        const LaneBuilder make = {.ed = &ed, .at = v};
                        ed.replace(lane, make.insn(vir::Op::Vextract,
                                                   f->insns[lane].type,
                                                   carried[s].parameter, i));
                    }
            ed.copy(v);
        }
    }
    ctx->changes += carried_count;
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}
} // namespace

namespace
{

/* counts the uses of f's values for slp */
uint32_t *slp_begin(Slp *slp, vir::Function *f)
{
    auto *uses =
        static_cast<uint32_t *>(calloc(f->insn_count, sizeof(uint32_t)));
    if (!uses)
        return nullptr;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        while (const uint32_t *o = vir::operand_iterator_next(&it))
            uses[*o]++;
    }
    slp->uses = uses;
    slp->escaped = vir::alias::slots_escaping(f);
    return uses;
}

/* sets slp to the region from its first to its end; false: too many accesses */
bool region_begin(Slp *slp)
{
    const uint32_t count = slp->end - slp->first;
    slp->group_count = slp->carried_count = 0;
    std::fill(slp->group_of, slp->group_of + count, NONE);
    std::fill(slp->in_lanes, slp->in_lanes + count, 0);
    return slp->accesses_find();
}

/* pairs what one loop carries */
bool loop_run(Slp *slp, vir::PassContext *ctx)
{
    vir::Function *f = slp->f;
    if (!f->has_loops || !vir::dominators_build(f))
        return false;
    common::AutoFree in_loop = static_cast<uint32_t *>(
        calloc(size_t{f->block_count} * 2, sizeof(uint32_t)));
    common::AutoFree uses = slp_begin(slp, f);
    if (!uses || !in_loop)
        return false;
    LoopFinder finder = {
        .f = f, .in_loop = in_loop, .queue = in_loop + f->block_count};
    for (uint32_t h = f->block_count; h-- > 1;)
        if (slp->loop_find(finder, h) && region_begin(slp) &&
            slp->carried_find())
            return slp->carried_make(ctx);
    return false;
}

/* the regions of every block */
bool blocks_run(Slp *slp, vir::PassContext *ctx)
{
    vir::Function *f = slp->f;
    const uint32_t block_count = f->block_count;
    common::AutoFree uses = slp_begin(slp, f);
    common::AutoFree loop_first =
        static_cast<uint32_t *>(calloc(block_count, sizeof(uint32_t)));
    if (!uses || !loop_first)
        return false;
    loops_note(f, loop_first);
    vir::Editor ed(f);
    bool changed = false, chained = false;
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;
        uint32_t copied = old.first;
        bool rebuilt = false;

        for (uint32_t v = old.first + old.parameter_count; v < end;) {
            uint32_t to = v;
            while (to < end && !is_boundary(f->insns[to]) &&
                   to - v < REGION_MAX)
                to++;
            slp->first = v, slp->end = to, slp->loop_first = loop_first[b];
            v = to + (to == v);
            if (slp->end - slp->first < 4)
                continue;
            if (!region_begin(slp))
                continue;
            slp->block = b, slp->chain = {};
            slp->starts_find();
            if (!slp->start_count || !slp->choose())
                continue;
            if (!rebuilt)
                ed.block_restart(b);
            rebuilt = changed = true;
            for (; copied < slp->first; copied++)
                ed.copy(copied);
            slp->place(&ed);
            copied = to;
            ctx->changes += slp->group_count;
            if (slp->chain_is_made()) {
                slp->chain_end(&ed);
                copied = end;
                chained = true;
            }
        }
        for (; rebuilt && copied < end; copied++)
            ed.copy(copied);
    }
    if (!changed || !ed.finish())
        return false;
    if (chained)
        vir::join_blocks_run(f, ctx);
    vir::dead_values_remove(f);
    return true;
}

} // namespace

bool slp_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!vir::target_traits(f).slp || ctx->no_vectors ||
        (f->flags & vir::VirFunctionFlagFenv) || !vir::cfg_build(f))
        return false;
    common::AutoFree words = static_cast<uint32_t *>(
        malloc(size_t{3} * REGION_MAX * sizeof(uint32_t)));
    common::AutoFree state = static_cast<uint8_t *>(malloc(REGION_MAX));
    common::AutoFree groups =
        static_cast<Group *>(malloc(GROUPS_MAX * sizeof(Group)));
    common::AutoFree slp = static_cast<Slp *>(malloc(sizeof(Slp)));
    if (!words || !state || !groups || !slp)
        return false;
    *slp = Slp{.f = f,
               .groups = groups,
               .group_of = words,
               .in_lanes = words + REGION_MAX,
               .access_of = words + size_t{2} * REGION_MAX,
               .state = state,
               .aligned_accesses = ctx->aligned_accesses};
    bool changed = false;
    for (uint32_t i = 0; i < LOOPS_MAX && loop_run(slp, ctx); i++) {
        changed = true;
        if (!vir::cfg_build(f))
            return true;
    }
    return blocks_run(slp, ctx) || changed;
}

} // namespace vir
