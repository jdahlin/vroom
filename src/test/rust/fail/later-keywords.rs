/* rust-fail-flags: --edition=2015 */
/* Names that later editions have as keywords, and paths that mean something
   else there: keyword_idents_2018, keyword_idents_2024 and
   absolute_paths_not_starting_with_crate; also unused_extern_crates. */
#![deny(keyword_idents, absolute_paths_not_starting_with_crate)]
#![deny(unused_extern_crates)]
#![allow(dead_code)]

extern crate core;
extern crate core as spare;
extern crate core as again;

mod inner {
    pub fn f() -> u32 {
        1
    }
    use ::outer;
    pub fn g() -> u32 {
        ::inner::f() + ::again::cmp::max(1, 2)
    }
    fn h() -> u32 {
        g() + ::core::cmp::max(1, 2)
    }
}
fn async() {}
fn gen(await: u32) -> u32 {
    await
}
mod outer {}
struct dyn;
macro_rules! named {
    ($try:ident) => {
        fn $try() {}
    };
}
named!(other);
fn r#async2() {
    let _ = r#async2;
}

fn main() {}
