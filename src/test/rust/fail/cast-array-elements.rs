/* what an array of numbers is cast to does not say their type */
fn main() {
    let a = [1, 2];
    let _ = &a as *const u8;
    let _ = &a as *const i32;
}
