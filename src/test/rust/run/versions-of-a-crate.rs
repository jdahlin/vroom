/* rust-run-needs: std */
/* rust-run-edition: 2021 */
/* rust-run-flags: --extern dice_old=crates/dice/old.rs --extern-use dice_old= --extern-env dice_old=CARGO_PKG_VERSION=0.1.0 --extern dice_new=crates/dice/new.rs --extern-use=dice_new= --extern-env=dice_new=CARGO_PKG_VERSION=0.2.0=b --extern user=crates/dice/user.rs --extern-edition user=2018 --extern-use user=dice=dice_old --extern-use crate=dice=dice_new --extern-use crate=fresh=user */
/* A crate knows those that it uses, each by the name it has for it: two of
   them may be called the same.  What env!() has is each crate's own. */
use dice::Roll;

fn main() {
    let new = Roll(3);
    let old = fresh::roll();
    println!("{} {}", new.0, old.0);
    println!("{} {}", dice::version(), dice::newest!());
    println!("{} {:?}", fresh::told(), fresh::NONE);
}
