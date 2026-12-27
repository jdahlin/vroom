/* A<Item = B> is for bounds, and what has no generics is given none */
/* rust-fail-flags: --edition=2021 */
trait A { type C; fn f(&self) {} }
struct S<T>(T);
mod m { pub struct T; }
fn a(x: S<u8, C = u8>) {}
fn b<X: A>(x: <X as A<C = u8>>::C) {}
fn c<X>(x: X<u8>) {}
fn d(x: u32<u8>, y: u32<'static>, z: u32<C = u8>) {}
fn e(x: m::<u8>::T) {}
fn f(x: &dyn A<C = u8>) {}
fn g<X: A<C = S<u8>>>(x: X) {}
impl A<C = u8> for S<u8> { type C = u8; }
fn h(x: S<C: Copy>) {}
impl<T> S<T> { fn i() -> Self<T> { loop {} } }
fn main() {
    let v = 1;
    v::<u8>;
    1.clone::<T = u8>();
}
