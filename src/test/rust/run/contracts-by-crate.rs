/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* rust-run-flags: -Zcontract-checks=yes --extern promising=crates/promising.rs --extern-option promising=-Zcontract-checks=no */
/* A crate's contracts are checked if its own options say so. */
#![feature(contracts)]
#![allow(incomplete_features)]

#[core::contracts::requires(x > 0)]
fn positive(x: u32) -> u32 {
    x
}

fn main() {
    println!("{} {}", promising::positive(0), positive(1));
}
