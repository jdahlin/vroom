/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* what the lints have nothing to say about, though they are errors */
#![deny(warnings, nonstandard_style, unused, dead_code, unused_must_use)]

use std::fmt;
use std::fmt::Write as _;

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

/* (one call may go, another returns) */
#[deny(unused_lifetimes, single_use_lifetimes)]
fn longest<'a>(all: &[&'a str], best: &'a str) -> &'a str {
    match all {
        [] => best,
        [one, rest @ ..] if one.len() > best.len() => longest(rest, one),
        [_, rest @ ..] => longest(rest, best),
    }
}

#[deny(let_underscore_drop, redundant_imports)]
fn written() -> String {
    let mut out = String::new();
    let _ = write!(out, "{}", longest(&["a", "bcd", "ef"], ""));
    let _ = out.len();
    out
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

unsafe extern "C" {
    #![allow(improper_ctypes)]
    #[allow(dead_code)]
    unsafe fn unsafe_to_call(text: &str) -> (u8, u8);
}

#[repr(transparent)]
struct Handle(*mut std::ffi::c_void);

extern "C" fn doubled(n: Option<&i32>, _: Handle) -> i32 {
    match n {
        #![allow(unused_variables)]
        Some(n) => (*n) * 2,
        None => 0,
    }
}

fn with_self(#[allow(unused_mut)] mut n: u8) -> bool {
    /* (these parentheses say what belongs together) */
    if (n as usize) < LIMIT { return n >= 1 && (n & 1) == 0; }
    let of: &(dyn Fn(u8) -> (u8, u8) + Send) = &|n| (n, n);
    let (Some(1 | 2) | None) = Some(of(n).0) else { return false };
    true
}

impl Buffer {
    fn first(#[allow(unused)] &self, #[cfg(any())] left_out: u8) -> u8 {
        self.bytes[0]
    }
}

fn main() {
    assert_eq!(written(), "bcd");
    assert_eq!(doubled(Some(&4), Handle(std::ptr::null_mut())), 8);
    assert!(!with_self(7) && !with_self(1));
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
    assert_eq!(b.first(), 7);
    let first = unsafe { read(b.bytes.as_ptr()) };
    let (_unused, 数) = (1, 2);
    match n {
        LIMIT => {}
        other => panic!("{other}"),
    }
    assert_eq!(n + c.a as usize + ÅRTAL + 数, 7);
    println!("{dropped} {s} {unit} {first} {} {:?}", Square::SIDES, Step::Stop);
}
