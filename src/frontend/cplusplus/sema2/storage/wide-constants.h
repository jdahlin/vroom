/*
 * wide-constants.h: the constants of two words that records keep
 * (model/constant-value.h), each value once: a record holds the index, so
 * that equal values are equal records ([temp.type]/2).
 */
#pragma once

#include "common/hash.h"
#include "../model/constant-value.h"
#include "frontend/cplusplus/hash-table.h"

namespace cplusplus::sema2
{

class WideConstants
{
  public:
    uint32_t intern(ConstantValue value)
    {
        auto [at, added] =
            slots.try_emplace(hash(value), values.size(),
                              [&](uint32_t i) { return values[i] == value; });
        if (added)
            values.append(value);
        return at;
    }
    ConstantValue operator[](uint64_t i) const
    {
        return values[static_cast<uint32_t>(i)];
    }

  private:
    static uint32_t hash(ConstantValue value)
    {
        return static_cast<uint32_t>(common::hash_combine(
            common::hash_combine(0, value.high), value.low));
    }
    OwnedArray<ConstantValue> values;
    HashIndex slots;
};

} // namespace cplusplus::sema2
