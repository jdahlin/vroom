/*
 * big-integer.cpp: BigInteger over common/bigint.h.
 */
module;

#include "common/bigint.h"
#include <algorithm>
#include <array>
#include <bit>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* ---- its limbs ---- */

static uint32_t sign_limb(bool negative)
{
    if (negative)
        return UINT32_MAX;
    return 0;
}

void BigInteger::trim()
{
    uint32_t count = digits.size();
    while (count) {
        uint32_t last = digits[count - 1];
        bool below = count > 1 && digits[count - 2] >> 31;
        if (last != sign_limb(below))
            break;
        count--;
    }
    digits.resize(count);
}

BigInteger BigInteger::of_limbs(CheckedSpan<const uint32_t> limbs,
                                bool is_signed)
{
    BigInteger made;
    for (uint32_t limb : limbs)
        made.digits.append(limb);
    if (!is_signed)
        made.digits.append(0);
    made.trim();
    return made;
}

BigInteger BigInteger::of(common::Int128 value, bool is_signed)
{
    auto bits = static_cast<common::UInt128>(value);
    std::array<uint32_t, 4> limbs{};
    for (uint32_t &limb : limbs) {
        limb = static_cast<uint32_t>(bits);
        bits >>= 32;
    }
    return of_limbs({limbs.data(), limbs.size()}, is_signed);
}

BigInteger BigInteger::of_bytes(const uint8_t *bytes, unsigned bits,
                                bool is_signed)
{
    BigInteger made;
    for (unsigned at = 0; at < bits; at += 32) {
        uint32_t limb = 0;
        memcpy(&limb, bytes + at / 8, std::min(4U, (bits - at + 7) / 8));
        made.digits.append(limb);
    }
    if (!is_signed)
        made.digits.append(0);
    made.trim();
    return made.wrapped(bits, is_signed);
}

BigInteger BigInteger::power_of_two(uint64_t n)
{
    return of(1, false).shifted_left(n);
}

BigInteger BigInteger::copy() const
{
    return of_limbs(limbs(), true);
}

bool BigInteger::is_negative() const
{
    return !digits.empty() && digits[digits.size() - 1] >> 31;
}

uint32_t BigInteger::limb(size_t i) const
{
    if (i < digits.size())
        return digits[i];
    return sign_limb(is_negative());
}

void BigInteger::write(uint8_t *bytes, size_t size) const
{
    for (size_t at = 0; at < size; at += 4) {
        uint32_t held = limb(at / 4);
        memcpy(bytes + at, &held, std::min(size - at, size_t{4}));
    }
}

uint64_t BigInteger::bits() const
{
    uint32_t sign = sign_limb(is_negative());
    for (uint32_t i = digits.size(); i--;)
        if (uint32_t held = digits[i] ^ sign)
            return uint64_t{i} * 32 + 32 -
                   static_cast<unsigned>(std::countl_zero(held));
    return 0;
}

bool BigInteger::fits(uint64_t width, bool is_signed) const
{
    if (!is_signed)
        return !is_negative() && bits() <= width;
    return bits() < width;
}

BigInteger BigInteger::wrapped(uint64_t width, bool is_signed) const
{
    BigInteger made;
    if (fits(width, is_signed))
        return copy();
    auto count = static_cast<uint32_t>((width + 31) / 32);
    for (uint32_t i = 0; i < count; i++)
        made.digits.append(limb(i));
    if (!is_signed)
        made.digits.append(0);
    common::vbi_norm(made.digits.data(), made.digits.size(),
                     static_cast<unsigned>(width), is_signed);
    made.trim();
    return made;
}

common::Int128 BigInteger::saturated() const
{
    constexpr common::UInt128 lowest = common::UInt128{1} << 127;
    if (!fits(128, true) && is_negative())
        return static_cast<common::Int128>(lowest);
    if (!fits(128, true))
        return static_cast<common::Int128>(lowest - 1);
    return static_cast<common::Int128>(common::UInt128{word(1)} << 64 |
                                       word(0));
}

