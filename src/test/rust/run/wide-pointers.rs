/* two pointers of an address and a length or a table are compared by both */
use std::fmt::Display;
struct Tail<T: ?Sized> { n: u8, rest: T }
fn all<T: ?Sized>(a: *const T, b: *const T) -> [bool; 6] { [a == b, a != b, a < b, a <= b, a > b, a >= b] }
fn main() {
    let two = [Tail { n: 1, rest: [1u8, 2, 3] }, Tail { n: 2, rest: [4, 5, 6] }];
    let (a, b): (&Tail<[u8]>, &Tail<[u8]>) = (&two[0], &two[1]);
    println!("{} {} {}", b.n, b.rest[0], b.rest.len());
    println!("{:?} {:?}", all(a, a), all(a, b));
    let x: &[u8] = &a.rest;
    println!("{:?} {:?} {:?}", all(x, &x[..1]), all(&x[..1], &x[1..]), all(&x[1..], x));
    let shown: [&dyn Display; 2] = [&5, &5u8];
    println!("{:?}", all(shown[0], shown[0]));
    let mut text = [97u8, 98];
    let p: *mut [u8] = &mut text[..];
    println!("{} {}", p == p, (p, 1) == (p, 2));
    let kept = [p as *const [u8]; 2];
    println!("{} {}", kept[0] == kept[1], &kept[0] == &kept[1]);
}
