/* AVX-512F: the functions of core::arch over whole vectors, where the CPU has
   them; the same sum without them elsewhere. */
/* rust-run-needs: newer std */
/* rust-run-target: x86_64 */
use std::arch::x86_64::*;

#[target_feature(enable = "avx512f")]
unsafe fn wide(a: *const f64, b: *const f32) -> (f64, f32) {
    let v = _mm512_loadu_pd(a);
    let mut o = [0.0; 8];
    _mm512_storeu_pd(o.as_mut_ptr(), _mm512_fmadd_pd(v, v, _mm512_set1_pd(1.0)));
    let w = _mm512_loadu_ps(b);
    let mut p = [0.0; 16];
    _mm512_storeu_ps(p.as_mut_ptr(), _mm512_mul_ps(w, _mm512_set1_ps(2.0)));
    (o.iter().sum(), p.iter().sum())
}

fn main() {
    let a: [f64; 8] = [1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0];
    let b: [f32; 16] = std::array::from_fn(|i| i as f32);
    let found = if is_x86_feature_detected!("avx512f") {
        unsafe { wide(a.as_ptr(), b.as_ptr()) }
    } else {
        (a.iter().map(|x| x * x + 1.0).sum(), b.iter().map(|x| x * 2.0).sum())
    };
    println!("{:?}", found);
}
