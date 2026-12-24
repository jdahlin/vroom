// the ways a bound can be written, and what follows from it

use std::ops::Mul;

/* a bound on a type that is no parameter */
#[derive(Clone, Copy)]
struct Vector(f64);
impl Mul<Vector> for f64 {
    type Output = Vector;
    fn mul(self, v: Vector) -> Vector {
        Vector(self * v.0)
    }
}
fn doubled<T>(x: T) -> T
where
    f64: Mul<T, Output = T>,
{
    2.0 * x
}
fn scaled<T>(by: f64, x: T) -> <f64 as Mul<T>>::Output
where
    f64: Mul<T>,
{
    by * x
}
trait Named {
    type Name;
    fn name(&self) -> Self::Name;
}
impl Named for i32 {
    type Name = u8;
    fn name(&self) -> u8 {
        7
    }
}
fn known<T: Copy>(x: T) -> (T, u8)
where
    i32: Named<Name = u8>,
{
    (x, 1i32.name())
}

/* two bounds of one trait, one of which says what the type is */
fn sum<T: Iterator>(it: T) -> i32
where
    T: Iterator<Item = i32>,
{
    let mut sum = 0;
    for x in it {
        sum += x;
    }
    sum
}
trait Numbers: Iterator<Item = i32> {}
impl<T: Iterator<Item = i32>> Numbers for T {}
fn next<T: Iterator + Numbers>(mut it: T) -> i32 {
    match it.next() {
        Some(x) => x + 1,
        None => 0,
    }
}
fn last<T: Numbers + Iterator>(it: T) -> T::Item {
    let mut last = 0;
    for x in it {
        last = x;
    }
    last
}

/* a supertrait in a `where` */
trait Base {
    fn base(&self) -> i32;
}
trait Above
where
    Self: Base,
{
    fn above(&self) -> i32 {
        self.base() + 1
    }
}
impl Base for i32 {
    fn base(&self) -> i32 {
        *self
    }
}
impl Above for i32 {}
fn both<T: Above>(x: T) -> i32 {
    x.base() * 10 + x.above()
}

/* a reference to a function is one */
fn call<F: Fn(i32) -> i32>(f: F) -> i32 {
    f(1)
}
fn by_reference<F: Fn(i32) -> i32>(f: F) -> i32 {
    call(&f) + call(&&f)
}
fn increased(x: i32) -> i32 {
    x + 1
}

/* a bound that names no parameter does not decide what 1 is */
trait Sel {
    fn s(self) -> i32;
}
impl Sel for u8 {
    fn s(self) -> i32 {
        8
    }
}
impl Sel for i32 {
    fn s(self) -> i32 {
        32
    }
}
fn a<T>(_: T) -> i32
where
    u8: Sel,
{
    1.s()
}
fn b() -> i32
where
    u8: Sel,
{
    1.s()
}
fn literals() {
    println!("{} {}", a(1u8), b());
}

fn main() {
    literals();
    println!("{} {}", doubled(3.0), doubled(Vector(4.0)).0);
    println!("{} {}", scaled(1.5, 3.0), scaled(0.5, Vector(4.0)).0);
    println!("{:?}", known(1.5));
    println!("{} {} {}", sum(1..4), next(5..9), last(5..9));
    println!("{}", both(3));
    println!("{} {}", by_reference(increased), call(&increased));
    let pointer: fn(i32) -> i32 = increased;
    println!("{} {}", call(&pointer), by_reference(pointer));
}
