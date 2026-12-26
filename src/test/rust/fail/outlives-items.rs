/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* the types in structs and impls are well-formed: what a reference leads to
   lives as long as it, and an associated type as its trait says */
#![allow(dead_code)]

struct Forever<T>(&'static T);
struct Needs<T: 'static>(T);
struct Has<U>(Needs<U>);
struct Inferred<'a, T>(&'a T);
struct Said<T: 'static>(&'static T, Needs<T>);
struct Calls<T>(fn(&'static T) -> u8);
struct Twice<'a, 'b>(&'a &'b u8);

trait Gives<'a> {
    type Out;
}
struct S<T>(T);
impl<'a, T> Gives<'a> for S<T> {
    type Out = &'a T;
}
impl<'a, 'b> Gives<'a> for &'b u8 {
    type Out = &'a &'b u8;
}
impl<'a, 'b: 'a> Gives<'a> for &'b u16 {
    type Out = &'a &'b u16;
}

trait Lasts {
    type Out: 'static;
}
impl<'a> Lasts for &'a u8 {
    type Out = &'a u8;
}
impl<T> Lasts for S<T> {
    type Out = T;
}
impl Lasts for u8 {
    type Out = &'static u8;
}

trait Lends {
    type Item<'a>
    where
        Self: 'a;
}
impl<T> Lends for S<T> {
    type Item<'a>
        = &'a T
    where
        Self: 'a;
}

trait Wants<'a>: 'a {}
struct Object<'a, 'b>(Box<dyn Wants<'a> + 'b>);

fn main() {}
