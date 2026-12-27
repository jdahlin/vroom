/* A Reborrow type's value is lent while its copy is there. */
#![feature(reborrow)]
use std::marker::{CoerceShared, Reborrow};

struct Mark<'a>(&'a mut u8);
impl<'a> Reborrow for Mark<'a> {}

#[derive(Clone, Copy)]
struct Seen<'a>(&'a u8);
impl<'a> CoerceShared<Seen<'a>> for Mark<'a> {}

struct Two<'a, 'b>(&'a mut u8, &'b mut u8);
impl<'a, 'b> Reborrow for Two<'a, 'b> {}

fn change<'a>(_a: Mark<'a>) -> &'a u8 {
    &0
}
fn see<'a>(_a: Seen<'a>) -> &'a u8 {
    &0
}
fn both(_a: &u8, _b: &u8) {}

fn twice(a: Mark<'_>) {
    let b = change(a);
    let c = change(a);
    both(b, c);
}

fn moved(a: Mark<'_>) {
    let b = see(a);
    let c = see(a);
    let _d = a;
    both(b, c);
}

fn main() {}
