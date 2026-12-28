#![feature(contracts)]
#![allow(incomplete_features)]

#[core::contracts::requires(x > 0)]
pub fn positive(x: u32) -> u32 {
    x
}
