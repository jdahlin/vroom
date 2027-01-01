/* rust-run-edition: 2021 */
/* A bound of Self for any lifetime, and an impl of a trait whose argument is
   made of the impl's parameters, with a generic function */
#![feature(generic_const_exprs)]
#![allow(incomplete_features)]

trait Lasting
where
    for<'a> Self: 'a,
{
    fn kept(self) -> u8;
}
impl Lasting for u8 {
    fn kept(self) -> u8 {
        self
    }
}

trait Row<const X: usize> {
    fn new(all: [i32; X]) -> Self;
    fn change<T: Row<X>>(self) -> T;
}
struct Five([i32; 5]);
struct Sum<const A: usize, const B: usize>([i32; A + B])
where
    [(); A + B]:;

impl Row<5> for Five {
    fn new(all: [i32; 5]) -> Self {
        Five(all)
    }
    fn change<T: Row<5>>(self) -> T {
        T::new(self.0)
    }
}
impl<const A: usize, const B: usize> Row<{ A + B }> for Sum<A, B>
where
    [(); A + B]:,
{
    fn new(all: [i32; A + B]) -> Self {
        Sum(all)
    }
    fn change<T: Row<{ A + B }>>(self) -> T {
        T::new(self.0)
    }
}

fn main() {
    println!("{}", 7u8.kept());
    let five = Five::new([1, 2, 3, 4, 5]);
    let sum: Sum<2, 3> = five.change();
    println!("{:?}", sum.0);
}
