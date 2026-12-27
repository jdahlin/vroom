/* Where `impl A` is allowed, and what it may be in */
/* rust-fail-flags: --edition=2021 */
trait A<T> {}
trait B { type C; }
struct S<T>(T);
fn a(x: fn(impl A<u8>)) {}
fn b(x: &dyn Fn(impl A<u8>)) {}
fn c() -> fn() -> impl A<u8> { loop {} }
fn d(x: impl A<impl A<u8>>) {}
fn e(x: impl B<C = impl A<u8>>, y: S<impl A<u8>>) {}
fn f<F: Fn() -> impl A<u8>>(f: F) {}
fn g(x: <S<impl B> as B>::C) {}
struct D(impl A<u8>);
struct E<T = impl A<u8>>(T);
const G: impl Copy = 1;
impl A<impl Copy> for D {}
unsafe extern "C" { fn h(x: impl Copy); }
fn i() -> impl Fn() -> S<impl Copy> { || S(1) }
fn main() {}
