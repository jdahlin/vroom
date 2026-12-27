// what only unsafe code may do
static mut COUNT: i32 = 0;
fn main() {
    let p = &1 as *const i32;
    let x = *p;
    COUNT = 1;
}
