/*
 * arch.cpp: core::arch, in Rust.  With the newer library it is the library's
 * own (stdarch's core_arch), whose functions are over LLVM's intrinsics:
 * lower-llvm.cpp has those that are one instruction here, `mod __llvm` below
 * the rest, and arch_module() what stands for whole files.  Of
 * AVX-512 only the foundation is read, and no later set (parse-items.cpp).
 *
 * With the older library, or none, it is the text here: the integer functions
 * that memchr and aho-corasick use and their like.  A function in extern "x86"
 * is the instruction of its name on vectors of 16 or 32 bytes; a const
 * parameter is its immediate byte.
 *
 * Both have what tells at run time which of the sets the CPU has.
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

/* since 1.101 it is core's own (stdarch), whose functions are over
   core::intrinsics::simd and LLVM's names (lower-vectors.cpp) */
static constexpr std::string_view newer = R"rust(
/* std_detect's, from the table that the C runtime fills before main */
#[macro_export]
macro_rules! is_x86_feature_detected {
    ("aes") => { $crate::arch::__features::__has(18) };
    ("pclmulqdq") => { $crate::arch::__features::__has(19) };
    ("rdrand") => { $crate::arch::__features::__has_more(1, 5) };
    ("rdseed") => { $crate::arch::__features::__has_more(1, 6) };
    ("tsc") => { true };
    ("mmx") => { true };
    ("sse") => { true };
    ("sse2") => { true };
    ("sse3") => { $crate::arch::__features::__has(5) };
    ("ssse3") => { $crate::arch::__features::__has(6) };
    ("sse4.1") => { $crate::arch::__features::__has(7) };
    ("sse4.2") => { $crate::arch::__features::__has(8) };
    ("sse4a") => { $crate::arch::__features::__has(11) };
    ("sha") => { $crate::arch::__features::__has_more(1, 10) };
    ("avx") => { $crate::arch::__features::__has(9) };
    ("avx2") => { $crate::arch::__features::__has(10) };
    ("sha512") => { false };
    ("sm3") => { false };
    ("sm4") => { false };
    ("avx512f") => { $crate::arch::__features::__has(15) };
    ("avx512cd") => { $crate::arch::__features::__has(23) };
    ("bmi1") => { $crate::arch::__features::__has(16) };
    ("bmi2") => { $crate::arch::__features::__has(17) };
    ("avx512er") => { false };
    ("avx512pf") => { false };
    ("avx512bw") => { $crate::arch::__features::__has(21) };
    ("avx512dq") => { $crate::arch::__features::__has(22) };
    ("avx512vl") => { $crate::arch::__features::__has(20) };
    ("avx512ifma") => { $crate::arch::__features::__has(27) };
    ("avx512vbmi") => { $crate::arch::__features::__has(26) };
    ("avx512vpopcntdq") => { $crate::arch::__features::__has(30) };
    ("avx512vbmi2") => { $crate::arch::__features::__has(31) };
    ("gfni") => { $crate::arch::__features::__has_more(0, 0) };
    ("vaes") => { $crate::arch::__features::__has_more(1, 14) };
    ("vpclmulqdq") => { $crate::arch::__features::__has_more(0, 1) };
    ("avx512vnni") => { $crate::arch::__features::__has_more(0, 2) };
    ("avx512bitalg") => { $crate::arch::__features::__has_more(0, 3) };
    ("avx512bf16") => { $crate::arch::__features::__has_more(0, 4) };
    ("avx512vp2intersect") => { $crate::arch::__features::__has_more(0, 5) };
    ("avx512fp16") => { $crate::arch::__features::__has_more(1, 30) };
    ("avxifma") => { false };
    ("avxneconvert") => { false };
    ("avxvnni") => { $crate::arch::__features::__has_more(1, 29) };
    ("avxvnniint16") => { false };
    ("avxvnniint8") => { false };
    ("amx-tile") => { $crate::arch::__features::__has_more(1, 21) };
    ("amx-int8") => { $crate::arch::__features::__has_more(1, 22) };
    ("amx-bf16") => { $crate::arch::__features::__has_more(1, 23) };
    ("amx-fp16") => { false };
    ("amx-complex") => { false };
    ("amx-avx512") => { false };
    ("amx-fp8") => { false };
    ("amx-movrs") => { false };
    ("amx-tf32") => { false };
    ("apxf") => { false };
    ("avx10.1") => { false };
    ("avx10.2") => { false };
    ("f16c") => { $crate::arch::__features::__has_more(0, 17) };
    ("fma") => { $crate::arch::__features::__has(14) };
    ("lzcnt") => { $crate::arch::__features::__has_more(0, 25) };
    ("tbm") => { $crate::arch::__features::__has_more(1, 12) };
    ("popcnt") => { $crate::arch::__features::__has(2) };
    ("fxsr") => { true };
    ("xsave") => { $crate::arch::__features::__has_more(1, 17) };
    ("xsaveopt") => { $crate::arch::__features::__has_more(1, 19) };
    ("xsaves") => { $crate::arch::__features::__has_more(1, 20) };
    ("xsavec") => { $crate::arch::__features::__has_more(1, 18) };
    ("cmpxchg16b") => { $crate::arch::__features::__has_more(0, 14) };
    ("kl") => { $crate::arch::__features::__has_more(1, 26) };
    ("widekl") => { $crate::arch::__features::__has_more(1, 28) };
    ("adx") => { $crate::arch::__features::__has_more(0, 8) };
    ("rtm") => { $crate::arch::__features::__has_more(1, 7) };
    ("clflushopt") => { $crate::arch::__features::__has_more(0, 11) };
    ("movbe") => { $crate::arch::__features::__has_more(0, 26) };
    ("movrs") => { false };
    ("ermsb") => { false };
    ("xop") => { $crate::arch::__features::__has(13) };
    ("x87") => { true };
    ($feature:tt,) => { $crate::is_x86_feature_detected!($feature) };
    ($feature:tt) => { $crate::compile_error!("this CPU feature cannot be asked for yet") };
}
#[path = "../../stdarch/crates/core_arch/src/mod.rs"]
mod core_arch;
/* what core_arch declares as LLVM's functions and the back end has no builtin
   for: the link's name with a _ for each point.  One that needs an immediate
   has it as a const parameter, from the last arguments (lower-llvm.cpp) */
