/*
 * prelude.cpp: a stand-in for Rust's core library, in Rust, until this front
 * end can compile the real one (doc/PLAN-rust.md).  Do not add to it what
 * the real sources would bring: each of their files that compiles takes the
 * place of its part here.
 *
 * It is the crate core of every program (unit.h), of which only what the
 * program uses is checked and compiled.  Names that start with __ are not
 * Rust's: the compiler's own functions (intrinsics.h), the traits whose impls
 * it knows (program.cpp's markers) and what the lowering calls.  An impl may
 * be for every type of such a trait, where core writes one per type.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

static constexpr std::string_view macros = R"rust(
/* ---- std's macros ---- */

#[macro_export]
macro_rules! print {
    ($($arg:tt)*) => ({ $crate::__library::__print(1, $crate::format_args!($($arg)*), $crate::__library::__location()); })
}
#[macro_export]
macro_rules! println {
    () => ($crate::print!("\n"));
    ($($arg:tt)*) => ({ $crate::__library::__print(1, $crate::format_args_nl!($($arg)*), $crate::__library::__location()); })
}
#[macro_export]
macro_rules! eprint {
    ($($arg:tt)*) => ({ $crate::__library::__print(2, $crate::format_args!($($arg)*), $crate::__library::__location()); })
}
#[macro_export]
macro_rules! eprintln {
    () => ($crate::eprint!("\n"));
    ($($arg:tt)*) => ({ $crate::__library::__print(2, $crate::format_args_nl!($($arg)*), $crate::__library::__location()); })
}
#[macro_export]
macro_rules! write {
    ($to:expr, $($arg:tt)*) => ($to.write_fmt($crate::format_args!($($arg)*)))
}
#[macro_export]
macro_rules! writeln {
    ($to:expr $(,)?) => ($crate::write!($to, "\n"));
    ($to:expr, $($arg:tt)*) => ($to.write_fmt($crate::format_args_nl!($($arg)*)))
}
#[macro_export]
macro_rules! dbg {
    () => ($crate::eprintln!("[{}]", $crate::__library::__location()));
    ($e:expr $(,)?) => (match $e {
        value => {
            $crate::eprintln!("[{}] {} = {:#?}", $crate::__library::__location(), stringify!($e), &value);
            value
        }
    });
    ($($e:expr),+ $(,)?) => (($($crate::dbg!($e)),+,))
}
#[macro_export]
macro_rules! panic {
    () => ($crate::__library::__panic_text("explicit panic", $crate::__library::__location()));
    ($($arg:tt)+) => ($crate::__library::__panic($crate::format_args!($($arg)+), $crate::__library::__location()))
}
/* the same in a crate from before 2021: what is alone is a value, whatever its
   type, and a string there is no format (Parser::expand) */
#[macro_export]
macro_rules! __panic_2015 {
    () => ($crate::__library::__panic_text("explicit panic", $crate::__library::__location()));
    ($message:literal $(,)?) => ($crate::__library::__panic_text(concat!($message), $crate::__library::__location()));
    ($message:expr $(,)?) => ($crate::__library::__panic_value($message, $crate::__library::__location()));
    ($($arg:tt)+) => ($crate::__library::__panic($crate::format_args!($($arg)+), $crate::__library::__location()))
}
/* (core's own: what is alone is a string) */
#[macro_export]
macro_rules! __core_panic_2015 {
    ($message:literal $(,)?) => ($crate::__library::__panic_text(concat!($message), $crate::__library::__location()));
    ($message:expr $(,)?) => ($crate::panic!("{}", $crate::convert::identity::<&str>($message)));
    ($($arg:tt)*) => ($crate::__panic_2015!($($arg)*))
}
#[macro_export]
macro_rules! __unreachable_2015 {
    () => ($crate::__library::__panic_text("internal error: entered unreachable code", $crate::__library::__location()));
    ($message:literal $(,)?) => ($crate::__library::__panic_text(concat!("internal error: entered unreachable code: ", $message), $crate::__library::__location()));
    ($message:expr $(,)?) => ($crate::panic!("internal error: entered unreachable code: {}", $message));
    ($($arg:tt)+) => ($crate::panic!("internal error: entered unreachable code: {}", $crate::format_args!($($arg)+)))
}
#[macro_export]
macro_rules! unreachable {
    () => ($crate::__library::__panic_text("internal error: entered unreachable code", $crate::__library::__location()));
    ($($arg:tt)+) => ($crate::panic!("internal error: entered unreachable code: {}", $crate::format_args!($($arg)+)))
}
#[macro_export]
macro_rules! todo {
    () => ($crate::__library::__panic_text("not yet implemented", $crate::__library::__location()));
    ($($arg:tt)+) => ($crate::panic!("not yet implemented: {}", $crate::format_args!($($arg)+)))
}
#[macro_export]
macro_rules! unimplemented {
    () => ($crate::__library::__panic_text("not implemented", $crate::__library::__location()));
    ($($arg:tt)+) => ($crate::panic!("not implemented: {}", $crate::format_args!($($arg)+)))
}
#[macro_export]
macro_rules! assert {
    ($e:expr $(,)?) => (if !$e {
        $crate::__library::__panic_text(concat!("assertion failed: ", stringify!($e)), $crate::__library::__location())
    });
    ($e:expr, $($arg:tt)+) => (if !$e { $crate::panic!($($arg)+) })
}
#[macro_export]
macro_rules! assert_eq {
    ($a:expr, $b:expr $(,)?) => (match (&$a, &$b) {
        (left_val, right_val) => if !(*left_val == *right_val) {
            $crate::__library::__assert_failed("==", &left_val, &right_val, $crate::option::Option::None, $crate::__library::__location())
        }
    });
    ($a:expr, $b:expr, $($arg:tt)+) => (match (&$a, &$b) {
        (left_val, right_val) => if !(*left_val == *right_val) {
            $crate::__library::__assert_failed("==", &left_val, &right_val,
                $crate::option::Option::Some($crate::format_args!($($arg)+)), $crate::__library::__location())
        }
    })
}
#[macro_export]
macro_rules! assert_ne {
    ($a:expr, $b:expr $(,)?) => (match (&$a, &$b) {
        (left_val, right_val) => if *left_val == *right_val {
            $crate::__library::__assert_failed("!=", &left_val, &right_val, $crate::option::Option::None, $crate::__library::__location())
        }
    });
    ($a:expr, $b:expr, $($arg:tt)+) => (match (&$a, &$b) {
        (left_val, right_val) => if *left_val == *right_val {
            $crate::__library::__assert_failed("!=", &left_val, &right_val,
                $crate::option::Option::Some($crate::format_args!($($arg)+)), $crate::__library::__location())
        }
    })
}
#[macro_export]
macro_rules! assert_matches {
    ($e:expr, $(|)? $($p:pat_param)|+ $(if $guard:expr)? $(,)?) => (match $e {
        $($p)|+ $(if $guard)? => {}
        ref left_val => $crate::__library::__assert_failed("matches", &left_val,
            &$crate::__library::__Text(stringify!($($p)|+ $(if $guard)?)), $crate::option::Option::None,
            $crate::__library::__location())
    });
    ($e:expr, $(|)? $($p:pat_param)|+ $(if $guard:expr)?, $($arg:tt)+) => (match $e {
        $($p)|+ $(if $guard)? => {}
        ref left_val => $crate::__library::__assert_failed("matches", &left_val,
            &$crate::__library::__Text(stringify!($($p)|+ $(if $guard)?)),
            $crate::option::Option::Some($crate::format_args!($($arg)+)), $crate::__library::__location())
    })
}
#[macro_export]
macro_rules! debug_assert_matches { ($($arg:tt)*) => (if cfg!(debug_assertions) { $crate::assert_matches!($($arg)*) }) }
#[macro_export]
macro_rules! debug_assert { ($($arg:tt)*) => (if cfg!(debug_assertions) { $crate::assert!($($arg)*) }) }
#[macro_export]
macro_rules! debug_assert_eq { ($($arg:tt)*) => (if cfg!(debug_assertions) { $crate::assert_eq!($($arg)*) }) }
#[macro_export]
macro_rules! debug_assert_ne { ($($arg:tt)*) => (if cfg!(debug_assertions) { $crate::assert_ne!($($arg)*) }) }
#[macro_export]
macro_rules! r#try {
    ($e:expr $(,)?) => { match $e {
        $crate::result::Result::Ok(val) => val,
        $crate::result::Result::Err(err) => { return $crate::result::Result::Err($crate::convert::From::from(err)); }
    } }
}
#[macro_export]
macro_rules! matches {
    ($e:expr, $(|)? $($p:pat_param)|+ $(if $guard:expr)? $(,)?) => (match $e { $($p)|+ $(if $guard)? => true, _ => false })
}
)rust";

static constexpr std::string_view basis = R"rust(
#[doc(hidden)]
pub mod __library {
pub use crate::fmt::{Arguments, Debug, Display, Formatter, Write as _};
pub trait __Integer {} pub trait __Signed {} pub trait __Unsigned {} pub trait __Float {}
pub trait __Primitive {} pub trait __EqualParts {} pub trait __TotalParts {}
pub trait __CompareParts {} pub trait __OrderParts {}
pub trait __CloneParts {}
pub trait __DebugParts {}

extern "intrinsic" {
    pub fn __asm<I, O>(given: I) -> O;
    pub fn __asm_only<I>(given: I);
    pub fn __asm_never<I>(given: I) -> !;
    pub safe fn __read<T>(from: *const T) -> T;
    pub safe fn __write<T>(to: *mut T, value: T);
    pub fn volatile_load<T>(from: *const T) -> T;
    pub fn volatile_store<T>(to: *mut T, value: T);
    pub safe fn __wrapping_add<T>(a: T, b: T) -> T;
    pub safe fn __wrapping_sub<T>(a: T, b: T) -> T;
    pub safe fn __wrapping_mul<T>(a: T, b: T) -> T;
    pub safe fn __add_overflows<T>(a: T, b: T) -> bool;
    pub safe fn __sub_overflows<T>(a: T, b: T) -> bool;
    pub safe fn __mul_overflows<T>(a: T, b: T) -> bool;
    pub safe fn __count_ones<T>(a: T) -> u32;
    pub safe fn __leading_zeros<T>(a: T) -> u32;
    pub safe fn __trailing_zeros<T>(a: T) -> u32;
    pub safe fn __sqrt<T>(a: T) -> T;
    pub safe fn __size_of<T>() -> usize;
    pub safe fn __align_of<T>() -> usize;
    pub safe fn __length<T>(a: &[T]) -> usize;
    pub safe fn __data<T>(a: &[T]) -> *const T;
    pub safe fn __make_slice<T>(data: *const T, length: usize) -> &[T];
    pub safe fn __transmute<A, B>(a: A) -> B;
    pub fn transmute<A, B>(a: A) -> B;
    /* where the call is, or in what is #[track_caller] the call of that */
    pub safe fn __location() -> &'static Location<'static>;
    /* a function's `mut ap: ...`: a VaList */
    pub safe fn __start_list<T>() -> T;
    pub safe fn __offset<T>(a: *const T, count: usize) -> *const T;
    pub safe fn __equal_parts<T: ?Sized>(a: &T, b: &T) -> bool;
    pub safe fn __variant<T: ?Sized>(a: &T) -> isize;
    pub safe fn __compare_parts<T: ?Sized, R>(a: &T, b: &T, variants: R, equal: R) -> R;
    pub safe fn __order_parts<T: ?Sized, R>(a: &T, b: &T, variants: R, equal: R) -> R;
    pub safe fn __clone_parts<T>(a: &T) -> T;
    pub safe fn __format_parts<T: ?Sized>(a: &T, f: &mut Formatter) -> crate::fmt::Result;
}

extern "C" {
    #[cfg_attr(target_os = "macos", link_name = "__stdoutp")]
    static stdout: *mut u8;
    fn fwrite(data: *const u8, size: usize, count: usize, to: *mut u8) -> usize;
    fn write(fd: i32, data: *const u8, count: usize) -> isize;
    pub fn snprintf(to: *mut u8, size: usize, format: *const u8, ...) -> i32;
    pub fn strtod(from: *const u8, end: *mut *mut u8) -> f64;
    pub safe fn exit(code: i32) -> !;
    pub fn strtof(from: *const u8, end: *mut *mut u8) -> f32;
}

/* the value's own bits, the rest 0 */
pub fn __bits<T: __Integer>(x: T) -> u128 { x as u128 & !0u128 >> 128 - T::BITS }
/* a % b: long division of the significands, which is exact */
pub fn __remainder(a: f64, b: f64) -> f64 {
    let sign = a.to_bits() & 1 << 63;
    let low = if b < 0.0 { -b } else { b };
    let mut left = if a < 0.0 { -a } else { a };
    if low == 0.0 || !a.is_finite() || b.is_nan() { return f64::NAN; }
    while left >= low {
        let mut part = low;
        let distance = (left.to_bits() >> 52) - (low.to_bits() >> 52);
        if low.to_bits() >> 52 != 0 {
            part = f64::from_bits(low.to_bits() + (distance << 52));
            if part > left { part = f64::from_bits(part.to_bits() - (1 << 52)); }
        } else {
            while part <= left * 0.5 { part *= 2.0; }
        }
        left -= part;
    }
    f64::from_bits(left.to_bits() | sign)
}
/* an f16 is its bits, which these convert: there is no instruction for it on
   every CPU */
pub fn __half_to_single(half: u16) -> f32 {
    let half = half as u32;
    let sign = (half & 0x8000) << 16;
    let digits = half & 0x3ff;
    let exponent = half >> 10 & 31;
    if exponent == 31 {
        let quiet = if digits != 0 { 0x400000 } else { 0 };
        return __transmute(sign | 0x7f800000 | quiet | digits << 13);
    }
    if exponent != 0 { return __transmute(sign | exponent + 112 << 23 | digits << 13); }
    if digits == 0 { return __transmute(sign); }
    let mut digits = digits;
    let mut exponent = 113u32;
    while digits & 0x400 == 0 { digits <<= 1; exponent -= 1; }
    __transmute(sign | exponent << 23 | (digits & 0x3ff) << 13)
}
/* (to the nearest, the even one of two) */
pub fn __half_of_double(value: f64) -> u16 {
    let bits: u64 = __transmute(value);
    let sign = (bits >> 48) as u32 & 0x8000;
    let exponent = (bits >> 52) as u32 & 0x7ff;
    let digits = bits & 0xfffffffffffff;
    if exponent == 0x7ff && digits != 0 { return (sign | 0x7e00 | (digits >> 42) as u32) as u16; }
    if exponent > 1038 { return (sign | 0x7c00) as u16; }
    let mut shift = 42u32;
    let mut made = 0u32;
    if exponent > 1008 { made = exponent - 1009 << 10; } else { shift += 1009 - exponent; }
    if shift > 54 { return sign as u16; }
    let digits = digits | 0x10000000000000;
    let rest = digits & (1 << shift) - 1;
    let middle = 1u64 << shift - 1;
    made += (digits >> shift) as u32;
    if rest > middle || rest == middle && made & 1 != 0 { made += 1; }
    (sign | made) as u16
}
/* c in UTF-8: how many bytes of it */
pub fn __encode(c: char, to: &mut [u8; 4]) -> usize {
    let c = c as u32;
    let count = match c { 0..=0x7f => 1, 0x80..=0x7ff => 2, 0x800..=0xffff => 3, _ => 4 };
    if count == 1 {
        to[0] = c as u8;
        return 1;
    }
    let mut left = c;
    for i in 1..count {
        to[count - i] = (left & 0x3f) as u8 | 0x80;
        left >>= 6;
    }
    to[0] = (0xf00u32 >> count) as u8 | left as u8;
    count
}

/* what core's intrinsics of these names do */
pub fn __saturating_add<T: __Integer>(a: T, b: T) -> T {
    if !__add_overflows(a, b) { __wrapping_add(a, b) } else if b < 0 { T::MIN } else { T::MAX }
}
pub fn __saturating_sub<T: __Integer>(a: T, b: T) -> T {
    if !__sub_overflows(a, b) { __wrapping_sub(a, b) }
    else if T::MIN == 0 || b > 0 { T::MIN } else { T::MAX }
}
pub fn __rotate_left<T: __Integer>(a: T, n: T) -> T {
    let n = __bits(n) as u32 & T::BITS - 1;
    if n == 0 { return a; }
    let bits = __bits(a);
    (bits << n | bits >> T::BITS - n) as T
}
pub fn __rotate_right<T: __Integer>(a: T, n: T) -> T {
    __rotate_left(a, __wrapping_sub(0, n))
}
pub fn __reverse_bits<T: __Integer>(a: T) -> T {
    let mut left = __bits(a);
    let mut made = 0u128;
    for _ in 0..T::BITS {
        made = made << 1 | left & 1;
        left >>= 1;
    }
    made as T
}
pub fn __lesser<T: __Float>(a: T, b: T) -> T { if a < b || b != b { a } else { b } }
pub fn __greater<T: __Float>(a: T, b: T) -> T { if a > b || b != b { a } else { b } }

/* what later versions of core have */
impl<T: __Integer> T {
    pub fn abs_diff(self, b: T) -> T {
        if self < b { __wrapping_sub(b, self) } else { __wrapping_sub(self, b) }
    }
}
impl<T: __Unsigned> T {
    pub fn div_ceil(self, b: T) -> T {
        if self % b == 0 { self / b } else { self / b + 1 }
    }
}

/* what std's own f64.rs and f32.rs add to core's floats */
impl<T: __Float> T {
    pub fn sqrt(self) -> T { __sqrt(self) }
    pub fn abs(self) -> T { if self.is_sign_negative() { -self } else { self } }
    pub fn signum(self) -> T {
        if self.is_nan() { self } else if self.is_sign_negative() { -1.0 } else { 1.0 }
    }
    pub fn copysign(self, sign: T) -> T {
        if self.is_sign_negative() == sign.is_sign_negative() { self } else { -self }
    }
    pub fn trunc(self) -> T {
        /* (from 2^53 on every one is whole) */
        if self.is_nan() || self.abs() >= 9007199254740992.0 { return self; }
        (self as i64 as T).copysign(self)
    }
    pub fn fract(self) -> T { self - self.trunc() }
    pub fn floor(self) -> T {
        let whole = self.trunc();
        if whole > self { whole - 1.0 } else { whole }
    }
    pub fn ceil(self) -> T {
        let whole = self.trunc();
        if whole < self { whole + 1.0 } else { whole }
    }
    pub fn round(self) -> T {
        let whole = self.trunc();
        if (self - whole).abs() >= 0.5 { whole + self.signum() } else { whole }
    }
    pub fn powi(self, n: i32) -> T {
        let mut base = self;
        let mut left = n.wrapping_abs() as u32;
        let mut made: T = 1.0;
        while left > 0 {
            if left & 1 == 1 { made *= base; }
            base *= base;
            left /= 2;
        }
        if n < 0 { 1.0 / made } else { made }
    }
}

/* ... and alloc's slice.rs to its slices */
impl<T> [T] {
    /* stable, by insertion: core's merges in memory it allocates */
    pub fn sort(&mut self) where T: Ord {
        for i in 1..self.len() {
            let mut at = i;
            while at > 0 && self[at].cmp(&self[at - 1]) == Ordering::Less {
                self.swap(at, at - 1);
                at -= 1;
            }
        }
    }
}
)rust";

