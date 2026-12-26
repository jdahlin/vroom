/* `extern crate` finds the crates that are beside the standard library. */
/* rust-run-needs: newer std */
#![feature(rustc_private, test)]
extern crate libc;
extern crate test;

use libc::c_int;

fn main() {
    let length = unsafe { libc::strlen(c"four".as_ptr()) };
    let zero: c_int = libc::EXIT_SUCCESS;
    println!("{} {} {}", length, zero, test::black_box(5));
}
