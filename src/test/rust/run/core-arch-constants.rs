/* rust-run-needs: newer std */
/* rust-run-target: x86_64 */
// core::arch's functions evaluated in constants, and as values
#![feature(stdarch_const_x86)]
use std::arch::x86_64::*;

const BYTES: __m128i = unsafe {
    let a = _mm_setr_epi32(1, -2, 3, 0x7fffffff);
    _mm_add_epi32(_mm_slli_epi32::<2>(a), _mm_shuffle_epi32::<0x1b>(a))
};
const MASK: i32 = unsafe { _mm_movemask_epi8(_mm_cmpgt_epi32(BYTES, _mm_setzero_si128())) };
static FLOATS: __m128 = unsafe { _mm_mul_ps(_mm_set1_ps(1.5), _mm_setr_ps(1.0, 2.0, 3.0, 4.0)) };
const LOW: f32 = unsafe { _mm_cvtss_f32(FLOATS_AGAIN) };
const FLOATS_AGAIN: __m128 = unsafe { _mm_sub_ps(_mm_set1_ps(1.5), _mm_set1_ps(0.25)) };

fn twice(f: unsafe fn(__m128, __m128) -> __m128, a: __m128) -> __m128 {
    unsafe { f(a, a) }
}

fn each(of: &[__m128], f: &dyn Fn(__m128) -> __m128) -> Vec<__m128> {
    of.iter().map(|&x| f(x)).collect()
}

fn main() {
    println!("{BYTES:?} {MASK} {FLOATS:?} {LOW}");
    println!(
        "{:?} {:?}",
        twice(_mm_add_ps, FLOATS),
        twice(_mm_mul_ps, FLOATS)
    );
    println!(
        "{:?}",
        each(&[FLOATS, FLOATS_AGAIN], &|x| unsafe {
            _mm_sub_ps(x, FLOATS_AGAIN)
        })
    );
    let functions: [unsafe fn(__m128i) -> i32; 2] = [_mm_movemask_epi8, _mm_cvtsi128_si32];
    for f in functions {
        println!("{}", unsafe { f(BYTES) });
    }
}
