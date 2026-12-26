/* a constant is of the type that is asked for */
#![allow(unused)]

const K: u8 = 3;
enum Whole {
    A = 1i64,
    B = 2u8,
    C = K,
}
#[repr(u8)]
enum Small {
    A = K,
    B = 4i32,
}
struct Bytes([u8; 3u8]);
const LONG: usize = 4u8;
fn main() {
    let _ = [0u8; 3i32];
}
