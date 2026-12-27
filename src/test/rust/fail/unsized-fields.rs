/* a struct's last field is made unsized, if no other field is of its type */
#![allow(unused)]

struct Pointer<'a, T: ?Sized>(&'a T);
struct Tail<T: ?Sized>(u8, T);
struct Twice<'a, T: ?Sized>(Pointer<'a, T>, T);
struct Apart<'a, U: ?Sized, T: ?Sized>(Pointer<'a, U>, Tail<T>);

fn main() {
    let a: &Tail<[u8]> = &Tail(0, [1u8; 2]);
    let b: &Apart<u8, [u8]> = &Apart(Pointer(&1), Tail(1, [1u8]));
    let c = Twice(Pointer(&[2u8]), [3u8]);
    let d: &Twice<[u8]> = &c;
}
