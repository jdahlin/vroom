/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* rust-run-flags: --extern private_names=crates/private-names.rs */
// A private module of another crate hides no macro or function of its name.
use private_names::{both, made, Both};
fn main() {
    println!("{} {} {}", both!(), Both(2).0, made());
}
