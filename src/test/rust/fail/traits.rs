// impls that do not fit their trait, and bounds that do not hold
trait Named {
    fn name(&self) -> &str;
    fn id(&self) -> u32;
}
struct A;
struct B;
impl Named for A {
    fn name(&self) -> &str {
        "a"
    }
}
impl Named for B {
    fn name(&self) -> &str {
        "b"
    }
    fn id(&self) -> u32 {
        2
    }
    fn extra(&self) {}
}
fn main() {}
