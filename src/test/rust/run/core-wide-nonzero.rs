/* rust-run-needs: core */
// a wide number that is not 0, or none, needs no tag
use std::num::*;
fn half(n: u128) -> Option<NonZeroU128> { NonZeroU128::new(n / 2) }
const NONE: Option<NonZeroU128> = None;
const SOME: Option<NonZeroI128> = NonZeroI128::new(-5);
static TABLE: [Option<NonZeroU128>; 3] = [None, NonZeroU128::new(1 << 100), NonZeroU128::new(9)];
fn main() {
    println!("{} {}", std::mem::size_of::<Option<NonZeroU128>>(), std::mem::size_of::<Option<(u8, NonZeroI128)>>());
    println!("{:?} {:?} {:?}", half(1), half(1 << 120), half(7));
    println!("{:?} {:?}", NONE, SOME);
    for t in TABLE.iter() { match t { None => println!("none"), Some(n) => println!("{}", n.get()) } }
}
