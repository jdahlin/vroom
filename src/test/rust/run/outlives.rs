/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* what a signature, a trait or a type says of its lifetimes, without which each
   of these would be refused */
#![allow(dead_code, mismatched_lifetime_syntaxes, elided_lifetimes_in_paths)]
use std::fmt::Debug;

trait Shown {
    fn shown(&self) -> String;
}
impl Shown for u8 {
    fn shown(&self) -> String {
        format!("shown {self}")
    }
}

/* T: 'a: the object in a Lent<'a, dyn Shown> is there as long as 'a */
struct Lent<'a, T: ?Sized + 'a>(&'a T);
struct Holder<'a> {
    left_out: Lent<'a, dyn Shown>,
    written: Lent<'a, dyn Shown + 'a>,
}
fn set<'a>(mut to: Holder<'a>, from: Lent<'a, dyn Shown>) -> Holder<'a> {
    to.written = from;
    to
}

/* a trait's own bound of its associated type */
trait Stays {
    type Value: 'static + Debug;
    fn value(&self) -> Self::Value;
}
impl Stays for u8 {
    type Value = u16;
    fn value(&self) -> u16 {
        u16::from(*self) + 1
    }
}
fn boxed<S: Stays>(from: &S) -> Box<dyn Debug> {
    Box::new(from.value())
}

/* a lifetime that is left out in `impl A` is captured */
trait Region<'a> {
    fn number(&self) -> u32;
}
impl<'a> Region<'a> for &'a u32 {
    fn number(&self) -> u32 {
        **self
    }
}
struct Of<'a>(&'a u32);
fn left_out(x: &u32) -> impl Region {
    x
}
fn left_out_of(x: Of) -> impl Into<Of> {
    x
}

/* Self in a field's type */
trait Named {
    type Is;
}
struct Itself<T>
where
    Self: Named,
{
    of: <Self as Named>::Is,
}
impl<T> Named for Itself<T> {
    type Is = T;
}

fn main() {
    let (a, b) = (1u8, 2u8);
    let holder = Holder { left_out: Lent(&a), written: Lent(&a) };
    let holder = set(holder, Lent(&b));
    println!("{} {}", holder.left_out.0.shown(), holder.written.0.shown());
    println!("{:?}", boxed(&7u8));
    println!("{} {}", left_out(&3).number(), left_out_of(Of(&4)).into().0);
    println!("{}", Itself::<u8> { of: 5 }.of);
}
