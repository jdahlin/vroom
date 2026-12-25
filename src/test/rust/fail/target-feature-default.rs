/* rust-fail-flags: -target x86_64-linux-gnu */
trait T {
    #[target_feature(enable = "avx2")]
    fn method(&self) {}
}
fn main() {}
