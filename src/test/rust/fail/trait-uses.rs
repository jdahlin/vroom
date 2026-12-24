// uses of generic traits, associated constants and unsized types that no impl
// or bound allows

use std::ops::Mul;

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
impl Mul<f64> for Vector {
    type Output = Vector;
    fn mul(self, k: f64) -> Vector {
        Vector(self.0 * k)
    }
}
impl Holder<i32> {
    const FULL: i32 = i32::MAX;
}

fn main() {
    let v = Vector(1.0) * Vector(2.0);
    let w = Vector(1.0) * 2;
    let s = A::SIDES;
    let t = Holder::<u8>::FULL;
    let x = <A as Sided>::CORNERS;
    let y = <A as Convert<i32, i32>>::convert(&A);
    let z = <A as Missing>::convert(&A);
    let o = Half(1.0) == 1.0;
}
