/* rust-fail-flags: -target x86_64-linux-gnu */
#[target_feature(enable = "avx2")]
struct S;
#[target_feature(enable = "")]
fn nothing() {}
trait T {
    #[target_feature(enable = "avx2")]
    unsafe fn declared(&self);
}
#[target_feature(enable = "avx2")]
static X: u8 = 1;
fn main() {}
