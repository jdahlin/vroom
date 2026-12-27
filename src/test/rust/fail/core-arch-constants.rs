/* rust-fail-flags: -target x86_64-linux-gnu */
use std::arch::x86_64::*;
#[target_feature(enable = "sse2")]
fn shifted<const N: i32>(a: __m128i) -> __m128i { _mm_slli_epi16::<N>(a) }
fn main() {
    unsafe {
        let (a, b) = (_mm_setzero_si128(), _mm256_setzero_si256());
        _mm_extract_epi8::<15>(a);
        _mm_extract_epi8::<16>(a);
        _mm_extract_epi8::<-1>(a);
        _mm_insert_epi32::<4>(a, 1);
        _mm_insert_epi16(a, 1, 8);
        _mm256_extracti128_si256::<2>(b);
        _mm_slli_epi16::<255>(a);
        _mm_slli_epi16::<256>(a);
        shifted::<255>(a);
        shifted::<-1>(a);
    }
}
