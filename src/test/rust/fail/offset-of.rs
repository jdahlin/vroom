mod inner { pub struct P { x: u8 } }
struct S { a: u8, t: (u8, u16) }
fn main() {
    let _ = std::mem::offset_of!(S, b);
    let _ = std::mem::offset_of!(S, t.2);
    let _ = std::mem::offset_of!(inner::P, x);
}
