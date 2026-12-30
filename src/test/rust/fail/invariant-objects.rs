// What is behind a *mut or a &mut is shortened no more than that allows.
trait R {
    fn r(&mut self) {}
}
struct Cell<T: ?Sized>(*mut T);
struct A<T: ?Sized>(Cell<T>);
struct F<'a> {
    a: &'a A<dyn R + 'a>,
}
fn f<'a, 'b>(x: &'a A<dyn R + 'b>) -> F<'a> {
    F { a: x }
}
fn g<'a, 'b>(x: &'a A<dyn R + 'b>) -> &'a A<dyn R + 'a> {
    x
}
fn h<'a, 'b>(x: &'a Cell<&'b u8>) -> &'a Cell<&'a u8> {
    x
}
// (an object's own lifetime is shortened by a coercion)
fn j<'a>(x: &'a mut (dyn R + 'static)) -> &'a mut (dyn R + 'a) {
    x
}
fn main() {}
