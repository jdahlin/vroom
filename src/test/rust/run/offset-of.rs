/* offset_of!: a field of a field, of a generic type, in constants; a u16 is
   read there */
use std::mem::offset_of;
#[repr(C)]
struct Inner { a: u8, b: (u16, u64) }
#[repr(C)]
struct S { x: u8, inner: Inner, last: [u32; 3] }
#[repr(C)]
struct G<T>(u8, T, u8);
fn of<T>() -> usize { offset_of!(G<T>, 2) }
static TABLE: [usize; 2] = [offset_of!(S, last), std::mem::offset_of!(S, inner)];
const N: usize = core::mem::offset_of!(S, inner.b);
struct Holder<T>(T);
impl<T> Holder<T> { const AT: usize = offset_of!(G<T>, 1); }
fn main() {
    let bytes = [0u8; offset_of!(S, last)];
    println!("{} {} {}", bytes.len(), TABLE[1], N);
    println!("{} {}", offset_of!(S, inner), offset_of!(S, inner.a));
    println!("{} {} {}", of::<u8>(), of::<u64>(), of::<[u16; 5]>());
    println!("{} {}", Holder::<u8>::AT, Holder::<u32>::AT);
    println!("{:?}", TABLE);
    let s = S { x: 1, inner: Inner { a: 2, b: (3, 4) }, last: [5, 6, 7] };
    let at = &s as *const S as *const u8;
    println!("{}", unsafe { *(at.add(offset_of!(S, last)) as *const u32) } + s.x as u32 + s.inner.a as u32 + s.inner.b.0 as u32);
}
