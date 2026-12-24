/* the random numbers of the suites that make their own inputs: the same for the same state on every host */
#pragma once
#include <stddef.h>

namespace vtest_suite
{

struct Random {
    unsigned long long state = 0;
    unsigned long long next()
    {
        state += 0x9e3779b97f4a7c15ULL;
        unsigned long long z = state;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    size_t below(size_t n)
    {
        if (!n)
            return 0;
        return static_cast<size_t>(next() % n);
    }
};

} // namespace vtest_suite
