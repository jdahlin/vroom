// bounds that do not hold, of functions, of paths and in where clauses

use std::ops::Add;

trait Convert<T> {
    fn convert(&self) -> T;
}
trait Sided {
    const SIDES: u32;
}

struct A;
#[derive(Clone, Copy)]
struct Vector(f64);
#[derive(PartialEq)]
struct Half(f64);
struct Holder<T>(T);

impl Convert<i32> for A {
    fn convert(&self) -> i32 {
        1
    }
}
impl Convert<u8> for A {
    fn convert(&self) -> u8 {
        1
    }
}
fn converted<C: Convert<i64>>(c: C) -> i64 {
    c.convert()
}
fn plain<T>(t: &T) {}
fn total<T: Eq>(t: T) {}
fn added<T: Add<Output = i32>>(t: T) -> i32 {
    1
}
fn where_not<T>(t: T)
where
    Holder<T>: Clone,
{
}

fn main() {
    converted(A);
    plain("text");
    total(Half(1.0));
    added(1u8);
    where_not(1);
    let u = <A as Sided>::SIDES;
    let e = Vector(1.0) == Vector(2.0);
}