/* what core's own num and char have */
static constexpr std::string_view numbers = R"rust(
/* ---- integers ---- */

impl<T: __Integer> T {
    pub fn wrapping_add(self, b: T) -> T { __wrapping_add(self, b) }
    pub fn wrapping_sub(self, b: T) -> T { __wrapping_sub(self, b) }
    pub fn wrapping_mul(self, b: T) -> T { __wrapping_mul(self, b) }
    /* (iter/range.rs) */
    pub unsafe fn unchecked_add(self, b: T) -> T { __wrapping_add(self, b) }
    pub unsafe fn unchecked_sub(self, b: T) -> T { __wrapping_sub(self, b) }
    pub fn wrapping_neg(self) -> T { __wrapping_sub(0, self) }
    pub fn wrapping_shl(self, n: u32) -> T { self << (n & T::BITS - 1) }
    pub fn wrapping_shr(self, n: u32) -> T { self >> (n & T::BITS - 1) }
    pub fn overflowing_add(self, b: T) -> (T, bool) {
        (__wrapping_add(self, b), __add_overflows(self, b))
    }
    pub fn overflowing_sub(self, b: T) -> (T, bool) {
        (__wrapping_sub(self, b), __sub_overflows(self, b))
    }
    pub fn overflowing_mul(self, b: T) -> (T, bool) {
        (__wrapping_mul(self, b), __mul_overflows(self, b))
    }
    pub fn checked_add(self, b: T) -> Option<T> {
        if __add_overflows(self, b) { None } else { Some(__wrapping_add(self, b)) }
    }
    pub fn checked_sub(self, b: T) -> Option<T> {
        if __sub_overflows(self, b) { None } else { Some(__wrapping_sub(self, b)) }
    }
    pub fn checked_mul(self, b: T) -> Option<T> {
        if __mul_overflows(self, b) { None } else { Some(__wrapping_mul(self, b)) }
    }
    fn __has_quotient(self, b: T) -> bool {
        b != 0 && !(T::MIN != 0 && self == T::MIN && __wrapping_add(b, 1) == 0)
    }
    pub fn checked_div(self, b: T) -> Option<T> {
        if self.__has_quotient(b) { Some(self / b) } else { None }
    }
    pub fn checked_rem(self, b: T) -> Option<T> {
        if self.__has_quotient(b) { Some(self % b) } else { None }
    }
    pub fn saturating_add(self, b: T) -> T { __saturating_add(self, b) }
    pub fn saturating_sub(self, b: T) -> T { __saturating_sub(self, b) }
    pub fn saturating_mul(self, b: T) -> T {
        if !__mul_overflows(self, b) { __wrapping_mul(self, b) }
        else if (self < 0) != (b < 0) { T::MIN } else { T::MAX }
    }
    pub fn pow(self, mut n: u32) -> T {
        let mut base = self;
        let mut made: T = 1;
        while n > 1 {
            if n & 1 == 1 { made = made * base; }
            n /= 2;
            base = base * base;
        }
        if n == 1 { made * base } else { made }
    }
    pub fn checked_pow(self, n: u32) -> Option<T> {
        let mut made: T = 1;
        for _ in 0..n { made = made.checked_mul(self)?; }
        Some(made)
    }
    pub fn wrapping_pow(self, n: u32) -> T {
        let mut made: T = 1;
        for _ in 0..n { made = __wrapping_mul(made, self); }
        made
    }
    pub fn rem_euclid(self, b: T) -> T {
        let r = self % b;
        if r >= 0 { r } else if b < 0 { r - b } else { r + b }
    }
    pub fn div_euclid(self, b: T) -> T {
        let q = self / b;
        if self % b >= 0 { q } else if b > 0 { q - 1 } else { q + 1 }
    }
    pub fn count_ones(self) -> u32 { __count_ones(self) }
    pub fn count_zeros(self) -> u32 { T::BITS - self.count_ones() }
    pub fn leading_zeros(self) -> u32 { __leading_zeros(self) }
    pub fn trailing_zeros(self) -> u32 { __trailing_zeros(self) }
    pub fn rotate_left(self, n: u32) -> T { __rotate_left(self, n as T) }
    pub fn rotate_right(self, n: u32) -> T { __rotate_right(self, n as T) }
}

impl<T: __Signed> T {
    pub fn abs(self) -> T { if self < 0 { -self } else { self } }
    pub fn signum(self) -> T { if self < 0 { -1 } else if self > 0 { 1 } else { 0 } }
    pub fn is_negative(self) -> bool { self < 0 }
    pub fn is_positive(self) -> bool { self > 0 }
    pub fn wrapping_abs(self) -> T { if self < 0 { __wrapping_sub(0, self) } else { self } }
}

impl<T: __Unsigned> T {
    pub fn is_power_of_two(self) -> bool { self.count_ones() == 1 }
    pub fn next_power_of_two(self) -> T {
        let mut made: T = 1;
        while made < self { made = made * 2; }
        made
    }
}

impl u8 {
    pub fn is_ascii(&self) -> bool { *self < 128 }
    pub fn is_ascii_digit(&self) -> bool { matches!(*self, b'0'..=b'9') }
    pub fn is_ascii_lowercase(&self) -> bool { matches!(*self, b'a'..=b'z') }
    pub fn is_ascii_uppercase(&self) -> bool { matches!(*self, b'A'..=b'Z') }
    pub fn is_ascii_alphabetic(&self) -> bool {
        matches!(*self, b'a'..=b'z' | b'A'..=b'Z')
    }
    pub fn is_ascii_alphanumeric(&self) -> bool {
        self.is_ascii_alphabetic() || self.is_ascii_digit()
    }
    pub fn is_ascii_whitespace(&self) -> bool {
        matches!(*self, b' ' | b'\t' | b'\n' | b'\r' | 12)
    }
    pub fn is_ascii_punctuation(&self) -> bool {
        *self > b' ' && *self < 127 && !self.is_ascii_alphanumeric()
    }
    pub fn to_ascii_uppercase(&self) -> u8 {
        if self.is_ascii_lowercase() { *self - 32 } else { *self }
    }
    pub fn to_ascii_lowercase(&self) -> u8 {
        if self.is_ascii_uppercase() { *self + 32 } else { *self }
    }
}

/* ---- floats ---- */

pub const PI: f64 = 3.14159265358979323846264338327950288;
pub const TAU: f64 = 6.28318530717958647692528676655900577;
pub const E: f64 = 2.71828182845904523536028747135266250;
pub const SQRT_2: f64 = 1.41421356237309504880168872420969808;
pub const LN_2: f64 = 0.693147180559945309417232121458176568;

pub const __F32_PI: f32 = 3.14159265358979323846264338327950288;
pub const __F32_TAU: f32 = 6.28318530717958647692528676655900577;
pub const __F32_E: f32 = 2.71828182845904523536028747135266250;
pub const __F32_SQRT_2: f32 = 1.41421356237309504880168872420969808;
pub const __F32_LN_2: f32 = 0.693147180559945309417232121458176568;

impl f64 {
    pub fn to_bits(self) -> u64 { __transmute(self) }
    pub fn from_bits(bits: u64) -> f64 { __transmute(bits) }
    pub fn is_sign_negative(self) -> bool { self.to_bits() >> 63 == 1 }
}
impl f32 {
    pub fn to_bits(self) -> u32 { __transmute(self) }
    pub fn from_bits(bits: u32) -> f32 { __transmute(bits) }
    pub fn is_sign_negative(self) -> bool { self.to_bits() >> 31 == 1 }
}

impl<T: __Float> T {
    pub fn is_nan(self) -> bool { self != self }
    pub fn is_infinite(self) -> bool { self == T::INFINITY || self == T::NEG_INFINITY }
    pub fn is_finite(self) -> bool { self - self == 0.0 }
    pub fn is_sign_positive(self) -> bool { !self.is_sign_negative() }
    pub fn recip(self) -> T { 1.0 / self }
    pub fn max(self, b: T) -> T { __greater(self, b) }
    pub fn min(self, b: T) -> T { __lesser(self, b) }
    pub fn clamp(self, low: T, high: T) -> T {
        assert!(low <= high);
        if self < low { low } else if self > high { high } else { self }
    }
    pub fn to_radians(self) -> T { self * (PI / 180.0) as T }
    pub fn to_degrees(self) -> T { self * (180.0 / PI) as T }
}

/* ---- char ---- */

impl char {
    pub fn len_utf8(self) -> usize {
        match self as u32 { 0..=0x7f => 1, 0x80..=0x7ff => 2, 0x800..=0xffff => 3, _ => 4 }
    }
    pub fn from_u32(c: u32) -> Option<char> {
        if c > 0x10ffff || (c >= 0xd800 && c < 0xe000) { None } else { Some(__transmute(c)) }
    }
    pub unsafe fn from_u32_unchecked(c: u32) -> char { __transmute(c) }
    pub fn from_digit(digit: u32, radix: u32) -> Option<char> {
        if digit >= radix { None }
        else if digit < 10 { Some((b'0' + digit as u8) as char) }
        else { Some((b'a' + (digit - 10) as u8) as char) }
    }
    pub fn to_digit(self, radix: u32) -> Option<u32> {
        let digit = match self {
            '0'..='9' => self as u32 - 48,
            'a'..='z' => self as u32 - 87,
            'A'..='Z' => self as u32 - 55,
            _ => radix,
        };
        if digit < radix { Some(digit) } else { None }
    }
    pub fn is_digit(self, radix: u32) -> bool { self.to_digit(radix).is_some() }
    pub fn is_ascii(&self) -> bool { *self as u32 <= 127 }
    pub fn is_ascii_digit(&self) -> bool { self.is_ascii() && (*self as u8).is_ascii_digit() }
    pub fn is_ascii_alphabetic(&self) -> bool { self.is_ascii() && (*self as u8).is_ascii_alphabetic() }
    pub fn is_ascii_alphanumeric(&self) -> bool { self.is_ascii() && (*self as u8).is_ascii_alphanumeric() }
    pub fn is_ascii_lowercase(&self) -> bool { self.is_ascii() && (*self as u8).is_ascii_lowercase() }
    pub fn is_ascii_uppercase(&self) -> bool { self.is_ascii() && (*self as u8).is_ascii_uppercase() }
    pub fn is_ascii_whitespace(&self) -> bool { self.is_ascii() && (*self as u8).is_ascii_whitespace() }
    pub fn is_ascii_punctuation(&self) -> bool { self.is_ascii() && (*self as u8).is_ascii_punctuation() }
    pub fn to_ascii_uppercase(&self) -> char {
        if self.is_ascii() { (*self as u8).to_ascii_uppercase() as char } else { *self }
    }
    pub fn to_ascii_lowercase(&self) -> char {
        if self.is_ascii() { (*self as u8).to_ascii_lowercase() as char } else { *self }
    }
}
)rust";

