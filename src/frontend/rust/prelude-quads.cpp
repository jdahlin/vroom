/*
 * prelude-quads.cpp: what an f128 is calculated with, as Rust text: IEEE 754's
 * binary128 on its bits, to the nearest and the even one of two.  A program
 * and a constant are calculated by the same functions.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

static constexpr std::string_view quads = R"rust(
/* an f128: a sign, 15 bits of exponent, 112 of digits */
const __QUAD_ONE: u128 = 1 << 112;
const __QUAD_SIGN: u128 = 1 << 127;
const __QUAD_INFINITY: u128 = 0x7fff << 112;
const __QUAD_NAN: u128 = 0xffff << 111;
/* a digit that says whether any was lost behind it */
fn __quad_shifted(digits: u128, by: i32) -> u128 {
    if by == 0 { return digits; }
    if by > 127 { return (digits != 0) as u128; }
    digits >> by | (digits << 128 - by != 0) as u128
}
/* x, finite and not 0: its exponent, and its digits with the one in front */
fn __quad_open(x: u128) -> (i32, u128) {
    let digits = x & __QUAD_ONE - 1;
    let exponent = (x >> 112) as i32 & 0x7fff;
    if exponent != 0 { return (exponent, digits | __QUAD_ONE); }
    let shift = __leading_zeros(digits) as i32 - 15;
    (1 - shift, digits << shift)
}
/* the first of the digits is bit 115: three more than are kept */
fn __quad_rounded(sign: u128, exponent: i32, digits: u128) -> u128 {
    if exponent >= 0x7fff { return sign | __QUAD_INFINITY; }
    let mut digits = digits;
    let mut made = 0u128;
    if exponent > 0 { made = ((exponent - 1) as u128) << 112; } else { digits = __quad_shifted(digits, 1 - exponent); }
    made += digits >> 3;
    let rest = digits as u32 & 7;
    if rest > 4 || rest == 4 && made & 1 != 0 { made += 1; }
    sign | made
}
pub fn __quad_add(x: u128, y: u128) -> u128 {
    let (left, right) = (x & !__QUAD_SIGN, y & !__QUAD_SIGN);
    if left > __QUAD_INFINITY { return x | 1 << 111; }
    if right > __QUAD_INFINITY { return y | 1 << 111; }
    let (x, y, left, right) = if left < right { (y, x, right, left) } else { (x, y, left, right) };
    let differ = (x ^ y) & __QUAD_SIGN != 0;
    if left == __QUAD_INFINITY { return if differ && right == left { __QUAD_NAN } else { x }; }
    if right == 0 { return if left == 0 { x & y } else { x }; }
    let sign = x & __QUAD_SIGN;
    let (mut exponent, digits) = __quad_open(left);
    let (low, less) = __quad_open(right);
    let less = __quad_shifted(less << 3, exponent - low);
    let mut made = digits << 3;
    if differ {
        made -= less;
        if made == 0 { return 0; }
        let shift = __leading_zeros(made) as i32 - 12;
        made <<= shift;
        exponent -= shift;
    } else {
        made += less;
        if made >> 116 != 0 { made = __quad_shifted(made, 1); exponent += 1; }
    }
    __quad_rounded(sign, exponent, made)
}
pub fn __quad_subtract(x: u128, y: u128) -> u128 {
    if y & !__QUAD_SIGN > __QUAD_INFINITY { return __quad_add(x, y); }
    __quad_add(x, y ^ __QUAD_SIGN)
}
/* all 256 bits of x * y: the high ones and the low ones */
fn __quad_product(x: u128, y: u128) -> (u128, u128) {
    let (a, b, c, d) = ((x >> 64) as u64 as u128, x as u64 as u128, (y >> 64) as u64 as u128, y as u64 as u128);
    let low = b * d;
    let middle = a * d + (low >> 64) as u64 as u128;
    let cross = b * c + middle as u64 as u128;
    (a * c + (middle >> 64) + (cross >> 64), cross << 64 | low as u64 as u128)
}
/* what x * y and x / y are of a NaN, an infinity or a 0, which one is */
fn __quad_special(x: u128, y: u128, divides: bool) -> u128 {
    let (left, right) = (x & !__QUAD_SIGN, y & !__QUAD_SIGN);
    if left > __QUAD_INFINITY { return x | 1 << 111; }
    if right > __QUAD_INFINITY { return y | 1 << 111; }
    let sign = (x ^ y) & __QUAD_SIGN;
    if divides {
        if left == right { return __QUAD_NAN; }
        if left == __QUAD_INFINITY || right == 0 { return sign | __QUAD_INFINITY; }
        return sign;
    }
    if left != __QUAD_INFINITY && right != __QUAD_INFINITY { return sign; }
    if left == 0 || right == 0 { __QUAD_NAN } else { sign | __QUAD_INFINITY }
}
fn __quad_is_special(x: u128) -> bool {
    let bits = x & !__QUAD_SIGN;
    bits == 0 || bits >= __QUAD_INFINITY
}
/* of two that are none: an exponent, and 256 bits of which bit 243 is the first */
fn __quad_multiplied(x: u128, y: u128) -> (i32, u128, u128) {
    let (e, a) = __quad_open(x & !__QUAD_SIGN);
    let (f, b) = __quad_open(y & !__QUAD_SIGN);
    let (high, low) = __quad_product(a << 15, b << 3);
    if high >> 115 != 0 { return (e + f - 16382, high, low); }
    (e + f - 16383, high << 1 | low >> 127, low << 1)
}
pub fn __quad_multiply(x: u128, y: u128) -> u128 {
    if __quad_is_special(x) || __quad_is_special(y) { return __quad_special(x, y, false); }
    let (exponent, high, low) = __quad_multiplied(x, y);
    __quad_rounded((x ^ y) & __QUAD_SIGN, exponent, high | (low != 0) as u128)
}
/* so many more bits of a quotient, and what is left: an f64's division, whose
   last bit may be wrong, and what it leaves, which 128 bits hold */
