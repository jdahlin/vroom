/* what asks for a type that is itself ends, too */
trait Foo { type Bar; }
struct A; struct B;
impl Foo for A { type Bar = <A as Foo>::Bar; }
impl Foo for B { type Bar = <A as Foo>::Bar; }
fn f(x: <B as Foo>::Bar) {}
fn main() {}
