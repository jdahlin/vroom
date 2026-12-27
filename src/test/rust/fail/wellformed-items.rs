/* reference.items.generics.where, reference.items.associated.type: a type that is
   written has what its own bounds ask for */
trait Foo { type A; }
struct S<T: Foo>(T);
struct F1 { a: S<u32> }

fn f2(x: S<u32>) {}
fn f3() -> S<u32> { loop {} }
fn f4<T>(x: S<T>) {}
fn f5<T: Foo>(x: S<T>) {}
trait Bar<X: Copy> { type B: Copy; }
struct Text;
impl Bar<Text> for u8 { type B = u8; }
impl Bar<u8> for u16 { type B = Text; }
impl<T> S<T> { }
impl<T> Bar<T> for (T,) { type B = u8; }
fn f6<T: Bar<Text>>(t: T) {}
trait Q { fn q(&self, x: S<Self>) where Self: Sized; fn r() -> S<u8>; }
struct P<T>(S<T>);
enum E { A(S<u8>) }
fn f8(x: &[S<u8>], y: fn(S<u8>)) {}
trait Sup { }
trait Sub: Sup { }
impl<T> Sub for [T; 2] { }
fn main() {}
