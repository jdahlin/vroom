#![deny(let_underscore_drop, dangling_pointers_from_temporaries)]

struct Loud;
impl Drop for Loud {
    fn drop(&mut self) {}
}
fn array() -> [u8; 4] {
    [0; 4]
}
fn take(_: *const u8) {}

fn main() {
    let _ = Loud;
    _ = Loud;
    let _unused = Loud;
    let (_, _) = (Loud, 1);
    let _ = 1;
    // (it is there as long as the call)
    take(array().as_ptr());
    let _p = array().as_ptr();
    let a = array();
    let _q = a.as_ptr();
}
