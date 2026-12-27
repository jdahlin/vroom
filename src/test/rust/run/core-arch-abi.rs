/* rust-run-target: x86_64 */
/* rust-run-with: crates/vectors.c */
/* extern "C" has a __m128i, and a struct of one, in a vector register
   (rustc needs #![feature(simd_ffi)] for the declarations) */
use std::arch::x86_64::*;

#[derive(Clone, Copy)]
#[repr(C)]
pub struct Holder { inside: __m128i }
#[derive(Clone, Copy)]
#[repr(C)]
pub struct Beside { first: __m128i, second: __m128i }

unsafe extern "C" {
    fn c_add(a: __m128i, n: i32, b: __m128i) -> __m128i;
    fn c_holder(a: Holder, b: Beside) -> Holder;
    fn c_calls() -> i64;
}
#[unsafe(no_mangle)]
pub extern "C" fn rust_add(a: __m128i, n: i32, b: __m128i) -> __m128i {
    unsafe { _mm_add_epi64(_mm_add_epi64(a, b), _mm_set1_epi64x(n as i64)) }
}
#[unsafe(no_mangle)]
pub extern "C" fn rust_holder(a: Holder, b: Beside) -> Holder {
    unsafe { Holder { inside: _mm_sub_epi64(_mm_add_epi64(a.inside, b.first), b.second) } }
}
fn check(v: __m128i, low: i64, high: i64) {
    let v: [i64; 2] = unsafe { std::mem::transmute(v) };
    assert!(v[0] == low && v[1] == high);
}
fn main() {
    unsafe {
        let (a, b) = (_mm_set_epi64x(3, 4), _mm_set_epi64x(50, 60));
        check(c_add(a, 7, b), 71, 60);
        let by: unsafe extern "C" fn(__m128i, i32, __m128i) -> __m128i = c_add;
        check(by(b, -1, a), 63, 52);
        check(c_holder(Holder { inside: a }, Beside { first: b, second: a }).inside, 60, 50);
        assert!(c_calls() == 180160);
        println!("done");
    }
}
