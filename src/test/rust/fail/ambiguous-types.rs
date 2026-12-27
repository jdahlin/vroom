/* reference.items.associated.type: only <A as Trait>::B says whose B it is;
   what is written for a trait is one; an associated type is given its own
   parameters */
trait Named {
    type Name;
    fn name(&self) -> Self::Name;
}
struct S;
impl Named for S {
    type Name = u8;
    fn name(&self) -> Self::Name {
        1
    }
}
impl S {
    fn own(&self) -> Self::Name {
        1
    }
}
fn of_struct() -> S::Name {
    1
}
fn of_trait(_: Named::Name) {}
fn of_primitive(_: u8::Name) {}
fn written(_: <S as Named>::Name) {}
fn no_such(_: <S as Named>::Other) {}
fn a_function(_: <S as Named>::name) {}
fn of_parameter<T: Named>(_: T::Name) {}

type Alias = u8;
mod inner {}
fn a_struct<T: S>(_: T) {}
fn an_alias<T: Alias>(_: T) {}
fn a_module<T: inner>(_: T) {}
fn a_primitive<T: u8>(_: T) {}
fn a_parameter<T, U: T>(_: T, _: U) {}
fn nothing<T: Missing>(_: T) {}
impl S for u8 {}

trait Lends {
    type Lent<'a>
    where
        Self: 'a;
    fn lend(&self) -> Self::Lent<'_>;
    fn left_out(&self) -> Self::Lent;
}
fn right<L>(_: L)
where
    L: for<'a> Lends<Lent<'a> = u8>,
{
}

/* right: a trait's own Self, in its bounds */
trait Elaborate: Into<Self::Made> {
    type Made;
}
trait Above: Named + PartialEq<Self::Name> {}

fn main() {
    let _ = S::Name::MAX;
}