/* what core's marker.rs, clone.rs, default.rs, cmp.rs and ops/arith.rs have */
static constexpr std::string_view replaced = R"rust(
/* ---- marker, clone, default, comparison ---- */

#[lang = "sized"] pub trait Sized {}
#[rustc_diagnostic_item = "send_trait"] pub unsafe auto trait Send {}
#[lang = "sync"] pub unsafe auto trait Sync {}
impl<T: ?Sized> !Send for *const T {}
impl<T: ?Sized> !Send for *mut T {}
unsafe impl<T: Sync + ?Sized> Send for &T {}
impl<T: ?Sized> !Sync for *const T {}
impl<T: ?Sized> !Sync for *mut T {}
#[lang = "copy"] pub trait Copy: Clone {}

#[lang = "clone"] pub trait Clone: Sized { fn clone(&self) -> Self; }
impl<T: __Primitive> Clone for T { fn clone(&self) -> T { *self } }
impl<T: ?Sized> Clone for &T { fn clone(&self) -> &T { *self } }

pub trait Default { fn default() -> Self; }
impl<T: __Integer> Default for T { fn default() -> T { 0 } }
impl<T: __Float> Default for T { fn default() -> T { 0.0 } }
impl Default for bool { fn default() -> bool { false } }
impl Default for char { fn default() -> char { '\0' } }
impl Default for () { fn default() {} }

#[lang = "eq"] pub trait PartialEq<Rhs: ?Sized = Self> {
    fn eq(&self, other: &Rhs) -> bool;
    fn ne(&self, other: &Rhs) -> bool { !self.eq(other) }
}
impl<T: __Primitive> PartialEq for T { fn eq(&self, other: &T) -> bool { *self == *other } }
impl<A: ?Sized + PartialEq<B>, B: ?Sized> PartialEq<&B> for &A {
    fn eq(&self, other: &&B) -> bool { PartialEq::eq(*self, *other) }
}
impl<A: ?Sized + PartialEq<B>, B: ?Sized> PartialEq<&mut B> for &mut A {
    fn eq(&self, other: &&mut B) -> bool { PartialEq::eq(*self, *other) }
}
pub trait Eq: PartialEq<Self> {}
impl<T: __Integer> Eq for T {}
impl Eq for bool {} impl Eq for char {} impl Eq for ! {}
impl<T: ?Sized + Eq> Eq for &T {} impl<T: ?Sized + Eq> Eq for &mut T {}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Ordering { Less = -1, Equal = 0, Greater = 1 }
impl Ordering {
    pub fn reverse(self) -> Ordering {
        match self {
            Ordering::Less => Ordering::Greater,
            Ordering::Equal => Ordering::Equal,
            Ordering::Greater => Ordering::Less,
        }
    }
    pub fn then(self, next: Ordering) -> Ordering {
        if self == Ordering::Equal { next } else { self }
    }
}

#[lang = "partial_ord"] pub trait PartialOrd<Rhs: ?Sized = Self>: PartialEq<Rhs> {
    fn partial_cmp(&self, other: &Rhs) -> Option<Ordering>;
    fn lt(&self, other: &Rhs) -> bool { matches!(self.partial_cmp(other), Some(Ordering::Less)) }
    fn le(&self, other: &Rhs) -> bool {
        matches!(self.partial_cmp(other), Some(Ordering::Less | Ordering::Equal))
    }
    fn gt(&self, other: &Rhs) -> bool { matches!(self.partial_cmp(other), Some(Ordering::Greater)) }
    fn ge(&self, other: &Rhs) -> bool {
        matches!(self.partial_cmp(other), Some(Ordering::Greater | Ordering::Equal))
    }
}
impl<T: __Primitive> PartialOrd for T {
    fn partial_cmp(&self, other: &T) -> Option<Ordering> {
        if *self < *other { Some(Ordering::Less) }
        else if *self == *other { Some(Ordering::Equal) }
        else if *self > *other { Some(Ordering::Greater) }
        else { None }
    }
}
impl<A: ?Sized + PartialOrd<B>, B: ?Sized> PartialOrd<&B> for &A {
    fn partial_cmp(&self, other: &&B) -> Option<Ordering> { PartialOrd::partial_cmp(*self, *other) }
}

pub trait Ord: Eq + PartialOrd<Self> {
    fn cmp(&self, other: &Self) -> Ordering;
    fn max(self, other: Self) -> Self where Self: Sized { if other < self { self } else { other } }
    fn min(self, other: Self) -> Self where Self: Sized { if other < self { other } else { self } }
    fn clamp(self, low: Self, high: Self) -> Self where Self: Sized {
        assert!(low <= high);
        if self < low { low } else if self > high { high } else { self }
    }
}
impl<T: __Integer> Ord for T { fn cmp(&self, other: &T) -> Ordering { __total(self, other) } }
impl Ord for bool { fn cmp(&self, other: &bool) -> Ordering { __total(self, other) } }
impl Ord for char { fn cmp(&self, other: &char) -> Ordering { __total(self, other) } }
impl<T: ?Sized + Ord> Ord for &T { fn cmp(&self, other: &&T) -> Ordering { Ord::cmp(*self, *other) } }
pub fn min<T: Ord>(a: T, b: T) -> T { a.min(b) }
pub fn max<T: Ord>(a: T, b: T) -> T { a.max(b) }

/* ---- functions ---- */

#[lang = "fn_once"] pub trait FnOnce<Args> { type Output; }
#[lang = "fn_mut"] pub trait FnMut<Args>: FnOnce<Args> {
    fn call_mut(&mut self, args: Args) -> Self::Output;
}
#[lang = "fn"] pub trait Fn<Args>: FnMut<Args> {
    fn call(&self, args: Args) -> Self::Output;
}

/* ---- arithmetic operators ---- */

#[lang = "add"] pub trait Add<Rhs = Self> { type Output; fn add(self, b: Rhs) -> Self::Output; }
#[lang = "sub"] pub trait Sub<Rhs = Self> { type Output; fn sub(self, b: Rhs) -> Self::Output; }
#[lang = "mul"] pub trait Mul<Rhs = Self> { type Output; fn mul(self, b: Rhs) -> Self::Output; }
#[lang = "div"] pub trait Div<Rhs = Self> { type Output; fn div(self, b: Rhs) -> Self::Output; }
#[lang = "rem"] pub trait Rem<Rhs = Self> { type Output; fn rem(self, b: Rhs) -> Self::Output; }
#[lang = "neg"] pub trait Neg { type Output; fn neg(self) -> Self::Output; }
#[lang = "add_assign"] pub trait AddAssign<Rhs = Self> { fn add_assign(&mut self, b: Rhs); }
#[lang = "sub_assign"] pub trait SubAssign<Rhs = Self> { fn sub_assign(&mut self, b: Rhs); }
#[lang = "mul_assign"] pub trait MulAssign<Rhs = Self> { fn mul_assign(&mut self, b: Rhs); }
#[lang = "div_assign"] pub trait DivAssign<Rhs = Self> { fn div_assign(&mut self, b: Rhs); }
#[lang = "rem_assign"] pub trait RemAssign<Rhs = Self> { fn rem_assign(&mut self, b: Rhs); }
impl<T: __Integer> Add for T { type Output = T; fn add(self, b: T) -> T { self + b } }
impl<T: __Integer> Sub for T { type Output = T; fn sub(self, b: T) -> T { self - b } }
impl<T: __Integer> Mul for T { type Output = T; fn mul(self, b: T) -> T { self * b } }
impl<T: __Integer> Div for T { type Output = T; fn div(self, b: T) -> T { self / b } }
impl<T: __Integer> Rem for T { type Output = T; fn rem(self, b: T) -> T { self % b } }
impl<T: __Float> Add for T { type Output = T; fn add(self, b: T) -> T { self + b } }
impl<T: __Float> Sub for T { type Output = T; fn sub(self, b: T) -> T { self - b } }
impl<T: __Float> Mul for T { type Output = T; fn mul(self, b: T) -> T { self * b } }
impl<T: __Float> Div for T { type Output = T; fn div(self, b: T) -> T { self / b } }
impl<T: __Float> Rem for T { type Output = T; fn rem(self, b: T) -> T { self % b } }
impl<T: __Signed> Neg for T { type Output = T; fn neg(self) -> T { -self } }
impl<T: __Float> Neg for T { type Output = T; fn neg(self) -> T { -self } }
impl<T: __Integer> AddAssign for T { fn add_assign(&mut self, b: T) { *self += b; } }
impl<T: __Integer> SubAssign for T { fn sub_assign(&mut self, b: T) { *self -= b; } }
impl<T: __Integer> MulAssign for T { fn mul_assign(&mut self, b: T) { *self *= b; } }
impl<T: __Integer> DivAssign for T { fn div_assign(&mut self, b: T) { *self /= b; } }
impl<T: __Float> AddAssign for T { fn add_assign(&mut self, b: T) { *self += b; } }
impl<T: __Float> SubAssign for T { fn sub_assign(&mut self, b: T) { *self -= b; } }
impl<T: __Float> MulAssign for T { fn mul_assign(&mut self, b: T) { *self *= b; } }
impl<T: __Float> DivAssign for T { fn div_assign(&mut self, b: T) { *self /= b; } }
/* ---- bit operators ---- */

#[lang = "bitand"] pub trait BitAnd<Rhs = Self> { type Output; fn bitand(self, b: Rhs) -> Self::Output; }
#[lang = "bitor"] pub trait BitOr<Rhs = Self> { type Output; fn bitor(self, b: Rhs) -> Self::Output; }
#[lang = "bitxor"] pub trait BitXor<Rhs = Self> { type Output; fn bitxor(self, b: Rhs) -> Self::Output; }
#[lang = "shl"] pub trait Shl<Rhs = Self> { type Output; fn shl(self, b: Rhs) -> Self::Output; }
#[lang = "shr"] pub trait Shr<Rhs = Self> { type Output; fn shr(self, b: Rhs) -> Self::Output; }
#[lang = "not"] pub trait Not { type Output; fn not(self) -> Self::Output; }
#[lang = "bitand_assign"] pub trait BitAndAssign<Rhs = Self> { fn bitand_assign(&mut self, b: Rhs); }
#[lang = "bitor_assign"] pub trait BitOrAssign<Rhs = Self> { fn bitor_assign(&mut self, b: Rhs); }
#[lang = "bitxor_assign"] pub trait BitXorAssign<Rhs = Self> { fn bitxor_assign(&mut self, b: Rhs); }
#[lang = "shl_assign"] pub trait ShlAssign<Rhs = Self> { fn shl_assign(&mut self, b: Rhs); }
#[lang = "shr_assign"] pub trait ShrAssign<Rhs = Self> { fn shr_assign(&mut self, b: Rhs); }
impl<T: __Integer> BitAnd for T { type Output = T; fn bitand(self, b: T) -> T { self & b } }
impl<T: __Integer> BitOr for T { type Output = T; fn bitor(self, b: T) -> T { self | b } }
impl<T: __Integer> BitXor for T { type Output = T; fn bitxor(self, b: T) -> T { self ^ b } }
impl<T: __Integer> Shl for T { type Output = T; fn shl(self, b: T) -> T { self << b } }
impl<T: __Integer> Shr for T { type Output = T; fn shr(self, b: T) -> T { self >> b } }
impl<T: __Integer> Not for T { type Output = T; fn not(self) -> T { !self } }
impl Ordering {
    pub fn is_lt(self) -> bool { self == Ordering::Less }
    pub fn is_le(self) -> bool { self != Ordering::Greater }
    pub fn is_gt(self) -> bool { self == Ordering::Greater }
    pub fn is_ge(self) -> bool { self != Ordering::Less }
    pub fn is_eq(self) -> bool { self == Ordering::Equal }
    pub fn is_ne(self) -> bool { self != Ordering::Equal }
}
)rust";

/* what core's own option.rs, result.rs, mem, ptr, iter and ranges replace */
static constexpr std::string_view values = R"rust(
/* where a panic is */
pub struct Location<'a> { file: &'a str, line: u32, column: u32 }
impl Display for Location<'_> {
    fn fmt(&self, f: &mut Formatter) -> crate::fmt::Result { write!(f, "{}:{}:{}", self.file, self.line, self.column) }
}
pub trait From<T> { fn from(x: T) -> Self; }
impl<T> From<T> for T { fn from(x: T) -> T { x } }
pub trait Into<T> { fn into(self) -> T; }
impl<T, U: From<T>> Into<U> for T { fn into(self) -> U { U::from(self) } }
#[lang = "deref"] pub trait Deref { type Target: ?Sized; fn deref(&self) -> &Self::Target; }
impl<T: ?Sized> Deref for &T { type Target = T; fn deref(&self) -> &T { *self } }
impl<T: ?Sized> Deref for &mut T { type Target = T; fn deref(&self) -> &T { *self } }
#[lang = "deref_mut"] pub trait DerefMut: Deref { fn deref_mut(&mut self) -> &mut Self::Target; }
#[lang = "drop"] pub trait Drop { fn drop(&mut self); }
#[lang = "index"] pub trait Index<Idx: ?Sized> { type Output: ?Sized; fn index(&self, at: Idx) -> &Self::Output; }
#[lang = "index_mut"] pub trait IndexMut<Idx: ?Sized>: Index<Idx> { fn index_mut(&mut self, at: Idx) -> &mut Self::Output; }
pub trait IntoIterator {
    type Item;
    type IntoIter: Iterator<Item = Self::Item>;
    fn into_iter(self) -> Self::IntoIter;
}
impl<I: Iterator> IntoIterator for I {
    type Item = I::Item;
    type IntoIter = I;
    fn into_iter(self) -> I { self }
}
/* ---- Option, Result ---- */

