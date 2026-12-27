// which impl of a generic trait is meant

trait Convert<T> {
    fn convert(&self) -> T;
}

struct A;

impl Convert<i32> for A {
    fn convert(&self) -> i32 {
        1
    }
}
impl Convert<u8> for A {
    fn convert(&self) -> u8 {
        1
    }
}

fn main() {
    let n = A.convert();
}
