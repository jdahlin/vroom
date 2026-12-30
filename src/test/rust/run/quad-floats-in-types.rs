/* rust-run-needs: newer std */
/* f128 in patterns, structs, traits, closures and futures, and the functions of C's library */
#![feature(f128, f16, core_intrinsics)]
#![allow(internal_features)]
use std::hint::black_box as b;
#[derive(Debug, Clone, Copy, PartialEq, PartialOrd, Default)] struct S { a: u8, x: f128, t: (f128, u16) }
#[derive(Debug, PartialEq)] enum E { A(f128), B { y: f128, z: u8 }, C }
const HALF: f128 = 0.5; const ONE: S = S { a: 1, x: 1.0, t: (2.5, 3) };
fn kind(x: f128) -> u32 { match x { HALF => 0, f128::MIN_POSITIVE => 1, f128::INFINITY => 2, -1.5 => 3, 2.0..3.0 => 4, 3.0..=4.0 => 5, ..=-9.0 => 6, _ => 7 } }
trait T { fn f(&self, x: f128) -> f128; }
impl T for f128 { fn f(&self, x: f128) -> f128 { *self * x } }
fn sum<I: Iterator<Item = f128>>(i: I) -> f128 { i.fold(0.0, |a, x| a + x) }
async fn later(x: f128) -> f128 { let y = x + 1.0; std::future::ready(()).await; y * x }
unsafe extern "C" { fn frexpf128(x: f128, e: &mut i32) -> f128; fn strtof128(s: *const u8, e: *mut *mut u8) -> f128; }
fn main() {
    let mut e = 0; println!("{:?} {e}", unsafe { frexpf128(b(100.0), &mut e) }); println!("{e} {:?}", unsafe { strtof128(b"1.1\0".as_ptr(), std::ptr::null_mut()) });
    for x in [0.5, f128::MIN_POSITIVE, f128::INFINITY, -1.5, 2.0, 3.0, 4.0, -10.0, 9.0] { print!("{} ", kind(b(x))); }
    println!();
    let s = b(ONE); println!("{s:?} {} {:?} {:?}", s == ONE, s.partial_cmp(&S { x: 2.0, ..ONE }), S::default());
    for e in [E::A(1.0), E::B { y: 2.0, z: 9 }, E::C] { let e = b(e); println!("{e:?} {}", match e { E::A(1.0) => 1.5f128, E::B { y, .. } => y, _ => -1.0 } as f64); }
    let d: &dyn T = &b(3.0f128); println!("{:?}", d.f(2.0));
    println!("{:?}", sum((0..10).map(|i| i as f128 / 4.0)));
    let mut a = [0.0f128; 5]; for (i, x) in a.iter_mut().enumerate() { *x += i as f128; *x *= 1.5; *x -= 0.25; *x /= 2.0; *x %= 1.0; } println!("{a:?}");
    let c = { let k = b(2.0f128); move |x: f128| x * k }; println!("{:?}", c(4.5));
    let mut f = Box::pin(later(b(3.0))); let mut cx = std::task::Context::from_waker(std::task::Waker::noop());
    println!("{:?}", f.as_mut().poll(&mut cx));
    unsafe { println!("{:?} {:?}", std::intrinsics::fadd_fast(b(1.0f128), 2.0), std::intrinsics::fdiv_algebraic(b(1.0f128), 4.0)); }
    unsafe { println!("{}", b(-7.5f128).to_int_unchecked::<i32>()); }
    println!("{:?} {:?}", b(1.0f128).maximum(2.0), b(f128::NAN).max(2.0));
    println!("{:?} {:?} {:?}", b(-1.0f128).is_sign_negative(), b(1e-4940f128).is_subnormal(), b(1.0f128).classify());
    println!("{} {} {}", 'a' as u8 as f128 as u8 as char, true as u8 as f128 == 1.0, b(300.0f128) as u8);
    println!("{:?} {:?}", b(1.0f128).next_up(), 255u8 as f128 + f128::from(true));
}
use std::future::Future;
