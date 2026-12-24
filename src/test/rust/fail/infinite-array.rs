// a struct in an array of itself
struct S<T> {
    a: [S<T>; 2],
    t: T,
}
fn f(_x: [S<i32>; 2]) {}
fn main() {}
