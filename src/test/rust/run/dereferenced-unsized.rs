/* what is dereferenced by its own Deref may have a length, or a table */
use std::fmt::Display;
use std::ops::{Deref, DerefMut};
struct Bytes([u8]);
impl Deref for Bytes { type Target = [u8]; fn deref(&self) -> &[u8] { &self.0 } }
impl DerefMut for Bytes { fn deref_mut(&mut self) -> &mut [u8] { &mut self.0 } }
impl Bytes {
    fn of(b: &mut [u8]) -> &mut Bytes { unsafe { &mut *(b as *mut [u8] as *mut Bytes) } }
    fn count(&self) -> usize { self.len() }
}
struct Tagged<T: ?Sized> { tag: u8, value: T }
impl<T: ?Sized> Deref for Tagged<T> { type Target = T; fn deref(&self) -> &T { &self.value } }
fn main() {
    let mut text = *b"abcd";
    let bytes = Bytes::of(&mut text);
    println!("{} {} {}", bytes.len(), (**bytes).len(), bytes.count());
    (**bytes)[1] = b'x';
    bytes[2] = b'y';
    bytes.reverse();
    println!("{} {}", bytes[1], bytes[2]);
    for b in bytes.iter() { print!("{} ", b); }
    let shown: &Tagged<dyn Display> = &Tagged { tag: 7, value: "text" };
    println!("{} {}", shown.tag, &**shown);
    let list: &Tagged<[u16]> = &Tagged { tag: 8, value: [1, 2, 3] };
    println!("{} {}", list.tag, list.first().unwrap() + list[2]);
}
