/*
 * arch.cpp: core::arch, in Rust: the vector functions of x86-64 that go
 * through VIR's x86 operation, and what tells at run time which of them the
 * CPU has.  Not core's own files (stdarch): those are over LLVM's intrinsics.
 *
 * A function in extern "x86" is the instruction of its name on vectors of 16 or
 * 32 bytes; a const parameter is its immediate byte.  Integers only: there is
 * no function on floats yet.
 */
module;

#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

static constexpr std::string_view x86 = R"rust(
/* std_detect's, from the table that the C runtime fills before main */
#[macro_export]
macro_rules! is_x86_feature_detected {
    ("sse") => { true };
    ("sse2") => { true };
    ("fxsr") => { true };
    ("x87") => { true };
    ("popcnt") => { $crate::arch::x86_64::__has(2) };
    ("sse3") => { $crate::arch::x86_64::__has(5) };
    ("ssse3") => { $crate::arch::x86_64::__has(6) };
    ("sse4.1") => { $crate::arch::x86_64::__has(7) };
    ("sse4.2") => { $crate::arch::x86_64::__has(8) };
    ("avx") => { $crate::arch::x86_64::__has(9) };
    ("avx2") => { $crate::arch::x86_64::__has(10) };
    ("sse4a") => { $crate::arch::x86_64::__has(11) };
    ("fma") => { $crate::arch::x86_64::__has(14) };
    ("avx512f") => { $crate::arch::x86_64::__has(15) };
    ("bmi1") => { $crate::arch::x86_64::__has(16) };
    ("bmi2") => { $crate::arch::x86_64::__has(17) };
    ("aes") => { $crate::arch::x86_64::__has(18) };
    ("pclmulqdq") => { $crate::arch::x86_64::__has(19) };
    ("avx512vl") => { $crate::arch::x86_64::__has(20) };
    ("avx512bw") => { $crate::arch::x86_64::__has(21) };
    ("avx512dq") => { $crate::arch::x86_64::__has(22) };
    ("avx512cd") => { $crate::arch::x86_64::__has(23) };
    ("f16c") => { $crate::arch::x86_64::__has_more(0, 17) };
    ("lzcnt") => { $crate::arch::x86_64::__has_more(0, 25) };
    ("sha") => { $crate::arch::x86_64::__has_more(1, 10) };
    ($feature:tt,) => { $crate::is_x86_feature_detected!($feature) };
    ($feature:tt) => { $crate::compile_error!("this CPU feature cannot be asked for yet") };
}
pub mod arch {
pub use crate::{asm, global_asm, naked_asm};
pub use crate::is_x86_feature_detected;
pub mod x86_64 {
use crate::__library::__transmute;

extern "C" {
    static __cpu_model: [u32; 4];
    static __cpu_features2: [u32; 3];
}
pub fn __has(feature: u32) -> bool { unsafe { __cpu_model[3] >> feature & 1 != 0 } }
pub fn __has_more(word: usize, bit: u32) -> bool { unsafe { __cpu_features2[word] >> bit & 1 != 0 } }

#[derive(Clone, Copy, Debug)]
#[repr(C, simd, align(16))]
pub struct __m128i(i64, i64);
#[derive(Clone, Copy, Debug)]
#[repr(C, simd, align(32))]
pub struct __m256i(i64, i64, i64, i64);

mod instruction {
    extern "x86" {
        pub safe fn paddb<T>(a: T, b: T) -> T;
        pub safe fn paddw<T>(a: T, b: T) -> T;
        pub safe fn paddd<T>(a: T, b: T) -> T;
        pub safe fn paddq<T>(a: T, b: T) -> T;
        pub safe fn psubb<T>(a: T, b: T) -> T;
        pub safe fn psubw<T>(a: T, b: T) -> T;
        pub safe fn psubd<T>(a: T, b: T) -> T;
        pub safe fn psubq<T>(a: T, b: T) -> T;
        pub safe fn paddsb<T>(a: T, b: T) -> T;
        pub safe fn paddsw<T>(a: T, b: T) -> T;
        pub safe fn paddusb<T>(a: T, b: T) -> T;
        pub safe fn paddusw<T>(a: T, b: T) -> T;
        pub safe fn psubsb<T>(a: T, b: T) -> T;
        pub safe fn psubsw<T>(a: T, b: T) -> T;
        pub safe fn psubusb<T>(a: T, b: T) -> T;
        pub safe fn psubusw<T>(a: T, b: T) -> T;
        pub safe fn pand<T>(a: T, b: T) -> T;
        pub safe fn por<T>(a: T, b: T) -> T;
        pub safe fn pxor<T>(a: T, b: T) -> T;
        pub safe fn pcmpeqb<T>(a: T, b: T) -> T;
        pub safe fn pcmpeqw<T>(a: T, b: T) -> T;
        pub safe fn pcmpeqd<T>(a: T, b: T) -> T;
        pub safe fn pcmpeqq<T>(a: T, b: T) -> T;
        pub safe fn pcmpgtb<T>(a: T, b: T) -> T;
        pub safe fn pcmpgtw<T>(a: T, b: T) -> T;
        pub safe fn pcmpgtd<T>(a: T, b: T) -> T;
        pub safe fn pcmpgtq<T>(a: T, b: T) -> T;
        pub safe fn pmullw<T>(a: T, b: T) -> T;
        pub safe fn pmulld<T>(a: T, b: T) -> T;
        pub safe fn pmulhw<T>(a: T, b: T) -> T;
        pub safe fn pmulhuw<T>(a: T, b: T) -> T;
        pub safe fn pmuludq<T>(a: T, b: T) -> T;
        pub safe fn pmaddwd<T>(a: T, b: T) -> T;
        pub safe fn pmaddubsw<T>(a: T, b: T) -> T;
        pub safe fn pmulhrsw<T>(a: T, b: T) -> T;
        pub safe fn pminub<T>(a: T, b: T) -> T;
        pub safe fn pmaxub<T>(a: T, b: T) -> T;
        pub safe fn pminsw<T>(a: T, b: T) -> T;
        pub safe fn pmaxsw<T>(a: T, b: T) -> T;
        pub safe fn pminsb<T>(a: T, b: T) -> T;
        pub safe fn pmaxsb<T>(a: T, b: T) -> T;
        pub safe fn pminuw<T>(a: T, b: T) -> T;
        pub safe fn pmaxuw<T>(a: T, b: T) -> T;
        pub safe fn pminsd<T>(a: T, b: T) -> T;
        pub safe fn pmaxsd<T>(a: T, b: T) -> T;
        pub safe fn pminud<T>(a: T, b: T) -> T;
        pub safe fn pmaxud<T>(a: T, b: T) -> T;
        pub safe fn packsswb<T>(a: T, b: T) -> T;
        pub safe fn packssdw<T>(a: T, b: T) -> T;
        pub safe fn packuswb<T>(a: T, b: T) -> T;
        pub safe fn packusdw<T>(a: T, b: T) -> T;
        pub safe fn punpcklbw<T>(a: T, b: T) -> T;
        pub safe fn punpcklwd<T>(a: T, b: T) -> T;
        pub safe fn punpckldq<T>(a: T, b: T) -> T;
        pub safe fn punpcklqdq<T>(a: T, b: T) -> T;
        pub safe fn punpckhbw<T>(a: T, b: T) -> T;
        pub safe fn punpckhwd<T>(a: T, b: T) -> T;
        pub safe fn punpckhdq<T>(a: T, b: T) -> T;
        pub safe fn punpckhqdq<T>(a: T, b: T) -> T;
        pub safe fn pshufb<T>(a: T, b: T) -> T;
        pub safe fn pavgb<T>(a: T, b: T) -> T;
        pub safe fn pavgw<T>(a: T, b: T) -> T;
        pub safe fn psadbw<T>(a: T, b: T) -> T;
        pub safe fn pabsb<T>(a: T) -> T;
        pub safe fn pabsw<T>(a: T) -> T;
        pub safe fn pabsd<T>(a: T) -> T;
        pub safe fn pmovmskb<T>(a: T) -> i32;
        pub safe fn psllw<T, const N: i32>(a: T) -> T;
        pub safe fn pslld<T, const N: i32>(a: T) -> T;
        pub safe fn psllq<T, const N: i32>(a: T) -> T;
        pub safe fn psrlw<T, const N: i32>(a: T) -> T;
        pub safe fn psrld<T, const N: i32>(a: T) -> T;
        pub safe fn psrlq<T, const N: i32>(a: T) -> T;
        pub safe fn psraw<T, const N: i32>(a: T) -> T;
        pub safe fn psrad<T, const N: i32>(a: T) -> T;
        pub safe fn pslldq<T, const N: i32>(a: T) -> T;
        pub safe fn psrldq<T, const N: i32>(a: T) -> T;
        pub safe fn pshufd<T, const N: i32>(a: T) -> T;
        pub safe fn pshuflw<T, const N: i32>(a: T) -> T;
        pub safe fn pshufhw<T, const N: i32>(a: T) -> T;
        pub safe fn permq<T, const N: i32>(a: T) -> T;
        pub safe fn palignr<T, const N: i32>(a: T, b: T) -> T;
        pub safe fn perm2i128<T, const N: i32>(a: T, b: T) -> T;
        pub safe fn pclmulqdq<T, const N: i32>(a: T, b: T) -> T;
    }
    extern "intrinsic" {
        /* the 64 bits, twice or four times */
        pub safe fn __splat<T>(bits: u64) -> T;
        pub unsafe fn __load_unaligned<T>(from: *const T) -> T;
        pub unsafe fn __store_unaligned<T>(to: *mut T, value: T);
    }
}
use self::instruction::{__load_unaligned, __splat, __store_unaligned};

/* the function of 16 bytes, its instruction set, that of 32, the instruction */
macro_rules! of_two {
    ($($a:ident $set:literal $b:ident $code:ident;)*) => { $(
        #[target_feature(enable = $set)]
        pub fn $a(a: __m128i, b: __m128i) -> __m128i { instruction::$code(a, b) }
        #[target_feature(enable = "avx2")]
        pub fn $b(a: __m256i, b: __m256i) -> __m256i { instruction::$code(a, b) }
    )* }
}
of_two! {
    _mm_add_epi8 "sse2" _mm256_add_epi8 paddb;
    _mm_add_epi16 "sse2" _mm256_add_epi16 paddw;
    _mm_add_epi32 "sse2" _mm256_add_epi32 paddd;
    _mm_add_epi64 "sse2" _mm256_add_epi64 paddq;
    _mm_sub_epi8 "sse2" _mm256_sub_epi8 psubb;
    _mm_sub_epi16 "sse2" _mm256_sub_epi16 psubw;
    _mm_sub_epi32 "sse2" _mm256_sub_epi32 psubd;
    _mm_sub_epi64 "sse2" _mm256_sub_epi64 psubq;
    _mm_adds_epi8 "sse2" _mm256_adds_epi8 paddsb;
    _mm_adds_epi16 "sse2" _mm256_adds_epi16 paddsw;
    _mm_adds_epu8 "sse2" _mm256_adds_epu8 paddusb;
    _mm_adds_epu16 "sse2" _mm256_adds_epu16 paddusw;
    _mm_subs_epi8 "sse2" _mm256_subs_epi8 psubsb;
    _mm_subs_epi16 "sse2" _mm256_subs_epi16 psubsw;
    _mm_subs_epu8 "sse2" _mm256_subs_epu8 psubusb;
    _mm_subs_epu16 "sse2" _mm256_subs_epu16 psubusw;
    _mm_and_si128 "sse2" _mm256_and_si256 pand;
    _mm_or_si128 "sse2" _mm256_or_si256 por;
    _mm_xor_si128 "sse2" _mm256_xor_si256 pxor;
    _mm_cmpeq_epi8 "sse2" _mm256_cmpeq_epi8 pcmpeqb;
    _mm_cmpeq_epi16 "sse2" _mm256_cmpeq_epi16 pcmpeqw;
    _mm_cmpeq_epi32 "sse2" _mm256_cmpeq_epi32 pcmpeqd;
    _mm_cmpeq_epi64 "sse4.1" _mm256_cmpeq_epi64 pcmpeqq;
    _mm_cmpgt_epi8 "sse2" _mm256_cmpgt_epi8 pcmpgtb;
    _mm_cmpgt_epi16 "sse2" _mm256_cmpgt_epi16 pcmpgtw;
    _mm_cmpgt_epi32 "sse2" _mm256_cmpgt_epi32 pcmpgtd;
    _mm_cmpgt_epi64 "sse4.2" _mm256_cmpgt_epi64 pcmpgtq;
    _mm_mullo_epi16 "sse2" _mm256_mullo_epi16 pmullw;
    _mm_mullo_epi32 "sse4.1" _mm256_mullo_epi32 pmulld;
    _mm_mulhi_epi16 "sse2" _mm256_mulhi_epi16 pmulhw;
    _mm_mulhi_epu16 "sse2" _mm256_mulhi_epu16 pmulhuw;
    _mm_mul_epu32 "sse2" _mm256_mul_epu32 pmuludq;
    _mm_madd_epi16 "sse2" _mm256_madd_epi16 pmaddwd;
    _mm_maddubs_epi16 "ssse3" _mm256_maddubs_epi16 pmaddubsw;
    _mm_mulhrs_epi16 "ssse3" _mm256_mulhrs_epi16 pmulhrsw;
    _mm_min_epu8 "sse2" _mm256_min_epu8 pminub;
    _mm_max_epu8 "sse2" _mm256_max_epu8 pmaxub;
    _mm_min_epi16 "sse2" _mm256_min_epi16 pminsw;
    _mm_max_epi16 "sse2" _mm256_max_epi16 pmaxsw;
    _mm_min_epi8 "sse4.1" _mm256_min_epi8 pminsb;
    _mm_max_epi8 "sse4.1" _mm256_max_epi8 pmaxsb;
    _mm_min_epu16 "sse4.1" _mm256_min_epu16 pminuw;
    _mm_max_epu16 "sse4.1" _mm256_max_epu16 pmaxuw;
    _mm_min_epi32 "sse4.1" _mm256_min_epi32 pminsd;
    _mm_max_epi32 "sse4.1" _mm256_max_epi32 pmaxsd;
    _mm_min_epu32 "sse4.1" _mm256_min_epu32 pminud;
    _mm_max_epu32 "sse4.1" _mm256_max_epu32 pmaxud;
    _mm_packs_epi16 "sse2" _mm256_packs_epi16 packsswb;
    _mm_packs_epi32 "sse2" _mm256_packs_epi32 packssdw;
    _mm_packus_epi16 "sse2" _mm256_packus_epi16 packuswb;
    _mm_packus_epi32 "sse4.1" _mm256_packus_epi32 packusdw;
    _mm_unpacklo_epi8 "sse2" _mm256_unpacklo_epi8 punpcklbw;
    _mm_unpacklo_epi16 "sse2" _mm256_unpacklo_epi16 punpcklwd;
    _mm_unpacklo_epi32 "sse2" _mm256_unpacklo_epi32 punpckldq;
    _mm_unpacklo_epi64 "sse2" _mm256_unpacklo_epi64 punpcklqdq;
    _mm_unpackhi_epi8 "sse2" _mm256_unpackhi_epi8 punpckhbw;
    _mm_unpackhi_epi16 "sse2" _mm256_unpackhi_epi16 punpckhwd;
    _mm_unpackhi_epi32 "sse2" _mm256_unpackhi_epi32 punpckhdq;
    _mm_unpackhi_epi64 "sse2" _mm256_unpackhi_epi64 punpckhqdq;
    _mm_shuffle_epi8 "ssse3" _mm256_shuffle_epi8 pshufb;
    _mm_avg_epu8 "sse2" _mm256_avg_epu8 pavgb;
    _mm_avg_epu16 "sse2" _mm256_avg_epu16 pavgw;
    _mm_sad_epu8 "sse2" _mm256_sad_epu8 psadbw;
}

macro_rules! of_one {
    ($($a:ident $set:literal $b:ident $code:ident;)*) => { $(
        #[target_feature(enable = $set)]
        pub fn $a(a: __m128i) -> __m128i { instruction::$code(a) }
        #[target_feature(enable = "avx2")]
        pub fn $b(a: __m256i) -> __m256i { instruction::$code(a) }
    )* }
}
of_one! {
    _mm_abs_epi8 "ssse3" _mm256_abs_epi8 pabsb;
    _mm_abs_epi16 "ssse3" _mm256_abs_epi16 pabsw;
    _mm_abs_epi32 "ssse3" _mm256_abs_epi32 pabsd;
}

macro_rules! with_constant {
    ($($a:ident $b:ident $code:ident;)*) => { $(
        #[target_feature(enable = "sse2")]
        #[rustc_legacy_const_generics(1)]
        pub fn $a<const IMM8: i32>(a: __m128i) -> __m128i { instruction::$code::<_, IMM8>(a) }
        #[target_feature(enable = "avx2")]
        #[rustc_legacy_const_generics(1)]
        pub fn $b<const IMM8: i32>(a: __m256i) -> __m256i { instruction::$code::<_, IMM8>(a) }
    )* }
}
with_constant! {
    _mm_slli_epi16 _mm256_slli_epi16 psllw;
    _mm_slli_epi32 _mm256_slli_epi32 pslld;
    _mm_slli_epi64 _mm256_slli_epi64 psllq;
    _mm_srli_epi16 _mm256_srli_epi16 psrlw;
    _mm_srli_epi32 _mm256_srli_epi32 psrld;
    _mm_srli_epi64 _mm256_srli_epi64 psrlq;
    _mm_srai_epi16 _mm256_srai_epi16 psraw;
    _mm_srai_epi32 _mm256_srai_epi32 psrad;
    _mm_slli_si128 _mm256_slli_si256 pslldq;
    _mm_srli_si128 _mm256_srli_si256 psrldq;
    _mm_bslli_si128 _mm256_bslli_epi128 pslldq;
    _mm_bsrli_si128 _mm256_bsrli_epi128 psrldq;
    _mm_shuffle_epi32 _mm256_shuffle_epi32 pshufd;
    _mm_shufflelo_epi16 _mm256_shufflelo_epi16 pshuflw;
    _mm_shufflehi_epi16 _mm256_shufflehi_epi16 pshufhw;
}
#[target_feature(enable = "ssse3")]
#[rustc_legacy_const_generics(2)]
pub fn _mm_alignr_epi8<const IMM8: i32>(a: __m128i, b: __m128i) -> __m128i { instruction::palignr::<_, IMM8>(a, b) }
#[target_feature(enable = "avx2")]
#[rustc_legacy_const_generics(2)]
pub fn _mm256_alignr_epi8<const IMM8: i32>(a: __m256i, b: __m256i) -> __m256i { instruction::palignr::<_, IMM8>(a, b) }
#[target_feature(enable = "avx2")]
#[rustc_legacy_const_generics(1)]
pub fn _mm256_permute4x64_epi64<const IMM8: i32>(a: __m256i) -> __m256i { instruction::permq::<_, IMM8>(a) }
#[target_feature(enable = "avx2")]
#[rustc_legacy_const_generics(2)]
pub fn _mm256_permute2x128_si256<const IMM8: i32>(a: __m256i, b: __m256i) -> __m256i {
    instruction::perm2i128::<_, IMM8>(a, b)
}
#[target_feature(enable = "pclmulqdq")]
#[rustc_legacy_const_generics(2)]
pub fn _mm_clmulepi64_si128<const IMM8: i32>(a: __m128i, b: __m128i) -> __m128i {
    instruction::pclmulqdq::<_, IMM8>(a, b)
}

/* $set has the integer instructions, $base the vector; $dd and $blend are of the
   two functions' own */
macro_rules! more {
    ($vector:ident $set:literal $base:literal $dd:literal $blend:literal
     $movemask:ident $andnot:ident $blendv:ident $zero:ident $undefined:ident
     $set1_8:ident $set1_16:ident $set1_32:ident $set1_64:ident
     $load:ident $loadu:ident $lddqu:ident $store:ident $storeu:ident) => {
        #[target_feature(enable = $set)]
        pub fn $movemask(a: $vector) -> i32 { instruction::pmovmskb(a) }
        #[target_feature(enable = $set)]
        pub fn $andnot(a: $vector, b: $vector) -> $vector {
            instruction::pand(instruction::pxor(a, __splat(!0)), b)
        }
        /* (a byte's sign as the whole byte; a and b differ where the xor is set) */
        #[target_feature(enable = $blend)]
        pub fn $blendv(a: $vector, b: $vector, mask: $vector) -> $vector {
            let mask = instruction::pcmpgtb(__splat(0), mask);
            instruction::pxor(a, instruction::pand(instruction::pxor(a, b), mask))
        }
        #[target_feature(enable = $base)]
        pub fn $zero() -> $vector { __splat(0) }
        #[target_feature(enable = $base)]
        pub fn $undefined() -> $vector { __splat(0) }
        #[target_feature(enable = $base)]
        pub fn $set1_8(a: i8) -> $vector { __splat(a as u8 as u64 * 0x0101_0101_0101_0101) }
        #[target_feature(enable = $base)]
        pub fn $set1_16(a: i16) -> $vector { __splat(a as u16 as u64 * 0x0001_0001_0001_0001) }
        #[target_feature(enable = $base)]
        pub fn $set1_32(a: i32) -> $vector { __splat(a as u32 as u64 * 0x0000_0001_0000_0001) }
        #[target_feature(enable = $base)]
        pub fn $set1_64(a: i64) -> $vector { __splat(a as u64) }
        #[target_feature(enable = $base)]
        pub unsafe fn $load(from: *const $vector) -> $vector { *from }
        #[target_feature(enable = $base)]
        pub unsafe fn $loadu(from: *const $vector) -> $vector { __load_unaligned(from) }
        #[target_feature(enable = $dd)]
        pub unsafe fn $lddqu(from: *const $vector) -> $vector { $loadu(from) }
        #[target_feature(enable = $base)]
        pub unsafe fn $store(to: *mut $vector, a: $vector) { *to = a; }
        #[target_feature(enable = $base)]
        pub unsafe fn $storeu(to: *mut $vector, a: $vector) { __store_unaligned(to, a) }
    }
}
more! { __m128i "sse2" "sse2" "sse3" "sse4.1"
    _mm_movemask_epi8 _mm_andnot_si128 _mm_blendv_epi8 _mm_setzero_si128 _mm_undefined_si128
    _mm_set1_epi8 _mm_set1_epi16 _mm_set1_epi32 _mm_set1_epi64x
    _mm_load_si128 _mm_loadu_si128 _mm_lddqu_si128 _mm_store_si128 _mm_storeu_si128 }
more! { __m256i "avx2" "avx" "avx" "avx2"
    _mm256_movemask_epi8 _mm256_andnot_si256 _mm256_blendv_epi8 _mm256_setzero_si256 _mm256_undefined_si256
    _mm256_set1_epi8 _mm256_set1_epi16 _mm256_set1_epi32 _mm256_set1_epi64x
    _mm256_load_si256 _mm256_loadu_si256 _mm256_lddqu_si256 _mm256_store_si256 _mm256_storeu_si256 }
#[target_feature(enable = "sse2")]
pub fn _mm_cmplt_epi8(a: __m128i, b: __m128i) -> __m128i { instruction::pcmpgtb(b, a) }
#[target_feature(enable = "sse2")]
pub fn _mm_cmplt_epi16(a: __m128i, b: __m128i) -> __m128i { instruction::pcmpgtw(b, a) }
#[target_feature(enable = "sse2")]
pub fn _mm_cmplt_epi32(a: __m128i, b: __m128i) -> __m128i { instruction::pcmpgtd(b, a) }

/* the lanes one by one: setr's are in the order of memory, set's from the last */
macro_rules! of_lanes {
    ($($set:ident $setr:ident $vector:ident $feature:literal $lane:ident: $($first:ident)* | $($last:ident)*;)*) => { $(
        #[target_feature(enable = $feature)]
        pub fn $setr($($first: $lane),*) -> $vector { __transmute([$($first),*]) }
        #[target_feature(enable = $feature)]
        pub fn $set($($last: $lane),*) -> $vector { __transmute([$($first),*]) }
    )* }
}
of_lanes! {
    _mm_set_epi8 _mm_setr_epi8 __m128i "sse2" i8: a b c d e f g h i j k l m n o p | p o n m l k j i h g f e d c b a;
    _mm_set_epi16 _mm_setr_epi16 __m128i "sse2" i16: a b c d e f g h | h g f e d c b a;
    _mm_set_epi32 _mm_setr_epi32 __m128i "sse2" i32: a b c d | d c b a;
    _mm_set_epi64x __set_epi64x __m128i "sse2" i64: a b | b a;
    _mm256_set_epi8 _mm256_setr_epi8 __m256i "avx" i8:
        a b c d e f g h i j k l m n o p a2 b2 c2 d2 e2 f2 g2 h2 i2 j2 k2 l2 m2 n2 o2 p2 |
        p2 o2 n2 m2 l2 k2 j2 i2 h2 g2 f2 e2 d2 c2 b2 a2 p o n m l k j i h g f e d c b a;
    _mm256_set_epi16 _mm256_setr_epi16 __m256i "avx" i16:
        a b c d e f g h i j k l m n o p | p o n m l k j i h g f e d c b a;
    _mm256_set_epi32 _mm256_setr_epi32 __m256i "avx" i32: a b c d e f g h | h g f e d c b a;
    _mm256_set_epi64x _mm256_setr_epi64x __m256i "avx" i64: a b c d | d c b a;
}
macro_rules! lane {
    ($($get:ident $put:ident $vector:ident $of_get:literal $of_put:literal $lane:ident $count:literal $bits:tt $unsigned:ident $int:ident;)*) => { $(
        #[target_feature(enable = $of_get)]
        #[rustc_legacy_const_generics(1)]
        #[immediate_bits($bits)]
        pub fn $get<const IMM8: i32>(a: $vector) -> $int {
            let lanes: [$unsigned; $count] = __transmute(a);
            lanes[IMM8 as usize & ($count - 1)] as $int
        }
        #[target_feature(enable = $of_put)]
        #[rustc_legacy_const_generics(2)]
        #[immediate_bits($bits)]
        pub fn $put<const IMM8: i32>(a: $vector, value: $lane) -> $vector {
            let mut lanes: [$lane; $count] = __transmute(a);
            lanes[IMM8 as usize & ($count - 1)] = value;
            __transmute(lanes)
        }
    )* }
}
lane! {
    _mm_extract_epi8 __insert8 __m128i "sse4.1" "sse4.1" i8 16 4 u8 i32;
    _mm_extract_epi16 __insert16 __m128i "sse2" "sse2" i16 8 3 u16 i32;
    _mm_extract_epi32 _mm_insert_epi32 __m128i "sse4.1" "sse4.1" i32 4 2 u32 i32;
    _mm_extract_epi64 _mm_insert_epi64 __m128i "sse4.1" "sse4.1" i64 2 1 u64 i64;
    _mm256_extract_epi8 _mm256_insert_epi8 __m256i "avx2" "avx" i8 32 5 u8 i32;
    _mm256_extract_epi16 _mm256_insert_epi16 __m256i "avx2" "avx" i16 16 4 u16 i32;
    _mm256_extract_epi32 _mm256_insert_epi32 __m256i "avx" "avx" i32 8 3 u32 i32;
    _mm256_extract_epi64 _mm256_insert_epi64 __m256i "avx" "avx" i64 4 2 u64 i64;
    _mm256_extracti128_si256 _mm256_inserti128_si256 __m256i "avx2" "avx2" __m128i 2 1 __m128i __m128i;
    _mm256_extractf128_si256 _mm256_insertf128_si256 __m256i "avx" "avx" __m128i 2 1 __m128i __m128i;
}
#[target_feature(enable = "sse4.1")]
#[rustc_legacy_const_generics(2)]
#[immediate_bits(4)]
pub fn _mm_insert_epi8<const IMM8: i32>(a: __m128i, value: i32) -> __m128i { __insert8::<IMM8>(a, value as i8) }
#[target_feature(enable = "sse2")]
#[rustc_legacy_const_generics(2)]
#[immediate_bits(3)]
pub fn _mm_insert_epi16<const IMM8: i32>(a: __m128i, value: i32) -> __m128i { __insert16::<IMM8>(a, value as i16) }

#[target_feature(enable = "sse2")]
pub fn _mm_cvtsi32_si128(a: i32) -> __m128i { __m128i(a as u32 as i64, 0) }
#[target_feature(enable = "sse2")]
pub fn _mm_cvtsi64_si128(a: i64) -> __m128i { __m128i(a, 0) }
#[target_feature(enable = "sse2")]
pub fn _mm_cvtsi128_si32(a: __m128i) -> i32 { a.0 as i32 }
#[target_feature(enable = "sse2")]
pub fn _mm_cvtsi128_si64(a: __m128i) -> i64 { a.0 }
#[target_feature(enable = "sse2")]
pub unsafe fn _mm_loadl_epi64(from: *const __m128i) -> __m128i { __m128i(__load_unaligned(from as *const i64), 0) }
#[target_feature(enable = "sse2")]
pub unsafe fn _mm_storel_epi64(to: *mut __m128i, a: __m128i) { __store_unaligned(to as *mut i64, a.0) }
#[target_feature(enable = "sse4.1")]
pub fn _mm_testz_si128(a: __m128i, b: __m128i) -> i32 { (a.0 & b.0 | a.1 & b.1 == 0) as i32 }
#[target_feature(enable = "avx")]
pub fn _mm256_testz_si256(a: __m256i, b: __m256i) -> i32 {
    (a.0 & b.0 | a.1 & b.1 | a.2 & b.2 | a.3 & b.3 == 0) as i32
}
#[target_feature(enable = "avx")]
pub fn _mm256_castsi256_si128(a: __m256i) -> __m128i { __m128i(a.0, a.1) }
#[target_feature(enable = "avx")]
pub fn _mm256_castsi128_si256(a: __m128i) -> __m256i { __m256i(a.0, a.1, 0, 0) }
#[target_feature(enable = "avx")]
pub fn _mm256_zextsi128_si256(a: __m128i) -> __m256i { __m256i(a.0, a.1, 0, 0) }
#[target_feature(enable = "avx2")]
pub fn _mm256_broadcastsi128_si256(a: __m128i) -> __m256i { __transmute([a, a]) }
#[target_feature(enable = "avx")]
pub fn _mm256_set_m128i(high: __m128i, low: __m128i) -> __m256i { __transmute([low, high]) }

#[target_feature(enable = "popcnt")]
pub fn _popcnt32(a: i32) -> i32 { a.count_ones() as i32 }
#[target_feature(enable = "popcnt")]
pub fn _popcnt64(a: i64) -> i32 { a.count_ones() as i32 }
pub fn _mm_pause() {}
pub const _MM_HINT_T0: i32 = 3;
pub const _MM_HINT_T1: i32 = 2;
pub const _MM_HINT_T2: i32 = 1;
pub const _MM_HINT_NTA: i32 = 0;
/* (a hint, which is not taken) */
#[target_feature(enable = "sse")]
#[rustc_legacy_const_generics(1)]
#[immediate_bits(3)]
pub unsafe fn _mm_prefetch<const STRATEGY: i32>(p: *const i8) {}
}
}
)rust";

static constexpr std::string_view arm = R"rust(
#[macro_export]
macro_rules! is_aarch64_feature_detected {
    ("neon") => { true };
    ("asimd") => { true };
    ($feature:tt,) => { $crate::is_aarch64_feature_detected!($feature) };
    ($feature:tt) => { false };
}
pub mod arch {
pub use crate::{asm, global_asm, naked_asm};
    pub use crate::is_aarch64_feature_detected;
    pub mod aarch64 { pub unsafe fn __yield() {} }
}
)rust";

std::string_view arch_source(bool is_arm)
{
    if (is_arm)
        return arm;
    return x86;
}

} // namespace rust

} // extern "C++"
