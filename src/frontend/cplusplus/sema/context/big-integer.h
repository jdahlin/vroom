/*
 * big-integer.h: the pool of the integers wider than 128 bits
 * ([ext:clang_bit_int]) that a ConstantValue of such a type is an index of.
 */
#pragma once

#include <stdint.h>

namespace cplusplus::sema
{

/* the numbers constants have, each once: 0 is the first, so that a value of
   a wide type is zero where its low word is, and 1 the second, so that what
   counts by one needs to know no more */
class BigIntegers
{
  public:
    BigIntegers()
    {
        starts.append(0);
        (void)intern(common::BigInteger());
        (void)intern(common::BigInteger::of(1, false));
    }
    uint32_t intern(const common::BigInteger &value);
    common::BigInteger operator[](uint64_t i) const
    {
        return common::BigInteger::of_limbs(limbs_of(static_cast<uint32_t>(i)),
                                            true);
    }

  private:
    CheckedSpan<const uint32_t> limbs_of(uint32_t i) const
    {
        return {limbs.data() + starts[i], starts[i + 1] - starts[i]};
    }
    OwnedArray<uint32_t> limbs;
    /* where each number's limbs start, and the last one's end */
    OwnedArray<uint32_t> starts;
    HashIndex slots;
};

} // namespace cplusplus::sema
