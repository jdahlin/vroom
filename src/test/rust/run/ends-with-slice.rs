/* the offset of what ends with a slice, and a bound that a `dyn Sync` has */
#![feature(offset_of_slice)]
use std::mem::offset_of;

#[repr(C)]
struct Inner {
    a: u8,
    c: [i32],
}
#[repr(C)]
struct Outer {
    x: i8,
    y: Inner,
}

trait Same<V: ?Sized> {}
impl<T: ?Sized> Same<T> for T {}
fn same<A: ?Sized + Same<B>, B: ?Sized>() {}

fn main() {
    assert!(offset_of!(Outer, y) == 4);
    assert!(offset_of!(Outer, y.c) == 8);
    same::<dyn Sync, dyn Sync + Sync>();
}
