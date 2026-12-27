/* rust-fail-flags: -target x86_64-linux-gnu */
#[target_feature(enable = "avx2")]
fn main() {}
