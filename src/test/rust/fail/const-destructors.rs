// A value whose destructor would run as a constant is evaluated.
struct D(i32);

impl Drop for D {
    fn drop(&mut self) {}
}

const X: i32 = {
    let _d = D(1);
    3
};
trait T {
    const N: i32;
}
impl T for u8 {
    const N: i32 = {
        [D(4)];
        4
    };
}

fn main() {}
