/* rust-fail-flags: -c -o /dev/null */ /* An operation that is known to panic, where the program may come to it: nothing
   is said of one in a branch that a known condition leaves out */
const ZERO: u32 = 0;
const SIZE: usize = 0;
fn a<const N: usize, T>(x: u32, v: &[u8; N]) -> u32 {
    if ZERO != 0 { x / ZERO } else { 1 };
    if ZERO == 0 { return 5; }
    x / ZERO
}
fn b(x: u32) -> u32 { if ZERO != 0 && x / ZERO > 3 { 1 } else { x % ZERO } }
fn c(x: u32) -> u32 { match SIZE { 0 => 1, _ => x / ZERO } }
fn d(x: u32) -> u32 { assert!(ZERO != 0, "no"); x / ZERO }
fn e(x: u32) -> u32 { return 1; x / ZERO }
fn f(x: u32) -> u32 { let z = 0; let y = 3 - 3; let w = z; x / z + x / y + x / w }
fn g(mut x: u32) { x /= 0; x <<= 32; x -= 1; }
fn h<const N: usize>() -> usize { [1usize; 4][N] + 5 / N + (1 << N) }
fn i() -> u8 { let k = [1u8, 2]; let r = &k; r[2] + k[1 + 1] }
fn j(x: i32) -> i32 { let c = |y: i32| y / 0; c(x) }
fn k(x: i32) -> i32 { while ZERO != 0 { let _ = x / 0; } if x > 1 { if ZERO == 0 { return 1; } } x / (ZERO as i32) }
fn l(x: i32) -> i32 { let q = if x > 0 { 0 } else { 1 }; x / q }
fn m() -> u8 { 200u8 + 100 }
fn n() -> u8 { let a = 200u8; let b = 100; a + b }
fn o() -> i32 { let a = i32::MIN; -a }
fn q() -> i32 { let z = 0; #[allow(unconditional_panic)] { 1 / z } }
impl<T> W<T> { const K: usize = 0; fn t(&self) -> usize { 1 / Self::K } }
struct W<T>(T);
fn main() {}
