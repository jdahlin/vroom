/* What the type of a `self` may be */
/* rust-fail-flags: --edition=2021 */
use std::ops::Deref;
trait A {}
struct P<T>(T);
impl<T> Deref for P<T> { type Target = T; fn deref(&self) -> &T { &self.0 } }
struct S;
struct G<T>(T);
impl S {
    fn a(self: &Self) {}
    fn b(self: Box<Self>) {}
    fn c(self: &&S) {}
    fn d(self: u8) {}
    fn e(self: &G<S>) {}
    fn f(self: &dyn A) {}
    fn g(self: *const Self) {}
    fn h<R: Deref<Target = Self>>(self: R) {}
    fn i(self: ()) {}
}
impl<T> G<T> {
    fn a(self: &G<T>) {}
    fn b(self: G<u8>) {}
}
fn main() {}
