/* rust-fail-flags: --target=x86_64-unknown-linux-gnu */ // The baseline's features count only where a function has them itself.
use std::arch::x86_64::*;

fn plain() -> __m128i {
    _mm_setzero_si128()
}

#[target_feature(enable = "sse2")]
fn with() -> __m128i {
    _mm_setzero_si128()
}

fn main() {
    unsafe {
        let _ = (plain(), with());
    }
}
