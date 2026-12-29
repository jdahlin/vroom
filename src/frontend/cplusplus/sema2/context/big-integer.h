/*
 * big-integer.h: the values of integers wider than 128 bits
 * ([ext:clang_bit_int]), each a mathematical integer whatever its type, and
 * the pool that a ConstantValue of such a type is an index of.
 */
#pragma once

#include <stdint.h>

#include "common/int128.h"
#include "frontend/cplusplus/cplusplus.h"
#include "frontend/cplusplus/hash-table.h"
#include "frontend/cplusplus/owned.h"
#include "../model/expression.h"

namespace cplusplus::sema2
{

/* a number of any size: limbs of 32 bits in two's complement, the least
   significant first, no more than say its value and its sign */
class BigInteger
{
  public:
    /* 0 */
    BigInteger() = default;
    static BigInteger of(common::Int128 value, bool is_signed);
    static BigInteger of_limbs(CheckedSpan<const uint32_t> limbs,
                               bool is_signed);
    /* `count` low bits of the object at `bytes`, of an integer type */
    static BigInteger of_bytes(const uint8_t *bytes, unsigned bits,
                               bool is_signed);
    /* 1 << n */
    static BigInteger power_of_two(uint64_t n);
    BigInteger copy() const;

    CheckedSpan<const uint32_t> limbs() const
    {
        return {digits.data(), digits.size()};
    }
    /* the limb `i`, the sign's past the last */
    uint32_t limb(size_t i) const;
    uint64_t word(size_t i) const
    {
        return uint64_t{limb(2 * i + 1)} << 32 | limb(2 * i);
    }
    /* `size` bytes of it, extended with its sign */
    void write(uint8_t *bytes, size_t size) const;
    bool is_negative() const;
    bool is_zero() const
    {
        return digits.empty();
    }
    /* how many bits its value has, without a sign: 0's none; of a negative
       number, its complement's */
    uint64_t bits() const;
    bool fits(uint64_t width, bool is_signed) const;
    /* the value congruent to it in a type of `width` bits */
    BigInteger wrapped(uint64_t width, bool is_signed) const;
    /* the nearest that 128 bits hold */
    common::Int128 saturated() const;

    int compare(const BigInteger &with) const;
    BigInteger plus(const BigInteger &b) const;
    BigInteger minus(const BigInteger &b) const;
    BigInteger times(const BigInteger &b) const;
    /* [expr.mul]/4: truncated towards zero; `b` is not zero */
    BigInteger divided(const BigInteger &b, bool remainder) const;
    /* the bit operations of & | ^ */
    BigInteger combined(BinaryOperator op, const BigInteger &b) const;
    BigInteger shifted_left(uint64_t n) const;
    BigInteger shifted_right(uint64_t n) const;
    BigInteger negated() const;
    BigInteger complement() const;
    BigInteger magnitude() const;
    /* [conv.fpint]: the nearest binary128 value once `fraction` bits are
       kept, and of one, what is before its point */
    common::UInt128 to_binary128(int fraction) const;
    static BigInteger of_binary128(common::UInt128 value);
    /* its decimal digits, a '-' before a negative one's */
    void append_decimal(OwnedBuffer &out) const;

  private:
    void trim();
    OwnedArray<uint32_t> digits;
};

/* the numbers constants have, each once: 0 is the first, so that a value of
   a wide type is zero where its low word is, and 1 the second, so that what
   counts by one needs to know no more */
class BigIntegers
{
  public:
    BigIntegers()
    {
        starts.append(0);
        (void)intern(BigInteger());
        (void)intern(BigInteger::of(1, false));
    }
    uint32_t intern(const BigInteger &value);
    BigInteger operator[](uint64_t i) const
    {
        return BigInteger::of_limbs(limbs_of(static_cast<uint32_t>(i)), true);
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

} // namespace cplusplus::sema2