fn __quad_quotient(made: u128, left: u128, by: u128, bits: u32) -> (u128, u128) {
    let ratio = (left >> 49) as u64 as f64 / (by >> 49) as u64 as f64;
    let next = (ratio * (1u64 << bits) as f64) as i64 as u128;
    let mut made = (made << bits) + next;
    let mut left = __wrapping_sub(left << bits, __wrapping_mul(next, by));
    while left >> 127 != 0 { left = __wrapping_add(left, by); made -= 1; }
    while left >= by { left -= by; made += 1; }
    (made, left)
}
pub fn __quad_divide(x: u128, y: u128) -> u128 {
    if __quad_is_special(x) || __quad_is_special(y) { return __quad_special(x, y, true); }
    let (e, mut left) = __quad_open(x & !__QUAD_SIGN);
    let (f, by) = __quad_open(y & !__QUAD_SIGN);
    let mut exponent = e - f + 16383;
    if left < by { left <<= 1; exponent -= 1; }
    left -= by;
    let (made, left) = __quad_quotient(1, left, by, 48);
    let (made, left) = __quad_quotient(made, left, by, 48);
    let (made, left) = __quad_quotient(made, left, by, 19);
    __quad_rounded((x ^ y) & __QUAD_SIGN, exponent, made | (left != 0) as u128)
}
/* (exact) */
pub fn __quad_remainder(x: u128, y: u128) -> u128 {
    let (left, right) = (x & !__QUAD_SIGN, y & !__QUAD_SIGN);
    if left > __QUAD_INFINITY { return x | 1 << 111; }
    if right > __QUAD_INFINITY { return y | 1 << 111; }
    if left == __QUAD_INFINITY || right == 0 { return __QUAD_NAN; }
    if left < right { return x; }
    let (mut exponent, mut digits) = __quad_open(left);
    let (last, by) = __quad_open(right);
    while exponent > last {
        if digits >= by { digits -= by; }
        digits <<= 1;
        exponent -= 1;
    }
    if digits >= by { digits -= by; }
    let sign = x & __QUAD_SIGN;
    if digits == 0 { return sign; }
    let shift = __leading_zeros(digits) as i32 - 15;
    __quad_rounded(sign, exponent - shift, digits << shift + 3)
}
/* x * y + z, rounded once */
pub fn __quad_fused(x: u128, y: u128, z: u128) -> u128 {
    let added = z & !__QUAD_SIGN;
    if __quad_is_special(x) || __quad_is_special(y) || added >= __QUAD_INFINITY {
        /* (a product too large is no infinity yet) */
        if __quad_is_special(x) || __quad_is_special(y) { return __quad_add(__quad_special(x, y, false), z); }
        return __quad_add(0, z);
    }
    if added == 0 {
        let made = __quad_multiply(x, y);
        /* (one too small has its own sign) */
        return made;
    }
    let sign = (x ^ y) & __QUAD_SIGN;
    let differ = (sign ^ z) & __QUAD_SIGN != 0;
    let (mut exponent, mut high, mut low) = __quad_multiplied(x, y);
    let (mut other, digits) = __quad_open(added);
    let (mut less, mut last) = (digits << 3, 0u128);
    let mut of = sign;
    if exponent < other || exponent == other && (high < less || high == less && low < last) {
        (exponent, high, low, other, less, last) = (other, less, last, exponent, high, low);
        of = z & __QUAD_SIGN;
    }
    let mut by = exponent - other;
    if by > 127 {
        last = less | (last != 0) as u128;
        less = 0;
        by -= 128;
        last = __quad_shifted(last, by);
    } else if by != 0 {
        last = __quad_shifted(last, by) | less << 128 - by;
        less >>= by;
    }
    if differ {
        let borrows = low < last;
        low = __wrapping_sub(low, last);
        high = high - less - borrows as u128;
        if high == 0 {
            if low == 0 { return 0; }
            high = low;
            low = 0;
            exponent -= 128;
        }
        let shift = __leading_zeros(high) as i32 - 12;
        if shift > 0 {
            high = high << shift | low >> 128 - shift;
            low <<= shift;
        } else if shift < 0 {
            low = high << 128 + shift | (low != 0) as u128;
            high >>= -shift;
        }
        exponent -= shift;
    } else {
        low = __wrapping_add(low, last);
        high = high + less + (low < last) as u128;
        if high >> 116 != 0 { high = __quad_shifted(high, 1); exponent += 1; }
    }
    __quad_rounded(of, exponent, high | (low != 0) as u128)
}
/* a root that is a little wrong, and its square's distance */
fn __quad_settled(made: u128, left: u128) -> (u128, u128) {
    let (mut made, mut left) = (made, left);
    while left >> 127 != 0 { made -= 1; left = __wrapping_add(left, made * 2 + 1); }
    while left > made * 2 { left -= made * 2 + 1; made += 1; }
    (made, left)
}
/* 33 more bits of a root, of 66 more of its square; what is past those of an
   f64 is not looked at */
