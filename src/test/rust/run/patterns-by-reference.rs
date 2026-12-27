use std::ops::{Deref, DerefMut};
struct Held { inner: Inner, writes: i32 }
struct Inner { x: i32, y: Option<i32> }
impl Deref for Held { type Target = Inner; fn deref(&self) -> &Inner { &self.inner } }
impl DerefMut for Held { fn deref_mut(&mut self) -> &mut Inner { self.writes += 1; &mut self.inner } }
fn main() {
    let mut h = Held { inner: Inner { x: 1, y: Some(5) }, writes: 0 };
    { let Inner { ref mut x, .. } = *h; *x = 7; }
    if let Some(ref mut y) = h.y { *y += 1; }
    match h.y { Some(ref mut y) if *y > 100 => *y = 0, Some(ref mut y) => *y *= 2, None => {} }
    let Inner { ref x, .. } = *h;
    println!("{}", x);
    println!("{} {:?} {}", h.x, h.y, h.writes);
    let mut o = Some(3);
    if let Some(ref mut z) = o { *z += 1; }
    let r = &mut o;
    if let Some(z) = r { *z += 1; }
    if let Some(ref mut z) = *r { *z += 1; }
    println!("{:?}", o);
}
