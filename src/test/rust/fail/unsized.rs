// values whose size is not known, and a struct that ends in one

struct S<T: ?Sized> {
    a: u32,
    t: T,
}
fn size(x: &S<[u32]>) -> usize {
    x.t.len()
}
fn main() {}
