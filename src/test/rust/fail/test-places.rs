/* rust-fail-flags: --target=x86_64-linux-gnu --test */
#[test]
struct S;
impl S {
    #[test]
    fn method() {}
    #[test]
    const A: u8 = 1;
}
trait T {
    #[test]
    fn required();
}
unsafe extern "C" {
    #[test]
    fn abs(x: i32) -> i32;
}
#[test]
mod m {}
fn outer() {
    #[test]
    struct Inner;
}
#[test]
pub(crate) fn good() {}
#[test]
#[cfg(any())]
struct LeftOut;
