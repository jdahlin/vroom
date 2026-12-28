/* What a function with C's `...` may be. */
#![feature(c_variadic)]
struct S;

unsafe fn of_rust(_: ...) {}
unsafe extern "Rust" fn said_of_rust(_: ...) {}
async unsafe extern "C" fn waits(_: ...) {}
const unsafe extern "C" fn constant(_: ...) {}

impl S {
    unsafe fn of_rust(&self, _: ...) {}
}

unsafe extern "Rust" {
    fn declared(a: u8, ...);
}

fn pointed(_: fn(u8, ...)) {}

fn main() {}
