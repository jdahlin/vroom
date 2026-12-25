/* rust-fail-flags: -target x86_64-linux-gnu */
#[target_feature(enable = "sse2,avx3")]
unsafe fn wrong() {}

fn main() {}
