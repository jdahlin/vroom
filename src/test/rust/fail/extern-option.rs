/* rust-fail-flags: --extern a-b=crates/keeper.rs --extern keeper=libkeeper.rlib --extern keeper=crates/keeper.rs --extern keeper=crates/keeper.rs --extern-cfg other=open */
fn main() {}
