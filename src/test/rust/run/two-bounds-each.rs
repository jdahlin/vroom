/* Two bounds that each ask for two more, 25 deep: each is asked once. */

struct W<T>(T);
trait K {}
trait L {}
impl K for i32 {}
impl K for u8 {}
impl L for i32 {}
impl L for u8 {}
impl<T: K + L> K for W<T> {}
impl<T: K + L> L for W<T> {}
fn k<T: K>(_: T) {}
fn main() {
    k(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(1))))))))))))))))))))))))));
}