mod __llvm {
use crate::arch::asm;
use crate::core_arch::arch::x86_64::*;
use crate::core_arch::simd::*;

macro_rules! compare {
    ($type:ident, $lane:ident, $($name:ident $op:tt)*) => { $(
        #[inline(always)]
        unsafe fn $name(a: $type, b: $type) -> i32 {
            let x: $lane = crate::intrinsics::simd::simd_extract(a, 0);
            let y: $lane = crate::intrinsics::simd::simd_extract(b, 0);
            (x $op y) as i32
        }
    )* };
}
compare!(__m128, f32,
    llvm_x86_sse_comieq_ss == llvm_x86_sse_comineq_ss != llvm_x86_sse_comilt_ss <
    llvm_x86_sse_comile_ss <= llvm_x86_sse_comigt_ss > llvm_x86_sse_comige_ss >=
    llvm_x86_sse_ucomieq_ss == llvm_x86_sse_ucomineq_ss != llvm_x86_sse_ucomilt_ss <
    llvm_x86_sse_ucomile_ss <= llvm_x86_sse_ucomigt_ss > llvm_x86_sse_ucomige_ss >=);
compare!(__m128d, f64,
    llvm_x86_sse2_comieq_sd == llvm_x86_sse2_comineq_sd != llvm_x86_sse2_comilt_sd <
    llvm_x86_sse2_comile_sd <= llvm_x86_sse2_comigt_sd > llvm_x86_sse2_comige_sd >=
    llvm_x86_sse2_ucomieq_sd == llvm_x86_sse2_ucomineq_sd != llvm_x86_sse2_ucomilt_sd <
    llvm_x86_sse2_ucomile_sd <= llvm_x86_sse2_ucomigt_sd > llvm_x86_sse2_ucomige_sd >=);

macro_rules! plain {
    ($($name:ident $text:literal)*) => { $(
        #[inline(always)]
        unsafe fn $name() { asm!($text, options(nostack, preserves_flags)) }
    )* };
}
plain!(llvm_x86_sse_sfence "sfence" llvm_x86_sse2_lfence "lfence"
    llvm_x86_sse2_mfence "mfence" llvm_x86_sse2_pause "pause" llvm_x86_xend "xend");

macro_rules! at_address {
    ($($name:ident $pointer:ty, $text:literal)*) => { $(
        #[inline(always)]
        unsafe fn $name(p: $pointer) { asm!($text, in(reg) p, options(nostack, preserves_flags)) }
    )* };
}
at_address!(llvm_x86_sse2_clflush *const u8, "clflush [{}]"
    llvm_x86_clflushopt *const u8, "clflushopt [{}]"
    llvm_x86_sse_ldmxcsr *const i8, "ldmxcsr [{}]"
    llvm_x86_sse_stmxcsr *mut i8, "stmxcsr [{}]"
    llvm_x86_fxsave *mut u8, "fxsave [{}]"
    llvm_x86_fxsave64 *mut u8, "fxsave64 [{}]"
    llvm_x86_fxrstor *const u8, "fxrstor [{}]"
    llvm_x86_fxrstor64 *const u8, "fxrstor64 [{}]");

macro_rules! state {
    ($($name:ident $pointer:ty, $text:literal)*) => { $(
        #[inline(always)]
        unsafe fn $name(p: $pointer, high: u32, low: u32) {
            asm!($text, in(reg) p, in("edx") high, in("eax") low, options(nostack, preserves_flags))
        }
    )* };
}
state!(llvm_x86_xsave *mut u8, "xsave [{}]"
    llvm_x86_xsave64 *mut u8, "xsave64 [{}]"
    llvm_x86_xsavec *mut u8, "xsavec [{}]"
    llvm_x86_xsavec64 *mut u8, "xsavec64 [{}]"
    llvm_x86_xsaveopt *mut u8, "xsaveopt [{}]"
    llvm_x86_xsaveopt64 *mut u8, "xsaveopt64 [{}]"
    llvm_x86_xsaves *mut u8, "xsaves [{}]"
    llvm_x86_xsaves64 *mut u8, "xsaves64 [{}]"
    llvm_x86_xrstor *const u8, "xrstor [{}]"
    llvm_x86_xrstor64 *const u8, "xrstor64 [{}]"
    llvm_x86_xrstors *const u8, "xrstors [{}]"
    llvm_x86_xrstors64 *const u8, "xrstors64 [{}]");
#[inline]
unsafe fn llvm_x86_xgetbv(which: u32) -> i64 {
    let (low, high): (u32, u32);
    asm!("xgetbv", in("ecx") which, out("eax") low, out("edx") high,
         options(nomem, nostack, preserves_flags));
    (high as i64) << 32 | low as i64
}
#[inline]
unsafe fn llvm_x86_xsetbv(which: u32, high: u32, low: u32) {
    asm!("xsetbv", in("ecx") which, in("eax") low, in("edx") high,
         options(nostack, preserves_flags));
}

macro_rules! bits_from {
    ($($name:ident $type:ident)*) => { $(
        #[inline(always)]
        unsafe fn $name(a: $type, control: $type) -> $type {
            let from = control & 0xff;
            let count = control >> 8 & 0xff;
            if from >= $type::BITS as $type { return 0; }
            if count >= $type::BITS as $type { return a >> from; }
            a >> from & ((1 << count) - 1)
        }
    )* };
}
bits_from!(llvm_x86_tbm_bextri_u32 u32 llvm_x86_tbm_bextri_u64 u64);

#[inline(always)]
unsafe fn llvm_x86_rdtsc() -> u64 {
    let (low, high): (u32, u32);
    asm!("rdtsc", out("eax") low, out("edx") high, options(nomem, nostack, preserves_flags));
    (high as u64) << 32 | low as u64
}
#[inline(always)]
unsafe fn llvm_x86_rdtscp() -> (u64, u32) {
    let (low, high, of): (u32, u32, u32);
    asm!("rdtscp", out("eax") low, out("edx") high, out("ecx") of,
         options(nomem, nostack, preserves_flags));
    ((high as u64) << 32 | low as u64, of)
}
macro_rules! random {
    ($($name:ident $type:ty, $text:literal)*) => { $(
        unsafe fn $name() -> ($type, i32) {
            let (made, is_made): ($type, u8);
            asm!($text, "setc {1}", out(reg) made, out(reg_byte) is_made, options(nomem, nostack));
            (made, is_made as i32)
        }
    )* };
}
random!(llvm_x86_rdrand_16 u16, "rdrand {0:x}" llvm_x86_rdrand_32 u32, "rdrand {0:e}"
    llvm_x86_rdrand_64 u64, "rdrand {0:r}" llvm_x86_rdseed_16 u16, "rdseed {0:x}"
    llvm_x86_rdseed_32 u32, "rdseed {0:e}" llvm_x86_rdseed_64 u64, "rdseed {0:r}");

macro_rules! carry {
    ($add:ident $subtract:ident $type:ident) => {
        #[inline(always)]
        unsafe fn $add(c: u8, a: $type, b: $type) -> (u8, $type) {
            let (x, first) = a.overflowing_add(b);
            let (x, second) = x.overflowing_add((c != 0) as $type);
            ((first | second) as u8, x)
        }
        #[inline(always)]
        unsafe fn $subtract(c: u8, a: $type, b: $type) -> (u8, $type) {
            let (x, first) = a.overflowing_sub(b);
            let (x, second) = x.overflowing_sub((c != 0) as $type);
            ((first | second) as u8, x)
        }
    };
}
carry!(llvm_x86_addcarry_32 llvm_x86_subborrow_32 u32);
carry!(llvm_x86_addcarry_64 llvm_x86_subborrow_64 u64);

macro_rules! general {
    ($($name:ident $type:ty, $text:literal)*) => { $(
        #[inline(always)]
        unsafe fn $name(x: $type, y: $type) -> $type {
            let made: $type;
            asm!($text, out(reg) made, in(reg) x, in(reg) y, options(pure, nomem, nostack));
            made
        }
    )* };
}
general!(llvm_x86_bmi_bextr_32 u32, "bextr {0:e}, {1:e}, {2:e}"
    llvm_x86_bmi_bextr_64 u64, "bextr {0:r}, {1:r}, {2:r}"
    llvm_x86_bmi_bzhi_32 u32, "bzhi {0:e}, {1:e}, {2:e}"
    llvm_x86_bmi_bzhi_64 u64, "bzhi {0:r}, {1:r}, {2:r}"
    llvm_x86_bmi_pdep_32 u32, "pdep {0:e}, {1:e}, {2:e}"
    llvm_x86_bmi_pdep_64 u64, "pdep {0:r}, {1:r}, {2:r}"
    llvm_x86_bmi_pext_32 u32, "pext {0:e}, {1:e}, {2:e}"
    llvm_x86_bmi_pext_64 u64, "pext {0:r}, {1:r}, {2:r}");

#[inline(always)]
unsafe fn llvm_x86_sse42_crc32_32_8(mut crc: u32, v: u8) -> u32 {
    asm!("crc32 {0:e}, {1}", inout(reg) crc, in(reg_byte) v,
         options(pure, nomem, nostack, preserves_flags));
    crc
}
#[inline(always)]
unsafe fn llvm_x86_sse42_crc32_32_16(mut crc: u32, v: u16) -> u32 {
    asm!("crc32 {0:e}, {1:x}", inout(reg) crc, in(reg) v,
         options(pure, nomem, nostack, preserves_flags));
    crc
}
#[inline(always)]
unsafe fn llvm_x86_sse42_crc32_32_32(mut crc: u32, v: u32) -> u32 {
    asm!("crc32 {0:e}, {1:e}", inout(reg) crc, in(reg) v,
         options(pure, nomem, nostack, preserves_flags));
    crc
}
#[inline(always)]
unsafe fn llvm_x86_sse42_crc32_64_64(mut crc: u64, v: u64) -> u64 {
    asm!("crc32 {0:r}, {1:r}", inout(reg) crc, in(reg) v,
         options(pure, nomem, nostack, preserves_flags));
    crc
}

macro_rules! vectors {
    ($($name:ident $a:ty, $b:ty, $text:literal)*) => { $(
        #[inline(always)]
        unsafe fn $name(mut a: $a, b: $b) -> $a {
            asm!($text, inout(xmm_reg) a, in(xmm_reg) b,
                 options(pure, nomem, nostack, preserves_flags));
            a
        }
    )* };
}
vectors!(llvm_x86_sse_max_ss __m128, __m128, "maxss {}, {}"
    llvm_x86_sse_min_ss __m128, __m128, "minss {}, {}"
    llvm_x86_sse2_max_sd __m128d, __m128d, "maxsd {}, {}"
    llvm_x86_sse2_min_sd __m128d, __m128d, "minsd {}, {}"
    llvm_x86_sse2_cvtsd2ss __m128, __m128d, "cvtsd2ss {}, {}"
    llvm_x86_ssse3_psign_b_128 i8x16, i8x16, "psignb {}, {}"
    llvm_x86_ssse3_psign_w_128 i16x8, i16x8, "psignw {}, {}"
    llvm_x86_ssse3_psign_d_128 i32x4, i32x4, "psignd {}, {}"
    llvm_x86_aesni_aesenc __m128i, __m128i, "aesenc {}, {}"
    llvm_x86_aesni_aesenclast __m128i, __m128i, "aesenclast {}, {}"
    llvm_x86_aesni_aesdec __m128i, __m128i, "aesdec {}, {}"
    llvm_x86_aesni_aesdeclast __m128i, __m128i, "aesdeclast {}, {}"
    llvm_x86_sha1msg1 i32x4, i32x4, "sha1msg1 {}, {}"
    llvm_x86_sha1msg2 i32x4, i32x4, "sha1msg2 {}, {}"
    llvm_x86_sha1nexte i32x4, i32x4, "sha1nexte {}, {}"
    llvm_x86_sha256msg1 i32x4, i32x4, "sha256msg1 {}, {}"
    llvm_x86_sha256msg2 i32x4, i32x4, "sha256msg2 {}, {}"
    llvm_x86_sse4a_extrq i64x2, i8x16, "extrq {}, {}"
    llvm_x86_sse4a_insertq i64x2, i64x2, "insertq {}, {}");
macro_rules! vectors_by {
    ($($name:ident $a:ty, $how:ty, $text:literal)*) => { $(
        #[inline(always)]
        unsafe fn $name<const HOW: $how>(mut a: $a, b: $a) -> $a {
            asm!($text, inout(xmm_reg) a, in(xmm_reg) b, const HOW as u8,
                 options(pure, nomem, nostack, preserves_flags));
            a
        }
    )* };
}
vectors_by!(llvm_x86_sse_cmp_ss __m128, i8, "cmpss {}, {}, {}"
    llvm_x86_sse2_cmp_sd __m128d, i8, "cmpsd {}, {}, {}"
    llvm_x86_sse41_dpps __m128, u8, "dpps {}, {}, {}"
    llvm_x86_sse41_dppd __m128d, u8, "dppd {}, {}, {}"
    llvm_x86_sse41_insertps __m128, u8, "insertps {}, {}, {}"
    llvm_x86_sse41_round_ss __m128, i32, "roundss {}, {}, {}"
    llvm_x86_sse41_round_sd __m128d, i32, "roundsd {}, {}, {}"
    llvm_x86_pclmulqdq __m128i, u8, "pclmulqdq {}, {}, {}"
    llvm_x86_sha1rnds4 i32x4, i8, "sha1rnds4 {}, {}, {}");
macro_rules! vector {
    ($($name:ident $a:ty, $made:ty, $register:ident $text:literal)*) => { $(
        #[inline(always)]
        unsafe fn $name(a: $a) -> $made {
            let made: $made;
            asm!($text, out($register) made, in(xmm_reg) a,
                 options(pure, nomem, nostack, preserves_flags));
            made
        }
    )* };
}
vector!(llvm_x86_sse2_cvtpd2dq __m128d, i32x4, xmm_reg "cvtpd2dq {}, {}"
    llvm_x86_sse41_phminposuw u16x8, u16x8, xmm_reg "phminposuw {}, {}"
    llvm_x86_aesni_aesimc __m128i, __m128i, xmm_reg "aesimc {}, {}"
    llvm_x86_sse_cvtss2si __m128, i32, reg "cvtss2si {:e}, {}"
    llvm_x86_sse_cvttss2si __m128, i32, reg "cvttss2si {:e}, {}"
    llvm_x86_sse_cvtss2si64 __m128, i64, reg "cvtss2si {:r}, {}"
    llvm_x86_sse_cvttss2si64 __m128, i64, reg "cvttss2si {:r}, {}"
    llvm_x86_sse2_cvtsd2si __m128d, i32, reg "cvtsd2si {:e}, {}"
    llvm_x86_sse2_cvttsd2si __m128d, i32, reg "cvttsd2si {:e}, {}"
    llvm_x86_sse2_cvtsd2si64 __m128d, i64, reg "cvtsd2si {:r}, {}"
    llvm_x86_sse2_cvttsd2si64 __m128d, i64, reg "cvttsd2si {:r}, {}");
macro_rules! by_lanes {
    ($($name:ident $vector:ty, $register:ident $text:literal)*) => { $(
        #[inline(always)]
        unsafe fn $name(a: $vector, by: $vector) -> $vector {
            let made: $vector;
            asm!($text, out($register) made, in($register) a, in($register) by,
                 options(pure, nomem, nostack, preserves_flags));
            made
        }
    )* };
}
by_lanes!(llvm_x86_avx2_psllv_d i32x4, xmm_reg "vpsllvd {}, {}, {}"
    llvm_x86_avx2_psllv_d_256 i32x8, ymm_reg "vpsllvd {}, {}, {}"
    llvm_x86_avx2_psllv_q i64x2, xmm_reg "vpsllvq {}, {}, {}"
    llvm_x86_avx2_psllv_q_256 i64x4, ymm_reg "vpsllvq {}, {}, {}"
    llvm_x86_avx2_psrlv_d i32x4, xmm_reg "vpsrlvd {}, {}, {}"
    llvm_x86_avx2_psrlv_d_256 i32x8, ymm_reg "vpsrlvd {}, {}, {}"
    llvm_x86_avx2_psrlv_q i64x2, xmm_reg "vpsrlvq {}, {}, {}"
    llvm_x86_avx2_psrlv_q_256 i64x4, ymm_reg "vpsrlvq {}, {}, {}"
    llvm_x86_avx2_psrav_d i32x4, xmm_reg "vpsravd {}, {}, {}"
    llvm_x86_avx2_psrav_d_256 i32x8, ymm_reg "vpsravd {}, {}, {}");
#[inline(always)]
unsafe fn llvm_x86_sse_rcp_ss(mut a: __m128) -> __m128 {
    asm!("rcpss {0}, {0}", inout(xmm_reg) a, options(pure, nomem, nostack, preserves_flags));
    a
}
#[inline(always)]
unsafe fn llvm_x86_sse_rsqrt_ss(mut a: __m128) -> __m128 {
    asm!("rsqrtss {0}, {0}", inout(xmm_reg) a, options(pure, nomem, nostack, preserves_flags));
    a
}
#[inline(always)]
unsafe fn llvm_x86_sse41_round_pd<const HOW: i32>(a: __m128d) -> __m128d {
    let made: __m128d;
    asm!("roundpd {}, {}, {}", out(xmm_reg) made, in(xmm_reg) a, const HOW as u8,
         options(pure, nomem, nostack, preserves_flags));
    made
}
#[inline(always)]
unsafe fn llvm_x86_aesni_aeskeygenassist<const HOW: u8>(a: __m128i) -> __m128i {
    let made: __m128i;
    asm!("aeskeygenassist {}, {}, {}", out(xmm_reg) made, in(xmm_reg) a, const HOW,
         options(pure, nomem, nostack, preserves_flags));
    made
}
#[inline(always)]
unsafe fn llvm_x86_sse41_mpsadbw<const HOW: u8>(mut a: u8x16, b: u8x16) -> u16x8 {
    asm!("mpsadbw {}, {}, {}", inout(xmm_reg) a, in(xmm_reg) b, const HOW,
         options(pure, nomem, nostack, preserves_flags));
    crate::mem::transmute(a)
}
#[inline(always)]
unsafe fn llvm_x86_sha256rnds2(mut a: i32x4, b: i32x4, k: i32x4) -> i32x4 {
    asm!("sha256rnds2 {}, {}, xmm0", inout(xmm_reg) a, in(xmm_reg) b, in("xmm0") k,
         options(pure, nomem, nostack, preserves_flags));
    a
}
#[inline(always)]
unsafe fn llvm_x86_sse3_ldu_dq(p: *const i8) -> i8x16 {
    let made: i8x16;
    asm!("lddqu {}, [{}]", out(xmm_reg) made, in(reg) p,
         options(pure, readonly, nostack, preserves_flags));
    made
}
#[inline(always)]
unsafe fn llvm_x86_sse41_ptestnzc(a: i64x2, b: i64x2) -> i32 {
    let made: u8;
    asm!("ptest {}, {}", "seta {}", in(xmm_reg) a, in(xmm_reg) b, out(reg_byte) made,
         options(pure, nomem, nostack));
    made as i32
}
#[inline(always)]
unsafe fn llvm_x86_sse4a_extrqi<const LENGTH: u8, const AT: u8>(mut x: i64x2) -> i64x2 {
    asm!("extrq {}, {}, {}", inout(xmm_reg) x, const LENGTH, const AT,
         options(pure, nomem, nostack, preserves_flags));
    x
}
#[inline(always)]
unsafe fn llvm_x86_sse4a_insertqi<const LENGTH: u8, const AT: u8>(mut x: i64x2, y: i64x2) -> i64x2 {
    asm!("insertq {}, {}, {}, {}", inout(xmm_reg) x, in(xmm_reg) y, const LENGTH, const AT,
         options(pure, nomem, nostack, preserves_flags));
    x
}
macro_rules! strings {
    ($($implicit:ident $explicit:ident $set:literal)*) => { $(
        #[target_feature(enable = "sse4.2")]
        unsafe fn $implicit<const HOW: i8>(a: i8x16, b: i8x16) -> i32 {
            let made: u8;
            asm!("pcmpistri {}, {}, {}", $set, in(xmm_reg) a, in(xmm_reg) b, const HOW as u8,
                 out(reg_byte) made, out("ecx") _, options(pure, nomem, nostack));
            made as i32
        }
        #[target_feature(enable = "sse4.2")]
        unsafe fn $explicit<const HOW: i8>(a: i8x16, la: i32, b: i8x16, lb: i32) -> i32 {
            let made: u8;
            asm!("pcmpestri {}, {}, {}", $set, in(xmm_reg) a, in(xmm_reg) b, const HOW as u8,
                 out(reg_byte) made, in("eax") la, in("edx") lb, out("ecx") _,
                 options(pure, nomem, nostack));
            made as i32
        }
    )* };
}
strings!(llvm_x86_sse42_pcmpistria128 llvm_x86_sse42_pcmpestria128 "seta {}"
    llvm_x86_sse42_pcmpistric128 llvm_x86_sse42_pcmpestric128 "setc {}"
    llvm_x86_sse42_pcmpistrio128 llvm_x86_sse42_pcmpestrio128 "seto {}"
    llvm_x86_sse42_pcmpistris128 llvm_x86_sse42_pcmpestris128 "sets {}"
    llvm_x86_sse42_pcmpistriz128 llvm_x86_sse42_pcmpestriz128 "setz {}");
#[target_feature(enable = "sse4.2")]
#[inline]
unsafe fn llvm_x86_sse42_pcmpistri128<const HOW: i8>(a: i8x16, b: i8x16) -> i32 {
    let made: i32;
    asm!("pcmpistri {}, {}, {}", in(xmm_reg) a, in(xmm_reg) b, const HOW as u8, out("ecx") made,
         options(pure, nomem, nostack));
    made
}
#[target_feature(enable = "sse4.2")]
#[inline]
unsafe fn llvm_x86_sse42_pcmpestri128<const HOW: i8>(a: i8x16, la: i32, b: i8x16, lb: i32) -> i32 {
    let made: i32;
    asm!("pcmpestri {}, {}, {}", in(xmm_reg) a, in(xmm_reg) b, const HOW as u8,
         in("eax") la, in("edx") lb, out("ecx") made, options(pure, nomem, nostack));
    made
}
#[target_feature(enable = "sse4.2")]
#[inline]
unsafe fn llvm_x86_sse42_pcmpistrm128<const HOW: i8>(a: i8x16, b: i8x16) -> i8x16 {
    let made: i8x16;
    asm!("pcmpistrm {}, {}, {}", in(xmm_reg) a, in(xmm_reg) b, const HOW as u8, out("xmm0") made,
         options(pure, nomem, nostack));
    made
}
#[target_feature(enable = "sse4.2")]
#[inline]
unsafe fn llvm_x86_sse42_pcmpestrm128<const HOW: i8>(a: i8x16, la: i32, b: i8x16, lb: i32) -> u8x16 {
    let made: u8x16;
    asm!("pcmpestrm {}, {}, {}", in(xmm_reg) a, in(xmm_reg) b, const HOW as u8,
         in("eax") la, in("edx") lb, out("xmm0") made, options(pure, nomem, nostack));
    made
}

#[inline]
unsafe fn llvm_x86_xbegin() -> i32 {
    let mut state: i32 = -1;
    asm!("xbegin 2f", "2:", inout("eax") state, options(nostack));
    state
}
#[inline]
unsafe fn llvm_x86_xtest() -> i32 {
    let is_in: u8;
    asm!("xtest", "setnz {}", out(reg_byte) is_in, options(nomem, nostack));
    is_in as i32
}
#[inline]
unsafe fn llvm_x86_xabort<const CODE: i8>() {
    asm!("xabort {}", const CODE as u8, options(nostack));
}
#[inline(always)]
unsafe fn llvm_prefetch_p0(p: *const i8, writes: i32, near: i32, _data: i32) {
    match (writes, near) {
        (0, 3) => asm!("prefetcht0 [{}]", in(reg) p, options(readonly, nostack, preserves_flags)),
        (0, 2) => asm!("prefetcht1 [{}]", in(reg) p, options(readonly, nostack, preserves_flags)),
        (0, 1) => asm!("prefetcht2 [{}]", in(reg) p, options(readonly, nostack, preserves_flags)),
        (0, _) => asm!("prefetchnta [{}]", in(reg) p, options(readonly, nostack, preserves_flags)),
        _ => asm!("prefetchw [{}]", in(reg) p, options(readonly, nostack, preserves_flags)),
    }
}
}
pub mod arch {
pub use crate::{asm, global_asm, naked_asm};
pub use crate::is_x86_feature_detected;
pub use crate::core_arch::arch::*;
pub mod __features {
extern "C" {
    static __cpu_model: [u32; 4];
    static __cpu_features2: [u32; 3];
}
pub fn __has(feature: u32) -> bool { unsafe { __cpu_model[3] >> feature & 1 != 0 } }
pub fn __has_more(word: usize, bit: u32) -> bool { unsafe { __cpu_features2[word] >> bit & 1 != 0 } }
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
    pub mod aarch64 {
        pub struct SY;
        pub unsafe fn __yield() {}
        pub unsafe fn __isb(_: SY) {
            unsafe { super::asm!("isb sy", options(nostack, preserves_flags)) }
        }
    }
}
)rust";