/* (the lowering of ? and for knows their variants' order) */
#[rustc_diagnostic_item = "option_type"]
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
pub enum Option<T> { None, Some(T) }
impl<T> Option<T> {
    pub fn is_some(&self) -> bool { matches!(*self, Some(_)) }
    pub fn is_none(&self) -> bool { !self.is_some() }
    pub fn unwrap(self) -> T {
        match self {
            Some(value) => value,
            None => panic!("called `Option::unwrap()` on a `None` value"),
        }
    }
    pub fn expect(self, message: &str) -> T {
        match self { Some(value) => value, None => panic!("{}", message) }
    }
    pub fn unwrap_or(self, other: T) -> T {
        match self { Some(value) => value, None => other }
    }
    pub fn unwrap_or_default(self) -> T where T: Default {
        match self { Some(value) => value, None => T::default() }
    }
    pub fn or(self, other: Option<T>) -> Option<T> { if self.is_some() { self } else { other } }
    pub fn ok_or<E>(self, error: E) -> Result<T, E> {
        match self { Some(value) => Ok(value), None => Err(error) }
    }
    pub fn as_ref(&self) -> Option<&T> { match self { Some(value) => Some(value), None => None } }
    pub fn as_mut(&mut self) -> Option<&mut T> { match self { Some(value) => Some(value), None => None } }
    pub fn take(&mut self) -> Option<T> { replace(self, None) }
    pub fn replace(&mut self, value: T) -> Option<T> { replace(self, Some(value)) }
    pub fn insert(&mut self, value: T) -> &mut T {
        *self = Some(value);
        self.as_mut().unwrap()
    }
}
impl<T> Option<&T> {
    pub fn copied(self) -> Option<T> where T: Copy { match self { Some(value) => Some(*value), None => None } }
    pub fn cloned(self) -> Option<T> where T: Clone { match self { Some(value) => Some(value.clone()), None => None } }
}

#[rustc_diagnostic_item = "result_type"]
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
pub enum Result<T, E> { Ok(T), Err(E) }
impl<T, E> Result<T, E> {
    pub fn is_ok(&self) -> bool { matches!(*self, Ok(_)) }
    pub fn is_err(&self) -> bool { !self.is_ok() }
    pub fn ok(self) -> Option<T> { match self { Ok(value) => Some(value), Err(_) => None } }
    pub fn err(self) -> Option<E> { match self { Ok(_) => None, Err(error) => Some(error) } }
    pub fn unwrap(self) -> T where E: Debug {
        match self {
            Ok(value) => value,
            Err(error) => panic!("called `Result::unwrap()` on an `Err` value: {:?}", error),
        }
    }
    pub fn unwrap_err(self) -> E where T: Debug {
        match self {
            Ok(value) => panic!("called `Result::unwrap_err()` on an `Ok` value: {:?}", value),
            Err(error) => error,
        }
    }
    pub fn expect(self, message: &str) -> T where E: Debug {
        match self { Ok(value) => value, Err(error) => panic!("{}: {:?}", message, error) }
    }
    pub fn unwrap_or(self, other: T) -> T { match self { Ok(value) => value, Err(_) => other } }
    pub fn as_ref(&self) -> Result<&T, &E> {
        match self { Ok(value) => Ok(value), Err(error) => Err(error) }
    }
}

/* ---- mem, process ---- */

pub fn replace<T>(to: &mut T, value: T) -> T {
    let old = __read(to);
    __write(to, value);
    old
}
pub fn swap<T>(a: &mut T, b: &mut T) {
    let old = __read(a);
    __write(a, __read(b));
    __write(b, old);
}
pub unsafe fn read_volatile<T>(from: *const T) -> T { unsafe { volatile_load(from) } }
pub unsafe fn write_volatile<T>(to: *mut T, value: T) { unsafe { volatile_store(to, value) } }
pub fn take<T: Default>(from: &mut T) -> T { replace(from, T::default()) }
#[rustc_promotable]
pub fn size_of<T>() -> usize { __size_of::<T>() }
#[rustc_promotable]
pub fn align_of<T>() -> usize { __align_of::<T>() }
pub fn drop<T>(value: T) {}
pub fn null<T>() -> *const T { 0 as *const T }
pub fn null_mut<T>() -> *mut T { 0 as *mut T }

impl<T> *const T {
    pub fn is_null(self) -> bool { self as usize == 0 }
    pub unsafe fn add(self, n: usize) -> *const T { __offset(self, n) }
    pub unsafe fn sub(self, n: usize) -> *const T { __offset(self, n.wrapping_neg()) }
    pub unsafe fn offset(self, n: isize) -> *const T { __offset(self, n as usize) }
    pub unsafe fn read(self) -> T { *self }
}
impl<T> *mut T {
    pub fn is_null(self) -> bool { self as usize == 0 }
    pub unsafe fn add(self, n: usize) -> *mut T { __offset(self as *const T, n) as *mut T }
    pub unsafe fn sub(self, n: usize) -> *mut T { __offset(self as *const T, n.wrapping_neg()) as *mut T }
    pub unsafe fn offset(self, n: isize) -> *mut T { __offset(self as *const T, n as usize) as *mut T }
    pub unsafe fn read(self) -> T { *self }
    pub unsafe fn write(self, value: T) { *self = value; }
}
impl<T> Default for Option<T> { fn default() -> Option<T> { None } }

/* ---- iterators ---- */

pub trait Iterator {
    type Item;
    fn next(&mut self) -> Option<Self::Item>;
    fn size_hint(&self) -> (usize, Option<usize>) { (0, None) }
    fn count(mut self) -> usize where Self: Sized {
        let mut n = 0;
        while let Some(_) = self.next() { n += 1; }
        n
    }
    fn last(mut self) -> Option<Self::Item> where Self: Sized {
        let mut found = None;
        while let Some(x) = self.next() { found = Some(x); }
        found
    }
    fn nth(&mut self, n: usize) -> Option<Self::Item> {
        for _ in 0..n { self.next()?; }
        self.next()
    }
    fn enumerate(self) -> Enumerate<Self> where Self: Sized { Enumerate { of: self, at: 0 } }
    fn rev(self) -> Rev<Self> where Self: Sized { Rev { of: self } }
    fn zip<B>(self, other: B) -> Zip<Self, B> where Self: Sized { Zip { a: self, b: other } }
    fn chain(self, other: Self) -> Chain<Self> where Self: Sized { Chain { a: self, b: other } }
    fn take(self, n: usize) -> Take<Self> where Self: Sized { Take { of: self, left: n } }
    fn skip(self, n: usize) -> Skip<Self> where Self: Sized { Skip { of: self, left: n } }
    fn step_by(self, step: usize) -> StepBy<Self> where Self: Sized {
        assert!(step != 0);
        StepBy { of: self, skipped: step - 1, is_first: true }
    }
}
pub trait DoubleEndedIterator: Iterator { fn next_back(&mut self) -> Option<Self::Item>; }

pub struct Enumerate<I> { pub of: I, pub at: usize }
impl<I: Iterator> Iterator for Enumerate<I> {
    type Item = (usize, I::Item);
    fn next(&mut self) -> Option<(usize, I::Item)> {
        let x = self.of.next()?;
        self.at += 1;
        Some((self.at - 1, x))
    }
}
pub struct Rev<I> { pub of: I }
impl<I: DoubleEndedIterator> Iterator for Rev<I> {
    type Item = I::Item;
    fn next(&mut self) -> Option<I::Item> { self.of.next_back() }
}
pub struct Zip<A, B> { pub a: A, pub b: B }
impl<A: Iterator, B: Iterator> Iterator for Zip<A, B> {
    type Item = (A::Item, B::Item);
    fn next(&mut self) -> Option<(A::Item, B::Item)> {
        let x = self.a.next()?;
        let y = self.b.next()?;
        Some((x, y))
    }
}
pub struct Chain<I> { pub a: I, pub b: I }
impl<I: Iterator> Iterator for Chain<I> {
    type Item = I::Item;
    fn next(&mut self) -> Option<I::Item> {
        let x = self.a.next();
        if x.is_some() { x } else { self.b.next() }
    }
}
pub struct Take<I> { pub of: I, pub left: usize }
impl<I: Iterator> Iterator for Take<I> {
    type Item = I::Item;
    fn next(&mut self) -> Option<I::Item> {
        if self.left == 0 { return None; }
        self.left -= 1;
        self.of.next()
    }
}
pub struct Skip<I> { pub of: I, pub left: usize }
impl<I: Iterator> Iterator for Skip<I> {
    type Item = I::Item;
    fn next(&mut self) -> Option<I::Item> {
        let n = self.left;
        self.left = 0;
        self.of.nth(n)
    }
}
pub struct StepBy<I> { pub of: I, pub skipped: usize, pub is_first: bool }
impl<I: Iterator> Iterator for StepBy<I> {
    type Item = I::Item;
    fn next(&mut self) -> Option<I::Item> {
        if self.is_first {
            self.is_first = false;
            return self.of.next();
        }
        self.of.nth(self.skipped)
    }
}

#[derive(Clone, PartialEq, Eq)]
#[lang = "Range"]
pub struct Range<T> { pub start: T, pub end: T }
impl<T: __Integer> Iterator for Range<T> {
    type Item = T;
    fn next(&mut self) -> Option<T> {
        if self.start >= self.end { return None; }
        let x = self.start;
        self.start = x + 1;
        Some(x)
    }
}
impl<T: __Integer> DoubleEndedIterator for Range<T> {
    fn next_back(&mut self) -> Option<T> {
        if self.start >= self.end { return None; }
        self.end -= 1;
        Some(self.end)
    }
}
impl<T: PartialOrd> Range<T> {
    pub fn contains(&self, x: &T) -> bool { self.start <= *x && *x < self.end }
    pub fn is_empty(&self) -> bool { !(self.start < self.end) }
}
impl<T: __Integer> Range<T> {
    pub fn len(&self) -> usize {
        if self.is_empty() { 0 } else { __wrapping_sub(self.end, self.start) as usize }
    }
}
impl<T: Debug> Debug for Range<T> {
    fn fmt(&self, f: &mut Formatter) -> crate::fmt::Result {
        Debug::fmt(&self.start, f)?;
        f.write_str("..")?;
        Debug::fmt(&self.end, f)
    }
}

#[derive(Clone, PartialEq, Eq)]
#[lang = "RangeInclusive"]
pub struct RangeInclusive<T> { pub start: T, pub end: T, pub is_done: bool }
impl<T: __Integer> Iterator for RangeInclusive<T> {
    type Item = T;
    fn next(&mut self) -> Option<T> {
        if self.is_done || self.start > self.end { return None; }
        let x = self.start;
        if x == self.end { self.is_done = true; } else { self.start = x + 1; }
        Some(x)
    }
}
impl<T: __Integer> DoubleEndedIterator for RangeInclusive<T> {
    fn next_back(&mut self) -> Option<T> {
        if self.is_done || self.start > self.end { return None; }
        let x = self.end;
        if x == self.start { self.is_done = true; } else { self.end = x - 1; }
        Some(x)
    }
}
impl<T: PartialOrd> RangeInclusive<T> {
    pub fn contains(&self, x: &T) -> bool { self.start <= *x && *x <= self.end }
}
impl<T: Debug> Debug for RangeInclusive<T> {
    fn fmt(&self, f: &mut Formatter) -> crate::fmt::Result {
        Debug::fmt(&self.start, f)?;
        f.write_str("..=")?;
        Debug::fmt(&self.end, f)
    }
}

#[derive(Clone, Copy, PartialEq, Eq)]
#[lang = "RangeTo"]
pub struct RangeTo<T> { pub end: T }
#[derive(Clone, Copy, PartialEq, Eq)]
#[lang = "RangeToInclusive"]
pub struct RangeToInclusive<T> { pub end: T }
#[derive(Clone, Copy, PartialEq, Eq)]
#[lang = "RangeFull"]
pub struct RangeFull;

#[derive(Clone, PartialEq, Eq)]
#[lang = "RangeFrom"]
pub struct RangeFrom<T> { pub start: T }
impl<T: __Integer> Iterator for RangeFrom<T> {
    type Item = T;
    fn next(&mut self) -> Option<T> {
        let x = self.start;
        self.start = x + 1;
        Some(x)
    }
}
)rust";

static constexpr std::string_view traits = R"rust(
/* ---- what core's other files have of these traits ---- */

impl<T: __CloneParts> Clone for T { fn clone(&self) -> T { __clone_parts(self) } }
impl Default for &str { fn default() -> &str { "" } }
macro_rules! __default_tuples {
    () => {};
    ($first:ident $($rest:ident)*) => {
        impl<$first: Default, $($rest: Default),*> Default for ($first, $($rest,)*) {
            fn default() -> Self { ($first::default(), $($rest::default(),)*) }
        }
        __default_tuples!($($rest)*);
    };
}
__default_tuples!(A B C D E F G H I J K L);
impl<T: ?Sized + __EqualParts> PartialEq for T { fn eq(&self, other: &T) -> bool { __equal_parts(self, other) } }
impl<T: ?Sized + __TotalParts> Eq for T {}
impl<T: ?Sized + __CompareParts> PartialOrd for T {
    fn partial_cmp(&self, other: &T) -> Option<Ordering> {
        let variants = Ord::cmp(&__variant(self), &__variant(other));
        __compare_parts(self, other, Some(variants), Some(Ordering::Equal))
    }
}
impl<T: ?Sized + __OrderParts> Ord for T {
    fn cmp(&self, other: &T) -> Ordering {
        let variants = Ord::cmp(&__variant(self), &__variant(other));
        __order_parts(self, other, variants, Ordering::Equal)
    }
}

)rust";

/* what core's own slice and str have */
static constexpr std::string_view sequences = R"rust(
impl PartialEq for str {
    fn eq(&self, other: &str) -> bool { self.as_bytes() == other.as_bytes() }
}
impl Eq for str {}
impl<T: PartialEq> PartialEq for [T] {
    fn eq(&self, other: &[T]) -> bool {
        if self.len() != other.len() { return false; }
        for i in 0..self.len() { if self[i] != other[i] { return false; } }
        true
    }
}
impl<T: Eq> Eq for [T] {}
impl PartialOrd for str {
    fn partial_cmp(&self, other: &str) -> Option<Ordering> {
        self.as_bytes().partial_cmp(other.as_bytes())
    }
}
impl<T: PartialOrd> PartialOrd for [T] {
    fn partial_cmp(&self, other: &[T]) -> Option<Ordering> {
        for i in 0..min(self.len(), other.len()) {
            match self[i].partial_cmp(&other[i]) {
                Some(Ordering::Equal) => {}
                different => return different,
            }
        }
        self.len().partial_cmp(&other.len())
    }
}
impl<T: Ord> Ord for [T] { fn cmp(&self, other: &[T]) -> Ordering { __total(self, other) } }
pub fn __total<T: ?Sized + PartialOrd>(a: &T, b: &T) -> Ordering {
    match a.partial_cmp(b) { Some(order) => order, None => Ordering::Equal }
}
impl Ord for str { fn cmp(&self, other: &str) -> Ordering { __total(self, other) } }
/* ---- slices ---- */

