// a struct in ever larger instances of itself
struct S<T> {
    x: Option<S<(T, T)>>,
}
fn f(_x: S<i32>) {}
fn main() {}
