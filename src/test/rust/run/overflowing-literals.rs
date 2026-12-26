/* #[allow(overflowing_literals)]: a literal is cut to its type */
#[allow(overflowing_literals)]
const FLAG: i32 = 0x80000000;
#[allow(overflowing_literals)]
mod inner {
    pub const ALL: i8 = 0xff;
    pub fn wide() -> i32 { 0x1_0000_0002 }
}
#[allow(unused, overflowing_literals)]
fn small() -> u8 { 300 }

fn main() {
    println!("{} {} {} {}", FLAG, inner::ALL, inner::wide(), small());
    println!("{}", match -1i8 { inner::ALL => "all", _ => "other" });
}
