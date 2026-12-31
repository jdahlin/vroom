/* A trait whose supertraits' impls each ask for the trait again: what they say
   of lifetimes is not looked at once for every way there is. */
/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
use std::ops::{AddAssign, MulAssign, SubAssign};
trait Dimension:
    Copy
    + for<'x> AddAssign<&'x Self>
    + for<'x> SubAssign<&'x Self>
    + for<'x> MulAssign<&'x Self>
    + for<'x> Meets<&'x Self>
    + for<'x> Takes<&'x Self>
    + for<'x> Gives<&'x Self>
    + Most<Self>
    + Most<<Self as Dimension>::Smaller>
    + Most<<Self as Dimension>::Larger>
    + Most<Dim<[usize; 1]>>
    + Most<Dim<[usize; 2]>>
    + Most<Dim<[usize; 3]>>
    + Most<Dim<[usize; 4]>>
    + Most<<<Self as Dimension>::Larger as Dimension>::Larger>
    + Most<<<Self as Dimension>::Smaller as Dimension>::Smaller>
{
    type Smaller: Dimension;
    type Larger: Dimension;
    fn size(&self) -> usize;
}
trait Most<T> {}
impl<D: Dimension, E: Dimension> Most<E> for D {}
trait Meets<T> {}
trait Takes<T> {}
trait Gives<T> {}
#[derive(Clone, Copy)]
struct Dim<I>(I);
impl<'a, I> AddAssign<&'a Dim<I>> for Dim<I> where Dim<I>: Dimension {
    fn add_assign(&mut self, _: &Self) {}
}
impl<'a, I> SubAssign<&'a Dim<I>> for Dim<I> where Dim<I>: Dimension {
    fn sub_assign(&mut self, _: &Self) {}
}
impl<'a, I> MulAssign<&'a Dim<I>> for Dim<I> where Dim<I>: Dimension {
    fn mul_assign(&mut self, _: &Self) {}
}
impl<'a, I> Meets<&'a Dim<I>> for Dim<I> where Dim<I>: Dimension {}
impl<'a, I> Takes<&'a Dim<I>> for Dim<I> where Dim<I>: Dimension {}
impl<'a, I> Gives<&'a Dim<I>> for Dim<I> where Dim<I>: Dimension {}
macro_rules! dimensions {
    ($($l:literal $n:literal $m:literal)*) => {
        $(impl Dimension for Dim<[usize; $n]> {
            type Smaller = Dim<[usize; $l]>;
            type Larger = Dim<[usize; $m]>;
            fn size(&self) -> usize {
                self.0.iter().product()
            }
        })*
    };
}
dimensions! { 1 1 2  1 2 3  2 3 4  3 4 4 }
struct View<'a, D: Dimension>(&'a [u8], D);
impl<'a, D: Dimension> View<'a, D> {
    fn size(&self) -> usize {
        self.0.len() + self.1.size()
    }
}
fn together<D: Dimension, E: Dimension>(a: View<'_, D>, b: View<'_, E>) -> usize {
    a.size() + b.size()
}
fn main() {
    let data = [1, 2, 3];
    let mut dimension = Dim([2, 3]);
    dimension += &Dim([1, 1]);
    println!("{}", together(View(&data, dimension), View(&data, Dim([4, 1, 2]))));
}
