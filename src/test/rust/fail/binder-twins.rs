// two impls overlap if their types are the same for some lifetimes, not if only
// a `for<'a>` differs; which of such two a type has is not looked at yet
trait A {}
impl A for for<'a> fn(&'a u8) {}
impl<'a> A for fn(&'a u8) {}
trait B {}
impl<'a> B for fn(&'a u8) {}
impl B for fn(&'static u8) {}
trait C {}
impl C for for<'a, 'b> fn(&'a u8, &'b u8) -> &'a u8 {}
impl C for for<'c, 'd> fn(&'c u8, &'d u8) -> &'c u8 {}
trait D<T> {}
impl D<for<'a> fn(&'a u8)> for u8 {}
impl<T> D<fn(T)> for u8 {}
trait E {}
impl<T> E for T {}
impl E for for<'a> fn(&'a u8) {}
fn is<T: A>(_: T) {}
fn main() {
    let f: fn(&u8) = |_| ();
    is(f);
}
