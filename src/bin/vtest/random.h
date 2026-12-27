/* the random numbers of the suites that make their own inputs: the same for the same state on every host */
#pragma once
#include "common/hash.h"
#include <stddef.h>

namespace vtest_suite
{

struct Random {
    uint64_t state = 0;
    unsigned long long next()
    {
        return common::splitmix64(&state);
    }
    size_t below(size_t n)
    {
        if (!n)
            return 0;
        return static_cast<size_t>(next() % n);
    }
};

} // namespace vtest_suite
