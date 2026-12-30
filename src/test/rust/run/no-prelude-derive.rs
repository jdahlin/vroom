/* rust-run-needs: newer std */
// A derive that is imported where there is no prelude.
#![no_implicit_prelude]
mod p {
    pub(crate) use ::core::clone::Clone;
    pub(crate) use ::core::prelude::v1::derive;
}
use p::{derive, Clone};
#[derive(Clone)]
struct A(i32);
fn main() {
    let a = A(3).clone();
    ::std::println!("{}", a.0);
}