pub struct Iter<T> { pub data: *const T, pub left: usize }
impl<T> Clone for Iter<T> {
    fn clone(&self) -> Iter<T> { Iter { data: self.data, left: self.left } }
}
impl<T> Iterator for Iter<T> {
    type Item = &T;
    fn size_hint(&self) -> (usize, Option<usize>) { (self.left, Some(self.left)) }
    fn next(&mut self) -> Option<&T> {
        if self.left == 0 { return None; }
        let x = self.data;
        self.left -= 1;
        self.data = __offset(x, 1);
        Some(unsafe { &*x })
    }
}
impl<T> DoubleEndedIterator for Iter<T> {
    fn next_back(&mut self) -> Option<&T> {
        if self.left == 0 { return None; }
        self.left -= 1;
        Some(unsafe { &*__offset(self.data, self.left) })
    }
}
pub struct IterMut<T> { pub data: *mut T, pub left: usize }
impl<T> Iterator for IterMut<T> {
    type Item = &mut T;
    fn size_hint(&self) -> (usize, Option<usize>) { (self.left, Some(self.left)) }
    fn next(&mut self) -> Option<&mut T> {
        if self.left == 0 { return None; }
        let x = self.data;
        self.left -= 1;
        self.data = __offset(x as *const T, 1) as *mut T;
        Some(unsafe { &mut *x })
    }
}
impl<T> DoubleEndedIterator for IterMut<T> {
    fn next_back(&mut self) -> Option<&mut T> {
        if self.left == 0 { return None; }
        self.left -= 1;
        Some(unsafe { &mut *(__offset(self.data as *const T, self.left) as *mut T) })
    }
}
/* the runs of `size` elements that start `step` apart */
pub struct Windows<T> { pub of: &[T], pub size: usize }
impl<T> Iterator for Windows<T> {
    type Item = &[T];
    fn size_hint(&self) -> (usize, Option<usize>) {
        let n = (self.of.len() + 1).saturating_sub(self.size);
        (n, Some(n))
    }
    fn next(&mut self) -> Option<&[T]> {
        if self.size > self.of.len() { return None; }
        let x = &self.of[..self.size];
        self.of = &self.of[1..];
        Some(x)
    }
}
pub struct Chunks<T> { pub of: &[T], pub size: usize }
impl<T> Iterator for Chunks<T> {
    type Item = &[T];
    fn size_hint(&self) -> (usize, Option<usize>) {
        let n = self.of.len() / self.size + (self.of.len() % self.size != 0) as usize;
        (n, Some(n))
    }
    fn next(&mut self) -> Option<&[T]> {
        if self.of.is_empty() { return None; }
        let size = min(self.size, self.of.len());
        let x = &self.of[..size];
        self.of = &self.of[size..];
        Some(x)
    }
}

impl<T> [T] {
    pub fn len(&self) -> usize { __length(self) }
    pub fn is_empty(&self) -> bool { self.len() == 0 }
    pub fn as_ptr(&self) -> *const T { __data(self) }
    pub fn as_mut_ptr(&mut self) -> *mut T { __data(self) as *mut T }
    pub fn iter(&self) -> Iter<T> { Iter { data: self.as_ptr(), left: self.len() } }
    pub fn iter_mut(&mut self) -> IterMut<T> { IterMut { data: self.as_mut_ptr(), left: self.len() } }
    pub fn windows(&self, size: usize) -> Windows<T> {
        assert!(size != 0);
        Windows { of: self, size: size }
    }
    pub fn chunks(&self, size: usize) -> Chunks<T> {
        assert!(size != 0);
        Chunks { of: self, size: size }
    }
    pub fn get(&self, i: usize) -> Option<&T> { if i < self.len() { Some(&self[i]) } else { None } }
    pub fn get_mut(&mut self, i: usize) -> Option<&mut T> {
        if i < self.len() { Some(&mut self[i]) } else { None }
    }
    pub fn first(&self) -> Option<&T> { self.get(0) }
    pub fn last(&self) -> Option<&T> { self.get(self.len().wrapping_sub(1)) }
    pub fn swap(&mut self, a: usize, b: usize) {
        let x = &mut self[a] as *mut T;
        let y = &mut self[b] as *mut T;
        unsafe {
            let old = *x;
            *x = *y;
            *y = old;
        }
    }
    pub fn reverse(&mut self) {
        let n = self.len();
        for i in 0..n / 2 { self.swap(i, n - 1 - i); }
    }
    pub fn split_at(&self, at: usize) -> (&[T], &[T]) { (&self[..at], &self[at..]) }
    pub fn contains(&self, x: &T) -> bool where T: PartialEq {
        for y in self { if *y == *x { return true; } }
        false
    }
    pub fn starts_with(&self, start: &[T]) -> bool where T: PartialEq {
        start.len() <= self.len() && self[..start.len()] == *start
    }
    pub fn ends_with(&self, end: &[T]) -> bool where T: PartialEq {
        end.len() <= self.len() && self[self.len() - end.len()..] == *end
    }
    pub fn fill(&mut self, x: T) where T: Clone { for i in 0..self.len() { self[i] = x.clone(); } }
    pub fn copy_from_slice(&mut self, from: &[T]) where T: Copy {
        assert!(self.len() == from.len());
        for i in 0..from.len() { self[i] = unsafe { *(&from[i] as *const T) }; }
    }
    pub fn is_sorted(&self) -> bool where T: PartialOrd {
        for i in 1..self.len() { if self[i] < self[i - 1] { return false; } }
        true
    }
    pub fn binary_search(&self, x: &T) -> Result<usize, usize> where T: Ord {
        let mut low = 0;
        let mut high = self.len();
        while low < high {
            let middle = low + (high - low) / 2;
            match self[middle].cmp(x) {
                Ordering::Equal => return Ok(middle),
                Ordering::Less => low = middle + 1,
                Ordering::Greater => high = middle,
            }
        }
        Err(low)
    }
    fn __sift(&mut self, start: usize, end: usize) where T: Ord {
        let mut root = start;
        loop {
            let mut child = 2 * root + 1;
            if child >= end { return; }
            if child + 1 < end && self[child].cmp(&self[child + 1]) == Ordering::Less { child += 1; }
            if self[root].cmp(&self[child]) != Ordering::Less { return; }
            self.swap(root, child);
            root = child;
        }
    }
    /* a heapsort */
    pub fn sort_unstable(&mut self) where T: Ord {
        let n = self.len();
        for i in (0..n / 2).rev() { self.__sift(i, n); }
        for end in (1..n).rev() {
            self.swap(0, end);
            self.__sift(0, end);
        }
    }
}

/* ---- str ---- */

#[derive(Clone)]
pub struct Chars { pub of: &[u8] }
impl Iterator for Chars {
    type Item = char;
    fn next(&mut self) -> Option<char> {
        if self.of.is_empty() { return None; }
        let first = self.of[0] as u32;
        let count = if first < 0x80 { 1 } else if first < 0xe0 { 2 } else if first < 0xf0 { 3 } else { 4 };
        let mut c = if count == 1 { first } else { first & 0x7f >> count };
        for i in 1..count { c = c << 6 | (self.of[i] & 0x3f) as u32; }
        self.of = &self.of[count..];
        Some(__transmute(c))
    }
}
impl DoubleEndedIterator for Chars {
    fn next_back(&mut self) -> Option<char> {
        if self.of.is_empty() { return None; }
        let mut at = self.of.len() - 1;
        while self.of[at] & 0xc0 == 0x80 { at -= 1; }
        let mut one = Chars { of: &self.of[at..] };
        self.of = &self.of[..at];
        one.next()
    }
}
#[derive(Clone)]
pub struct CharIndices { pub of: Chars, pub at: usize }
impl Iterator for CharIndices {
    type Item = (usize, char);
    fn next(&mut self) -> Option<(usize, char)> {
        let at = self.at;
        let c = self.of.next()?;
        self.at += c.len_utf8();
        Some((at, c))
    }
}
#[derive(Clone)]
pub struct Bytes { pub of: &[u8] }
impl Iterator for Bytes {
    type Item = u8;
    fn size_hint(&self) -> (usize, Option<usize>) {
        let n = self.of.len();
        (n, Some(n))
    }
    fn next(&mut self) -> Option<u8> {
        if self.of.is_empty() { return None; }
        let x = self.of[0];
        self.of = &self.of[1..];
        Some(x)
    }
}
impl str {
    pub fn as_bytes(&self) -> &[u8] { __transmute(self) }
    pub fn len(&self) -> usize { self.as_bytes().len() }
    pub fn is_empty(&self) -> bool { self.len() == 0 }
    pub fn as_ptr(&self) -> *const u8 { self.as_bytes().as_ptr() }
    pub fn chars(&self) -> Chars { Chars { of: self.as_bytes() } }
    pub fn char_indices(&self) -> CharIndices { CharIndices { of: self.chars(), at: 0 } }
    pub fn bytes(&self) -> Bytes { Bytes { of: self.as_bytes() } }
    pub fn starts_with(&self, start: &str) -> bool { self.as_bytes().starts_with(start.as_bytes()) }
    pub fn ends_with(&self, end: &str) -> bool { self.as_bytes().ends_with(end.as_bytes()) }
}
)rust";

/* ---- std's printing and panics ---- */

static constexpr std::string_view printing = R"rust(
/* C's stdout, or a file descriptor: a panic ends the process without a flush
   of its own */
pub struct __Stream(i32);
impl crate::fmt::Write for __Stream {
    fn write_str(&mut self, s: &str) -> crate::fmt::Result {
        if self.0 == 1 {
            unsafe { fwrite(s.as_ptr(), 1, s.len(), stdout); }
        } else {
            unsafe { write(self.0, s.as_ptr(), s.len()); }
        }
        Ok(())
    }
}
pub fn __print(stream: i32, args: Arguments, place: &'static Location<'static>) {
    if let Err(_) = crate::fmt::write(&mut __Stream(stream), args) {
        __panic_text("a formatting trait implementation returned an error when the underlying stream did not", place)
    }
}

)rust";

/* a panic ends the process */
static constexpr std::string_view ending_panics = R"rust(
/* the test that this process runs (testing.cpp), or empty */
pub static mut __TEST: &str = "";
pub fn __run_test(name: &'static str, call: fn(fn()) -> i32, function: fn()) -> i32 {
    unsafe { __TEST = name; }
    call(function)
}
/* (what a panic at compile time is known by) */
pub fn __open_panic(place: &'static Location<'static>) -> __Stream {
    let mut to = __Stream(2);
    let test = unsafe { __TEST };
    if test.is_empty() {
        let _ = to.write_str("thread 'main");
    } else {
        let _ = to.write_str("\nthread '");
        let _ = to.write_str(test);
    }
    let _ = to.write_str("' panicked at ");
    let _ = crate::fmt::write(&mut to, format_args!("{}:\n", place));
    to
}
pub fn __panic_text(message: &str, place: &'static Location<'static>) -> ! {
    let mut to = __open_panic(place);
    let _ = to.write_str(message);
    let _ = to.write_str("\n");
    exit(101)
}
/* panic!(a), before 2021 */
pub use crate::__values::*;
pub fn __panic(message: Arguments, place: &'static Location<'static>) -> ! {
    let mut to = __open_panic(place);
    let _ = crate::fmt::write(&mut to, message);
    let _ = to.write_str("\n");
    exit(101)
}
)rust";

/* ... or is std's, or that of the program */
static constexpr std::string_view newer_panics = R"rust(
pub use crate::__values::*;
extern "Rust" {
    fn panic_impl(info: &crate::panic::PanicInfo<'_>) -> !;
    fn __run_test(name: &'static str, call: fn(fn()) -> i32, function: fn()) -> i32;
}
pub fn __panic(message: Arguments, place: &'static Location<'static>) -> ! {
    unsafe { panic_impl(&crate::panic::PanicInfo::new(&message, place, true, false)) }
}
pub fn __panic_text(message: &'static str, place: &'static Location<'static>) -> ! {
    __panic(Arguments::from_str(message), place)
}
)rust";

static constexpr std::string_view assertions = R"rust(
pub fn __assert_failed(operator: &str, a: &dyn Debug, b: &dyn Debug, message: Option<Arguments>, place: &'static Location<'static>) -> ! {
    match message {
        None => __panic(format_args!("assertion `left {} right` failed\n  left: {:?}\n right: {:?}", operator, a, b), place),
        Some(m) => __panic(format_args!("assertion `left {} right` failed: {}\n  left: {:?}\n right: {:?}", operator, m, a, b), place),
    }
}
/* a pattern, as assert_matches! prints it */
pub struct __Text<'a>(pub &'a str);
impl Debug for __Text<'_> { fn fmt(&self, f: &mut Formatter) -> crate::fmt::Result { f.write_str(self.0) } }
pub fn __index_out_of_bounds(index: usize, length: usize, place: &'static Location<'static>) -> ! {
    __panic(format_args!("index out of bounds: the len is {} but the index is {}", length, index), place)
}
pub fn __range_out_of_bounds(start: usize, end: usize, length: usize, place: &'static Location<'static>) -> ! {
    if start > end {
        __panic(format_args!("slice index starts at {} but ends at {}", start, end), place)
    }
    __panic(format_args!("range end index {} out of range for slice of length {}", end, length), place)
}

/* derive(Debug): a type's name, its fields' names, if they have any, and them */
pub fn __debug_parts(f: &mut Formatter, name: &str, names: &[&str], values: &[&dyn Debug]) -> crate::fmt::Result {
    if names.is_empty() {
        let mut to = f.debug_tuple(name);
        for i in 0..values.len() { to.field(values[i]); }
        return to.finish();
    }
    let mut to = f.debug_struct(name);
    for i in 0..values.len() { to.field(names[i], values[i]); }
    to.finish()
}
)rust";

/* ---- the stand-in's fmt ---- */

