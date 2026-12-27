/* The arguments that attributes have */
#![feature(a(b), rust_2018_preview = "x", generators)]
#![deny(unused_attributes)]
#[inline(sometimes)] fn a0() {}
#[inline()] fn a1() {}
#[inline = "always"] fn a2() {}
#[cold(1)] fn a3() {}
#[must_use(a)] fn a4() {}
#[must_use = 1] fn a5() {}
#[link_section] static A6: u8 = 1;
#[unsafe(export_name = 1)] fn a7() {}
#[deprecated(since = "a", since = "b")] fn a8() {}
#[deprecated(sins = "a")] fn a9() {}
#[deprecated("a")] fn b0() {}
#[deprecated(note)] fn b1() {}
#[allow("unused")] fn b2() {}
#[allow(unused = "x")] fn b3() {}
#[allow(reason = "x", unused)] fn b4() {}
#[allow(tool::unused, clippy::all)] fn b5() {}
#[allow] fn b6() {}
#[allow()] fn b7() {}
#[target_feature(sse2)] fn b8() {}
#[link(name = "a", kind = "b")] unsafe extern "C" {}
#[link(kind = "static")] unsafe extern "C" {}
#[link(name = "")] unsafe extern "C" {}
#[link(name = "a", modifiers = "bundle")] unsafe extern "C" {}
#[link = "a"] unsafe extern "C" {}
#[macro_use(a = "b")] extern crate core as b9;
fn main() {}
