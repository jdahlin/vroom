/* rust-run-needs: core */
// what only core's own cmp.rs, marker.rs and ops have

use std::cmp::{Ordering, Reverse, max, min};
use std::marker::PhantomData;
use std::ops::{BitAndAssign, Mul, ShrAssign};
#[derive(Clone, Copy)]
struct Id<T> {
    n: u32,
    of: PhantomData<T>,
}
fn area<T: Mul<Output = T> + Copy>(a: &T, b: &T) -> T
where
    for<'a> &'a T: Mul<&'a T, Output = T>,
{
    a * b
}
struct String2;
fn main() {
    let i = Id::<String2> {
        n: 4,
        of: PhantomData,
    };
    println!("{}", i.n);
    println!("{:?}", 3.cmp(&4));
    println!("{} {} {}", max(3, 9), min("a", "b"), 7.clamp(1, 5));
    println!("{}", Reverse(3) < Reverse(2));
    let mut x = 0xffu8;
    x &= 0x3c;
    x.bitand_assign(&0x1f);
    x >>= 2;
    println!("{}", x);
    println!("{} {}", area(&3, &4), &5 * &6 - &1);
    println!(
        "{:?} {:?}",
        1.0f64.partial_cmp(&f64::NAN),
        (true, 'c').eq(&(true, 'c'))
    );
    println!("{}", u8::default());
}
