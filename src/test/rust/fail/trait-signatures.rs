// the types of an impl's items against those of its trait, for its arguments

trait Convert<T> {
    fn convert(&self) -> T;
}
trait Named {
    const NAME: &'static str;
}
trait Loud: Convert<i64> {}

struct A;
struct B;

impl Convert<i32> for A {
    fn convert(&self) -> i32 {
        1
    }
}
impl Convert<u8> for A {
    fn convert(&self) -> u16 {
        1
    }
}
impl Convert for B {
    fn convert(&self) -> i32 {
        1
    }
}
impl Named for A {
    const NAME: u32 = 3;
}
impl Loud for A {}

fn main() {}
