// the names of lints: old ones, gone ones and those that never were
#![deny(unknown_lints, renamed_and_removed_lints)]
#![allow(no_such_lint)]
#![allow(clippy::all, rustdoc::anything, unused_must_use)]
#![allow(overlapping_patterns)]
#![deny(single_use_lifetime)]

#[allow(raw_pointer_derive)]
fn once<'a>(x: &'a u32) -> u32 {
    *x
}

#[allow(unknown_lints)]
#[deny(neither_is_this)]
fn quiet() {}

#[deny(must_not_suspend)]
fn asks_for_a_feature() {}

fn main() {
    once(&1);
    quiet();
    asks_for_a_feature();
}