fn __quad_more_of_root(made: u128, left: u128, bits: u128, past: u32) -> (u128, u128) {
    let ratio = (left >> past) as u64 as f64 / (made >> past) as u64 as f64;
    let next = (ratio * 4294967296.0) as i64 as u128;
    let left = __wrapping_sub((left << 66) + bits, __wrapping_mul((made << 34) + next, next));
    __quad_settled((made << 33) + next, left)
}
pub fn __quad_root(x: u128) -> u128 {
    if x & !__QUAD_SIGN > __QUAD_INFINITY { return x | 1 << 111; }
    if x & !__QUAD_SIGN == 0 || x == __QUAD_INFINITY { return x; }
    if x & __QUAD_SIGN != 0 { return __QUAD_NAN; }
    let (exponent, mut digits) = __quad_open(x);
    /* (two of the root's square to each of its) */
    if exponent & 1 == 0 { digits <<= 1; }
    /* (50 bits of the root, of 100) */
    let first = digits >> 14;
    let made = __sqrt((first >> 40) as u64 as f64 * 1099511627776.0) as i64 as u128;
    let (made, left) = __quad_settled(made, __wrapping_sub(first, made * made));
    let (made, left) = __quad_more_of_root(made, left, (digits & 0x3fff) << 52, 0);
    let (made, left) = __quad_more_of_root(made, left, 0, 32);
    __quad_rounded(0, (exponent - 16383 >> 1) + 16383, made | (left != 0) as u128)
}
/* -1, 0 or 1; 2 of a NaN */
pub fn __quad_order(x: u128, y: u128) -> i32 {
    let (left, right) = (x & !__QUAD_SIGN, y & !__QUAD_SIGN);
    if left > __QUAD_INFINITY || right > __QUAD_INFINITY { return 2; }
    if x == y || left | right == 0 { return 0; }
    let is_negative = x & __QUAD_SIGN != 0;
    if is_negative != (y & __QUAD_SIGN != 0) { return if is_negative { -1 } else { 1 }; }
    if (left < right) != is_negative { -1 } else { 1 }
}
/* x without what is behind its point: to 0, down, up, to the nearest and away
   from 0, to the nearest and even */
