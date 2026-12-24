// a constant whose arithmetic overflows, at every level
const X: i32 = i32::MAX + 1;
const Y: (i32, u8) = (1 / 0, 1);
static Z: u8 = 200 + 100;
fn main() {
    println!("{} {} {}", X, Y.0, Z);
}

// only the part that is reached
const REACHED: u32 = if 1 > 0 { 1 - 2 } else { 7 };
const NOT_REACHED: u32 = if 1 > 0 { 7 } else { 1 / 0 };
const SHORT: bool = false && 1 / 0 > 1;
#[no_mangle]
pub fn reached() -> u32 { if SHORT { REACHED } else { NOT_REACHED } }
