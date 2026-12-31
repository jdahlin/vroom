/*
 * The numbers for which a comparison with a constant holds, as one interval of their type.
 */
#ifndef VIR_PASS_INTERVAL_H
#define VIR_PASS_INTERVAL_H

#include <cstdint>
#include "vir/vir.h"

namespace vir
{

/* the numbers low, low + 1, ... of a type, `size` of them, past the largest on from 0; size 0: not one
   interval, or it holds none or all */
struct Interval {
    uint64_t low = 0, size = 0;
};

/* the numbers for which `icmp condition x, k` holds; mask: the type's largest */
inline Interval interval_of(vir::IntCondition condition, uint64_t k,
                            uint64_t mask)
{
    using enum vir::IntCondition;
    /* the smallest number of the order */
    uint64_t least = 0;
    if (condition >= Slt && condition <= Sge)
        least = mask / 2 + 1;
    Interval interval = {};

    switch (condition) {
    case Eq:
        interval = {.low = k, .size = 1};
        break;
    case Ne:
        interval = {.low = k + 1, .size = mask};
        break;
    case Slt:
    case Ult:
        interval = {.low = least, .size = k - least};
        break;
    case Sle:
    case Ule:
        interval = {.low = least, .size = k + 1 - least};
        break;
    case Sgt:
    case Ugt:
        interval = {.low = k + 1, .size = least - (k + 1)};
        break;
    case Sge:
    case Uge:
        interval = {.low = k, .size = least - k};
        break;
    }
    interval.low &= mask;
    interval.size &= mask;
    return interval;
}

/* every number of a is one of b's */
inline bool interval_is_within(Interval a, Interval b, uint64_t mask)
{
    const uint64_t from = (a.low - b.low) & mask;

    return a.size && from < b.size && a.size <= b.size - from;
}

} // namespace vir

#endif