/* ---- its operations, of as many limbs as their result needs ---- */

static OwnedArray<uint32_t> extended(const BigInteger &a, uint32_t count)
{
    OwnedArray<uint32_t> made;
    for (uint32_t i = 0; i < count; i++)
        made.append(a.limb(i));
    return made;
}

static uint32_t longer(const BigInteger &a, const BigInteger &b)
{
    return std::max(a.limbs().size(), b.limbs().size());
}

int BigInteger::compare(const BigInteger &with) const
{
    if (is_negative() != with.is_negative()) {
        if (is_negative())
            return -1;
        return 1;
    }
    uint32_t count = longer(*this, with);
    OwnedArray<uint32_t> a = extended(*this, count);
    OwnedArray<uint32_t> b = extended(with, count);
    return common::vbi_cmp(a.data(), b.data(), count);
}

BigInteger BigInteger::plus(const BigInteger &b) const
{
    uint32_t count = longer(*this, b) + 1;
    BigInteger made;
    made.digits = extended(*this, count);
    OwnedArray<uint32_t> other = extended(b, count);
    common::vbi_add(made.digits.data(), made.digits.data(), other.data(),
                    count);
    made.trim();
    return made;
}

BigInteger BigInteger::negated() const
{
    uint32_t count = digits.size() + 1;
    BigInteger made;
    made.digits = extended(*this, count);
    common::vbi_neg(made.digits.data(), made.digits.data(), count);
    made.trim();
    return made;
}

BigInteger BigInteger::minus(const BigInteger &b) const
{
    return plus(b.negated());
}

BigInteger BigInteger::magnitude() const
{
    if (is_negative())
        return negated();
    return copy();
}

BigInteger BigInteger::times(const BigInteger &b) const
{
    uint32_t count = digits.size() + b.digits.size() + 1;
    OwnedArray<uint32_t> x = extended(*this, count);
    OwnedArray<uint32_t> y = extended(b, count);
    BigInteger made;
    made.digits.resize_zeroed(count);
    common::vbi_mul(made.digits.data(), x.data(), y.data(), count);
    made.trim();
    return made;
}

BigInteger BigInteger::divided(const BigInteger &b, bool remainder) const
{
    BigInteger x = magnitude();
    BigInteger y = b.magnitude();
    uint32_t count = longer(x, y);
    OwnedArray<uint32_t> a = extended(x, count);
    OwnedArray<uint32_t> by = extended(y, count);
    BigInteger quotient, left;
    OwnedArray<uint32_t> divisor;
    quotient.digits.resize_zeroed(count);
    left.digits.resize_zeroed(count + 1);
    divisor.resize_zeroed(count + 1);
    common::vbi_div(quotient.digits.data(), left.digits.data(), a.data(),
                    by.data(), count, divisor.data());
    left.trim();
    /* (the quotient of two magnitudes: its top bit is no sign) */
    quotient.digits.append(0);
    quotient.trim();
    if (remainder && is_negative())
        return left.negated();
    if (remainder)
        return left;
    if (is_negative() != b.is_negative())
        return quotient.negated();
    return quotient;
}

BigInteger BigInteger::combined(BinaryOperator op, const BigInteger &b) const
{
    uint32_t count = longer(*this, b);
    BigInteger made;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t x = limb(i);
        uint32_t y = b.limb(i);
        if (op == BinaryOperator::BitAnd)
            x &= y;
        else if (op == BinaryOperator::BitOr)
            x |= y;
        else
            x ^= y;
        made.digits.append(x);
    }
    made.trim();
    return made;
}

BigInteger BigInteger::complement() const
{
    BigInteger made;
    made.digits.append(limb(0) ^ UINT32_MAX);
    for (uint32_t i = 1; i < digits.size(); i++)
        made.digits.append(digits[i] ^ UINT32_MAX);
    made.trim();
    return made;
}

