/* rust-run-needs: std */
/* a function with another ABI than Rust's is a Fn, as a pointer to it is */
use std::ops::{Fn, FnMut, FnOnce};

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
struct Pair(i32, f64);

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
struct Large([i64; 5]);

extern "C" fn swapped(p: Pair) -> Pair {
    Pair(p.1 as i32, p.0 as f64)
}

extern "C" fn grown(l: Large, by: i64) -> Large {
    let mut made = l;
    for one in &mut made.0 {
        *one += by;
    }
    made
}

extern "system" fn negated(x: i8) -> i8 {
    -x
}

unsafe extern "C" {
    safe fn abs(x: i32) -> i32;
}

fn shared<A, B>(f: &(impl Fn(A) -> B + ?Sized), with: A) -> B {
    f(with)
}

fn mutable<A, B>(f: &mut (impl FnMut(A) -> B + ?Sized), with: A) -> B {
    f(with)
}

fn once<A, B>(f: impl FnOnce(A) -> B, with: A) -> B {
    f(with)
}

fn main() {
    println!("{:?}", shared(&swapped, Pair(3, 4.5)));
    println!("{:?}", mutable(&mut swapped, Pair(5, 6.5)));
    println!("{:?}", once(swapped, Pair(7, 8.5)));
    let mut pointer: extern "C" fn(Pair) -> Pair = swapped;
    println!("{:?}", shared(&pointer, Pair(1, 2.0)));
    println!("{:?}", mutable(&mut pointer, Pair(2, 3.0)));
    println!("{:?}", once(pointer, Pair(3, 4.0)));
    let held: Box<dyn Fn(Large, i64) -> Large> = Box::new(grown);
    println!("{:?}", held(Large([1, 2, 3, 4, 5]), 10));
    let all: Vec<i32> = [-1, 2, -3].into_iter().map(abs).collect();
    println!("{all:?}");
    let all: Vec<i8> = [-1, 2, -3].into_iter().map(negated).collect();
    println!("{all:?}");
}
