/* rust-fail-flags: -target x86_64-linux-gnu */
use std::arch::x86_64::*;
#[repr(C)]
struct One(__m256i);
#[repr(C)]
struct Two(__m256i, __m256i);
unsafe extern "C" {
    fn takes(a: *const __m256i, b: Two) -> __m128i;
    fn gives() -> One;
}
fn main() {
    unsafe {
        let v = _mm256_setzero_si256();
        takes(&v, Two(v, v));
        gives();
    }
}
