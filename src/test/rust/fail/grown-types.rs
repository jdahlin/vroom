// A type that would have itself as a part.
fn main() {
    let mut a = None;
    a = Some(a);
    let mut f = |x| x;
    f(f);
}
