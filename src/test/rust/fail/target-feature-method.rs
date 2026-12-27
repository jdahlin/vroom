/* rust-fail-flags: -target x86_64-linux-gnu */
trait T {
    fn method(&self);
    unsafe fn may(&self);
}
struct S;
impl T for S {
    #[target_feature(enable = "avx2")]
    fn method(&self) {}
    #[target_feature(enable = "avx2")]
    unsafe fn may(&self) {}
}
fn main() {}
