/* rust-run-needs: core newer */
// impls of one trait for one type, also where another crate may add the impl
// that would make them overlap
#![feature(negative_impls, auto_traits)]
use std::fmt::Display;

trait Shown {}
impl<T: Display> Shown for T {}
/* another version of core may have `Display` for it */
impl<T> Shown for Vec<T> {}

trait Own {}
struct Local;
impl<T: Own> Shown for &T {}

trait First {}
impl<T: Own> First for T {}
impl First for Local {}
impl<'a> First for &'a u8 {}
impl<'a> First for &'a u8 {}

trait Pair<A> {}
impl<T> Pair<T> for u8 {}
impl<T> Pair<u8> for T {}

auto trait Marked {}
impl Marked for Local {}
impl !Marked for Local {}
impl !Marked for u16 {}
impl Marked for u16 {}
impl Marked for dyn Own {}
impl<T: ?Sized> Marked for *const T {}

trait Below: Own {}
impl Own for dyn Below {}

fn main() {}
