/* rust-run-target: x86_64 */
// The integer functions of core::arch::x86_64 that memchr and aho-corasick use,
// and their like, on 16 and 32 bytes (more: core-arch-lanes.rs).
use std::arch::x86_64::*;
use std::mem::transmute;

fn print(name: &str, bytes: &[u8]) {
    print!("{} ", name);
    for b in bytes {
        print!("{:02x}", *b);
    }
    println!();
}
macro_rules! two {
    ($a:expr, $b:expr, $size:literal: $($f:ident)*) => { $( print(stringify!($f), &transmute::<_, [u8; $size]>($f($a, $b))); )* }
}
macro_rules! one {
    ($a:expr, $size:literal: $($f:ident)*) => { $( print(stringify!($f), &transmute::<_, [u8; $size]>($f($a))); )* }
}
macro_rules! counted {
    ($a:expr, $size:literal: $($f:ident)*) => { $(
        print(stringify!($f), &transmute::<_, [u8; $size]>($f::<1>($a)));
        print(stringify!($f), &transmute::<_, [u8; $size]>($f($a, 7)));
        print(stringify!($f), &transmute::<_, [u8; $size]>($f($a, 0x4e)));
    )* }
}

#[target_feature(enable = "sse4.2")]
unsafe fn narrow(a: __m128i, b: __m128i) {
    two! { a, b, 16:
        _mm_add_epi8 _mm_add_epi16 _mm_add_epi32 _mm_add_epi64 _mm_sub_epi8 _mm_sub_epi16
        _mm_sub_epi32 _mm_sub_epi64 _mm_adds_epi8 _mm_adds_epi16 _mm_adds_epu8 _mm_adds_epu16
        _mm_subs_epi8 _mm_subs_epi16 _mm_subs_epu8 _mm_subs_epu16 _mm_and_si128 _mm_or_si128
        _mm_xor_si128 _mm_cmpeq_epi8 _mm_cmpeq_epi16 _mm_cmpeq_epi32 _mm_cmpeq_epi64
        _mm_cmpgt_epi8 _mm_cmpgt_epi16 _mm_cmpgt_epi32 _mm_cmpgt_epi64 _mm_mullo_epi16
        _mm_mullo_epi32 _mm_mulhi_epi16 _mm_mulhi_epu16 _mm_mul_epu32 _mm_madd_epi16
        _mm_maddubs_epi16 _mm_mulhrs_epi16 _mm_min_epu8 _mm_max_epu8 _mm_min_epi16 _mm_max_epi16
        _mm_min_epi8 _mm_max_epi8 _mm_min_epu16 _mm_max_epu16 _mm_min_epi32 _mm_max_epi32
        _mm_min_epu32 _mm_max_epu32 _mm_packs_epi16 _mm_packs_epi32 _mm_packus_epi16
        _mm_packus_epi32 _mm_unpacklo_epi8 _mm_unpacklo_epi16 _mm_unpacklo_epi32
        _mm_unpacklo_epi64 _mm_unpackhi_epi8 _mm_unpackhi_epi16 _mm_unpackhi_epi32
        _mm_unpackhi_epi64 _mm_shuffle_epi8 _mm_avg_epu8 _mm_avg_epu16 _mm_sad_epu8
        _mm_andnot_si128 _mm_cmplt_epi8 _mm_cmplt_epi16 _mm_cmplt_epi32
    }
    one! { a, 16:
        _mm_abs_epi8 _mm_abs_epi16 _mm_abs_epi32
    }
    counted! { a, 16:
        _mm_slli_epi16 _mm_slli_epi32 _mm_slli_epi64 _mm_srli_epi16 _mm_srli_epi32
        _mm_srli_epi64 _mm_srai_epi16 _mm_srai_epi32 _mm_slli_si128 _mm_srli_si128
        _mm_bslli_si128 _mm_bsrli_si128 _mm_shuffle_epi32 _mm_shufflelo_epi16
        _mm_shufflehi_epi16
    }
}

