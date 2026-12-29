/*
 * costs.cpp: what a group gains, in instructions, and which groups hang together.
 */
#include <algorithm>

#include "slp-internal.h"

namespace vir::slp
{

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

} // namespace vir::slp
