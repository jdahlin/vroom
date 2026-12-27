/* ... nor of the branches of one that ends a block in the cast */
#![allow(overflowing_literals)]
fn c() -> bool {
    true
}
fn main() {
    let a = { if c() { -1 } else { 2 } } as u32;
    let b = unsafe { match 1 { 1 => 300, _ => 2 } } as u8;
    let d = { let _x = 1; { match c() { true => -2, _ => 0 } } } as u8;
    let e = { loop { break -1 } } as u16;
    let f = -{ if c() { 1 } else { 2 } } as u8;
    let g = { 200 } as u8;
    println!("{a} {b} {d} {e} {f} {g}");
}
