// what never ends is no value of the type that is borrowed, but a block that
// ends with it is
fn wrong(into: &mut &usize) {
    *into = &loop {};
}

fn right(into: &mut &usize) {
    *into = &{ loop {} };
}

// 2021 has the names in its prelude
trait IntoSmall {
    fn try_into(self) -> i32;
}
impl IntoSmall for i32 {
    fn try_into(self) -> i32 {
        self + 1
    }
}

fn main() {
    let _ = 1i32.try_into();
    let p = core::ptr::null::<(i32, i32)>();
    let _ = &raw const *p;
    let _ = &raw const (*p).0;
}
