/* Where a type has to have a size */
use std::mem::offset_of;

#[repr(packed)]
struct Dropped<T: ?Sized> {
    data: T,
}
#[repr(packed)]
struct Copied<T: ?Sized + Copy> {
    data: T,
}
#[repr(packed)]
struct Bytes {
    data: [u8],
}

unsafe extern "C" {
    static LIST: [i8];
    static NUMBER: i8;
}

struct Tail<T: ?Sized> {
    x: u8,
    z: T,
}
enum Shape {
    Round(u8, u32),
}

fn main() {
    offset_of!(Tail<[u8]>, x);
    offset_of!(Tail<[u8]>, z);
    offset_of!(Tail<dyn Send>, z);
    offset_of!(([u16], u8), 1);
    offset_of!(Shape, Round);
    offset_of!(Shape, Square);
}

fn any<T: ?Sized, U>() {
    offset_of!(Tail<T>, z);
    offset_of!(Tail<U>, z);
}
