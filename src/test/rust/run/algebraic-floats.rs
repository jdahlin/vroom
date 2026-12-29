/* rust-run-needs: newer std */
/* the operations whose order may be another */
#![feature(core_intrinsics, float_algebraic)]
#![allow(internal_features)]
use std::hint::black_box as b;
fn main() { let (x, y) = (b(5.5f32), b(2.0f32)); println!("{} {} {} {} {}", x.algebraic_add(y), x.algebraic_sub(y), x.algebraic_mul(y), x.algebraic_div(y), x.algebraic_rem(y));
 let (x, y) = (b(-5.5f64), b(2.0)); println!("{} {}", x.algebraic_add(y), x.algebraic_rem(y)); unsafe { println!("{} {}", std::intrinsics::fmul_fast(x, y), std::intrinsics::frem_fast(x, y)); }
 let v: Vec<f64> = (0..100).map(|i| i as f64 / 8.0).collect(); println!("{}", v.iter().fold(0.0f64, |a, x| a.algebraic_add(*x))); }
