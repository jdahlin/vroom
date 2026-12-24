// a function that calls ever larger instances of itself
fn f<T: Copy>(x: T, n: u32) {
    if n > 0 {
        f((x, x), n - 1);
        f((x, 1), n - 1);
    }
}
fn main() {
    f(1, 3)
}
