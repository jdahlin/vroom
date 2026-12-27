/* rust-run-flags: --crate-type=lib --edition 2021 --cfg fast --cfg feature="std" --cfg=level="2" --cfg q="\u{61}\"b" */
// a library needs no `main` of Rust's; this one has C's
#[cfg(fast)]
const FAST: &str = "fast";
#[cfg(not(fast))]
const FAST: &str = "slow";

pub fn features() -> u32 {
    let mut n = 0;
    if cfg!(feature = "std") {
        n += 1;
    }
    if cfg!(feature = "st") || cfg!(feature = "std2") || cfg!(feature) {
        n += 10;
    }
    if cfg!(all(level = "2", not(level = "1"), not(level))) {
        n += 100;
    }
    if cfg!(any(slow, fas, fast = "1")) {
        n += 1000;
    }
    if cfg!(q = "a\"b") {
        n += 10000;
    }
    n
}

#[unsafe(no_mangle)]
pub extern "C" fn main() -> i32 {
    println!("{FAST} {}", features());
    0
}
