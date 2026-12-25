/* what a pattern's variable cannot be called */
const A: u8 = 3;
static Z: u8 = 1;
struct Unit;
struct Tuple(u8);
enum E {
    V,
    W(u8),
}
use E::*;
fn parameter<const N: u8>(x: u8) -> u8 {
    match x {
        N => 1,
        _ => 0,
    }
}
fn main() {
    match 1u8 { A @ 1 => {} _ => {} }
    match 1u8 { Z => {} _ => {} }
    match 1u8 { Z @ 1 => {} _ => {} }
    match Unit { Unit @ _ => {} }
    match 1u8 { V @ 1 => {} W @ 2 => {} _ => {} }
    let Tuple = 1;
    let mut A = 1;
    /* (a function's name is free) */
    let parameter = 2;
}
