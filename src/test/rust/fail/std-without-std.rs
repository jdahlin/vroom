// #![no_std]: std has to be named by `extern crate`
#![no_std]
pub use std::mem;

pub fn size() -> usize {
    std::mem::size_of::<u8>() + core::mem::size_of::<u8>()
}

fn main() {}