static constexpr std::string_view formatting = R"rust(
pub mod fmt {
use crate::__library::*;
use self::rt::v1::{Alignment, Count};
pub type Result = crate::__library::Result<(), Error>;
#[derive(Debug, Default, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
pub struct Error;

/* what format_args! writes */
pub mod rt {
    pub mod v1 {
        #[derive(Clone, Copy)]
        pub struct Argument { pub position: usize, pub format: FormatSpec }
        #[derive(Clone, Copy)]
        pub struct FormatSpec {
            pub fill: char, pub align: Alignment, pub flags: u32, pub precision: Count, pub width: Count,
        }
        #[derive(Clone, Copy, PartialEq, Eq)]
        pub enum Alignment { Left, Right, Center, Unknown }
        #[derive(Clone, Copy)]
        pub enum Count { Is(usize), Param(usize), Implied }
    }
}
pub struct __Opaque;
#[derive(Clone, Copy)]
pub struct ArgumentV1 { value: &__Opaque, formatter: fn(&__Opaque, &mut Formatter) -> Result }
impl ArgumentV1 {
    pub fn new<T>(x: &T, f: fn(&T, &mut Formatter) -> Result) -> ArgumentV1 {
        ArgumentV1 { value: __transmute(x), formatter: __transmute(f) }
    }
    pub fn from_usize(x: &usize) -> ArgumentV1 { ArgumentV1::new(x, Display::fmt) }
}
#[derive(Clone, Copy)]
pub struct Arguments { pieces: &[&str], specs: &[rt::v1::Argument], args: &[ArgumentV1] }
impl Arguments {
    pub fn new_v1(pieces: &[&str], args: &[ArgumentV1]) -> Arguments {
        Arguments { pieces: pieces, specs: &[], args: args }
    }
    pub fn new_v1_formatted(pieces: &[&str], args: &[ArgumentV1], specs: &[rt::v1::Argument]) -> Arguments {
        Arguments { pieces: pieces, specs: specs, args: args }
    }
    fn count(&self, n: Count) -> Option<usize> {
        match n {
            Count::Is(n) => Some(n),
            Count::Param(at) => Some(*__transmute::<&__Opaque, &usize>(self.args[at].value)),
            Count::Implied => None,
        }
    }
}
impl Display for Arguments { fn fmt(&self, f: &mut Formatter) -> Result { write(f.buf, *self) } }
impl Debug for Arguments { fn fmt(&self, f: &mut Formatter) -> Result { write(f.buf, *self) } }

pub trait Write {
    fn write_str(&mut self, s: &str) -> Result;
    fn write_char(&mut self, c: char) -> Result {
        let mut bytes = [0u8; 4];
        let count = __encode(c, &mut bytes);
        self.write_str(__transmute(&bytes[..count]))
    }
    fn write_fmt(mut self: &mut Self, args: Arguments) -> Result { write(&mut self, args) }
}
impl<W: ?Sized + Write> Write for &mut W {
    fn write_str(&mut self, s: &str) -> Result { (**self).write_str(s) }
    fn write_char(&mut self, c: char) -> Result { (**self).write_char(c) }
    fn write_fmt(&mut self, args: Arguments) -> Result { (**self).write_fmt(args) }
}
pub fn write(to: &mut dyn Write, args: Arguments) -> Result {
    let mut f = Formatter { flags: 0, fill: ' ', align: Alignment::Unknown, width: None, precision: None, buf: to };
    let count = if args.specs.is_empty() { args.args.len() } else { args.specs.len() };
    for i in 0..count {
        f.buf.write_str(args.pieces[i])?;
        let mut from = i;
        if !args.specs.is_empty() {
            let spec = args.specs[i].format;
            from = args.specs[i].position;
            f.fill = spec.fill;
            f.align = spec.align;
            f.flags = spec.flags;
            f.width = args.count(spec.width);
            f.precision = args.count(spec.precision);
        }
        (args.args[from].formatter)(args.args[from].value, &mut f)?;
    }
    if args.pieces.len() > count { f.buf.write_str(args.pieces[count])?; }
    Ok(())
}

/* flags: 1 +, 2 -, 4 #, 8 0, 16 x?, 32 X? */
pub struct Formatter {
    flags: u32, fill: char, align: Alignment, width: Option<usize>, precision: Option<usize>, buf: &mut dyn Write,
}
impl Write for Formatter {
    fn write_str(&mut self, s: &str) -> Result { self.buf.write_str(s) }
    fn write_char(&mut self, c: char) -> Result { self.buf.write_char(c) }
    fn write_fmt(&mut self, args: Arguments) -> Result { write(self.buf, args) }
}
impl Formatter {
    pub fn write_str(&mut self, s: &str) -> Result { self.buf.write_str(s) }
    pub fn write_fmt(&mut self, args: Arguments) -> Result { write(self.buf, args) }
    pub fn fill(&self) -> char { self.fill }
    pub fn width(&self) -> Option<usize> { self.width }
    pub fn precision(&self) -> Option<usize> { self.precision }
    pub fn sign_plus(&self) -> bool { self.flags & 1 != 0 }
    pub fn sign_minus(&self) -> bool { self.flags & 2 != 0 }
    pub fn alternate(&self) -> bool { self.flags & 4 != 0 }
    pub fn sign_aware_zero_pad(&self) -> bool { self.flags & 8 != 0 }
    fn repeat(&mut self, c: char, n: usize) -> Result {
        for _ in 0..n { self.buf.write_char(c)?; }
        Ok(())
    }
    /* the fill before what fills `count` of the width; the rest goes behind */
    fn open(&mut self, count: usize, usual: Alignment) -> crate::__library::Result<usize, Error> {
        let room = self.width.unwrap_or(0).saturating_sub(count);
        let align = if self.align == Alignment::Unknown { usual } else { self.align };
        let before = match align { Alignment::Left => 0, Alignment::Center => room / 2, _ => room };
        self.repeat(self.fill, before)?;
        Ok(room - before)
    }
    pub fn pad(&mut self, s: &str) -> Result {
        if self.width.is_none() && self.precision.is_none() { return self.write_str(s); }
        let most = self.precision.unwrap_or(s.len());
        let mut shown = s;
        let mut count = 0;
        for (at, _) in s.char_indices() {
            if count == most {
                shown = __transmute(&s.as_bytes()[..at]);
                break;
            }
            count += 1;
        }
        let after = self.open(count, Alignment::Left)?;
        self.write_str(shown)?;
        self.repeat(self.fill, after)
    }
    pub fn pad_integral(&mut self, is_nonnegative: bool, prefix: &str, digits: &str) -> Result {
        let sign = if !is_nonnegative { "-" } else if self.sign_plus() { "+" } else { "" };
        let prefix = if self.alternate() { prefix } else { "" };
        let count = sign.len() + prefix.len() + digits.len();
        if self.sign_aware_zero_pad() {
            self.write_str(sign)?;
            self.write_str(prefix)?;
            self.repeat('0', self.width.unwrap_or(0).saturating_sub(count))?;
            return self.write_str(digits);
        }
        let after = self.open(count, Alignment::Right)?;
        self.write_str(sign)?;
        self.write_str(prefix)?;
        self.write_str(digits)?;
        self.repeat(self.fill, after)
    }
    pub fn debug_struct(&mut self, name: &str) -> DebugStruct {
        DebugStruct { result: self.write_str(name), of: DebugInner { f: self, has_fields: false } }
    }
    pub fn debug_tuple(&mut self, name: &str) -> DebugTuple {
        DebugTuple { result: self.write_str(name), of: DebugInner { f: self, has_fields: false }, count: 0, has_name: !name.is_empty() }
    }
    pub fn debug_list(&mut self) -> DebugList {
        DebugList { result: self.write_str("["), of: DebugInner { f: self, has_fields: false } }
    }
}

/* indents each line for {:#?} */
struct Indented { to: &mut dyn Write, is_at_start: bool }
impl Write for Indented {
    fn write_str(&mut self, s: &str) -> Result {
        let bytes = s.as_bytes();
        let mut from = 0;
        for i in 0..bytes.len() {
            if self.is_at_start { self.to.write_str("    ")?; }
            self.is_at_start = bytes[i] == b'\n';
            if self.is_at_start || i + 1 == bytes.len() {
                self.to.write_str(__transmute(&bytes[from..i + 1]))?;
                from = i + 1;
            }
        }
        Ok(())
    }
}
struct DebugInner { f: &mut Formatter, has_fields: bool }
impl DebugInner {
    /* one more field behind `open`, or a comma */
    fn field(&mut self, open: &str, wide_open: &str, name: &str, value: &dyn Debug) -> Result {
        if self.f.alternate() {
            if !self.has_fields { self.f.write_str(wide_open)?; }
            let mut to = Indented { to: self.f.buf, is_at_start: true };
            let mut inner = Formatter {
                flags: self.f.flags, fill: self.f.fill, align: self.f.align, width: self.f.width,
                precision: self.f.precision, buf: &mut to,
            };
            if !name.is_empty() {
                inner.write_str(name)?;
                inner.write_str(": ")?;
            }
            value.fmt(&mut inner)?;
            inner.write_str(",\n")?;
        } else {
            self.f.write_str(if self.has_fields { ", " } else { open })?;
            if !name.is_empty() {
                self.f.write_str(name)?;
                self.f.write_str(": ")?;
            }
            value.fmt(self.f)?;
        }
        self.has_fields = true;
        Ok(())
    }
}
pub struct DebugStruct { of: DebugInner, result: Result }
impl DebugStruct {
    pub fn field(&mut self, name: &str, value: &dyn Debug) -> &mut DebugStruct {
        if self.result.is_ok() { self.result = self.of.field(" { ", " {\n", name, value); }
        self
    }
    pub fn finish(&mut self) -> Result {
        if self.of.has_fields && self.result.is_ok() {
            self.result = self.of.f.write_str(if self.of.f.alternate() { "}" } else { " }" });
        }
        self.result
    }
}
pub struct DebugTuple { of: DebugInner, result: Result, count: usize, has_name: bool }
impl DebugTuple {
    pub fn field(&mut self, value: &dyn Debug) -> &mut DebugTuple {
        if self.result.is_ok() { self.result = self.of.field("(", "(\n", "", value); }
        self.count += 1;
        self
    }
    pub fn finish(&mut self) -> Result {
        if self.count > 0 && self.result.is_ok() {
            let is_alone = self.count == 1 && !self.has_name && !self.of.f.alternate();
            self.result = self.of.f.write_str(if is_alone { ",)" } else { ")" });
        }
        self.result
    }
}
pub struct DebugList { of: DebugInner, result: Result }
impl DebugList {
    pub fn entry(&mut self, value: &dyn Debug) -> &mut DebugList {
        if self.result.is_ok() { self.result = self.of.field("", "\n", "", value); }
        self
    }
    pub fn finish(&mut self) -> Result {
        self.result?;
        self.of.f.write_str("]")
    }
}

pub trait Display { fn fmt(&self, f: &mut Formatter) -> Result; }
#[rustc_diagnostic_item = "debug_trait"]
pub trait Debug { fn fmt(&self, f: &mut Formatter) -> Result; }
pub trait LowerHex { fn fmt(&self, f: &mut Formatter) -> Result; }
pub trait UpperHex { fn fmt(&self, f: &mut Formatter) -> Result; }
pub trait Octal { fn fmt(&self, f: &mut Formatter) -> Result; }
pub trait Binary { fn fmt(&self, f: &mut Formatter) -> Result; }
pub trait Pointer { fn fmt(&self, f: &mut Formatter) -> Result; }
/* (no number has these here) */
pub trait LowerExp { fn fmt(&self, f: &mut Formatter) -> Result; }
pub trait UpperExp { fn fmt(&self, f: &mut Formatter) -> Result; }

fn integer(f: &mut Formatter, is_negative: bool, value: u128, base: u64, ten: u8, prefix: &str) -> Result {
    let mut digits = [0u8; 128];
    let mut at = 128;
    let mut left = value;
    loop {
        let low = left as u64;
        let is_word = left >> 64 == 0;
        let digit = if is_word { (low % base) as u8 } else { (left % base as u128) as u8 };
        at -= 1;
        digits[at] = if digit < 10 { b'0' + digit } else { ten + digit - 10 };
        left = if is_word { (low / base) as u128 } else { left / base as u128 };
        if left == 0 { break; }
    }
    f.pad_integral(!is_negative, prefix, __transmute(&digits[at..]))
}
impl<T: __Integer> Display for T {
    fn fmt(&self, f: &mut Formatter) -> Result {
        let x = *self;
        let is_negative = x < 0;
        integer(f, is_negative, if is_negative { __wrapping_sub(0, x as u128) } else { x as u128 }, 10, 0, "")
    }
}
impl<T: __Integer> LowerHex for T { fn fmt(&self, f: &mut Formatter) -> Result { integer(f, false, __bits(*self), 16, b'a', "0x") } }
impl<T: __Integer> UpperHex for T { fn fmt(&self, f: &mut Formatter) -> Result { integer(f, false, __bits(*self), 16, b'A', "0x") } }
impl<T: __Integer> Octal for T { fn fmt(&self, f: &mut Formatter) -> Result { integer(f, false, __bits(*self), 8, 0, "0o") } }
impl<T: __Integer> Binary for T { fn fmt(&self, f: &mut Formatter) -> Result { integer(f, false, __bits(*self), 2, 0, "0b") } }
impl<T: __Integer> Debug for T {
    fn fmt(&self, f: &mut Formatter) -> Result {
        if f.flags & 16 != 0 { LowerHex::fmt(self, f) } else if f.flags & 32 != 0 { UpperHex::fmt(self, f) } else { Display::fmt(self, f) }
    }
}

/* x's shortest digits that read back as x: "d.ddde+dd" in `to` */
pub fn __shortest(x: f64, is_single: bool, to: &mut [u8; 40]) {
    for digits in 0..18i32 {
        unsafe {
            snprintf(to.as_mut_ptr(), 40, b"%.*e\0".as_ptr(), digits, x);
            let back = if is_single {
                strtof(to.as_ptr(), 0 as *mut *mut u8) as f64
            } else {
                strtod(to.as_ptr(), 0 as *mut *mut u8)
            };
            if back == x { return; }
        }
    }
}
pub fn __float(f: &mut Formatter, x: f64, is_single: bool, is_debug: bool) -> Result {
    let is_negative = x.is_sign_negative() && !x.is_nan();
    let x = x.abs();
    if !x.is_finite() {
        if x.is_nan() { return Formatter { flags: f.flags & !1, buf: f.buf, ..*f }.pad_integral(true, "", "NaN"); }
        return f.pad_integral(!is_negative, "", "inf");
    }
    let mut out = [0u8; 1100];
    if let Some(digits) = f.precision {
        let digits = min(digits, 700) as i32;
        let count = unsafe { snprintf(out.as_mut_ptr(), 1100, b"%.*f\0".as_ptr(), digits, x) };
        return f.pad_integral(!is_negative, "", __transmute(&out[..count as usize]));
    }
    let mut text = [0u8; 40];
    __shortest(x, is_single, &mut text);
    let mut digits = [0u8; 20];
    let mut count = 0;
    let mut at = 0;
    while text[at] != b'e' {
        if text[at] != b'.' {
            digits[count] = text[at];
            count += 1;
        }
        at += 1;
    }
    let is_small = text[at + 1] == b'-';
    let mut exponent = 0;
    at += 2;
    while text[at] != 0 {
        exponent = exponent * 10 + (text[at] - b'0') as i32;
        at += 1;
    }
    if is_small { exponent = -exponent; }
    let mut n = 0;
    if is_debug && x != 0.0 && (exponent < -5 || exponent >= 16) {
        out[0] = digits[0];
        n = 1;
        if count > 1 { out[1] = b'.'; n = 2; }
        for i in 1..count { out[n] = digits[i]; n += 1; }
        let written = unsafe {
            snprintf(out.as_mut_ptr().add(n), 100, b"e%d\0".as_ptr(), exponent)
        };
        return f.pad_integral(!is_negative, "", __transmute(&out[..n + written as usize]));
    }
    if exponent < 0 {
        out[0] = b'0';
        out[1] = b'.';
        n = 2;
        for _ in 1..-exponent { out[n] = b'0'; n += 1; }
        for i in 0..count { out[n] = digits[i]; n += 1; }
    } else {
        let whole = exponent as usize + 1;
        for i in 0..max(whole, count) {
            if i == whole { out[n] = b'.'; n += 1; }
            out[n] = if i < count { digits[i] } else { b'0' };
            n += 1;
        }
        if is_debug && count <= whole {
            out[n] = b'.';
            out[n + 1] = b'0';
            n += 2;
        }
    }
    f.pad_integral(!is_negative, "", __transmute(&out[..n]))
}
impl Display for f64 { fn fmt(&self, f: &mut Formatter) -> Result { __float(f, *self, false, false) } }
impl Display for f32 { fn fmt(&self, f: &mut Formatter) -> Result { __float(f, *self as f64, true, false) } }
impl Debug for f64 { fn fmt(&self, f: &mut Formatter) -> Result { __float(f, *self, false, true) } }
impl Debug for f32 { fn fmt(&self, f: &mut Formatter) -> Result { __float(f, *self as f64, true, true) } }

impl Display for str { fn fmt(&self, f: &mut Formatter) -> Result { f.pad(self) } }
impl Display for bool { fn fmt(&self, f: &mut Formatter) -> Result { f.pad(if *self { "true" } else { "false" }) } }
impl Debug for bool { fn fmt(&self, f: &mut Formatter) -> Result { Display::fmt(self, f) } }
impl Display for char {
    fn fmt(&self, f: &mut Formatter) -> Result {
        let mut bytes = [0u8; 4];
        let count = __encode(*self, &mut bytes);
        f.pad(__transmute(&bytes[..count]))
    }
}
fn escaped(f: &mut Formatter, c: char, quote: char) -> Result {
    let short = match c {
        '\0' => '0',
        '\t' => 't',
        '\n' => 'n',
        '\r' => 'r',
        '\\' => '\\',
        _ => if c == quote { c } else { '\0' },
    };
    if short != '\0' {
        f.buf.write_char('\\')?;
        f.buf.write_char(short)
    } else if (c as u32) < 32 || c as u32 == 127 {
        write!(f, "\\u{{{:x}}}", c as u32)
    } else {
        f.buf.write_char(c)
    }
}
impl Debug for char {
    fn fmt(&self, f: &mut Formatter) -> Result {
        f.write_str("'")?;
        escaped(f, *self, '\'')?;
        f.write_str("'")
    }
}
impl Debug for str {
    fn fmt(&self, f: &mut Formatter) -> Result {
        f.write_str("\"")?;
        for c in self.chars() { escaped(f, c, '"')?; }
        f.write_str("\"")
    }
}
impl Debug for ! { fn fmt(&self, _: &mut Formatter) -> Result { *self } }
impl Display for ! { fn fmt(&self, _: &mut Formatter) -> Result { *self } }
impl Debug for () { fn fmt(&self, f: &mut Formatter) -> Result { f.pad("()") } }
macro_rules! tuple {
    () => ();
    ($first:ident $($name:ident)*) => (
        impl<$first: Debug, $($name: Debug),*> Debug for ($first, $($name,)*) {
            fn fmt(&self, f: &mut Formatter) -> Result {
                let ($first, $($name,)*) = self;
                let mut to = f.debug_tuple("");
                to.field($first);
                $(to.field($name);)*
                to.finish()
            }
        }
        tuple! { $($name)* }
    )
}
tuple! { T0 T1 T2 T3 T4 T5 T6 T7 T8 T9 T10 T11 }
impl<T: Debug> Debug for [T] {
    fn fmt(&self, f: &mut Formatter) -> Result {
        let mut to = f.debug_list();
        for i in 0..self.len() { to.entry(&self[i]); }
        to.finish()
    }
}
impl<T: Debug, const N: usize> Debug for [T; N] { fn fmt(&self, f: &mut Formatter) -> Result { Debug::fmt(&self[..], f) } }
impl<T: ?Sized + Display> Display for &T { fn fmt(&self, f: &mut Formatter) -> Result { Display::fmt(*self, f) } }
impl<T: ?Sized + Display> Display for &mut T { fn fmt(&self, f: &mut Formatter) -> Result { Display::fmt(*self, f) } }
impl<T: ?Sized + Debug> Debug for &T { fn fmt(&self, f: &mut Formatter) -> Result { Debug::fmt(*self, f) } }
impl<T: ?Sized + Debug> Debug for &mut T { fn fmt(&self, f: &mut Formatter) -> Result { Debug::fmt(*self, f) } }
fn pointer(f: &mut Formatter, at: usize) -> Result {
    let is_wide = f.alternate();
    let mut inner = Formatter { flags: f.flags | 4, buf: f.buf, ..*f };
    if is_wide {
        inner.flags |= 8;
        if inner.width.is_none() { inner.width = Some(18); }
    }
    LowerHex::fmt(&at, &mut inner)
}
impl<T> Pointer for *const T { fn fmt(&self, f: &mut Formatter) -> Result { pointer(f, *self as usize) } }
impl<T> Pointer for *mut T { fn fmt(&self, f: &mut Formatter) -> Result { pointer(f, *self as usize) } }
impl<T> Pointer for &T { fn fmt(&self, f: &mut Formatter) -> Result { pointer(f, *self as *const T as usize) } }
impl<T> Debug for *const T { fn fmt(&self, f: &mut Formatter) -> Result { Pointer::fmt(self, f) } }
impl<T> Debug for *mut T { fn fmt(&self, f: &mut Formatter) -> Result { Pointer::fmt(self, f) } }
}
)rust";

