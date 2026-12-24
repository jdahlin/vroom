use std::mem::size_of;
const fn f(n: u32) -> u32 { n * 2 }
const Q: &[u32] = &[f(21), f(4)];
const R: &u32 = &f(21);
const O: Option<&u32> = Some(&f(4));
const FL: &f64 = &(1.5 * 2.0);
const W: &i128 = &(1i128 << 100);
const Z: &usize = &size_of::<u32>();
const NEST: &[&[u32]] = &[&[f(1)], &[f(2), f(3)], &[]];
const TWO: (&str, &[(u8, &str)]) = ("a", &[(1, "x"), (f(1) as u8, "y")]);
fn g() -> &'static [u32] { Q }
fn h() -> (&'static u32, Option<&'static u32>, &'static f64) { (R, O, FL) }
struct S<T>(T);
impl<T> S<T> {
    const T: [u32; 3] = [size_of::<T>() as u32, f(3), 9];
    const P: &'static u32 = &f(size_of::<T>() as u32);
    const N: usize = size_of::<T>() + 1;
    fn table() -> &'static [u32; 3] { &Self::T }
    fn n() -> &'static usize { &Self::N }
}
struct Plain;
impl Plain { const L: &'static [u32] = &[f(5)]; }
#[derive(Debug, Clone, Copy)]
enum V { N(u64), S(&'static str), F(f64) }
const fn big() -> u64 { 1 << 60 }
const VS: [V; 5] = [V::N(big()), V::S("s"), V::F(f64::INFINITY), V::N(0x7ff0000000000000 + f(0) as u64), V::N(3 << 60)];
struct F { r: &'static F, n: i32 }
static A: F = F { r: &B, n: 1 };
static B: F = F { r: &A, n: 2 };
static ARR: [u32; 3] = [1, 2, 3];
static SAME: &[u32; 3] = &ARR;
static ONE: &u32 = &ARR[1];
static TAIL: &[u32] = &ARR;
fn smash() { let mut x = [7u8; 256]; for i in 0..256 { x[i] = i as u8; } assert!(x[3] == 3); }
fn pi() -> &'static f64 { &(3.0 * 0.5) }
fn main() {
    let (q, p, t, n) = (g(), h(), S::<u16>::table(), S::<u64>::n());
    let e = pi();
    smash();
    println!("{:?} {:?} {:?} {}", q, p, t, n);
    println!("{} {} {:?} {:?} {}", W, Z, NEST, TWO, e);
    println!("{} {} {:?}", S::<u8>::P, S::<[u8; 9]>::P, Plain::L);
    println!("{:?}", VS);
    println!("{} {} {}", A.r.n, A.r.r.n, B.r.r.r.n);
    println!("{} {} {}", SAME as *const _ == &ARR as *const _, ONE as *const u32 == &ARR[1] as *const u32, TAIL.len());
    let mut c = S::<u32>::T; c[0] = 100; println!("{:?} {:?}", c, S::<u32>::T);
    let mut i = 0; let mut sum = 0; while i < 5 { sum += Q[i % 2] + S::<u8>::T[i % 3]; i += 1; } println!("{}", sum);
}
