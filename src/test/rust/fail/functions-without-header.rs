// a function whose header is wrong is not there, nor what is behind it in its impl or trait
struct S;
impl S {
    fn a(&self) {}
    fn b c(&self) {}
    fn d(&self) {}
}
trait T {
    fn e(&self) {}
    fn f g(&self);
    fn h(&self);
}
impl T for S {}
struct Holder<T>(T);
impl<T> Holder<T> {
    fn new new(inner: T) -> Holder<T> { Holder(inner) }
}
fn main() {
    S.a();
    S.b();
    S.d();
    S.e();
    S.f();
    S.h();
    Holder::<u8>::new(1);
}
