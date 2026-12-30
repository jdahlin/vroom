/*
 * choice.cpp: which starts are made: what hangs together gains, or the weakest of it is given up.
 */
#include <algorithm>

#include "slp-internal.h"

namespace vir::slp
{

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

} // namespace vir::slp
