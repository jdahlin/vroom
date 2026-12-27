/* An impl that is more special than others: three of them in a row, items that
   come from the general one, `default impl`, and default associated types. */
/* rust-run-needs: core */
#![feature(specialization, associated_type_defaults)]

trait Named {
    const RANK: u32;
    type Out;
    fn name(&self) -> &'static str;
    fn first(&self) -> &'static str;
    fn second(&self) -> &'static str {
        "of the trait"
    }
}

impl<T> Named for T {
    default const RANK: u32 = 1;
    default type Out = u8;
    default fn name(&self) -> &'static str {
        "any"
    }
    default fn first(&self) -> &'static str {
        "of any"
    }
}

impl<T: Copy> Named for T {
    default const RANK: u32 = 2;
    default fn name(&self) -> &'static str {
        "copy"
    }
    default type Out = u16;
}

impl Named for u32 {
    type Out = u64;
    fn name(&self) -> &'static str {
        "u32"
    }
}

struct Plain;

fn show<T: Named>(value: T) {
    println!("{} {} {} {}", value.name(), value.first(), value.second(), T::RANK);
}

trait Partly {
    fn one(&self) -> u32;
    fn two(&self) -> u32;
}

default impl<T> Partly for T {
    fn one(&self) -> u32 {
        1
    }
    fn two(&self) -> u32 {
        2
    }
}

impl Partly for u8 {
    fn two(&self) -> u32 {
        20
    }
}

trait Makes {
    type Made = u16;
    fn size(&self) -> usize {
        std::mem::size_of::<Self::Made>()
    }
}

impl Makes for u8 {}

impl Makes for u16 {
    type Made = [u8; 9];
}

fn main() {
    show(Plain);
    show('c');
    show(7_u32);
    println!("{} {}", 1_u8.one(), 1_u8.two());
    println!("{} {}", 1_u8.size(), 1_u16.size());
}
