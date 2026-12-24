// a constant whose arithmetic overflows, at every level
const X: i32 = i32::MAX + 1;
const Y: (i32, u8) = (1 / 0, 1);
static Z: u8 = 200 + 100;
fn main() {
    println!("{} {} {}", X, Y.0, Z);
}
