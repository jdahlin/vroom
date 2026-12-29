/* ... and for a larger one each time */
trait Foo { type Bar; }
struct W<T>(T);
impl<T> Foo for W<T> { type Bar = <W<W<T>> as Foo>::Bar; }
fn f(x: <W<u8> as Foo>::Bar) {}
fn main() {}
