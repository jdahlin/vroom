/* An item of an impl asks for no more than the trait's */
/* rust-fail-flags: --edition=2021 */
use std::fmt::Debug;
trait A<'t, X> {
    type T<'a, P> where Self: 'a;
    type U<P>;
    type V<'a>;
    type W;
    fn one<P>(&self, p: P);
    fn two<P>(&self, p: P);
    fn three<P: Clone>(&self, p: P);
    fn four<P: Copy>(&self, p: P);
    fn five<'a, 'b>(&self, x: &'a u8, y: &'b u8);
    fn seven<'a: 'b, 'b>(&self, x: &'a u8, y: &'b u8);
    fn eight<'a>(&self, p: X) where X: 'a;
    fn nine(&self) where Self: Sized;
    fn ten<'a>(&self) -> &'a u8;
}
struct S<Y>(Y);
impl<'t, Y> A<'t, Y> for S<Y> {
    type T<'a, P> = u8 where Self: 'a, P: 'a;
    type U<P: Copy> = u8;
    type V = u8;
    type W<Q> = u8;
    fn one<P: Debug>(&self, p: P) {}
    fn two<P>(&self, p: P) where P: 't {}
    fn three<P>(&self, p: P) where P: Clone, Y: Clone {}
    fn four<P: Clone>(&self, p: P) {}
    fn five<'a: 'b, 'b>(&self, x: &'a u8, y: &'b u8) {}
    fn seven<'c: 'd, 'd>(&self, x: &'c u8, y: &'d u8) {}
    fn eight<'a>(&self, p: Y) where Y: 'a {}
    fn nine(&self) where S<Y>: Copy {}
    fn ten<'a>(&self) -> &'a u8 { &1 }
}
fn main() {}
