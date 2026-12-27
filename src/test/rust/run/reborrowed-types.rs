/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* A type that is Reborrow is copied where a value of it is wanted, and lent
   while the copy is there; field_of!, the type of a field. */
#![feature(reborrow, field_projections)]
#![allow(incomplete_features)]

use std::field::{Field, field_of};
use std::marker::{CoerceShared, Reborrow};

struct Slot<'a>(&'a mut [u32; 4]);
impl<'a> Reborrow for Slot<'a> {}

#[derive(Clone, Copy)]
struct Seen<'a>(&'a [u32; 4]);
impl<'a> CoerceShared<Seen<'a>> for Slot<'a> {}

fn add(b: Slot<'_>) {
    b.0[0] += 1;
}

fn see(s: Seen<'_>) -> u32 {
    s.0.iter().sum()
}

struct Record {
    name: &'static str,
    size: u16,
    parts: (u8, u64),
}

/* F's field of any type that has it */
fn part<F: Field>(of: &F::Base) -> &F::Type
where
    F::Base: Sized,
    F::Type: Sized,
{
    unsafe { &*(of as *const F::Base).byte_add(F::OFFSET).cast() }
}

fn main() {
    let mut numbers = [1u32, 2, 3, 4];
    let slot = Slot(&mut numbers);
    add(slot);
    add(slot);
    let again: Slot<'_> = slot;
    again.0[1] = 90;
    println!("{}", slot.0[1]);
    println!("{} {}", see(slot), see(slot));

    let r = Record { name: "one", size: 7, parts: (8, 9) };
    println!("{}", part::<field_of!(Record, name)>(&r));
    println!("{}", part::<field_of!(Record, size)>(&r));
    println!("{}", part::<field_of!((u8, u64), 1)>(&r.parts));
    println!("{}", std::mem::size_of::<field_of!(Record, parts)>());
}