fn __quad_whole(x: u128, way: u32) -> u128 {
    let bits = x & !__QUAD_SIGN;
    if bits > __QUAD_INFINITY { return x | 1 << 111; }
    let sign = x & __QUAD_SIGN;
    let exponent = (bits >> 112) as i32 - 16383;
    if bits == 0 || exponent >= 112 { return x; }
    let one = 0x3fffu128 << 112;
    let is_up = way == 1 && sign != 0 || way == 2 && sign == 0;
    if exponent < 0 {
        let is_near = exponent == -1 && (way == 3 || way == 4 && bits & __QUAD_ONE - 1 != 0);
        return if is_up || is_near { sign | one } else { sign };
    }
    let unit = 1u128 << 112 - exponent;
    let rest = bits & unit - 1;
    let whole = bits - rest;
    let is_odd = exponent == 0 || whole & unit != 0;
    let is_near = rest << 1 > unit || rest << 1 == unit && is_odd;
    if rest != 0 && (is_up || way == 3 && rest << 1 >= unit || way == 4 && is_near) { return x - rest + unit; }
    x - rest
}
pub fn __quad_truncated(x: u128) -> u128 { __quad_whole(x, 0) }
pub fn __quad_floor(x: u128) -> u128 { __quad_whole(x, 1) }
pub fn __quad_ceiling(x: u128) -> u128 { __quad_whole(x, 2) }
pub fn __quad_nearest(x: u128) -> u128 { __quad_whole(x, 3) }
pub fn __quad_nearest_even(x: u128) -> u128 { __quad_whole(x, 4) }
pub fn __quad_signed(x: u128, y: u128) -> u128 { x & !__QUAD_SIGN | y & __QUAD_SIGN }
pub fn __quad_of_integer(x: u128, is_signed: bool) -> u128 {
    if x == 0 { return 0; }
    let is_negative = is_signed && x >> 127 != 0;
    let digits = if is_negative { __wrapping_sub(0, x) } else { x };
    let sign = if is_negative { __QUAD_SIGN } else { 0 };
    let zeros = __leading_zeros(digits) as i32;
    let placed = if zeros < 12 { __quad_shifted(digits, 12 - zeros) } else { digits << zeros - 12 };
    __quad_rounded(sign, 16510 - zeros, placed)
}
/* the nearest to 0, or the last one there is that way: most, or least below 0 */
pub fn __quad_to_integer(x: u128, most: u128, least: u128) -> u128 {
    let bits = x & !__QUAD_SIGN;
    if bits > __QUAD_INFINITY { return 0; }
    let exponent = (bits >> 112) as i32 - 16383;
    if exponent < 0 { return 0; }
    let digits = bits & __QUAD_ONE - 1 | __QUAD_ONE;
    let limit = if x & __QUAD_SIGN != 0 { least } else { most };
    let mut made = limit;
    if exponent <= 112 { made = digits >> 112 - exponent; } else if exponent < 128 { made = digits << exponent - 112; }
    if made > limit { made = limit; }
    if x & __QUAD_SIGN != 0 { __wrapping_sub(0, made) } else { made }
}
pub fn __quad_of_double(x: f64) -> u128 {
    let bits: u64 = __transmute(x);
    let sign = ((bits >> 63) as u128) << 127;
    let digits = (bits & 0xfffffffffffff) as u128;
    let exponent = (bits >> 52) as i32 & 0x7ff;
    if exponent == 0x7ff { return sign | __QUAD_INFINITY | if digits != 0 { digits << 60 | 1 << 111 } else { 0 }; }
    if exponent != 0 { return sign | ((exponent + 15360) as u128) << 112 | digits << 60; }
    if digits == 0 { return sign; }
    let zeros = __leading_zeros(digits) as i32;
    sign | ((15436 - zeros) as u128) << 112 | digits << zeros - 15 & __QUAD_ONE - 1
}
/* x as a float of so many digits, whose exponents begin at bias */
fn __quad_narrowed(x: u128, digits: i32, bias: i32) -> u64 {
    let bits = x & !__QUAD_SIGN;
    let most = ((bias * 2 + 1) as u64) << digits;
    if bits > __QUAD_INFINITY { return most | 1 << digits - 1 | (bits << 16 >> 128 - digits) as u64; }
    if bits == 0 { return 0; }
    let (exponent, open) = __quad_open(bits);
    let exponent = exponent - 16383 + bias;
    if exponent > bias * 2 { return most; }
    /* (two more than are kept) */
    let mut made = 0u64;
    let mut by = 110 - digits;
    if exponent > 0 { made = ((exponent - 1) as u64) << digits; } else { by += 1 - exponent; }
    let kept = __quad_shifted(open, by) as u64;
    made += kept >> 2;
    let rest = kept & 3;
    if rest == 3 || rest == 2 && made & 1 != 0 { made += 1; }
    made
}
pub fn __quad_to_double(x: u128) -> f64 { __transmute(__quad_narrowed(x, 52, 1023) | (x >> 127 << 63) as u64) }
pub fn __quad_to_single(x: u128) -> f32 { __transmute((__quad_narrowed(x, 23, 127) | (x >> 127 << 31) as u64) as u32) }
pub fn __quad_to_half(x: u128) -> u16 { (__quad_narrowed(x, 10, 15) | (x >> 127 << 15) as u64) as u16 }
)rust";

std::string_view quad_source()
{
    return quads;
}

} // namespace rust

} // extern "C++"
