/* What a derived impl of a generic type needs of its fields, for any T that
   has the trait */
struct Plain<T>(T);
#[derive(Clone)]
struct A<T>(Plain<T>);
#[derive(Clone)]
struct B<'a, T> {
    changed: &'a mut T,
    shared: &'a T,
}
#[derive(PartialEq)]
enum C<T> {
    X { it: Plain<T> },
    Y(T),
}
#[derive(Clone)]
struct D<T: Iterator>(T::Item, Option<T>);
#[derive(Clone, Copy)]
struct E<T>(Vector<T>);
#[derive(Clone)]
struct Vector<T>(T);
impl<T> Copy for Vector<T> {}
#[derive(Clone, Copy)]
struct F(Vector<u8>, String);
struct String;
fn main() {}
