/* The lifetimes of generic parameters come first */
struct A<T, 'a>(&'a T);
fn f<const N: usize, 'a>(a: &'a u8) {}
fn g<'a, const N: usize, T>(a: &'a T) {}
fn main() {}
