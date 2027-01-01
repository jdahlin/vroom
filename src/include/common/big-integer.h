/* big-integer.h: integers of any size, for the constants of _BitInt and of
   the types wider than 128 bits, and for the exact result of an operation
   that overflows; over the limbs of bigint.h.  constant-arithmetic.h has the
   operations of 128 bits. */
#ifndef VCC_COMMON_BIG_INTEGER_H
#define VCC_COMMON_BIG_INTEGER_H

#include "common/buffer.h"
#include "common/constant-arithmetic.h"
#include "common/int128.h"
#include "common/owned-array.h"
#include <stddef.h>
#include <stdint.h>
#include <string_view>

namespace common
{

/* a number of any size: limbs of 32 bits in two's complement, the least
   significant first, no more than say its value and its sign */
class BigInteger
{
  public:
    /* 0 */
    BigInteger() = default;
    static BigInteger of(Int128 value, bool is_signed);
    static BigInteger of_limbs(CheckedSpan<const uint32_t> limbs,
                               bool is_signed);
    /* `count` low bits of the object at `bytes`, of an integer type */
    static BigInteger of_bytes(const uint8_t *bytes, unsigned bits,
                               bool is_signed);
    /* the digits of an integer literal without its prefix, up to the first
       character that is neither one of `base` nor a ' */
    static BigInteger of_digits(std::string_view digits, unsigned base);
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
    Int128 saturated() const;

    int compare(const BigInteger &with) const;
    BigInteger plus(const BigInteger &b) const;
    BigInteger minus(const BigInteger &b) const;
    BigInteger times(const BigInteger &b) const;
    /* [expr.mul]/4: truncated towards zero; `b` is not zero */
    BigInteger divided(const BigInteger &b, bool remainder) const;
    /* `operation` on it and `b` as on integers of any size: of a shift, `b` is
       a count that no type is too narrow for; of a division, not zero */
    BigInteger operate(IntegerOperation operation, const BigInteger &b) const;
    BigInteger shifted_left(uint64_t n) const;
    BigInteger shifted_right(uint64_t n) const;
    BigInteger negated() const;
    BigInteger complement() const;
    BigInteger magnitude() const;
    /* [conv.fpint]: the nearest value of `format`, as binary128; one beyond
       its range is an infinity.  And of a binary128 value, what is before its
       point */
    UInt128 to_float(FloatFormat format) const;
    bool is_exact_in(FloatFormat format) const;
    static BigInteger of_binary128(UInt128 value);
    /* its decimal digits, a '-' before a negative one's; with `separated` a
       ' before each group of three */
    void append_decimal(Buffer *out, bool separated = false) const;

  private:
    void trim();
    OwnedArray<uint32_t> digits;
};

} // namespace common
#endif
