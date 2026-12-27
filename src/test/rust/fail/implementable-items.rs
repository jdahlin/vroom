// What does not fit its declaration.
/* rust-fail-flags: --edition=2021 */
#![feature(extern_item_impls)]

#[eii(missing)]
fn absent(x: u64);

#[eii(changed)]
static mut CHANGED: u64;

#[eii(number)]
static NUMBER: u64;

#[eii(text)]
fn text(x: u64) -> u64;

#[eii(counted)]
fn counted(x: u64);

#[eii(twice)]
fn twice();

#[number]
static NUMBER_IMPL: bool = true;

#[eii(valued)]
static VALUED: u64 = 1;

#[text]
fn text_impl(x: u64) -> u32 {
    x as u32
}

#[counted]
fn counted_impl() {}

#[twice]
fn twice_a() {}

#[twice]
fn twice_b() {}

fn main() {}
