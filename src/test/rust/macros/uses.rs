/* What the macros of makers.rs make is looked at as constants are evaluated. */
#![allow(dead_code)]
#![feature(proc_macro_hygiene)]

use makers::*;

const fn is_same(a: &str, b: &str) -> bool {
    let (a, b) = (a.as_bytes(), b.as_bytes());
    let mut i = 0;
    while i < a.len() && i < b.len() && a[i] == b[i] {
        i += 1;
    }
    i == a.len() && i == b.len()
}

macro_rules! same {
    ($($a:expr, $b:expr;)*) => { $(const _: () = assert!(is_same($a, $b));)* };
}

/* the blanks and the lines are rustc's */
same! {
    stringified!(a + b .c(x) {y}), "a + b.c(x) {y}";
    collected!(a+b.c(x) {y}), "a + b.c(x) { y }";
    collected!(&'a mut x <<= 'b' "\n" 1.5f32), "& 'a mut x <<= 'b' \"\\n\" 1.5f32";
    collected!(/** some "text" */ x), r##"#[doc = r#" some "text" "#] x"##;
    collected!(fn long(first: SomeLongType, second: SomeLongType) { first.call(second); again() }),
        "fn long(first: SomeLongType, second: SomeLongType)\n{ first.call(second); again() }";
    source!(a  +  b), "a  +  b";
    wrong_text!(), "unexpected closing delimiter: `)`";
}

function!(seven = 7);
const _: () = assert!(seven() == 7);

#[described(some words, 1)]
#[inline]
fn plain(a: u8) -> u8 {
    a
}
same! {
    PLAIN_GIVEN, "some words, 1";
    PLAIN_ITEM, "#[inline] fn plain(a: u8) -> u8 { a }";
}

/* ... and is not shown the derives before it, which are of what it makes */
#[derive(Clone, Copy)]
#[described(derived)]
#[derive(PartialEq)]
struct Later(u8);
same! {
    LATER_GIVEN, "derived";
    LATER_ITEM, "#[derive(PartialEq)] struct Later(u8);";
}
const fn is_copied<T: Copy + PartialEq>(_: &T) -> bool {
    true
}
const _: () = assert!(is_copied(&Later(1)));

/* a derive is given what #[cfg] leaves, an attribute the item as it is */
#[derive(Clone, Described)]
#[cfg_attr(true, note(whole))]
struct Parts<#[cfg(false)] A, B> {
    #[cfg(false)]
    absent: std::collections::HashMap<u8, u8>,
    #[note]
    present: B,
    #[cfg_attr(false, note)]
    size: [u8; { #[cfg(false)] fn none() {} 1 + 1 }],
}
same! {
    PARTS_DERIVED,
        "#[note(whole)] struct Parts<B> { #[note] present: B, size: [u8; { 1 + 1 }], }";
}

trait Shape {
    #[with_receiver]
    fn sides() -> u32;
}
struct Square;
impl Shape for Square {
    #[with_receiver]
    fn sides() -> u32 {
        4
    }
}

const fn summed() -> u32 {
    let value = 40;
    let more = sum!(1, 1);
    value + more
}
const _: () = assert!(summed() == 42);

/* the derive that `use super::*` gives is imported only after it */
mod outer {
    pub mod inner {
        use super::*;
        #[derive(Clone, Described)]
        pub struct Round(u8);
        pub const LENGTH: usize = ROUND_DERIVED.len();
    }
    use makers::Described;
}
const _: () = assert!(outer::inner::LENGTH > 0);

/* ... and so is an attribute, of an item and of a member, whose module comes
   later */
mod early {
    use crate::late::*;
    #[noted(first)]
    pub fn one() -> u32 {
        1
    }
    pub struct Members;
    impl Members {
        #[with_receiver]
        pub fn two() -> u32 {
            2
        }
    }
}
mod late {
    pub use makers::{described as noted, with_receiver};
}
const _: () = assert!(is_same(early::ONE_GIVEN, "first"));

older_word!();
const _: () = assert!(OLDER == 18);

fn main() {
    assert!(Square.sides() == 4);
    assert!(early::one() + early::Members.two() == 3);
}
