/* rust-run-edition: 2021 */
#![allow(dead_code, unused)]
/* functions that nothing calls, with values whose fields are of an associated
   type of a parameter; and types whose arguments are their defaults */
trait Pair { type Second; }
impl<A, B> Pair for (A, B) { type Second = B; }
struct Items<I: Iterator> { value: Option<I::Item> }
struct Seconds<I> where I: Iterator, I::Item: Pair { iter: I, value: Option<<I::Item as Pair>::Second> }
fn end<I: Iterator>(x: Items<I>) -> u8 { loop {} }
fn seconds<I>(x: Seconds<I>) -> u8 where I: Iterator, I::Item: Pair { loop {} }
struct Map<I, F>(I, F);
impl<I: Iterator, B, F: FnMut(I::Item) -> B> Iterator for Map<I, F> {
    type Item = B;
    fn next(&mut self) -> Option<B> { match self.0.next() { Some(x) => Some((self.1)(x)), None => None } }
}
fn map<I: Iterator, B, F: FnMut(I::Item) -> B>(i: I, f: F) -> Map<I, F> { Map(i, f) }
fn closure<K>(i: &[(K, u8)]) { let m = Seconds { iter: map(i.iter(), |x| (&x.0, x.1)), value: None }; }
struct Tagged<'a, T> { at: &'a u32, of: core::marker::PhantomData<T> }
struct Error<T = ()> { code: u32, inner: T }
impl<'a, T> Tagged<'a, T> { fn cast<U>(self) -> Tagged<'a, U> { Tagged { at: self.at, of: core::marker::PhantomData } } }
impl<T> Error<T> {
    fn erase(&self) -> Tagged<Error> { Tagged { at: &self.code, of: core::marker::PhantomData::<T> }.cast::<Error>() }
}
/* the lengths of these say nothing of T */
const B: usize = 2;
struct Node<T> { items: [Option<T>; 2 * B + 1] }
fn shorter<'a, 'b: 'a>(x: Node<&'b u8>) -> Node<&'a u8> { x }
/* what an associated type is decides whether two impls are for one type */
trait Of<P> { fn of(&self) -> u8; }
trait Out { type Output: 'static; }
impl Of<i32> for i32 { fn of(&self) -> u8 { 1 } }
impl<A: Out> Of<A::Output> for A { fn of(&self) -> u8 { 2 } }
impl Out for i32 { type Output = u32; }
#[cfg(any())] #[link(name = "m", cfg(any()))] extern "C" {}
fn main() {
    println!("{} {}", *Error { code: 4, inner: "a" }.erase().at, core::mem::size_of::<Error>());
    println!("{}", shorter(Node { items: [Some(&1), None, None, None, None] }).items.len());
    println!("{} {}", <i32 as Of<i32>>::of(&1), <i32 as Of<u32>>::of(&1));
}