BigInteger BigInteger::shifted_left(uint64_t n) const
{
    if (is_zero())
        return {};
    uint32_t count = digits.size() + static_cast<uint32_t>(n / 32) + 1;
    OwnedArray<uint32_t> x = extended(*this, count);
    BigInteger made;
    made.digits.resize_zeroed(count);
    common::vbi_shift(made.digits.data(), x.data(), count, n, false, false);
    made.trim();
    return made;
}

BigInteger BigInteger::shifted_right(uint64_t n) const
{
    BigInteger made;
    if (is_zero())
        return made;
    made.digits.resize_zeroed(digits.size());
    common::vbi_shift(made.digits.data(), digits.data(), digits.size(), n, true,
                      is_negative());
    made.trim();
    return made;
}

/* ---- floating-point values ---- */

/* [conv.fpint]/2, rounded once to `fraction` bits: of a longer number the 113
   or more leading bits, the last one saying whether any after it is set, are
   rounded as a number of their own */
common::UInt128 BigInteger::to_binary128(int fraction) const
{
    BigInteger whole = magnitude();
    uint64_t length = whole.bits();
    uint64_t dropped = 0;
    if (length > 126)
        dropped = length - 126;
    BigInteger leading = whole.shifted_right(dropped);
    if (leading.shifted_left(dropped).compare(whole) != 0)
        leading = leading.combined(BinaryOperator::BitOr, of(1, false));
    common::UInt128 made = common::softfloat_of_integer_with_precision(
        leading.saturated(), false, fraction);
    if (made) {
        uint64_t exponent = static_cast<uint64_t>(made >> 112) + dropped;
        if (exponent >= 0x7fff)
            made = common::UInt128{0x7fff} << 112;
        else
            made += common::UInt128{dropped} << 112;
    }
    if (is_negative())
        made |= common::UInt128{1} << 127;
    return made;
}

BigInteger BigInteger::of_binary128(common::UInt128 value)
{
    int exponent = static_cast<int>(value >> 112 & 0x7fff) - 16383;
    if (exponent < 0)
        return {};
    common::UInt128 point = common::UInt128{1} << 112;
    BigInteger made =
        of(static_cast<common::Int128>((value & (point - 1)) | point), false);
    if (exponent < 112)
        made = made.shifted_right(static_cast<uint64_t>(112 - exponent));
    else
        made = made.shifted_left(static_cast<uint64_t>(exponent - 112));
    if (value >> 127)
        return made.negated();
    return made;
}

/* nine digits at a time, from the last */
void BigInteger::append_decimal(OwnedBuffer &out) const
{
    constexpr uint32_t billion = 1000000000;
    BigInteger rest = magnitude();
    OwnedArray<uint32_t> groups;
    uint32_t top = rest.digits.size();
    while (top) {
        uint64_t left = 0;
        for (uint32_t i = top; i--;) {
            left = left << 32 | rest.digits[i];
            rest.digits[i] = static_cast<uint32_t>(left / billion);
            left %= billion;
        }
        groups.append(static_cast<uint32_t>(left));
        while (top && !rest.digits[top - 1])
            top--;
    }
    if (is_negative())
        common::buffer_append(out.get(), "-", 1);
    if (groups.empty())
        common::buffer_append(out.get(), "0", 1);
    for (uint32_t i = groups.size(); i--;) {
        std::array<char, 9> text{};
        uint32_t group = groups[i];
        for (size_t k = text.size(); k--;) {
            text[k] = static_cast<char>('0' + group % 10);
            group /= 10;
        }
        size_t skipped = 0;
        if (i + 1 == groups.size())
            while (skipped < 8 && text[skipped] == '0')
                skipped++;
        common::buffer_append(out.get(), text.data() + skipped,
                              text.size() - skipped);
    }
}

/* ---- the pool ---- */

uint32_t BigIntegers::intern(const BigInteger &value)
{
    HackTypeLock hack;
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
