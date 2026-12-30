/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* forms of the unstable features never_patterns, closure_lifetime_binder,
   unsafe_binders, mut_ref, gca_min_const_items, generic_const_items,
   try_blocks_heterogeneous, impl_restriction and non_lifetime_binders */
#![feature(never_patterns, closure_lifetime_binder, unsafe_binders, mut_ref)]
#![feature(gca_min_const_items, generic_const_items, impl_restriction)]
#![feature(try_blocks, try_blocks_heterogeneous, non_lifetime_binders)]
#![feature(exhaustive_patterns)]
#![allow(incomplete_features, dead_code, unused)]

use std::unsafe_binder::{unwrap_binder, wrap_binder};

#[derive(Clone, Copy)]
enum Void {}

fn never_called(!: Void) -> ! {}
fn gives_anything<T>(&!: &Void) -> T {}

fn value_of(r: Result<u8, Void>) -> u8 {
    let (Ok(x) | Err(!)) = r;
    let y = match r {
        Err(!) | Ok(0) => 0,
        Ok(y) => y,
    };
    let z = match &r {
        Ok(z) => *z,
        Err(!),
    };
    x + y + z
}

pub impl(crate) trait Sized2 {
    #[rustc_always_gca]
    const SIZE: usize;
    const DOUBLE: usize = 2
    where
        Self: Copy;
}
impl Sized2 for u16 {
    const SIZE: usize = core::gca!(2);
}
const FOUR: usize = core::gca!(4);

fn accepts() where for<T> T: {}

fn sum(text: &str) -> Option<i32> {
    let r = try bikeshed Result<i32, std::num::ParseIntError> {
        let (a, b) = text.split_once('+').unwrap_or((text, "0"));
        a.parse::<i32>()? + b.parse::<i32>()?
    };
    r.ok()
}

fn main() {
    println!("{}", value_of(Ok(7)));
    let first = for<'a> |s: &'a [u8]| -> &'a u8 { &s[0] };
    println!("{} {}", first(&[3, 4]), for<> || -> u8 { 5 }());
    let mut other = 9;
    let mut ref held = 8;
    println!("{held}");
    held = &other;
    println!("{held}");
    unsafe {
        let x = 11;
        let binder: unsafe<'a> &'a i32 = wrap_binder!(&x);
        println!("{}", *unwrap_binder!(binder));
    }
    println!("{} {}", <u16 as Sized2>::SIZE + <u16 as Sized2>::DOUBLE, FOUR);
    accepts();
    println!("{:?} {:?} {:?}", sum("2+3"), sum("4"), sum("x"));
    match try { 5 } {
        Some(5) => println!("tried"),
        _ => {}
    }
}
