/* An impl of no trait is for a type of this crate */
#![feature(auto_traits)]
struct Own<T>(T);
trait A {
    type Item;
}
impl A for u8 {
    type Item = Own<u8>;
}
auto trait Auto {}

impl<T> Own<T> {}
impl dyn A<Item = u8> {}
impl<T> Option<T> {}
impl dyn std::fmt::Debug {}
impl u8 {}
impl &Own<u8> {}
impl (Own<u8>, u8) {}
impl<T> T {}
impl <u8 as A>::Item {}
impl dyn Auto {}
impl dyn Send {}

/* an alias is read, used or not */
type Unknown = Missing;
type Many = Own<u8, u8>;
type Any<T> = Own<T>;

fn main() {}
