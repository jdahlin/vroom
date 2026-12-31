/* rust-run-needs: newer std */
/* rust-run-edition: 2018 */
/* panic! is std's where a glob names it, in a crate of no_std too */
#![no_std]
#![allow(non_fmt_panics)]
extern crate std;
use ::std::prelude::v1::*;
use std::println;

fn main() {
    let found = std::panic::catch_unwind(|| {
        panic!(std::string::String::from("a string"));
    });
    println!("{:?}", found.unwrap_err().downcast_ref::<std::string::String>());
}
