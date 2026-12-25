// what a value is cast to says nothing of the branches that give it
#![allow(overflowing_literals)]
fn c() -> bool { true }
fn main() {
    let a = (if c() { 300 } else { 1 }) as u8;
    let n = 5i32;
    let b = (match n { 5 => n, _ => 0 }) as usize;
    let d = { let k = 7u16; k } as u64;
    let e = (if c() { &[1u8, 2] } else { &[3u8, 4] }) as &[u8];
    let g = (loop { break n; }) as u8;
    let h = (if c() { -1 } else { 2 }) as u32;
    println!("{a} {b} {d} {e:?} {g} {h}");
}
