/* Of two bounds that differ in lifetimes only neither is meant */
trait Foo<'a> { fn m(&self) {} }
trait Sub<'a>: Foo<'a> {}
fn a<'a, 'b, T: Foo<'a> + Foo<'b>>(t: T) {}
fn b<'b, T: for<'a> Foo<'a> + Foo<'b>>(t: T) {}
fn c<'a, 'b, T: Sub<'a> + Foo<'b>>(t: T) {}
fn d<'a, 'b, T: Sub<'a> + Sub<'b>>(t: T) {}
fn e<'a, T: Foo<'a> + Foo<'a>>(t: T) {}
fn f<'a, T: Foo<'a> + Foo<'static>>(t: T) {}
fn g<'b, T>(t: T) where for<'a> &'a T: Foo<'b>, &'b T: Foo<'b> {}
fn h<'a, 'b: 'a, T>(t: T) where &'a T: Foo<'a>, &'b T: Foo<'b> {}
fn i<T>(t: T) where for<'a> &'a T: Foo<'a>, for<'c> &'c T: Foo<'c> {}
fn j<T>(t: T) where for<'a, 'b> &'a T: Foo<'b>, for<'c> &'c T: Foo<'c> {}
struct S<'a, 'b, T: Foo<'a> + Foo<'b>>(&'a T, &'b T);
impl<'a, 'b, T> S<'a, 'b, T> where T: Foo<'a> + Foo<'b> { fn z(&self) {} }
trait Q<'a>: Foo<'a> + Foo<'static> {}
trait V { fn n<'a>(&self) where Self: Foo<'a> + Foo<'static>; }
fn k<'a, 'b>(x: &'a u8) where &'a u8: Copy, &'b u8: Copy {}
fn l<'a, T>(x: &'a T) where &'a T: Clone, T: 'a {}
fn n<'a, 'b, T>() where &'a T: PartialEq<&'b T>, &'b T: PartialEq<&'a T> {}
fn main() {}
