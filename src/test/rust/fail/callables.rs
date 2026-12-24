// functions whose parameters or results a bound does not allow

fn a(x: i32) -> i32 {
    x
}
fn f<F: Fn(u8) -> i32>(f: F) {}
fn g<F: Fn(i32) -> u8>(f: F) {}
fn main() {
    f(a);
    g(a);
    f(3);
}
