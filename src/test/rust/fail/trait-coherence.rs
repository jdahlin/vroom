// impls that overlap, or that another crate could write too

use std::ops::Add;

struct A;
struct W<T>(T);

trait P {
    fn f() -> i32;
}
impl P for A {
    fn f() -> i32 {
        1
    }
}
impl P for A {
    fn f() -> i32 {
        2
    }
}

trait G {}
impl<T: Copy> G for T {}
impl G for i32 {}
/* (A is not Copy) */
impl G for A {}

trait H<T> {}
impl H<i32> for A {}
impl H<u8> for A {}
impl<T> H<T> for W<T> {}
impl<T> H<T> for W<i32> {}

#[derive(PartialEq)]
struct Derived(i32);
impl PartialEq for Derived {
    fn eq(&self, _: &Derived) -> bool {
        true
    }
}

impl Add for i32 {
    type Output = i32;
    fn add(self, _: i32) -> i32 {
        7
    }
}
impl Add<A> for i32 {
    type Output = i32;
    fn add(self, _: A) -> i32 {
        7
    }
}
impl<T> Add<A> for T {
    type Output = i32;
    fn add(self, _: A) -> i32 {
        7
    }
}

#[derive(Clone, Copy)]
struct Copied(A);

#[derive(Clone, Copy)]
struct Twice(i32);
impl Copy for Twice {}

fn main() {}
