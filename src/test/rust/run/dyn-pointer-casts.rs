/* rust-run-needs: std */
/* a pointer to a trait object is given to a method of pointers: it is the
   pointer that moves, not the object */
use std::fmt::Display;
use std::ptr::NonNull;
fn main() {
    let mut byte = 6u8;
    let some: *const dyn Display = &5u8;
    let other: *mut dyn Display = &mut byte;
    println!("{} {}", unsafe { *some.cast::<u8>() }, unsafe { *other.cast::<u8>() });
    let shared: &dyn Display = &7u8;
    let third = NonNull::from(shared).cast::<u8>();
    println!("{}", unsafe { *third.as_ptr() });
}
