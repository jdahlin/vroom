#![feature(fn_delegation)]
#![allow(incomplete_features)]

trait Shape {
    fn area(&self) -> i32;
}
struct Square(i32);
mod functions {}

reuse Shape::*;
reuse functions::{};
reuse impl Square {}
trait Other {
    reuse impl Shape for u8;
}
unsafe extern "C" {
    reuse functions::known;
}

fn main() {}