/* the modules a program names the library by.  The library itself is one that
   it cannot */
/* the end of __library, and the modules core's files are the others of */
static constexpr std::string_view own_modules = R"rust(
}
pub mod marker {
    pub use crate::__library::{Sized, Send, Sync, Copy};
    #[lang = "phantom_data"] pub struct PhantomData<T: ?Sized>;
    #[lang = "reborrow"] pub trait Reborrow {}
    #[lang = "coerce_shared"] pub trait CoerceShared<Target: Copy>: Reborrow {}
}
pub mod clone { pub use crate::__library::Clone; }
pub mod default { pub use crate::__library::Default; }
pub mod cmp {
    pub use crate::__library::{PartialEq, Eq, PartialOrd, Ord, Ordering, min, max};
}
/* (what `async` and coroutines are written with, as little as they need) */
pub mod pin {
    #[lang = "pin"]
    #[repr(transparent)]
    pub struct Pin<P> { pub __pointer: P }
    #[lang = "unpin"]
    pub auto trait Unpin {}
    impl<'a, T> crate::__library::Deref for Pin<&'a mut T> {
        type Target = T;
        fn deref(&self) -> &T { &*self.__pointer }
    }
    impl<'a, T> crate::__library::DerefMut for Pin<&'a mut T> {
        fn deref_mut(&mut self) -> &mut T { &mut *self.__pointer }
    }
    impl<'a, T> Pin<&'a mut T> {
        pub fn new(of: &'a mut T) -> Self { Pin { __pointer: of } }
        pub unsafe fn new_unchecked(of: &'a mut T) -> Self { Pin { __pointer: of } }
        pub unsafe fn get_unchecked_mut(self) -> &'a mut T { self.__pointer }
        pub fn as_mut(&mut self) -> Pin<&mut T> { Pin { __pointer: &mut *self.__pointer } }
    }
}
pub mod future {
    #[lang = "future_trait"]
    pub trait Future {
        type Output;
        #[lang = "poll"]
        fn poll(self: crate::pin::Pin<&mut Self>, cx: &mut crate::task::Context<'_>) -> crate::task::Poll<Self::Output>;
    }
}
pub mod task {
    #[lang = "Poll"]
    pub enum Poll<T> { Ready(T), Pending }
    pub struct Waker(());
    impl Waker {
        pub const fn noop() -> &'static Waker { static NOOP: Waker = Waker(()); &NOOP }
    }
    #[lang = "Context"]
    pub struct Context<'a> { __waker: &'a Waker }
    impl<'a> Context<'a> {
        pub const fn from_waker(waker: &'a Waker) -> Self { Context { __waker: waker } }
        pub const fn waker(&self) -> &'a Waker { self.__waker }
    }
}
pub mod ops {
    #[lang = "coroutine_state"]
    pub enum CoroutineState<Y, R> { Yielded(Y), Complete(R) }
    #[lang = "coroutine"]
    #[unstable(feature = "coroutine_trait", issue = "43122")]
    pub trait Coroutine<R = ()> {
        type Yield;
        type Return;
        fn resume(self: crate::pin::Pin<&mut Self>, arg: R) -> CoroutineState<Self::Yield, Self::Return>;
    }
    pub use crate::__library::{Deref, DerefMut, Add, Sub, Mul, Div, Rem, BitAnd, BitOr, BitXor,
        Shl, Shr, Neg, Not, AddAssign, SubAssign, MulAssign, DivAssign,
        RemAssign, BitAndAssign, BitOrAssign, BitXorAssign, ShlAssign,
        ShrAssign, Fn, FnMut, FnOnce, Range, RangeInclusive, RangeFrom,
        RangeTo, RangeToInclusive, RangeFull, Index, IndexMut, Drop};
}
pub mod prelude {
    pub use crate::__library::{Sized, Send, Sync, Copy, Eq, Clone, Default, Fn,
        FnMut, FnOnce, Drop,
        PartialEq, PartialOrd, Ord, Iterator, DoubleEndedIterator, drop,
        From, Into, IntoIterator};
    pub use crate::__library::Option::{self, Some, None};
    pub use crate::__library::Result::{self, Ok, Err};
}
pub mod convert { pub use crate::__library::{From, Into}; pub const fn identity<T>(x: T) -> T { x } }
pub mod option { pub use crate::__library::Option; }
pub mod result { pub use crate::__library::Result; }
pub mod mem {
    pub use crate::__library::{replace, swap, take, size_of, align_of, transmute, drop};
}
pub mod ptr { pub use crate::__library::{null, null_mut, read_volatile, write_volatile}; }
pub mod iter {
    pub use crate::__library::{Iterator, DoubleEndedIterator, IntoIterator, Enumerate, Rev,
        Zip, Chain, Take, Skip, StepBy};
}
)rust";

/* the same with core's own files: what of them the rest here uses, and them */
static constexpr std::string_view core_modules = R"rust(
use crate::panic::Location;
pub use crate::marker::{Sized, Send, Sync, Copy, Unpin, PhantomData};
pub use crate::clone::Clone;
pub use crate::default::Default;
pub use crate::cmp::{PartialEq, Eq, PartialOrd, Ord, Ordering, Reverse, min, max};
pub use crate::ops::*;
pub use crate::option::Option::{self, Some, None};
pub use crate::result::Result::{self, Ok, Err};
pub use crate::iter::{Iterator, DoubleEndedIterator, ExactSizeIterator, IntoIterator};
pub use crate::mem::drop;
}
pub mod prelude {
    pub mod v1;
    pub use self::v1::*;
    pub use crate::convert::{TryFrom, TryInto};
    pub use crate::iter::FromIterator;
}
#[macro_use]
mod internal_macros;
pub mod marker;
pub mod clone;
pub mod default;
pub mod cmp;
pub mod ops;
pub mod intrinsics;
pub mod hint;
pub mod mem;
pub mod ptr;
pub mod num;
#[path = "num/shells/int_macros.rs"] #[macro_use] mod int_macros;
#[path = "num/shells/i8.rs"] pub mod i8;
#[path = "num/shells/i16.rs"] pub mod i16;
#[path = "num/shells/i32.rs"] pub mod i32;
#[path = "num/shells/i64.rs"] pub mod i64;
#[path = "num/shells/i128.rs"] pub mod i128;
#[path = "num/shells/isize.rs"] pub mod isize;
#[path = "num/shells/u8.rs"] pub mod u8;
#[path = "num/shells/u16.rs"] pub mod u16;
#[path = "num/shells/u32.rs"] pub mod u32;
#[path = "num/shells/u64.rs"] pub mod u64;
#[path = "num/shells/u128.rs"] pub mod u128;
#[path = "num/shells/usize.rs"] pub mod usize;
#[path = "num/f32.rs"] pub mod f32;
#[path = "num/f64.rs"] pub mod f64;
pub mod borrow;
mod bool;
pub mod hash;
pub mod array;
pub mod ascii;
pub mod char;
pub mod slice;
pub mod str;
pub mod unicode;
pub mod convert;
pub mod option;
pub mod result;
pub mod iter;
pub mod cell;
pub mod fmt;
pub mod alloc;
pub mod any;
pub mod pin;
pub mod raw;
pub mod panic;
pub mod panicking;
pub mod time;
pub mod sync;
pub mod future;
pub mod task;
pub mod ffi;
mod unit;
/* (of a later library, and used by crates that the ladder of
   doc/PLAN-rust.md has: 1.58, 1.53) */
impl<T> Option<T> {
    pub unsafe fn unwrap_unchecked(self) -> T {
        match self { Some(value) => value, None => crate::hint::unreachable_unchecked() }
    }
}
impl<T, E> Result<T, E> {
    pub unsafe fn unwrap_unchecked(self) -> T {
        match self { Ok(value) => value, Err(_) => crate::hint::unreachable_unchecked() }
    }
}
macro_rules! nonzero_zeros {
    ($($name:ident)*) => { $(
        impl crate::num::$name {
            pub const fn leading_zeros(self) -> u32 { self.get().leading_zeros() }
            pub const fn trailing_zeros(self) -> u32 { self.get().trailing_zeros() }
        }
    )* }
}
nonzero_zeros! { NonZeroU8 NonZeroU16 NonZeroU32 NonZeroU64 NonZeroU128 NonZeroUsize
    NonZeroI8 NonZeroI16 NonZeroI32 NonZeroI64 NonZeroI128 NonZeroIsize }
/* (of a later library, which the 2021 edition needs) */
impl<T, const N: usize> IntoIterator for [T; N] {
    type Item = T;
    type IntoIter = crate::array::IntoIter<T, N>;
    fn into_iter(self) -> crate::array::IntoIter<T, N> { crate::array::IntoIter::new(self) }
}
)rust";

