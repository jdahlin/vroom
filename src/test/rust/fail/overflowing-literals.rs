/* allowed only where it says so */
#[allow(overflowing_literals)]
const A: i32 = 0x80000000;
#[allow(overflowing_literals)]
fn inside() -> u8 { 300 }
fn outside() -> u8 { 300 }
fn main() {
    let b: i32 = 0x80000000;
    inside();
    outside();
}
