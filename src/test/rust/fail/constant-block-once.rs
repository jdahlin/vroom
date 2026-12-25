// evaluated, and refused, once
struct D(i32);
impl Drop for D {
    fn drop(&mut self) {}
}
fn never() -> &'static (Option<D>, u32) {
    &const {
        let mut i = 0u64;
        while i < u64::MAX {
            i += 1
        }
        (None, 1)
    }
}
fn three() -> i32 {
    3
}
fn main() {
    never();
    let r = &(
        const {
            let mut i = 0u64;
            while i < u64::MAX {
                i += 1
            }
            i
        },
        three(),
    );
}
