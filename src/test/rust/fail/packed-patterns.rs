#[repr(packed)]
struct P<F: Fn()> { a: u8, o: Option<u32>, b: Option<u8>, f: F }
#[repr(packed)]
struct G<T> { a: u8, t: T }
impl<T> G<T> {
    fn get(&self) -> &T { &self.t }
}
fn main() {
    let n = 1u32;
    let p = P { a: 1, o: Some(2), b: Some(3), f: || { let m = &n; } };
    match p.o { Some(ref bad) => {} _ => {} }
    if let Some(ref bad) = p.o {}
    let ref bad = p.o;
    if let Some(ref ok) = p.b {}
    if let Some(ref ok) = { p.o } {}
    if let Some(ok) = p.o {}
    (p.f)();
    G { a: 1, t: 1u8 }.get();
    G { a: 1, t: 1u32 }.get();
}
