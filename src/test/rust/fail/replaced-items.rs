/* An impl for less replaces only what the impl for more says is `default`. */
#![feature(specialization)]

trait Shape {
    type Unit;
    const SIDES: u32;
    fn name(&self) -> u32;
    fn area(&self) -> u32 {
        0
    }
}

impl<T> Shape for T {
    type Unit = u8;
    const SIDES: u32 = 1;
    default fn name(&self) -> u32 {
        1
    }
}

impl Shape for u8 {
    type Unit = u16;
    const SIDES: u32 = 2;
    fn name(&self) -> u32 {
        2
    }
    fn area(&self) -> u32 {
        2
    }
}

trait Partial {
    fn a(&self) -> u32;
    fn b(&self) -> u32;
}

default impl<T> Partial for T {
    fn a(&self) -> u32 {
        1
    }
}

impl<T> Partial for [T] {
    fn a(&self) -> u32 {
        2
    }
    default fn b(&self) -> u32 {
        2
    }
}

impl Partial for [u8] {
    fn a(&self) -> u32 {
        3
    }
    fn b(&self) -> u32 {
        3
    }
}

fn main() {}
