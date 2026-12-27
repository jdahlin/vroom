#![feature(fn_delegation)]
#![allow(incomplete_features)]

trait Shape {
    const SIDES: u32;
    fn area(&self) -> i32;
    fn sides() -> u32;
}
struct Square(i32);
impl Shape for Square {
    const SIDES: u32 = 4;
    fn area(&self) -> i32 {
        self.0
    }
    fn sides() -> u32 {
        4
    }
}

struct Missing(Square);
impl Shape for Missing {
    reuse Shape::* { self.0 }
}
struct Twice(Square);
impl Shape for Twice {
    const SIDES: u32 = 4;
    reuse Shape::* { self.0 }
    reuse Shape::*;
}
struct Named(Square);
impl Shape for Named {
    const SIDES: u32 = 4;
    reuse Shape::{area, volume, sides} { self.0 }
}

mod functions {
    pub fn known() {}
    fn hidden() {}
    pub fn two<'a: 'a, T>(t: &'a T) {}
}
reuse functions::known as fine;
reuse functions::absent;
reuse nowhere::known;
reuse functions::hidden;
reuse functions::two::<u8>;
reuse functions as module;
reuse Shape::sides;
reuse round;
reuse there as back;
reuse back as there;
reuse functions::known as given { 1 }

fn main() {
    fine(1);
}
