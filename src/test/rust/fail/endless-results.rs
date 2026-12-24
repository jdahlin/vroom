// The type of f's result needs f's of an ever larger type.
fn f<T: Copy>(t: T, n: i32) -> impl Fn() -> T {
    if n > 0 {
        let g = f((t, n), 0);
        g();
    }
    move || t
}

fn main() {
    f(1, 2)();
}
