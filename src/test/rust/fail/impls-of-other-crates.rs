/* rust-run-needs: core newer */
// who may implement a trait of another crate, and Drop for which types
#![feature(negative_impls)]
use std::marker::PhantomData;
use std::ops::Add;

struct Local;
struct Of<T>(T);

impl<T> Add<Local> for Of<T> {
    type Output = ();
    fn add(self, _: Local) {}
}
impl<T> Add<Of<T>> for u8 {
    type Output = ();
    fn add(self, _: Of<T>) {}
}
impl<T> Add<Local> for T {
    type Output = ();
    fn add(self, _: Local) {}
}
impl Add<u8> for Vec<Local> {
    type Output = ();
    fn add(self, _: u8) {}
}
impl Add<u8> for &Local {
    type Output = ();
    fn add(self, _: u8) {}
}
impl !Send for Vec<Local> {}
impl Sized for Local {}

trait Bound {}
struct One<T>(T);
impl Drop for One<u8> {
    fn drop(&mut self) {}
}
struct Two<A, B>(A, B);
impl<T> Drop for Two<T, T> {
    fn drop(&mut self) {}
}
struct More<T>(T);
impl<T: Bound> Drop for More<T> {
    fn drop(&mut self) {}
}
struct Same<T: Bound>(T);
impl<U> Drop for Same<U>
where
    U: Bound,
{
    fn drop(&mut self) {}
}
struct Ordered<'a, 'b>(PhantomData<(&'a u8, &'b u8)>);
impl<'x: 'y, 'y> Drop for Ordered<'x, 'y> {
    fn drop(&mut self) {}
}
struct Unordered<'a, 'b>(PhantomData<(&'a u8, &'b u8)>);
impl Drop for Unordered<'_, '_> {
    fn drop(&mut self) {}
}

fn main() {}
