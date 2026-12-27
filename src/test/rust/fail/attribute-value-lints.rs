/* Lints that are errors by default, of what an attribute says. */
#![crate_type = "dynamic"]
#![deny(unused_attributes, invalid_doc_attributes)]
#![doc(test(unknown))]

#[unsafe(no_mangle)]
pub const NUMBER: i32 = 1;

#[doc(unknown, crate::path, 1)]
pub struct Shape;

#[doc(alias = "one", alias("two", "one"))]
pub struct Twice;

fn main() {}
