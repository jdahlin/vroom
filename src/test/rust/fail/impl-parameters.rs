/* What an impl's parameters are has to be found by its type, its trait or
   what a bound says */
trait A { type B; fn f() -> Self::B; }
trait G<T> { type Out; }
struct S<T>(T);
struct L<'a>(&'a u8);
impl<T, U> S<T> { fn a() {} }
impl<T, U> G<T> for S<T> { type Out = U; }
impl<T, U> G<(T, U)> for S<T> { type Out = U; }
impl<I, U> G<u8> for S<I> where I: Iterator<Item = U> { type Out = U; }
impl<I: Iterator<Item = U>, U: Iterator<Item = V>, V> G<u16> for S<I> { type Out = V; }
impl<I, U, V> G<u32> for S<I> where U: Iterator<Item = V> { type Out = V; }
impl<'a> A for u8 { type B = &'a u8; fn f() -> &'a u8 { &1 } }
impl<'a> A for u16 { type B = u8; fn f() -> u8 { 1 } }
impl<'a> A for L<'a> { type B = &'a u8; fn f() -> &'a u8 { &1 } }
impl<'a, T: Iterator<Item = &'a u8>> A for S<T> { type B = &'a u8; fn f() -> &'a u8 { &1 } }
impl<'a> S<u8> { fn b(_: &'a u8) {} }
fn main() {}
