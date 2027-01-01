/*
 * big-integer.cpp: the pool of wide integers (big-integer.h).
 */
module;

#include <algorithm>
#include <stdint.h>
#include "common/big-integer.h"

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

uint32_t BigIntegers::intern(const common::BigInteger &value)
{
    CheckedSpan<const uint32_t> given = value.limbs();
    uint64_t hash = given.size();
    for (uint32_t limb : given)
        hash = common::hash_combine(hash, limb);
    auto [at, added] = slots.try_emplace(
        static_cast<uint32_t>(hash), starts.size() - 1, [&](uint32_t i) {
            CheckedSpan<const uint32_t> kept = limbs_of(i);
            return std::equal(kept.begin(), kept.end(), given.begin(),
                              given.end());
        });
    if (added) {
        for (uint32_t limb : given)
            limbs.append(limb);
        starts.append(limbs.size());
    }
    return at;
}

} // namespace cplusplus::sema
} // extern "C++"
