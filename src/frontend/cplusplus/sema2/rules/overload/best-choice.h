/*
 * best-choice.h: the one candidate better than every other, by an
 * ordering of the caller's: [over.match.best]/3 (viable functions) and
 * [temp.class.spec.match]/1 (matching partial specializations) choose
 * alike, by different orderings.
 */
#pragma once

#include "../../context/analysed.h"
#include "frontend/cplusplus/optional.h"

#include <cstdint>

namespace cplusplus::sema2
{

/* the best candidate (none: there is none) and whether it is better than
   each other one */
struct BestChoice {
    Optional<uint32_t> best;
    bool unique = false;
};

/* `order`: candidate(i), whether i takes part; better(a, b), Analysed<bool>,
   whether a is better than b (a strict order, not total).  The one left
   after each is compared with the best so far is the only one that can
   be better than all the others: it is then compared with each of them */
template <class Order>
Analysed<BestChoice> best_choice(Order &order, uint32_t count)
{
    BestChoice choice;
    for (uint32_t i = 0; i < count; i++) {
        if (!order.candidate(i))
            continue;
        if (!choice.best) {
            choice.best = i;
            continue;
        }
        Analysed<bool> better = order.better(i, *choice.best);
        if (!better)
            return better.failure();
        if (*better)
            choice.best = i;
    }
    if (!choice.best)
        return choice;
    choice.unique = true;
    for (uint32_t i = 0; i < count; i++) {
        if (i == *choice.best || !order.candidate(i))
            continue;
        Analysed<bool> better = order.better(*choice.best, i);
        if (!better)
            return better.failure();
        choice.unique = choice.unique && *better;
    }
    return choice;
}

} // namespace cplusplus::sema2