/* core_arch's f16c.rs, which casts lanes of the type f16 */
static constexpr std::string_view half_floats = R"rust(
use crate::arch::asm;
use crate::core_arch::x86::*;

#[inline]
#[target_feature(enable = "f16c")]
#[stable(feature = "x86_f16c_intrinsics", since = "1.68.0")]
pub fn _mm_cvtph_ps(a: __m128i) -> __m128 {
    let made: __m128;
    unsafe { asm!("vcvtph2ps {}, {}", out(xmm_reg) made, in(xmm_reg) a,
                  options(pure, nomem, nostack, preserves_flags)) }
    made
}
#[inline]
#[target_feature(enable = "f16c")]
#[stable(feature = "x86_f16c_intrinsics", since = "1.68.0")]
pub fn _mm256_cvtph_ps(a: __m128i) -> __m256 {
    let made: __m256;
    unsafe { asm!("vcvtph2ps {}, {}", out(ymm_reg) made, in(xmm_reg) a,
                  options(pure, nomem, nostack, preserves_flags)) }
    made
}
#[inline]
#[target_feature(enable = "f16c")]
#[rustc_legacy_const_generics(1)]
#[stable(feature = "x86_f16c_intrinsics", since = "1.68.0")]
pub fn _mm_cvtps_ph<const IMM_ROUNDING: i32>(a: __m128) -> __m128i {
    static_assert_uimm_bits!(IMM_ROUNDING, 3);
    let made: __m128i;
    unsafe { asm!("vcvtps2ph {}, {}, {}", out(xmm_reg) made, in(xmm_reg) a, const IMM_ROUNDING,
                  options(pure, nomem, nostack, preserves_flags)) }
    made
}
#[inline]
#[target_feature(enable = "f16c")]
#[rustc_legacy_const_generics(1)]
#[stable(feature = "x86_f16c_intrinsics", since = "1.68.0")]
pub fn _mm256_cvtps_ph<const IMM_ROUNDING: i32>(a: __m256) -> __m128i {
    static_assert_uimm_bits!(IMM_ROUNDING, 3);
    let made: __m128i;
    unsafe { asm!("vcvtps2ph {}, {}, {}", out(xmm_reg) made, in(ymm_reg) a, const IMM_ROUNDING,
                  options(pure, nomem, nostack, preserves_flags)) }
    made
}
)rust";