/* the same for the library since 1.101, whose num, prelude and error differ */
static constexpr std::string_view newer_core_modules = R"rust(
use crate::panic::Location;
/* Arguments::new, which is unsafe and of each number of bytes */
pub const fn __format<'a, T>(template: &'a [u8], args: &'a [T]) -> Arguments<'a> {
    unsafe { Arguments::new::<0, 0>(&*(template.as_ptr() as *const _), &*(args.as_ptr() as *const _)) }
}
/* the functions behind floor<T> and the like (Intrinsic::OfFloat) */
macro_rules! float_functions {
    ($($t:ident: $($one:ident)*; $two:ident $power:ident $($three:ident)*;)*) => { $(
        $( #[rustc_intrinsic] pub fn $one(x: $t) -> $t; )*
        #[rustc_intrinsic] pub fn $two(x: $t, y: $t) -> $t;
        #[rustc_intrinsic] pub fn $power(x: $t, n: i32) -> $t;
        $( #[rustc_intrinsic] pub fn $three(x: $t, y: $t, z: $t) -> $t; )*
    )* }
}
float_functions! {
    f16: floorf16 ceilf16 truncf16 roundf16 round_ties_evenf16 sinf16
        cosf16 expf16 exp2f16 logf16 log2f16 log10f16;
        powf16 powif16 fmaf16 fmuladdf16;
    f32: floorf32 ceilf32 truncf32 roundf32 round_ties_evenf32 sinf32
        cosf32 expf32 exp2f32 logf32 log2f32 log10f32;
        powf32 powif32 fmaf32 fmuladdf32;
    f64: floorf64 ceilf64 truncf64 roundf64 round_ties_evenf64 sinf64
        cosf64 expf64 exp2f64 logf64 log2f64 log10f64;
        powf64 powif64 fmaf64 fmuladdf64;
    f128: floorf128 ceilf128 truncf128 roundf128 round_ties_evenf128 sinf128
        cosf128 expf128 exp2f128 logf128 log2f128 log10f128;
        powf128 powif128 fmaf128 fmuladdf128;
}
/* what a `for await` waits for */
pub struct __Next<'a, S>(&'a mut S);
pub fn __next<S: crate::async_iter::AsyncIterator>(of: &mut S) -> __Next<'_, S> { __Next(of) }
impl<S: crate::async_iter::AsyncIterator> crate::future::Future for __Next<'_, S> {
    type Output = Option<S::Item>;
    fn poll(self: crate::pin::Pin<&mut Self>, cx: &mut crate::task::Context<'_>) -> crate::task::Poll<Option<S::Item>> {
        unsafe { S::poll_next(crate::pin::Pin::new_unchecked(&mut *self.get_unchecked_mut().0), cx) }
    }
}
/* (cfg(miri) is what leaves out the assembler) */
unsafe fn miri_promise_symbolic_alignment(_: *const (), _: usize) {}
fn miri_spin_loop() {}
pub use crate::marker::{Sized, Send, Sync, Copy, Unpin, PhantomData};
pub use crate::clone::Clone;
pub use crate::default::Default;
pub use crate::cmp::{PartialEq, Eq, PartialOrd, Ord, Ordering, Reverse, min, max};
pub use crate::ops::*;
pub use crate::option::Option::{self, Some, None};
pub use crate::result::Result::{self, Ok, Err};
pub use crate::iter::{Iterator, DoubleEndedIterator, ExactSizeIterator, IntoIterator};
pub use crate::mem::drop;
pub use crate::convert::{TryFrom, TryInto};
pub use crate::iter::FromIterator;
}
#[macro_use]
mod internal_macros;
#[macro_use]
pub mod num;
#[path = "num/shells/legacy_int_modules.rs"] mod legacy_int_modules;
pub use legacy_int_modules::{i8, i16, i32, i64, isize, u8, u16, u32, u64, usize};
pub use legacy_int_modules::{i128, u128};
#[path = "num/f16.rs"] pub mod f16;
#[path = "num/f32.rs"] pub mod f32;
#[path = "num/f64.rs"] pub mod f64;
#[path = "num/f128.rs"] pub mod f128;
pub mod prelude;
pub mod hint;
pub mod intrinsics;
pub mod mem;
pub mod ptr;
pub mod ub_checks;
pub mod borrow;
pub mod clone;
pub mod cmp;
pub mod from { pub use crate::convert::From; }
pub mod convert;
pub mod default;
pub mod error;
pub mod field;
pub mod index;
pub mod marker;
pub mod ops;
pub mod any;
pub mod array;
pub mod ascii;
pub mod asserting;
pub mod async_iter;
pub mod byte_str;
pub mod cell;
pub mod char;
pub mod contracts;
pub mod ffi;
pub mod io;
pub mod iter;
pub mod net;
pub mod option;
pub mod panic;
pub mod panicking;
pub mod pat;
pub mod unsafe_binder;
pub mod pin;
pub mod primitive;
pub mod random;
pub mod range;
pub mod result;
pub mod view;
pub mod sync;
pub mod fmt;
pub mod hash;
pub mod slice;
pub mod str;
pub mod time;
pub mod wtf8;
pub mod unicode;
pub mod future;
pub mod process;
pub mod task;
pub mod alloc;
mod bool;
mod escape;
mod tuple;
mod unit;
)rust";

/* panic!(a) before 2021, with the library's files */
static constexpr std::string_view any_values = R"rust(
pub mod process { pub use crate::__library::exit; }
mod __values {
    use crate::any::Any;
    use crate::__library::__panic_text;
    use crate::panic::Location;
    /* std's, which knows String */
    pub static mut __TEXT_OF: Option<fn(&dyn Any) -> Option<&str>> = None;
    pub fn __panic_value<M: Any>(message: M, place: &'static Location<'static>) -> ! {
        let value: &dyn Any = &message;
        if let Some(text) = value.downcast_ref::<&'static str>() { __panic_text(text, place) }
        if let Some(text_of) = unsafe { __TEXT_OF } {
            if let Some(text) = text_of(value) { __panic_text(text, place) }
        }
        __panic_text("Box<dyn Any>", place)
    }
}
)rust";

/* (std's macro has the others) */
static constexpr std::string_view newer_values = R"rust(
mod __values {
    use crate::panic::Location;
    pub fn __panic_value(message: &'static str, place: &'static Location<'static>) -> ! { crate::__library::__panic_text(message, place) }
}
)rust";

static constexpr std::string_view own_facade = R"rust(
pub mod process { pub use crate::__library::exit; }
mod __values { pub fn __panic_value(message: &str, place: &'static crate::__library::Location<'static>) -> ! { crate::__library::__panic_text(message, place) } }
pub mod slice { pub use crate::__library::{Iter, IterMut, Windows, Chunks}; }
pub mod str { pub use crate::__library::{Chars, CharIndices, Bytes}; }
pub mod f64 {
    pub mod consts { pub use crate::__library::{PI, TAU, E, SQRT_2, LN_2}; }
}
pub mod f32 {
    pub mod consts {
        pub use crate::__library::__F32_PI as PI;
        pub use crate::__library::__F32_TAU as TAU;
        pub use crate::__library::__F32_E as E;
        pub use crate::__library::__F32_SQRT_2 as SQRT_2;
        pub use crate::__library::__F32_LN_2 as LN_2;
    }
}
)rust";

static constexpr std::string_view facade = R"rust(
impl<T: ?Sized + crate::__library::__DebugParts> crate::fmt::Debug for T {
    fn fmt(&self, f: &mut crate::fmt::Formatter) -> crate::fmt::Result { crate::__library::__format_parts(self, f) }
}
)rust";

/* (a string literal has a limit of its own) */
using Parts = std::array<std::string_view, 14>;

static constexpr Parts own_parts = {
    macros,      basis,      numbers,  replaced,      values,
    traits,      sequences,  printing, ending_panics, assertions,
    own_modules, formatting, facade,   own_facade};
static constexpr Parts core_parts = {macros,       basis,         traits,
                                     printing,     ending_panics, assertions,
                                     core_modules, any_values,    facade};
static constexpr Parts newer_core_parts = {macros,
                                           basis,
                                           traits,
                                           printing,
                                           newer_panics,
                                           assertions,
                                           newer_core_modules,
                                           newer_values,
                                           facade};

PortableSimd portable_simd_source()
{
    return {.of_core = R"rust(
#[path = "../../portable-simd/crates/core_simd/src/mod.rs"]
mod core_simd;
pub mod simd { pub use crate::core_simd::simd::*; }
)rust",
            .of_standard = R"rust(
#[path = "../../portable-simd/crates/std_float/src/lib.rs"]
mod std_float;
pub mod simd {
    pub use core::simd::*;
    pub use crate::std_float::StdFloat;
}
)rust"};
}

std::string_view prelude_source(Pool &pool, bool has_core, bool is_newer)
{
    const Parts *parts = &own_parts;
    if (is_newer)
        parts = &newer_core_parts;
    else if (has_core)
        parts = &core_parts;
    const std::string_view quads = quad_source();
    size_t size = quads.size();
    for (const std::string_view part : *parts)
        size += part.size();
    char *text = static_cast<char *>(pool.allocate(size));
    size_t n = 0;
    for (const std::string_view part : *parts) {
        memcpy(text + n, part.data(), part.size());
        n += part.size();
        /* (in the module that basis begins) */
        if (part.data() == basis.data()) {
            memcpy(text + n, quads.data(), quads.size());
            n += quads.size();
        }
    }
    return {text, size};
}

/* what modules of the library have in versions after 1.49, whose files are
   read: only what a crate was found to need */
static constexpr auto core_newer = std::to_array<NewerSource>({
    {.module = "ptr", .text = R"rust(
/* 1.51 */
#[macro_export]
macro_rules! __addr_of { ($place:expr) => { &raw const $place }; }
#[macro_export]
macro_rules! __addr_of_mut { ($place:expr) => { &raw mut $place }; }
pub use crate::{__addr_of as addr_of, __addr_of_mut as addr_of_mut};
)rust"},
    /* (every type is both, to this compiler; std has two of its own) */
    {.module = "panic", .text = R"rust(
/* 1.56: before it, in std alone */
pub auto trait UnwindSafe {}
pub auto trait RefUnwindSafe {}
)rust"},
    {.module = "num", .text = R"rust(
/* 1.66 */
macro_rules! __add_signed {
    ($($t:ident $signed:ident)*) => { $(
        impl $t {
            pub const fn wrapping_add_signed(self, other: $signed) -> $t { self.wrapping_add(other as $t) }
            pub const fn overflowing_add_signed(self, other: $signed) -> ($t, bool) {
                let (sum, overflows) = self.overflowing_add(other as $t);
                (sum, overflows ^ (other < 0))
            }
            pub const fn checked_add_signed(self, other: $signed) -> Option<$t> {
                let (sum, overflows) = self.overflowing_add_signed(other);
                if overflows { None } else { Some(sum) }
            }
            pub const fn saturating_add_signed(self, other: $signed) -> $t {
                let (sum, overflows) = self.overflowing_add_signed(other);
                if !overflows { sum } else if other < 0 { 0 } else { $t::MAX }
            }
        }
    )* }
}
__add_signed! { u8 i8 u16 i16 u32 i32 u64 i64 u128 i128 usize isize }
)rust"},
    {.module = "char", .text = R"rust(
/* 1.59 */
#[derive(Debug, Copy, Clone, PartialEq, Eq)]
pub struct TryFromCharError(());
impl crate::fmt::Display for TryFromCharError {
    fn fmt(&self, f: &mut crate::fmt::Formatter<'_>) -> crate::fmt::Result {
        crate::fmt::Display::fmt("unicode code point out of range", f)
    }
}
impl crate::convert::TryFrom<char> for u8 {
    type Error = TryFromCharError;
    fn try_from(c: char) -> Result<u8, TryFromCharError> {
        if c as u32 > 0xff {
            return Err(TryFromCharError(()));
        }
        Ok(c as u32 as u8)
    }
}
)rust"},
    {.module = "cmp",
     .text = R"rust(
/* (which came with 1.78's nightly) */
macro_rules! half_operators {
    ($t:ident $($of:ident $does:ident $assigns:ident $sets:ident $op:tt)*) => { $(
        impl crate::ops::$of for $t { type Output = $t; fn $does(self, b: $t) -> $t { self $op b } }
        impl crate::ops::$assigns for $t { fn $sets(&mut self, b: $t) { *self = *self $op b } }
    )* }
}
macro_rules! half_and_quad {
    ($($t:ident)*) => { $(
        impl PartialEq for $t { fn eq(&self, b: &$t) -> bool { *self == *b } }
        impl PartialOrd for $t {
            fn partial_cmp(&self, b: &$t) -> Option<Ordering> {
                if *self < *b { Some(Less) } else if *self > *b { Some(Greater) } else if *self == *b { Some(Equal) } else { None }
            }
            fn lt(&self, b: &$t) -> bool { *self < *b }
            fn le(&self, b: &$t) -> bool { *self <= *b }
            fn gt(&self, b: &$t) -> bool { *self > *b }
            fn ge(&self, b: &$t) -> bool { *self >= *b }
        }
        half_operators! { $t Add add AddAssign add_assign + Sub sub SubAssign sub_assign -
            Mul mul MulAssign mul_assign * Div div DivAssign div_assign / Rem rem RemAssign rem_assign % }
        impl crate::ops::Neg for $t { type Output = $t; fn neg(self) -> $t { -self } }
        impl Clone for $t { fn clone(&self) -> $t { *self } }
    )* }
}
half_and_quad! { f16 f128 }
)rust",
     .needs_library = true},
});
static constexpr auto alloc_newer = std::to_array<NewerSource>({
    {.module = "vec",
     .text = R"rust(
/* 1.61, and retain as it has been since 1.52: each one that goes is dropped
   before the next is asked for */
impl<T> Vec<T> {
    pub fn retain<F: FnMut(&T) -> bool>(&mut self, mut keep: F) {
        self.retain_mut(|one| keep(one));
    }
    pub fn retain_mut<F: FnMut(&mut T) -> bool>(&mut self, mut keep: F) {
        let count = self.len();
        let mut kept = 0;
        unsafe {
            /* (nothing twice if one of them panics) */
            self.set_len(0);
            let all = self.as_mut_ptr();
            for i in 0..count {
                let one = all.add(i);
                if !keep(&mut *one) {
                    ptr::drop_in_place(one);
                    continue;
                }
                if kept < i {
                    ptr::copy_nonoverlapping(one, all.add(kept), 1);
                }
                kept += 1;
            }
            self.set_len(kept);
        }
    }
}
)rust",
     .replaced = "retain"},
});

List<const NewerSource> newer_sources(bool of_alloc)
{
    if (of_alloc)
        return {.items = alloc_newer.data(),
                .count = static_cast<uint32_t>(alloc_newer.size())};
    return {.items = core_newer.data(),
            .count = static_cast<uint32_t>(core_newer.size())};
}

} // namespace rust

} // extern "C++"
