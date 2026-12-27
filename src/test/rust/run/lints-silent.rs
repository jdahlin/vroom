/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* what the lints have nothing to say about, though they are errors */
#![deny(warnings, nonstandard_style, unused, dead_code, unused_must_use)]

use std::fmt;

#[must_use]
#[derive(Debug, Clone, Copy, PartialEq)]
enum Step {
    Next,
    Stop,
}

#[repr(C)]
#[allow(non_camel_case_types)]
struct in_c {
    a: u8,
}

/* (what is transparent, or has no name for it, is not read) */
#[repr(transparent)]
struct Wrapped(#[allow(dead_code)] u32);

struct Guard<'a>(&'a mut u32);

impl Drop for Guard<'_> {
    fn drop(&mut self) {
        *self.0 += 1;
    }
}

trait Shape {
    const SIDES: usize;
    type Unit;
    fn area(&self) -> f64;
    fn twice(&self) -> f64 {
        self.area() * 2.0
    }
}

struct Square(f64);

impl Shape for Square {
    const SIDES: usize = 4;
    type Unit = f64;
    fn area(&self) -> f64 {
        self.0 * self.0
    }
}

impl fmt::Display for Square {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}", self.0)
    }
}

const LIMIT: usize = 3;
const _: () = assert!(LIMIT == 3);
static ÅRTAL: usize = 1;

struct Buffer {
    bytes: [u8; Size::Big as usize],
}
enum Size {
    Big = 4,
}

#[allow(unused)]
fn only_kept() {
    called_by_kept();
}
fn called_by_kept() {}

unsafe fn read(p: *const u8) -> u8 {
    unsafe { *p }
}

fn step(n: usize) -> Step {
    if n < LIMIT { Step::Next } else { Step::Stop }
}

macro_rules! discards {
    ($e:expr) => {
        let _ = $e;
    };
}

fn main() {
    let mut n = 0;
    while step(n) == Step::Next {
        n += 1;
    }
    discards!(step(n));
    _ = step(n);
    let c = in_c { a: 1 };
    let w = Wrapped(2);
    let _ = &w;
    let mut dropped = 0;
    {
        let _guard = Guard(&mut dropped);
    }
    let s = Square(1.5);
    let unit: <Square as Shape>::Unit = s.twice();
    let b = Buffer { bytes: [7; 4] };
    let first = unsafe { read(b.bytes.as_ptr()) };
    let (_unused, 数) = (1, 2);
    match n {
        LIMIT => {}
        other => panic!("{other}"),
    }
    assert_eq!(n + c.a as usize + ÅRTAL + 数, 7);
    println!("{dropped} {s} {unit} {first} {} {:?}", Square::SIDES, Step::Stop);
}
