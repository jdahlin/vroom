/* rust-fail-flags: --target=x86_64-linux-gnu */ /* What an attribute may be on, and that it is there once */
#![deny(unused_attributes)]
#![no_implicit_prelude]
#[inline] struct A;
#[inline] #[inline(never)] fn a() {}
#[cold] #[track_caller] fn b() {}
#[cold] mod c {}
#[must_use] type D = u8;
#[no_mangle] fn e() {}
#[unsafe(inline)] fn f() {}
#[non_exhaustive] trait G { #[inline] fn a(); #[inline] fn b() {} #[target_feature(enable = "sse2")] type C; }
impl G for A { #[cold] type C = u8; fn a() {} }
unsafe extern "C" { #[link_name = "x"] fn h(); #[inline] static H: u8; }
#[derive(Clone)] fn i() {}
#[deprecated] #[deprecated = "x"] fn j(#[inline] x: u8, #[allow(unused)] y: u8) {}
#[automatically_derived] impl A {}
#[path = "x"] use c as k;
#[macro_export] const L: u8 = 1;
#[crate_name = "x"] static M: u8 = 1;
enum N { #[inline] A, #[non_exhaustive] B { #[derive(Clone)] x: u8 } }
struct O<#[inline] T, #[cold] const X: u8>(T);
#[no_such] fn p() {}
#[proc_macro] pub fn q() {}
#[derive(NoSuch)] struct Q;
fn main() {
    #[inline] let x = 1;
    #[inline] match x { #[inline] _ => {} }
    let A = A;
    #[repr(C)] loop { break; }
}
