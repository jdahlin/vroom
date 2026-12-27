/* Attributes that do nothing where they are: unused_attributes. */
#![deny(unused_attributes)]
#![feature(linkage, used_with_arg)]

mod inner {
    #![no_std]
    #![allow(non_ascii_idents)]
}
#[crate_type = "lib"]
#[deny(uncommon_codepoints)]
fn one() {}
#[inline]
#[unsafe(no_mangle)]
fn exported() {}
#[inline]
#[linkage = "internal"]
fn internal() {}
#[inline]
#[linkage = "external"]
fn external() {}
#[used(compiler)]
#[used(linker)]
static BOTH: u32 = 0;
#[used(linker)]
#[used]
static TWICE: u32 = 0;

fn main() {
    one();
    exported();
    internal();
    external();
    let _ = (&BOTH, &TWICE);
}
