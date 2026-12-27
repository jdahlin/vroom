/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* Functions defined with C's `...`: what binds the arguments is a VaList, in
   functions, methods and through pointers, at run time and in constants. */
#![feature(c_variadic, const_c_variadic, const_destruct)]

use std::ffi::{c_char, c_int, VaList};

unsafe extern "C" fn sum(count: u32, mut rest: ...) -> i64 {
    let mut all = 0;
    for _ in 0..count {
        all += unsafe { rest.next_arg::<i64>() };
    }
    all
}

/* more of each than there are registers for, taken in turn */
unsafe extern "C" fn mixed(count: usize, mut rest: ...) -> f64 {
    let mut all = 0.0;
    for i in 0..count {
        let a = unsafe { rest.next_arg::<i32>() };
        let b = unsafe { rest.next_arg::<f64>() };
        all += f64::from(a) * b * (i + 1) as f64;
    }
    all
}

/* the named ones use up registers too */
unsafe extern "C" fn behind(a: i32, x: f64, b: i32, y: f64, mut rest: ...) -> f64 {
    let c = unsafe { rest.next_arg::<u64>() };
    let z = unsafe { rest.next_arg::<f64>() };
    f64::from(a + b) + x + y + c as f64 + z
}

fn all_of(mut list: VaList, count: usize) -> i64 {
    let mut all = 0;
    for _ in 0..count {
        all = all * 10 + i64::from(unsafe { list.next_arg::<c_int>() });
    }
    all
}

unsafe extern "C" fn twice(count: usize, mut rest: ...) -> (i64, i64, i64) {
    let whole = all_of(rest.clone(), count);
    let first = unsafe { rest.next_arg::<c_int>() };
    (whole, i64::from(first), all_of(rest, count - 1))
}

struct Scale(i64);

trait Scaled {
    unsafe extern "C" fn scaled(&self, rest: ...) -> i64
    where
        Self: Sized;
}

impl Scale {
    unsafe extern "C" fn of(&self, count: usize, rest: ...) -> i64 {
        self.0 * all_of(rest, count)
    }
}

impl Scaled for Scale {
    unsafe extern "C" fn scaled(&self, mut rest: ...) -> i64 {
        self.0 + unsafe { rest.next_arg::<i64>() }
    }
}

unsafe extern "C" fn text(_: ...) {}

unsafe extern "C" fn length(mut rest: ...) -> usize {
    let mut at = unsafe { rest.next_arg::<*const c_char>() };
    let mut n = 0;
    while unsafe { *at } != 0 {
        at = unsafe { at.add(1) };
        n += 1;
    }
    n
}

unsafe extern "C" {
    fn vsnprintf(to: *mut c_char, size: usize, format: *const c_char, list: VaList) -> c_int;
}

/* the list given to C */
unsafe extern "C" fn written(to: &mut [u8; 32], format: *const c_char, rest: ...) -> usize {
    unsafe { vsnprintf(to.as_mut_ptr().cast(), 32, format, rest) as usize }
}

const unsafe extern "C" fn last(count: usize, mut rest: ...) -> i32 {
    let mut found = 0;
    let mut i = 0;
    while i < count {
        found = unsafe { rest.next_arg::<i32>() };
        let _ = unsafe { rest.next_arg::<f64>() };
        i += 1;
    }
    found
}

const LAST: i32 = unsafe { last(3, 7, 1.0f64, 8, 2.0f64, -9, 3.0f64) };

fn main() {
    unsafe {
        println!("{}", sum(0));
        println!("{}", sum(9, 1i64, 2i64, 3i64, 4i64, 5i64, 6i64, 7i64, 8i64, -90i64));
        println!(
            "{}",
            mixed(
                9, 1, 0.5f64, 2, 0.5f64, 3, 0.5f64, 4, 0.5f64, 5, 0.5f64, 6, 0.5f64, 7, 0.5f64,
                8, 0.5f64, 9, 0.25f64
            )
        );
        println!("{}", behind(1, 2.5, 3, 4.5, 5u64, 6.25f64));
        println!("{:?}", twice(4, 1, 2, 3, 4));
        println!("{} {}", Scale(3).of(3, 1, 2, 3), Scale(3).scaled(39i64));
        text();
        text(1, 2.0f64, "a".as_ptr());
        println!("{}", length(c"variadic".as_ptr()));
        let called: unsafe extern "C" fn(u32, ...) -> i64 = sum;
        println!("{}", called(2, 20i64, 22i64));
        let mut to = [0u8; 32];
        let n = written(&mut to, c"%d %.2f %s".as_ptr(), 42, 1.5f64, c"end".as_ptr());
        println!("{}", std::str::from_utf8(&to[..n]).unwrap());
        println!("{LAST} {}", last(2, 1, 0.0f64, 2, 0.0f64));
    }
}