#[target_feature(enable = "avx2")]
unsafe fn wide(a: __m256i, b: __m256i) {
    two! { a, b, 32:
        _mm256_add_epi8 _mm256_add_epi16 _mm256_add_epi32 _mm256_add_epi64 _mm256_sub_epi8
        _mm256_sub_epi16 _mm256_sub_epi32 _mm256_sub_epi64 _mm256_adds_epi8 _mm256_adds_epi16
        _mm256_adds_epu8 _mm256_adds_epu16 _mm256_subs_epi8 _mm256_subs_epi16 _mm256_subs_epu8
        _mm256_subs_epu16 _mm256_and_si256 _mm256_or_si256 _mm256_xor_si256 _mm256_cmpeq_epi8
        _mm256_cmpeq_epi16 _mm256_cmpeq_epi32 _mm256_cmpeq_epi64 _mm256_cmpgt_epi8
        _mm256_cmpgt_epi16 _mm256_cmpgt_epi32 _mm256_cmpgt_epi64 _mm256_mullo_epi16
        _mm256_mullo_epi32 _mm256_mulhi_epi16 _mm256_mulhi_epu16 _mm256_mul_epu32
        _mm256_madd_epi16 _mm256_maddubs_epi16 _mm256_mulhrs_epi16 _mm256_min_epu8
        _mm256_max_epu8 _mm256_min_epi16 _mm256_max_epi16 _mm256_min_epi8 _mm256_max_epi8
        _mm256_min_epu16 _mm256_max_epu16 _mm256_min_epi32 _mm256_max_epi32 _mm256_min_epu32
        _mm256_max_epu32 _mm256_packs_epi16 _mm256_packs_epi32 _mm256_packus_epi16
        _mm256_packus_epi32 _mm256_unpacklo_epi8 _mm256_unpacklo_epi16 _mm256_unpacklo_epi32
        _mm256_unpacklo_epi64 _mm256_unpackhi_epi8 _mm256_unpackhi_epi16 _mm256_unpackhi_epi32
        _mm256_unpackhi_epi64 _mm256_shuffle_epi8 _mm256_avg_epu8 _mm256_avg_epu16
        _mm256_sad_epu8 _mm256_andnot_si256
    }
    one! { a, 32:
        _mm256_abs_epi8 _mm256_abs_epi16 _mm256_abs_epi32
    }
    counted! { a, 32:
        _mm256_slli_epi16 _mm256_slli_epi32 _mm256_slli_epi64 _mm256_srli_epi16
        _mm256_srli_epi32 _mm256_srli_epi64 _mm256_srai_epi16 _mm256_srai_epi32
        _mm256_slli_si256 _mm256_srli_si256 _mm256_bslli_epi128 _mm256_bsrli_epi128
        _mm256_shuffle_epi32 _mm256_shufflelo_epi16 _mm256_shufflehi_epi16
    }
}

#[target_feature(enable = "sse4.2,pclmulqdq", enable = "popcnt")]
unsafe fn others(a: __m128i, b: __m128i) {
    print("alignr", &transmute::<_, [u8; 16]>(_mm_alignr_epi8::<13>(a, b)));
    print("alignr", &transmute::<_, [u8; 16]>(_mm_alignr_epi8(a, b, 15)));
    print("clmul", &transmute::<_, [u8; 16]>(_mm_clmulepi64_si128(a, b, 0x10)));
    print("blendv", &transmute::<_, [u8; 16]>(_mm_blendv_epi8(a, b, _mm_cmpgt_epi8(a, b))));
    print("set", &transmute::<_, [u8; 16]>(_mm_set_epi8(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16)));
    print("setr", &transmute::<_, [u8; 16]>(_mm_setr_epi16(1, 2, 3, 4, 5, 6, 7, -8)));
    print("set", &transmute::<_, [u8; 16]>(_mm_set_epi32(1, 2, 3, -4)));
    print("set", &transmute::<_, [u8; 16]>(_mm_set_epi64x(1, -2)));
    print("set1", &transmute::<_, [u8; 16]>(_mm_set1_epi8(-3)));
    print("set1", &transmute::<_, [u8; 16]>(_mm_set1_epi16(-300)));
    print("set1", &transmute::<_, [u8; 16]>(_mm_set1_epi32(-70000)));
    print("set1", &transmute::<_, [u8; 16]>(_mm_set1_epi64x(-5)));
    print("zero", &transmute::<_, [u8; 16]>(_mm_setzero_si128()));
    print("cvt", &transmute::<_, [u8; 16]>(_mm_cvtsi32_si128(-2)));
    print("cvt", &transmute::<_, [u8; 16]>(_mm_cvtsi64_si128(-2)));
    print("insert", &transmute::<_, [u8; 16]>(_mm_insert_epi8(a, 0x1ff, 3)));
    print("insert", &transmute::<_, [u8; 16]>(_mm_insert_epi16::<3>(a, 0x1ffff)));
    print("insert", &transmute::<_, [u8; 16]>(_mm_insert_epi32::<3>(a, -1)));
    print("insert", &transmute::<_, [u8; 16]>(_mm_insert_epi64::<1>(a, -1)));
    println!("{} {} {}", _mm_movemask_epi8(a), _mm_cvtsi128_si32(a), _mm_cvtsi128_si64(a));
    println!("{} {}", _mm_extract_epi8::<0>(b), _mm_extract_epi16(b, 1));
    println!("{} {}", _mm_extract_epi32::<2>(b), _mm_extract_epi64::<1>(b));
    println!("{} {}", _mm_testz_si128(a, b), _mm_testz_si128(a, _mm_setzero_si128()));
    println!("{} {}", _popcnt32(-2), _popcnt64(-2));
    let mut text = [0u8; 40];
    _mm_storeu_si128(text.as_mut_ptr().add(5) as *mut __m128i, a);
    _mm_storel_epi64(text.as_mut_ptr().add(27) as *mut __m128i, b);
    print("loadu", &transmute::<_, [u8; 16]>(_mm_loadu_si128(text.as_ptr().add(3) as *const __m128i)));
    print("lddqu", &transmute::<_, [u8; 16]>(_mm_lddqu_si128(text.as_ptr().add(21) as *const __m128i)));
    print("loadl", &transmute::<_, [u8; 16]>(_mm_loadl_epi64(text.as_ptr().add(6) as *const __m128i)));
    let mut kept = a;
    _mm_store_si128(&mut kept, b);
    print("load", &transmute::<_, [u8; 16]>(_mm_load_si128(&kept)));
}

