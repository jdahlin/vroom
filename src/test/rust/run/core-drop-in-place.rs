/* rust-run-needs: core */
use std::mem;
struct D(u8);
impl Drop for D { fn drop(&mut self) { println!("d{}", self.0); } }
struct Two(u8, D);
fn main() {
    println!("{} {} {}", mem::needs_drop::<D>(), mem::needs_drop::<u8>(), mem::needs_drop::<Two>());
    let mut d = D(1);
    unsafe { std::ptr::drop_in_place(&mut d); }
    let mut n = 5;
    unsafe { std::ptr::drop_in_place(&mut n); }
}
