/*
 * slp-internal.h: what the parts of slp (../slp.cpp, which says what it does) share: groups, what a graph starts from,
 * and the state of the block that is looked at.
 */
#ifndef VIR_PASS_SLP_INTERNAL_H
#define VIR_PASS_SLP_INTERNAL_H

#include <array>

#include "../accessed-bytes.h"
#include "../halves.h"
#include "../natural-loop.h"
#include "vir/alias.h"
#include "vir/byte-shuffle.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"

namespace vir::slp
{

inline constexpr uint32_t LANES_MAX = 4, GROUPS_MAX = 512, STARTS_MAX = 64,
                          REGION_MAX = 4096, ACCESSES_MAX = 512,
                          ROOTS_MAX = 128, DEPTH_MAX = 24, SCORE_DEPTH = 2,
                          PARAMETERS_MAX = 32, LOOPS_MAX = 16;
inline constexpr uint32_t NONE = ~uint32_t{0}, NOT_ALIKE = NONE - 1;
/* what a graph has to save: the move out of the upper lane of a sum's term is on the way to the
   result, where the scalar was there at once */
inline constexpr uint32_t TERMS_MAX = 128;
inline constexpr int GAIN_LEAST = 1, GAIN_LEAST_SUM = 3, GAIN_LEAST_REDUCED = 4,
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

inline vir::Type vector_type(vir::Type lane)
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

inline bool is_float(vir::Type lane)
{
    return lane == vir::Type::F64 || lane == vir::Type::F32;
}

inline bool is_shift(vir::Op op)
{
    return op == vir::Op::Shl || op == vir::Op::Lshr || op == vir::Op::Ashr;
}

inline bool is_unary(vir::Op op)
{
    return op == vir::Op::Fneg || op == vir::Op::Fabs || op == vir::Op::Fsqrt;
}

/* a and b may change places (an fma's: its factors) */
inline bool commutes(vir::Op op)
{
    return op == vir::Op::Fadd || op == vir::Op::Fmul || op == vir::Op::Fma ||
           op == vir::Op::Add || op == vir::Op::Mul || op == vir::Op::And ||
           op == vir::Op::Or || op == vir::Op::Xor;
}

/* the lower two lanes of four */
inline bool is_half(vir::Type lane, uint32_t count)
{
    return count * vir::type_size(lane) == 8;
}

/* whether op is done lane by lane on vectors of `lane` */
inline bool has_lanes(vir::Op op, vir::Type lane)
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

inline bool are_opposite(vir::Op x, vir::Op y)
{
    return (x == vir::Op::Fadd && y == vir::Op::Fsub) ||
           (x == vir::Op::Fsub && y == vir::Op::Fadd);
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
        const vir::Insn &low = ed->f->insns[v];
        if (!goes_round && low.op == vir::Op::Vextract && !low.b &&
            vir::target_traits(ed->f).scalars_are_lanes)
            return as(low.a, type);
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
    uint32_t header = 0, preheader = 0, latch = 0, exit = vir::BLOCK_NONE;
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

/* v ends a region: a call, an atomic, a volatile access, anything that is more than its value */
inline bool is_boundary(const vir::Insn &in)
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

} // namespace vir::slp

#endif
