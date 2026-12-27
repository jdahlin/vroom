/* rust-fail-flags: --extern keeper=crates/keeper.rs */
#[macro_use(nothing)]
extern crate keeper;
mod inner {
    #[macro_use]
    extern crate keeper;
}
fn main() {}
