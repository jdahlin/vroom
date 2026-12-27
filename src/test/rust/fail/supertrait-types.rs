struct S;
trait B { type T; }
impl B for S { type T = u8; }
trait A: B<T = u16> {}
impl A for S {}
fn main() {}
