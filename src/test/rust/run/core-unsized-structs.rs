/* rust-run-needs: core */
// structs whose last field has no size
use std::mem::{align_of_val, size_of_val};
struct Tail<T: ?Sized> {
    first: u8,
    rest: T,
}
struct Nested<T: ?Sized> {
    count: u16,
    tail: Tail<T>,
}
struct Text {
    len: u8,
    text: [u8],
}
trait Named {
    fn name(&self) -> u64;
}
struct Small(u8);
struct Large(u64, u8);
impl Named for Small {
    fn name(&self) -> u64 {
        self.0 as u64
    }
}
impl Named for Large {
    fn name(&self) -> u64 {
        self.0 + self.1 as u64
    }
}
impl Drop for Large {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}
fn sizes<T: ?Sized>(x: &T) {
    println!("{} {}", size_of_val(x), align_of_val(x));
}
fn main() {
    let a = Tail { first: 1, rest: [1u32, 2, 3] };
    let s: &Tail<[u32]> = &a;
    println!("{} {} {}", s.first, s.rest.len(), s.rest[2]);
    sizes(s);
    sizes(&s.rest);
    let mut n = Nested { count: 7, tail: Tail { first: 2, rest: Large(40, 2) } };
    {
        let d: &mut Nested<dyn Named> = &mut n;
        d.tail.first += 1;
        println!("{} {} {}", d.count, d.tail.first, d.tail.rest.name());
        sizes(d);
        sizes(&d.tail);
        sizes(&d.tail.rest);
    }
    let m = Nested { count: 8, tail: Tail { first: 4, rest: Small(9) } };
    let all: [&Nested<dyn Named>; 2] = [&n, &m];
    for d in all {
        println!("{} {} {}", d.count, d.tail.first, d.tail.rest.name());
        sizes(d);
    }
    println!("{}", std::mem::size_of::<&Nested<dyn Named>>());
    println!("{}", std::mem::size_of::<Option<&Text>>());
}
