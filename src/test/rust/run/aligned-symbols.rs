/* #[rustc_align] of functions, methods and what a trait object's calls go
   through, and #[rustc_align_static]: the greatest of several. */
#![feature(fn_align, static_align, rustc_attrs)]

#[rustc_align(256)]
fn plain() -> i32 {
    1
}

trait Shape {
    #[rustc_align(512)]
    fn sides(&self) -> i32;
}

struct Square;
impl Square {
    #[rustc_align(16)]
    #[rustc_align(1024)]
    #[rustc_align(32)]
    fn area(&self) -> i32 {
        2
    }
}
impl Shape for Square {
    fn sides(&self) -> i32 {
        4
    }
}

#[rustc_align_static(2048)]
static SMALL: u8 = 3;
#[rustc_align_static(4096)]
static mut CHANGED: [u8; 3] = [1, 2, 3];
#[rustc_align_static(1)]
static WIDE: u64 = 5;

fn main() {
    println!("{} {}", plain as fn() -> i32 as usize % 256, plain());
    println!("{} {}", Square::area as fn(&Square) -> i32 as usize % 1024, Square.area());
    println!("{} {}", <dyn Shape>::sides as fn(_) -> i32 as usize % 512, (&Square as &dyn Shape).sides());
    println!("{} {}", &raw const SMALL as usize % 2048, SMALL);
    println!("{} {}", &raw const CHANGED as usize % 4096, unsafe { CHANGED[1] });
    println!("{} {}", &raw const WIDE as usize % 8, WIDE);
}
