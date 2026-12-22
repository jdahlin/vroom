/*
 * wide-constants.h: the constants of two words that records keep
 * (model/constant-value.h), each value once: a record holds the index, so
 * that equal values are equal records ([temp.type]/2).  Open addressing,
 * as TypeInterner.
 */
#pragma once

#include "../model/constant-value.h"
#include "frontend/cplusplus/owned.h"

namespace cplusplus::sema2
{

class WideConstants
{
  public:
    uint32_t intern(ConstantValue value)
    {
        if ((values.size() + 1) * 4 > slots.size() * 3)
            grow();
        uint32_t mask = slots.size() - 1;
        for (uint32_t at = hash(value) & mask;; at = (at + 1) & mask) {
            if (!slots[at]) {
                values.append(value);
                slots[at] = values.size();
                return values.size() - 1;
            }
            if (values[slots[at] - 1] == value)
                return slots[at] - 1;
        }
    }
    ConstantValue operator[](uint64_t i) const
    {
        return values[static_cast<uint32_t>(i)];
    }

  private:
    static uint32_t hash(ConstantValue value)
    {
        uint64_t key = (value.low ^ value.high * 0xff51afd7ed558ccdULL) *
                       0x9e3779b97f4a7c15ULL;
        return static_cast<uint32_t>(key >> 32);
    }
    void grow()
    {
        uint32_t room = 16;
        if (!slots.empty())
            room = slots.size() * 2;
        slots = OwnedArray<uint32_t>();
        slots.resize_zeroed(room);
        for (uint32_t i = 0; i < values.size(); i++) {
            uint32_t at = hash(values[i]) & (room - 1);
            while (slots[at])
                at = (at + 1) & (room - 1);
            slots[at] = i + 1;
        }
    }
    OwnedArray<ConstantValue> values;
    /* 1 more than the value's index; 0: empty */
    OwnedArray<uint32_t> slots;
};

} // namespace cplusplus::sema2