#[target_feature(enable = "avx2")]
unsafe fn others_wide(a: __m256i, b: __m256i) {
    print("alignr", &transmute::<_, [u8; 32]>(_mm256_alignr_epi8::<13>(a, b)));
    print("permute4x64", &transmute::<_, [u8; 32]>(_mm256_permute4x64_epi64::<0x1b>(a)));
    print("permute2x128", &transmute::<_, [u8; 32]>(_mm256_permute2x128_si256::<0x21>(a, b)));
    print("blendv", &transmute::<_, [u8; 32]>(_mm256_blendv_epi8(a, b, _mm256_cmpgt_epi8(a, b))));
    print("setr", &transmute::<_, [u8; 32]>(_mm256_setr_epi32(1, 2, 3, 4, 5, 6, 7, -8)));
    print("set", &transmute::<_, [u8; 32]>(_mm256_set_epi64x(1, 2, 3, -4)));
    print("set", &transmute::<_, [u8; 32]>(_mm256_set_epi16(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16)));
    print("set1", &transmute::<_, [u8; 32]>(_mm256_set1_epi8(-3)));
    print("set1", &transmute::<_, [u8; 32]>(_mm256_set1_epi16(-300)));
    print("set1", &transmute::<_, [u8; 32]>(_mm256_set1_epi32(-70000)));
    print("set1", &transmute::<_, [u8; 32]>(_mm256_set1_epi64x(-5)));
    print("zero", &transmute::<_, [u8; 32]>(_mm256_setzero_si256()));
    print("low", &transmute::<_, [u8; 16]>(_mm256_castsi256_si128(a)));
    print("high", &transmute::<_, [u8; 16]>(_mm256_extracti128_si256::<1>(a)));
    print("insert", &transmute::<_, [u8; 32]>(_mm256_inserti128_si256::<1>(a, _mm256_castsi256_si128(b))));
    print("broadcast", &transmute::<_, [u8; 32]>(_mm256_broadcastsi128_si256(_mm256_castsi256_si128(b))));
    print("insert", &transmute::<_, [u8; 32]>(_mm256_insert_epi8::<17>(a, -1)));
    println!("{} {}", _mm256_movemask_epi8(a), _mm256_movemask_epi8(b));
    println!("{} {}", _mm256_extract_epi8::<31>(b), _mm256_extract_epi64::<3>(b));
    println!("{}", _mm256_testz_si256(a, b));
    let mut text = [0u8; 40];
    _mm256_storeu_si256(text.as_mut_ptr().add(5) as *mut __m256i, a);
    print("loadu", &transmute::<_, [u8; 32]>(_mm256_loadu_si256(text.as_ptr().add(3) as *const __m256i)));
}

fn main() {
    let mut a = [0u8; 32];
    let mut b = [0u8; 32];
    for i in 0..32 {
        a[i] = (i * 73 + 11) as u8;
        b[i] = (i * i * 29 + 200) as u8;
    }
    // (lanes that are the same, and shuffles' indexes)
    b[4..8].copy_from_slice(&a[4..8]);
    b[16..24].copy_from_slice(&a[16..24]);
    unsafe {
        let (wide_a, wide_b): (__m256i, __m256i) = (transmute(a), transmute(b));
        let low_a = _mm_loadu_si128(a.as_ptr() as *const __m128i);
        let low_b = _mm_loadu_si128(b.as_ptr() as *const __m128i);
        narrow(low_a, low_b);
        others(low_a, low_b);
        if is_x86_feature_detected!("avx2") {
            wide(wide_a, wide_b);
            others_wide(wide_a, wide_b);
        }
    }
}
