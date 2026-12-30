trait Of<P> {}
trait Out { type Output; }
impl Of<i32> for i32 {}
impl<A: Out> Of<A::Output> for A {}
impl Out for i32 { type Output = i32; }
fn main() {}
