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
    f(c); // (one of another convention is callable so too)
    f(c as extern "C" fn(u8) -> i32);
    f(u);
    f(r as fn(u8) -> i32);
}
extern "C" fn c(_: u8) -> i32 {
    1
}
unsafe extern "C" fn u(_: u8) -> i32 {
    1
}
fn r(_: u8) -> i32 {
    1
}
