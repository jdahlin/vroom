/* reference.items.traits.dyn-compatible: what a bound of the trait or of its
   functions says of Self, and receivers that no `dyn` is dispatched by */
use std::rc::Rc;

trait Takes<A> {}
trait OfSelf
where
    u8: Takes<Self>,
    Self: Sized,
{
}
trait InWhere
where
    u8: Takes<Self>,
{
}
trait Method {
    fn f(&self)
    where
        Self: Takes<Self>;
}
trait Lends {
    type Lent<'a>;
}
trait Behind {
    fn f(self: &Rc<Self>);
}
trait Fine {
    fn f(&self);
    fn g(&self)
    where
        Self: Takes<Self> + Sized;
}
trait ByParameter<T: std::ops::Deref<Target = Self>> {
    fn f(self: &T) -> Box<dyn ByParameter<T>>; /* (no error for the `dyn`) */
}
fn a(_: &dyn OfSelf) {}
fn b(_: &dyn InWhere) {}
fn c(_: &dyn Method) {}
fn d(_: &dyn Lends) {}
fn e(_: &dyn Behind) {}
fn f(_: &dyn Fine) {}
fn main() {}