/* its cmpxchg16b.rs, which exchanges a u128 atomically; rbx is the
   compiler's own */
static constexpr std::string_view exchange_16 = R"rust(
use crate::arch::asm;
use crate::sync::atomic::Ordering;

#[inline]
#[target_feature(enable = "cmpxchg16b")]
#[stable(feature = "cmpxchg16b_intrinsic", since = "1.67.0")]
pub unsafe fn cmpxchg16b(dst: *mut u128, old: u128, new: u128,
                         success: Ordering, failure: Ordering) -> u128 {
    match failure {
        Ordering::Release => panic!("there is no such thing as a release failure ordering"),
        Ordering::AcqRel => panic!("there is no such thing as an acquire-release failure ordering"),
        _ => {}
    }
    let _ = success;
    let (mut low, mut high) = (old as u64, (old >> 64) as u64);
    asm!("xchg {0}, rbx", "lock cmpxchg16b [rdi]", "mov rbx, {0}",
         inout(reg) new as u64 => _, in("rdi") dst, in("rcx") (new >> 64) as u64,
         inout("rax") low, inout("rdx") high, options(nostack));
    (high as u128) << 64 | low as u128
}
)rust";

std::string_view arch_module(std::string_view name)
{
    if (name == "cmpxchg16b")
        return exchange_16;
    if (name == "f16c")
        return half_floats;
    return {};
}

std::string_view arch_source(bool is_arm, bool is_newer)
{
    if (is_arm)
        return arm;
    if (is_newer)
        return newer;
    return x86;
}

} // namespace rust

} // extern "C++"
