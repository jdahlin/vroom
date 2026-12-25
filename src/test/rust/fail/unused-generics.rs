// what nothing uses is checked too
trait A {
    fn f(&self) -> Nope;
    fn g(&self) { let x: u8 = true; }
}
trait B { type T; }
trait C { type T; }
trait D: B + C { fn f(&self) -> Self::T { loop {} } }
struct S<T>(T);
impl<T> S<T> { fn h(&self) -> T { self.0.missing() } }
fn k<T>(t: T) -> T { t + t }
fn main() {}
